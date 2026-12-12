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
#include <memory>
#include <optional>

namespace standalonevst
{

class PluginLoader
{
public:
    PluginLoader();

    /** Scans a single .vst3 or .component bundle and returns all PluginDescriptions inside it. */
    juce::Array<juce::PluginDescription> findPluginsInFile (const juce::File& pluginFile);

    /** Instantiates a plugin from its PluginDescription. */
    std::unique_ptr<juce::AudioPluginInstance> createPluginInstance (
        const juce::PluginDescription& description,
        double sampleRate,
        int blockSize,
        juce::String& errorMessage);

    /** Searches standard macOS VST3 directories for the newest installed Native Instruments Kontakt VST3. */
    static std::optional<juce::File> findNewestKontaktVst3();

    /** Pure helper for selecting the newest Kontakt .vst3 from a list of candidate files. */
    static std::optional<juce::File> selectNewestKontaktFromFiles (const juce::Array<juce::File>& candidates);

    /** Parses a major version number from a Kontakt bundle base name (e.g. "Kontakt 8" -> 8, "Kontakt" -> 0). */
    static int parseKontaktVersion (const juce::String& baseName);

    juce::AudioPluginFormatManager& getFormatManager() noexcept { return formatManager; }

private:
    juce::AudioPluginFormat* findFormatForFile (const juce::File& pluginFile) const;

    juce::AudioPluginFormatManager formatManager;
};

}  // namespace standalonevst
