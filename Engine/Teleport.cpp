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

#include "Teleport.h"

#include <cassert>
#include <stdexcept>

#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"

NATRON_NAMESPACE_ENTER

std::string
Teleport::getPluginDescription() const
{
    return "Brings the image of a distant node without a link across the node graph: the link between this node and "
           "its input is only drawn when this node or its input is selected, or when \"Show inputs\" is checked. "
           "The node shows the name of its input. It does not do anything to the image.";
}

void
Teleport::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobBoolPtr showInputs = AppManager::createKnob<KnobBool>( this, tr("Show inputs") );

    showInputs->setName(kTeleportParamShowInputs);
    showInputs->setAnimationEnabled(false);
    showInputs->setEvaluateOnChange(false);
    showInputs->setDefaultValue(false);
    showInputs->setHintToolTip( tr("When checked, the link between this node and its input is always drawn in the node graph. "
                                   "When unchecked, it is drawn only when this node or its input is selected.") );
    page->addKnob(showInputs);
    _showInputs = showInputs;

    KnobButtonPtr jump = AppManager::createKnob<KnobButton>( this, tr("Jump to source") );
    jump->setName(kTeleportParamJumpToSource);
    jump->setEvaluateOnChange(false);
    jump->setIsPersistent(false);
    jump->setHintToolTip( tr("Selects the input of this node and centres the node graph on it.") );
    page->addKnob(jump);
    _jumpToSource = jump;
}

bool
Teleport::getShowInputs() const
{
    KnobBoolPtr k = _showInputs.lock();

    return k ? k->getValue() : false;
}

bool
Teleport::knobChanged(KnobI* k,
                      ValueChangedReasonEnum /*reason*/,
                      ViewSpec /*view*/,
                      double /*time*/,
                      bool /*originatedFromMainThread*/)
{
    if (k == _showInputs.lock().get() ) {
        getNode()->notifyHideInputsChanged();

        return true;
    }
    if (k == _jumpToSource.lock().get() ) {
        getNode()->requestJumpToTeleportSource();

        return true;
    }

    return false;
}

NATRON_NAMESPACE_EXIT
