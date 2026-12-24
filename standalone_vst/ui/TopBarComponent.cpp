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

#include "TopBarComponent.h"
#include "../config/AppConfig.h"
#include "../hosting/AudioHostEngine.h"

namespace standalonevst
{

TopBarComponent::TopBarComponent (Callbacks callbacksIn)
    : callbacks (std::move (callbacksIn))
{
    openButton.setTooltip ("Open a VST3, AU, or Kontakt .nki instrument");
    openButton.onClick = [this] { showOpenMenu(); };
    addAndMakeVisible (openButton);

    saveButton.setTooltip ("Save current configuration for this app");
    saveButton.onClick = [this]
    {
        if (callbacks.onSaveClicked)
            callbacks.onSaveClicked();
    };
    addAndMakeVisible (saveButton);

    gainTitleLabel.setJustificationType (juce::Justification::centredRight);
    gainTitleLabel.setColour (juce::Label::textColourId, juce::Colour (0xffb8bec9));
    gainTitleLabel.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (gainTitleLabel);

    gainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    gainSlider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    gainSlider.setRange (static_cast<double> (AudioHostEngine::kMinGainDb),
                         static_cast<double> (AudioHostEngine::kMaxGainDb),
                         0.1);
    gainSlider.setSkewFactorFromMidPoint (-6.0);
    gainSlider.setDoubleClickReturnValue (true, 0.0);
    gainSlider.setValue (0.0, juce::dontSendNotification);
    gainSlider.setTooltip ("Pre-FX Gain (double-click to reset to 0.0 dB)");
    gainSlider.onValueChange = [this]
    {
        const auto db = static_cast<float> (gainSlider.getValue());
        updateGainLabel (db);
        if (callbacks.onGainChanged)
            callbacks.onGainChanged (db);
    };
    addAndMakeVisible (gainSlider);

    gainValueLabel.setJustificationType (juce::Justification::centredRight);
    gainValueLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe6eaf0));
    gainValueLabel.setFont (juce::FontOptions (12.5f));
    updateGainLabel (0.0f);
    addAndMakeVisible (gainValueLabel);

    for (int i = 0; i < 2; ++i)
    {
        auto& slot = fxSlots[static_cast<size_t> (i)];
        slot.button.setButtonText ("FX " + juce::String (i + 1));
        slot.button.setTooltip ("Configure FX slot " + juce::String (i + 1));
        slot.button.onClick = [this, i] { showFxMenu (i); };
        addAndMakeVisible (slot.button);
    }

    optionsButton.setTooltip ("Audio and MIDI device settings (global)");
    optionsButton.onClick = [this]
    {
        if (callbacks.onOptionsClicked)
            callbacks.onOptionsClicked();
    };
    addAndMakeVisible (optionsButton);
}

void TopBarComponent::setGainDb (float gainDb, bool sendNotification)
{
    gainSlider.setValue (static_cast<double> (gainDb),
                         sendNotification ? juce::sendNotificationSync
                                          : juce::dontSendNotification);
    updateGainLabel (gainDb);
}

void TopBarComponent::updateGainLabel (float gainDb)
{
    gainValueLabel.setText (AudioHostEngine::formatGainDb (gainDb), juce::dontSendNotification);
    if (gainDb > 0.05f)
        gainValueLabel.setColour (juce::Label::textColourId, juce::Colour (0xffffc266));
    else if (gainDb <= AudioHostEngine::kMinGainDb)
        gainValueLabel.setColour (juce::Label::textColourId, juce::Colour (0xff8a919e));
    else
        gainValueLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe6eaf0));
}

void TopBarComponent::setFxSlotState (int slotIndex,
                                      const juce::String& pluginName,
                                      bool hasPlugin,
                                      bool bypassed)
{
    if (slotIndex < 0 || slotIndex >= 2)
        return;

    auto& slot = fxSlots[static_cast<size_t> (slotIndex)];
    slot.hasPlugin = hasPlugin;
    slot.bypassed = bypassed;

    if (! hasPlugin)
    {
        slot.button.setButtonText ("FX " + juce::String (slotIndex + 1));
        slot.button.setColour (juce::TextButton::buttonColourId,
                               getLookAndFeel().findColour (juce::TextButton::buttonColourId));
        slot.button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd5dae2));
    }
    else
    {
        const juce::String label = bypassed ? (pluginName + " (Off)") : pluginName;
        slot.button.setButtonText (label);
        slot.button.setColour (juce::TextButton::buttonColourId,
                               bypassed ? juce::Colour (0xff3a3535) : juce::Colour (0xff2c4a3e));
        slot.button.setColour (juce::TextButton::textColourOffId,
                               bypassed ? juce::Colour (0xffa8a0a0) : juce::Colour (0xffeaf7f1));
    }
}

void TopBarComponent::showOpenMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Open VST3");
   #if JUCE_MAC
    menu.addItem (2, "Open AU");
   #endif
    menu.addItem (3, "Open Kontakt");

    juce::StringArray recentPaths;
    if (callbacks.getRecentInstruments)
        recentPaths = callbacks.getRecentInstruments();

    constexpr int kRecentBaseId = 100;
    const int recentCount = juce::jmin (recentPaths.size(), OpenHistory::kMaxRecentInstruments);
    if (recentCount > 0)
    {
        menu.addSeparator();
        for (int i = 0; i < recentCount; ++i)
        {
            const juce::File file (recentPaths[i]);
            const juce::String label = OpenHistory::formatRecentInstrumentLabel (file);
            menu.addItem (kRecentBaseId + i, label);
        }
    }

    menu.showMenuAsync (
        juce::PopupMenu::Options().withTargetComponent (&openButton),
        [this, recentPaths, recentCount] (int result)
        {
            if (result == 0)
                return;

            if (result == 1 && callbacks.onOpenAction)
            {
                callbacks.onOpenAction (OpenMenuAction::openVst3);
            }
            else if (result == 2 && callbacks.onOpenAction)
            {
                callbacks.onOpenAction (OpenMenuAction::openAu);
            }
            else if (result == 3 && callbacks.onOpenAction)
            {
                callbacks.onOpenAction (OpenMenuAction::openKontakt);
            }
            else if (result >= kRecentBaseId)
            {
                const int index = result - kRecentBaseId;
                if (index >= 0 && index < recentCount && callbacks.onOpenRecentInstrument)
                    callbacks.onOpenRecentInstrument (juce::File (recentPaths[index]));
            }
        });
}

void TopBarComponent::showFxMenu (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= 2)
        return;

    const auto& slot = fxSlots[static_cast<size_t> (slotIndex)];
    juce::PopupMenu menu;
    menu.addItem (1, "Load...");
    menu.addItem (2, "Config", slot.hasPlugin);
    menu.addItem (3, "Bypass", slot.hasPlugin, slot.hasPlugin && slot.bypassed);
    menu.addSeparator();
    menu.addItem (4, "Clear", slot.hasPlugin);

    menu.showMenuAsync (
        juce::PopupMenu::Options().withTargetComponent (&fxSlots[static_cast<size_t> (slotIndex)].button),
        [this, slotIndex] (int result)
        {
            if (result == 0 || ! callbacks.onFxAction)
                return;

            switch (result)
            {
                case 1: callbacks.onFxAction (slotIndex, FxMenuAction::load); break;
                case 2: callbacks.onFxAction (slotIndex, FxMenuAction::config); break;
                case 3: callbacks.onFxAction (slotIndex, FxMenuAction::toggleBypass); break;
                case 4: callbacks.onFxAction (slotIndex, FxMenuAction::clear); break;
                default: break;
            }
        });
}

void TopBarComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1e2025));
    g.setColour (juce::Colour (0xff323640));
    g.drawHorizontalLine (getHeight() - 1, 0.0f, static_cast<float> (getWidth()));
}

void TopBarComponent::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    constexpr int gap = 6;

    openButton.setBounds (area.removeFromLeft (62));
    area.removeFromLeft (gap);

    saveButton.setBounds (area.removeFromLeft (58));
    area.removeFromLeft (gap * 2);

    optionsButton.setBounds (area.removeFromRight (68));
    area.removeFromRight (gap * 2);

    fxSlots[1].button.setBounds (area.removeFromRight (108));
    area.removeFromRight (gap);

    fxSlots[0].button.setBounds (area.removeFromRight (108));
    area.removeFromRight (gap * 2);

    gainTitleLabel.setBounds (area.removeFromLeft (34));
    area.removeFromLeft (4);

    gainValueLabel.setBounds (area.removeFromRight (58));
    area.removeFromRight (4);

    gainSlider.setBounds (area);
}

}  // namespace standalonevst
