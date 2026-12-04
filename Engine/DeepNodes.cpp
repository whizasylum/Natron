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

#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"

NATRON_NAMESPACE_ENTER

std::string
DeepToImage::getPluginDescription() const
{
    return "Flattens deep data to an image: in each pixel the samples are composited from the nearest to the farthest, "
           "each one over the ones behind it.";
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
