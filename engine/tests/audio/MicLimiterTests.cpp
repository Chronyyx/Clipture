#include "clipture/MicLimiter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

static void require(bool value, const char* what) {
    if (!value) {
        std::cerr << "FAILED: " << what << "\n";
        std::abort();
    }
}

static float sine(float amplitude, int i) {
    return amplitude * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(i) / 48000.0f);
}

int main() {
    using clipture::MicLimiter;

    // Normal speech under the ceiling passes through untouched, boost included.
    {
        MicLimiter limiter(48000);
        for (int i = 0; i < 48000; ++i) {
            const float in = sine(20000.0f, i);
            require(limiter.process(in) == in, "below-ceiling signal is unchanged");
        }
    }

    // A shout boosted to twice full scale never crosses the ceiling, and stays loud.
    {
        MicLimiter limiter(48000);
        float loudest = 0.0f;
        for (int i = 0; i < 48000; ++i) {
            const float out = limiter.process(sine(65534.0f, i));
            require(std::fabs(out) <= MicLimiter::kCeiling, "output stays at or under the ceiling");
            if (i > 4800) loudest = std::max(loudest, std::fabs(out));
        }
        require(loudest > MicLimiter::kCeiling * 0.9f, "limited shout stays near the ceiling");

        // Back to normal speech: full gain returns within a second.
        for (int i = 0; i < 48000; ++i) limiter.process(sine(10000.0f, i));
        require(limiter.gain() > 0.999f, "gain recovers after the shout");
    }

    // Garbage input cannot poison the gain.
    {
        MicLimiter limiter(48000);
        require(limiter.process(std::numeric_limits<float>::quiet_NaN()) == 0.0f, "NaN becomes silence");
        require(limiter.process(std::numeric_limits<float>::infinity()) == 0.0f, "infinity becomes silence");
        require(limiter.process(1000.0f) == 1000.0f, "gain unaffected by non-finite input");
    }

    std::cout << "Mic limiter is transparent below the ceiling and keeps boosted shouts from clipping.\n";
}
