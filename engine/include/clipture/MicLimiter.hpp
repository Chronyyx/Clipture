#pragma once

#include <algorithm>
#include <cmath>

namespace clipture {

// Safety peak limiter after MicLoudness, in S16 sample units. Without it, any
// peak past full scale was hard-clamped to the S16 range and came out
// flat-topped and distorted. Below the ceiling it is transparent (gain stays
// exactly 1). A peak that would cross the ceiling lowers the gain immediately,
// then the gain recovers over ~150 ms. The ceiling sits at -1 dBFS to leave
// headroom for AAC overshoot when the track is encoded.
class MicLimiter {
public:
    static constexpr float kCeiling = 29204.0f;  // -1 dBFS of 32767
    static constexpr float kReleaseSeconds = 0.15f;

    explicit MicLimiter(unsigned sampleRate)
        : release_(std::exp(-1.0f / (kReleaseSeconds * static_cast<float>(sampleRate ? sampleRate : 48000)))) {}

    float process(float sample) {
        if (!std::isfinite(sample)) return 0.0f;
        gain_ = 1.0f - (1.0f - gain_) * release_;
        const float magnitude = std::fabs(sample);
        if (magnitude * gain_ > kCeiling) gain_ = kCeiling / magnitude;
        // kCeiling / magnitude * sample can round a hair past the ceiling.
        return std::clamp(sample * gain_, -kCeiling, kCeiling);
    }

    float gain() const { return gain_; }

private:
    float release_;
    float gain_ = 1.0f;
};

}  // namespace clipture
