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
           "image: this node is where the deep part of a graph ends, and has the option of the composition.";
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
                        const float z = src[DeepImage::eFront];
                        const bool inRange = ( !useZNear || (z >= zNear) ) && ( !useZFar || (z <= zFar) );
                        if (inRange == keepOutsideZ) {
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
    return "Makes deep data from an image: each pixel that is not transparent black gives one sample, at the depth read "
           "in the depth layer of the image (layer depth, channel Z), or at the depth of the Z parameter when "
           "Specify Z is checked.";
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

    KnobBoolPtr setZ = AppManager::createKnob<KnobBool>( this, tr("Specify Z") );
    setZ->setName(kDeepFromImageParamSetZ);
    setZ->setAnimationEnabled(false);
    setZ->setDefaultValue(false);
    setZ->setAddNewLine(false);
    setZ->setHintToolTip( tr("When checked, all the samples are at the depth Z. When unchecked, the depth of a sample "
                             "is read in the depth layer of the image (0 if the image has none).") );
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
            counts[i] = ( (rgba[0] != 0.f) || (rgba[1] != 0.f) || (rgba[2] != 0.f) || (rgba[3] != 0.f) ) ? 1 : 0;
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
                pixelZ = d ? d[0] : 0.f;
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

NATRON_NAMESPACE_EXIT
