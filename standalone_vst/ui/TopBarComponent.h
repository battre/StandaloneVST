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
#include <array>
#include <functional>

namespace standalonevst
{

class TopBarComponent final : public juce::Component
{
public:
    static constexpr int kBarHeight = 40;
    static constexpr int kMinWidth = 640;

    enum class OpenMenuAction
    {
        openVst3,
        openAu,
        openKontakt
    };

    enum class FxMenuAction
    {
        load,
        clear,
        config,
        toggleBypass
    };

    struct Callbacks
    {
        std::function<void (OpenMenuAction action)> onOpenAction;
        std::function<void (const juce::File& file)> onOpenRecentInstrument;
        std::function<juce::StringArray()> getRecentInstruments;
        std::function<void()> onSaveClicked;
        std::function<void (float gainDb)> onGainChanged;
        std::function<void (int slotIndex, FxMenuAction action)> onFxAction;
        std::function<void()> onOptionsClicked;
    };

    explicit TopBarComponent (Callbacks callbacksIn);

    void setGainDb (float gainDb, bool sendNotification = false);
    void setFxSlotState (int slotIndex, const juce::String& pluginName, bool hasPlugin, bool bypassed);

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void showOpenMenu();
    void showFxMenu (int slotIndex);
    void updateGainLabel (float gainDb);

    Callbacks callbacks;

    juce::TextButton openButton { "Open" };
    juce::TextButton saveButton { "Save" };
    juce::Label gainTitleLabel { {}, "Gain" };
    juce::Slider gainSlider;
    juce::Label gainValueLabel;

    struct FxSlotUi
    {
        juce::TextButton button;
        bool hasPlugin { false };
        bool bypassed { false };
    };
    std::array<FxSlotUi, 2> fxSlots;

    juce::TextButton optionsButton { "Options" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TopBarComponent)
};

}  // namespace standalonevst
