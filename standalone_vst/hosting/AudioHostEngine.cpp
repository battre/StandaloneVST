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

#include "AudioHostEngine.h"
#include <algorithm>

namespace standalonevst
{

AudioHostEngine::AudioHostEngine() = default;

AudioHostEngine::~AudioHostEngine()
{
    shutdownAudio();
}

void AudioHostEngine::initialiseAudio (const juce::File& globalAudioSettingsFile)
{
    audioSettingsFile = globalAudioSettingsFile;

    std::unique_ptr<juce::XmlElement> savedState;
    if (audioSettingsFile.existsAsFile())
        savedState = juce::XmlDocument::parse (audioSettingsFile);

    const auto error = deviceManager.initialise (0, 2, savedState.get(), true);
    if (error.isNotEmpty())
    {
        // Fall back to default device if saved state failed to open.
        deviceManager.initialise (0, 2, nullptr, true);
    }

    deviceManager.addAudioCallback (this);
    deviceManager.addMidiInputDeviceCallback ({}, this);
    deviceManager.addChangeListener (this);
    audioInitialised = true;
}

void AudioHostEngine::shutdownAudio()
{
    if (! audioInitialised)
        return;

    deviceManager.removeChangeListener (this);
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    deviceManager.removeAudioCallback (this);

    {
        const juce::ScopedLock sl (pluginLock);
        if (instrument != nullptr)
        {
            instrument->setPlayHead (nullptr);
            instrument->releaseResources();
        }
        instrument.reset();
        instrumentDescription.reset();

        for (auto& slot : fxSlots)
        {
            if (slot.plugin != nullptr)
            {
                slot.plugin->setPlayHead (nullptr);
                slot.plugin->releaseResources();
            }
            slot.plugin.reset();
            slot.description.reset();
        }
    }

    deviceManager.closeAudioDevice();
    audioInitialised = false;
}

void AudioHostEngine::saveAudioSettings()
{
    if (! audioSettingsFile.getFullPathName().isNotEmpty())
        return;

    if (auto xml = deviceManager.createStateXml())
    {
        audioSettingsFile.getParentDirectory().createDirectory();
        xml->writeTo (audioSettingsFile);
    }
}

void AudioHostEngine::preparePlugin (juce::AudioPluginInstance& plugin)
{
    // Keep the plugin's native bus layout intact (do not call legacy setPlayConfigDetails
    // or mutate bus layouts on an active VST3/AU, which can break instruments with
    // auxiliary/input buses). Simply attach playhead, prepare, and reset DSP state.
    plugin.setNonRealtime (false);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (currentSampleRate, currentBlockSize);
    plugin.reset();
}

void AudioHostEngine::ensureScratchCapacityLocked (int minChannels, int minSamples)
{
    const int targetChannels = std::max ({ 2, minChannels, pluginScratchBuffer.getNumChannels() });
    const int targetSamples = std::max ({ 512, minSamples, pluginScratchBuffer.getNumSamples() });

    if (pluginScratchBuffer.getNumChannels() < targetChannels
        || pluginScratchBuffer.getNumSamples() < targetSamples)
    {
        pluginScratchBuffer.setSize (targetChannels, targetSamples, false, true, false);
        pluginScratchBuffer.clear();
    }

    if (stereoBusBuffer.getNumChannels() < 2 || stereoBusBuffer.getNumSamples() < targetSamples)
    {
        stereoBusBuffer.setSize (2, targetSamples, false, true, false);
        stereoBusBuffer.clear();
    }
}

void AudioHostEngine::triggerStartupFadeInLocked() noexcept
{
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
    startupMuteSamplesRemaining = static_cast<int> (sr * 0.05);   // 50 ms mute
    startupFadeTotalSamples = std::max (1, static_cast<int> (sr * 0.03));  // 30 ms fade-in
    startupFadeSamplesRemaining = startupFadeTotalSamples;
    safetyLimiter.reset();
}

void AudioHostEngine::setInstrument (std::unique_ptr<juce::AudioPluginInstance> plugin,
                                     const juce::PluginDescription& description,
                                     std::function<void (juce::AudioPluginInstance&)> afterPrepare)
{
    if (plugin != nullptr)
    {
        preparePlugin (*plugin);
        if (afterPrepare)
            afterPrepare (*plugin);
    }

    std::unique_ptr<juce::AudioPluginInstance> oldPlugin;
    {
        const juce::ScopedLock sl (pluginLock);
        if (plugin != nullptr)
        {
            const int neededCh = std::max ({ 2,
                                             plugin->getTotalNumInputChannels(),
                                             plugin->getTotalNumOutputChannels() });
            ensureScratchCapacityLocked (neededCh, currentBlockSize);
        }

        oldPlugin = std::move (instrument);
        instrument = std::move (plugin);
        instrumentDescription = description;
        triggerStartupFadeInLocked();
    }

    if (oldPlugin != nullptr)
    {
        oldPlugin->setPlayHead (nullptr);
        oldPlugin->releaseResources();
    }
}

void AudioHostEngine::clearInstrument()
{
    std::unique_ptr<juce::AudioPluginInstance> oldPlugin;
    {
        const juce::ScopedLock sl (pluginLock);
        oldPlugin = std::move (instrument);
        instrumentDescription.reset();
    }

    if (oldPlugin != nullptr)
    {
        oldPlugin->setPlayHead (nullptr);
        oldPlugin->releaseResources();
    }
}

void AudioHostEngine::setFxSlot (int slotIndex,
                                 std::unique_ptr<juce::AudioPluginInstance> plugin,
                                 const juce::PluginDescription& description,
                                 std::function<void (juce::AudioPluginInstance&)> afterPrepare)
{
    if (slotIndex < 0 || slotIndex >= kNumFxSlots)
        return;

    if (plugin != nullptr)
    {
        preparePlugin (*plugin);
        if (afterPrepare)
            afterPrepare (*plugin);
    }

    std::unique_ptr<juce::AudioPluginInstance> oldPlugin;
    {
        const juce::ScopedLock sl (pluginLock);
        if (plugin != nullptr)
        {
            const int neededCh = std::max ({ 2,
                                             plugin->getTotalNumInputChannels(),
                                             plugin->getTotalNumOutputChannels() });
            ensureScratchCapacityLocked (neededCh, currentBlockSize);
        }

        auto& slot = fxSlots[static_cast<size_t> (slotIndex)];
        oldPlugin = std::move (slot.plugin);
        slot.plugin = std::move (plugin);
        slot.description = description;
        slot.bypassed.store (false, std::memory_order_relaxed);
    }

    if (oldPlugin != nullptr)
    {
        oldPlugin->setPlayHead (nullptr);
        oldPlugin->releaseResources();
    }
}

void AudioHostEngine::clearFxSlot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= kNumFxSlots)
        return;

    std::unique_ptr<juce::AudioPluginInstance> oldPlugin;
    {
        const juce::ScopedLock sl (pluginLock);
        auto& slot = fxSlots[static_cast<size_t> (slotIndex)];
        oldPlugin = std::move (slot.plugin);
        slot.description.reset();
        slot.bypassed.store (false, std::memory_order_relaxed);
    }

    if (oldPlugin != nullptr)
    {
        oldPlugin->setPlayHead (nullptr);
        oldPlugin->releaseResources();
    }
}

void AudioHostEngine::setFxBypassed (int slotIndex, bool bypassed)
{
    if (slotIndex < 0 || slotIndex >= kNumFxSlots)
        return;

    fxSlots[static_cast<size_t> (slotIndex)].bypassed.store (bypassed, std::memory_order_relaxed);
}

bool AudioHostEngine::isFxBypassed (int slotIndex) const noexcept
{
    if (slotIndex < 0 || slotIndex >= kNumFxSlots)
        return false;

    return fxSlots[static_cast<size_t> (slotIndex)].bypassed.load (std::memory_order_relaxed);
}

juce::AudioPluginInstance* AudioHostEngine::getFxPlugin (int slotIndex) const noexcept
{
    if (slotIndex < 0 || slotIndex >= kNumFxSlots)
        return nullptr;

    return fxSlots[static_cast<size_t> (slotIndex)].plugin.get();
}

std::optional<juce::PluginDescription> AudioHostEngine::getFxDescription (int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= kNumFxSlots)
        return std::nullopt;

    return fxSlots[static_cast<size_t> (slotIndex)].description;
}

void AudioHostEngine::setGainDb (float db) noexcept
{
    gainDb.store (juce::jlimit (kMinGainDb, kMaxGainDb, db), std::memory_order_relaxed);
}

float AudioHostEngine::dbToLinearGain (float db) noexcept
{
    if (db <= kMinGainDb)
        return 0.0f;

    return juce::Decibels::decibelsToGain (db);
}

juce::String AudioHostEngine::formatGainDb (float db)
{
    if (db <= kMinGainDb)
        return juce::String::fromUTF8 ("-\xE2\x88\x9E dB");

    const float rounded = std::round (db * 10.0f) / 10.0f;
    if (rounded > 0.0f)
        return "+" + juce::String (rounded, 1) + " dB";

    if (rounded == 0.0f)
        return "0.0 dB";

    return juce::String (rounded, 1) + " dB";
}

void AudioHostEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device != nullptr)
    {
        currentSampleRate = device->getCurrentSampleRate();
        currentBlockSize = device->getCurrentBufferSizeSamples();
    }

    if (currentSampleRate <= 0.0)
        currentSampleRate = 44100.0;
    if (currentBlockSize <= 0)
        currentBlockSize = 512;

    playHead.sampleRate.store (currentSampleRate, std::memory_order_relaxed);
    playHead.timeInSamples.store (0, std::memory_order_relaxed);

    midiCollector.reset (currentSampleRate);
    safetyLimiter.prepare (currentSampleRate);
    lastAppliedLinearGain = dbToLinearGain (gainDb.load (std::memory_order_relaxed));

    const juce::ScopedLock sl (pluginLock);
    int maxChannels = 2;

    if (instrument != nullptr)
    {
        preparePlugin (*instrument);
        maxChannels = std::max ({ maxChannels,
                                  instrument->getTotalNumInputChannels(),
                                  instrument->getTotalNumOutputChannels() });
    }

    for (auto& slot : fxSlots)
    {
        if (slot.plugin != nullptr)
        {
            preparePlugin (*slot.plugin);
            maxChannels = std::max ({ maxChannels,
                                      slot.plugin->getTotalNumInputChannels(),
                                      slot.plugin->getTotalNumOutputChannels() });
        }
    }

    ensureScratchCapacityLocked (maxChannels, currentBlockSize);
    triggerStartupFadeInLocked();
}

void AudioHostEngine::audioDeviceStopped()
{
    const juce::ScopedLock sl (pluginLock);
    if (instrument != nullptr)
        instrument->releaseResources();

    for (auto& slot : fxSlots)
    {
        if (slot.plugin != nullptr)
            slot.plugin->releaseResources();
    }
}

void AudioHostEngine::handleIncomingMidiMessage (juce::MidiInput* /*source*/,
                                                 const juce::MidiMessage& message)
{
    midiCollector.addMessageToQueue (message);
}

void AudioHostEngine::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &deviceManager)
        saveAudioSettings();
}

void AudioHostEngine::audioDeviceIOCallbackWithContext (
    const float* const* /*inputChannelData*/,
    int /*numInputChannels*/,
    float* const* outputChannelData,
    int numOutputChannels,
    int numSamples,
    const juce::AudioIODeviceCallbackContext& /*context*/)
{
    const juce::ScopedNoDenormals noDenormals;

    for (int ch = 0; ch < numOutputChannels; ++ch)
    {
        if (outputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);
    }

    if (numOutputChannels <= 0 || numSamples <= 0)
        return;

    const juce::ScopedTryLock tryLock (pluginLock);
    if (! tryLock.isLocked())
        return;

    if (stereoBusBuffer.getNumChannels() < 2 || stereoBusBuffer.getNumSamples() < numSamples)
    {
        stereoBusBuffer.setSize (2, numSamples, false, true, false);
    }
    stereoBusBuffer.clear (0, numSamples);

    midiBuffer.clear();
    midiCollector.removeNextBlockOfMessages (midiBuffer, numSamples);

    // 1. Instrument
    if (instrument != nullptr)
    {
        const int instChannels = std::max ({ 2,
                                             instrument->getTotalNumInputChannels(),
                                             instrument->getTotalNumOutputChannels() });
        if (pluginScratchBuffer.getNumChannels() < instChannels
            || pluginScratchBuffer.getNumSamples() < numSamples)
        {
            pluginScratchBuffer.setSize (
                std::max (instChannels, pluginScratchBuffer.getNumChannels()),
                std::max (numSamples, pluginScratchBuffer.getNumSamples()),
                false,
                true,
                false);
        }

        // Hand the plugin a cleanly cleared buffer matching its exact in/out channel count.
        juce::AudioBuffer<float> instView (
            pluginScratchBuffer.getArrayOfWritePointers(), instChannels, numSamples);
        instView.clear();

        instrument->processBlock (instView, midiBuffer);

        const int instOutCh = instrument->getTotalNumOutputChannels();
        if (instOutCh >= 2)
        {
            stereoBusBuffer.copyFrom (0, 0, instView, 0, 0, numSamples);
            stereoBusBuffer.copyFrom (1, 0, instView, 1, 0, numSamples);
        }
        else if (instOutCh == 1)
        {
            stereoBusBuffer.copyFrom (0, 0, instView, 0, 0, numSamples);
            stereoBusBuffer.copyFrom (1, 0, instView, 0, 0, numSamples);
        }
    }

    // 2. Startup mute + fade-in ramp (suppresses load-time transients)
    if (startupMuteSamplesRemaining > 0 || startupFadeSamplesRemaining > 0)
    {
        for (int n = 0; n < numSamples; ++n)
        {
            float env = 1.0f;
            if (startupMuteSamplesRemaining > 0)
            {
                env = 0.0f;
                --startupMuteSamplesRemaining;
            }
            else if (startupFadeSamplesRemaining > 0)
            {
                const int done = startupFadeTotalSamples - startupFadeSamplesRemaining;
                env = static_cast<float> (done) / static_cast<float> (startupFadeTotalSamples);
                --startupFadeSamplesRemaining;
            }

            stereoBusBuffer.setSample (0, n, stereoBusBuffer.getSample (0, n) * env);
            stereoBusBuffer.setSample (1, n, stereoBusBuffer.getSample (1, n) * env);
        }
    }

    // 3. Pre-FX Gain (smoothed per block)
    const float targetGain = dbToLinearGain (gainDb.load (std::memory_order_relaxed));
    if (std::abs (targetGain - lastAppliedLinearGain) > 1.0e-5f)
    {
        stereoBusBuffer.applyGainRamp (0, 0, numSamples, lastAppliedLinearGain, targetGain);
        stereoBusBuffer.applyGainRamp (1, 0, numSamples, lastAppliedLinearGain, targetGain);
        lastAppliedLinearGain = targetGain;
    }
    else if (targetGain != 1.0f)
    {
        stereoBusBuffer.applyGain (0, 0, numSamples, targetGain);
        stereoBusBuffer.applyGain (1, 0, numSamples, targetGain);
    }

    // 4. FX Chain (Slot 0 -> Slot 1)
    for (auto& slot : fxSlots)
    {
        if (slot.plugin != nullptr && ! slot.bypassed.load (std::memory_order_relaxed))
        {
            const int fxChannels = std::max ({ 2,
                                               slot.plugin->getTotalNumInputChannels(),
                                               slot.plugin->getTotalNumOutputChannels() });
            if (pluginScratchBuffer.getNumChannels() < fxChannels
                || pluginScratchBuffer.getNumSamples() < numSamples)
            {
                pluginScratchBuffer.setSize (
                    std::max (fxChannels, pluginScratchBuffer.getNumChannels()),
                    std::max (numSamples, pluginScratchBuffer.getNumSamples()),
                    false,
                    true,
                    false);
            }

            juce::AudioBuffer<float> fxView (
                pluginScratchBuffer.getArrayOfWritePointers(), fxChannels, numSamples);
            fxView.clear();
            fxView.copyFrom (0, 0, stereoBusBuffer, 0, 0, numSamples);
            fxView.copyFrom (1, 0, stereoBusBuffer, 1, 0, numSamples);

            emptyMidiBuffer.clear();
            slot.plugin->processBlock (fxView, emptyMidiBuffer);

            stereoBusBuffer.copyFrom (0, 0, fxView, 0, 0, numSamples);
            stereoBusBuffer.copyFrom (1, 0, fxView, 1, 0, numSamples);
        }
    }

    // 5. Master brickwall safety limiter & NaN/Inf sanitizer
    safetyLimiter.process (stereoBusBuffer, numSamples);

    // 6. Copy to hardware output
    const int copyChannels = std::min (numOutputChannels, 2);
    for (int ch = 0; ch < copyChannels; ++ch)
    {
        if (outputChannelData[ch] != nullptr)
        {
            juce::FloatVectorOperations::copy (
                outputChannelData[ch],
                stereoBusBuffer.getReadPointer (ch),
                numSamples);
        }
    }

    playHead.timeInSamples.fetch_add (numSamples, std::memory_order_relaxed);
}

}  // namespace standalonevst
