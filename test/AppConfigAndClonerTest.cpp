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

#include <gtest/gtest.h>
#include <standalone_vst/standalone_vst.h>

namespace standalonevst
{
namespace
{

class TempDirGuard
{
public:
    TempDirGuard()
        : dir (juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("StandaloneVSTTest_" + juce::Uuid().toString()))
    {
        dir.createDirectory();
    }

    ~TempDirGuard() { dir.deleteRecursively(); }

    const juce::File& get() const noexcept { return dir; }

private:
    juce::File dir;
};

juce::File createFakeAppBundle (const juce::File& parentDir,
                                const juce::String& appName,
                                const juce::String& exeContents)
{
   #if JUCE_WINDOWS
    const auto exe = parentDir.getChildFile (appName + ".exe");
    exe.replaceWithText (exeContents);
    return exe;
   #else
    const auto bundle = parentDir.getChildFile (appName + ".app");
    const auto macosDir = bundle.getChildFile ("Contents/MacOS");
    macosDir.createDirectory();

    const auto exe = macosDir.getChildFile ("Standalone VST");
    exe.replaceWithText (exeContents);
    exe.setExecutePermission (true);

    const auto plist = bundle.getChildFile ("Contents/Info.plist");
    plist.replaceWithText (
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\"><dict>\n"
        "<key>CFBundleName</key><string>" + appName + "</string>\n"
        "<key>CFBundleExecutable</key><string>Standalone VST</string>\n"
        "<key>CFBundleIdentifier</key><string>com.domi.standalonevst</string>\n"
        "</dict></plist>\n");

    return bundle;
   #endif
}

TEST (AppConfigTest, RoundTripsInstanceConfig)
{
    TempDirGuard temp;
    const auto configFile = temp.get().getChildFile ("My Piano Standalone.json");

    AppInstanceConfig original;
    original.gainDb = 4.5f;
    original.lastOpenDirectory = "/Library/Audio/Plug-Ins/VST3";
    original.windowPosition = juce::Point<int> (120, 240);

    SavedPluginState inst;
    inst.pluginDescriptionXml = "<PLUGIN name=\"My Piano\"/>";
    inst.stateBase64 = "AQIDBA==";
    original.instrument = inst;

    SavedPluginState fx0;
    fx0.pluginDescriptionXml = "<PLUGIN name=\"My Reverb\"/>";
    fx0.stateBase64 = "BQYHCA==";
    fx0.bypassed = true;
    original.fxSlots[0] = fx0;

    ASSERT_TRUE (AppConfig::saveInstanceConfig (configFile, original));

    const auto loaded = AppConfig::loadInstanceConfig (configFile);
    ASSERT_TRUE (loaded.has_value());
    EXPECT_FLOAT_EQ (loaded->gainDb, 4.5f);
    EXPECT_EQ (loaded->lastOpenDirectory, "/Library/Audio/Plug-Ins/VST3");
    ASSERT_TRUE (loaded->windowPosition.has_value());
    EXPECT_EQ (*loaded->windowPosition, juce::Point<int> (120, 240));

    ASSERT_TRUE (loaded->instrument.has_value());
    EXPECT_EQ (loaded->instrument->pluginDescriptionXml, inst.pluginDescriptionXml);
    EXPECT_EQ (loaded->instrument->stateBase64, inst.stateBase64);

    ASSERT_TRUE (loaded->fxSlots[0].has_value());
    EXPECT_EQ (loaded->fxSlots[0]->pluginDescriptionXml, fx0.pluginDescriptionXml);
    EXPECT_TRUE (loaded->fxSlots[0]->bypassed);
    EXPECT_FALSE (loaded->fxSlots[1].has_value());
}

TEST (AppConfigTest, OpenHistoryTracksRecentInstrumentsAndKontaktDirectory)
{
    TempDirGuard temp;
    const auto historyFile = temp.get().getChildFile ("open_history.json");

    // Non-existent file loads as empty history.
    const auto empty = AppConfig::loadOpenHistory (historyFile);
    EXPECT_TRUE (empty.lastKontaktDirectory.isEmpty());
    EXPECT_TRUE (empty.recentInstruments.isEmpty());

    OpenHistory history;
    history.recordInstrument (juce::File ("/Library/Audio/Plug-Ins/VST3/SynthA.vst3"));
    EXPECT_TRUE (history.lastKontaktDirectory.isEmpty());
    ASSERT_EQ (history.recentInstruments.size(), 1);

    history.recordInstrument (juce::File ("/Users/test/Libraries/Piano/Grand.nki"));
    EXPECT_EQ (history.lastKontaktDirectory, "/Users/test/Libraries/Piano");
    ASSERT_EQ (history.recentInstruments.size(), 2);
    EXPECT_EQ (history.recentInstruments[0], "/Users/test/Libraries/Piano/Grand.nki");

    // Recording a non-Kontakt instrument preserves lastKontaktDirectory.
    history.recordInstrument (juce::File ("/Library/Audio/Plug-Ins/Components/Organ.component"));
    EXPECT_EQ (history.lastKontaktDirectory, "/Users/test/Libraries/Piano");

    // Re-opening an earlier instrument moves it to the front without duplicating.
    history.recordInstrument (juce::File ("/Library/Audio/Plug-Ins/VST3/SynthA.vst3"));
    ASSERT_EQ (history.recentInstruments.size(), 3);
    EXPECT_EQ (history.recentInstruments[0], "/Library/Audio/Plug-Ins/VST3/SynthA.vst3");

    // Recording more than 10 instruments keeps only the 10 most recent.
    for (int i = 0; i < 12; ++i)
        history.recordInstrument (juce::File ("/Library/Audio/Plug-Ins/VST3/Inst" + juce::String (i) + ".vst3"));

    ASSERT_EQ (history.recentInstruments.size(), OpenHistory::kMaxRecentInstruments);
    EXPECT_EQ (history.recentInstruments[0], "/Library/Audio/Plug-Ins/VST3/Inst11.vst3");
    EXPECT_EQ (history.recentInstruments[9], "/Library/Audio/Plug-Ins/VST3/Inst2.vst3");

    // Round-trip through JSON.
    ASSERT_TRUE (AppConfig::saveOpenHistory (historyFile, history));
    const auto loaded = AppConfig::loadOpenHistory (historyFile);
    EXPECT_EQ (loaded.lastKontaktDirectory, "/Users/test/Libraries/Piano");
    EXPECT_EQ (loaded.recentInstruments, history.recentInstruments);
}

TEST (AppConfigTest, FormatsRecentInstrumentLabels)
{
    EXPECT_EQ (
        OpenHistory::formatRecentInstrumentLabel (
            juce::File ("/Library/Audio/Plug-Ins/VST3/Serum.vst3")),
        "Serum.vst3");

    EXPECT_EQ (
        OpenHistory::formatRecentInstrumentLabel (
            juce::File ("/Library/Audio/Plug-Ins/Components/Pianoteq.component")),
        "Pianoteq.component");

    EXPECT_EQ (
        OpenHistory::formatRecentInstrumentLabel (
            juce::File ("/Volumes/SSD_B/8dio/8Dio Electric Cello/Instruments/0 - Master.nki")),
        "8Dio Electric Cello/0 - Master.nki");

    EXPECT_EQ (
        OpenHistory::formatRecentInstrumentLabel (
            juce::File ("/Volumes/SSD_B/8dio/8Dio Electric Cello/Instruments/Articulations/Legato.nki")),
        "8Dio Electric Cello/Articulations/Legato.nki");

    EXPECT_EQ (
        OpenHistory::formatRecentInstrumentLabel (
            juce::File ("/Volumes/SSD_B/MyPiano/Grand.nki")),
        "MyPiano/Grand.nki");
}

TEST (PluginLoaderTest, SelectsNewestKontaktVersion)
{
    EXPECT_EQ (PluginLoader::parseKontaktVersion ("Kontakt"), 0);
    EXPECT_EQ (PluginLoader::parseKontaktVersion ("Kontakt 6"), 6);
    EXPECT_EQ (PluginLoader::parseKontaktVersion ("Kontakt 7"), 7);
    EXPECT_EQ (PluginLoader::parseKontaktVersion ("Kontakt 8"), 8);
    EXPECT_EQ (PluginLoader::parseKontaktVersion ("Serum"), -1);

    juce::Array<juce::File> files;
    files.add (juce::File ("/Library/Audio/Plug-Ins/VST3/Kontakt.vst3"));
    files.add (juce::File ("/Library/Audio/Plug-Ins/VST3/Kontakt 7.vst3"));
    files.add (juce::File ("/Library/Audio/Plug-Ins/VST3/Kontakt 8.vst3"));
    files.add (juce::File ("/Library/Audio/Plug-Ins/VST3/Kontakt 6.vst3"));

    const auto newest = PluginLoader::selectNewestKontaktFromFiles (files);
    ASSERT_TRUE (newest.has_value());
    EXPECT_EQ (newest->getFileName(), "Kontakt 8.vst3");
}

TEST (AudioHostEngineTest, GainFormattingAndLinearConversion)
{
    EXPECT_FLOAT_EQ (AudioHostEngine::dbToLinearGain (0.0f), 1.0f);
    EXPECT_FLOAT_EQ (AudioHostEngine::dbToLinearGain (AudioHostEngine::kMinGainDb), 0.0f);
    EXPECT_EQ (AudioHostEngine::formatGainDb (0.0f), "0.0 dB");
    EXPECT_EQ (AudioHostEngine::formatGainDb (6.0f), "+6.0 dB");
    EXPECT_EQ (AudioHostEngine::formatGainDb (-3.5f), "-3.5 dB");
}

TEST (SafetyLimiterTest, SanitizesNanInfAndLimitsLoudBlasts)
{
    SafetyLimiter limiter;
    limiter.prepare (48000.0);

    juce::AudioBuffer<float> buf (2, 128);
    buf.clear();

    // Inject NaN, +Inf, -Inf, corrupt 1e24 float, and loud musical +50.0/-25.0 blast samples
    buf.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
    buf.setSample (1, 0, std::numeric_limits<float>::infinity());
    buf.setSample (0, 1, -std::numeric_limits<float>::infinity());
    buf.setSample (1, 1, 7.28e24f);
    buf.setSample (0, 2, 50.0f);
    buf.setSample (1, 2, -25.0f);
    buf.setSample (0, 3, 0.25f);
    buf.setSample (1, 3, -0.25f);

    limiter.process (buf, 128);

    for (int ch = 0; ch < 2; ++ch)
    {
        for (int n = 0; n < 128; ++n)
        {
            const float s = buf.getSample (ch, n);
            ASSERT_TRUE (std::isfinite (s));
            EXPECT_LE (std::abs (s), SafetyLimiter::kHardCapLinear);
        }
    }

    EXPECT_FLOAT_EQ (buf.getSample (0, 0), 0.0f);
    EXPECT_FLOAT_EQ (buf.getSample (1, 0), 0.0f);
    EXPECT_FLOAT_EQ (buf.getSample (0, 1), 0.0f);
    EXPECT_FLOAT_EQ (buf.getSample (1, 1), 0.0f);
    EXPECT_NEAR (std::abs (buf.getSample (0, 2)), SafetyLimiter::kCeilingLinear, 1.0e-4f);
}

TEST (SafetyLimiterTest, PassesNormalLevelsTransparently)
{
    SafetyLimiter limiter;
    limiter.prepare (48000.0);

    juce::AudioBuffer<float> buf (2, 64);
    for (int n = 0; n < 64; ++n)
    {
        buf.setSample (0, n, 0.2f);
        buf.setSample (1, n, -0.3f);
    }

    limiter.process (buf, 64);
    EXPECT_FLOAT_EQ (buf.getSample (0, 32), 0.2f);
    EXPECT_FLOAT_EQ (buf.getSample (1, 32), -0.3f);
    EXPECT_FLOAT_EQ (limiter.getCurrentGain(), 1.0f);
}

TEST (AppClonerTest, BundleIdentifierSanitization)
{
    EXPECT_EQ (AppCloner::makeBundleIdentifier ("My Piano Standalone"),
               "com.domi.standalonevst.my-piano-standalone");
    EXPECT_EQ (AppCloner::makeBundleIdentifier ("  My Synth #2!  "),
               "com.domi.standalonevst.my-synth-2");
}

TEST (AppClonerTest, DetectsAndUpdatesOutdatedClonesOnlyWhenNeeded)
{
    TempDirGuard temp;
    const auto registryFile = temp.get().getChildFile ("standalone_apps.json");

    const auto masterApp = createFakeAppBundle (temp.get(), "Standalone VST", "binary-v1");
   #if JUCE_WINDOWS
    const auto cloneApp = temp.get().getChildFile ("My Piano Standalone.exe");
   #else
    const auto cloneApp = temp.get().getChildFile ("My Piano Standalone.app");
   #endif

    juce::String error;
    ASSERT_TRUE (AppCloner::cloneAppBundle (masterApp, cloneApp, registryFile, error)) << error;
   #if JUCE_WINDOWS
    EXPECT_TRUE (cloneApp.existsAsFile());
   #else
    EXPECT_TRUE (cloneApp.isDirectory());
   #endif

    // Immediately after cloning, executables match -> no update needed!
    EXPECT_FALSE (AppCloner::hasClonesNeedingUpdate (masterApp, registryFile));

    // Simulate rebuilding the master app with a newer binary.
    const auto masterExe = AppCloner::findBundleExecutable (masterApp);
    ASSERT_TRUE (masterExe.replaceWithText ("binary-v2-updated"));

    // Now an update IS needed!
    EXPECT_TRUE (AppCloner::hasClonesNeedingUpdate (masterApp, registryFile));

    // Run updater: only executable changes, Info.plist remains intact.
    error.clear();
    const int updated = AppCloner::updateOutdatedClones (masterApp, registryFile, error);
    EXPECT_EQ (updated, 1);
    EXPECT_TRUE (error.isEmpty()) << error;

    // After updating, no update is needed anymore.
    EXPECT_FALSE (AppCloner::hasClonesNeedingUpdate (masterApp, registryFile));

    const auto cloneExe = AppCloner::findBundleExecutable (cloneApp);
    EXPECT_EQ (cloneExe.loadFileAsString(), "binary-v2-updated");

   #if ! JUCE_WINDOWS
    // Verify Info.plist still has the clone's name.
    const auto plistContent = cloneApp.getChildFile ("Contents/Info.plist").loadFileAsString();
    EXPECT_TRUE (plistContent.contains ("My Piano Standalone"));
   #endif
}

}  // namespace
}  // namespace standalonevst
