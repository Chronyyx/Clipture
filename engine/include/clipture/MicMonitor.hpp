#pragma once

#include "clipture/MicMonitorLevels.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace clipture {

// The settings page's mic test. Plays the processed microphone, exactly as it
// is recorded, to the default output device and keeps meter readings for the
// page to poll. The page holds a lease: each poll renews it, and the monitor
// stops by itself shortly after polls stop (closing the window destroys the
// WebView without a stop request).
class MicMonitor {
public:
    static constexpr std::chrono::milliseconds kLease{3000};

    struct Snapshot {
        bool active = false;
        std::string status;
        uint64_t seq = 0;
        std::vector<MicLevel> levels;
    };

    MicMonitor() = default;
    ~MicMonitor();
    MicMonitor(const MicMonitor&) = delete;
    MicMonitor& operator=(const MicMonitor&) = delete;

    // Starts playback, or renews the lease if already playing.
    void start();
    void stop();
    // Readings newer than `since`; renews the lease while active.
    Snapshot poll(uint64_t since);

    // Mic thread: cheap check before doing any monitor work.
    bool active() const { return active_.load(std::memory_order_relaxed); }
    // Mic thread: one processed mono frame in S16 units and its meter values.
    void pushFrame(const float* samples, int count, unsigned sampleRate,
                   float inputRms, bool gateOpen, bool limited);

private:
    void run();
    void renewLease();
    bool leaseValid() const;
    std::size_t pull(float* out, std::size_t frames);
    void setStatus(std::string status);

    std::atomic<bool> active_ = false;
    std::atomic<int64_t> leaseUntilMs_ = 0;
    std::thread thread_;

    std::mutex audioMutex_;
    std::vector<float> ring_;
    std::size_t readIndex_ = 0;
    std::size_t count_ = 0;
    unsigned sampleRate_ = 0;
    bool primed_ = false;

    MicMonitorLevels levels_;
    std::mutex statusMutex_;
    std::string status_ = "Stopped";
};

}  // namespace clipture
