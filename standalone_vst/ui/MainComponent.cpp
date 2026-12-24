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

#include "MainComponent.h"

namespace standalonevst
{

MainComponent::MainComponent (
    std::function<void (int width, int height, bool isResizable)> onDesiredSizeChangedIn)
    : topBar (TopBarComponent::Callbacks {
          .onOpenAction = [this] (TopBarComponent::OpenMenuAction action)
          {
              openInstrumentDialog (action);
          },
          .onOpenRecentInstrument = [this] (const juce::File& file)
          {
              openRecentInstrument (file);
          },
          .getRecentInstruments = []
          {
              return AppConfig::loadOpenHistory (AppConfig::getOpenHistoryFile()).recentInstruments;
          },
          .onSaveClicked = [this] { saveConfigForAppName (AppConfig::getCurrentAppBundleName()); },
          .onGainChanged = [this] (float db) { audioEngine.setGainDb (db); },
          .onFxAction = [this] (int slot, TopBarComponent::FxMenuAction action)
          {
              handleFxAction (slot, action);
          },
          .onOptionsClicked = [this] { showAudioMidiOptions(); }
      }),
      onDesiredSizeChanged (std::move (onDesiredSizeChangedIn))
{
    addAndMakeVisible (topBar);
    setSize (TopBarComponent::kMinWidth, TopBarComponent::kBarHeight + kDefaultEmptyHeight);

    audioEngine.initialiseAudio (AppConfig::getGlobalAudioSettingsFile());
    startTimer (200);
}

MainComponent::~MainComponent()
{
    stopTimer();
    kontaktLoader.cancel();

    if (optionsDialog != nullptr)
        optionsDialog->exitModalState (0);

    for (auto& win : fxWindows)
        win.reset();

    detachInstrumentEditor();
    audioEngine.shutdownAudio();
}

void MainComponent::loadStartupConfig()
{
    const auto configFile = AppConfig::getConfigFileForAppName (AppConfig::getCurrentAppBundleName());
    const auto config = AppConfig::loadInstanceConfig (configFile);
    if (! config.has_value())
        return;

    lastOpenDirectory = config->lastOpenDirectory;
    loadedWindowPosition = config->windowPosition;

    audioEngine.setGainDb (config->gainDb);
    topBar.setGainDb (config->gainDb, false);

    if (config->instrument.has_value() && config->instrument->isValid())
    {
        if (const auto desc = AppConfig::parsePluginDescription (*config->instrument))
            loadInstrumentFromDescription (*desc, &(*config->instrument), nullptr);
    }

    for (int i = 0; i < AudioHostEngine::kNumFxSlots; ++i)
    {
        const auto& savedFx = config->fxSlots[static_cast<size_t> (i)];
        if (savedFx.has_value() && savedFx->isValid())
        {
            if (const auto desc = AppConfig::parsePluginDescription (*savedFx))
                loadFxFromDescription (i, *desc, &(*savedFx));
        }
    }
}

bool MainComponent::saveConfigForAppName (const juce::String& appName)
{
    AppInstanceConfig config;
    config.gainDb = audioEngine.getGainDb();
    config.lastOpenDirectory = lastOpenDirectory;

    if (auto* topLevel = getTopLevelComponent())
        config.windowPosition = topLevel->getPosition();

    if (auto* inst = audioEngine.getInstrument())
    {
        if (const auto& desc = audioEngine.getInstrumentDescription())
            config.instrument = AppConfig::capturePluginState (*inst, *desc, false);
    }

    for (int i = 0; i < AudioHostEngine::kNumFxSlots; ++i)
    {
        if (auto* fx = audioEngine.getFxPlugin (i))
        {
            if (const auto desc = audioEngine.getFxDescription (i))
            {
                config.fxSlots[static_cast<size_t> (i)] =
                    AppConfig::capturePluginState (*fx, *desc, audioEngine.isFxBypassed (i));
            }
        }
    }

    const auto configFile = AppConfig::getConfigFileForAppName (appName);
    return AppConfig::saveInstanceConfig (configFile, config);
}

juce::String MainComponent::getSuggestedStandaloneAppName() const
{
    if (const auto& desc = audioEngine.getInstrumentDescription())
    {
        if (desc->name.isNotEmpty())
            return desc->name + " Standalone";
    }
    return "Instrument Standalone";
}

void MainComponent::openInstrumentDialog (TopBarComponent::OpenMenuAction action)
{
    juce::File initialDir;
    juce::String title;
    juce::String patterns;

    switch (action)
    {
        case TopBarComponent::OpenMenuAction::openVst3:
           #if JUCE_WINDOWS
            initialDir = juce::File ("C:\\Program Files\\Common Files\\VST3");
           #else
            initialDir = juce::File ("/Library/Audio/Plug-Ins/VST3");
           #endif
            title = "Select a VST3 instrument";
            patterns = "*.vst3";
            break;

        case TopBarComponent::OpenMenuAction::openAu:
            initialDir = juce::File ("/Library/Audio/Plug-Ins/Components");
            title = "Select an AU instrument";
            patterns = "*.component";
            break;

        case TopBarComponent::OpenMenuAction::openKontakt:
        {
            const auto history = AppConfig::loadOpenHistory (AppConfig::getOpenHistoryFile());
            initialDir = juce::File (history.lastKontaktDirectory);
            title = "Select a Kontakt .nki instrument";
            patterns = "*.nki";
            break;
        }
    }

    if (! initialDir.isDirectory())
        initialDir = juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    activeFileChooser = std::make_unique<juce::FileChooser> (
        title,
        initialDir,
        patterns,
        true,
        false,
        this);

    activeFileChooser->launchAsync (
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& chooser)
        {
            const auto selected = chooser.getResult();
            activeFileChooser.reset();
            if (selected.exists())
                handleSelectedInstrumentFile (selected);
        });
}

void MainComponent::openRecentInstrument (const juce::File& file)
{
    if (! file.exists())
    {
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon,
            "Instrument Not Found",
            "The instrument file could not be found:\n" + file.getFullPathName());
        return;
    }

    handleSelectedInstrumentFile (file);
}

void MainComponent::recordRecentInstrument (const juce::File& file)
{
    const auto historyFile = AppConfig::getOpenHistoryFile();
    auto history = AppConfig::loadOpenHistory (historyFile);
    history.recordInstrument (file);
    AppConfig::saveOpenHistory (historyFile, history);
}

void MainComponent::handleSelectedInstrumentFile (const juce::File& file)
{
    lastOpenDirectory = file.getParentDirectory().getFullPathName();

    if (file.getFileExtension().equalsIgnoreCase (".nki"))
    {
        recordRecentInstrument (file);
        loadKontaktNki (file);
        return;
    }

    const auto descriptions = audioEngine.getPluginLoader().findPluginsInFile (file);
    if (descriptions.isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon,
            "Unable to Load Plugin",
            "No compatible VST3 or AU plugin was found in:\n" + file.getFullPathName());
        return;
    }

    recordRecentInstrument (file);

    if (descriptions.size() == 1)
    {
        loadInstrumentFromDescription (descriptions[0]);
    }
    else
    {
        pickPluginFromList (descriptions, [this] (const juce::PluginDescription& picked)
        {
            loadInstrumentFromDescription (picked);
        });
    }
}

void MainComponent::loadKontaktNki (const juce::File& nkiFile)
{
    const auto kontaktVst3 = PluginLoader::findNewestKontaktVst3();
    if (! kontaktVst3.has_value())
    {
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon,
            "Kontakt Not Found",
           #if JUCE_WINDOWS
            "Could not find a Native Instruments Kontakt VST3 in C:\\Program Files\\Common Files\\VST3.");
           #else
            "Could not find a Native Instruments Kontakt VST3 in /Library/Audio/Plug-Ins/VST3.");
           #endif
        return;
    }

    const auto descriptions = audioEngine.getPluginLoader().findPluginsInFile (*kontaktVst3);
    if (descriptions.isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon,
            "Kontakt Load Failed",
            "Failed to inspect Kontakt VST3 at:\n" + kontaktVst3->getFullPathName());
        return;
    }

    // Always start a fresh Kontakt instance when opening a new .nki so it replaces
    // rather than appending to an existing multi-rack.
    loadInstrumentFromDescription (descriptions[0], nullptr, &nkiFile);
}

void MainComponent::loadInstrumentFromDescription (const juce::PluginDescription& desc,
                                                   const SavedPluginState* stateToRestore,
                                                   const juce::File* nkiToDrop)
{
    kontaktLoader.cancel();
    detachInstrumentEditor();
    audioEngine.clearInstrument();

    juce::String error;
    auto instance = audioEngine.getPluginLoader().createPluginInstance (
        desc, audioEngine.getSampleRate(), audioEngine.getBlockSize(), error);

    if (instance == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon,
            "Plugin Load Error",
            "Failed to load " + desc.name + ":\n" + error);
        repaint();
        return;
    }

    // Prepare the plugin BEFORE restoring state (some VST3 instruments
    // corrupt their DSP state if setStateInformation is called before prepareToPlay).
    audioEngine.setInstrument (
        std::move (instance),
        desc,
        [stateToRestore] (juce::AudioPluginInstance& preparedPlugin)
        {
            if (stateToRestore != nullptr)
                AppConfig::restorePluginState (preparedPlugin, *stateToRestore);
        });
    attachInstrumentEditor();

    if (nkiToDrop != nullptr && instrumentEditor != nullptr)
    {
        statusBannerText = "Loading " + nkiToDrop->getFileName() + " into Kontakt...";
        repaint();

        kontaktLoader.startLoading (
            instrumentEditor.get(),
            *nkiToDrop,
            [this] (bool success, const juce::String& errorMessage)
            {
                statusBannerText.clear();
                repaint();
                if (! success && errorMessage.isNotEmpty())
                {
                    juce::AlertWindow::showMessageBoxAsync (
                        juce::MessageBoxIconType::WarningIcon,
                        "Kontakt NKI Load",
                        errorMessage);
                }
            });
    }
}

void MainComponent::attachInstrumentEditor()
{
    auto* inst = audioEngine.getInstrument();
    if (inst == nullptr)
        return;

    instrumentEditor.reset (inst->createEditorAndMakeActive());
    if (instrumentEditor == nullptr)
        return;

    instrumentEditor->addComponentListener (this);
    addAndMakeVisible (instrumentEditor.get());

    lastKnownEditorWidth = instrumentEditor->getWidth();
    lastKnownEditorHeight = instrumentEditor->getHeight();
    syncWindowToEditorSize();
}

void MainComponent::detachInstrumentEditor()
{
    if (instrumentEditor != nullptr)
    {
        instrumentEditor->removeComponentListener (this);
        removeChildComponent (instrumentEditor.get());
        instrumentEditor.reset();
    }

    lastKnownEditorWidth = 0;
    lastKnownEditorHeight = 0;
}

void MainComponent::syncWindowToEditorSize()
{
    if (isSyncingEditorSize)
        return;

    const juce::ScopedValueSetter<bool> guard (isSyncingEditorSize, true);

    if (instrumentEditor == nullptr)
    {
        if (onDesiredSizeChanged)
            onDesiredSizeChanged (TopBarComponent::kMinWidth,
                                  TopBarComponent::kBarHeight + kDefaultEmptyHeight,
                                  false);
        return;
    }

    const int editorW = juce::jmax (1, instrumentEditor->getWidth());
    const int editorH = juce::jmax (1, instrumentEditor->getHeight());
    const int desiredW = juce::jmax (TopBarComponent::kMinWidth, editorW);
    const int desiredH = TopBarComponent::kBarHeight + editorH;

    lastKnownEditorWidth = editorW;
    lastKnownEditorHeight = editorH;

    if (onDesiredSizeChanged)
        onDesiredSizeChanged (desiredW, desiredH, instrumentEditor->isResizable());

    resized();
}

void MainComponent::handleFxAction (int slotIndex, TopBarComponent::FxMenuAction action)
{
    switch (action)
    {
        case TopBarComponent::FxMenuAction::load:
            openFxDialog (slotIndex);
            break;
        case TopBarComponent::FxMenuAction::clear:
            clearFxSlot (slotIndex);
            break;
        case TopBarComponent::FxMenuAction::config:
            showFxEditor (slotIndex);
            break;
        case TopBarComponent::FxMenuAction::toggleBypass:
            toggleFxBypass (slotIndex);
            break;
    }
}

void MainComponent::openFxDialog (int slotIndex)
{
    juce::File initialDir (lastOpenDirectory);
    if (! initialDir.isDirectory())
    {
       #if JUCE_WINDOWS
        initialDir = juce::File ("C:\\Program Files\\Common Files\\VST3");
       #else
        initialDir = juce::File ("/Library/Audio/Plug-Ins/VST3");
       #endif
    }
    if (! initialDir.isDirectory())
        initialDir = juce::File::getSpecialLocation (juce::File::userHomeDirectory);

   #if JUCE_MAC
    const juce::String title = "Select a VST3 or AU Effect for FX " + juce::String (slotIndex + 1);
    const juce::String patterns = "*.vst3;*.component";
   #else
    const juce::String title = "Select a VST3 Effect for FX " + juce::String (slotIndex + 1);
    const juce::String patterns = "*.vst3";
   #endif

    activeFileChooser = std::make_unique<juce::FileChooser> (
        title,
        initialDir,
        patterns,
        true,
        false,
        this);

    activeFileChooser->launchAsync (
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this, slotIndex] (const juce::FileChooser& chooser)
        {
            const auto selected = chooser.getResult();
            activeFileChooser.reset();
            if (! selected.exists())
                return;

            lastOpenDirectory = selected.getParentDirectory().getFullPathName();
            const auto descriptions = audioEngine.getPluginLoader().findPluginsInFile (selected);
            if (descriptions.isEmpty())
            {
                juce::AlertWindow::showMessageBoxAsync (
                    juce::MessageBoxIconType::WarningIcon,
                    "Unable to Load Effect",
                    "No compatible VST3 or AU effect was found in:\n" + selected.getFullPathName());
                return;
            }

            if (descriptions.size() == 1)
            {
                loadFxFromDescription (slotIndex, descriptions[0]);
            }
            else
            {
                pickPluginFromList (descriptions, [this, slotIndex] (const juce::PluginDescription& picked)
                {
                    loadFxFromDescription (slotIndex, picked);
                });
            }
        });
}

void MainComponent::loadFxFromDescription (int slotIndex,
                                           const juce::PluginDescription& desc,
                                           const SavedPluginState* stateToRestore)
{
    if (slotIndex < 0 || slotIndex >= AudioHostEngine::kNumFxSlots)
        return;

    fxWindows[static_cast<size_t> (slotIndex)].reset();

    juce::String error;
    auto instance = audioEngine.getPluginLoader().createPluginInstance (
        desc, audioEngine.getSampleRate(), audioEngine.getBlockSize(), error);

    if (instance == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon,
            "Effect Load Error",
            "Failed to load " + desc.name + ":\n" + error);
        return;
    }

    audioEngine.setFxSlot (
        slotIndex,
        std::move (instance),
        desc,
        [stateToRestore] (juce::AudioPluginInstance& preparedPlugin)
        {
            if (stateToRestore != nullptr)
                AppConfig::restorePluginState (preparedPlugin, *stateToRestore);
        });
    if (stateToRestore != nullptr)
        audioEngine.setFxBypassed (slotIndex, stateToRestore->bypassed);

    updateFxButtonUi (slotIndex);
}

void MainComponent::showFxEditor (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= AudioHostEngine::kNumFxSlots)
        return;

    auto& win = fxWindows[static_cast<size_t> (slotIndex)];
    if (win != nullptr)
    {
        win->toFront (true);
        return;
    }

    auto* fx = audioEngine.getFxPlugin (slotIndex);
    if (fx == nullptr)
        return;

    auto* editor = fx->createEditorAndMakeActive();
    if (editor == nullptr)
        return;

    const auto desc = audioEngine.getFxDescription (slotIndex);
    const juce::String title = "FX " + juce::String (slotIndex + 1) + ": "
                               + (desc.has_value() ? desc->name : fx->getName());

    win = std::make_unique<FxEditorWindow> (
        title,
        editor,
        [this, slotIndex]
        {
            fxWindows[static_cast<size_t> (slotIndex)].reset();
        });
}

void MainComponent::clearFxSlot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= AudioHostEngine::kNumFxSlots)
        return;

    fxWindows[static_cast<size_t> (slotIndex)].reset();
    audioEngine.clearFxSlot (slotIndex);
    updateFxButtonUi (slotIndex);
}

void MainComponent::toggleFxBypass (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= AudioHostEngine::kNumFxSlots)
        return;

    audioEngine.setFxBypassed (slotIndex, ! audioEngine.isFxBypassed (slotIndex));
    updateFxButtonUi (slotIndex);
}

void MainComponent::updateFxButtonUi (int slotIndex)
{
    const auto desc = audioEngine.getFxDescription (slotIndex);
    const bool hasPlugin = audioEngine.getFxPlugin (slotIndex) != nullptr;
    const juce::String name = desc.has_value() ? desc->name : juce::String();
    topBar.setFxSlotState (slotIndex, name, hasPlugin, audioEngine.isFxBypassed (slotIndex));
}

void MainComponent::pickPluginFromList (
    const juce::Array<juce::PluginDescription>& descriptions,
    std::function<void (const juce::PluginDescription&)> onPicked)
{
    juce::PopupMenu menu;
    for (int i = 0; i < descriptions.size(); ++i)
    {
        const auto& d = descriptions[i];
        juce::String label = d.name;
        if (d.pluginFormatName.isNotEmpty())
            label += " (" + d.pluginFormatName + ")";
        menu.addItem (i + 1, label);
    }

    menu.showMenuAsync (
        juce::PopupMenu::Options().withTargetComponent (&topBar),
        [descriptions, pickedCallback = std::move (onPicked)] (int result)
        {
            if (result > 0 && result <= descriptions.size() && pickedCallback)
                pickedCallback (descriptions[result - 1]);
        });
}

void MainComponent::showAudioMidiOptions()
{
    if (optionsDialog != nullptr)
    {
        optionsDialog->toFront (true);
        return;
    }

    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (
        audioEngine.getDeviceManager(),
        0, 0,      // Audio inputs (not needed for instruments)
        1, 2,      // Stereo audio outputs
        true,      // Show MIDI input options
        false,     // Show MIDI output selector
        true,      // Show channels as stereo pairs
        false);    // Hide advanced options
    selector->setSize (500, 420);

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned (selector.release());
    opts.dialogTitle = "Audio / MIDI Settings";
    opts.dialogBackgroundColour = juce::Colour (0xff1e2025);
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = false;

    optionsDialog = opts.launchAsync();
}

void MainComponent::componentMovedOrResized (juce::Component& component,
                                             bool /*wasMoved*/,
                                             bool wasResized)
{
    if (&component == instrumentEditor.get() && wasResized && ! isSyncingEditorSize)
        syncWindowToEditorSize();
}

void MainComponent::timerCallback()
{
    if (instrumentEditor == nullptr || isSyncingEditorSize)
        return;

    if (instrumentEditor->getWidth() != lastKnownEditorWidth
        || instrumentEditor->getHeight() != lastKnownEditorHeight)
    {
        syncWindowToEditorSize();
    }
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16181d));

    if (instrumentEditor == nullptr)
    {
        auto area = getLocalBounds().withTrimmedTop (TopBarComponent::kBarHeight);
        g.setColour (juce::Colour (0xff7d8594));
        g.setFont (juce::FontOptions (15.0f));
        g.drawFittedText ("No instrument loaded.\nClick \"Open\" to select a VST3, AU, or Kontakt .nki file.",
                          area.reduced (24),
                          juce::Justification::centred,
                          2);
    }
    else if (statusBannerText.isNotEmpty())
    {
        auto banner = getLocalBounds().withTrimmedTop (TopBarComponent::kBarHeight).removeFromBottom (24);
        g.setColour (juce::Colour (0xcc1e2025));
        g.fillRect (banner);
        g.setColour (juce::Colour (0xffe6eaf0));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (statusBannerText, banner.reduced (8, 0), juce::Justification::centredLeft);
    }
}

void MainComponent::resized()
{
    topBar.setBounds (0, 0, getWidth(), TopBarComponent::kBarHeight);

    if (instrumentEditor != nullptr)
    {
        const juce::ScopedValueSetter<bool> guard (isSyncingEditorSize, true);

        const int availW = getWidth();
        const int availH = juce::jmax (1, getHeight() - TopBarComponent::kBarHeight);

        if (instrumentEditor->isResizable())
        {
            // If user dragged the window larger, let a resizable plugin fill the area
            // (while keeping it centered if narrower than kMinWidth).
            const int targetW = juce::jmax (instrumentEditor->getWidth(),
                                            availW > TopBarComponent::kMinWidth ? availW : instrumentEditor->getWidth());
            if (availW != instrumentEditor->getWidth() || availH != instrumentEditor->getHeight())
            {
                if (availW >= TopBarComponent::kMinWidth && targetW == availW)
                    instrumentEditor->setSize (availW, availH);
            }
        }

        const int x = juce::jmax (0, (availW - instrumentEditor->getWidth()) / 2);
        instrumentEditor->setTopLeftPosition (x, TopBarComponent::kBarHeight);
        lastKnownEditorWidth = instrumentEditor->getWidth();
        lastKnownEditorHeight = instrumentEditor->getHeight();
    }
}

}  // namespace standalonevst
