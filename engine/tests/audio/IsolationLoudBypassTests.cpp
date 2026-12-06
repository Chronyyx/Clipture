#include "clipture/IsolationLoudBypass.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

static void require(bool value, const char* what) {
    if (!value) {
        std::cerr << "FAILED: " << what << "\n";
        std::abort();
    }
}

// One 10 ms frame of a sine whose RMS sits at `db` dBFS of S16 full scale.
static std::vector<float> frameAt(float db) {
    std::vector<float> frame(480);
    const float amplitude = 32768.0f * std::sqrt(2.0f) * std::pow(10.0f, db / 20.0f);
    for (int i = 0; i < 480; ++i) frame[i] = amplitude * std::sin(2.0f * 3.14159265f * 200.0f * i / 48000.0f);
    return frame;
}

int main() {
    using clipture::IsolationLoudBypass;
    IsolationLoudBypass bypass;
    const auto quiet = frameAt(-50.0f);
    const auto scream = frameAt(-8.0f);

    // Quiet input: isolation ramps up to the configured weight and stays there.
    IsolationLoudBypass::Ramp ramp;
    for (int i = 0; i < 10; ++i) ramp = bypass.frame(quiet.data(), 480, 48000, 0.8f);
    require(std::fabs(ramp.start - 0.8f) < 1e-6f && std::fabs(ramp.end - 0.8f) < 1e-6f, "quiet speech keeps full isolation");

    // A scream switches isolation off from its first frame.
    ramp = bypass.frame(scream.data(), 480, 48000, 0.8f);
    require(ramp.start == 0.0f && ramp.end == 0.0f, "a scream bypasses isolation at once");

    // Isolation does not snap back in the gap between words...
    ramp = bypass.frame(quiet.data(), 480, 48000, 0.8f);
    require(ramp.end == 0.0f, "isolation holds off right after a scream");

    // ...but returns smoothly, without steps, within a second.
    float previous = ramp.end;
    for (int i = 0; i < 100; ++i) {
        ramp = bypass.frame(quiet.data(), 480, 48000, 0.8f);
        require(ramp.start == previous, "the weight is continuous across frames");
        require(ramp.at(479, 480) == ramp.end, "the ramp ends on the frame's weight");
        previous = ramp.end;
    }
    require(std::fabs(ramp.end - 0.8f) < 1e-6f, "isolation returns after the scream");

    // Isolation off stays off.
    IsolationLoudBypass off;
    require(off.frame(quiet.data(), 480, 48000, 0.0f).end == 0.0f, "zero weight stays zero");

    std::cout << "Voice isolation steps aside for loud voices and returns smoothly.\n";
}
