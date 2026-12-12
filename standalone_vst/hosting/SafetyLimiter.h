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

#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <cmath>

namespace standalonevst
{

/**
 * Linked-stereo brickwall safety limiter and NaN/Inf sanitizer.
 *
 * Instant attack guarantees zero overshoot above kCeilingLinear (~-0.5 dBFS),
 * with a smooth exponential release so normal musical peaks stay transparent
 * while plugin startup blasts or NaN/Inf glitches can never reach the output.
 */
class SafetyLimiter
{
public:
    static constexpr float kCeilingLinear = 0.94406088f;  // -0.5 dBFS
    static constexpr float kHardCapLinear = 0.98f;        // absolute failsafe cap
    static constexpr float kCorruptThreshold = 1000.0f;   // > +60 dBFS = corrupt/uninitialized float
    static constexpr float kReleaseSeconds = 0.06f;

    void prepare (double sampleRate) noexcept
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        releaseCoeff = std::exp (static_cast<float> (-1.0 / (kReleaseSeconds * sr)));
        reset();
    }

    void reset() noexcept
    {
        currentGain = 1.0f;
    }

    void process (juce::AudioBuffer<float>& buffer, int numSamples) noexcept
    {
        const int numChannels = buffer.getNumChannels();
        if (numChannels <= 0 || numSamples <= 0)
            return;

        for (int n = 0; n < numSamples; ++n)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                float s = buffer.getSample (ch, n);
                if (! std::isfinite (s) || std::abs (s) > kCorruptThreshold)
                {
                    s = 0.0f;
                    buffer.setSample (ch, n, 0.0f);
                }

                peak = std::max (peak, std::abs (s));
            }

            const float targetGain = (peak > kCeilingLinear) ? (kCeilingLinear / peak) : 1.0f;
            if (targetGain < currentGain)
                currentGain = targetGain;  // instant brickwall attack
            else
                currentGain = targetGain + releaseCoeff * (currentGain - targetGain);

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float limited = buffer.getSample (ch, n) * currentGain;
                buffer.setSample (ch, n, juce::jlimit (-kHardCapLinear, kHardCapLinear, limited));
            }
        }
    }

    float getCurrentGain() const noexcept { return currentGain; }

private:
    float currentGain { 1.0f };
    float releaseCoeff { 0.9996f };
};

}  // namespace standalonevst
