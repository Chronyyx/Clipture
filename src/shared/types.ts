export type EncoderName = "NVENC" | "Media Foundation Hardware" | "Software" | "Unavailable";
export type ThemeFontId = "glitten";

export interface FrameDropReasonDeltas {
  reportedDroppedFrames: number;
  captureQueueOverflow: number;
  captureSlotExhaustion: number;
  schedulerDeadlineMisses: number;
  encoderBackpressure: number;
  encoderBackpressureOther: number;
  captureCallbackErrors: number;
  captureQueueCoalesced: number;
  sourceFramesSuperseded: number;
  captureSamplerRejections: number;
  captureNonMonotonicTimestamps: number;
  captureAcquireTimeouts: number;
  captureAccessLosses: number;
  captureFallbacks: number;
  schedulerRepeats: number;
  encoderQueueDrops: number;
  encoderRepeatsCoalesced: number;
  nvencSurfaceDrops: number;
  nvencInputDrops: number;
}

export interface FrameDropActivityDeltas {
  captureUpdatesAcquired: number;
  desktopPresents: number;
  pointerUpdates: number;
  freshFramesPublished: number;
  accumulatedSourceFrames: number;
  accumulationEvents: number;
  captureAcquireImmediateMisses: number;
  captureAcquireGraceHits: number;
  captureAcquireGraceTimeouts: number;
  captureClockTickRequests: number;
  captureClockTickWakeups: number;
  captureClockTickCoalesced: number;
  captureClockTickCompletions: number;
  captureClockTickCompletionWaits: number;
  captureClockTickCompletionTimeouts: number;
  presentLatchWaits: number;
  presentLatchHits: number;
  presentLatchTimeouts: number;
  catchUpEvents: number;
  historicalFramesRecovered: number;
  catchUpRepeatedTicks: number;
  encoderAdmissionRejections: number;
  encoderFramesAccepted: number;
  encoderPacketsProduced: number;
  encoderDistinctSourceFrames: number;
  encoderRepeatedSourceFrames: number;
  encoderUnknownSourceFrames: number;
  replayPacketsPersisted: number;
}

export interface FrameDropTimelineSample {
  sampledAt: string;
  windowMs: number;
  reset: boolean;
  captureEpochChanged: boolean;
  dominantCountedReason: string;
  visualFreshnessBottleneck: string;
  countedReasonTotal: number;
  accountingDifference: number;
  reportedDropsPerSecond: number;
  freshnessRates: {
    targetFps: number;
    captureClockRequests: number;
    captureClockWakeups: number;
    captureClockCompletionTimeouts: number;
    presentLatchWaits: number;
    presentLatchHits: number;
    presentLatchTimeouts: number;
    captureAcquireImmediateMisses: number;
    captureAcquireGraceHits: number;
    captureAcquireGraceTimeouts: number;
    desktopPresents: number;
    desktopUpdateSupply: number;
    captureUpdates: number;
    freshFramesPublished: number;
    encoderFramesAccepted: number;
    encoderPacketsProduced: number;
    distinctSourceFramesEncoded: number;
  };
  reasons: FrameDropReasonDeltas;
  activity: FrameDropActivityDeltas;
  context: {
    captureEpoch: number;
    capturePressure: EngineDiagnostics["capturePressure"];
    activeCaptureBackend: string;
    captureClockMode: string;
    desktopPresentFps: number;
    publishedFreshFps: number;
    recentCaptureFps: number;
    recentEncoderInputFps: number;
    recentEncoderOutputFps: number;
    recentEncoderDistinctSourceFps: number;
    stillFrameDuplicationEnabled: boolean;
    captureSourceIntervalP95_100ns: number;
    publishedWallIntervalP95_100ns: number;
    schedulerWakeLatenessP95_100ns: number;
    encoderQueueResidenceP95_100ns: number;
    encoderInputIntervalP95_100ns: number;
    encoderOutputIntervalP95_100ns: number;
    queuedFrames: number;
    encoderQueuedFreshFrames: number;
    encoderQueuedRepeatFrames: number;
    nvencInFlightFrames: number;
    captureAcquireP95_100ns: number;
    capturePreparationP95_100ns: number;
    captureProcessingP95_100ns: number;
    inputPreparationP95_100ns: number;
    inputMapP95_100ns: number;
    nvencCallP95_100ns: number;
    outputEventWaitP95_100ns: number;
    outputLockP95_100ns: number;
    outputCopyP95_100ns: number;
    outputUnmapP95_100ns: number;
    maximumCaptureGap100ns: number;
    maximumSubmitLatency100ns: number;
    replayArchiveQueuedBytes: number;
    replayArchiveQueuedPackets: number;
    replayArchiveWriteFailures: number;
  };
}

export interface FrameDropAnalysis {
  sampleIntervalMinimumMs: number;
  maximumRetainedSamples: number;
  retainedWindowMs: number;
  definitions: {
    reportedDroppedFrames: string;
    countedReasons: string[];
    supportingIndicators: string[];
  };
  totals: FrameDropReasonDeltas;
  latest: FrameDropTimelineSample | null;
  timeline: FrameDropTimelineSample[];
}

export interface VideoCadenceBucket {
  secondIndex: number;
  duration100ns: number;
  sampleCount: number;
  distinctSourceFrames: number;
  repeatedSourceFrames: number;
  unknownSourceFrames: number;
  desktopPresentSourceFrames: number;
  pointerOnlySourceFrames: number;
  unknownUpdateKindSourceFrames: number;
  maximumSampleGap100ns: number;
  distinctSourceFps: number;
  desktopPresentSourceFps: number;
}

export interface VideoCadenceAnalysis {
  available: boolean;
  targetFps: number;
  span100ns: number;
  targetFrameDuration100ns: number;
  maximumSampleGap100ns: number;
  expectedOutputTicks: number;
  sampleCount: number;
  distinctSourceFrames: number;
  repeatedSourceFrames: number;
  unknownSourceFrames: number;
  desktopPresentSourceFrames: number;
  pointerOnlySourceFrames: number;
  unknownUpdateKindSourceFrames: number;
  longestHeldRunSamples: number;
  gapEvents: number;
  missingFrameSlots: number;
  underTargetSeconds: number;
  underTargetDesktopPresentSeconds: number;
  distinctSourceFps: number;
  desktopPresentSourceFps: number;
  repeatRatio: number;
  worstSecondDistinctSourceFps: number;
  worstSecondDesktopPresentSourceFps: number;
  buckets: VideoCadenceBucket[];
}

export interface EngineDiagnostics {
  captureApi: string;
  requestedCaptureBackend: string;
  activeCaptureBackend: string;
  captureFallbackReason: string;
  captureTargetKind: string;
  captureTargetName: string;
  displayRefreshNumerator: number;
  displayRefreshDenominator: number;
  displayRefreshHz: number;
  captureAcquiredUpdates: number;
  captureDesktopPresents: number;
  capturePointerUpdates: number;
  capturePublishedFrames: number;
  captureAccumulatedFrames: number;
  captureAccumulationEvents: number;
  captureSamplerRejections: number;
  captureNonMonotonicTimestamps: number;
  captureAcquireTimeouts: number;
  captureAcquireImmediateMisses: number;
  captureAcquireGraceHits: number;
  captureAcquireGraceTimeouts: number;
  captureAccessLosses: number;
  captureRecreationAttempts: number;
  captureRecreationSuccesses: number;
  captureFallbacks: number;
  captureStallRestarts?: number;
  captureLastStallSilenceMs?: number;
  captureLastStallAcquired?: number;
  captureLastStallRejectedTimestamps?: number;
  captureLastStallCallbackErrors?: number;
  /** Monitor capture rebuilt because the displays changed (a monitor switched off or on). */
  captureDisplayRestarts?: number;
  /** Empty, or why a silent capture was not rebuilt: no-game, not-in-front, minimized, other-monitor. */
  captureStallHeldReason?: string;
  captureClockMode: string;
  captureClockTickRequests: number;
  captureClockTickWakeups: number;
  captureClockTickCoalesced: number;
  captureClockTickCompletions: number;
  captureClockTickCompletionWaits: number;
  captureClockTickCompletionTimeouts: number;
  presentLatchWaits: number;
  presentLatchHits: number;
  presentLatchTimeouts: number;
  catchUpEvents: number;
  historicalFramesRecovered: number;
  catchUpRepeatedTicks: number;
  desktopPresentFps: number;
  publishedFreshFps: number;
  recentPublishedFreshFps: number;
  recentEncoderInputFps: number;
  recentEncoderOutputFps: number;
  recentEncoderDistinctSourceFps: number;
  encodedRepeatRatio: number;
  encodedMotionRepeatRatioPercent: number;
  recentMotionRepeatRatioPercent: number;
  motionFramesTotal: number;
  motionFramesRepeated: number;
  recentMotionFramesTotal: number;
  recentMotionFramesRepeated: number;
  stillFrameDuplicationEnabled: boolean;
  encoderDistinctSourceFrames: number;
  encoderRepeatedSourceFrames: number;
  encoderUnknownSourceFrames: number;
  recentEncoderRepeatedSourceFrames: number;
  recentEncoderUnknownSourceFrames: number;
  activeEncoder: EncoderName;
  encoderMode: string;
  gpu: string;
  microphoneDevice: string;
  display: string;
  hdrTonemapping: boolean;
  videoSourceResolution: string;
  videoOutputResolution: string;
  videoScaling: string;
  clipTargetResolution: string;
  codec: string;
  resolution: string;
  fps: number;
  bitrateMbps: number;
  hardwareAcceleration: boolean;
  droppedFrames: number;
  captureOverflowDrops: number;
  captureCoalescedDrops: number;
  frameQueueMaxDepth: number;
  sourceFramesSuperseded: number;
  captureSlotDrops: number;
  captureCallbackErrors: number;
  schedulerDroppedFrames: number;
  schedulerRepeatedFrames: number;
  encoderQueueDrops: number;
  encoderRepeatCoalesced: number;
  encoderAdmissionRejections: number;
  encoderQueuedFreshFrames: number;
  encoderQueuedRepeatFrames: number;
  nvencSurfaceDrops: number;
  nvencInputDrops: number;
  encoderBackpressureDrops: number;
  nvencInFlightFrames: number;
  recentDropWindowMs: number;
  recentDroppedFrames: number;
  recentCaptureOverflowDrops: number;
  recentCaptureSlotDrops: number;
  recentSchedulerDroppedFrames: number;
  recentEncoderBackpressureDrops: number;
  recentEncoderBackpressureOtherDrops: number;
  recentCaptureCallbackErrors: number;
  recentCaptureCoalescedDrops: number;
  recentSourceFramesSuperseded: number;
  recentCaptureSamplerRejections: number;
  recentCaptureNonMonotonicTimestamps: number;
  recentCaptureAcquireTimeouts: number;
  recentCaptureAccessLosses: number;
  recentCaptureFallbacks: number;
  recentSchedulerRepeatedFrames: number;
  recentEncoderQueueDrops: number;
  recentEncoderRepeatCoalesced: number;
  recentCatchUpEvents: number;
  recentHistoricalFramesRecovered: number;
  recentCatchUpRepeatedTicks: number;
  recentEncoderAdmissionRejections: number;
  recentNvencSurfaceDrops: number;
  recentNvencInputDrops: number;
  recentDropDominantReason: string;
  recentVisualFreshnessBottleneck: string;
  maximumCaptureGap100ns: number;
  maximumSubmitLatency100ns: number;
  averageScaleLatency100ns: number;
  maximumScaleLatency100ns: number;
  averageInputMapLatency100ns: number;
  maximumInputMapLatency100ns: number;
  averageNvencCallLatency100ns: number;
  maximumNvencCallLatency100ns: number;
  averageOutputDrainLatency100ns: number;
  maximumOutputDrainLatency100ns: number;
  recentCaptureAcquireP95_100ns: number;
  recentCaptureSourceIntervalP50_100ns: number;
  recentCaptureSourceIntervalP95_100ns: number;
  recentCaptureSourceIntervalMaximum100ns: number;
  recentPublishedPtsIntervalP50_100ns: number;
  recentPublishedPtsIntervalP95_100ns: number;
  recentPublishedPtsIntervalMaximum100ns: number;
  recentPublishedWallIntervalP50_100ns: number;
  recentPublishedWallIntervalP95_100ns: number;
  recentPublishedWallIntervalMaximum100ns: number;
  recentCapturePreparationP50_100ns: number;
  recentCapturePreparationP95_100ns: number;
  recentCaptureCursorP95_100ns: number;
  recentCaptureProcessingP50_100ns: number;
  recentCaptureProcessingP95_100ns: number;
  recentSchedulerWakeLatenessP50_100ns: number;
  recentSchedulerWakeLatenessP95_100ns: number;
  recentSchedulerWakeLatenessMaximum100ns: number;
  recentEncoderQueueResidenceP50_100ns: number;
  recentEncoderQueueResidenceP95_100ns: number;
  recentEncoderQueueResidenceMaximum100ns: number;
  recentEncoderInputIntervalP50_100ns: number;
  recentEncoderInputIntervalP95_100ns: number;
  recentEncoderInputIntervalMaximum100ns: number;
  recentEncoderOutputIntervalP50_100ns: number;
  recentEncoderOutputIntervalP95_100ns: number;
  recentEncoderOutputIntervalMaximum100ns: number;
  recentInputPreparationP50_100ns: number;
  recentInputPreparationP95_100ns: number;
  recentInputMapP50_100ns: number;
  recentInputMapP95_100ns: number;
  recentNvencCallP50_100ns: number;
  recentNvencCallP95_100ns: number;
  recentOutputEventWaitP50_100ns: number;
  recentOutputEventWaitP95_100ns: number;
  recentOutputLockP95_100ns: number;
  recentOutputCopyP95_100ns: number;
  recentOutputUnmapP95_100ns: number;
  nvencZeroCopyFrames: number;
  nvencCopyFallbackFrames: number;
  nvencConvertedFrames: number;
  captureEpoch: number;
  capturePressure: "healthy" | "elevated" | "critical";
  nvencAvailable: boolean;
  engineRunning: boolean;
  d3d11Ready: boolean;
  captureReady: boolean;
  audioReady: boolean;
  muxReady: boolean;
  bufferedVideoPackets: number;
  bufferedAudioPackets: number;
  videoReplayArchiveHealthy: boolean;
  audioReplayArchiveHealthy: boolean;
  replayArchiveDiskBytes: number;
  replayArchiveRamFallbackBytes: number;
  replayArchiveResidentBytes: number;
  replayArchiveResidentBudgetBytes: number;
  replayArchiveReadCacheBytes: number;
  replayArchiveResidentPackets: number;
  replayArchiveDiskBackedPackets: number;
  replayArchiveQueuedBytes: number;
  replayArchivePersistedPackets: number;
  replayArchiveSpillCandidateInspections: number;
  replayArchiveWriteFailures: number;
  replayArchiveQueuedPackets: number;
  replayArchiveSegments: number;
  replayArchiveMaximumWriteBytes: number;
  pcmRecoveryActive: boolean;
  capturedFrames: number;
  queuedFrames: number;
  encoderAcceptedFrames: number;
  encoderOutputPackets: number;
  audioCapturedPackets: number;
  bufferDurationSeconds: number;
  lastClipCadence: VideoCadenceAnalysis;
  degraded: boolean;
  status: string;
}

export interface ClipSettings {
  uiTheme: "graphite" | "light" | ThemeFontId | "aero" | "maid-cafe" | "goth-cafe" | "halloween" | "custom";
  customMainColor: string;
  customAccentColor: string;
  clipLengthSeconds: number;
  saveInPlace: boolean;
  /** Schedules capture/encode GPU work ahead of the game (realtime class).
   * The host turns it off for the session after an encoder hang. */
  gpuPriorityBoost: boolean;
  /** Host-managed: default browser/Discord tracks were offered once. */
  defaultAppSourcesVersion?: number;
  /** Host-managed: the save shortcut reaches games running as administrator.
   * Changed only through the admin game hotkey methods. */
  adminGameHotkey?: boolean;
  fps: import('./capture-fps').CaptureFps;
  bitrateMbps: number;
  autoBitrate: boolean;
  maxAutoBitrateMbps: number;
  nvencPreset: 1 | 2 | 3 | 4 | 5;
  resolutionPreset: "system" | "144p" | "360p" | "720p" | "1080p" | "1440p" | "4k";
  monitorMode: "primary";
  monitorId: string;
  startOnLogin: boolean;
  hotkey: string;
  clipSound: string;
  showNotification: boolean;
  notificationPosition: "top-right" | "top-left" | "bottom-right" | "bottom-left" | "top-center";
  saveFolder: string;
  importedVideoDirectories?: string[];
  importedVideoTitles?: Record<string, string>;
  audioSources: AudioSourceRule[];
}

export interface AudioSourceRule {
  id: string;
  label: string;
  kind: "microphone" | "game" | "app" | "rest" | "mix" | "system";
  processName?: string;
  processNames?: string[];
  executablePath?: string;
  captureAllSystem?: boolean;
  enabled: boolean;
  omitIfSilent: boolean;
  volume?: number;
  voiceIsolation?: boolean;
  voiceIsolationWeight?: number;
  noiseGateEnabled?: boolean;
  autoNoiseGate?: boolean;
  noiseGateThreshold?: number;
  noiseGateDebounceMs?: number;
  micDeviceId?: string;
  micDeviceMatchKey?: string;
  micDeviceName?: string;
}

export interface AudioInputDevice {
  id: string;
  name: string;
  isDefault: boolean;
  state?: "active" | "unavailable";
  matchKey?: string;
}

export type MicMonitorAction = "start" | "poll" | "stop";

/** About 40 ms of the microphone, as the mic test meters it. */
export interface MicMonitorLevel {
  /** RMS of the input before volume, 0..1 of full scale (noise gate scale). */
  input: number;
  /** Peak of what is recorded, after loudness and the limiter, 0..1. */
  peak: number;
  open: boolean;
  /** The limiter turned the voice down in this window. */
  limited: boolean;
}

export interface MicMonitorState {
  active: boolean;
  status: string;
  microphone: string;
  /** Pass back as `since` to receive only newer readings. */
  seq: number;
  levels: MicMonitorLevel[];
}

export interface ClipSoundOption {
  id: string;
  label: string;
  url?: string;
  builtIn: boolean;
}

export interface DisplayDevice {
  /** The physical monitor (`monitor:` + device path), or the output name when Windows reports none. */
  id: string;
  /** The Windows output name (`\.\DISPLAYn`); it can move between monitors. */
  legacyId?: string;
  name: string;
  isPrimary: boolean;
  width: number;
  height: number;
  x: number;
  y: number;
  hdr: boolean;
}

export interface ClipRecord {
  id: string;
  title: string;
  gameOrApp: string;
  librarySource?: "clip" | "imported";
  folderName?: string;
  importedRoot?: string;
  isGame?: boolean;
  createdAt: string;
  durationSeconds: number;
  filePath: string;
  resolution: string;
  recommendedResolution?: string;
  segmentFiles?: string[];
  segmentResolutions?: string[];
  /** Per-segment stream order; audioTracks is the union for the finished clip. */
  segmentAudioTracks?: string[][];
  fps: number;
  encoder: string;
  audioTracks: string[];
  focusedApps?: string[];
}

export interface SaveIoTimelineBucket {
  startMs: number;
  replayReadBytes: number;
  outputWriteBytes: number;
  replayReadBusyUs: number;
  outputWriteBusyUs: number;
  pacingWaitUs: number;
  replayReadCalls: number;
  outputWriteCalls: number;
  pacingWaitCalls: number;
  maximumReplayReadUs: number;
  maximumOutputWriteUs: number;
  maximumPacingWaitUs: number;
  pressureLevel: number;
  frameQueueDepth: number;
  encoderQueueDepth: number;
  nvencInFlight: number;
  droppedFramesDelta: number;
  captureGap100ns: number;
  capturePublicationAge100ns: number;
}

export interface SaveIoSlowOperation {
  operation: string;
  startMs: number;
  durationUs: number;
  bytes: number;
}

export interface SaveIoAnalysis {
  bucketMs: number;
  elapsedMs: number;
  timelineTruncated: boolean;
  omittedSlowOperations: number;
  storageSeekPenalty: string;
  ioPriority: string;
  lowIoPriorityApplied: boolean;
  preallocated: boolean;
  finalFileBytes: number;
  diskBackedSourceBytes: number;
  processReadOperationsDelta: number;
  processWriteOperationsDelta: number;
  processReadBytesDelta: number;
  processWriteBytesDelta: number;
  processOtherBytesDelta: number;
  timeline: SaveIoTimelineBucket[];
  slowOperations: SaveIoSlowOperation[];
}

export interface SaveIoAnalyzerState {
  available: boolean;
  armed: boolean;
  traceReady: boolean;
  capturedAt?: string;
}

export type ClipRepairPhase = "idle" | "checking" | "checked" | "repairing" | "done";

/** Host-owned "Fix clips" job: rewrites clips whose audio is stored far from
 * their video into an interleaved layout (lossless remux, verified first). */
/** A finished destructive trim: the clip's file now holds only the kept part. */
export interface ClipTrimResult {
  durationSeconds: number;
  bytesBefore: number;
  bytesAfter: number;
}

/** A finished audio mix: the re-encoded tracks now carry their new levels. */
export interface ClipMixResult {
  tracksChanged: number;
  bytesBefore: number;
  bytesAfter: number;
}

export interface ClipRepairStatus {
  phase: ClipRepairPhase;
  checked: number;
  total: number;
  needsRepair: number;
  needsRepairBytes: number;
  repaired: number;
  failed: number;
  currentTitle?: string;
  message?: string;
}

export interface SaveClipResult {
  ok: boolean;
  message: string;
  clip?: ClipRecord;
  saveIoAnalysis?: SaveIoAnalysis[];
  /** What the saved clip shows, judged by the engine at save (telemetry only). */
  contentCheck?: ClipContentCheck;
}

/** The engine's verdict on a saved clip; see engine ClipContentCheck.hpp. */
export interface ClipContentCheck {
  /** Every keyframe tiny: a black or flat picture. */
  blank: boolean;
  /** 10 s or more built from at most two distinct source frames. */
  frozen: boolean;
  spanSeconds: number;
  frames: number;
  keyframes: number;
  distinctSourceFrames: number;
  maxKeyframeBytes: number;
  meanFrameBytes: number;
  recordedSource: "game-window" | "monitor";
  sourceSeconds: number;
  recordedMonitorPrimary: boolean;
  foregroundOnRecordedMonitor: boolean;
}

export type UpdateStatus = "idle" | "checking" | "available" | "downloading" | "ready" | "error";

/** A Program Files copy that a per-user install superseded (ADR 0020). */
export interface OldInstallation {
  folder: string;
}

/** Save shortcut in games that run as administrator (ADR 0024). */
export interface AdminGameHotkey {
  /** The game in front running as administrator, kept a minute after it closes. */
  game: string | null;
  enabled: boolean;
  /** Set up on this PC (Windows' prompt was allowed). */
  installed: boolean;
  relay: 'off' | 'not-installed' | 'idle' | 'starting' | 'active' | 'outdated' | 'rejected' | 'failed';
  /** "Not now" was chosen this session. */
  dismissed: boolean;
}

export interface AdminGameHotkeyChange {
  /** `declined`: Windows' administrator prompt was declined. */
  outcome: 'allowed' | 'disabled' | 'removed' | 'declined' | 'failed';
  message?: string;
}

export interface OldInstallationRemoval {
  /** `declined`: Windows' administrator prompt was declined. */
  outcome: 'removed' | 'declined' | 'failed';
  message?: string;
}

export interface UpdateState {
  status: UpdateStatus;
  version?: string;
  message?: string;
  checkedAt?: string;
  /** This build cannot update itself (local or test build); `message` says why. */
  disabled?: boolean;
}

export interface ActiveProcess {
  name: string;
  pid: number;
  executablePath?: string;
}

/** A clip's audio chunks: `url` answers `start`/`duration` queries. */
export interface ClipAudioSource {
  url: string;
  chunkSeconds: number;
  duration: number;
}

/** Native clip audio that follows the video: the page says where the video
 * is and the host plays the matching audio. */
export interface ClipAudioApi {
  /** Loads the audio under `time`; true once it can play at once. */
  prepare(source: ClipAudioSource, time: number): Promise<boolean>;
  play(source: ClipAudioSource, time: number, rate: number): Promise<void>;
  /** Where the video is; the audio jumps there if it drifted. */
  sync(time: number, rate: number): Promise<void>;
  pause(): Promise<void>;
  /** Overall volume, and each track's level when the chunks hold tracks apart. */
  levels(volume: number, gains?: number[]): Promise<void>;
  /** Each track's peak since the last call, after its level. */
  peaks(): Promise<number[]>;
  /** Stops and frees the clip's audio. */
  close(): Promise<void>;
}

export interface CliptureApi {
  /** Refresh failures reject; adapters must not fabricate an offline engine
   * snapshot. A received degraded snapshot remains authoritative. */
  getDiagnostics(): Promise<EngineDiagnostics>;
  exportDiagnostics(): Promise<string | undefined>;
  getSaveIoAnalyzerState(): Promise<SaveIoAnalyzerState>;
  setSaveIoAnalyzerArmed(armed: boolean): Promise<SaveIoAnalyzerState>;
  getSettings(): Promise<ClipSettings>;
  saveSettings(settings: ClipSettings): Promise<ClipSettings>;
  saveClip(durationSeconds: number): Promise<SaveClipResult>;
  listClips(): Promise<ClipRecord[]>;
  deleteClips(ids: string[]): Promise<boolean>;
  importVideoFolders(): Promise<boolean>;
  clipUrl(filePath: string): Promise<string>;
  clipIconUrl(clip: ClipRecord, preferredLabels?: string[]): Promise<string>;
  processIconUrl(processName: string, executablePath?: string): Promise<string>;
  clipThumbnailUrl(filePath: string): Promise<string>;
  /** `audioTrackIndexes`: the clip's audio tracks (by position) the mixed
   * chunks contain; with `tracks=1` a chunk holds one stereo pair per track,
   * in that order, and may be at most `trackChunkSeconds` long.
   * `waveformUrl` serves the clip's audio as peaks (`{ seconds, peaks }`). */
  clipPlaybackUrl(filePath: string, audioTracks: string[]): Promise<{ url: string; mixed: boolean; message: string; audioChunkUrl?: string; audioChunkSeconds?: number; audioTrackIndexes?: number[]; trackChunkSeconds?: number; waveformUrl?: string; keyframeTimes?: number[] }>;
  releasePlaybackCache(): Promise<boolean>;
  /** Plays a clip's audio chunks in the window's own process, so a screen
   * share of the window carries the sound. Hosts without it leave it out and
   * the page mixes the chunks itself. */
  clipAudio?: ClipAudioApi;
  getClipRepairStatus(): Promise<ClipRepairStatus>;
  /** Reads each clip's index only; never modifies files. */
  checkClipLayouts(): Promise<ClipRepairStatus>;
  /** Repairs the clips found by the last check. */
  fixClipLayouts(): Promise<ClipRepairStatus>;
  listActiveProcesses(): Promise<ActiveProcess[]>;
  listAudioInputDevices(): Promise<AudioInputDevice[]>;
  /** The mic test: the engine plays the processed mic exactly as it is
   * recorded. `poll` returns meter readings newer than `since` and keeps it
   * playing; it stops by itself a few seconds after polls stop. */
  micMonitor(action: MicMonitorAction, since?: number): Promise<MicMonitorState>;
  listDisplayDevices(): Promise<DisplayDevice[]>;
  listClipSounds(): Promise<ClipSoundOption[]>;
  importClipSound(): Promise<ClipSoundOption | undefined>;
  revealSoundsFolder: () => Promise<void>;
  revealClip: (filePath: string) => Promise<void>;
  renameClip: (id: string, newTitle: string) => Promise<boolean>;
  /** Keeps `[startSeconds, endSeconds)` of a Clipture clip and permanently
   * deletes the rest from its file. There is no undo. */
  trimClip: (id: string, startSeconds: number, endSeconds: number) => Promise<ClipTrimResult>;
  /** Re-encodes each audio track of a Clipture clip at `gains[k]` (0 is
   * silence, 1 unchanged, at most 10, +20 dB) in its file. There is
   * no undo. */
  mixClipAudio: (id: string, gains: number[]) => Promise<ClipMixResult>;
  getUpdateState(): Promise<UpdateState>;
  checkForUpdates(): Promise<UpdateState>;
  downloadUpdate(): Promise<void>;
  installUpdate(): Promise<void>;
  /** The superseded Program Files copy, or null when there is none. */
  getOldInstallation(): Promise<OldInstallation | null>;
  /** Removes it after Windows' administrator prompt. Never throws. */
  removeOldInstallation(): Promise<OldInstallationRemoval>;
  getAdminGameHotkey(): Promise<AdminGameHotkey>;
  /** Sets the relay up behind Windows' administrator prompt (once) and turns it on. */
  allowAdminGameHotkey(): Promise<AdminGameHotkeyChange>;
  /** Turns it off without a prompt; it stays set up. */
  disableAdminGameHotkey(): Promise<AdminGameHotkeyChange>;
  /** Turns it off and removes it from the PC behind Windows' prompt. */
  removeAdminGameHotkey(): Promise<AdminGameHotkeyChange>;
  /** "Not now": no card or in-game notice for the rest of this session. */
  dismissAdminGameHotkey(): Promise<void>;
  openThemeFontDownload(theme: ThemeFontId): Promise<void>;
  onLibraryChanged: (callback: (addedClip?: ClipRecord) => void) => () => void;
  onUpdateStateChanged: (callback: (state: UpdateState) => void) => () => void;
  onPlaySound: (callback: (sound: string) => void) => () => void;
  onShowNotification: (callback: (thumbnailUrl: string, position: string, message?: string) => void) => () => void;
  hideNotification: () => void;
  selectFolder(currentPath: string): Promise<string | undefined>;
}

declare global {
  interface Window {
    clipture: CliptureApi;
  }
}
