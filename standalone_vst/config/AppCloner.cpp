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

#include "AppCloner.h"

namespace standalonevst
{

juce::String AppCloner::makeBundleIdentifier (const juce::String& appName)
{
    juce::String slug;
    bool lastWasDash = false;

    const auto lower = appName.trim().toLowerCase();
    for (int i = 0; i < lower.length(); ++i)
    {
        const auto ch = lower[i];
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))
        {
            slug += ch;
            lastWasDash = false;
        }
        else if (! lastWasDash && slug.isNotEmpty())
        {
            slug += '-';
            lastWasDash = true;
        }
    }

    slug = slug.trimCharactersAtEnd ("-");
    if (slug.isEmpty())
        slug = "instance";

    return "com.domi.standalonevst." + slug;
}

juce::File AppCloner::findBundleExecutable (const juce::File& appBundle)
{
   #if JUCE_WINDOWS
    return appBundle.existsAsFile() ? appBundle : juce::File();
   #else
    const auto macosDir = appBundle.getChildFile ("Contents/MacOS");
    if (! macosDir.isDirectory())
        return {};

    // Prefer "Standalone VST" if present, otherwise first regular file in Contents/MacOS.
    const auto preferred = macosDir.getChildFile ("Standalone VST");
    if (preferred.existsAsFile())
        return preferred;

    const auto files = macosDir.findChildFiles (juce::File::findFiles, false);
    if (! files.isEmpty())
        return files[0];

    return {};
   #endif
}

juce::String AppCloner::computeFileSha256 (const juce::File& file)
{
    if (! file.existsAsFile())
        return {};

    return juce::SHA256 (file).toHexString();
}

juce::Array<juce::File> AppCloner::loadCloneRegistry (const juce::File& registryFile)
{
    juce::Array<juce::File> result;
    if (! registryFile.existsAsFile())
        return result;

    const auto parsed = juce::JSON::parse (registryFile);
    if (! parsed.isObject())
        return result;

    const auto appsVar = parsed.getProperty ("apps", juce::var());
    if (auto* arr = appsVar.getArray())
    {
        for (const auto& item : *arr)
        {
            const auto path = item.toString().trim();
            if (path.isNotEmpty())
                result.addIfNotAlreadyThere (juce::File (path));
        }
    }

    return result;
}

bool AppCloner::saveCloneRegistry (const juce::File& registryFile,
                                   const juce::Array<juce::File>& clones)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("version", 1);

    juce::Array<juce::var> apps;
    juce::StringArray seen;
    for (const auto& f : clones)
    {
        const auto path = f.getFullPathName();
        if (path.isNotEmpty() && ! seen.contains (path))
        {
            seen.add (path);
            apps.add (path);
        }
    }
    root->setProperty ("apps", apps);

    registryFile.getParentDirectory().createDirectory();
    return registryFile.replaceWithText (juce::JSON::toString (juce::var (root), false));
}

bool AppCloner::registerClone (const juce::File& registryFile, const juce::File& cloneAppBundle)
{
    auto clones = loadCloneRegistry (registryFile);
    clones.addIfNotAlreadyThere (cloneAppBundle);
    return saveCloneRegistry (registryFile, clones);
}

juce::Array<juce::File> AppCloner::findOutdatedClones (const juce::File& currentAppBundle,
                                                       const juce::File& registryFile)
{
    juce::Array<juce::File> outdated;

    const auto currentExe = findBundleExecutable (currentAppBundle);
    const auto currentHash = computeFileSha256 (currentExe);
    if (currentHash.isEmpty())
        return outdated;

    const bool isMasterApp = currentAppBundle.getFileNameWithoutExtension()
                                 .equalsIgnoreCase ("Standalone VST");
    const auto currentMtime = currentExe.getLastModificationTime();
    const auto currentCanonical = currentAppBundle.getFullPathName();

    const auto registered = loadCloneRegistry (registryFile);
    for (const auto& cloneBundle : registered)
    {
       #if JUCE_WINDOWS
        if (! cloneBundle.existsAsFile())
            continue;
       #else
        if (! cloneBundle.isDirectory())
            continue;
       #endif
        if (cloneBundle.getFullPathName() == currentCanonical)
            continue;

        const auto cloneExe = findBundleExecutable (cloneBundle);
        const auto cloneHash = computeFileSha256 (cloneExe);
        if (cloneHash.isEmpty() || cloneHash == currentHash)
            continue;

        // Always allow the master "Standalone VST" app to update differing clones;
        // for any other instance, only offer updates if the running binary is strictly newer.
        if (isMasterApp || currentMtime > cloneExe.getLastModificationTime())
            outdated.add (cloneBundle);
    }

    return outdated;
}

bool AppCloner::hasClonesNeedingUpdate (const juce::File& currentAppBundle,
                                        const juce::File& registryFile)
{
    return ! findOutdatedClones (currentAppBundle, registryFile).isEmpty();
}

bool AppCloner::runProcess (const juce::StringArray& args, juce::String& output)
{
    juce::ChildProcess proc;
    if (! proc.start (args))
    {
        output = "Failed to start process: " + args.joinIntoString (" ");
        return false;
    }

    output = proc.readAllProcessOutput();
    proc.waitForProcessToFinish (30000);
    return proc.getExitCode() == 0;
}

bool AppCloner::patchInfoPlist (const juce::File& infoPlistFile,
                                const juce::String& newAppName,
                                const juce::String& newBundleId,
                                juce::String& errorMessage)
{
    if (! infoPlistFile.existsAsFile())
    {
        errorMessage = "Info.plist not found at " + infoPlistFile.getFullPathName();
        return false;
    }

    const juce::String plistPath = infoPlistFile.getFullPathName();
    const auto setOrAdd = [&] (const juce::String& key, const juce::String& value) -> bool
    {
        juce::String out;
        if (runProcess ({ "/usr/libexec/PlistBuddy", "-c", "Set :" + key + " " + value, plistPath }, out))
            return true;
        if (runProcess ({ "/usr/libexec/PlistBuddy", "-c", "Add :" + key + " string " + value, plistPath }, out))
            return true;
        errorMessage = "Failed to update Info.plist key " + key + ": " + out;
        return false;
    };

    if (! setOrAdd ("CFBundleName", newAppName))
        return false;
    if (! setOrAdd ("CFBundleDisplayName", newAppName))
        return false;
    if (! setOrAdd ("CFBundleIdentifier", newBundleId))
        return false;

    return true;
}

void AppCloner::adHocCodesign (const juce::File& appBundle, bool deep)
{
    juce::StringArray args { "/usr/bin/codesign", "--force" };
    if (deep)
        args.add ("--deep");
    args.add ("--sign");
    args.add ("-");
    args.add (appBundle.getFullPathName());

    juce::String out;
    runProcess (args, out);
}

bool AppCloner::cloneAppBundle (const juce::File& sourceAppBundle,
                                const juce::File& destinationAppBundle,
                                const juce::File& registryFile,
                                juce::String& errorMessage)
{
   #if JUCE_WINDOWS
    if (! sourceAppBundle.existsAsFile())
    {
        errorMessage = "Source executable not found: " + sourceAppBundle.getFullPathName();
        return false;
    }

    if (destinationAppBundle.getFullPathName().equalsIgnoreCase (sourceAppBundle.getFullPathName()))
    {
        errorMessage = "Destination cannot be the same as the currently running application.";
        return false;
    }

    destinationAppBundle.getParentDirectory().createDirectory();
    if (! sourceAppBundle.copyFileTo (destinationAppBundle))
    {
        errorMessage = "Failed to copy executable to:\n" + destinationAppBundle.getFullPathName();
        return false;
    }

    registerClone (registryFile, destinationAppBundle);
    return true;
   #else
    if (! sourceAppBundle.isDirectory())
    {
        errorMessage = "Source application bundle not found: " + sourceAppBundle.getFullPathName();
        return false;
    }

    if (destinationAppBundle.getFullPathName() == sourceAppBundle.getFullPathName())
    {
        errorMessage = "Destination cannot be the same as the currently running application.";
        return false;
    }

    if (destinationAppBundle.exists())
    {
        if (! destinationAppBundle.deleteRecursively())
        {
            errorMessage = "Could not overwrite existing bundle: " + destinationAppBundle.getFullPathName();
            return false;
        }
    }

    destinationAppBundle.getParentDirectory().createDirectory();

    juce::String cpOut;
    if (! runProcess ({ "/bin/cp", "-R", sourceAppBundle.getFullPathName(),
                        destinationAppBundle.getFullPathName() },
                      cpOut))
    {
        errorMessage = "Failed to copy application bundle:\n" + cpOut;
        return false;
    }

    const auto newAppName = destinationAppBundle.getFileNameWithoutExtension();
    const auto newBundleId = makeBundleIdentifier (newAppName);
    const auto infoPlist = destinationAppBundle.getChildFile ("Contents/Info.plist");

    if (! patchInfoPlist (infoPlist, newAppName, newBundleId, errorMessage))
        return false;

    adHocCodesign (destinationAppBundle, true);
    registerClone (registryFile, destinationAppBundle);
    return true;
   #endif
}

int AppCloner::updateOutdatedClones (const juce::File& sourceAppBundle,
                                     const juce::File& registryFile,
                                     juce::String& errorMessage)
{
    const auto sourceExe = findBundleExecutable (sourceAppBundle);
    if (! sourceExe.existsAsFile())
    {
        errorMessage = "Current application executable not found.";
        return 0;
    }

    const auto outdated = findOutdatedClones (sourceAppBundle, registryFile);
    int updatedCount = 0;
    juce::StringArray errors;

    for (const auto& cloneBundle : outdated)
    {
        const auto cloneExe = findBundleExecutable (cloneBundle);
        if (! cloneExe.existsAsFile())
        {
            errors.add (cloneBundle.getFileName() + ": executable not found");
            continue;
        }

        if (! sourceExe.copyFileTo (cloneExe))
        {
            errors.add (cloneBundle.getFileName() + ": failed to replace executable");
            continue;
        }

       #if ! JUCE_WINDOWS
        cloneExe.setExecutePermission (true);
        adHocCodesign (cloneBundle, false);
       #endif
        ++updatedCount;
    }

    if (! errors.isEmpty())
        errorMessage = errors.joinIntoString ("\n");

    return updatedCount;
}

}  // namespace standalonevst
