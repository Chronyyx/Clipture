#include "WgcCaptureBackend.hpp"
#include "BackendWait.hpp"
#include "DisplayChangeWatcher.hpp"
#include "GameFrameProbe.hpp"
#include "GameWindowCoverage.hpp"
#include "OverlayWindowCapture.hpp"
#include "WgcFramePreparation.hpp"
#include "VramTrace.hpp"
#include "clipture/SourceTimestampGate.hpp"

#include "clipture/HeldFrame.hpp"
#include "clipture/ResourceSizingPolicy.hpp"
#include "clipture/MediaClock.hpp"
#include "clipture/Tonemapper.hpp"

#include <d3d11_4.h>
#include <inspectable.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/base.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace clipture::capture {
namespace {

using winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool;
using winrt::Windows::Graphics::Capture::GraphicsCaptureItem;
using winrt::Windows::Graphics::Capture::GraphicsCaptureSession;
using winrt::Windows::Graphics::DirectX::DirectXPixelFormat;
using winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;

// Recording at 60 fps or less, Windows delivers at most two source frames per
// recorded frame (ADR 0031): the newest-per-tick selection keeps its
// freshness, and an uncapped game's every present is no longer copied for us.
// One per recorded frame stuttered; at 120 fps two per frame stuttered more
// and saved nothing under GPU load, so faster recording stays uncapped.
constexpr int kMaximumCappedFps = 60;

int64_t updateInterval100ns(int fps) {
    const auto forced = capturePipelinePolicy().wgcMinUpdateInterval100ns;
    if (forced >= 0) return forced;
    if (fps > kMaximumCappedFps) return 0;
    return 10'000'000 / (2 * std::clamp(fps, 1, kMaximumCappedFps));
}

// Old Windows has no IGraphicsCaptureSession5 and keeps its own cadence.
bool setUpdateInterval(GraphicsCaptureSession const& session, int fps) {
    if (!session) return false;
    auto cadence = session.try_as<winrt::Windows::Graphics::Capture::IGraphicsCaptureSession5>();
    if (!cadence) return false;
    try {
        cadence.MinUpdateInterval(winrt::Windows::Foundation::TimeSpan { updateInterval100ns(fps) });
        return true;
    } catch (...) {
        return false;
    }
}

// Fault injection for stress trials: CLIPTURE_TEST_PREPARE_STALL="<ms>,<onMs>,<offMs>"
// delays every WGC frame preparation by <ms> for <onMs>, then none for <offMs>,
// repeating: a driver queue that full GPU load suddenly backs up.
void injectTestPrepareStall() {
    static const auto config = [] {
        struct { int ms = 0, onMs = 0, offMs = 0; } result;
        if (const char* value = std::getenv("CLIPTURE_TEST_PREPARE_STALL")) {
            std::sscanf(value, "%d,%d,%d", &result.ms, &result.onMs, &result.offMs);
        }
        return result;
    }();
    if (config.ms <= 0 || config.onMs <= 0) return;
    static const int64_t start100ns = monotonicNow100ns();
    const int64_t cycle100ns = int64_t {config.onMs + config.offMs} * 10'000;
    if ((monotonicNow100ns() - start100ns) % cycle100ns >= int64_t {config.onMs} * 10'000) return;
    std::this_thread::sleep_for(std::chrono::microseconds(config.ms * 1000));
}

// Fault injection for recovery tests: CLIPTURE_TEST_CAPTURE_STALL="<mode>,<afterMs>"
// stops monitor capture <afterMs> after the process's first WGC backend
// starts, as friends' captures stopped in the field: "reject" makes every
// later frame stale to the timestamp gate; "silent" leaves the monitor pool
// undrained, so Windows stops delivering. A rebuilt backend is unaffected.
struct TestCaptureStall {
    enum class Mode { None, Reject, Silent } mode = Mode::None;
    int64_t after100ns = 0;
};

TestCaptureStall claimTestCaptureStall() {
    static const TestCaptureStall config = [] {
        TestCaptureStall result;
        const char* value = std::getenv("CLIPTURE_TEST_CAPTURE_STALL");
        if (!value) return result;
        char mode[16] {};
        int afterMs = 0;
        if (std::sscanf(value, "%15[a-z],%d", mode, &afterMs) != 2 || afterMs < 0) return result;
        if (std::string(mode) == "reject") result.mode = TestCaptureStall::Mode::Reject;
        if (std::string(mode) == "silent") result.mode = TestCaptureStall::Mode::Silent;
        result.after100ns = int64_t {afterMs} * 10'000;
        return result;
    }();
    static std::atomic<bool> claimed = false;
    if (config.mode == TestCaptureStall::Mode::None || claimed.exchange(true)) return {};
    return config;
}

}  // namespace

struct WgcCaptureBackend::Impl {
    std::shared_ptr<CaptureSharedState> shared;
    SelectedOutput output;
    HWND window = nullptr;
    std::string targetName;
    CaptureTexturePool texturePool;
    Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3dContext;
    IDirect3DDevice direct3DDevice { nullptr };
    GraphicsCaptureItem item { nullptr };
    Direct3D11CaptureFramePool framePool { nullptr };
    GraphicsCaptureSession session { nullptr };
    // Recording rate the delivery cap was set for (refreshUpdateInterval).
    int cadenceFps = 0;
    winrt::event_token frameArrivedToken {};
    winrt::event_token itemClosedToken {};
    DirectXPixelFormat framePoolPixelFormat = DirectXPixelFormat::B8G8R8A8UIntNormalized;
    winrt::Windows::Graphics::SizeInt32 framePoolSize {};
    std::shared_ptr<Tonemapper> tonemapper;
    GpuStageProbe copyProbe {"wgc-copy"};
    SourceTimestampGate sourceClock;
    bool sourceClockRejectionLogged = false;
    std::mutex callbackMutex;
    std::mutex failureMutex;
    std::string failureReason;
    std::atomic<bool> failed = false;
    std::atomic<bool> started = false;
    // Set at an encoder tick when the monitor source went silent (watchForStall).
    std::atomic<bool> restartRequested = false;
    // CLIPTURE_TEST_CAPTURE_STALL; `testStallAt100ns` is set when capture starts.
    TestCaptureStall testStall = window ? TestCaptureStall {} : claimTestCaptureStall();
    int64_t testStallAt100ns = 0;
    static constexpr int64_t kPoisonedClock = INT64_MAX / 2;
    bool testStallReported = false;  // guarded by callbackMutex

    // Called with callbackMutex held.
    bool testStallActive(TestCaptureStall::Mode mode) {
        if (testStall.mode != mode || !testStallAt100ns || monotonicNow100ns() < testStallAt100ns) return false;
        if (!testStallReported) {
            testStallReported = true;
            std::cerr << "[capture] Test fault: monitor capture "
                      << (mode == TestCaptureStall::Mode::Reject ? "rejects every frame" : "stops draining") << ".\n";
        }
        return true;
    }
    // A recorded-source frame not yet copied or tone-mapped (HeldFrame.hpp).
    struct PendingFrame {
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame { nullptr };
        int64_t pts100ns = 0;
        winrt::Windows::Graphics::SizeInt32 size {};
        bool fromGame = false;
    };
    HeldFrame<PendingFrame> heldFrame;  // guarded by callbackMutex
    // Set while the encoder flushes held frames at its ticks; frames are held
    // only then.
    FrameQueue* pullQueue = nullptr;
    // Desktop gap fill (guarded by callbackMutex): the newest desktop frame
    // while the game window is recorded, and whether a game-window frame was
    // queued since the encoder's last tick.
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame gapFillFrame { nullptr };
    bool gameQueuedSinceTick = false;
    bool apartmentInitialized = false;
    DWORD apartmentThreadId = 0;

    Impl(
        std::shared_ptr<CaptureSharedState> nextShared,
        SelectedOutput nextOutput,
        HWND nextWindow,
        std::string nextTargetName)
        : shared(std::move(nextShared)),
          output(std::move(nextOutput)),
          window(nextWindow),
          targetName(std::move(nextTargetName)),
          texturePool(shared) {}

    void fail(std::string reason) {
        {
            std::lock_guard lock(failureMutex);
            failureReason = std::move(reason);
        }
        failed.store(true, std::memory_order_release);
        shared->wakeBackend();
    }

    std::string failure() {
        std::lock_guard lock(failureMutex);
        return failureReason;
    }

    // Hybrid capture: a second WGC source on the detected game window. While
    // the game covers the monitor unobstructed its frames stand in for the
    // desktop, which the compositor stops refreshing under full GPU load
    // (CS2 smokes). Anything else on screen switches back to the desktop.
    struct GameSource {
        HWND window = nullptr;
        GraphicsCaptureItem item { nullptr };
        Direct3D11CaptureFramePool framePool { nullptr };
        GraphicsCaptureSession session { nullptr };
        winrt::event_token frameArrivedToken {};
        winrt::Windows::Graphics::SizeInt32 size {};
        DirectXPixelFormat format = DirectXPixelFormat::B8G8R8A8UIntNormalized;
        bool verified = false;  // a captured frame showed content (never black-only)
        int64_t lastProbe100ns = 0;
        // While its frames are recorded: some games' windows capture black
        // after showing content once (Deadlock once in a match), so recorded
        // frames keep being checked and a blank window returns to the desktop.
        GameFrameWatch watch;
        BlankWindowDetector blank;
        int64_t lastWatch100ns = 0;
        // When the window last delivered a frame. In exclusive fullscreen a
        // window can stop delivering altogether; the encoder would then repeat
        // its last picture at the full rate (Deadlock, Fortnite in the field).
        int64_t lastFrame100ns = 0;
    };
    GameSource game;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> probeStaging;
    static constexpr int64_t kGameProbeInterval100ns = 2'500'000;  // 250 ms
    static constexpr int64_t kGameWatchInterval100ns = 5'000'000;  // 500 ms
    static constexpr int64_t kGameSilence100ns = 10'000'000;       // 1 s without a game frame
    HWND failedGameWindow = nullptr;
    std::atomic<bool> recordGame = false;
    int64_t coveredSince100ns = 0;
    std::string lastCoverageReason;
    std::shared_ptr<OverlayCompositor> overlayCompositor;
    std::unique_ptr<OverlayWindowCapture> overlayCapture;
    static constexpr int64_t kGameSwitchDelay100ns = 2'000'000;  // 200 ms of steady coverage

    // Selection trace: every frame Windows delivers. Flags: 1 game window,
    // 2 recorded source, 4 game frames verified.
    void traceArrival(winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame const& frame, bool fromGame) {
        auto* queue = shared->frameQueue.load(std::memory_order_acquire);
        if (!queue) return;
        int64_t source = 0;
        try { source = frame.SystemRelativeTime().count(); } catch (...) {}
        const uint32_t flags = (fromGame ? 1u : 0u) |
            (fromGame == recordGame.load(std::memory_order_acquire) ? 2u : 0u) | (game.verified ? 4u : 0u);
        queue->traceCapture('a', source, flags);
    }

    void drain(Direct3D11CaptureFramePool const& pool, bool fromGame) {
        while (auto frame = pool.TryGetNextFrame()) {
            traceArrival(frame, fromGame);
            try { frame.Close(); } catch (...) {}
        }
    }

    void dropGapFill() {
        if (gapFillFrame) { try { gapFillFrame.Close(); } catch (...) {} }
        gapFillFrame = nullptr;
    }

    // Keeps only the newest unprepared desktop frame. Called with callbackMutex held.
    void keepNewestDesktopFrame(Direct3D11CaptureFramePool const& pool) {
        while (auto frame = pool.TryGetNextFrame()) {
            traceArrival(frame, false);
            const auto size = frame.ContentSize();
            if (size.Width != framePoolSize.Width || size.Height != framePoolSize.Height) {
                try { frame.Close(); } catch (...) {}
                continue;
            }
            dropGapFill();
            gapFillFrame = frame;
        }
    }

    // The encoder woke for a tick: queue the held game frame, or, if no game
    // frame was queued since the last tick, the newest desktop frame.
    void flushForTick() {
        heldFrame.flush([this](PendingFrame pending) { prepareAndPublish(std::move(pending)); });
        if (!gameQueuedSinceTick && gapFillFrame) {
            const int64_t sourceRelative100ns = gapFillFrame.SystemRelativeTime().count();
            int64_t outputTimestamp100ns = 0;
            if (sourceClock.accept(sourceRelative100ns) &&
                shared->selectFrameTimestamp(mediaTimeFromSystemRelative100ns(sourceRelative100ns), outputTimestamp100ns)) {
                ++shared->desktopPresents;
                prepareAndPublish({ std::move(gapFillFrame), outputTimestamp100ns, framePoolSize, false });
            }
            dropGapFill();
        }
        gameQueuedSinceTick = false;
        watchForStall();
    }

    // At each encoder tick: a monitor capture that published nothing new for a
    // while with a game in front is rebuilt by the backend thread, which this
    // wakes. Nothing polls for it (CaptureStallWatch).
    void watchForStall() {
        if (window || restartRequested.load(std::memory_order_relaxed)) return;
        const int64_t now100ns = monotonicNow100ns();
        // A source that just started (a rebuild, a hybrid switch) has had no
        // chance to publish yet: silence counts from its start at the earliest.
        const int64_t lastFresh100ns = std::max(
            shared->lastPublishedSteady100ns.load(std::memory_order_acquire),
            shared->recordedSourceSince100ns.load(std::memory_order_relaxed));
        // Pictures flow again: nothing is being held back.
        if (now100ns - lastFresh100ns < CaptureStallWatch::kFirstDelay100ns) {
            shared->stallHeld.store(StallHold::None, std::memory_order_relaxed);
        }
        const CaptureStallWatch::Counters counters {
            shared->acquiredUpdates.load(std::memory_order_relaxed),
            shared->nonMonotonicTimestamps.load(std::memory_order_relaxed),
            shared->callbackErrors.load(std::memory_order_relaxed),
        };
        const auto stall = shared->stallWatch.tick(now100ns, lastFresh100ns, counters, [this] {
            const StallHold hold = stallHold();
            shared->stallHeld.store(hold, std::memory_order_relaxed);
            return hold == StallHold::None;
        });
        if (!stall) return;
        shared->lastStallSilenceMs.store(static_cast<uint64_t>(stall->silence100ns / 10'000), std::memory_order_relaxed);
        shared->lastStallAcquired.store(stall->during.acquired, std::memory_order_relaxed);
        shared->lastStallRejectedTimestamps.store(stall->during.rejectedTimestamps, std::memory_order_relaxed);
        shared->lastStallCallbackErrors.store(stall->during.callbackErrors, std::memory_order_relaxed);
        shared->stallRestarts.fetch_add(1, std::memory_order_relaxed);
        std::cerr << "[capture] WGC monitor capture silent for " << stall->silence100ns / 10'000
                  << " ms with a game in front (acquired=" << stall->during.acquired
                  << " rejected=" << stall->during.rejectedTimestamps
                  << " errors=" << stall->during.callbackErrors << "); rebuilding.\n";
        restartRequested.store(true, std::memory_order_release);
        shared->wakeBackend();
    }

    // Asked only once capture has been silent past the stall watch's delay.
    StallHold stallHold() const {
        const auto gameWindow = static_cast<HWND>(shared->foregroundGameWindow.load(std::memory_order_acquire));
        if (!gameWindow) return StallHold::NoGame;
        if (GetForegroundWindow() != gameWindow) return StallHold::NotInFront;
        if (IsIconic(gameWindow)) return StallHold::Minimized;
        RECT gameRect {};
        RECT recorded {};
        {
            std::lock_guard lock(shared->stateMutex);
            recorded = shared->recordedOutputRect;
        }
        RECT overlap {};
        if (GetWindowRect(gameWindow, &gameRect) && !IsRectEmpty(&recorded) &&
            !IntersectRect(&overlap, &gameRect, &recorded)) {
            return StallHold::OtherMonitor;
        }
        return StallHold::None;
    }

    static void closePending(PendingFrame pending) {
        try { pending.frame.Close(); } catch (...) {}
    }

    // Called with callbackMutex held.
    void prepareAndPublish(PendingFrame pending) {
        const int64_t frameProcessingStarted100ns = monotonicNow100ns();
        auto access = pending.frame.Surface().template as<
            ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        Microsoft::WRL::ComPtr<ID3D11Texture2D> sourceTexture;
        if (FAILED(access->GetInterface(IID_PPV_ARGS(&sourceTexture))) || !sourceTexture) {
            ++shared->callbackErrors;
            closePending(std::move(pending));
            return;
        }

        injectTestPrepareStall();
        std::string slotError;
        WgcOverlays overlays;
        if (pending.fromGame && overlayCapture) overlays = {overlayCompositor, overlayCapture->snapshot()};
        auto prepared = prepareWgcFrame(sourceTexture.Get(), pending.size.Width, pending.size.Height,
            texturePool, tonemapper, shared, d3dDevice.Get(), d3dContext, copyProbe,
            capturePipelinePolicy(), slotError, std::move(overlays));
        sourceTexture.Reset();
        try { pending.frame.Close(); } catch (...) {}
        if (!prepared.owned.lease) {
            if (!slotError.empty()) {
                ++shared->callbackErrors;
                fail(slotError);
            }
            return;
        }
        if (pending.fromGame) gameQueuedSinceTick = true;
        shared->publish(
            std::move(prepared.owned.texture),
            std::move(prepared.owned.lease),
            pending.pts100ns,
            pending.size.Width,
            pending.size.Height,
            true,
            false,
            std::move(prepared.preparation),
            std::move(prepared.owned.gpuReadState));
        const int64_t frameProcessed100ns = monotonicNow100ns();
        shared->frameProcessingLatency.record(
            frameProcessed100ns,
            frameProcessed100ns - frameProcessingStarted100ns);
    }

    void onFrames(Direct3D11CaptureFramePool const& sender, bool fromGame) {
        try {
            std::lock_guard callbackLock(callbackMutex);
            if (!started.load(std::memory_order_acquire)) return;
            if (!fromGame && testStallActive(TestCaptureStall::Mode::Silent)) return;
            if (fromGame && !game.verified) {
                verifyGameFrames(sender);
                return;
            }
            if (fromGame != recordGame.load(std::memory_order_acquire)) {
                if (!fromGame && pullQueue && capturePipelinePolicy().desktopGapFill) keepNewestDesktopFrame(sender);
                else if (!capturePipelinePolicy().idlePoolNoDrain) drain(sender, fromGame);
                // Otherwise the pool fills and WGC stops writing into it; the
                // switch back drains what is left (setRecordGame).
                return;
            }
            if (!fromGame) dropGapFill();

            while (auto frame = sender.TryGetNextFrame()) {
                traceArrival(frame, fromGame);
                ++shared->acquiredUpdates;

                const auto size = frame.ContentSize();
                if (size.Width <= 0 || size.Height <= 0) {
                    try { frame.Close(); } catch (...) {}
                    continue;
                }
                if (fromGame) {
                    if (size.Width != game.size.Width || size.Height != game.size.Height) {
                        try { frame.Close(); } catch (...) {}
                        game.size = size;
                        game.verified = false;
                        game.blank.reset();
                        heldFrame.drop(closePending);
                        sender.Recreate(direct3DDevice, game.format, resourceSizingPolicy().wgcBuffers, size);
                        return;
                    }
                    if (size.Width != framePoolSize.Width || size.Height != framePoolSize.Height) {
                        try { frame.Close(); } catch (...) {}
                        continue;
                    }
                    game.lastFrame100ns = monotonicNow100ns();
                    if (!watchRecordedGameFrame(frame, size)) {
                        // Went blank: this and later game frames wait for
                        // verification again; the desktop fills the gap.
                        try { frame.Close(); } catch (...) {}
                        heldFrame.drop(closePending);
                        return;
                    }
                } else if (size.Width != framePoolSize.Width || size.Height != framePoolSize.Height) {
                    try { frame.Close(); } catch (...) {}
                    frame = nullptr;
                    heldFrame.drop(closePending);
                    framePoolSize = size;
                    // Queued selected frames still hold their slot's textures
                    // and tone-mapping views, so they stay valid until retired.
                    texturePool.reset();
                    sourceClock.reset();
                    sourceClockRejectionLogged = false;
                    shared->beginEpoch();
                    {
                        std::lock_guard stateLock(shared->stateMutex);
                        shared->resolution =
                            std::to_string(size.Width) + "x" + std::to_string(size.Height);
                    }
                    sender.Recreate(direct3DDevice, framePoolPixelFormat, resourceSizingPolicy().wgcBuffers, size);
                    return;
                }

                const int64_t sourceRelative100ns = frame.SystemRelativeTime().count();
                if (testStallActive(TestCaptureStall::Mode::Reject) && sourceClock.last() < kPoisonedClock) {
                    sourceClock.accept(kPoisonedClock);
                }
                if (!sourceClock.accept(sourceRelative100ns)) {
                    ++shared->nonMonotonicTimestamps;
                    if (!sourceClockRejectionLogged) {
                        sourceClockRejectionLogged = true;
                        std::cerr << "[capture] WGC rejected stale source timestamp=" << sourceRelative100ns
                                  << " last=" << sourceClock.last() << '\n';
                    }
                    try { frame.Close(); } catch (...) {}
                    continue;
                }
                ++shared->desktopPresents;
                const int64_t sourceTimestamp100ns = mediaTimeFromSystemRelative100ns(sourceRelative100ns);
                int64_t outputTimestamp100ns = 0;
                if (!shared->selectFrameTimestamp(sourceTimestamp100ns, outputTimestamp100ns)) {
                    try { frame.Close(); } catch (...) {}
                    continue;
                }
                PendingFrame pending { std::move(frame), outputTimestamp100ns, size, fromGame };
                frame = nullptr;
                const auto prepare = [this](PendingFrame next) { prepareAndPublish(std::move(next)); };
                if (!capturePipelinePolicy().holdUntilTick) {
                    prepare(std::move(pending));
                    continue;
                }
                // Without the encoder's flush nothing may be held.
                const auto* queue = pullQueue;
                heldFrame.arrive(std::move(pending), outputTimestamp100ns,
                    queue ? queue->nextDeadline100ns() : 0,
                    [queue](int64_t older, int64_t newer) { return queue && queue->wouldSupersede(older, newer); },
                    prepare, closePending);
            }
        } catch (const winrt::hresult_error& error) {
            ++shared->callbackErrors;
            fail("WGC frame callback failed: " + narrow(error.message().c_str()));
        } catch (const std::exception& error) {
            ++shared->callbackErrors;
            fail("WGC frame callback failed: " + std::string(error.what()));
        } catch (...) {
            ++shared->callbackErrors;
            fail("WGC frame callback failed with an unknown error.");
        }
    }

    // Checks recorded game frames without stalling capture: one patch readback
    // in flight at a time, collected once the GPU has finished it. Returns
    // false once the window has gone blank, which unverifies it so hybrid
    // capture returns to the desktop. Called with callbackMutex held.
    bool watchRecordedGameFrame(winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame const& frame,
        winrt::Windows::Graphics::SizeInt32 size) {
        if (auto content = game.watch.poll(d3dContext.Get())) {
            if (game.blank.observe(*content)) {
                game.verified = false;
                game.blank.reset();
                game.lastProbe100ns = 0;
                std::cerr << "[capture] Hybrid capture saw only black game-window frames; returning to the desktop.\n";
                return false;
            }
        }
        const int64_t now = monotonicNow100ns();
        if (!game.watch.pending() && now - game.lastWatch100ns >= kGameWatchInterval100ns) {
            game.lastWatch100ns = now;
            auto access = frame.Surface().template as<
                ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (SUCCEEDED(access->GetInterface(IID_PPV_ARGS(&texture))) && texture) {
                game.watch.request(d3dDevice.Get(), d3dContext.Get(), texture.Get(),
                    static_cast<UINT>(size.Width), static_cast<UINT>(size.Height));
            }
        }
        return true;
    }

    // Game frames are recorded only after one is seen with content; a window
    // that captures black-only (hidden from capture, exclusive fullscreen)
    // keeps the desktop. Called with callbackMutex held.
    void verifyGameFrames(Direct3D11CaptureFramePool const& sender) {
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame newest { nullptr };
        while (auto frame = sender.TryGetNextFrame()) {
            if (newest) { try { newest.Close(); } catch (...) {} }
            newest = frame;
        }
        if (!newest) return;
        const auto size = newest.ContentSize();
        const int64_t now = monotonicNow100ns();
        if (size.Width == game.size.Width && size.Height == game.size.Height &&
            now - game.lastProbe100ns >= kGameProbeInterval100ns) {
            game.lastProbe100ns = now;
            auto access = newest.Surface().template as<
                ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (SUCCEEDED(access->GetInterface(IID_PPV_ARGS(&texture))) && texture &&
                gameFrameHasContent(d3dDevice.Get(), d3dContext.Get(), texture.Get(),
                    static_cast<UINT>(size.Width), static_cast<UINT>(size.Height), probeStaging)) {
                game.verified = true;
                game.blank.reset();
                game.lastWatch100ns = now;
                game.lastFrame100ns = now;
                std::cerr << "[capture] Hybrid capture verified game-window frames.\n";
            }
        }
        try { newest.Close(); } catch (...) {}
    }

    void openGame(HWND gameWindow) {
        try {
            auto interop = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
            winrt::com_ptr<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem> abiItem;
            winrt::check_hresult(interop->CreateForWindow(
                gameWindow,
                __uuidof(ABI::Windows::Graphics::Capture::IGraphicsCaptureItem),
                abiItem.put_void()));
            game.item = abiItem.as<GraphicsCaptureItem>();
            game.size = game.item.Size();
            game.format = capturePipelinePolicy().sdrGameBgra ? DirectXPixelFormat::B8G8R8A8UIntNormalized
                                                              : framePoolPixelFormat;
            game.framePool = Direct3D11CaptureFramePool::CreateFreeThreaded(
                direct3DDevice, game.format, resourceSizingPolicy().wgcBuffers, game.size);
            game.frameArrivedToken = game.framePool.FrameArrived([this](auto const& sender, auto const&) {
                onFrames(sender, true);
            });
            traceVram(d3dDevice.Get(), "wgc-game-pool");
            game.session = game.framePool.CreateCaptureSession(game.item);
            game.session.IsCursorCaptureEnabled(true);
            setUpdateInterval(game.session, cadenceFps);
            try { game.session.IsBorderRequired(false); } catch (...) {}
            game.window = gameWindow;
            if (!overlayCompositor) {
                auto compositor = std::make_shared<OverlayCompositor>(d3dDevice, d3dContext);
                std::string error;
                if (compositor->initialize(error)) overlayCompositor = std::move(compositor);
                else std::cerr << "[capture] Overlay compositor unavailable: " << error << '\n';
            }
            if (!overlayCapture) {
                overlayCapture = std::make_unique<OverlayWindowCapture>(
                    d3dDevice, d3dContext, static_cast<IUnknown*>(winrt::get_abi(direct3DDevice)));
            }
            game.session.StartCapture();
            std::cerr << "[capture] Hybrid capture watching game window " << game.size.Width << 'x'
                      << game.size.Height << ".\n";
        } catch (const winrt::hresult_error& error) {
            closeGame();
            failedGameWindow = gameWindow;
            std::cerr << "[capture] Hybrid capture cannot capture the game window: "
                      << hresultHex(error.code()) << '\n';
        }
    }

    void closeGame() {
        // An undrained desktop pool raises no FrameArrived until it is drained.
        if (capturePipelinePolicy().idlePoolNoDrain) setRecordGame(false, "game window closed");
        recordGame.store(false, std::memory_order_release);
        if (game.framePool) {
            try { game.framePool.FrameArrived(game.frameArrivedToken); } catch (...) {}
        }
        std::lock_guard callbackLock(callbackMutex);
        heldFrame.drop(closePending);
        dropGapFill();
        if (game.session) {
            try { game.session.Close(); } catch (...) {}
        }
        if (game.framePool) {
            try { game.framePool.Close(); } catch (...) {}
        }
        game = {};
        if (overlayCapture) overlayCapture->clear();
        coveredSince100ns = 0;
        lastCoverageReason.clear();
    }

    void setRecordGame(bool next, const std::string& reason) {
        if (recordGame.load(std::memory_order_acquire) == next) return;
        if (capturePipelinePolicy().idlePoolNoDrain) {
            // The pool now recorded sat undrained: drop its stale frames before
            // any callback can queue them.
            std::lock_guard callbackLock(callbackMutex);
            auto const& pool = next ? game.framePool : framePool;
            if (pool) drain(pool, next);
            recordGame.store(next, std::memory_order_release);
        } else if (recordGame.exchange(next, std::memory_order_acq_rel) == next) {
            return;
        }
        if (auto* queue = shared->frameQueue.load(std::memory_order_acquire)) {
            queue->traceCapture('s', monotonicNow100ns(), next ? 1u : 0u);
        }
        shared->recordingGameWindow.store(next, std::memory_order_relaxed);
        shared->recordedSourceSince100ns.store(monotonicNow100ns(), std::memory_order_relaxed);
        std::cerr << "[capture] Hybrid capture records "
                  << (next ? "the game window" : "the desktop: " + reason) << ".\n";
    }

    // Selection trace: why hybrid capture keeps the desktop. Codes: 1 overlay,
    // 2 waiting for game frames, 3 size mismatch, 4 other.
    void traceCoverage(const std::string& reason) {
        auto* queue = shared->frameQueue.load(std::memory_order_acquire);
        if (!queue) return;
        const uint32_t code = reason.find("overlay") != std::string::npos ? 1u
            : reason.find("waiting") != std::string::npos ? 2u
            : reason.find("game window is") != std::string::npos ? 3u : 4u;
        queue->traceCapture('v', monotonicNow100ns(), code);
    }

    // Runs on the backend thread every poll.
    // The recording rate can change while capture runs; a cap left at the old
    // rate would deliver one frame per recorded frame at the new one.
    void refreshUpdateInterval() {
        const int fps = shared->targetFps.load(std::memory_order_relaxed);
        if (fps == cadenceFps) return;
        cadenceFps = fps;
        setUpdateInterval(session, fps);
        setUpdateInterval(game.session, fps);
        std::cerr << "[capture-pipeline] WGC minUpdateInterval100ns=" << updateInterval100ns(fps)
                  << " fps=" << fps << '\n';
    }

    // Returns whether the game window is in front: what is above it then has
    // to be watched on a short poll, since no window event reports it all.
    bool updateHybrid() {
        if (window || !capturePipelinePolicy().hybridGameCapture) return false;
        auto wanted = static_cast<HWND>(shared->hybridGameWindow.load(std::memory_order_acquire));
        if (wanted && !IsWindow(wanted)) wanted = nullptr;
        if (wanted != game.window) {
            closeGame();
            if (wanted && wanted != failedGameWindow) openGame(wanted);
        }
        if (!game.session) return false;

        auto coverage = gameWindowCoverage(game.window, output.desc.Monitor);
        if (coverage.covers && !coverage.overlays.empty() && !overlayCompositor) {
            coverage = { false, "overlays above game cannot be composited" };
        }
        if (coverage.covers && overlayCapture) {
            MONITORINFO info { sizeof(info) };
            GetMonitorInfoW(output.desc.Monitor, &info);
            if (!overlayCapture->sync(coverage.overlays, info.rcMonitor)) {
                coverage = { false, "overlay above game not captured yet" };
            }
        }
        if (coverage.covers) {
            std::lock_guard callbackLock(callbackMutex);
            if (!game.verified) {
                coverage = { false, "waiting for game-window frames with content" };
            } else if (recordGame.load(std::memory_order_acquire) && game.lastFrame100ns > 0 &&
                monotonicNow100ns() - game.lastFrame100ns > kGameSilence100ns) {
                // Checked on the backend's existing poll; verification starts
                // over, so recording returns only once frames with content do.
                game.verified = false;
                game.blank.reset();
                game.lastProbe100ns = 0;
                coverage = { false, "game window stopped delivering frames" };
            } else if (game.size.Width != framePoolSize.Width || game.size.Height != framePoolSize.Height) {
                coverage = { false, "game window is " + std::to_string(game.size.Width) + "x" +
                    std::to_string(game.size.Height) + ", monitor is " +
                    std::to_string(framePoolSize.Width) + "x" + std::to_string(framePoolSize.Height) };
            }
        }
        if (!coverage.covers) {
            coveredSince100ns = 0;
            if (coverage.reason != lastCoverageReason) {
                lastCoverageReason = coverage.reason;
                traceCoverage(coverage.reason);
                if (!recordGame.load(std::memory_order_acquire)) {
                    std::cerr << "[capture] Hybrid capture stays on the desktop: " << coverage.reason << ".\n";
                }
            }
            setRecordGame(false, coverage.reason);
            return coverage.inFront;
        }
        if (!lastCoverageReason.empty()) {
            if (auto* queue = shared->frameQueue.load(std::memory_order_acquire)) {
                queue->traceCapture('v', monotonicNow100ns(), 0);
            }
        }
        lastCoverageReason.clear();
        const int64_t now = monotonicNow100ns();
        if (!coveredSince100ns) coveredSince100ns = now;
        if (now - coveredSince100ns >= kGameSwitchDelay100ns) setRecordGame(true, {});
        return true;
    }
};

WgcCaptureBackend::WgcCaptureBackend(
    std::shared_ptr<CaptureSharedState> shared,
    SelectedOutput output,
    void* window,
    std::string targetName)
    : impl_(std::make_unique<Impl>(
          std::move(shared),
          std::move(output),
          static_cast<HWND>(window),
          std::move(targetName))) {}

WgcCaptureBackend::~WgcCaptureBackend() {
    stop();
}

BackendStartResult WgcCaptureBackend::start() {
    auto& state = *impl_;
    if (auto* tickGate = state.shared->captureTickGate.load(std::memory_order_acquire)) {
        tickGate->deactivate();
    }
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        state.apartmentInitialized = true;
        state.apartmentThreadId = GetCurrentThreadId();
        HRESULT hr = createD3dDeviceForOutput(state.output.adapter.Get(), state.d3dDevice, state.d3dContext);
        if (FAILED(hr)) return { false, "D3D11 device creation for WGC failed: " + hresultHex(hr) };
        traceVram(state.d3dDevice.Get(), "wgc-device");

        Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
        hr = state.d3dDevice.As(&dxgiDevice);
        if (FAILED(hr)) return { false, "Could not query IDXGIDevice for WGC: " + hresultHex(hr) };

        winrt::com_ptr<::IInspectable> inspectableDevice;
        hr = CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice.Get(), inspectableDevice.put());
        if (FAILED(hr)) return { false, "CreateDirect3D11DeviceFromDXGIDevice failed: " + hresultHex(hr) };
        state.direct3DDevice = inspectableDevice.as<IDirect3DDevice>();

        winrt::hresult_error factoryError;
        auto interop = winrt::try_get_activation_factory<
            GraphicsCaptureItem,
            IGraphicsCaptureItemInterop>(factoryError);
        if (!interop) {
            return {
                false,
                "Could not activate Windows.Graphics.Capture interop: " +
                    hresultHex(factoryError.code())
            };
        }
        winrt::com_ptr<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem> abiItem;
        if (state.window) {
            if (!IsWindow(state.window)) {
                return { false, "The selected game window is no longer available." };
            }
            hr = interop->CreateForWindow(
                state.window,
                __uuidof(ABI::Windows::Graphics::Capture::IGraphicsCaptureItem),
                abiItem.put_void());
            if (FAILED(hr)) return { false, "CreateForWindow failed: " + hresultHex(hr) };
        } else {
            hr = interop->CreateForMonitor(
                state.output.desc.Monitor,
                __uuidof(ABI::Windows::Graphics::Capture::IGraphicsCaptureItem),
                abiItem.put_void());
            if (FAILED(hr)) return { false, "CreateForMonitor failed: " + hresultHex(hr) };
        }
        state.item = abiItem.as<GraphicsCaptureItem>();

        state.itemClosedToken = state.item.Closed([this](auto const&, auto const&) {
            impl_->fail("Windows.Graphics.Capture item closed.");
        });

        DirectXPixelFormat pixelFormat = DirectXPixelFormat::B8G8R8A8UIntNormalized;
        state.shared->hdrTonemappingActive.store(false, std::memory_order_relaxed);
        if (state.output.hdrEnabled) {
            float sdrWhiteLevel = monitorSdrWhiteLevel(state.output.desc.Monitor);
            state.tonemapper = std::make_shared<Tonemapper>(state.d3dDevice);
            std::string tonemapperError;
            if (state.tonemapper->Initialize(tonemapperError, sdrWhiteLevel)) {
                pixelFormat = DirectXPixelFormat::R16G16B16A16Float;
                state.shared->hdrTonemappingActive.store(true, std::memory_order_relaxed);
            } else {
                state.tonemapper.reset();
            }
        }

        state.framePoolPixelFormat = pixelFormat;
        state.framePoolSize = state.item.Size();
        state.framePool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            state.direct3DDevice,
            pixelFormat,
            resourceSizingPolicy().wgcBuffers,
            state.framePoolSize);

        traceVram(state.d3dDevice.Get(), "wgc-monitor-pool");
        state.frameArrivedToken = state.framePool.FrameArrived([this](auto const& sender, auto const&) {
            impl_->onFrames(sender, false);
        });

        state.session = state.framePool.CreateCaptureSession(state.item);
        state.session.IsCursorCaptureEnabled(true);
        // A requested interval caps delivery; it does not promise a rate.
        state.cadenceFps = state.shared->targetFps.load(std::memory_order_relaxed);
        std::cerr << "[capture-pipeline] WGC minUpdateInterval100ns="
                  << (setUpdateInterval(state.session, state.cadenceFps)
                         ? std::to_string(updateInterval100ns(state.cadenceFps)) : std::string("unavailable"))
                  << " fps=" << state.cadenceFps << '\n';
        try {
            state.session.IsBorderRequired(false);
        } catch (...) {
        }
        state.shared->recordingGameWindow.store(false, std::memory_order_relaxed);
        state.shared->recordedSourceSince100ns.store(monotonicNow100ns(), std::memory_order_relaxed);
        if (state.testStall.mode != TestCaptureStall::Mode::None) {
            state.testStallAt100ns = monotonicNow100ns() + state.testStall.after100ns;
        }
        state.started.store(true, std::memory_order_release);
        if (capturePipelinePolicy().holdUntilTick) {
            if (auto* queue = state.shared->frameQueue.load(std::memory_order_acquire)) {
                queue->setBeforeSelect([impl = impl_.get()] {
                    std::lock_guard callbackLock(impl->callbackMutex);
                    impl->flushForTick();
                });
                std::lock_guard callbackLock(state.callbackMutex);
                state.pullQueue = queue;
            }
        }
        std::cerr << "[capture-pipeline] WGC holdUntilTick=" << capturePipelinePolicy().holdUntilTick << '\n';
        state.session.StartCapture();
        const bool capturesWindow = state.window != nullptr;
        const auto backendKind = capturesWindow
            ? CaptureBackendKind::WgcWindow
            : CaptureBackendKind::Wgc;
        const std::string captureName = capturesWindow && !state.targetName.empty()
            ? state.targetName
            : state.output.displayName;
        state.shared->setActiveBackend(backendKind);
        state.shared->running.store(true, std::memory_order_release);
        state.shared->setStatus(
            std::string("Windows.Graphics.Capture is running on ") + captureName + ".");
        std::cerr << "[capture] Windows.Graphics.Capture started on "
                  << captureName
                  << " target=" << (capturesWindow ? "game-window" : "monitor")
                  << ".\n";
        return { true, {} };
    } catch (const winrt::hresult_error& error) {
        return { false, "WGC start failed: " + narrow(error.message().c_str()) };
    } catch (const std::exception& error) {
        return { false, "WGC start failed: " + std::string(error.what()) };
    }
}

BackendOutcome WgcCaptureBackend::run(std::stop_token stopToken) {
    // While the hybrid game window is in front, what is above it has to be
    // polled: Windows has no event for a window fading in or turning hidden
    // from capture, and a location hook would fire on every cursor move.
    // Otherwise the thread sleeps until something it acts on happens: a wake
    // (game window, rate, failure, stall, stop), the device being removed, or
    // another window coming to the front.
    constexpr auto kCoveragePoll = std::chrono::milliseconds(25);
    // Only where Windows cannot signal device removal.
    constexpr auto kDeviceCheckPoll = std::chrono::milliseconds(1000);
    // A monitor switched on or off sends several display changes in a row;
    // monitor capture is rebuilt once, this long after the last of them.
    constexpr auto kDisplaySettle = std::chrono::milliseconds(750);
    uint64_t seenDisplayChanges = display_changes::generation();
    std::optional<std::chrono::steady_clock::time_point> displayRebuildAt;
    bool displayRestart = false;
    BackendWait wait(impl_->shared->backendWakeEvent, impl_->d3dDevice.Get());
    std::stop_callback wakeOnStop(stopToken, [shared = impl_->shared] { shared->wakeBackend(); });
    auto nextDeviceCheck = std::chrono::steady_clock::now() + kDeviceCheckPoll;
    while (!stopToken.stop_requested() && !impl_->failed.load(std::memory_order_acquire) &&
           !impl_->restartRequested.load(std::memory_order_acquire)) {
        impl_->refreshUpdateInterval();
        const bool gameInFront = impl_->updateHybrid();
        // A driver reset can remove the device while every WGC call still
        // succeeds and no frame ever arrives again. Looked at when Windows
        // signals it, or once a second where it cannot.
        const auto now = std::chrono::steady_clock::now();
        const bool checkDevice = wait.signalsDeviceRemoval() ? wait.deviceRemovalSignaled() : now >= nextDeviceCheck;
        if (checkDevice && impl_->d3dDevice) {
            nextDeviceCheck = now + kDeviceCheckPoll;
            const HRESULT removed = impl_->d3dDevice->GetDeviceRemovedReason();
            if (FAILED(removed)) {
                long expected = 0;
                impl_->shared->deviceRemovedHr.compare_exchange_strong(expected, static_cast<long>(removed));
                impl_->fail("WGC capture device removed: " + hresultHex(removed));
                break;
            }
        }
        if (!impl_->window) {
            if (const uint64_t changes = display_changes::generation(); changes != seenDisplayChanges) {
                seenDisplayChanges = changes;
                displayRebuildAt = now + kDisplaySettle;
            }
            if (displayRebuildAt && now >= *displayRebuildAt) {
                displayRestart = true;
                break;
            }
        }
        std::optional<std::chrono::milliseconds> timeout;
        if (gameInFront) timeout = kCoveragePoll;
        else if (!wait.signalsDeviceRemoval()) timeout = kDeviceCheckPoll;
        if (displayRebuildAt) {
            const auto settle = std::chrono::ceil<std::chrono::milliseconds>(*displayRebuildAt - now);
            timeout = timeout ? std::min(*timeout, settle) : settle;
        }
        if (gameInFront) wait.poll(*timeout);
        else wait.wait(timeout);
    }
    if (stopToken.stop_requested()) return BackendOutcome::Stopped;
    if (displayRestart && !impl_->failed.load(std::memory_order_acquire)) {
        ++impl_->shared->displayRestarts;
        std::cerr << "[capture] Displays changed; rebuilding WGC monitor capture." << std::endl;
        return BackendOutcome::Restart;
    }
    if (!impl_->failed.load(std::memory_order_acquire) && impl_->restartRequested.load(std::memory_order_acquire)) {
        return BackendOutcome::Restart;
    }
    const std::string reason = impl_->failure();
    impl_->shared->setStatus(reason.empty() ? "Windows.Graphics.Capture stopped unexpectedly." : reason);
    return BackendOutcome::Failed;
}

void WgcCaptureBackend::stop() {
    auto& state = *impl_;
    state.started.store(false, std::memory_order_release);
    if (auto* queue = state.pullQueue) {
        queue->setBeforeSelect({});
        std::lock_guard callbackLock(state.callbackMutex);
        state.pullQueue = nullptr;
    }
    state.closeGame();
    if (state.framePool) {
        try {
            state.framePool.FrameArrived(state.frameArrivedToken);
        } catch (...) {
        }
    }
    if (state.item) {
        try {
            state.item.Closed(state.itemClosedToken);
        } catch (...) {
        }
    }
    {
        std::lock_guard callbackLock(state.callbackMutex);
        state.heldFrame.drop(Impl::closePending);
        state.dropGapFill();
        if (state.session) {
            try {
                state.session.Close();
            } catch (...) {
            }
            state.session = nullptr;
        }
        if (state.framePool) {
            try {
                state.framePool.Close();
            } catch (...) {
            }
            state.framePool = nullptr;
        }
        state.item = nullptr;
        state.direct3DDevice = nullptr;
        state.tonemapper.reset();
        state.texturePool.reset();
        state.d3dContext.Reset();
        state.d3dDevice.Reset();
    }
    state.shared->hdrTonemappingActive.store(false, std::memory_order_relaxed);
    if (state.apartmentInitialized && state.apartmentThreadId == GetCurrentThreadId()) {
        winrt::uninit_apartment();
        state.apartmentInitialized = false;
        state.apartmentThreadId = 0;
    }
}

}  // namespace clipture::capture
