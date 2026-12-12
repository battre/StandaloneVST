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

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace standalonevst
{

/**
 * Loads a Native Instruments Kontakt .nki patch into a running Kontakt VST3
 * editor on macOS by synthesising an id<NSDraggingInfo> backed by an
 * NSPasteboard containing file:///path/to/patch.nki and invoking
 * draggingEntered: -> prepareForDragOperation: -> performDragOperation:.
 */
class KontaktNkiLoader final : private juce::Timer
{
public:
    using CompletionCallback = std::function<void (bool success, const juce::String& errorMessage)>;

    KontaktNkiLoader() = default;
    ~KontaktNkiLoader() override { cancel(); }

    void startLoading (juce::Component* editorComponent,
                       const juce::File& nkiFile,
                       CompletionCallback onComplete);

    void cancel();

private:
    void timerCallback() override;
    static bool trySyntheticDrop (juce::Component* editorComponent, const juce::File& nkiFile);

    juce::Component::SafePointer<juce::Component> targetEditor;
    juce::File pendingNkiFile;
    CompletionCallback completionCallback;
    int attemptsRemaining { 0 };
    bool isDropping { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KontaktNkiLoader)
};

}  // namespace standalonevst
