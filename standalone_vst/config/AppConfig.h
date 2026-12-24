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

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <array>
#include <optional>

namespace standalonevst
{

struct SavedPluginState
{
    juce::String pluginDescriptionXml;
    juce::String stateBase64;
    bool bypassed { false };

    bool isValid() const noexcept { return pluginDescriptionXml.isNotEmpty(); }
};

struct AppInstanceConfig
{
    std::optional<SavedPluginState> instrument;
    float gainDb { 0.0f };
    std::array<std::optional<SavedPluginState>, 2> fxSlots;
    juce::String lastOpenDirectory;
    std::optional<juce::Point<int>> windowPosition;
};

struct OpenHistory
{
    static constexpr int kMaxRecentInstruments = 10;

    juce::String lastKontaktDirectory;
    juce::StringArray recentInstruments;

    void recordInstrument (const juce::File& file);
    static juce::String formatRecentInstrumentLabel (const juce::File& file);
};

class AppConfig
{
public:
    /** ~/Library/Application Support/Standalone VST */
    static juce::File getConfigDirectory();

    /** ~/Library/Application Support/Standalone VST/audio_settings.xml */
    static juce::File getGlobalAudioSettingsFile();

    /** ~/Library/Application Support/Standalone VST/standalone_apps.json */
    static juce::File getCloneRegistryFile();

    /** ~/Library/Application Support/Standalone VST/open_history.json */
    static juce::File getOpenHistoryFile();

    /** Returns the current .app bundle name without extension (e.g. "My Piano Standalone"). */
    static juce::String getCurrentAppBundleName();

    /** Returns ~/Library/Application Support/Standalone VST/<sanitizedName>.json */
    static juce::File getConfigFileForAppName (const juce::String& appName);

    /** Sanitizes an application name into a safe filename stem. */
    static juce::String sanitizeFileName (const juce::String& name);

    static bool saveInstanceConfig (const juce::File& file, const AppInstanceConfig& config);
    static std::optional<AppInstanceConfig> loadInstanceConfig (const juce::File& file);

    static bool saveOpenHistory (const juce::File& file, const OpenHistory& history);
    static OpenHistory loadOpenHistory (const juce::File& file);

    static SavedPluginState capturePluginState (juce::AudioPluginInstance& plugin,
                                                const juce::PluginDescription& description,
                                                bool bypassed = false);

    static bool restorePluginState (juce::AudioPluginInstance& plugin,
                                    const SavedPluginState& saved);

    static std::optional<juce::PluginDescription> parsePluginDescription (
        const SavedPluginState& saved);
};

}  // namespace standalonevst
