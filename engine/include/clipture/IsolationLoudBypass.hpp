#pragma once

#include <algorithm>
#include <cmath>

namespace clipture {

// Fades voice isolation out while the voice is loud. RNNoise does not
// recognise shouting or screaming as speech (its VAD drops to 0.03-0.3) and
// removes it: on a recorded scream it cut 51% of the loud frames by more than
// 10 dB, some by 60-80 dB. A shout is far louder than the background noise
// isolation exists to remove, so near it isolation has nothing to do. The
// configured weight applies below kFullIsolationDb, none from kNoIsolationDb
// up. The level rises at once (a scream's first syllable is kept) and falls
// slowly, so isolation does not pump noise back in between words.
class IsolationLoudBypass {
public:
    static constexpr float kFullIsolationDb = -30.0f;
    static constexpr float kNoIsolationDb = -20.0f;
    static constexpr float kReleaseSeconds = 0.2f;

    struct Ramp {
        float start = 0.0f;
        float end = 0.0f;
        float at(int sample, int count) const {
            if (sample + 1 >= count) return end;
            return start + (end - start) * (static_cast<float>(sample + 1) / static_cast<float>(count));
        }
    };

    // Isolation weight across one frame of S16-unit samples, ramped from the
    // previous frame's weight so the blend never steps.
    Ramp frame(const float* samples, int count, unsigned sampleRate, float weight) {
        double power = 0.0;
        for (int i = 0; i < count; ++i) power += static_cast<double>(samples[i]) * samples[i];
        const float frameDb = static_cast<float>(10.0 * std::log10(power / std::max(count, 1) / (32768.0 * 32768.0) + 1e-12));
        const float frameSeconds = static_cast<float>(count) / static_cast<float>(sampleRate ? sampleRate : 48000);
        const float fall = 20.0f * std::log10(std::exp(-frameSeconds / kReleaseSeconds));  // dB per frame, negative
        levelDb_ = std::max(frameDb, levelDb_ + fall);

        const float share = std::clamp((kNoIsolationDb - levelDb_) / (kNoIsolationDb - kFullIsolationDb), 0.0f, 1.0f);
        const float target = std::clamp(weight, 0.0f, 1.0f) * share;
        // Getting out of the way is immediate, so a scream's onset is kept;
        // coming back is ramped.
        const Ramp ramp{ target < previous_ ? target : previous_, target };
        previous_ = ramp.end;
        return ramp;
    }

private:
    float levelDb_ = -120.0f;
    float previous_ = 0.0f;
};

}  // namespace clipture
