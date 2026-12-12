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
/*******************************************************************************

 BEGIN_JUCE_MODULE_DECLARATION

  ID:               standalone_vst
  vendor:           StandaloneVST
  version:          0.1.0
  name:             Standalone VST Engine
  description:      Standalone VST3/AU/Kontakt instrument host engine and UI.
  website:
  license:          GPLv3

  dependencies:     juce_audio_processors juce_audio_devices juce_audio_utils juce_gui_basics juce_gui_extra juce_data_structures juce_cryptography

 END_JUCE_MODULE_DECLARATION

*******************************************************************************/

#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_cryptography/juce_cryptography.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "config/AppConfig.h"
#include "config/AppCloner.h"
#include "hosting/PluginLoader.h"
#include "hosting/SafetyLimiter.h"
#include "hosting/AudioHostEngine.h"
#include "hosting/KontaktNkiLoader.h"
#include "ui/TopBarComponent.h"
#include "ui/FxEditorWindow.h"
#include "ui/MainComponent.h"
