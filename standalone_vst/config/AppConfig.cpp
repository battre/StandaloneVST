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

#include "AppConfig.h"

namespace standalonevst
{

namespace
{

juce::var pluginStateToVar (const SavedPluginState& state)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("descriptionXml", state.pluginDescriptionXml);
    obj->setProperty ("stateBase64", state.stateBase64);
    obj->setProperty ("bypassed", state.bypassed);
    return juce::var (obj);
}

std::optional<SavedPluginState> varToPluginState (const juce::var& v)
{
    if (! v.isObject())
        return std::nullopt;

    SavedPluginState state;
    state.pluginDescriptionXml = v.getProperty ("descriptionXml", "").toString();
    state.stateBase64 = v.getProperty ("stateBase64", "").toString();
    state.bypassed = static_cast<bool> (v.getProperty ("bypassed", false));

    if (! state.isValid())
        return std::nullopt;

    return state;
}

}  // namespace

void OpenHistory::recordInstrument (const juce::File& file)
{
    const auto fullPath = file.getFullPathName();
    if (fullPath.isEmpty())
        return;

    if (file.getFileExtension().equalsIgnoreCase (".nki"))
        lastKontaktDirectory = file.getParentDirectory().getFullPathName();

    recentInstruments.removeString (fullPath);
    recentInstruments.insert (0, fullPath);

    while (recentInstruments.size() > kMaxRecentInstruments)
        recentInstruments.remove (recentInstruments.size() - 1);
}

juce::String OpenHistory::formatRecentInstrumentLabel (const juce::File& file)
{
    const auto fileName = file.getFileName();
    if (fileName.isEmpty())
        return file.getFullPathName();

    if (! file.getFileExtension().equalsIgnoreCase (".nki"))
        return fileName;

    const auto parent = file.getParentDirectory();
    if (parent == file || parent.getFileName().isEmpty())
        return fileName;

    if (parent.getFileName().equalsIgnoreCase ("Instruments"))
    {
        const auto grandParent = parent.getParentDirectory();
        if (grandParent != parent && grandParent.getFileName().isNotEmpty())
            return grandParent.getFileName() + "/" + fileName;
        return fileName;
    }

    const auto grandParent = parent.getParentDirectory();
    if (grandParent != parent && grandParent.getFileName().equalsIgnoreCase ("Instruments"))
    {
        const auto libraryDir = grandParent.getParentDirectory();
        if (libraryDir != grandParent && libraryDir.getFileName().isNotEmpty())
            return libraryDir.getFileName() + "/" + parent.getFileName() + "/" + fileName;
    }

    return parent.getFileName() + "/" + fileName;
}

juce::File AppConfig::getConfigDirectory()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Application Support")
        .getChildFile ("Standalone VST");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Standalone VST");
   #endif
}

juce::File AppConfig::getGlobalAudioSettingsFile()
{
    return getConfigDirectory().getChildFile ("audio_settings.xml");
}

juce::File AppConfig::getCloneRegistryFile()
{
    return getConfigDirectory().getChildFile ("standalone_apps.json");
}

juce::File AppConfig::getOpenHistoryFile()
{
    return getConfigDirectory().getChildFile ("open_history.json");
}

juce::String AppConfig::getCurrentAppBundleName()
{
    const auto appFile = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
    const auto name = appFile.getFileNameWithoutExtension().trim();
    return name.isNotEmpty() ? name : juce::String ("Standalone VST");
}

juce::String AppConfig::sanitizeFileName (const juce::String& name)
{
    auto sanitized = juce::File::createLegalFileName (name.trim());
    if (sanitized.isEmpty())
        sanitized = "Standalone VST";
    return sanitized;
}

juce::File AppConfig::getConfigFileForAppName (const juce::String& appName)
{
    return getConfigDirectory().getChildFile (sanitizeFileName (appName) + ".json");
}

bool AppConfig::saveInstanceConfig (const juce::File& file, const AppInstanceConfig& config)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("version", 1);
    root->setProperty ("gainDb", static_cast<double> (config.gainDb));
    root->setProperty ("lastOpenDirectory", config.lastOpenDirectory);

    if (config.instrument.has_value() && config.instrument->isValid())
        root->setProperty ("instrument", pluginStateToVar (*config.instrument));

    juce::Array<juce::var> fxArray;
    for (const auto& slot : config.fxSlots)
    {
        if (slot.has_value() && slot->isValid())
            fxArray.add (pluginStateToVar (*slot));
        else
            fxArray.add (juce::var());
    }
    root->setProperty ("fxSlots", fxArray);

    if (config.windowPosition.has_value())
    {
        auto* pos = new juce::DynamicObject();
        pos->setProperty ("x", config.windowPosition->x);
        pos->setProperty ("y", config.windowPosition->y);
        root->setProperty ("windowPosition", juce::var (pos));
    }

    file.getParentDirectory().createDirectory();
    const auto jsonText = juce::JSON::toString (juce::var (root), false);
    return file.replaceWithText (jsonText);
}

std::optional<AppInstanceConfig> AppConfig::loadInstanceConfig (const juce::File& file)
{
    if (! file.existsAsFile())
        return std::nullopt;

    const auto parsed = juce::JSON::parse (file);
    if (! parsed.isObject())
        return std::nullopt;

    AppInstanceConfig config;
    config.gainDb = static_cast<float> (static_cast<double> (parsed.getProperty ("gainDb", 0.0)));
    config.lastOpenDirectory = parsed.getProperty ("lastOpenDirectory", "").toString();

    if (parsed.hasProperty ("instrument"))
        config.instrument = varToPluginState (parsed.getProperty ("instrument", juce::var()));

    const auto fxVar = parsed.getProperty ("fxSlots", juce::var());
    if (auto* arr = fxVar.getArray())
    {
        for (int i = 0; i < juce::jmin (arr->size(), static_cast<int> (config.fxSlots.size())); ++i)
            config.fxSlots[static_cast<size_t> (i)] = varToPluginState (arr->getReference (i));
    }

    const auto posVar = parsed.getProperty ("windowPosition", juce::var());
    if (posVar.isObject())
    {
        config.windowPosition = juce::Point<int> (
            static_cast<int> (posVar.getProperty ("x", 0)),
            static_cast<int> (posVar.getProperty ("y", 0)));
    }

    return config;
}

bool AppConfig::saveOpenHistory (const juce::File& file, const OpenHistory& history)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("version", 1);
    root->setProperty ("lastKontaktDirectory", history.lastKontaktDirectory);

    juce::Array<juce::var> recentArray;
    const int count = juce::jmin (history.recentInstruments.size(),
                                  OpenHistory::kMaxRecentInstruments);
    for (int i = 0; i < count; ++i)
    {
        const auto& path = history.recentInstruments[i];
        if (path.isNotEmpty())
            recentArray.add (path);
    }
    root->setProperty ("recentInstruments", recentArray);

    file.getParentDirectory().createDirectory();
    const auto jsonText = juce::JSON::toString (juce::var (root), false);
    return file.replaceWithText (jsonText);
}

OpenHistory AppConfig::loadOpenHistory (const juce::File& file)
{
    OpenHistory history;
    if (! file.existsAsFile())
        return history;

    const auto parsed = juce::JSON::parse (file);
    if (! parsed.isObject())
        return history;

    history.lastKontaktDirectory = parsed.getProperty ("lastKontaktDirectory", "").toString();

    const auto recentVar = parsed.getProperty ("recentInstruments", juce::var());
    if (auto* arr = recentVar.getArray())
    {
        for (const auto& entry : *arr)
        {
            const auto path = entry.toString();
            if (path.isNotEmpty() && ! history.recentInstruments.contains (path))
            {
                history.recentInstruments.add (path);
                if (history.recentInstruments.size() >= OpenHistory::kMaxRecentInstruments)
                    break;
            }
        }
    }

    return history;
}

SavedPluginState AppConfig::capturePluginState (juce::AudioPluginInstance& plugin,
                                                const juce::PluginDescription& description,
                                                bool bypassed)
{
    SavedPluginState saved;
    if (auto xml = description.createXml())
        saved.pluginDescriptionXml = xml->toString();

    juce::MemoryBlock stateBlock;
    plugin.getStateInformation (stateBlock);
    if (stateBlock.getSize() > 0)
        saved.stateBase64 = juce::Base64::toBase64 (stateBlock.getData(), stateBlock.getSize());

    saved.bypassed = bypassed;
    return saved;
}

bool AppConfig::restorePluginState (juce::AudioPluginInstance& plugin,
                                    const SavedPluginState& saved)
{
    if (saved.stateBase64.isEmpty())
        return true;

    juce::MemoryOutputStream decoded;
    if (! juce::Base64::convertFromBase64 (decoded, saved.stateBase64))
        return false;

    plugin.setStateInformation (decoded.getData(), static_cast<int> (decoded.getDataSize()));
    return true;
}

std::optional<juce::PluginDescription> AppConfig::parsePluginDescription (
    const SavedPluginState& saved)
{
    if (saved.pluginDescriptionXml.isEmpty())
        return std::nullopt;

    auto xml = juce::XmlDocument::parse (saved.pluginDescriptionXml);
    if (xml == nullptr)
        return std::nullopt;

    juce::PluginDescription desc;
    if (! desc.loadFromXml (*xml))
        return std::nullopt;

    return desc;
}

}  // namespace standalonevst
