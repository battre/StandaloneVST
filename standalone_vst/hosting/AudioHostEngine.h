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

#include "PluginLoader.h"
#include "SafetyLimiter.h"
#include <array>
#include <atomic>
#include <memory>
#include <optional>

namespace standalonevst
{

class AudioHostEngine final : public juce::AudioIODeviceCallback,
                              public juce::MidiInputCallback,
                              public juce::ChangeListener
{
public:
    static constexpr int kNumFxSlots = 2;
    static constexpr float kMinGainDb = -60.0f;
    static constexpr float kMaxGainDb = 12.0f;

    AudioHostEngine();
    ~AudioHostEngine() override;

    /** Initialises the AudioDeviceManager from the global audio settings XML file. */
    void initialiseAudio (const juce::File& globalAudioSettingsFile);
    void shutdownAudio();

    /** Saves current AudioDeviceManager state to the global audio settings XML file. */
    void saveAudioSettings();

    // ── Instrument slot ─────────────────────────────────────────────────────
    void setInstrument (std::unique_ptr<juce::AudioPluginInstance> plugin,
                        const juce::PluginDescription& description,
                        std::function<void (juce::AudioPluginInstance&)> afterPrepare = {});
    void clearInstrument();

    juce::AudioPluginInstance* getInstrument() const noexcept { return instrument.get(); }
    const std::optional<juce::PluginDescription>& getInstrumentDescription() const noexcept
    {
        return instrumentDescription;
    }

    // ── FX slots (0..kNumFxSlots-1) ─────────────────────────────────────────
    void setFxSlot (int slotIndex,
                    std::unique_ptr<juce::AudioPluginInstance> plugin,
                    const juce::PluginDescription& description,
                    std::function<void (juce::AudioPluginInstance&)> afterPrepare = {});
    void clearFxSlot (int slotIndex);
    void setFxBypassed (int slotIndex, bool bypassed);
    bool isFxBypassed (int slotIndex) const noexcept;

    juce::AudioPluginInstance* getFxPlugin (int slotIndex) const noexcept;
    std::optional<juce::PluginDescription> getFxDescription (int slotIndex) const;

    // ── Pre-FX Gain ─────────────────────────────────────────────────────────
    void setGainDb (float db) noexcept;
    float getGainDb() const noexcept { return gainDb.load (std::memory_order_relaxed); }

    static float dbToLinearGain (float db) noexcept;
    static juce::String formatGainDb (float db);

    // ── Accessors ───────────────────────────────────────────────────────────
    double getSampleRate() const noexcept { return currentSampleRate; }
    int getBlockSize() const noexcept { return currentBlockSize; }

    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }
    PluginLoader& getPluginLoader() noexcept { return pluginLoader; }

    // ── juce::AudioIODeviceCallback ─────────────────────────────────────────
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    // ── juce::MidiInputCallback ─────────────────────────────────────────────
    void handleIncomingMidiMessage (juce::MidiInput* source,
                                    const juce::MidiMessage& message) override;

    // ── juce::ChangeListener ────────────────────────────────────────────────
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

private:
    class SimplePlayHead final : public juce::AudioPlayHead
    {
    public:
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (120.0);
            info.setTimeSignature (TimeSignature { 4, 4 });
            info.setIsPlaying (false);
            info.setIsRecording (false);
            info.setTimeInSamples (timeInSamples.load (std::memory_order_relaxed));
            const double sr = sampleRate.load (std::memory_order_relaxed);
            info.setTimeInSeconds (sr > 0.0
                                       ? static_cast<double> (timeInSamples.load (std::memory_order_relaxed)) / sr
                                       : 0.0);
            return info;
        }

        std::atomic<int64_t> timeInSamples { 0 };
        std::atomic<double> sampleRate { 44100.0 };
    };

    struct FxSlot
    {
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        std::optional<juce::PluginDescription> description;
        std::atomic<bool> bypassed { false };
    };

    void preparePlugin (juce::AudioPluginInstance& plugin);
    void ensureScratchCapacityLocked (int minChannels, int minSamples);
    void triggerStartupFadeInLocked() noexcept;

    juce::AudioDeviceManager deviceManager;
    PluginLoader pluginLoader;
    SimplePlayHead playHead;
    SafetyLimiter safetyLimiter;
    juce::File audioSettingsFile;
    bool audioInitialised { false };

    juce::CriticalSection pluginLock;
    std::unique_ptr<juce::AudioPluginInstance> instrument;
    std::optional<juce::PluginDescription> instrumentDescription;
    std::array<FxSlot, static_cast<size_t> (kNumFxSlots)> fxSlots;

    std::atomic<float> gainDb { 0.0f };
    float lastAppliedLinearGain { 1.0f };

    // Brief mute + linear fade-in whenever an instrument is loaded/swapped
    // to suppress any load-time DSP transients.
    int startupMuteSamplesRemaining { 0 };
    int startupFadeSamplesRemaining { 0 };
    int startupFadeTotalSamples { 1 };

    double currentSampleRate { 44100.0 };
    int currentBlockSize { 512 };

    juce::MidiMessageCollector midiCollector;
    juce::AudioBuffer<float> pluginScratchBuffer;
    juce::AudioBuffer<float> stereoBusBuffer;
    juce::MidiBuffer midiBuffer;
    juce::MidiBuffer emptyMidiBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioHostEngine)
};

}  // namespace standalonevst
