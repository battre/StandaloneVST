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

#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>

namespace standalonevst
{

class AppCloner
{
public:
    /** Builds a valid reverse-DNS CFBundleIdentifier for a cloned standalone app name. */
    static juce::String makeBundleIdentifier (const juce::String& appName);

    /** Returns the executable file inside a macOS .app bundle (Contents/MacOS/<exec>). */
    static juce::File findBundleExecutable (const juce::File& appBundle);

    /** Computes the SHA-256 hex digest of a file (empty string if unreadable). */
    static juce::String computeFileSha256 (const juce::File& file);

    /** Loads all registered clone .app paths from the registry JSON file. */
    static juce::Array<juce::File> loadCloneRegistry (const juce::File& registryFile);

    /** Saves clone .app paths (deduplicated) to the registry JSON file. */
    static bool saveCloneRegistry (const juce::File& registryFile,
                                   const juce::Array<juce::File>& clones);

    /** Adds a clone .app bundle path to the registry. */
    static bool registerClone (const juce::File& registryFile, const juce::File& cloneAppBundle);

    /**
     * Returns all existing registered clone .app bundles whose executable differs from
     * currentAppBundle and should be updated by it.
     */
    static juce::Array<juce::File> findOutdatedClones (const juce::File& currentAppBundle,
                                                       const juce::File& registryFile);

    /** Convenience check used to decide whether "Update All Standalone Apps" should be visible. */
    static bool hasClonesNeedingUpdate (const juce::File& currentAppBundle,
                                        const juce::File& registryFile);

    /**
     * Clones sourceAppBundle to destinationAppBundle, patches its Info.plist
     * (CFBundleName, CFBundleDisplayName, CFBundleIdentifier), ad-hoc signs it,
     * and adds it to the clone registry.
     */
    static bool cloneAppBundle (const juce::File& sourceAppBundle,
                                const juce::File& destinationAppBundle,
                                const juce::File& registryFile,
                                juce::String& errorMessage);

    /**
     * Replaces only Contents/MacOS/<executable> in every outdated clone and ad-hoc re-signs it,
     * preserving Info.plist, icons, and all configs.
     * Returns the number of clones successfully updated.
     */
    static int updateOutdatedClones (const juce::File& sourceAppBundle,
                                     const juce::File& registryFile,
                                     juce::String& errorMessage);

private:
    static bool runProcess (const juce::StringArray& args, juce::String& output);
    static bool patchInfoPlist (const juce::File& infoPlistFile,
                                const juce::String& newAppName,
                                const juce::String& newBundleId,
                                juce::String& errorMessage);
    static void adHocCodesign (const juce::File& appBundle, bool deep);
};

}  // namespace standalonevst
