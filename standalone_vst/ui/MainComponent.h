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

#include "../config/AppConfig.h"
#include "../hosting/AudioHostEngine.h"
#include "../hosting/KontaktNkiLoader.h"
#include "FxEditorWindow.h"
#include "TopBarComponent.h"
#include <array>
#include <functional>
#include <memory>

namespace standalonevst
{

class MainComponent final : public juce::Component,
                            private juce::ComponentListener,
                            private juce::Timer
{
public:
    static constexpr int kDefaultEmptyHeight = 260;

    explicit MainComponent (std::function<void (int width, int height, bool isResizable)> onDesiredSizeChangedIn);
    ~MainComponent() override;

    /** Loads the saved config for the current app bundle name on startup. */
    void loadStartupConfig();

    /** Captures and saves current state to the config file for the given app name. */
    bool saveConfigForAppName (const juce::String& appName);

    /** Returns a suggested name for "Save as Standalone App..." based on the loaded instrument. */
    juce::String getSuggestedStandaloneAppName() const;

    /** Returns the saved window position from startup config, if any. */
    std::optional<juce::Point<int>> getLoadedWindowPosition() const noexcept
    {
        return loadedWindowPosition;
    }

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void openInstrumentDialog (TopBarComponent::OpenMenuAction action);
    void openRecentInstrument (const juce::File& file);
    void recordRecentInstrument (const juce::File& file);
    void handleSelectedInstrumentFile (const juce::File& file);
    void loadInstrumentFromDescription (const juce::PluginDescription& desc,
                                        const SavedPluginState* stateToRestore = nullptr,
                                        const juce::File* nkiToDrop = nullptr);
    void loadKontaktNki (const juce::File& nkiFile);

    void handleFxAction (int slotIndex, TopBarComponent::FxMenuAction action);
    void openFxDialog (int slotIndex);
    void loadFxFromDescription (int slotIndex,
                                const juce::PluginDescription& desc,
                                const SavedPluginState* stateToRestore = nullptr);
    void showFxEditor (int slotIndex);
    void clearFxSlot (int slotIndex);
    void toggleFxBypass (int slotIndex);

    void pickPluginFromList (const juce::Array<juce::PluginDescription>& descriptions,
                             std::function<void (const juce::PluginDescription&)> onPicked);

    void attachInstrumentEditor();
    void detachInstrumentEditor();
    void syncWindowToEditorSize();
    void showAudioMidiOptions();
    void updateFxButtonUi (int slotIndex);

    void componentMovedOrResized (juce::Component& component, bool wasMoved, bool wasResized) override;
    void timerCallback() override;

    AudioHostEngine audioEngine;
    KontaktNkiLoader kontaktLoader;
    TopBarComponent topBar;

    std::unique_ptr<juce::AudioProcessorEditor> instrumentEditor;
    std::array<std::unique_ptr<FxEditorWindow>, AudioHostEngine::kNumFxSlots> fxWindows;
    std::unique_ptr<juce::FileChooser> activeFileChooser;
    juce::Component::SafePointer<juce::DialogWindow> optionsDialog;

    std::function<void (int width, int height, bool isResizable)> onDesiredSizeChanged;

    juce::String lastOpenDirectory;
    juce::String statusBannerText;
    std::optional<juce::Point<int>> loadedWindowPosition;

    int lastKnownEditorWidth { 0 };
    int lastKnownEditorHeight { 0 };
    bool isSyncingEditorSize { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

}  // namespace standalonevst
