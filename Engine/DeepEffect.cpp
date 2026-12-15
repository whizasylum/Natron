/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "DeepEffect.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <mutex>
#include <stdexcept>

#include "Engine/Image.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/MemoryInfo.h"
#include "Engine/Node.h"
#include "Engine/RectD.h"
#include "Engine/RenderScale.h"

NATRON_NAMESPACE_ENTER

namespace {
/// The rows of deep data that render() asks at once: bounds the memory of a render, and the size of the cache
/// entries. The bands are aligned on multiples of it, so that the renders of two regions share them.
const int kDeepBandRows = 64;

struct DeepCacheEntry
{
    const DeepEffect* owner;
    U64 hash;
    double time;
    int view;
    RectI roi; // what was asked: the image has all the samples of these pixels
    DeepImageConstPtr image;
    std::size_t size;
};

/**
 * @brief The deep data rendered lately by all the deep effects, the most recently used first. Above the maximum
 * size, the entries used the longest ago are dropped. An entry is found by its effect, the hash of the effect
 * (its parameters and everything upstream), the time, the view, and a region that contains the one asked.
 **/
struct DeepCache
{
    std::mutex mutex;
    std::list<DeepCacheEntry> entries;
    std::size_t size;
    std::size_t maximumSize;

    DeepCache()
        : mutex()
        , entries()
        , size(0)
        , maximumSize(0)
    {
        // A quarter of the memory of the machine, until there is a setting for it
        maximumSize = (std::size_t)std::min( (U64)getSystemTotalRAM() / 4, (U64)std::numeric_limits<std::size_t>::max() );
    }

    DeepImageConstPtr get(const DeepEffect* owner,
                          U64 hash,
                          const DeepRenderArgs& args)
    {
        std::lock_guard<std::mutex> l(mutex);

        for (std::list<DeepCacheEntry>::iterator it = entries.begin(); it != entries.end(); ++it) {
            if ( (it->owner == owner) && (it->hash == hash) && (it->time == args.time) && (it->view == args.view.value()) &&
                 it->roi.contains(args.roi) ) {
                entries.splice(entries.begin(), entries, it);

                return it->image;
            }
        }

        return DeepImageConstPtr();
    }

    void put(const DeepEffect* owner,
             U64 hash,
             const DeepRenderArgs& args,
             const DeepImageConstPtr& image)
    {
        DeepCacheEntry e;

        e.owner = owner;
        e.hash = hash;
        e.time = args.time;
        e.view = args.view.value();
        e.roi = args.roi;
        e.image = image;
        e.size = image->getMemorySize();

        std::list<DeepCacheEntry> dropped; // freed after the lock
        {
            std::lock_guard<std::mutex> l(mutex);
            if (e.size > maximumSize) {
                return;
            }
            entries.push_front(e);
            size += e.size;
            while ( (size > maximumSize) && (entries.size() > 1) ) {
                size -= entries.back().size;
                dropped.splice( dropped.begin(), entries, --entries.end() );
            }
        }
    }

    void remove(const DeepEffect* owner) // NULL: all
    {
        std::list<DeepCacheEntry> dropped;
        {
            std::lock_guard<std::mutex> l(mutex);
            for (std::list<DeepCacheEntry>::iterator it = entries.begin(); it != entries.end(); ) {
                std::list<DeepCacheEntry>::iterator cur = it++;
                if ( !owner || (cur->owner == owner) ) {
                    size -= cur->size;
                    dropped.splice(dropped.begin(), entries, cur);
                }
            }
        }
    }
};

DeepCache&
deepCache()
{
    static DeepCache cache;

    return cache;
}
} // namespace

DeepEffect::DeepEffect(NodePtr n)
    : EffectInstance(n)
{
    // The deep data is at full resolution: the host renders the image at scale 1 and makes the smaller ones from it
    setSupportsRenderScaleMaybe(eSupportsNo);
}

DeepEffect::~DeepEffect()
{
    deepCache().remove(this);
}

void
DeepEffect::clearDeepCache()
{
    deepCache().remove(NULL);
}

void
DeepEffect::setDeepCacheMaximumSize(std::size_t bytes)
{
    DeepCache& cache = deepCache();
    std::lock_guard<std::mutex> l(cache.mutex);

    cache.maximumSize = bytes;
}

std::size_t
DeepEffect::getDeepCacheSize()
{
    DeepCache& cache = deepCache();
    std::lock_guard<std::mutex> l(cache.mutex);

    return cache.size;
}

void
DeepEffect::purgeCaches()
{
    deepCache().remove(this);
    EffectInstance::purgeCaches();
}

void
DeepEffect::addAcceptedComponents(int /*inputNb*/,
                                  std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
}

const ImagePlaneDesc&
DeepEffect::depthPlane()
{
    static const ImagePlaneDesc plane( "depth", "depth", "", std::vector<std::string>(1, "Z") );

    return plane;
}

const ImagePlaneDesc&
DeepEffect::frontBackPlane()
{
    static const char* const names[2] = { "front", "back" };
    static const ImagePlaneDesc plane( "deep", "deep", "", std::vector<std::string>(names, names + 2) );

    return plane;
}

void
DeepEffect::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthFloat);
}

bool
DeepEffect::isHostChannelSelectorSupported(bool* /*defaultR*/,
                                           bool* /*defaultG*/,
                                           bool* /*defaultB*/,
                                           bool* /*defaultA*/) const
{
    return false;
}

FramesNeededMap
DeepEffect::getFramesNeeded(double time,
                            ViewIdx view)
{
    FramesNeededMap ret;
    RangeD range;

    range.min = range.max = time;
    FrameRangesMap views;
    views.insert( std::make_pair( view, std::vector<RangeD>(1, range) ) );
    for (int i = 0; i < getNInputs(); ++i) {
        if ( !isDeepInput(i) && getInput(i) ) {
            ret.insert( std::make_pair(i, views) );
        }
    }

    return ret;
}

ImagePtr
DeepEffect::getImageInput(int inputNb,
                          const DeepRenderArgs& args,
                          const ImagePlaneDesc* plane)
{
    if ( isAborted(args) || args.roi.isNull() ) {
        return ImagePtr();
    }
    // The region in canonical coordinates: the deep data is at scale 1, with square pixels
    RectD bounds;
    bounds.x1 = args.roi.x1;
    bounds.y1 = args.roi.y1;
    bounds.x2 = args.roi.x2;
    bounds.y2 = args.roi.y2;
    RectI roiPixel;
    // mapToClipPrefs: float pixels, and RGBA for the colour, whatever the input makes
    ImagePtr image = getImage(inputNb, args.time, RenderScale(), args.view, &bounds, plane, true /*mapToClipPrefs*/,
                              true /*dontUpscale*/, eStorageModeRAM, NULL, &roiPixel);
    if ( image && ( (image->getBitDepth() != eImageBitDepthFloat) || (image->getMipmapLevel() != 0) ) ) {
        throw std::runtime_error( tr("%1: the image of input %2 is not a float image at full resolution.")
                                  .arg( QString::fromUtf8( getNode()->getLabel().c_str() ) ).arg(inputNb + 1).toStdString() );
    }

    return image;
}

DeepImageConstPtr
DeepEffect::getDeepImage(const DeepRenderArgs& args)
{
    if ( isAborted(args) ) {
        return DeepImageConstPtr();
    }
    const bool useCache = isDeepOutputCached();
    // The hash of the node covers its parameters and the hashes of its inputs
    const U64 hash = getRenderHash();
    if (useCache) {
        DeepImageConstPtr cached = deepCache().get(this, hash, args);
        if (cached) {
            return cached;
        }
    }
    DeepImageConstPtr image = renderDeep(args);
    if ( image && useCache && !isAborted(args) ) {
        deepCache().put(this, hash, args, image);
    }

    return image;
}

DeepImageConstPtr
DeepEffect::getDeepInput(int inputNb,
                         const DeepRenderArgs& args)
{
    EffectInstancePtr source = getInput(inputNb);
    DeepRenderArgs sourceArgs = args;

    // Up the graph through the nodes that pass an input on unchanged. The guard is only against a cycle, which
    // the graph does not allow.
    for (int guard = 0; source && guard < 1000000; ++guard) {
        NodePtr node = source->getNode();
        const bool disabled = node->isNodeDisabled();
        if ( (guard == 0) && !isDeepInput(inputNb) ) {
            throw std::logic_error("DeepEffect::getDeepInput: not a deep input");
        }
        DeepEffect* deep = dynamic_cast<DeepEffect*>( source.get() );
        if (deep && !disabled) {
            return deep->getDeepImage(sourceArgs);
        }
        int next = -1;
        if (disabled) {
            next = node->getPreferredInput();
        } else {
            double identityTime = sourceArgs.time;
            ViewIdx identityView = sourceArgs.view;
            bool identity = false;
            try {
                identity = source->isIdentity_public(false, source->getRenderHash(), sourceArgs.time, RenderScale(), sourceArgs.roi,
                                                     sourceArgs.view, &identityTime, &identityView, &next);
            } catch (...) {
                identity = false;
            }
            if ( !identity || (next < 0) ) {
                throw std::runtime_error( tr("%1 does not output deep data: it cannot be connected to %2.")
                                          .arg( QString::fromUtf8( node->getLabel().c_str() ) )
                                          .arg( QString::fromUtf8( getNode()->getLabel().c_str() ) ).toStdString() );
            }
            sourceArgs.time = identityTime;
            sourceArgs.view = identityView;
        }
        source = (next >= 0) ? source->getInput(next) : EffectInstancePtr();
    }

    return DeepImageConstPtr();
} // DeepEffect::getDeepInput

namespace {
/// The first row of the band after the one of y (see kDeepBandRows)
int
nextBandStart(int y)
{
    const int band = (y >= 0) ? (y / kDeepBandRows) : -( (-y + kDeepBandRows - 1) / kDeepBandRows );

    return (band + 1) * kDeepBandRows;
}
}

StatusEnum
DeepEffect::render(const RenderActionArgs& args)
{
    try {
        // The channel of the deep data that goes in each component of each plane asked
        struct Plane
        {
            Image* image;
            int nComps;
            std::vector<std::string> names;
            int depthKind; // 0: channels of the deep data, 1: depthPlane(), 2: frontBackPlane()
        };

        const bool depthPlanes = hasDepthPlanes();

        std::vector<Plane> planes;
        for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator it = args.outputPlanes.begin(); it != args.outputPlanes.end(); ++it) {
            Plane p;
            p.image = it->second.get();
            if ( !p.image || (p.image->getBitDepth() != eImageBitDepthFloat) || (p.image->getMipmapLevel() != 0) ) {
                setPersistentMessage( eMessageTypeError, tr("Deep data is flattened to float images at full resolution only.").toStdString() );

                return eStatusFailed;
            }
            p.nComps = (int)p.image->getComponentsCount();
            p.depthKind = 0;
            if ( depthPlanes && ( it->first.getPlaneID() == depthPlane().getPlaneID() ) ) {
                p.depthKind = 1;
            } else if ( depthPlanes && ( it->first.getPlaneID() == frontBackPlane().getPlaneID() ) ) {
                p.depthKind = 2;
            }
            if (p.depthKind != 0) {
                p.names.resize(p.nComps);
            } else if ( it->first.isColorPlane() ) {
                static const char* const rgba[4] = { "R", "G", "B", "A" };
                if (p.nComps == 1) {
                    p.names.push_back("A");
                } else {
                    for (int c = 0; c < p.nComps; ++c) {
                        p.names.push_back(c < 4 ? rgba[c] : "");
                    }
                }
            } else {
                // another layer: its channels in the deep data are "layer.channel"
                const std::vector<std::string>& channels = it->first.getChannels();
                for (int c = 0; c < p.nComps; ++c) {
                    p.names.push_back( c < (int)channels.size() ? it->first.getPlaneLabel() + "." + channels[c] : std::string() );
                }
            }
            planes.push_back(p);
        }

        DeepRenderArgs deepArgs;
        deepArgs.time = args.time;
        deepArgs.view = args.view;
        deepArgs.requester = this;
        std::vector<int> channels;
        std::vector<float> scratch;
        const bool volumetric = isFlattenVolumetric(args.time);
        for (int y = args.roi.y1; y < args.roi.y2; ) {
            const int bandEnd = std::min( args.roi.y2, nextBandStart(y) );
            deepArgs.roi.set(args.roi.x1, y, args.roi.x2, bandEnd);
            DeepImageConstPtr deep = getDeepImage(deepArgs);
            if ( !deep || aborted() ) {
                return eStatusFailed;
            }
            const int stride = deep->getStride();
            const int alphaIndex = deep->getAlphaIndex();
            for (std::size_t p = 0; p < planes.size(); ++p) {
                const int nComps = planes[p].nComps;
                channels.resize(nComps);
                for (int c = 0; c < nComps; ++c) {
                    channels[c] = planes[p].names[c].empty() ? -1 : deep->getChannelIndex(planes[p].names[c]);
                }
                Image::WriteAccess acc(planes[p].image);
                for (int row = y; row < bandEnd; ++row) {
                    float* dst = (float*)acc.pixelAt(args.roi.x1, row);
                    if (!dst) {
                        continue;
                    }
                    for (int x = args.roi.x1; x < args.roi.x2; ++x, dst += nComps) {
                        std::size_t count;
                        const float* samples = deep->getSamples(x, row, &count);
                        if (planes[p].depthKind != 0) {
                            float z, front, back;
                            DeepOps::flattenPixelDepth(samples, count, stride, alphaIndex, volumetric, &z, &front, &back, scratch);
                            for (int c = 0; c < nComps; ++c) {
                                // the image of a layer of one channel may have four: the value in each, as it is read from any
                                dst[c] = (planes[p].depthKind == 1) ? z : ( (c == 0) ? front : (c == 1) ? back : 0.f );
                            }
                        } else if (volumetric) {
                            DeepOps::flattenPixelVolumetric(samples, count, stride, alphaIndex, &channels[0], nComps, dst, scratch);
                        } else {
                            DeepOps::flattenPixel(samples, count, stride, alphaIndex, &channels[0], nComps, dst);
                        }
                    }
                }
            }
            y = bandEnd;
        }
    } catch (const std::bad_alloc&) {
        setPersistentMessage( eMessageTypeError, tr("Not enough memory for the deep data.").toStdString() );

        return eStatusFailed;
    } catch (const std::exception& e) {
        setPersistentMessage( eMessageTypeError, e.what() );

        return eStatusFailed;
    }
    if ( hasPersistentMessage() ) {
        clearPersistentMessage(false);
    }

    return eStatusOK;
} // DeepEffect::render

NATRON_NAMESPACE_EXIT
