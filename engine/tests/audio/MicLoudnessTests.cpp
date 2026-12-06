#include "clipture/MicLoudness.hpp"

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

// Amplitude of a sine whose RMS sits at `db` dBFS of S16 full scale.
static float amplitudeForRmsDb(float db) {
    return 32768.0f * std::sqrt(2.0f) * std::pow(10.0f, db / 20.0f);
}

// Output RMS in dBFS of a steady sine at `inputDb`, after one second of settling.
static float settledOutputDb(float inputDb, float volume) {
    clipture::MicLoudness loudness(48000);
    const float amplitude = amplitudeForRmsDb(inputDb);
    double sum = 0.0;
    int count = 0;
    for (int i = 0; i < 96000; ++i) {
        const float out = loudness.process(sine(amplitude, i), volume);
        if (i >= 48000) {
            sum += static_cast<double>(out) * out;
            ++count;
        }
    }
    return static_cast<float>(10.0 * std::log10(sum / count / (32768.0 * 32768.0)));
}

int main() {
    using clipture::MicLoudness;

    // At or below unity the volume is a plain gain.
    {
        MicLoudness loudness(48000);
        for (int i = 0; i < 4800; ++i) {
            const float in = sine(20000.0f, i);
            require(loudness.process(in, 1.0f) == in, "unity volume is untouched");
        }
        MicLoudness half(48000);
        require(half.process(1000.0f, 0.5f) == 500.0f, "volume below unity halves");
    }

    // The boost is full for speech, fades out for shouting.
    require(std::fabs(MicLoudness::boostGain(-40.0f, 2.0f) - 2.0f) < 1e-4f, "quiet speech gets the full boost");
    require(MicLoudness::boostGain(-5.0f, 2.0f) == 1.0f, "a shout gets no boost");
    const float midway = MicLoudness::boostGain(-22.0f, 2.0f);
    require(midway > 1.3f && midway < 1.5f, "boost fades between speech and shouting");

    // Louder in is always louder out, even at the largest volume.
    for (float volume : {1.5f, 2.0f, 4.0f}) {
        float previous = -1000.0f;
        for (float level = -70.0f; level <= 0.0f; level += 0.5f) {
            const float out = level + 20.0f * std::log10(MicLoudness::boostGain(level, volume));
            require(out > previous, "loudness curve is monotonic");
            previous = out;
        }
    }

    // Real signals: speech comes out ~6 dB louder at volume 2, a shout keeps its level
    // and stays far louder than the boosted speech.
    const float speech = settledOutputDb(-36.0f, 2.0f);
    const float shout = settledOutputDb(-8.0f, 2.0f);
    require(std::fabs(speech - (-30.0f)) < 0.5f, "speech is boosted by the volume");
    require(std::fabs(shout - (-8.0f)) < 0.5f, "a shout keeps its own level");
    require(shout - speech > 20.0f, "a shout stays much louder than speech");

    // Garbage input cannot poison the envelope.
    {
        MicLoudness loudness(48000);
        require(loudness.process(std::numeric_limits<float>::quiet_NaN(), 2.0f) == 0.0f, "NaN becomes silence");
        require(loudness.process(1000.0f, std::numeric_limits<float>::infinity()) == 0.0f, "bad volume becomes silence");
        require(std::isfinite(loudness.levelDb()), "envelope stays finite");
    }

    std::cout << "Mic loudness boosts speech and leaves shouting at its own level.\n";
}
