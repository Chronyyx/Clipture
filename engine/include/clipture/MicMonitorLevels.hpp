#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

namespace clipture {

// One meter reading of the processed microphone, ~40 ms of audio.
struct MicLevel {
    uint64_t seq = 0;
    // RMS of the mic input before volume, 0..1 of full scale: what the noise
    // gate threshold is compared against.
    float inputRms = 0.0f;
    // Peak of what is recorded, after loudness and the limiter, 0..1.
    float outputPeak = 0.0f;
    bool gateOpen = false;
    // The limiter turned the voice down somewhere in this window.
    bool limited = false;
};

// Folds 10 ms mic frames into meter readings and keeps the most recent ones
// for the settings page to poll. Written by the mic thread, read by the
// engine's request loop.
class MicMonitorLevels {
public:
    static constexpr int kFramesPerReading = 4;
    static constexpr std::size_t kCapacity = 128;

    void addFrame(float inputRms, float outputPeak, bool gateOpen, bool limited) {
        std::lock_guard lock(mutex_);
        pending_.inputRms = std::max(pending_.inputRms, inputRms);
        pending_.outputPeak = std::max(pending_.outputPeak, outputPeak);
        pending_.gateOpen = pending_.gateOpen || gateOpen;
        pending_.limited = pending_.limited || limited;
        if (++pendingFrames_ < kFramesPerReading) return;

        pending_.seq = ++latest_;
        readings_.push_back(pending_);
        if (readings_.size() > kCapacity) readings_.pop_front();
        pending_ = {};
        pendingFrames_ = 0;
    }

    // Readings newer than `seq`, oldest first.
    std::vector<MicLevel> since(uint64_t seq) const {
        std::lock_guard lock(mutex_);
        std::vector<MicLevel> result;
        for (const auto& reading : readings_) {
            if (reading.seq > seq) result.push_back(reading);
        }
        return result;
    }

    uint64_t latest() const {
        std::lock_guard lock(mutex_);
        return latest_;
    }

private:
    mutable std::mutex mutex_;
    std::deque<MicLevel> readings_;
    MicLevel pending_;
    int pendingFrames_ = 0;
    uint64_t latest_ = 0;
};

}  // namespace clipture
