#pragma once

#include <algorithm>
#include <cmath>

namespace clipture {

// Applies the microphone volume as loudness instead of a flat multiply, in S16
// sample units. A flat 2x boost leaves shouting no headroom: it hits full scale
// and is either clipped or, once limited, squashed to the level of speech.
//
// At or below unity the volume stays a plain gain. Above it, the boost is full
// for speech up to kFullBoostDb, fades out as the voice gets louder, and is
// gone by kNoBoostDb, so a shout keeps its own unboosted level. The level is a
// smoothed RMS envelope (fast attack, slower release) so the gain follows
// syllables, not individual waveform cycles. Output loudness still rises with
// input everywhere (the fade spans more dB than the largest boost), so a
// louder voice always comes out louder. MicLimiter catches whatever peaks
// remain above the ceiling.
class MicLoudness {
public:
    static constexpr float kFullBoostDb = -34.0f;
    static constexpr float kNoBoostDb = -10.0f;
    static constexpr float kAttackSeconds = 0.005f;
    static constexpr float kReleaseSeconds = 0.25f;

    explicit MicLoudness(unsigned sampleRate) {
        const float rate = static_cast<float>(sampleRate ? sampleRate : 48000);
        attack_ = std::exp(-1.0f / (kAttackSeconds * rate));
        release_ = std::exp(-1.0f / (kReleaseSeconds * rate));
    }

    float process(float sample, float volume) {
        if (!std::isfinite(sample)) return 0.0f;
        if (!std::isfinite(volume) || volume <= 0.0f) return 0.0f;

        const float power = sample * sample;
        const float coefficient = power > envelope_ ? attack_ : release_;
        envelope_ = power + (envelope_ - power) * coefficient;
        if (volume <= 1.0f) return sample * volume;

        return sample * boostGain(levelDb(), volume);
    }

    // Gain for a voice at `level` dBFS when the volume setting is `volume`.
    static float boostGain(float level, float volume) {
        const float boostDb = 20.0f * std::log10(volume);
        const float remaining = std::clamp((kNoBoostDb - level) / (kNoBoostDb - kFullBoostDb), 0.0f, 1.0f);
        return std::pow(10.0f, (boostDb * remaining) / 20.0f);
    }

    // Smoothed RMS level in dBFS (S16 full scale = 0 dBFS).
    float levelDb() const {
        return 10.0f * std::log10(envelope_ / (32768.0f * 32768.0f) + 1e-12f);
    }

private:
    float attack_ = 0.0f;
    float release_ = 0.0f;
    float envelope_ = 0.0f;
};

}  // namespace clipture
