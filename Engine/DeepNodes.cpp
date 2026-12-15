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

#include "DeepNodes.h"

#include <cassert>
#include <stdexcept>
#include <vector>

#include <algorithm>
#include <list>
#include <memory>

#include <cmath>
#include <string>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Format.h"
#include "Engine/NodeMetadata.h"
#include "Engine/Project.h"
#include "Engine/Image.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"

NATRON_NAMESPACE_ENTER

std::string
DeepToImage::getPluginDescription() const
{
    return "Flattens deep data to an image: in each pixel the samples are composited from the nearest to the farthest, "
           "each one over the ones behind it. Any deep node gives this image to the viewer and to the nodes that read an "
           "image: this node is where the deep part of a graph ends, and has the option of the composition.\n"
           "Its image also has the layer depth (Z: 1 / the depth, 0 where there is nothing) and the layer deep (front "
           "and back: the nearest and the farthest depths of what is seen). The depth is the mean of the depths of the "
           "samples, each weighted by its alpha, up to the first opaque one.";
}

EffectInstance::ComponentsNeededStatusEnum
DeepToImage::getComponentsNeededAndProduced(double time,
                                            ViewIdx view,
                                            EffectInstance::ComponentsNeededMap* comps,
                                            double* passThroughTime,
                                            int* passThroughView,
                                            int* passThroughInput)
{
    *passThroughTime = time;
    *passThroughView = view;
    *passThroughInput = -1; // the input is deep data: no layer of an image to pass on
    std::list<ImagePlaneDesc>& produced = (*comps)[-1];
    produced.push_back( ImagePlaneDesc::getRGBAComponents() );
    produced.push_back( depthPlane() );
    produced.push_back( frontBackPlane() );
    (*comps)[0].push_back( ImagePlaneDesc::getRGBAComponents() );

    return eComponentsNeededStatusOK;
}

void
DeepToImage::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobBoolPtr volumetric = AppManager::createKnob<KnobBool>( this, tr("Volumetric composition") );

    volumetric->setName(kDeepToImageParamVolumetric);
    volumetric->setAnimationEnabled(false);
    volumetric->setDefaultValue(true);
    volumetric->setHintToolTip( tr("When checked, the samples that have a thickness and overlap in depth are split where "
                                   "another sample starts or ends, and mixed where they fill the same depths, as volumes are. "
                                   "When unchecked, each sample is composited whole, in the order of the front depths: "
                                   "the same result when no samples overlap.") );
    page->addKnob(volumetric);
    _volumetric = volumetric;
}

bool
DeepToImage::isFlattenVolumetric(double time) const
{
    KnobBoolPtr k = _volumetric.lock();

    return k ? k->getValueAtTime(time) : true;
}

DeepImageConstPtr
DeepToImage::renderDeep(const DeepRenderArgs& args)
{
    DeepImageConstPtr input = getDeepInput(0, args);

    if ( !input && !isAborted(args) ) {
        // nothing connected
        return std::make_shared<DeepImage>( args.roi, std::vector<std::string>() );
    }

    return input;
}

std::string
DeepConstant::getPluginDescription() const
{
    return "Deep data that is the same in every pixel of the project format: a colour (premultiplied) between the "
           "depths Front and Back. With several samples the range of depth is cut in slices of the same thickness, "
           "which together have the colour and the alpha given.";
}

void
DeepConstant::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobColorPtr color = AppManager::createKnob<KnobColor>(this, tr("Color"), 4);

    color->setName(kDeepConstantParamColor);
    for (int i = 0; i < 4; ++i) {
        color->setDefaultValue(0., i);
    }
    color->setHintToolTip( tr("The colour and the alpha of every pixel once the samples are flattened. The colour is "
                              "premultiplied by the alpha.") );
    page->addKnob(color);
    _color = color;

    KnobDoublePtr front = AppManager::createKnob<KnobDouble>( this, tr("Front") );
    front->setName(kDeepConstantParamFront);
    front->setDefaultValue(0.);
    front->setHintToolTip( tr("The depth where the samples start.") );
    page->addKnob(front);
    _front = front;

    KnobDoublePtr back = AppManager::createKnob<KnobDouble>( this, tr("Back") );
    back->setName(kDeepConstantParamBack);
    back->setDefaultValue(1.);
    back->setHintToolTip( tr("The depth where the samples end. With the depth of Front, the samples have no thickness.") );
    page->addKnob(back);
    _back = back;

    KnobIntPtr samples = AppManager::createKnob<KnobInt>( this, tr("Samples") );
    samples->setName(kDeepConstantParamSamples);
    samples->setDefaultValue(1);
    samples->setMinimum(1);
    samples->setHintToolTip( tr("The number of samples of each pixel.") );
    page->addKnob(samples);
    _samples = samples;
}

StatusEnum
DeepConstant::getRegionOfDefinition(U64 /*hash*/,
                                    double /*time*/,
                                    const RenderScale & /*scale*/,
                                    ViewIdx /*view*/,
                                    RectD* rod)
{
    Format format;

    getApp()->getProject()->getProjectDefaultFormat(&format);
    *rod = format.toCanonicalFormat();

    return eStatusOK;
}

StatusEnum
DeepConstant::getPreferredMetadata(NodeMetadata& metadata)
{
    Format format;

    getApp()->getProject()->getProjectDefaultFormat(&format);
    metadata.setOutputFormat(format);
    metadata.setOutputPremult(eImagePremultiplicationPremultiplied);

    return eStatusOK;
}

DeepImageConstPtr
DeepConstant::renderDeep(const DeepRenderArgs& args)
{
    static const char* const names[4] = { "R", "G", "B", "A" };
    const std::vector<std::string> channels(names, names + 4);
    double rgba[4];

    for (int i = 0; i < 4; ++i) {
        rgba[i] = _color.lock()->getValueAtTime(args.time, i);
    }
    double front = _front.lock()->getValueAtTime(args.time);
    double back = _back.lock()->getValueAtTime(args.time);
    if (back < front) {
        std::swap(front, back);
    }
    const int n = std::max( 1, _samples.lock()->getValueAtTime(args.time) );
    Format format;
    getApp()->getProject()->getProjectDefaultFormat(&format);
    DeepImagePtr ret = std::make_shared<DeepImage>(args.roi, channels);
    if ( !args.roi.intersects(format) || ( (rgba[0] == 0.) && (rgba[1] == 0.) && (rgba[2] == 0.) && (rgba[3] == 0.) ) ) {
        return ret;
    }
    const RectI region = args.roi.intersect(format);

    // The samples of one pixel: n slices that composited one over the other give the colour
    const double alpha = std::max( 0., std::min(1., rgba[3]) );
    double sliceAlpha, scale;
    if (alpha >= 1.) {
        // the first slice hides the others: all the colour is in it
        sliceAlpha = 1.;
        scale = 1.;
    } else if (alpha <= 0.) {
        sliceAlpha = 0.;
        scale = 1. / n;
    } else {
        sliceAlpha = -std::expm1(std::log1p(-alpha) / n);
        scale = sliceAlpha / alpha;
    }
    const int stride = ret->getStride();
    std::vector<float> pixel( (std::size_t)n * stride );
    for (int i = 0; i < n; ++i) {
        float* s = &pixel[(std::size_t)i * stride];
        s[DeepImage::eFront] = (float)( front + (back - front) * i / n );
        s[DeepImage::eBack] = (float)( front + (back - front) * (i + 1) / n );
        const bool hidden = (alpha >= 1.) && (i > 0);
        for (int c = 0; c < 3; ++c) {
            s[DeepImage::eFirstChannel + c] = hidden ? 0.f : (float)(rgba[c] * scale);
        }
        s[DeepImage::eFirstChannel + 3] = (float)sliceAlpha;
    }

    std::vector<unsigned int> counts( (std::size_t)args.roi.width() * args.roi.height(), 0 );
    for (int y = region.y1; y < region.y2; ++y) {
        unsigned int* row = &counts[(std::size_t)(y - args.roi.y1) * args.roi.width() + (region.x1 - args.roi.x1)];
        std::fill(row, row + region.width(), (unsigned int)n);
    }
    ret->allocate(counts);
    for (int y = region.y1; y < region.y2; ++y) {
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
        for (int x = region.x1; x < region.x2; ++x) {
            std::size_t count;
            float* dst = ret->getMutableSamples(x, y, &count);
            std::copy(pixel.begin(), pixel.end(), dst);
        }
    }

    return ret;
} // DeepConstant::renderDeep

std::string
DeepCrop::getPluginDescription() const
{
    return "Removes the samples that are outside a range of depth, and the samples of the pixels outside a rectangle. "
           "Each test can be turned around, to keep what is outside. A sample is kept or removed whole, by the depth "
           "of its front.";
}

void
DeepCrop::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobBoolPtr useZNear = AppManager::createKnob<KnobBool>( this, tr("Use Z near") );

    useZNear->setName(kDeepCropParamUseZNear);
    useZNear->setAnimationEnabled(false);
    useZNear->setDefaultValue(true);
    useZNear->setHintToolTip( tr("Removes the samples nearer than Z near.") );
    page->addKnob(useZNear);
    _useZNear = useZNear;

    KnobDoublePtr zNear = AppManager::createKnob<KnobDouble>( this, tr("Z near") );
    zNear->setName(kDeepCropParamZNear);
    zNear->setDefaultValue(1.);
    zNear->setAddNewLine(false);
    page->addKnob(zNear);
    _zNear = zNear;

    KnobBoolPtr useZFar = AppManager::createKnob<KnobBool>( this, tr("Use Z far") );
    useZFar->setName(kDeepCropParamUseZFar);
    useZFar->setAnimationEnabled(false);
    useZFar->setDefaultValue(true);
    useZFar->setHintToolTip( tr("Removes the samples farther than Z far.") );
    page->addKnob(useZFar);
    _useZFar = useZFar;

    KnobDoublePtr zFar = AppManager::createKnob<KnobDouble>( this, tr("Z far") );
    zFar->setName(kDeepCropParamZFar);
    zFar->setDefaultValue(2.);
    zFar->setAddNewLine(false);
    page->addKnob(zFar);
    _zFar = zFar;

    KnobBoolPtr keepOutsideZ = AppManager::createKnob<KnobBool>( this, tr("Keep outside Z range") );
    keepOutsideZ->setName(kDeepCropParamKeepOutsideZ);
    keepOutsideZ->setAnimationEnabled(false);
    keepOutsideZ->setDefaultValue(false);
    keepOutsideZ->setHintToolTip( tr("Keeps the samples that the range of depth removes, and removes the others.") );
    page->addKnob(keepOutsideZ);
    _keepOutsideZ = keepOutsideZ;

    KnobBoolPtr useBBox = AppManager::createKnob<KnobBool>( this, tr("Use bbox") );
    useBBox->setName(kDeepCropParamUseBBox);
    useBBox->setAnimationEnabled(false);
    useBBox->setDefaultValue(false);
    useBBox->setHintToolTip( tr("Removes the samples of the pixels outside the rectangle.") );
    page->addKnob(useBBox);
    _useBBox = useBBox;

    KnobDoublePtr bottomLeft = AppManager::createKnob<KnobDouble>(this, tr("Bbox bottom left"), 2);
    bottomLeft->setName(kDeepCropParamBBoxBottomLeft);
    bottomLeft->setDefaultValue(0., 0);
    bottomLeft->setDefaultValue(0., 1);
    bottomLeft->setHintToolTip( tr("The left and the bottom of the rectangle, in pixels.") );
    page->addKnob(bottomLeft);
    _bboxBottomLeft = bottomLeft;

    KnobDoublePtr topRight = AppManager::createKnob<KnobDouble>(this, tr("Bbox top right"), 2);
    topRight->setName(kDeepCropParamBBoxTopRight);
    topRight->setDefaultValue(0., 0);
    topRight->setDefaultValue(0., 1);
    topRight->setHintToolTip( tr("The right and the top of the rectangle, in pixels: the first column and row outside it.") );
    page->addKnob(topRight);
    _bboxTopRight = topRight;

    KnobBoolPtr keepOutsideBBox = AppManager::createKnob<KnobBool>( this, tr("Keep outside bbox") );
    keepOutsideBBox->setName(kDeepCropParamKeepOutsideBBox);
    keepOutsideBBox->setAnimationEnabled(false);
    keepOutsideBBox->setDefaultValue(false);
    keepOutsideBBox->setHintToolTip( tr("Keeps the samples of the pixels outside the rectangle, and removes the others.") );
    page->addKnob(keepOutsideBBox);
    _keepOutsideBBox = keepOutsideBBox;
}

DeepImageConstPtr
DeepCrop::renderDeep(const DeepRenderArgs& args)
{
    DeepImageConstPtr input = getDeepInput(0, args);

    if ( !input || isAborted(args) ) {
        return input;
    }
    const bool useZNear = _useZNear.lock()->getValueAtTime(args.time);
    const bool useZFar = _useZFar.lock()->getValueAtTime(args.time);
    const bool keepOutsideZ = _keepOutsideZ.lock()->getValueAtTime(args.time);
    const bool useBBox = _useBBox.lock()->getValueAtTime(args.time);
    const bool keepOutsideBBox = _keepOutsideBBox.lock()->getValueAtTime(args.time);
    const float zNear = (float)_zNear.lock()->getValueAtTime(args.time);
    const float zFar = (float)_zFar.lock()->getValueAtTime(args.time);
    if (!useZNear && !useZFar && !useBBox) {
        return input;
    }
    RectI bbox;
    {
        KnobDoublePtr bottomLeft = _bboxBottomLeft.lock();
        KnobDoublePtr topRight = _bboxTopRight.lock();
        bbox.x1 = (int)std::floor(bottomLeft->getValueAtTime(args.time, 0) + 0.5);
        bbox.y1 = (int)std::floor(bottomLeft->getValueAtTime(args.time, 1) + 0.5);
        bbox.x2 = (int)std::floor(topRight->getValueAtTime(args.time, 0) + 0.5);
        bbox.y2 = (int)std::floor(topRight->getValueAtTime(args.time, 1) + 0.5);
    }
    const int stride = input->getStride();
    const bool useZ = useZNear || useZFar;
    DeepImagePtr ret = std::make_shared<DeepImage>( args.roi, input->getChannels() );
    std::vector<unsigned int> counts( (std::size_t)args.roi.width() * args.roi.height(), 0 );

    // two passes: the number of samples kept in each pixel, then the samples
    for (int pass = 0; pass < 2; ++pass) {
        std::size_t i = 0;
        for (int y = args.roi.y1; y < args.roi.y2; ++y) {
            for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
                if ( useBBox && (bbox.contains(x, y) == keepOutsideBBox) ) {
                    continue;
                }
                std::size_t count;
                const float* src = input->getSamples(x, y, &count);
                if (!count) {
                    continue;
                }
                std::size_t unused;
                float* dst = (pass == 1 && counts[i]) ? ret->getMutableSamples(x, y, &unused) : NULL;
                unsigned int kept = 0;
                for (std::size_t s = 0; s < count; ++s, src += stride) {
                    if (useZ) {
                        // As the reference: inside, a sample is kept when all of it is in the range (its back is
                        // not behind the far depth); outside, when its front is out of the range. A volume that
                        // crosses the far depth is kept by neither.
                        const float z = src[DeepImage::eFront];
                        const bool frontInRange = ( !useZNear || (z >= zNear) ) && ( !useZFar || (z <= zFar) );
                        const bool keep = keepOutsideZ ? !frontInRange : ( frontInRange && ( !useZFar || (src[DeepImage::eBack] <= zFar) ) );
                        if (!keep) {
                            continue;
                        }
                    }
                    if (dst) {
                        std::copy(src, src + stride, dst + (std::size_t)kept * stride);
                    }
                    ++kept;
                }
                if (pass == 0) {
                    counts[i] = kept;
                }
            }
        }
        if (pass == 0) {
            ret->allocate(counts);
        }
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
    }

    return ret;
} // DeepCrop::renderDeep

std::string
DeepRecolor::getPluginDescription() const
{
    return "Gives the samples of the Depth input the colour of the image of the Color input (premultiplied): in each "
           "pixel the colour is shared between the samples in proportion to their alpha, so that the samples "
           "flattened give the colour of the image where the two inputs have the same alpha.";
}

void
DeepRecolor::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobBoolPtr target = AppManager::createKnob<KnobBool>( this, tr("Target input alpha") );

    target->setName(kDeepRecolorParamTargetInputAlpha);
    target->setAnimationEnabled(false);
    target->setDefaultValue(false);
    target->setHintToolTip( tr("When checked, the alpha of the samples is changed too, so that the samples flattened "
                               "have the alpha of the image, and exactly its colour. When unchecked, the samples keep "
                               "their alpha.") );
    page->addKnob(target);
    _targetInputAlpha = target;
}

DeepImageConstPtr
DeepRecolor::renderDeep(const DeepRenderArgs& args)
{
    DeepImageConstPtr input = getDeepInput(0, args);

    if ( !input || isAborted(args) ) {
        return input;
    }
    ImagePtr colour = getImageInput(1, args);
    if ( !colour || isAborted(args) ) {
        return isAborted(args) ? DeepImageConstPtr() : input;
    }
    const bool targetAlpha = _targetInputAlpha.lock()->getValueAtTime(args.time);

    // The channels of the input, with R, G, B and A added if they are not there
    std::vector<std::string> channels = input->getChannels();
    static const char* const names[4] = { "R", "G", "B", "A" };
    int rgba[4];
    for (int c = 0; c < 4; ++c) {
        std::vector<std::string>::const_iterator found = std::find(channels.begin(), channels.end(), names[c]);
        if ( found == channels.end() ) {
            rgba[c] = (int)channels.size();
            channels.push_back(names[c]);
        } else {
            rgba[c] = (int)( found - channels.begin() );
        }
    }
    const int inAlpha = input->getAlphaIndex();
    const int inStride = input->getStride();
    const int inChannels = input->getChannelsCount();
    DeepImagePtr ret = std::make_shared<DeepImage>(args.roi, channels);
    const int stride = ret->getStride();
    std::vector<unsigned int> counts( (std::size_t)args.roi.width() * args.roi.height(), 0 );
    {
        std::size_t i = 0;
        for (int y = args.roi.y1; y < args.roi.y2; ++y) {
            for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
                counts[i] = (unsigned int)input->getSampleCount(x, y);
            }
        }
    }
    ret->allocate(counts);

    const int nComps = (int)colour->getComponentsCount();
    const RectI colourBounds = colour->getBounds();
    Image::ReadAccess acc( colour.get() );
    for (int y = args.roi.y1; y < args.roi.y2; ++y) {
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
        for (int x = args.roi.x1; x < args.roi.x2; ++x) {
            std::size_t count;
            const float* src = input->getSamples(x, y, &count);
            if (!count) {
                continue;
            }
            // the colour of the image at this pixel, transparent black outside it
            double pix[4] = { 0., 0., 0., 0. };
            const float* p = colourBounds.contains(x, y) ? (const float*)acc.pixelAt(x, y) : NULL;
            if (p) {
                if (nComps == 1) {
                    pix[3] = p[0];
                } else {
                    for (int c = 0; c < std::min(nComps, 4); ++c) {
                        pix[c] = p[c];
                    }
                    if (nComps < 4) {
                        pix[3] = 1.;
                    }
                }
            }
            const double imageAlpha = std::max( 0., std::min(1., pix[3]) );
            // the alpha of the samples flattened
            double transparency = 1.;
            for (std::size_t s = 0; s < count; ++s) {
                const double a = (inAlpha >= 0) ? std::max( 0., std::min( 1., (double)src[s * inStride + DeepImage::eFirstChannel + inAlpha] ) ) : 1.;
                transparency *= 1. - a;
            }
            const double deepAlpha = 1. - transparency;
            // the exponent that gives the samples the alpha of the image: (1 - a)^power
            double power = 1.;
            bool evenly = false; // the alpha cannot be reached by a power: each sample gets the same alpha
            if (targetAlpha) {
                if ( (deepAlpha <= 0.) || (deepAlpha >= 1.) || (imageAlpha >= 1.) ) {
                    evenly = (imageAlpha != deepAlpha);
                } else {
                    power = std::log1p(-imageAlpha) / std::log1p(-deepAlpha);
                }
            }
            // the colour of the image without its alpha; an image without alpha here only gives light
            const double unpremult = (imageAlpha > 0.) ? 1. / imageAlpha : 0.;
            float* dst = ret->getMutableSamples(x, y, &count);
            for (std::size_t s = 0; s < count; ++s, src += inStride, dst += stride) {
                dst[DeepImage::eFront] = src[DeepImage::eFront];
                dst[DeepImage::eBack] = src[DeepImage::eBack];
                std::copy(src + DeepImage::eFirstChannel, src + DeepImage::eFirstChannel + inChannels, dst + DeepImage::eFirstChannel);
                double a = (inAlpha >= 0) ? std::max( 0., std::min( 1., (double)src[DeepImage::eFirstChannel + inAlpha] ) ) : 1.;
                if (targetAlpha) {
                    if (evenly) {
                        a = (imageAlpha >= 1.) ? 1. : -std::expm1(std::log1p(-imageAlpha) / count);
                    } else if (power != 1.) {
                        a = (a >= 1.) ? 1. : -std::expm1( power * std::log1p(-a) );
                    }
                }
                dst[DeepImage::eFirstChannel + rgba[3]] = (float)a;
                for (int c = 0; c < 3; ++c) {
                    dst[DeepImage::eFirstChannel + rgba[c]] = (float)( (imageAlpha > 0.) ? pix[c] * unpremult * a : pix[c] / count );
                }
            }
        }
    }

    return ret;
} // DeepRecolor::renderDeep

std::string
DeepTransform::getPluginDescription() const
{
    return "Moves the samples. In the image, by the x and y of Translate rounded to whole pixels: the samples are not "
           "filtered. In depth: the depths are multiplied by Z scale, then the z of Translate is added.";
}

void
DeepTransform::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobDoublePtr translate = AppManager::createKnob<KnobDouble>(this, tr("Translate"), 3);

    translate->setName(kDeepTransformParamTranslate);
    for (int i = 0; i < 3; ++i) {
        translate->setDefaultValue(0., i);
    }
    translate->setHintToolTip( tr("x and y: pixels, rounded to whole pixels. z: added to the depths.") );
    page->addKnob(translate);
    _translate = translate;

    KnobDoublePtr zScale = AppManager::createKnob<KnobDouble>( this, tr("Z scale") );
    zScale->setName(kDeepTransformParamZScale);
    zScale->setDefaultValue(1.);
    zScale->setHintToolTip( tr("Multiplies the depths, before the translation.") );
    page->addKnob(zScale);
    _zScale = zScale;
}

void
DeepTransform::getPixelTranslation(double time,
                                   int* tx,
                                   int* ty) const
{
    KnobDoublePtr k = _translate.lock();

    *tx = (int)std::floor(k->getValueAtTime(time, 0) + 0.5);
    *ty = (int)std::floor(k->getValueAtTime(time, 1) + 0.5);
}

StatusEnum
DeepTransform::getRegionOfDefinition(U64 hash,
                                     double time,
                                     const RenderScale & scale,
                                     ViewIdx view,
                                     RectD* rod)
{
    const StatusEnum stat = DeepEffect::getRegionOfDefinition(hash, time, scale, view, rod);

    if (stat == eStatusFailed) {
        return stat;
    }
    int tx, ty;
    getPixelTranslation(time, &tx, &ty);
    rod->x1 += tx;
    rod->x2 += tx;
    rod->y1 += ty;
    rod->y2 += ty;

    return stat;
}

DeepImageConstPtr
DeepTransform::renderDeep(const DeepRenderArgs& args)
{
    int tx, ty;

    getPixelTranslation(args.time, &tx, &ty);
    const double tz = _translate.lock()->getValueAtTime(args.time, 2);
    const double zScale = _zScale.lock()->getValueAtTime(args.time);
    DeepRenderArgs inputArgs = args;
    inputArgs.roi.x1 -= tx;
    inputArgs.roi.x2 -= tx;
    inputArgs.roi.y1 -= ty;
    inputArgs.roi.y2 -= ty;
    DeepImageConstPtr input = getDeepInput(0, inputArgs);
    if ( !input || isAborted(args) ) {
        return input;
    }
    if ( (tx == 0) && (ty == 0) && (tz == 0.) && (zScale == 1.) ) {
        return input;
    }
    DeepImagePtr ret = std::make_shared<DeepImage>( args.roi, input->getChannels() );
    const int stride = ret->getStride();
    std::vector<unsigned int> counts( (std::size_t)args.roi.width() * args.roi.height(), 0 );
    {
        std::size_t i = 0;
        for (int y = args.roi.y1; y < args.roi.y2; ++y) {
            for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
                counts[i] = (unsigned int)input->getSampleCount(x - tx, y - ty);
            }
        }
    }
    ret->allocate(counts);
    for (int y = args.roi.y1; y < args.roi.y2; ++y) {
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
        for (int x = args.roi.x1; x < args.roi.x2; ++x) {
            std::size_t count;
            const float* src = input->getSamples(x - tx, y - ty, &count);
            if (!count) {
                continue;
            }
            float* dst = ret->getMutableSamples(x, y, &count);
            std::copy(src, src + count * stride, dst);
            for (std::size_t s = 0; s < count; ++s, dst += stride) {
                const float front = (float)(dst[DeepImage::eFront] * zScale + tz);
                const float back = (float)(dst[DeepImage::eBack] * zScale + tz);
                // a negative scale turns the sample around
                dst[DeepImage::eFront] = std::min(front, back);
                dst[DeepImage::eBack] = std::max(front, back);
            }
        }
    }
    if (zScale < 0.) {
        ret->sortSamples();
    }

    return ret;
} // DeepTransform::renderDeep

std::string
DeepFromImage::getPluginDescription() const
{
    return "Makes deep data from an image: each pixel whose alpha is not 0 gives one sample, at the depth read "
           "in the depth layer of the image (layer depth, channel Z, which holds 1 / distance), or at the depth of the Z parameter when "
           "Specify Z is checked. With Keep zero alpha every pixel gives a sample.";
}

void
DeepFromImage::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobBoolPtr premult = AppManager::createKnob<KnobBool>( this, tr("Premultiplied") );

    premult->setName(kDeepFromImageParamPremult);
    premult->setAnimationEnabled(false);
    premult->setDefaultValue(false);
    premult->setHintToolTip( tr("Check it when the colour of the image is already multiplied by its alpha. When unchecked, "
                                "the colour is multiplied by the alpha: the samples of deep data are premultiplied.") );
    page->addKnob(premult);
    _premult = premult;

    KnobBoolPtr keepZeroAlpha = AppManager::createKnob<KnobBool>( this, tr("Keep zero alpha") );
    keepZeroAlpha->setName(kDeepFromImageParamKeepZeroAlpha);
    keepZeroAlpha->setAnimationEnabled(false);
    keepZeroAlpha->setDefaultValue(false);
    keepZeroAlpha->setHintToolTip( tr("When checked, the pixels whose alpha is 0 give a sample too. When unchecked they "
                                      "give none, whatever their colour.") );
    page->addKnob(keepZeroAlpha);
    _keepZeroAlpha = keepZeroAlpha;

    KnobBoolPtr setZ = AppManager::createKnob<KnobBool>( this, tr("Specify Z") );
    setZ->setName(kDeepFromImageParamSetZ);
    setZ->setAnimationEnabled(false);
    setZ->setDefaultValue(false);
    setZ->setAddNewLine(false);
    setZ->setHintToolTip( tr("When checked, all the samples are at the depth Z. When unchecked, the depth of a sample "
                             "is 1 / the value of the depth layer of the image (infinitely far where it is 0, or if the image has none).") );
    page->addKnob(setZ);
    _setZ = setZ;

    KnobDoublePtr z = AppManager::createKnob<KnobDouble>( this, tr("Z") );
    z->setName(kDeepFromImageParamZ);
    z->setDefaultValue(0.);
    z->setHintToolTip( tr("The depth of the samples when Specify Z is checked.") );
    page->addKnob(z);
    _z = z;
}

DeepImageConstPtr
DeepFromImage::renderDeep(const DeepRenderArgs& args)
{
    static const char* const names[4] = { "R", "G", "B", "A" };
    const std::vector<std::string> channels(names, names + 4);
    const bool setZ = _setZ.lock()->getValueAtTime(args.time);
    const float z = (float)_z.lock()->getValueAtTime(args.time);
    const bool premult = _premult.lock()->getValueAtTime(args.time);
    const bool keepZeroAlpha = _keepZeroAlpha.lock()->getValueAtTime(args.time);
    ImagePtr colour = getImageInput(0, args);

    if ( isAborted(args) ) {
        return DeepImageConstPtr();
    }
    DeepImagePtr ret = std::make_shared<DeepImage>(args.roi, channels);
    if (!colour) {
        return ret;
    }
    ImagePtr depth;
    if (!setZ) {
        // the layer "depth" (one channel, Z) of the input, if it has one
        std::list<ImagePlaneDesc> layers;
        getAvailableLayers(args.time, args.view, 0, &layers);
        for (std::list<ImagePlaneDesc>::const_iterator it = layers.begin(); it != layers.end(); ++it) {
            const std::vector<std::string>& layerChannels = it->getChannels();
            if ( !it->isColorPlane() && (layerChannels.size() == 1) && ( (layerChannels[0] == "Z") || (layerChannels[0] == "z") ) ) {
                depth = getImageInput(0, args, &*it);
                break;
            }
        }
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
    }

    const int nComps = (int)colour->getComponentsCount();
    const RectI colourBounds = colour->getBounds();
    const RectI depthBounds = depth ? depth->getBounds() : RectI();
    Image::ReadAccess colourAcc( colour.get() );
    std::unique_ptr<Image::ReadAccess> depthAcc;
    if (depth) {
        depthAcc.reset( new Image::ReadAccess( depth.get() ) );
    }

    // The value of each pixel, RGBA: an image with one component is an alpha, with three it is opaque
    std::vector<float> pixels( (std::size_t)args.roi.width() * args.roi.height() * 4, 0.f );
    std::vector<unsigned int> counts( (std::size_t)args.roi.width() * args.roi.height(), 0 );
    std::size_t i = 0;
    for (int y = args.roi.y1; y < args.roi.y2; ++y) {
        for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
            if ( !colourBounds.contains(x, y) ) {
                continue;
            }
            const float* src = (const float*)colourAcc.pixelAt(x, y);
            if (!src) {
                continue;
            }
            float* rgba = &pixels[i * 4];
            if (nComps == 1) {
                rgba[3] = src[0];
            } else {
                for (int c = 0; c < std::min(nComps, 4); ++c) {
                    rgba[c] = src[c];
                }
                if (nComps < 4) {
                    rgba[3] = 1.f;
                }
            }
            if (!premult) {
                rgba[0] *= rgba[3];
                rgba[1] *= rgba[3];
                rgba[2] *= rgba[3];
            }
            // as the reference: a sample where the alpha is not 0 (a colour without alpha gives none)
            counts[i] = ( keepZeroAlpha || (rgba[3] != 0.f) ) ? 1 : 0;
        }
    }
    ret->allocate(counts);
    i = 0;
    for (int y = args.roi.y1; y < args.roi.y2; ++y) {
        for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
            if (!counts[i]) {
                continue;
            }
            std::size_t n;
            float* sample = ret->getMutableSamples(x, y, &n);
            float pixelZ = z;
            if (!setZ) {
                const float* d = ( depthAcc && depthBounds.contains(x, y) ) ? (const float*)depthAcc->pixelAt(x, y) : NULL;
                // As the reference (repro/nuke_lab/deep_lab7.py): the depth layer holds 1 / distance, the
                // convention of the depth of a flat image. 0, or no depth layer: infinitely far.
                const float inverse = d ? d[0] : 0.f;
                pixelZ = (inverse != 0.f) ? 1.f / inverse : std::numeric_limits<float>::infinity();
            }
            sample[DeepImage::eFront] = sample[DeepImage::eBack] = pixelZ;
            for (int c = 0; c < 4; ++c) {
                sample[DeepImage::eFirstChannel + c] = pixels[i * 4 + c];
            }
        }
    }

    return ret;
} // DeepFromImage::renderDeep

std::string
DeepMerge::getPluginDescription() const
{
    return "Merges the samples of deep data.\n"
           "- combine: the result has all the samples of both inputs.\n"
           "- holdout: the result has the samples of B, each one made darker by the samples of A that are in front of it. "
           "The samples of A themselves are not in the result.\n"
           "- plus: the result has all the samples of both inputs, and the samples that fill the same range of depth "
           "are added.\n"
           "The samples that have a thickness are split where a sample of the other input starts or ends.";
}

void
DeepMerge::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobChoicePtr operation = AppManager::createKnob<KnobChoice>( this, tr("Operation") );

    operation->setName(kDeepMergeParamOperation);
    operation->setAnimationEnabled(false);
    {
        std::vector<ChoiceOption> choices;
        choices.push_back( ChoiceOption("combine", "", tr("All the samples of A and B.").toStdString() ) );
        choices.push_back( ChoiceOption("holdout", "", tr("The samples of B, held out by the samples of A in front of them.").toStdString() ) );
        choices.push_back( ChoiceOption("plus", "", tr("All the samples of A and B; the samples that fill the same range of depth are added.").toStdString() ) );
        operation->populateChoices(choices);
    }
    operation->setDefaultValue(0);
    page->addKnob(operation);
    _operation = operation;

    KnobBoolPtr dropHidden = AppManager::createKnob<KnobBool>( this, tr("Drop hidden samples") );
    dropHidden->setName(kDeepMergeParamDropHidden);
    dropHidden->setAnimationEnabled(false);
    dropHidden->setDefaultValue(false);
    dropHidden->setHintToolTip( tr("With combine and plus: the samples that start behind the nearest opaque sample of the "
                                   "pixel are left out of the result.") );
    page->addKnob(dropHidden);
    _dropHidden = dropHidden;

    KnobBoolPtr volumetricHoldout = AppManager::createKnob<KnobBool>( this, tr("Volumetric holdout") );
    volumetricHoldout->setName(kDeepMergeParamVolumetricHoldout);
    volumetricHoldout->setAnimationEnabled(false);
    volumetricHoldout->setDefaultValue(false);
    volumetricHoldout->setHintToolTip( tr("With holdout: the samples of B are kept as they are, and the samples of A are "
                                          "added to the result in black, with their alpha. The result is held out once "
                                          "it is flattened, and can still be merged with other deep data.") );
    page->addKnob(volumetricHoldout);
    _volumetricHoldout = volumetricHoldout;

    KnobBoolPtr legacy = AppManager::createKnob<KnobBool>( this, tr("Legacy") );
    legacy->setName(kDeepMergeParamLegacy);
    legacy->setAnimationEnabled(false);
    legacy->setDefaultValue(false);
    legacy->setHintToolTip( tr("The behaviour of the first version of the node, for old projects: no sample is merged "
                               "with another one, combine does not split the samples, and in a holdout a sample of B "
                               "is not held out by a sample of A at the same depth, and only in part by a volume of A "
                               "that it is in.") );
    page->addKnob(legacy);
    _legacy = legacy;
}

DeepImageConstPtr
DeepMerge::renderDeep(const DeepRenderArgs& args)
{
    KnobChoicePtr operationKnob = _operation.lock();
    const int operationIndex = operationKnob ? operationKnob->getValueAtTime(args.time) : 0;
    const DeepMergeOperationEnum operation = (operationIndex == 1) ? eDeepMergeHoldout : ( (operationIndex == 2) ? eDeepMergePlus : eDeepMergeCombine );
    DeepMergeOptions options;

    options.operation = operation;
    options.dropHidden = _dropHidden.lock()->getValueAtTime(args.time);
    options.volumetricHoldout = _volumetricHoldout.lock()->getValueAtTime(args.time);
    options.legacy = _legacy.lock()->getValueAtTime(args.time);
    std::vector<DeepImageConstPtr> inputs;

    for (int i = 0; i < getNInputs(); ++i) {
        inputs.push_back( getDeepInput(i, args) );
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
    }
    if (!inputs[0]) {
        if (operation == eDeepMergeHoldout) {
            // nothing to hold out
            return std::make_shared<DeepImage>( args.roi, std::vector<std::string>() );
        }
    }

    // also with one input: its own samples may have to be split, merged or dropped
    return DeepOps::merge(inputs, args.roi, options);
}

std::string
DeepHoldout::getPluginDescription() const
{
    return "What the Main input gives in the picture of both inputs: its samples, hidden by the samples of the Holdout "
           "input that are in front of them. The samples of Holdout are not in the result. A volume of Main and a "
           "volume of Holdout that fill the same depths share them according to their densities, and a surface of "
           "Holdout at the depth of a surface of Main does not hide it. The samples are written so that the "
           "flattened result is that picture: use the image of the node, or merge it over the flattened holdout.\n"
           "With Compute occluded samples each sample of Main is instead multiplied by the transparency of the "
           "samples of Holdout that start at its depth or nearer.";
}

void
DeepHoldout::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobBoolPtr occluded = AppManager::createKnob<KnobBool>( this, tr("Compute occluded samples") );

    occluded->setName(kDeepHoldoutParamOccluded);
    occluded->setAnimationEnabled(false);
    occluded->setDefaultValue(false);
    occluded->setHintToolTip( tr("When checked, each sample of Main is made darker by the samples of Holdout that start "
                                 "at its depth or nearer, and is not changed by the other samples of Main.") );
    page->addKnob(occluded);
    _occluded = occluded;
}

namespace {
// A sample of the main input or of the holdout, or a part of one between two depths
struct HoldoutPiece
{
    double front, back, alpha;
    double ratio; // of the values of the sample that the piece has
    const float* values; // the sample of the main input, NULL for a piece of the holdout
};

bool
holdoutPieceOrder(const HoldoutPiece& a,
                  const HoldoutPiece& b)
{
    if (a.front != b.front) {
        return a.front < b.front;
    }

    return a.back < b.back;
}

// -log of the transparency, for the share of a volume in the depths that it fills with others
double
holdoutDensity(double alpha)
{
    return -std::log( std::max(1e-30, 1. - alpha) );
}

// Adds to pieces the sample cut at the depths of bounds (sorted) that are inside it.
void
holdoutSplit(double front,
             double back,
             double alpha,
             const float* values,
             const std::vector<double>& bounds,
             std::vector<HoldoutPiece>* pieces)
{
    alpha = std::max( 0., std::min(1., alpha) );
    HoldoutPiece piece = { front, back, alpha, 1., values };
    if (back <= front) {
        piece.back = front;
        pieces->push_back(piece);

        return;
    }
    double from = front;
    std::vector<double>::const_iterator it = std::upper_bound(bounds.begin(), bounds.end(), front);
    for (;; ++it) {
        const double to = ( it == bounds.end() || (*it >= back) ) ? back : *it;
        const double part = (to - from) / (back - front);
        piece.front = from;
        piece.back = to;
        if (alpha >= 1.) {
            piece.alpha = 1.;
            piece.ratio = 1.;
        } else if (alpha <= 0.) {
            piece.alpha = 0.;
            piece.ratio = part;
        } else {
            piece.alpha = -std::expm1( part * std::log1p(-alpha) );
            piece.ratio = piece.alpha / alpha;
        }
        pieces->push_back(piece);
        if (to >= back) {
            break;
        }
        from = to;
    }
}
} // anon

DeepImageConstPtr
DeepHoldout::renderDeep(const DeepRenderArgs& args)
{
    DeepImageConstPtr main = getDeepInput(0, args);

    if ( isAborted(args) ) {
        return DeepImageConstPtr();
    }
    if (!main) {
        return std::make_shared<DeepImage>( args.roi, std::vector<std::string>() );
    }
    DeepImageConstPtr holder = getDeepInput(1, args);
    if ( isAborted(args) ) {
        return DeepImageConstPtr();
    }
    if ( !holder || (holder->getAlphaIndex() < 0) ) {
        return main;
    }
    // As the reference (measured, see repro/nuke_lab/deep_lab5.py). The samples are cut at the depths where
    // another one starts or ends. Then:
    // - by default the result is what the main input gives in the picture of both inputs: a piece is hidden by
    //   what is in front of it in both inputs; a volume of the main input shares the depths that it fills with a
    //   volume of the holdout according to their densities; a surface of the holdout does not hide a surface of
    //   the main input at the same depth. The samples are written so that, flattened, they give that picture.
    // - with Compute occluded samples each piece of the main input is multiplied by the transparency of the
    //   pieces of the holdout that start at its depth or nearer, and nothing else: flattened, a piece hides
    //   the next ones by what is left of it. The holdout stops at the first opaque sample of the main input.
    const bool occluded = _occluded.lock()->getValueAtTime(args.time);
    const int stride = main->getStride();
    const int nChannels = stride - DeepImage::eFirstChannel;
    const int alphaIndex = main->getAlphaIndex();
    const int holderAlpha = DeepImage::eFirstChannel + holder->getAlphaIndex();
    const int holderStride = holder->getStride();
    const std::size_t nPixels = (std::size_t)args.roi.width() * args.roi.height();
    std::vector<unsigned int> counts(nPixels, 0);
    std::vector<std::size_t> starts(nPixels + 1, 0);
    std::vector<float> out;
    std::vector<HoldoutPiece> pieces;
    std::vector<double> bounds;
    std::vector<double> sum(nChannels);
    std::size_t i = 0;

    for (int y = args.roi.y1; y < args.roi.y2; ++y) {
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
        for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
            starts[i] = out.size();
            std::size_t count, holderCount;
            const float* src = main->getSamples(x, y, &count);
            if (!count) {
                continue;
            }
            const float* hold = holder->getSamples(x, y, &holderCount);
            if (!holderCount) {
                out.insert(out.end(), src, src + count * stride);
                counts[i] = (unsigned int)count;
                continue;
            }
            double opaqueAt = std::numeric_limits<double>::infinity();
            bounds.clear();
            for (std::size_t s = 0; s < count; ++s) {
                const float* p = src + s * stride;
                bounds.push_back(p[DeepImage::eFront]);
                bounds.push_back( std::max(p[DeepImage::eFront], p[DeepImage::eBack]) );
                if ( occluded && (alphaIndex >= 0) && (p[DeepImage::eFirstChannel + alphaIndex] >= 1.f) ) {
                    opaqueAt = std::min(opaqueAt, (double)p[DeepImage::eFront]);
                }
            }
            for (std::size_t s = 0; s < holderCount; ++s) {
                const float* p = hold + s * holderStride;
                if (p[DeepImage::eFront] < opaqueAt) {
                    bounds.push_back(p[DeepImage::eFront]);
                    bounds.push_back( std::min( opaqueAt, (double)std::max(p[DeepImage::eFront], p[DeepImage::eBack]) ) );
                }
            }
            std::sort( bounds.begin(), bounds.end() );
            bounds.erase( std::unique( bounds.begin(), bounds.end() ), bounds.end() );
            pieces.clear();
            for (std::size_t s = 0; s < count; ++s) {
                const float* p = src + s * stride;
                holdoutSplit(p[DeepImage::eFront], p[DeepImage::eBack], (alphaIndex >= 0) ? p[DeepImage::eFirstChannel + alphaIndex] : 0., p, bounds, &pieces);
            }
            for (std::size_t s = 0; s < holderCount; ++s) {
                const float* p = hold + s * holderStride;
                const double front = p[DeepImage::eFront];
                double back = std::max(p[DeepImage::eFront], p[DeepImage::eBack]);
                double alpha = std::max( 0., std::min( 1., (double)p[holderAlpha] ) );
                if ( (front >= opaqueAt) || (alpha <= 0.) ) {
                    continue;
                }
                if (back > opaqueAt) {
                    // only the part in front of the opaque sample
                    if (alpha < 1.) {
                        alpha = -std::expm1( (opaqueAt - front) / (back - front) * std::log1p(-alpha) );
                    }
                    back = opaqueAt;
                }
                holdoutSplit(front, back, alpha, NULL, bounds, &pieces);
            }
            std::stable_sort(pieces.begin(), pieces.end(), holdoutPieceOrder);

            double mainThrough = 1.; // what the pieces of the main input in front let through
            double holderThrough = 1.; // the same for the holdout
            double given = 0.; // the alpha of the picture so far
            std::size_t g = 0;
            while ( g < pieces.size() ) {
                std::size_t end = g + 1;
                while ( ( end < pieces.size() ) && (pieces[end].front == pieces[g].front) && (pieces[end].back == pieces[g].back) ) {
                    ++end;
                }
                const bool surface = (pieces[g].back <= pieces[g].front);
                double holderHere = 1.;
                double density = 0.;
                bool hasMain = false;
                for (std::size_t k = g; k < end; ++k) {
                    if (pieces[k].values) {
                        hasMain = true;
                    } else {
                        holderHere *= 1. - pieces[k].alpha;
                    }
                    density += holdoutDensity(pieces[k].alpha);
                }
                if (hasMain && surface) {
                    double holding = holderThrough;
                    if (occluded) {
                        // also the holdout at this depth: its surfaces, and its volumes that start here
                        holding *= holderHere;
                        for (std::size_t k = end; k < pieces.size() && pieces[k].front == pieces[g].front; ++k) {
                            if (!pieces[k].values) {
                                holding *= 1. - pieces[k].alpha;
                            }
                        }
                    }
                    for (std::size_t k = g; k < end; ++k) {
                        if (!pieces[k].values) {
                            continue;
                        }
                        double factor = holding;
                        if (!occluded) {
                            factor *= mainThrough;
                            if (given >= 1. - 1e-9) {
                                break;
                            }
                            factor /= 1. - given;
                            given += pieces[k].alpha * holding * mainThrough;
                            mainThrough *= 1. - pieces[k].alpha;
                        }
                        const std::size_t at = out.size();
                        out.resize(at + stride);
                        out[at + DeepImage::eFront] = (float)pieces[k].front;
                        out[at + DeepImage::eBack] = (float)pieces[k].back;
                        for (int c = 0; c < nChannels; ++c) {
                            out[at + DeepImage::eFirstChannel + c] = (float)(pieces[k].values[DeepImage::eFirstChannel + c] * factor);
                        }
                        ++counts[i];
                    }
                } else if (hasMain) {
                    // a volume: the pieces of the main input here make one sample, their share of these depths
                    double together = 1.;
                    for (std::size_t k = g; k < end; ++k) {
                        together *= 1. - pieces[k].alpha;
                    }
                    std::fill(sum.begin(), sum.end(), 0.);
                    double mainHere = 1.;
                    for (std::size_t k = g; k < end; ++k) {
                        if (!pieces[k].values) {
                            continue;
                        }
                        mainHere *= 1. - pieces[k].alpha;
                        // what the values of the sample become: its part in the piece, then the share of the piece
                        double share = 1.;
                        if (density > 0.) {
                            const double perAlpha = (pieces[k].alpha > 1e-12) ? holdoutDensity(pieces[k].alpha) / pieces[k].alpha : 1.;
                            share = (1. - together) / density * perAlpha;
                        }
                        for (int c = 0; c < nChannels; ++c) {
                            sum[c] += pieces[k].values[DeepImage::eFirstChannel + c] * pieces[k].ratio * share;
                        }
                    }
                    double factor = holderThrough;
                    bool write = true;
                    if (!occluded) {
                        factor *= mainThrough;
                        if (given >= 1. - 1e-9) {
                            write = false;
                        } else {
                            const double left = 1. - given;
                            if (alphaIndex >= 0) {
                                given += sum[alphaIndex] * factor;
                            }
                            factor /= left;
                        }
                        mainThrough *= mainHere;
                    }
                    if (write) {
                        const std::size_t at = out.size();
                        out.resize(at + stride);
                        out[at + DeepImage::eFront] = (float)pieces[g].front;
                        out[at + DeepImage::eBack] = (float)pieces[g].back;
                        for (int c = 0; c < nChannels; ++c) {
                            out[at + DeepImage::eFirstChannel + c] = (float)(sum[c] * factor);
                        }
                        ++counts[i];
                    }
                }
                holderThrough *= holderHere;
                g = end;
            }
        }
    }
    starts[nPixels] = out.size();

    DeepImagePtr ret = std::make_shared<DeepImage>( args.roi, main->getChannels() );
    ret->allocate(counts);
    i = 0;
    for (int y = args.roi.y1; y < args.roi.y2; ++y) {
        for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
            if (counts[i]) {
                std::size_t count;
                float* dst = ret->getMutableSamples(x, y, &count);
                std::copy(out.begin() + starts[i], out.begin() + starts[i + 1], dst);
            }
        }
    }

    return ret;
} // DeepHoldout::renderDeep

std::string
DeepColorCorrect::getPluginDescription() const
{
    return "Colour correction of deep data: saturation, contrast, gamma, gain and offset, for all the values (Master) "
           "and for the shadows, the midtones and the highlights, which are told by the luminance.\n"
           "The correction is made on the picture, not on each sample alone: in each pixel the samples are "
           "composited from the farthest to the nearest, the picture that each sample adds is corrected "
           "(unpremultiplied), and the sample gets the difference with what was behind it. The samples flattened are "
           "then the flattened input with the same correction. With Deoverlap the samples that overlap in depth are "
           "first split and merged.\n"
           "With Legacy each sample is corrected alone, on its premultiplied values, and the alpha is never changed: "
           "the first version of the node.";
}

void
DeepColorCorrect::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    static const char* const channelNames[4] = { "R", "G", "B", "A" };

    for (int c = 0; c < 4; ++c) {
        KnobBoolPtr process = AppManager::createKnob<KnobBool>( this, tr(channelNames[c]) );
        process->setName(std::string("process") + channelNames[c]);
        process->setAnimationEnabled(false);
        process->setDefaultValue(c < 3);
        process->setAddNewLine(c == 3);
        process->setHintToolTip( tr("Corrects this channel.") );
        page->addKnob(process);
        _process[c] = process;
    }
    static const char* const groupNames[eGroupCount] = { "Master", "Shadows", "Midtones", "Highlights" };
    static const char* const controlNames[eControlCount] = { "Saturation", "Contrast", "Gamma", "Gain", "Offset" };
    for (int g = 0; g < eGroupCount; ++g) {
        for (int k = 0; k < eControlCount; ++k) {
            KnobColorPtr control = AppManager::createKnob<KnobColor>(this, tr( (std::string(groupNames[g]) + " " + controlNames[k]).c_str() ), 4);
            control->setName(std::string(groupNames[g]) + controlNames[k]);
            for (int c = 0; c < 4; ++c) {
                control->setDefaultValue( (k == eOffset) ? 0. : 1., c );
            }
            page->addKnob(control);
            _controls[g][k] = control;
        }
    }
    KnobDoublePtr mix = AppManager::createKnob<KnobDouble>( this, tr("Mix") );
    mix->setName(kDeepColorCorrectParamMix);
    mix->setDefaultValue(1.);
    mix->setMinimum(0.);
    mix->setMaximum(1.);
    mix->setHintToolTip( tr("0: the input, 1: the corrected samples.") );
    page->addKnob(mix);
    _mix = mix;

    KnobBoolPtr limitZ = AppManager::createKnob<KnobBool>( this, tr("Limit Z") );
    limitZ->setName(kDeepColorCorrectParamLimitZ);
    limitZ->setAnimationEnabled(false);
    limitZ->setDefaultValue(false);
    limitZ->setHintToolTip( tr("Corrects only the samples in the range of depth of Z map.") );
    page->addKnob(limitZ);
    _limitZ = limitZ;

    // (two parameters of two values: the Python API has no parameter of four numbers)
    KnobDoublePtr zmapIn = AppManager::createKnob<KnobDouble>(this, tr("Z map in"), 2);
    zmapIn->setName(kDeepColorCorrectParamZMapIn);
    zmapIn->setDefaultValue(0., 0);
    zmapIn->setDefaultValue(1., 1);
    zmapIn->setHintToolTip( tr("Two depths A B: no correction for a sample whose front is nearer than A, all of it "
                               "from B on, and a part of it in between.") );
    page->addKnob(zmapIn);
    _zmapIn = zmapIn;

    KnobDoublePtr zmapOut = AppManager::createKnob<KnobDouble>(this, tr("Z map out"), 2);
    zmapOut->setName(kDeepColorCorrectParamZMapOut);
    zmapOut->setDefaultValue(1., 0);
    zmapOut->setDefaultValue(1., 1);
    zmapOut->setHintToolTip( tr("Two depths C D: all the correction for a sample whose front is not farther than C, "
                                "none farther than D, and a part of it in between.") );
    page->addKnob(zmapOut);
    _zmapOut = zmapOut;

    KnobBoolPtr deoverlap = AppManager::createKnob<KnobBool>( this, tr("Deoverlap") );
    deoverlap->setName(kDeepColorCorrectParamDeoverlap);
    deoverlap->setAnimationEnabled(false);
    deoverlap->setDefaultValue(true);
    deoverlap->setHintToolTip( tr("The samples that overlap in depth are split where another one starts or ends, and "
                                  "the parts that fill the same depths are merged, before the correction.") );
    page->addKnob(deoverlap);
    _deoverlap = deoverlap;

    KnobBoolPtr legacy = AppManager::createKnob<KnobBool>( this, tr("Legacy") );
    legacy->setName(kDeepColorCorrectParamLegacy);
    legacy->setAnimationEnabled(false);
    legacy->setDefaultValue(false);
    legacy->setHintToolTip( tr("The first version of the node: each sample is corrected alone, on its premultiplied "
                               "values; the alpha is not changed and the samples are not split.") );
    page->addKnob(legacy);
    _legacy = legacy;
} // DeepColorCorrect::initializeKnobs

namespace {
// The colour correction of the reference's ColorCorrect on one value of each channel (see the ColorCorrect plug-in
// of openfx-misc, which is compared with it): the shadows, midtones and highlights corrections weighted by the
// luminance of the input, then the master correction.
struct DeepCCSettings
{
    double v[DeepColorCorrect::eGroupCount][DeepColorCorrect::eControlCount][4];
    bool process[4];
    bool identity[DeepColorCorrect::eGroupCount];
};

double
deepCCLuminance(const double* c)
{
    return 0.2125 * c[0] + 0.7154 * c[1] + 0.0721 * c[2];
}

double
deepCCSmooth(double x)
{
    x = std::max( 0., std::min(1., x) );

    return x * x * (3. - 2. * x);
}

double
deepCCContrastGamma(double v,
                    double contrast,
                    double gamma,
                    double pivot)
{
    if ( (v == 0.) || ( (contrast == 1.) && (gamma == 1.) ) ) {
        return v;
    }
    const double exponent = (gamma == 0.) ? 0. : 1. / ( (gamma > 0. && gamma < 0.001) ? 0.001 : gamma );
    if (v > 0.) {
        if (contrast != 1.) {
            v = std::pow(v / pivot, contrast) * pivot;
        }

        return std::pow(v, exponent);
    }

    return v * std::pow(std::pow(pivot, 1. - contrast), exponent);
}

// One set of controls on c. 'range' is a tone range or -1 for the master alone. Measured in the reference
// (repro/nuke_lab/cc_combo_lab.py): a range does not come before the master, it is combined with it. The saturations,
// the gammas and the gains are multiplied, the offsets are added, and the contrast of the range (around its own
// pivot) comes before the contrast of the master (around 0.18).
void
deepCCGroup(const DeepCCSettings& s,
            int range,
            double* c)
{
    // the value that the contrast does not change: each range has its own
    static const double pivots[DeepColorCorrect::eGroupCount] = { 0.18, 0.04, 0.18, 0.65 };
    const int m = DeepColorCorrect::eMaster;
    const bool withRange = (range >= 0) && !s.identity[range];

    if (s.identity[m] && !withRange) {
        return;
    }
    const double l = deepCCLuminance(c);
    for (int i = 0; i < 4; ++i) {
        if (!s.process[i]) {
            continue;
        }
        double sat = s.v[m][DeepColorCorrect::eSaturation][i];
        double gamma = s.v[m][DeepColorCorrect::eGamma][i];
        double gain = s.v[m][DeepColorCorrect::eGain][i];
        double offset = s.v[m][DeepColorCorrect::eOffset][i];
        double v = c[i];
        if (withRange) {
            sat *= s.v[range][DeepColorCorrect::eSaturation][i];
            gamma *= s.v[range][DeepColorCorrect::eGamma][i];
            gain *= s.v[range][DeepColorCorrect::eGain][i];
            offset += s.v[range][DeepColorCorrect::eOffset][i];
        }
        if (i < 3) {
            v = (1. - sat) * l + sat * v;
        }
        if (withRange) {
            v = deepCCContrastGamma(v, s.v[range][DeepColorCorrect::eContrast][i], 1., pivots[range]);
        }
        v = deepCCContrastGamma(v, s.v[m][DeepColorCorrect::eContrast][i], gamma, pivots[m]);
        c[i] = v * gain + offset;
    }
}

// c: r, g, b (not premultiplied in the new version) and the alpha
void
deepCC(const DeepCCSettings& s,
       double* c)
{
    if (s.identity[DeepColorCorrect::eShadows] && s.identity[DeepColorCorrect::eMidtones] && s.identity[DeepColorCorrect::eHighlights]) {
        deepCCGroup(s, -1, c);

        return;
    }
    const double l = deepCCLuminance(c);
    const double shadows = 1. - deepCCSmooth(l / 0.09);
    const double highlights = deepCCSmooth( (l - 0.5) / 0.5 );
    const double weights[3] = { shadows, 1. - shadows - highlights, highlights };
    double out[4] = { 0., 0., 0., 0. };
    for (int g = 0; g < 3; ++g) {
        if (weights[g] == 0.) {
            continue;
        }
        double t[4] = { c[0], c[1], c[2], c[3] };
        deepCCGroup(s, DeepColorCorrect::eShadows + g, t);
        for (int i = 0; i < 4; ++i) {
            out[i] += weights[g] * t[i];
        }
    }
    for (int i = 0; i < 4; ++i) {
        if (s.process[i]) {
            c[i] = out[i];
        }
    }
}
} // anon

DeepImageConstPtr
DeepColorCorrect::renderDeep(const DeepRenderArgs& args)
{
    DeepImageConstPtr input = getDeepInput(0, args);

    if ( !input || isAborted(args) ) {
        return input;
    }
    DeepCCSettings settings;
    bool nothing = true;
    for (int g = 0; g < eGroupCount; ++g) {
        settings.identity[g] = true;
        for (int k = 0; k < eControlCount; ++k) {
            KnobColorPtr knob = _controls[g][k].lock();
            for (int c = 0; c < 4; ++c) {
                settings.v[g][k][c] = knob->getValueAtTime(args.time, c);
            }
        }
    }
    const bool legacy = _legacy.lock()->getValueAtTime(args.time);
    for (int c = 0; c < 4; ++c) {
        settings.process[c] = _process[c].lock()->getValueAtTime(args.time);
    }
    if (legacy) {
        // the first version corrects the colour, never the alpha
        settings.process[0] = settings.process[1] = settings.process[2] = true;
        settings.process[3] = false;
    }
    for (int g = 0; g < eGroupCount; ++g) {
        for (int k = 0; k < eControlCount; ++k) {
            for (int c = 0; c < 4; ++c) {
                if ( settings.process[c] && ( settings.v[g][k][c] != ( (k == eOffset) ? 0. : 1. ) ) && ( (k != eSaturation) || (c < 3) ) ) {
                    settings.identity[g] = false;
                    nothing = false;
                }
            }
        }
    }
    const double mix = _mix.lock()->getValueAtTime(args.time);
    if ( nothing || (mix == 0.) ) {
        return input;
    }
    const bool limitZ = _limitZ.lock()->getValueAtTime(args.time);
    double zmap[4] = { 0., 0., 0., 0. };
    for (int i = 0; i < 4; ++i) {
        zmap[i] = (i < 2) ? _zmapIn.lock()->getValueAtTime(args.time, i) : _zmapOut.lock()->getValueAtTime(args.time, i - 2);
    }
    if ( !legacy && _deoverlap.lock()->getValueAtTime(args.time) ) {
        // split the samples that overlap and merge the parts of the same range, as a merge of one input does
        std::vector<DeepImageConstPtr> one(1, input);
        input = DeepOps::merge( one, args.roi, DeepMergeOptions() );
        if ( !input || isAborted(args) ) {
            return DeepImageConstPtr();
        }
    }
    static const char* const names[3] = { "R", "G", "B" };
    int rgb[3];
    for (int c = 0; c < 3; ++c) {
        rgb[c] = input->getChannelIndex(names[c]);
    }
    const int alphaIndex = input->getAlphaIndex();
    const int stride = input->getStride();
    DeepImagePtr ret = std::make_shared<DeepImage>( args.roi, input->getChannels() );
    std::vector<unsigned int> counts( (std::size_t)args.roi.width() * args.roi.height(), 0 );
    {
        std::size_t i = 0;
        for (int y = args.roi.y1; y < args.roi.y2; ++y) {
            for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
                counts[i] = (unsigned int)input->getSampleCount(x, y);
            }
        }
    }
    ret->allocate(counts);

    std::vector<double> corrected; // per sample: r, g, b, a
    for (int y = args.roi.y1; y < args.roi.y2; ++y) {
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
        for (int x = args.roi.x1; x < args.roi.x2; ++x) {
            std::size_t count;
            const float* src = input->getSamples(x, y, &count);
            if (!count) {
                continue;
            }
            float* dst = ret->getMutableSamples(x, y, &count);
            std::copy(src, src + count * stride, dst);
            corrected.assign(count * 4, 0.);
            if (legacy) {
                for (std::size_t s = 0; s < count; ++s) {
                    const float* p = src + s * stride + DeepImage::eFirstChannel;
                    double* c = &corrected[s * 4];
                    for (int i = 0; i < 3; ++i) {
                        c[i] = (rgb[i] >= 0) ? p[rgb[i]] : 0.;
                    }
                    c[3] = (alphaIndex >= 0) ? p[alphaIndex] : 1.;
                    deepCC(settings, c);
                }
            } else {
                // from the farthest sample: what the samples from this one on give (behind), corrected
                double behind[4] = { 0., 0., 0., 0. };
                double behindCorrected[4] = { 0., 0., 0., 0. };
                for (std::size_t n = count; n > 0; --n) {
                    const std::size_t s = n - 1;
                    const float* p = src + s * stride + DeepImage::eFirstChannel;
                    const double a = (alphaIndex >= 0) ? std::max( 0., std::min( 1., (double)p[alphaIndex] ) ) : 1.;
                    double here[4];
                    for (int i = 0; i < 3; ++i) {
                        here[i] = ( (rgb[i] >= 0) ? p[rgb[i]] : 0. ) + (1. - a) * behind[i];
                    }
                    here[3] = a + (1. - a) * behind[3];
                    double c[4] = { here[0], here[1], here[2], here[3] };
                    if (here[3] > 0.) {
                        for (int i = 0; i < 3; ++i) {
                            c[i] /= here[3];
                        }
                    }
                    const double alphaBefore = c[3];
                    deepCC(settings, c);
                    c[3] = alphaBefore; // the alpha is corrected below, for the pixel as a whole
                    if (here[3] > 0.) {
                        for (int i = 0; i < 3; ++i) {
                            c[i] *= here[3];
                        }
                    }
                    double* out = &corrected[s * 4];
                    for (int i = 0; i < 3; ++i) {
                        out[i] = c[i] - (1. - a) * behindCorrected[i];
                        behind[i] = here[i];
                        behindCorrected[i] = c[i];
                    }
                    out[3] = a;
                    behind[3] = here[3];
                }
                if ( settings.process[3] && (alphaIndex >= 0) ) {
                    // The alpha of the pixel is corrected, and shared between the samples: each transparency to the
                    // same power. A pixel that becomes opaque: its nearest sample is.
                    double c[4] = { behind[0], behind[1], behind[2], behind[3] };
                    const double total = behind[3];
                    if (total > 0.) {
                        for (int i = 0; i < 3; ++i) {
                            c[i] /= total;
                        }
                    }
                    deepCC(settings, c);
                    const double target = std::max( 0., std::min(1., c[3]) );
                    if (target != total) {
                        const bool opaque = (target >= 1.) || (total >= 1.) || (total <= 0.);
                        const double power = opaque ? 1. : std::log1p(-target) / std::log1p(-total);
                        for (std::size_t s = 0; s < count; ++s) {
                            double* out = &corrected[s * 4];
                            const double a = out[3];
                            double newAlpha = a;
                            if (opaque) {
                                if ( (s == 0) && (target >= 1.) ) {
                                    newAlpha = 1.;
                                }
                            } else {
                                newAlpha = (a >= 1.) ? 1. : -std::expm1( power * std::log1p(-a) );
                            }
                            if (a > 0.) {
                                for (int i = 0; i < 3; ++i) {
                                    out[i] *= newAlpha / a;
                                }
                            }
                            out[3] = newAlpha;
                        }
                    }
                }
            }
            for (std::size_t s = 0; s < count; ++s) {
                float* p = dst + s * stride;
                double w = mix;
                if (limitZ) {
                    const double z = p[DeepImage::eFront];
                    if ( (z < zmap[0]) || (z > zmap[3]) ) {
                        w = 0.;
                    } else if (z < zmap[1]) {
                        w *= (z - zmap[0]) / (zmap[1] - zmap[0]);
                    } else if (z > zmap[2]) {
                        w *= (zmap[3] - z) / (zmap[3] - zmap[2]);
                    }
                }
                const double* c = &corrected[s * 4];
                for (int i = 0; i < 3; ++i) {
                    if ( (rgb[i] >= 0) && ( settings.process[i] || (!legacy && settings.process[3]) ) ) {
                        float& value = p[DeepImage::eFirstChannel + rgb[i]];
                        value = (float)(value + w * (c[i] - value));
                    }
                }
                if ( !legacy && settings.process[3] && (alphaIndex >= 0) ) {
                    float& value = p[DeepImage::eFirstChannel + alphaIndex];
                    value = (float)(value + w * (c[3] - value));
                }
            }
        }
    }

    return ret;
} // DeepColorCorrect::renderDeep

std::string
DeepExpression::getPluginDescription() const
{
    return "Changes each sample by expressions: one for each of red, green, blue, alpha, and for the depths where the "
           "sample starts (front) and ends (back). An expression left empty keeps the value.\n"
           "Every expression reads the values of the sample that comes in, whatever the other expressions write: "
           "r, g, b, a (or red, green, blue, alpha; the colour is premultiplied), deep.front and deep.back, the "
           "pixel x and y, and frame. Up to four temporary variables are computed first, in their order, and can "
           "be read by the expressions and by the temporary variables that follow.\n"
           "Operators: + - * / % ** , comparisons, && || !, and condition ? a : b. Functions: abs, acos, asin, atan, "
           "atan2, ceil, clamp, cos, cosh, degrees, exp, floor, fmod, hypot, int, lerp, log, log10, max, min, pow, "
           "pow2, radians, rint, sign, sin, sinh, smoothstep, sqrt, step, tan, tanh, trunc; pi.\n"
           "A sample whose alpha becomes 0 is kept.";
}

void
DeepExpression::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    for (int i = 0; i < eTempCount; ++i) {
        const std::string n = std::to_string(i);
        KnobStringPtr name = AppManager::createKnob<KnobString>( this, tr( ("Temp name " + n).c_str() ) );
        name->setName("tempName" + n);
        name->setAnimationEnabled(false);
        name->setAddNewLine(false);
        name->setHintToolTip( tr("The name of a temporary variable, to use in the expressions.") );
        page->addKnob(name);
        _tempNames[i] = name;
        KnobStringPtr expr = AppManager::createKnob<KnobString>( this, tr("=") );
        expr->setName("tempExpr" + n);
        expr->setAnimationEnabled(false);
        expr->setHintToolTip( tr("The value of the temporary variable, computed once for each sample.") );
        page->addKnob(expr);
        _tempExprs[i] = expr;
    }
    static const char* const names[eTargetCount] = { "exprR", "exprG", "exprB", "exprA", "exprFront", "exprBack" };
    static const char* const labels[eTargetCount] = { "Red", "Green", "Blue", "Alpha", "Front", "Back" };
    for (int i = 0; i < eTargetCount; ++i) {
        KnobStringPtr expr = AppManager::createKnob<KnobString>( this, tr(labels[i]) );
        expr->setName(names[i]);
        expr->setAnimationEnabled(false);
        expr->setHintToolTip( tr("The expression of this value of each sample. Empty: the value is kept.") );
        page->addKnob(expr);
        _exprs[i] = expr;
    }
}

namespace {
// A small expression language, in the syntax of the reference's expressions (that of C): compiled to a tree once,
// evaluated for each sample.
class DeepExpr
{
public:
    enum VarEnum { eVarR = 0, eVarG, eVarB, eVarA, eVarFront, eVarBack, eVarX, eVarY, eVarFrame, eVarTemp0, eVarCount = eVarTemp0 + DeepExpression::eTempCount };

    DeepExpr()
        : _root(-1)
    {
    }

    bool empty() const
    {
        return _root < 0;
    }

    // tempNames: the names of the temporary variables that the expression may read
    void compile(const std::string& text,
                 const std::vector<std::string>& tempNames)
    {
        _nodes.clear();
        _root = -1;
        _text = text;
        _pos = 0;
        _temps = &tempNames;
        skipSpaces();
        if ( _pos >= _text.size() ) {
            return;
        }
        _root = parseTernary();
        skipSpaces();
        if ( _pos < _text.size() ) {
            fail("unexpected '" + _text.substr(_pos, 8) + "'");
        }
    }

    double eval(const double* vars) const
    {
        return evalNode(_root, vars);
    }

private:
    enum OpEnum
    {
        eOpNumber, eOpVar, eOpNeg, eOpNot, eOpAdd, eOpSub, eOpMul, eOpDiv, eOpMod, eOpPow, eOpLess, eOpLessEq, eOpGreater,
        eOpGreaterEq, eOpEq, eOpNotEq, eOpAnd, eOpOr, eOpCond, eOpFunc
    };
    enum FuncEnum
    {
        eFuncAbs, eFuncAcos, eFuncAsin, eFuncAtan, eFuncAtan2, eFuncCeil, eFuncClamp, eFuncCos, eFuncCosh, eFuncDegrees,
        eFuncExp, eFuncFloor, eFuncFmod, eFuncHypot, eFuncInt, eFuncLerp, eFuncLog, eFuncLog10, eFuncMax, eFuncMin,
        eFuncPow, eFuncPow2, eFuncRadians, eFuncRint, eFuncSign, eFuncSin, eFuncSinh, eFuncSmoothstep, eFuncSqrt,
        eFuncStep, eFuncTan, eFuncTanh, eFuncTrunc, eFuncCount
    };
    struct Node
    {
        OpEnum op;
        double value;
        int index; // variable or function
        int a, b, c;
    };

    int add(OpEnum op,
            int a = -1,
            int b = -1,
            int c = -1)
    {
        Node n;
        n.op = op;
        n.value = 0.;
        n.index = 0;
        n.a = a;
        n.b = b;
        n.c = c;
        _nodes.push_back(n);

        return (int)_nodes.size() - 1;
    }

    void fail(const std::string& what) const
    {
        throw std::runtime_error("DeepExpression: \"" + _text + "\": " + what);
    }

    void skipSpaces()
    {
        while ( ( _pos < _text.size() ) && std::isspace( (unsigned char)_text[_pos] ) ) {
            ++_pos;
        }
    }

    bool take(const char* token)
    {
        skipSpaces();
        const std::size_t n = std::strlen(token);
        if (_text.compare(_pos, n, token) != 0) {
            return false;
        }
        _pos += n;

        return true;
    }

    // a one-character operator that is not the start of a longer one
    bool takeChar(char c,
                  const char* notFollowedBy)
    {
        skipSpaces();
        if ( ( _pos >= _text.size() ) || (_text[_pos] != c) ) {
            return false;
        }
        if ( ( _pos + 1 < _text.size() ) && std::strchr(notFollowedBy, _text[_pos + 1]) && (_text[_pos + 1] != '\0') ) {
            return false;
        }
        ++_pos;

        return true;
    }

    int parseTernary()
    {
        const int cond = parseOr();
        if ( !take("?") ) {
            return cond;
        }
        const int yes = parseTernary();
        if ( !take(":") ) {
            fail("':' expected");
        }
        const int no = parseTernary();

        return add(eOpCond, cond, yes, no);
    }

    int parseOr()
    {
        int left = parseAnd();
        while ( take("||") ) {
            left = add( eOpOr, left, parseAnd() );
        }

        return left;
    }

    int parseAnd()
    {
        int left = parseEquality();
        while ( take("&&") ) {
            left = add( eOpAnd, left, parseEquality() );
        }

        return left;
    }

    int parseEquality()
    {
        int left = parseRelation();
        for (;; ) {
            if ( take("==") ) {
                left = add( eOpEq, left, parseRelation() );
            } else if ( take("!=") ) {
                left = add( eOpNotEq, left, parseRelation() );
            } else {
                return left;
            }
        }
    }

    int parseRelation()
    {
        int left = parseSum();
        for (;; ) {
            if ( take("<=") ) {
                left = add( eOpLessEq, left, parseSum() );
            } else if ( take(">=") ) {
                left = add( eOpGreaterEq, left, parseSum() );
            } else if ( take("<") ) {
                left = add( eOpLess, left, parseSum() );
            } else if ( take(">") ) {
                left = add( eOpGreater, left, parseSum() );
            } else {
                return left;
            }
        }
    }

    int parseSum()
    {
        int left = parseProduct();
        for (;; ) {
            if ( take("+") ) {
                left = add( eOpAdd, left, parseProduct() );
            } else if ( take("-") ) {
                left = add( eOpSub, left, parseProduct() );
            } else {
                return left;
            }
        }
    }

    int parseProduct()
    {
        int left = parseUnary();
        for (;; ) {
            if ( takeChar('*', "*") ) {
                left = add( eOpMul, left, parseUnary() );
            } else if ( take("/") ) {
                left = add( eOpDiv, left, parseUnary() );
            } else if ( take("%") ) {
                left = add( eOpMod, left, parseUnary() );
            } else {
                return left;
            }
        }
    }

    int parseUnary()
    {
        if ( take("-") ) {
            return add( eOpNeg, parseUnary() );
        }
        if ( take("+") ) {
            return parseUnary();
        }
        if ( takeChar('!', "=") ) {
            return add( eOpNot, parseUnary() );
        }

        return parsePower();
    }

    int parsePower()
    {
        const int base = parsePrimary();
        if ( take("**") ) {
            return add( eOpPow, base, parseUnary() ); // right to left
        }

        return base;
    }

    int parsePrimary()
    {
        skipSpaces();
        if ( _pos >= _text.size() ) {
            fail("the expression ends too soon");
        }
        const char ch = _text[_pos];
        if (ch == '(') {
            ++_pos;
            const int inner = parseTernary();
            if ( !take(")") ) {
                fail("')' expected");
            }

            return inner;
        }
        if ( std::isdigit( (unsigned char)ch ) || (ch == '.') ) {
            const char* start = _text.c_str() + _pos;
            char* end = 0;
            const double v = std::strtod(start, &end);
            if (end == start) {
                fail("a number expected");
            }
            _pos += (std::size_t)(end - start);
            const int n = add(eOpNumber);
            _nodes[n].value = v;

            return n;
        }
        if ( std::isalpha( (unsigned char)ch ) || (ch == '_') ) {
            std::size_t end = _pos;
            while ( ( end < _text.size() ) && ( std::isalnum( (unsigned char)_text[end] ) || (_text[end] == '_') || (_text[end] == '.') ) ) {
                ++end;
            }
            const std::string name = _text.substr(_pos, end - _pos);
            _pos = end;
            skipSpaces();
            if ( ( _pos < _text.size() ) && (_text[_pos] == '(') ) {
                ++_pos;

                return parseCall(name);
            }

            return parseName(name);
        }
        fail( std::string("unexpected '") + ch + "'" );

        return -1;
    }

    int parseName(const std::string& name)
    {
        // the temporary variables first: one may have the name of a channel
        for (std::size_t i = 0; i < _temps->size(); ++i) {
            if ( !(*_temps)[i].empty() && ( (*_temps)[i] == name ) ) {
                const int n = add(eOpVar);
                _nodes[n].index = eVarTemp0 + (int)i;

                return n;
            }
        }
        static const struct
        {
            const char* name;
            int var;
        }
        vars[] = {
            { "r", eVarR }, { "g", eVarG }, { "b", eVarB }, { "a", eVarA },
            { "red", eVarR }, { "green", eVarG }, { "blue", eVarB }, { "alpha", eVarA },
            { "rgba.red", eVarR }, { "rgba.green", eVarG }, { "rgba.blue", eVarB }, { "rgba.alpha", eVarA },
            { "deep.front", eVarFront }, { "deep.back", eVarBack }, { "front", eVarFront }, { "back", eVarBack },
            { "x", eVarX }, { "y", eVarY }, { "frame", eVarFrame }, { "t", eVarFrame },
        };
        for (std::size_t i = 0; i < sizeof(vars) / sizeof(vars[0]); ++i) {
            if (name == vars[i].name) {
                const int n = add(eOpVar);
                _nodes[n].index = vars[i].var;

                return n;
            }
        }
        if (name == "pi") {
            const int n = add(eOpNumber);
            _nodes[n].value = 3.14159265358979323846;

            return n;
        }
        fail("unknown name '" + name + "'");

        return -1;
    }

    int parseCall(const std::string& name)
    {
        static const struct
        {
            const char* name;
            FuncEnum func;
            int minArgs, maxArgs;
        }
        funcs[] = {
            { "abs", eFuncAbs, 1, 1 }, { "fabs", eFuncAbs, 1, 1 }, { "acos", eFuncAcos, 1, 1 }, { "asin", eFuncAsin, 1, 1 },
            { "atan", eFuncAtan, 1, 2 }, { "atan2", eFuncAtan2, 2, 2 }, { "ceil", eFuncCeil, 1, 1 },
            { "clamp", eFuncClamp, 1, 3 }, { "cos", eFuncCos, 1, 1 }, { "cosh", eFuncCosh, 1, 1 },
            { "degrees", eFuncDegrees, 1, 1 }, { "exp", eFuncExp, 1, 1 }, { "floor", eFuncFloor, 1, 1 },
            { "fmod", eFuncFmod, 2, 2 }, { "hypot", eFuncHypot, 2, 2 }, { "int", eFuncInt, 1, 1 },
            { "lerp", eFuncLerp, 3, 3 }, { "log", eFuncLog, 1, 1 }, { "log10", eFuncLog10, 1, 1 },
            { "max", eFuncMax, 2, 64 }, { "min", eFuncMin, 2, 64 }, { "pow", eFuncPow, 2, 2 }, { "pow2", eFuncPow2, 1, 1 },
            { "radians", eFuncRadians, 1, 1 }, { "rint", eFuncRint, 1, 1 }, { "sign", eFuncSign, 1, 1 },
            { "sin", eFuncSin, 1, 1 }, { "sinh", eFuncSinh, 1, 1 }, { "smoothstep", eFuncSmoothstep, 3, 3 },
            { "sqrt", eFuncSqrt, 1, 1 }, { "step", eFuncStep, 2, 2 }, { "tan", eFuncTan, 1, 1 }, { "tanh", eFuncTanh, 1, 1 },
            { "trunc", eFuncTrunc, 1, 1 },
        };
        std::vector<int> args;
        if ( !take(")") ) {
            do {
                args.push_back( parseTernary() );
            } while ( take(",") );
            if ( !take(")") ) {
                fail("')' expected");
            }
        }
        for (std::size_t i = 0; i < sizeof(funcs) / sizeof(funcs[0]); ++i) {
            if (name != funcs[i].name) {
                continue;
            }
            if ( ( (int)args.size() < funcs[i].minArgs ) || ( (int)args.size() > funcs[i].maxArgs ) ) {
                fail("wrong number of values for " + name + "()");
            }
            FuncEnum func = funcs[i].func;
            if ( (func == eFuncAtan) && (args.size() == 2) ) {
                func = eFuncAtan2;
            }
            if ( (func == eFuncMin) || (func == eFuncMax) ) {
                // any number of values: pairs
                int left = args[0];
                for (std::size_t k = 1; k < args.size(); ++k) {
                    left = add(eOpFunc, left, args[k]);
                    _nodes[left].index = func;
                }

                return left;
            }
            const int n = add(eOpFunc, args[0], args.size() > 1 ? args[1] : -1, args.size() > 2 ? args[2] : -1);
            _nodes[n].index = func;

            return n;
        }
        fail("unknown function '" + name + "'");

        return -1;
    }

    double evalNode(int i,
                    const double* vars) const
    {
        const Node& n = _nodes[i];

        switch (n.op) {
        case eOpNumber:

            return n.value;
        case eOpVar:

            return vars[n.index];
        case eOpNeg:

            return -evalNode(n.a, vars);
        case eOpNot:

            return evalNode(n.a, vars) == 0. ? 1. : 0.;
        case eOpAdd:

            return evalNode(n.a, vars) + evalNode(n.b, vars);
        case eOpSub:

            return evalNode(n.a, vars) - evalNode(n.b, vars);
        case eOpMul:

            return evalNode(n.a, vars) * evalNode(n.b, vars);
        case eOpDiv:

            return evalNode(n.a, vars) / evalNode(n.b, vars);
        case eOpMod:

            return std::fmod( evalNode(n.a, vars), evalNode(n.b, vars) );
        case eOpPow:

            return std::pow( evalNode(n.a, vars), evalNode(n.b, vars) );
        case eOpLess:

            return evalNode(n.a, vars) < evalNode(n.b, vars) ? 1. : 0.;
        case eOpLessEq:

            return evalNode(n.a, vars) <= evalNode(n.b, vars) ? 1. : 0.;
        case eOpGreater:

            return evalNode(n.a, vars) > evalNode(n.b, vars) ? 1. : 0.;
        case eOpGreaterEq:

            return evalNode(n.a, vars) >= evalNode(n.b, vars) ? 1. : 0.;
        case eOpEq:

            return evalNode(n.a, vars) == evalNode(n.b, vars) ? 1. : 0.;
        case eOpNotEq:

            return evalNode(n.a, vars) != evalNode(n.b, vars) ? 1. : 0.;
        case eOpAnd:

            return (evalNode(n.a, vars) != 0.) && (evalNode(n.b, vars) != 0.) ? 1. : 0.;
        case eOpOr:

            return (evalNode(n.a, vars) != 0.) || (evalNode(n.b, vars) != 0.) ? 1. : 0.;
        case eOpCond:

            return evalNode(n.a, vars) != 0. ? evalNode(n.b, vars) : evalNode(n.c, vars);
        case eOpFunc:
            break;
        }
        const double a = evalNode(n.a, vars);
        const double b = (n.b >= 0) ? evalNode(n.b, vars) : 0.;
        const double c = (n.c >= 0) ? evalNode(n.c, vars) : 0.;
        switch ( (FuncEnum)n.index ) {
        case eFuncAbs:

            return std::fabs(a);
        case eFuncAcos:

            return std::acos(a);
        case eFuncAsin:

            return std::asin(a);
        case eFuncAtan:

            return std::atan(a);
        case eFuncAtan2:

            return std::atan2(a, b);
        case eFuncCeil:

            return std::ceil(a);
        case eFuncClamp:

            // one value: between 0 and 1
            return (n.b < 0) ? std::max( 0., std::min(1., a) ) : std::max( b, std::min( (n.c >= 0) ? c : 1., a ) );
        case eFuncCos:

            return std::cos(a);
        case eFuncCosh:

            return std::cosh(a);
        case eFuncDegrees:

            return a * 180. / 3.14159265358979323846;
        case eFuncExp:

            return std::exp(a);
        case eFuncFloor:

            return std::floor(a);
        case eFuncFmod:

            return std::fmod(a, b);
        case eFuncHypot:

            return std::sqrt(a * a + b * b);
        case eFuncInt:
        case eFuncTrunc:

            return (a < 0.) ? std::ceil(a) : std::floor(a);
        case eFuncLerp:

            return a + (b - a) * c;
        case eFuncLog:

            return std::log(a);
        case eFuncLog10:

            return std::log10(a);
        case eFuncMax:

            return std::max(a, b);
        case eFuncMin:

            return std::min(a, b);
        case eFuncPow:

            return std::pow(a, b);
        case eFuncPow2:

            return a * a;
        case eFuncRadians:

            return a * 3.14159265358979323846 / 180.;
        case eFuncRint:

            return std::floor(a + 0.5);
        case eFuncSign:

            return (a > 0.) ? 1. : ( (a < 0.) ? -1. : 0. );
        case eFuncSin:

            return std::sin(a);
        case eFuncSinh:

            return std::sinh(a);
        case eFuncSmoothstep: {
            // smoothstep(a, b, x)
            if (c <= a) {
                return 0.;
            }
            if (c >= b) {
                return 1.;
            }
            const double t = (c - a) / (b - a);

            return t * t * (3. - 2. * t);
        }
        case eFuncSqrt:

            return std::sqrt(a);
        case eFuncStep:

            // step(a, x)
            return (b < a) ? 0. : 1.;
        case eFuncTan:

            return std::tan(a);
        case eFuncTanh:

            return std::tanh(a);
        case eFuncCount:
            break;
        }

        return 0.;
    } // evalNode

    std::vector<Node> _nodes;
    int _root;
    std::string _text;
    std::size_t _pos;
    const std::vector<std::string>* _temps;
};
} // anon

DeepImageConstPtr
DeepExpression::renderDeep(const DeepRenderArgs& args)
{
    DeepImageConstPtr input = getDeepInput(0, args);

    if ( !input || isAborted(args) ) {
        return input;
    }
    // a temporary variable can read the ones before it
    std::vector<std::string> tempNames(eTempCount);
    std::vector<std::string> known;
    DeepExpr temps[eTempCount];
    for (int i = 0; i < eTempCount; ++i) {
        const std::string name = _tempNames[i].lock()->getValue();
        const std::string text = _tempExprs[i].lock()->getValue();
        known.assign( tempNames.begin(), tempNames.end() );
        temps[i].compile(text, known);
        if ( !temps[i].empty() ) {
            tempNames[i] = name;
        }
    }
    DeepExpr exprs[eTargetCount];
    bool nothing = true;
    for (int i = 0; i < eTargetCount; ++i) {
        exprs[i].compile(_exprs[i].lock()->getValue(), tempNames);
        if ( !exprs[i].empty() ) {
            nothing = false;
        }
    }
    if (nothing) {
        return input;
    }
    static const char* const names[4] = { "R", "G", "B", "A" };
    int rgba[4];
    for (int c = 0; c < 4; ++c) {
        rgba[c] = input->getChannelIndex(names[c]);
    }
    const int stride = input->getStride();
    DeepImagePtr ret = std::make_shared<DeepImage>( args.roi, input->getChannels() );
    std::vector<unsigned int> counts( (std::size_t)args.roi.width() * args.roi.height(), 0 );
    {
        std::size_t i = 0;
        for (int y = args.roi.y1; y < args.roi.y2; ++y) {
            for (int x = args.roi.x1; x < args.roi.x2; ++x, ++i) {
                counts[i] = (unsigned int)input->getSampleCount(x, y);
            }
        }
    }
    ret->allocate(counts);
    double vars[DeepExpr::eVarCount];
    vars[DeepExpr::eVarFrame] = args.time;
    for (int y = args.roi.y1; y < args.roi.y2; ++y) {
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
        vars[DeepExpr::eVarY] = y;
        for (int x = args.roi.x1; x < args.roi.x2; ++x) {
            std::size_t count;
            const float* src = input->getSamples(x, y, &count);
            if (!count) {
                continue;
            }
            float* dst = ret->getMutableSamples(x, y, &count);
            std::copy(src, src + count * stride, dst);
            vars[DeepExpr::eVarX] = x;
            for (std::size_t s = 0; s < count; ++s, src += stride, dst += stride) {
                for (int c = 0; c < 4; ++c) {
                    vars[DeepExpr::eVarR + c] = (rgba[c] >= 0) ? src[DeepImage::eFirstChannel + rgba[c]] : ( (c == 3) ? 1. : 0. );
                }
                vars[DeepExpr::eVarFront] = src[DeepImage::eFront];
                vars[DeepExpr::eVarBack] = src[DeepImage::eBack];
                for (int i = 0; i < eTempCount; ++i) {
                    vars[DeepExpr::eVarTemp0 + i] = temps[i].empty() ? 0. : temps[i].eval(vars);
                }
                for (int c = 0; c < 4; ++c) {
                    if ( !exprs[c].empty() && (rgba[c] >= 0) ) {
                        dst[DeepImage::eFirstChannel + rgba[c]] = (float)exprs[c].eval(vars);
                    }
                }
                if ( !exprs[4].empty() ) {
                    dst[DeepImage::eFront] = (float)exprs[4].eval(vars);
                }
                if ( !exprs[5].empty() ) {
                    dst[DeepImage::eBack] = (float)exprs[5].eval(vars);
                }
            }
        }
    }
    if ( !exprs[4].empty() || !exprs[5].empty() ) {
        ret->sortSamples();
    }

    return ret;
} // DeepExpression::renderDeep

std::string
DeepReformat::getPluginDescription() const
{
    return "Changes the size of deep data, to the project format, to a box or by a scale, and can flip it, flop it "
           "and turn it by 90 degrees. The samples are not filtered: each pixel of the result has the samples of one "
           "pixel of the input, so a smaller picture leaves pixels out and a larger one repeats them.\n"
           "A scale gives the size of the new format (the size of the input multiplied by it, in whole pixels); the "
           "picture is then fitted to it as Resize says.\n"
           "Resize says what is made to fit: nothing (the picture keeps its size), the width, the height, the "
           "whole picture (fit), the whole format (fill), or both sizes (distort). With Center the centre of the "
           "input format goes to the centre of the new one. What goes out of the new format is removed, unless "
           "Preserve bounding box is checked.";
}

void
DeepReformat::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobChoicePtr type = AppManager::createKnob<KnobChoice>( this, tr("Type") );

    type->setName("reformatType");
    type->setAnimationEnabled(false);
    {
        std::vector<ChoiceOption> choices;
        choices.push_back( ChoiceOption("toFormat", "to format", tr("To the format of the project.").toStdString() ) );
        choices.push_back( ChoiceOption("toBox", "to box", tr("To a box of Width x Height pixels.").toStdString() ) );
        choices.push_back( ChoiceOption("scale", "scale", tr("The size of the input multiplied by Scale.").toStdString() ) );
        type->populateChoices(choices);
    }
    type->setDefaultValue(0);
    type->setIsMetadataSlave(true); // the format of the result
    page->addKnob(type);
    _type = type;

    KnobIntPtr boxWidth = AppManager::createKnob<KnobInt>( this, tr("Width") );
    boxWidth->setName("boxWidth");
    boxWidth->setAnimationEnabled(false);
    boxWidth->setDefaultValue(200);
    boxWidth->setMinimum(1);
    boxWidth->setAddNewLine(false);
    boxWidth->setHintToolTip( tr("The width of the box.") );
    boxWidth->setIsMetadataSlave(true); // the format of the result
    page->addKnob(boxWidth);
    _boxWidth = boxWidth;

    KnobIntPtr boxHeight = AppManager::createKnob<KnobInt>( this, tr("Height") );
    boxHeight->setName("boxHeight");
    boxHeight->setAnimationEnabled(false);
    boxHeight->setDefaultValue(200);
    boxHeight->setMinimum(1);
    boxHeight->setAddNewLine(false);
    boxHeight->setHintToolTip( tr("The height of the box.") );
    boxHeight->setIsMetadataSlave(true); // the format of the result
    page->addKnob(boxHeight);
    _boxHeight = boxHeight;

    KnobBoolPtr boxFixed = AppManager::createKnob<KnobBool>( this, tr("Force this shape") );
    boxFixed->setName("boxFixed");
    boxFixed->setAnimationEnabled(false);
    boxFixed->setDefaultValue(false);
    boxFixed->setHintToolTip( tr("When checked, the new format is the box. When unchecked, it is the size of the "
                                 "resized input: the box only says how large it can be.") );
    boxFixed->setIsMetadataSlave(true); // the format of the result
    page->addKnob(boxFixed);
    _boxFixed = boxFixed;

    KnobDoublePtr scale = AppManager::createKnob<KnobDouble>(this, tr("Scale"), 2);
    scale->setName("scale");
    scale->setAnimationEnabled(false);
    scale->setDefaultValue(1., 0);
    scale->setDefaultValue(1., 1);
    scale->setHintToolTip( tr("When Type is scale: the width and the height of the new format are those of the input multiplied by these.") );
    scale->setIsMetadataSlave(true); // the format of the result
    page->addKnob(scale);
    _scale = scale;

    KnobChoicePtr resize = AppManager::createKnob<KnobChoice>( this, tr("Resize") );
    resize->setName("resize");
    resize->setAnimationEnabled(false);
    {
        std::vector<ChoiceOption> choices;
        choices.push_back( ChoiceOption("none", "", tr("The picture keeps its size.").toStdString() ) );
        choices.push_back( ChoiceOption("width", "", tr("The width of the picture becomes the width of the format.").toStdString() ) );
        choices.push_back( ChoiceOption("height", "", tr("The height of the picture becomes the height of the format.").toStdString() ) );
        choices.push_back( ChoiceOption("fit", "", tr("The largest size that shows the whole picture.").toStdString() ) );
        choices.push_back( ChoiceOption("fill", "", tr("The smallest size that fills the format.").toStdString() ) );
        choices.push_back( ChoiceOption("distort", "", tr("The width and the height of the format: the picture is stretched.").toStdString() ) );
        resize->populateChoices(choices);
    }
    resize->setDefaultValue(1);
    resize->setHintToolTip( tr("What is made to fit the new format.") );
    resize->setIsMetadataSlave(true); // the format of the result
    page->addKnob(resize);
    _resize = resize;

    static const struct
    {
        const char* name;
        const char* label;
        bool value;
        const char* hint;
        KnobBoolWPtr DeepReformat::* member;
    }
    flags[] = {
        { "center", "Center", true, "The centre of the format of the input goes to the centre of the new format. When "
          "unchecked, the bottom left corner stays where it is.", &DeepReformat::_center },
        { "flip", "Flip", false, "Top and bottom are exchanged.", &DeepReformat::_flip },
        { "flop", "Flop", false, "Left and right are exchanged.", &DeepReformat::_flop },
        { "turn", "Turn", false, "The picture is turned by 90 degrees.", &DeepReformat::_turn },
        { "blackOutside", "Black outside", false, "One more pixel all around the picture.", &DeepReformat::_blackOutside },
        { "preserveBBox", "Preserve bounding box", false, "Keeps the pixels that go out of the new format.", &DeepReformat::_preserveBBox },
    };
    for (std::size_t i = 0; i < sizeof(flags) / sizeof(flags[0]); ++i) {
        KnobBoolPtr flag = AppManager::createKnob<KnobBool>( this, tr(flags[i].label) );
        flag->setName(flags[i].name);
        flag->setAnimationEnabled(false);
        flag->setDefaultValue(flags[i].value);
        flag->setAddNewLine( (i == 0) || (i == 3) || (i == 5) );
        flag->setHintToolTip( tr(flags[i].hint) );
        flag->setIsMetadataSlave(true);
        page->addKnob(flag);
        this->*(flags[i].member) = flag;
    }
} // DeepReformat::initializeKnobs

// As the reference (measured on samples that tell where they come from: repro/nuke_lab/deep_lab8.py). The corner of a
// pixel of the input (its integer coordinates) is moved by the transform that scales, flips and turns around the
// centre of the input format and puts that centre at the centre of the new format. A pixel of the result then has
// the samples of the pixel of the input whose corner is the nearest at or before it; before the first one, the first
// one. That is why a flip loses a row: the row 0 goes to the row 'height', out of the format.
void
DeepReformat::getGeometry(double time,
                          Geometry* g) const
{
    RectI inFormat;
    EffectInstancePtr input = getInput(0);

    if (input) {
        inFormat = input->getOutputFormat();
    }
    Format project;
    getApp()->getProject()->getProjectDefaultFormat(&project);
    if ( inFormat.isNull() ) {
        inFormat = project;
    }
    const int type = _type.lock()->getValueAtTime(time);
    const int resize = _resize.lock()->getValueAtTime(time);
    const bool turn = _turn.lock()->getValueAtTime(time);
    // the size of the input as the result shows it
    const double shownW = turn ? inFormat.height() : inFormat.width();
    const double shownH = turn ? inFormat.width() : inFormat.height();
    double sx = 1., sy = 1.; // along the axes of the result
    int outW, outH;
    // The box that the picture is fitted to. A scale only makes a box: the size of the input multiplied by it, in
    // whole pixels. The picture is then fitted to that box as Resize says, like to any other box (measured: a
    // scale of 0.5 and 1 with Resize on width halves the picture both ways, in a format of half the width).
    double boxW, boxH;
    bool fixed = true;
    if (type == 2) {
        boxW = std::floor(shownW * std::fabs( _scale.lock()->getValueAtTime(time, 0) ) + 0.5);
        boxH = std::floor(shownH * std::fabs( _scale.lock()->getValueAtTime(time, 1) ) + 0.5);
    } else if (type == 0) {
        boxW = project.width();
        boxH = project.height();
    } else {
        boxW = _boxWidth.lock()->getValueAtTime(time);
        boxH = _boxHeight.lock()->getValueAtTime(time);
        fixed = _boxFixed.lock()->getValueAtTime(time);
    }
    boxW = std::max(1., boxW);
    boxH = std::max(1., boxH);
    const double fitW = (shownW > 0.) ? boxW / shownW : 1.;
    const double fitH = (shownH > 0.) ? boxH / shownH : 1.;
    switch (resize) {
    case 0:
        break;
    case 1:
        sx = sy = fitW;
        break;
    case 2:
        sx = sy = fitH;
        break;
    case 3:
        sx = sy = std::min(fitW, fitH);
        break;
    case 4:
        sx = sy = std::max(fitW, fitH);
        break;
    default:
        sx = fitW;
        sy = fitH;
        break;
    }
    if (fixed) {
        outW = (int)boxW;
        outH = (int)boxH;
    } else {
        outW = (int)std::floor(shownW * sx + 0.5);
        outH = (int)std::floor(shownH * sy + 0.5);
    }
    outW = std::max(1, outW);
    outH = std::max(1, outH);
    g->inFormat = inFormat;
    g->outFormat.x1 = g->outFormat.y1 = 0;
    g->outFormat.x2 = outW;
    g->outFormat.y2 = outH;
    g->blackOutside = _blackOutside.lock()->getValueAtTime(time);
    g->preserveBBox = _preserveBBox.lock()->getValueAtTime(time);
    const bool center = _center.lock()->getValueAtTime(time);
    const double flop = _flop.lock()->getValueAtTime(time) ? -1. : 1.; // of the x of the input
    const double flip = _flip.lock()->getValueAtTime(time) ? -1. : 1.; // of the y of the input
    const double inCx = (inFormat.x1 + inFormat.x2) / 2.;
    const double inCy = (inFormat.y1 + inFormat.y2) / 2.;
    if (!turn) {
        g->x.fromY = false;
        g->x.step = sx * flop;
        g->y.fromY = true;
        g->y.step = sy * flip;
    } else {
        // (x, y) -> (-y, x)
        g->x.fromY = true;
        g->x.step = -sx * flip;
        g->y.fromY = false;
        g->y.step = sy * flop;
    }
    g->x.offset = center ? outW / 2. - g->x.step * (g->x.fromY ? inCy : inCx) : 0.;
    g->y.offset = center ? outH / 2. - g->y.step * (g->y.fromY ? inCy : inCx) : 0.;
} // DeepReformat::getGeometry

namespace {
// One axis: for the pixels lo <= j < hi of the input, their positions (added one step at a time, as the reference
// seems to do: it decides where a position that is a whole number goes), the range of the result [*outLo, *outHi)
// and for each pixel of it the pixel of the input.
void
deepReformatAxis(const DeepReformat::Axis& axis,
                 int lo,
                 int hi,
                 bool blackOutside,
                 int* outLo,
                 int* outHi,
                 std::vector<int>* source)
{
    source->clear();
    *outLo = *outHi = 0;
    if ( (hi <= lo) || (axis.step == 0.) ) {
        return;
    }
    std::vector<std::pair<double, int> > positions;
    positions.reserve(hi - lo);
    double p = axis.step * lo + axis.offset;
    for (int j = lo; j < hi; ++j, p += axis.step) {
        positions.push_back( std::make_pair(p, j) );
    }
    if (axis.step < 0.) {
        std::reverse( positions.begin(), positions.end() );
    }
    *outLo = (int)std::floor(positions.front().first) - (blackOutside ? 1 : 0);
    *outHi = (int)std::floor(positions.back().first) + 1 + (blackOutside ? 1 : 0);
    source->resize(*outHi - *outLo);
    std::size_t k = 0;
    for (int i = *outLo; i < *outHi; ++i) {
        while ( ( k + 1 < positions.size() ) && (positions[k + 1].first <= i) ) {
            ++k;
        }
        (*source)[i - *outLo] = positions[k].second;
    }
}
} // anon

StatusEnum
DeepReformat::getRegionOfDefinition(U64 hash,
                                    double time,
                                    const RenderScale & scale,
                                    ViewIdx view,
                                    RectD* rod)
{
    const StatusEnum stat = DeepEffect::getRegionOfDefinition(hash, time, scale, view, rod);

    if (stat == eStatusFailed) {
        return stat;
    }
    Geometry g;
    getGeometry(time, &g);
    const int inX1 = (int)std::floor(rod->x1), inX2 = (int)std::ceil(rod->x2);
    const int inY1 = (int)std::floor(rod->y1), inY2 = (int)std::ceil(rod->y2);
    std::vector<int> source;
    int x1, x2, y1, y2;
    deepReformatAxis(g.x, g.x.fromY ? inY1 : inX1, g.x.fromY ? inY2 : inX2, g.blackOutside, &x1, &x2, &source);
    deepReformatAxis(g.y, g.y.fromY ? inY1 : inX1, g.y.fromY ? inY2 : inX2, g.blackOutside, &y1, &y2, &source);
    if (!g.preserveBBox) {
        x1 = std::max(x1, g.outFormat.x1);
        x2 = std::min(x2, g.outFormat.x2);
        y1 = std::max(y1, g.outFormat.y1);
        y2 = std::min(y2, g.outFormat.y2);
    }
    if ( (x2 <= x1) || (y2 <= y1) ) {
        // nothing left: one pixel without samples
        x1 = y1 = 0;
        x2 = y2 = 1;
    }
    rod->x1 = x1;
    rod->x2 = x2;
    rod->y1 = y1;
    rod->y2 = y2;

    return stat;
}

StatusEnum
DeepReformat::getPreferredMetadata(NodeMetadata& metadata)
{
    const StatusEnum stat = DeepEffect::getPreferredMetadata(metadata);

    if (stat == eStatusFailed) {
        return stat;
    }
    Geometry g;
    getGeometry(getCurrentTime(), &g);
    Format format;
    format.set(g.outFormat);
    format.setPixelAspectRatio(1.);
    metadata.setOutputFormat(format);

    return stat;
}

DeepImageConstPtr
DeepReformat::renderDeep(const DeepRenderArgs& args)
{
    EffectInstancePtr inputEffect = getInput(0);

    if (!inputEffect) {
        return DeepImageConstPtr();
    }
    Geometry g;
    getGeometry(args.time, &g);
    RectD inputRod;
    bool isProjectFormat;
    if (inputEffect->getRegionOfDefinition_public(inputEffect->getRenderHash(), args.time, RenderScale(), args.view, &inputRod, &isProjectFormat) == eStatusFailed) {
        throw std::runtime_error( tr("%1: the region of the input cannot be known.").arg( QString::fromUtf8( getNode()->getLabel().c_str() ) ).toStdString() );
    }
    const int inX1 = (int)std::floor(inputRod.x1), inX2 = (int)std::ceil(inputRod.x2);
    const int inY1 = (int)std::floor(inputRod.y1), inY2 = (int)std::ceil(inputRod.y2);
    std::vector<int> sourceX, sourceY;
    RectI box;
    deepReformatAxis(g.x, g.x.fromY ? inY1 : inX1, g.x.fromY ? inY2 : inX2, g.blackOutside, &box.x1, &box.x2, &sourceX);
    deepReformatAxis(g.y, g.y.fromY ? inY1 : inX1, g.y.fromY ? inY2 : inX2, g.blackOutside, &box.y1, &box.y2, &sourceY);
    RectI region = box;
    if (!g.preserveBBox) {
        region.x1 = std::max(region.x1, g.outFormat.x1);
        region.x2 = std::min(region.x2, g.outFormat.x2);
        region.y1 = std::max(region.y1, g.outFormat.y1);
        region.y2 = std::min(region.y2, g.outFormat.y2);
    }
    region.x1 = std::max(region.x1, args.roi.x1);
    region.x2 = std::min(region.x2, args.roi.x2);
    region.y1 = std::max(region.y1, args.roi.y1);
    region.y2 = std::min(region.y2, args.roi.y2);
    static const char* const names[4] = { "R", "G", "B", "A" };
    if ( (region.x2 <= region.x1) || (region.y2 <= region.y1) ) {
        return std::make_shared<DeepImage>( args.roi, std::vector<std::string>(names, names + 4) );
    }
    // the pixels of the input that the region shows
    DeepRenderArgs inputArgs = args;
    {
        int a1 = sourceX[region.x1 - box.x1], a2 = a1, b1 = sourceY[region.y1 - box.y1], b2 = b1;
        for (int x = region.x1; x < region.x2; ++x) {
            a1 = std::min(a1, sourceX[x - box.x1]);
            a2 = std::max(a2, sourceX[x - box.x1]);
        }
        for (int y = region.y1; y < region.y2; ++y) {
            b1 = std::min(b1, sourceY[y - box.y1]);
            b2 = std::max(b2, sourceY[y - box.y1]);
        }
        // sourceX holds pixels of the y of the input when the picture is turned
        inputArgs.roi.x1 = g.x.fromY ? b1 : a1;
        inputArgs.roi.x2 = (g.x.fromY ? b2 : a2) + 1;
        inputArgs.roi.y1 = g.x.fromY ? a1 : b1;
        inputArgs.roi.y2 = (g.x.fromY ? a2 : b2) + 1;
    }
    DeepImageConstPtr input = getDeepInput(0, inputArgs);
    if ( !input || isAborted(args) ) {
        return DeepImageConstPtr();
    }
    DeepImagePtr ret = std::make_shared<DeepImage>( args.roi, input->getChannels() );
    const int stride = ret->getStride();
    std::vector<unsigned int> counts( (std::size_t)args.roi.width() * args.roi.height(), 0 );
    for (int y = region.y1; y < region.y2; ++y) {
        for (int x = region.x1; x < region.x2; ++x) {
            const int a = sourceX[x - box.x1], b = sourceY[y - box.y1];
            counts[(std::size_t)(y - args.roi.y1) * args.roi.width() + (x - args.roi.x1)] =
                (unsigned int)input->getSampleCount(g.x.fromY ? b : a, g.x.fromY ? a : b);
        }
    }
    ret->allocate(counts);
    for (int y = region.y1; y < region.y2; ++y) {
        if ( isAborted(args) ) {
            return DeepImageConstPtr();
        }
        for (int x = region.x1; x < region.x2; ++x) {
            const int a = sourceX[x - box.x1], b = sourceY[y - box.y1];
            std::size_t count;
            const float* src = input->getSamples(g.x.fromY ? b : a, g.x.fromY ? a : b, &count);
            if (!count) {
                continue;
            }
            float* dst = ret->getMutableSamples(x, y, &count);
            std::copy(src, src + count * stride, dst);
        }
    }

    return ret;
} // DeepReformat::renderDeep

NATRON_NAMESPACE_EXIT
