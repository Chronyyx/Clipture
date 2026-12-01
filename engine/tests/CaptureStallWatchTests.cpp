#include "clipture/CaptureStallWatch.hpp"

#include <cstdlib>
#include <iostream>

namespace {

void require(bool value, const char* what) {
    if (!value) {
        std::cerr << "FAILED: " << what << '\n';
        std::abort();
    }
}

constexpr int64_t kSecond = 10'000'000;
constexpr int64_t kTick = kSecond / 60;

}  // namespace

int main() {
    using clipture::CaptureStallWatch;
    const auto inFront = [] { return true; };
    const auto notInFront = [] { return false; };

    {
        // Frames keep coming: never a stall.
        CaptureStallWatch watch;
        for (int64_t now = kSecond; now < 60 * kSecond; now += kTick) {
            require(!watch.tick(now, now - kTick, {}, inFront), "flowing capture is not a stall");
        }
    }
    {
        // Silent at the desktop: no rebuild, and the game is not asked early.
        CaptureStallWatch watch;
        int asked = 0;
        const auto counting = [&] { ++asked; return false; };
        watch.tick(kSecond, kSecond, {}, counting);
        for (int64_t now = kSecond; now < kSecond + 3 * kSecond - kTick; now += kTick) {
            watch.tick(now, kSecond, {}, counting);
        }
        require(asked == 0, "the game in front is asked only after the delay");
        for (int64_t now = 4 * kSecond; now < 120 * kSecond; now += kTick) {
            require(!watch.tick(now, kSecond, {}, notInFront), "no game in front, no rebuild");
        }
    }
    {
        // Silent with a game in front: one rebuild after 3 s, with what was
        // delivered meanwhile.
        CaptureStallWatch watch;
        watch.tick(kSecond, kSecond, {10, 0, 0}, inFront);
        require(!watch.tick(4 * kSecond - kTick, kSecond, {10, 0, 0}, inFront), "not before 3 s");
        const auto stall = watch.tick(4 * kSecond, kSecond, {190, 180, 0}, inFront);
        require(stall.has_value(), "a rebuild after 3 s of silence");
        require(stall->silence100ns == 3 * kSecond, "silence measured from the last new picture");
        require(stall->during.acquired == 180 && stall->during.rejectedTimestamps == 180, "counters since the last new picture");
        require(!watch.tick(4 * kSecond + kTick, kSecond, {190, 180, 0}, inFront), "one rebuild, not one per tick");

        // The rebuild brings nothing back (the epoch restart clears the last
        // picture time): the next waits 6 s, then 12 s, up to 60 s.
        require(!watch.tick(10 * kSecond - kTick, 0, {}, inFront), "backs off to 6 s");
        require(watch.tick(10 * kSecond, 0, {}, inFront).has_value(), "rebuilds again after 6 s");
        require(watch.delay100ns() == 12 * kSecond, "then waits 12 s");
        int64_t now = 10 * kSecond;
        for (int i = 0; i < 10; ++i) {
            now += watch.delay100ns();
            require(watch.tick(now, 0, {}, inFront).has_value(), "keeps trying while the game is in front");
        }
        require(watch.delay100ns() == CaptureStallWatch::kMaximumDelay100ns, "the wait stops growing at 60 s");

        // A still game screen: the rebuild's single picture does not reset the wait.
        now += kTick;
        watch.tick(now, now, {}, inFront);
        require(watch.delay100ns() == CaptureStallWatch::kMaximumDelay100ns, "one picture is not recovery");

        // Frames flow again: the next stall is caught after 3 s.
        for (uint32_t i = 0; i < CaptureStallWatch::kFlowingFrames; ++i) {
            now += kTick;
            watch.tick(now, now, {}, inFront);
        }
        require(watch.delay100ns() == CaptureStallWatch::kFirstDelay100ns, "flowing frames reset the wait");
        const int64_t last = now;
        require(watch.tick(last + 3 * kSecond, last, {}, inFront).has_value(), "caught after 3 s again");
    }
    std::cout << "Capture stall watch rebuilds a silent capture with a game in front and backs off.\n";
}
