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

#include "Engine/AppManager.h"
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
    KnobBoolPtr premult = AppManager::createKnob<KnobBool>( this, tr("Premultiply") );

    premult->setName(kDeepFromImageParamPremult);
    premult->setAnimationEnabled(false);
    premult->setDefaultValue(false);
    premult->setHintToolTip( tr("Multiplies the colour by the alpha: check it when the image is not premultiplied. "
                                "The samples of deep data are premultiplied.") );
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
            if (premult) {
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
           "The samples of A themselves are not in the result.";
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
        operation->populateChoices(choices);
    }
    operation->setDefaultValue(0);
    page->addKnob(operation);
    _operation = operation;
}

DeepImageConstPtr
DeepMerge::renderDeep(const DeepRenderArgs& args)
{
    KnobChoicePtr operationKnob = _operation.lock();
    const DeepMergeOperationEnum operation = ( operationKnob && (operationKnob->getValueAtTime(args.time) == 1) ) ? eDeepMergeHoldout : eDeepMergeCombine;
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
        if (inputs[1]) {
            return inputs[1];
        }
    } else if (!inputs[1]) {
        return inputs[0];
    }

    return DeepOps::merge(inputs, args.roi, operation);
}

NATRON_NAMESPACE_EXIT
