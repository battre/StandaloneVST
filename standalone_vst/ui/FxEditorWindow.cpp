/*
 *  Copyright (C) 2026 Dominic Battré
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "FxEditorWindow.h"

namespace standalonevst
{

FxEditorWindow::FxEditorWindow (const juce::String& title,
                                juce::AudioProcessorEditor* editor,
                                std::function<void()> onCloseCallback)
    : juce::DocumentWindow (title,
                            juce::Colour (0xff1e2025),
                            juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
      onClose (std::move (onCloseCallback))
{
    setUsingNativeTitleBar (true);
    setContentOwned (editor, true);
    setResizable (editor != nullptr && editor->isResizable(), false);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

void FxEditorWindow::closeButtonPressed()
{
    if (onClose)
        onClose();
}

}  // namespace standalonevst
