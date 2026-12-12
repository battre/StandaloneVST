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

#include "PluginLoader.h"

namespace standalonevst
{

PluginLoader::PluginLoader()
{
   #if JUCE_PLUGINHOST_VST3
    formatManager.addFormat (std::make_unique<juce::VST3PluginFormat>());
   #endif
   #if JUCE_PLUGINHOST_AU && JUCE_MAC
    formatManager.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
   #endif
}

juce::AudioPluginFormat* PluginLoader::findFormatForFile (const juce::File& pluginFile) const
{
    const auto ext = pluginFile.getFileExtension().toLowerCase();
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* fmt = formatManager.getFormat (i);
        if (ext == ".vst3" && fmt->getName().equalsIgnoreCase ("VST3"))
            return fmt;
        if (ext == ".component" && fmt->getName().equalsIgnoreCase ("AudioUnit"))
            return fmt;
    }
    return nullptr;
}

juce::Array<juce::PluginDescription> PluginLoader::findPluginsInFile (const juce::File& pluginFile)
{
    juce::Array<juce::PluginDescription> result;
    if (! pluginFile.exists())
        return result;

    auto* fmt = findFormatForFile (pluginFile);
    if (fmt == nullptr)
        return result;

    juce::OwnedArray<juce::PluginDescription> found;
    fmt->findAllTypesForFile (found, pluginFile.getFullPathName());

   #if JUCE_PLUGINHOST_AU && JUCE_MAC
    // Some AudioUnits are registered by identifier rather than raw .component path.
    // Fall back to matching registered AU identifiers if direct file scan yielded nothing.
    if (found.isEmpty() && pluginFile.getFileExtension().equalsIgnoreCase (".component"))
    {
        const auto targetBase = pluginFile.getFileNameWithoutExtension().toLowerCase();
        const auto allIds = fmt->searchPathsForPlugins (juce::FileSearchPath(), false, false);
        for (const auto& id : allIds)
        {
            juce::OwnedArray<juce::PluginDescription> candidate;
            fmt->findAllTypesForFile (candidate, id);
            for (auto* desc : candidate)
            {
                if (desc->name.toLowerCase().contains (targetBase)
                    || desc->fileOrIdentifier.toLowerCase().contains (targetBase))
                {
                    result.add (*desc);
                }
            }
        }
        return result;
    }
   #endif

    for (auto* desc : found)
        result.add (*desc);

    return result;
}

std::unique_ptr<juce::AudioPluginInstance> PluginLoader::createPluginInstance (
    const juce::PluginDescription& description,
    double sampleRate,
    int blockSize,
    juce::String& errorMessage)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int bs = blockSize > 0 ? blockSize : 512;
    return formatManager.createPluginInstance (description, sr, bs, errorMessage);
}

int PluginLoader::parseKontaktVersion (const juce::String& baseName)
{
    const auto trimmed = baseName.trim();
    if (! trimmed.startsWithIgnoreCase ("Kontakt"))
        return -1;

    const auto remainder = trimmed.substring (7).trim();
    if (remainder.isEmpty())
        return 0;

    // Extract leading digits (e.g. "8", "7", "6", "7 Player" -> 7)
    juce::String digits;
    for (int i = 0; i < remainder.length(); ++i)
    {
        const auto ch = remainder[i];
        if (juce::CharacterFunctions::isDigit (ch))
            digits += ch;
        else if (digits.isNotEmpty())
            break;
    }

    return digits.isNotEmpty() ? digits.getIntValue() : 0;
}

std::optional<juce::File> PluginLoader::selectNewestKontaktFromFiles (const juce::Array<juce::File>& candidates)
{
    std::optional<juce::File> bestFile;
    int bestVersion = -1;

    for (const auto& f : candidates)
    {
        if (! f.getFileExtension().equalsIgnoreCase (".vst3"))
            continue;

        const int ver = parseKontaktVersion (f.getFileNameWithoutExtension());
        if (ver < 0)
            continue;

        if (! bestFile.has_value() || ver > bestVersion)
        {
            bestVersion = ver;
            bestFile = f;
        }
    }

    return bestFile;
}

std::optional<juce::File> PluginLoader::findNewestKontaktVst3()
{
    juce::Array<juce::File> searchDirs;
   #if JUCE_WINDOWS
    const auto commonFiles = juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory)
                                 .getParentDirectory();
    (void) commonFiles;
    searchDirs.add (juce::File ("C:\\Program Files\\Common Files\\VST3"));
    searchDirs.add (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                        .getParentDirectory()
                        .getChildFile ("Local\\Programs\\Common\\VST3"));
   #else
    searchDirs.add (juce::File ("/Library/Audio/Plug-Ins/VST3"));
    searchDirs.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                        .getChildFile ("Library/Audio/Plug-Ins/VST3"));
   #endif

    juce::Array<juce::File> candidates;
    for (const auto& dir : searchDirs)
    {
        if (! dir.isDirectory())
            continue;

        for (const auto& entry : dir.findChildFiles (
                 juce::File::findFilesAndDirectories, true, "Kontakt*.vst3"))
        {
            candidates.add (entry);
        }
    }

    return selectNewestKontaktFromFiles (candidates);
}

}  // namespace standalonevst
