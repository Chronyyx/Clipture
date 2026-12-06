#include "clipture/MicMonitorLevels.hpp"

#include <cstdlib>
#include <iostream>

static void require(bool value, const char* what) {
    if (!value) {
        std::cerr << "FAILED: " << what << "\n";
        std::abort();
    }
}

int main() {
    using clipture::MicMonitorLevels;
    MicMonitorLevels levels;

    // Frames fold into one reading; any open or limited frame marks it.
    levels.addFrame(0.01f, 0.2f, false, false);
    levels.addFrame(0.05f, 0.9f, true, false);
    levels.addFrame(0.02f, 0.4f, false, true);
    require(levels.since(0).empty(), "no reading before the window fills");
    levels.addFrame(0.03f, 0.1f, false, false);
    const auto first = levels.since(0);
    require(first.size() == 1, "one reading per window");
    require(first[0].seq == 1, "readings are numbered from 1");
    require(first[0].inputRms == 0.05f && first[0].outputPeak == 0.9f, "reading keeps the loudest values");
    require(first[0].gateOpen && first[0].limited, "reading keeps open and limited flags");

    // Polling with the last seq returns only newer readings.
    for (int i = 0; i < MicMonitorLevels::kFramesPerReading; ++i) levels.addFrame(0.0f, 0.0f, false, false);
    const auto newer = levels.since(first[0].seq);
    require(newer.size() == 1 && newer[0].seq == 2 && !newer[0].gateOpen, "since skips seen readings");

    // Old readings are dropped once the history is full.
    for (std::size_t i = 0; i < (MicMonitorLevels::kCapacity + 10) * MicMonitorLevels::kFramesPerReading; ++i) {
        levels.addFrame(0.0f, 0.0f, false, false);
    }
    const auto all = levels.since(0);
    require(all.size() == MicMonitorLevels::kCapacity, "history is bounded");
    require(all.back().seq == levels.latest(), "latest reading is kept");

    std::cout << "Mic test meter folds frames into numbered, bounded readings.\n";
}
