#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

namespace clipture {

// Monitor capture can go silent for good while a game keeps drawing: Windows
// stops delivering, or every frame it delivers is rejected. The encoder then
// repeats the last picture at full rate with no drop (friends' telemetry:
// hours of frozen clips). This decides when to rebuild the capture.
//
// It is driven by the encoder's ticks and owns no timer or thread. A rebuild
// on a game showing a still screen only returns one frame, so each rebuild
// doubles the wait for the next until frames flow again.
class CaptureStallWatch {
public:
    static constexpr int64_t kFirstDelay100ns = 30'000'000;   // 3 s
    static constexpr int64_t kMaximumDelay100ns = 600'000'000;  // 60 s
    // New pictures since the last rebuild that show capture works again.
    static constexpr uint32_t kFlowingFrames = 120;

    // Capture counters, to tell afterwards why nothing was published.
    struct Counters {
        uint64_t acquired = 0;
        uint64_t rejectedTimestamps = 0;
        uint64_t callbackErrors = 0;
    };

    struct Stall {
        int64_t silence100ns = 0;
        // Since the last new picture: frames Windows delivered, and how many
        // of them were rejected as stale or failed to prepare.
        Counters during;
    };

    // At an encoder tick. `lastFresh100ns`: when capture last published a new
    // picture (monotonic, 0 if none since capture began). `gameInFront` is
    // asked only once the silence is long enough. Returns the stall once,
    // when the capture should be rebuilt.
    template <typename GameInFront>
    std::optional<Stall> tick(int64_t now100ns, int64_t lastFresh100ns, Counters counters, GameInFront&& gameInFront) {
        if (watchFrom100ns_ == 0) {
            watchFrom100ns_ = now100ns;
            atFresh_ = counters;
        }
        if (lastFresh100ns != seenFresh100ns_) {
            if (lastFresh100ns > seenFresh100ns_) {
                atFresh_ = counters;
                if (++flowing_ >= kFlowingFrames) delay100ns_ = kFirstDelay100ns;
            }
            seenFresh100ns_ = lastFresh100ns;
        }
        const int64_t silence100ns = now100ns - std::max(lastFresh100ns, watchFrom100ns_);
        if (silence100ns < delay100ns_ || !gameInFront()) return std::nullopt;

        const Stall stall {silence100ns, {
            counters.acquired - atFresh_.acquired,
            counters.rejectedTimestamps - atFresh_.rejectedTimestamps,
            counters.callbackErrors - atFresh_.callbackErrors,
        }};
        watchFrom100ns_ = now100ns;
        atFresh_ = counters;
        flowing_ = 0;
        delay100ns_ = std::min(delay100ns_ * 2, kMaximumDelay100ns);
        return stall;
    }

    int64_t delay100ns() const { return delay100ns_; }

private:
    int64_t delay100ns_ = kFirstDelay100ns;
    int64_t watchFrom100ns_ = 0;
    int64_t seenFresh100ns_ = 0;
    uint32_t flowing_ = 0;
    Counters atFresh_;
};

}  // namespace clipture
