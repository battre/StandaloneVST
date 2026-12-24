# Standalone VST

A lightweight cross-platform (**macOS** & **Windows**) standalone host for **VST3**, **AudioUnit (AU, macOS)**, and **Native Instruments Kontakt (`.nki`)** instruments.

## Purpose

Many virtual instruments do not ship with a standalone application, forcing you to open a full DAW and create an instrument track just to play or audition a sound. **Standalone VST** lets you launch any VST3/AU instrument—or directly open a Kontakt `.nki` patch—in a minimal window with its native UI displayed inline.

Each application bundle stores its configuration under its own bundle name, so you can create dedicated standalone apps (e.g., `My Piano Standalone.app`) that immediately reload their instrument, preset, gain, and effects chain on startup, and run multiple instances side by side.

## Features

- **Inline Plugin UI**: Displays the instrument's editor directly below a compact top toolbar and dynamically resizes the window when the plugin changes size.
- **Signal Chain**: `MIDI Input (Global) → Instrument → Pre-FX Gain → FX 1 → FX 2 → Audio Output (Global)`
- **Formats**: Direct loading of `.vst3`, `.component` (AU), and `.nki` files (with a picker popup if a plugin bundle contains multiple plugins).
- **Kontakt `.nki` Support**: Automatically finds the newest installed Native Instruments Kontakt VST3, opens a fresh instance, and loads the `.nki` via synthetic drag-and-drop (`NSDraggingInfo` on macOS, OLE `IDropTarget` / `WM_DROPFILES` on Windows). Saved Kontakt instances restore directly from their saved VST3 state on subsequent launches.
- **Two Post-Gain FX Slots**: Each FX button opens a menu to **Load…**, **Config** (floating editor window), **Bypass**, or **Clear**.
- **Global Audio & MIDI Settings**: Configured once via **Options** and shared across all standalone instances.
- **Dedicated Standalone Apps & Seamless Updates**: Clone the app for any instrument via **File → Save as Standalone App…**. When you rebuild `Standalone VST.app`, **File → Update All Standalone Apps** appears automatically and updates only the binaries of outdated clones—leaving `Info.plist`, icons, and configs intact.

---

## Building from Source

### Prerequisites

- macOS 11.0 or later (builds a universal `arm64` + `x86_64` binary)
- Xcode Command Line Tools (`xcode-select --install`)
- CMake 3.25 or later (`brew install cmake`)

Dependencies (JUCE 9.0.6 and GoogleTest 1.14.0) are managed automatically via CPM into `libs/`.

### macOS

Supported: macOS 11 Big Sur or newer, Apple Silicon or Intel.  Builds a
universal binary (works on both architectures regardless of which Mac you
build on).

**1. Install Xcode command-line tools.**  Open *Terminal* and run:

```bash
xcode-select --install
```

A dialog will offer to install the tools (~1 GB).  Accept it and wait
for it to finish.  This gives you Apple's `clang` compiler and the
linker.  You do **not** need the full Xcode app from the App Store.

**2. Install CMake and Ninja.**  The easiest path is [Homebrew](https://brew.sh):

```bash
# Install Homebrew once if you don't already have it (skip if you do):
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"

# Then install the two build tools:
brew install cmake ninja
```

Alternatively, download CMake from <https://cmake.org/download/> (pick
the macOS *.dmg* installer and let it add itself to your PATH) and
install Ninja from <https://github.com/ninja-build/ninja/releases>
(unzip the binary somewhere on your PATH like `/usr/local/bin`).

Verify both are visible to your shell:

```bash
cmake --version    # expect 3.25 or higher
ninja --version    # any recent version is fine
```

**3. Clone the repository.**

```bash
git clone https://github.com/battre/StandaloneVST.git
cd StandaloneVST
```

### Release Build

```bash
cmake -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --parallel
ctest --test-dir build-release --output-on-failure
```

The Release app bundle is created at:

```text
build-release/StandaloneVST_artefacts/Release/Standalone VST.app
```

### Debug Build

```bash
cmake -B build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug --parallel
ctest --test-dir build-debug --output-on-failure
```

The Debug app bundle is created at:

```text
build-debug/StandaloneVST_artefacts/Debug/Standalone VST.app
```

*(If you prefer a single `build/` directory, you can also run `cmake -B build -DCMAKE_BUILD_TYPE=Release` or `Debug`.)*

### Windows (not tested, not even compiled)

Supported: Windows 10 or newer (x64).

**1. Install Visual Studio 2022** with the **Desktop development with C++** workload (includes MSVC and Windows SDK) and **CMake 3.25+** (either from <https://cmake.org/download/> or via Visual Studio Installer).

**2. Clone and build (PowerShell):**

```powershell
git clone https://github.com/battre/StandaloneVST.git
cd StandaloneVST

# Release build
cmake -B build
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure

# Debug build
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug --output-on-failure
```

Outputs:
- Release: `build\StandaloneVST_artefacts\Release\Standalone VST.exe`
- Debug: `build\StandaloneVST_artefacts\Debug\Standalone VST.exe`

---

## Installation (macOS)

Copy the built Release application bundle to `/Applications` (or `~/Applications`):

```bash
cp -R "build-release/StandaloneVST_artefacts/Release/Standalone VST.app" /Applications/
```

You can then launch **Standalone VST** from Spotlight, Finder, or the terminal:

```bash
open "/Applications/Standalone VST.app"
```

---

## Usage

### Top Toolbar Controls

| Control | Description |
| --- | --- |
| **Open** | Opens a dropdown menu to browse **Open VST3**, **Open AU**, or **Open Kontakt** (last used Kontakt folder), or directly reopen any of the 10 most recently used instruments. |
| **Save** | Saves the current instrument, plugin state, gain, FX slots, and window position for this app's name. Closing the window always quits silently without prompts. |
| **Gain** | Adjusts pre-FX gain (`-60 dB` to `+12 dB`) with a live dB readout. Double-click the slider to reset to `0.0 dB`. |
| **FX 1 / FX 2** | Left-click to open the slot menu: **Load…**, **Config** (show/focus floating editor), **Bypass**, and **Clear**. |
| **Options** | Opens the Audio and MIDI device selector. Settings are stored globally and shared across all instances. |

### Creating a Dedicated Standalone App for an Instrument

1. Launch **Standalone VST**.
2. Click **Open** and load your instrument (e.g., `My Piano.vst3` or a `.nki` file).
3. Optionally adjust **Gain** and load effects in **FX 1** / **FX 2**.
4. In the macOS menu bar, choose **File → Save as Standalone App…**.
5. Pick a destination (e.g., `/Applications`) and name (e.g., `My Piano Standalone.app`).

The app is cloned with its own macOS bundle name and identifier, and its configuration is saved under that name. Double-clicking `My Piano Standalone.app` will immediately restore that instrument and its state.

### Updating Cloned Standalone Apps

After rebuilding and installing a newer version of `Standalone VST.app`:

1. Launch the updated **Standalone VST.app**.
2. If any registered cloned apps have an older binary, **File → Update All Standalone Apps** will appear in the menu bar.
3. Click it to update all outdated clones in place without touching their `Info.plist`, icons, or saved configurations. Once everything is up to date, the menu item hides automatically.

### Configuration Files

All configuration files live outside the app binaries in:

- **macOS**: `~/Library/Application Support/Standalone VST/`
- **Windows**: `%APPDATA%\Standalone VST\`

```text
Standalone VST/
├── audio_settings.xml            # Global Audio & MIDI device settings
├── open_history.json             # Global recent instruments list & last Kontakt folder
├── standalone_apps.json          # Registry of cloned standalone apps
└── <AppName>.json                # Per-instance instrument, gain, and FX state
```

---

## License

This project is licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [LICENSE](LICENSE) for details.
