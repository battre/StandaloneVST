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

#include <standalone_vst/standalone_vst.h>
#include <BinaryData.h>
#include <cstdlib>

namespace standalonevst
{

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow (const juce::String& name)
        : juce::DocumentWindow (name,
                                juce::Colour (0xff16181d),
                                juce::DocumentWindow::minimiseButton | juce::DocumentWindow::closeButton)
    {
        setUsingNativeTitleBar (true);
        setIcon (juce::ImageCache::getFromMemory (BinaryData::icon_256_png,
                                                  BinaryData::icon_256_pngSize));

        mainComponent = std::make_unique<MainComponent> (
            [this] (int w, int h, bool isResizable)
            {
                applyDesiredContentSize (w, h, isResizable);
            });

        setContentNonOwned (mainComponent.get(), true);
        setResizeLimits (TopBarComponent::kMinWidth,
                         TopBarComponent::kBarHeight + 100,
                         10000,
                         10000);
        setResizable (false, false);

        centreWithSize (getWidth(), getHeight());
        setVisible (true);

        // Load persisted plugin/state after the window is visible so plugin editors
        // (including Kontakt) attach cleanly to a live NSWindow.
        mainComponent->loadStartupConfig();

        if (const auto savedPos = mainComponent->getLoadedWindowPosition())
        {
            const auto displays = juce::Desktop::getInstance().getDisplays().getTotalBounds (true);
            if (displays.contains (*savedPos))
                setTopLeftPosition (*savedPos);
        }
    }

    ~MainWindow() override
    {
        clearContentComponent();
        mainComponent.reset();
    }

    MainComponent& getMainComponent() noexcept { return *mainComponent; }

    void closeButtonPressed() override
    {
        // Always quit silently as configured.
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

private:
    void applyDesiredContentSize (int contentWidth, int contentHeight, bool isResizable)
    {
        setResizable (isResizable, false);
        setResizeLimits (TopBarComponent::kMinWidth,
                         TopBarComponent::kBarHeight + 100,
                         10000,
                         10000);

        const auto border = getPeer() != nullptr ? getPeer()->getFrameSize() : juce::BorderSize<int>();
        const int totalW = contentWidth + border.getLeftAndRight();
        const int totalH = contentHeight + border.getTopAndBottom();

        if (getWidth() != totalW || getHeight() != totalH)
            setSize (totalW, totalH);
    }

    std::unique_ptr<MainComponent> mainComponent;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

class StandaloneVSTApplication final : public juce::JUCEApplication,
                                       public juce::MenuBarModel
{
public:
    enum MenuCommandId
    {
        cmdSave = 1001,
        cmdSaveAsStandaloneApp = 1002,
        cmdUpdateAllStandaloneApps = 1003
    };

    const juce::String getApplicationName() override
    {
        return AppConfig::getCurrentAppBundleName();
    }

    const juce::String getApplicationVersion() override
    {
        return JUCE_APPLICATION_VERSION_STRING;
    }

    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& /*commandLine*/) override
    {
        mainWindow = std::make_unique<MainWindow> (getApplicationName());

       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (this);
       #else
        mainWindow->setMenuBar (this);
       #endif
    }

    void shutdown() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #else
        if (mainWindow != nullptr)
            mainWindow->setMenuBar (nullptr);
       #endif
        cloneFileChooser.reset();
        mainWindow.reset();

       #if ! JUCE_DEBUG
        // All windows, plugin instances, and audio/MIDI devices have been cleanly
        // released above. Skip C++ static destructors (__cxa_finalize_ranges) in
        // Release builds so third-party plugins with leaked background threads
        // (e.g. Arturia AU/VST3 timers, Kontakt ProcessMonitor) cannot crash or
        // hang during process exit.
        std::_Exit (0);
       #endif
    }

    void systemRequestedQuit() override
    {
        quit();
    }

    void anotherInstanceStarted (const juce::String& /*commandLine*/) override {}

    // ── juce::MenuBarModel ──────────────────────────────────────────────────
    juce::StringArray getMenuBarNames() override
    {
        return { "File" };
    }

    juce::PopupMenu getMenuForIndex (int topLevelMenuIndex, const juce::String& /*menuName*/) override
    {
        juce::PopupMenu menu;
        if (topLevelMenuIndex == 0)
        {
            menu.addItem (cmdSave, "Save");
            menu.addItem (cmdSaveAsStandaloneApp, "Save as Standalone App...");

            const auto currentBundle =
                juce::File::getSpecialLocation (juce::File::currentApplicationFile);
            if (AppCloner::hasClonesNeedingUpdate (currentBundle, AppConfig::getCloneRegistryFile()))
            {
                menu.addSeparator();
                menu.addItem (cmdUpdateAllStandaloneApps, "Update All Standalone Apps");
            }
        }
        return menu;
    }

    void menuItemSelected (int menuItemID, int /*topLevelMenuIndex*/) override
    {
        if (mainWindow == nullptr)
            return;

        switch (menuItemID)
        {
            case cmdSave:
                mainWindow->getMainComponent().saveConfigForAppName (getApplicationName());
                break;
            case cmdSaveAsStandaloneApp:
                promptSaveAsStandaloneApp();
                break;
            case cmdUpdateAllStandaloneApps:
                runUpdateAllStandaloneApps();
                break;
            default:
                break;
        }
    }

private:
    void promptSaveAsStandaloneApp()
    {
        if (mainWindow == nullptr)
            return;

       #if JUCE_WINDOWS
        const auto defaultDir =
            juce::File::getSpecialLocation (juce::File::currentApplicationFile).getParentDirectory();
        const juce::String ext = ".exe";
        const juce::String filter = "*.exe";
       #else
        juce::File defaultDir ("/Applications");
        if (! defaultDir.hasWriteAccess())
        {
            defaultDir = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                             .getChildFile ("Applications");
            defaultDir.createDirectory();
        }
        const juce::String ext = ".app";
        const juce::String filter = "*.app";
       #endif

        const auto suggestedName =
            AppConfig::sanitizeFileName (mainWindow->getMainComponent().getSuggestedStandaloneAppName());
        const auto initialFile = defaultDir.getChildFile (suggestedName + ext);

        cloneFileChooser = std::make_unique<juce::FileChooser> (
            "Save as Standalone App",
            initialFile,
            filter,
            true,
            false,
            mainWindow.get());

        cloneFileChooser->launchAsync (
            juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
            [this, ext] (const juce::FileChooser& chooser)
            {
                auto dest = chooser.getResult();
                cloneFileChooser.reset();
                if (dest.getFullPathName().isEmpty() || mainWindow == nullptr)
                    return;

                if (! dest.getFileExtension().equalsIgnoreCase (ext))
                    dest = dest.withFileExtension (ext);

                const auto currentBundle =
                    juce::File::getSpecialLocation (juce::File::currentApplicationFile);
                juce::String error;
                if (! AppCloner::cloneAppBundle (
                        currentBundle, dest, AppConfig::getCloneRegistryFile(), error))
                {
                    juce::AlertWindow::showMessageBoxAsync (
                        juce::MessageBoxIconType::WarningIcon,
                        "Save as Standalone App Failed",
                        error);
                    return;
                }

                const auto newAppName = dest.getFileNameWithoutExtension();
                mainWindow->getMainComponent().saveConfigForAppName (newAppName);
                menuItemsChanged();

                juce::AlertWindow::showMessageBoxAsync (
                    juce::MessageBoxIconType::InfoIcon,
                    "Standalone App Created",
                    "Created \"" + dest.getFileName() + "\" at:\n" + dest.getFullPathName());
            });
    }

    void runUpdateAllStandaloneApps()
    {
        const auto currentBundle =
            juce::File::getSpecialLocation (juce::File::currentApplicationFile);
        juce::String error;
        const int updated = AppCloner::updateOutdatedClones (
            currentBundle, AppConfig::getCloneRegistryFile(), error);

        menuItemsChanged();

        if (error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (
                juce::MessageBoxIconType::WarningIcon,
                "Update Completed with Warnings",
                "Updated " + juce::String (updated) + " app(s).\n\nErrors:\n" + error);
        }
        else
        {
            juce::AlertWindow::showMessageBoxAsync (
                juce::MessageBoxIconType::InfoIcon,
                "Standalone Apps Updated",
                "Successfully updated " + juce::String (updated) + " standalone app(s).");
        }
    }

    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<juce::FileChooser> cloneFileChooser;
};

}  // namespace standalonevst

START_JUCE_APPLICATION (standalonevst::StandaloneVSTApplication)
