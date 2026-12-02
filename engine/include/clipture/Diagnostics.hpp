#pragma once

#include "clipture/VideoCadenceAnalysis.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace clipture {

enum class EncoderName {
    Nvenc,
    MediaFoundationHardware,
    Software,
    Unavailable
};

struct Diagnostics {
    std::string captureApi = "Windows.Graphics.Capture";
    std::string requestedCaptureBackend = "auto";
    std::string activeCaptureBackend = "none";
    std::string captureFallbackReason;
    std::string captureTargetKind = "monitor";
    std::string captureTargetName = "Primary display";
    uint32_t displayRefreshNumerator = 0;
    uint32_t displayRefreshDenominator = 1;
    double displayRefreshHz = 0.0;
    uint64_t captureAcquiredUpdates = 0;
    uint64_t captureDesktopPresents = 0;
    uint64_t capturePointerUpdates = 0;
    uint64_t capturePublishedFrames = 0;
    uint64_t captureAccumulatedFrames = 0;
    uint64_t captureAccumulationEvents = 0;
    uint64_t captureSamplerRejections = 0;
    uint64_t captureNonMonotonicTimestamps = 0;
    uint64_t captureAcquireTimeouts = 0;
    uint64_t captureAcquireImmediateMisses = 0;
    uint64_t captureAcquireGraceHits = 0;
    uint64_t captureAcquireGraceTimeouts = 0;
    uint64_t captureAccessLosses = 0;
    uint64_t captureRecreationAttempts = 0;
    uint64_t captureRecreationSuccesses = 0;
    uint64_t captureFallbacks = 0;
    // Rebuilds of a capture that went silent with a game in front, and the
    // last one's silence and counters since its last new picture.
    uint64_t captureStallRestarts = 0;
    uint64_t captureLastStallSilenceMs = 0;
    uint64_t captureLastStallAcquired = 0;
    uint64_t captureLastStallRejectedTimestamps = 0;
    uint64_t captureLastStallCallbackErrors = 0;
    uint64_t captureDisplayRestarts = 0;
    std::string captureStallHeldReason;
    std::string captureClockMode = "capture-sampled";
    uint64_t captureClockTickRequests = 0;
    uint64_t captureClockTickWakeups = 0;
    uint64_t captureClockTickCoalesced = 0;
    uint64_t captureClockTickCompletions = 0;
    uint64_t captureClockTickCompletionWaits = 0;
    uint64_t captureClockTickCompletionTimeouts = 0;
    uint64_t presentLatchWaits = 0;
    uint64_t presentLatchHits = 0;
    uint64_t presentLatchTimeouts = 0;
    uint64_t catchUpEvents = 0;
    uint64_t historicalFramesRecovered = 0;
    uint64_t catchUpRepeatedTicks = 0;
    double desktopPresentFps = 0.0;
    double publishedFreshFps = 0.0;
    double recentPublishedFreshFps = 0.0;
    double recentEncoderInputFps = 0.0;
    double recentEncoderOutputFps = 0.0;
    double recentEncoderDistinctSourceFps = 0.0;
    double encodedRepeatRatio = 0.0;
    double encodedMotionRepeatRatioPercent = 0.0;
    double recentMotionRepeatRatioPercent = 0.0;
    uint64_t motionFramesTotal = 0;
    uint64_t motionFramesRepeated = 0;
    uint64_t recentMotionFramesTotal = 0;
    uint64_t recentMotionFramesRepeated = 0;
    bool stillFrameDuplicationEnabled = false;
    uint64_t encoderDistinctSourceFrames = 0;
    uint64_t encoderRepeatedSourceFrames = 0;
    uint64_t encoderUnknownSourceFrames = 0;
    uint64_t recentEncoderRepeatedSourceFrames = 0;
    uint64_t recentEncoderUnknownSourceFrames = 0;
    EncoderName activeEncoder = EncoderName::Unavailable;
    std::string encoderMode = "Unavailable";
    std::string gpu = "Unknown";
    std::string microphoneDevice = "Unknown";
    std::string display = "Primary display";
    bool hdrTonemapping = false;
    std::string videoSourceResolution = "Unknown";
    std::string videoOutputResolution = "Unknown";
    std::string videoScaling = "Unknown";
    std::string clipTargetResolution = "Unknown";
    std::string codec = "H.264";
    std::string resolution = "Native monitor";
    int fps = 30;
    int bitrateMbps = 40;
    bool hardwareAcceleration = false;
    int droppedFrames = 0;
    int captureOverflowDrops = 0;
    int captureCoalescedDrops = 0;
    uint64_t frameQueueMaxDepth = 0;
    int sourceFramesSuperseded = 0;
    int captureSlotDrops = 0;
    // GPU slot pools that grow under load and free idle slots: slots held
    // now, the most held at once, and how many were freed for sitting idle.
    int captureTextureSlots = 0;
    int captureTextureSlotsPeak = 0;
    uint64_t captureTextureSlotIdleReleases = 0;
    int captureCallbackErrors = 0;
    int schedulerDroppedFrames = 0;
    int schedulerRepeatedFrames = 0;
    int encoderQueueDrops = 0;
    int encoderRepeatCoalesced = 0;
    uint64_t encoderAdmissionRejections = 0;
    int encoderQueuedFreshFrames = 0;
    int encoderQueuedRepeatFrames = 0;
    int nvencSurfaceDrops = 0;
    int nvencInputDrops = 0;
    int encoderBackpressureDrops = 0;
    int nvencInFlightFrames = 0;
    int nvencOutputSlots = 0;
    int nvencOutputSlotsPeak = 0;
    uint64_t nvencOutputSlotIdleReleases = 0;
    int64_t maximumCaptureGap100ns = 0;
    int64_t maximumSubmitLatency100ns = 0;
    int64_t averageScaleLatency100ns = 0;
    int64_t maximumScaleLatency100ns = 0;
    int64_t averageInputMapLatency100ns = 0;
    int64_t maximumInputMapLatency100ns = 0;
    int64_t averageNvencCallLatency100ns = 0;
    int64_t maximumNvencCallLatency100ns = 0;
    int64_t averageOutputDrainLatency100ns = 0;
    int64_t maximumOutputDrainLatency100ns = 0;
    int64_t recentCaptureAcquireP95_100ns = 0;
    int64_t recentCaptureSourceIntervalP50_100ns = 0;
    int64_t recentCaptureSourceIntervalP95_100ns = 0;
    int64_t recentCaptureSourceIntervalMaximum100ns = 0;
    int64_t recentPublishedPtsIntervalP50_100ns = 0;
    int64_t recentPublishedPtsIntervalP95_100ns = 0;
    int64_t recentPublishedPtsIntervalMaximum100ns = 0;
    int64_t recentPublishedWallIntervalP50_100ns = 0;
    int64_t recentPublishedWallIntervalP95_100ns = 0;
    int64_t recentPublishedWallIntervalMaximum100ns = 0;
    int64_t recentCapturePreparationP50_100ns = 0;
    int64_t recentCapturePreparationP95_100ns = 0;
    int64_t recentCaptureCursorP95_100ns = 0;
    int64_t recentCaptureProcessingP50_100ns = 0;
    int64_t recentCaptureProcessingP95_100ns = 0;
    int64_t recentSchedulerWakeLatenessP50_100ns = 0;
    int64_t recentSchedulerWakeLatenessP95_100ns = 0;
    int64_t recentSchedulerWakeLatenessMaximum100ns = 0;
    int64_t recentEncoderQueueResidenceP50_100ns = 0;
    int64_t recentEncoderQueueResidenceP95_100ns = 0;
    int64_t recentEncoderQueueResidenceMaximum100ns = 0;
    int64_t recentEncoderInputIntervalP50_100ns = 0;
    int64_t recentEncoderInputIntervalP95_100ns = 0;
    int64_t recentEncoderInputIntervalMaximum100ns = 0;
    int64_t recentEncoderOutputIntervalP50_100ns = 0;
    int64_t recentEncoderOutputIntervalP95_100ns = 0;
    int64_t recentEncoderOutputIntervalMaximum100ns = 0;
    int64_t recentInputPreparationP50_100ns = 0;
    int64_t recentInputPreparationP95_100ns = 0;
    int64_t recentInputMapP50_100ns = 0;
    int64_t recentInputMapP95_100ns = 0;
    int64_t recentNvencCallP50_100ns = 0;
    int64_t recentNvencCallP95_100ns = 0;
    int64_t recentOutputEventWaitP50_100ns = 0;
    int64_t recentOutputEventWaitP95_100ns = 0;
    int64_t recentOutputLockP95_100ns = 0;
    int64_t recentOutputCopyP95_100ns = 0;
    int64_t recentOutputUnmapP95_100ns = 0;
    uint64_t nvencZeroCopyFrames = 0;
    uint64_t nvencCopyFallbackFrames = 0;
    uint64_t nvencConvertedFrames = 0;
    uint64_t captureEpoch = 0;
    std::string capturePressure = "healthy";
    // The game in front running as administrator (kept for a minute after),
    // and the admin hotkey relay's state (ADR 0024).
    std::string adminGame;
    bool adminGameInFront = false;
    std::string adminHotkeyRelay = "off";
    std::string adminHotkeySetup = "missing";
    // GPU scheduling class of the engine's work (raised to realtime once frame
    // drops show starvation, with the boost on), and the adapter facts a
    // contention report needs.
    bool gpuPriorityBoost = false;
    bool gpuPriorityRaised = false;
    // Why it is raised ("queued drops", "steady drops", "remembered", "start
    // raised"), how many
    // games the per-game memory holds, and how many of the last 15 detection
    // windows lost frames.
    std::string gpuPriorityReason;
    // Why the scheduling class last changed: a policy decision ("queued
    // drops", "back in front", "raise ineffective", "gpu quiet", ...) or
    // a gate ("encoder setup", VRAM). Kept after a lower, unlike the reason
    // above. And the known game the last detection pass saw in front.
    std::string gpuSchedulingChangeReason;
    std::string gpuPriorityForeground;
    // A raise the policy wants but a gate holds at normal ("encoder setup",
    // "video memory moving"; empty when none), and the shares of frames lost
    // before and during the last raise judged ineffective (-1 until one was).
    std::string gpuPriorityHold;
    double gpuPolicyIneffectiveBefore = -1;
    double gpuPolicyIneffectiveDuring = -1;
    int gpuPriorityRememberedGames = 0;
    int gpuStarvationLossyWindows = 0;
    // Adapter 3D busy percent since the previous diagnostics that asked for
    // it, and mean work packets in flight on the adapter at the last
    // detection pass that needed them (a game in front, or raised). -1 when
    // unknown or not read.
    double gpuBusyPercent = -1.0;
    // The foreground process's busiest GPU engine since the previous detailed
    // sample, in percent; -1 when not read.
    double foregroundGpuPercent = -1.0;
    // Hybrid capture is recording the game's window rather than the monitor.
    bool captureRecordingGameWindow = false;
    double gpuPacketsInFlight = -1.0;
    std::string gpuSchedulingRequested = "default";
    bool gpuSchedulingOverride = false;
    std::string gpuSchedulingClass = "default";
    int64_t gpuSchedulingStatus = 0;
    std::string hardwareGpuScheduling = "unknown";
    std::string gpuDriverVersion = "unknown";
    uint64_t vramDedicatedMb = 0;
    uint64_t vramBudgetMb = 0;
    uint64_t vramProcessUsageMb = 0;
    // Every process on the adapter, the game included.
    uint64_t vramAdapterUsageMb = 0;
    bool nvencAvailable = false;
    bool engineRunning = false;
    bool d3d11Ready = false;
    bool captureReady = false;
    bool audioReady = false;
    bool muxReady = false;
    int bufferedVideoPackets = 0;
    int bufferedAudioPackets = 0;
    bool videoReplayArchiveHealthy = false;
    bool audioReplayArchiveHealthy = false;
    uint64_t replayArchiveDiskBytes = 0;
    uint64_t replayArchiveRamFallbackBytes = 0;
    uint64_t replayArchiveResidentBytes = 0;
    uint64_t replayArchiveResidentBudgetBytes = 0;
    uint64_t replayArchiveReadCacheBytes = 0;
    int replayArchiveResidentPackets = 0;
    int replayArchiveDiskBackedPackets = 0;
    uint64_t replayArchiveQueuedBytes = 0;
    uint64_t replayArchivePersistedPackets = 0;
    uint64_t replayArchiveSpillCandidateInspections = 0;
    uint64_t replayArchiveWriteFailures = 0;
    int replayArchiveQueuedPackets = 0;
    int replayArchiveSegments = 0;
    int replayArchiveMaximumWriteBytes = 0;
    bool pcmRecoveryActive = false;
    int capturedFrames = 0;
    int queuedFrames = 0;
    int encoderAcceptedFrames = 0;
    int encoderOutputPackets = 0;
    int audioCapturedPackets = 0;
    int bufferDurationSeconds = 0;
    VideoCadenceAnalysis lastClipCadence;
    bool degraded = true;
    std::string status;
};

struct AudioInputDevice {
    std::string id;
    std::string name;
    bool isDefault = false;
    std::string state = "active";
    std::string matchKey;
};

struct DisplayDevice {
    std::string id;
    std::string name;
    bool isPrimary = false;
    int width = 0;
    int height = 0;
    int x = 0;
    int y = 0;
    bool hdr = false;
};

Diagnostics collectDiagnostics();
std::string toJson(const Diagnostics& diagnostics);
std::string encoderName(EncoderName encoder);
std::string audioInputDevicesJson();
std::string displayDevicesJson();
std::pair<int, int> maxDisplayDimensions();
std::string microphoneDeviceName(const std::string& deviceId);
std::string audioEndpointMatchKey(const std::string& deviceId);

}  // namespace clipture
