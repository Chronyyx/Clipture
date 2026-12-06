# ADR 0038: Mic volume as loudness, and the mic test in the engine

Date: 2026-12-06

Status: accepted.

## Context

Mic volume was a flat multiply after voice isolation and the noise gate,
followed by a hard clamp to S16. At the developer's volume of 2.0 (+6 dB),
shouting crossed full scale: in the 2026-12-05 Fortnite clips 0.3-0.5% of mic
samples sat at full scale, some 20 ms windows averaged above 0 dBFS, and AAC
decoded the flat tops with overshoot to 1.44. It sounded like the mic cut out.

A plain limiter after the boost removes the distortion but not the problem:
+6 dB leaves a shout about 6 dB above speech, so screams sound squashed and
quiet.

The settings page could not show any of this. Its mic test was a separate
pipeline in the WebView (`getUserMedia`, Web Audio gain, RNNoise WASM): float
gain never clips, and its meter read the input before volume. It also made
WebView2 ask for microphone permission on `tauri.localhost`.

## Decision

- `MicLoudness` applies the volume. At or below 1.0 it is still a plain gain.
  Above it, the full boost applies to speech up to -34 dBFS (smoothed RMS) and
  fades out by -10 dBFS, so a shout keeps its own level and stays far louder
  than boosted speech. The curve is monotonic for every volume up to 4.0.
- `IsolationLoudBypass` fades voice isolation out while the voice is loud.
  RNNoise does not treat screaming as speech: on a raw 10 s capture of the
  developer screaming (input peak 0.70, never clipping), it cut 139 of 271
  loud frames (51%) by more than 10 dB, some by 60-80 dB, with VAD at
  0.03-0.3. The configured weight applies below -30 dBFS (smoothed frame RMS),
  none from -20 dBFS up. Bypass is immediate, and the return follows a 200 ms
  release ramp. On the same capture: no loud frame cut, and background noise
  is still reduced by 25.3 dB (26.0 dB without the bypass).
- `MicLimiter` follows it: transparent below -1 dBFS, instant gain reduction
  above it, 150 ms release. The hard S16 clamp stays as the last step but no
  longer clips.
- The mic test runs in the engine. `MicMonitor` plays the processed mic, the
  samples that are recorded, to the default output device. It also keeps meter
  readings (input RMS on the gate's scale, recorded peak, gate open, limiter
  active). Engine commands are `startMicMonitor`, `getMicMonitorLevels` and
  `stopMicMonitor`. The host API is `micMonitor(action, since)`.
- The page holds a 3 s lease that each poll renews. Closing the window destroys
  the WebView without a stop request, so the engine stops the test by itself.
- The WebView no longer opens the microphone, and `simple-rnnoise-wasm` is
  removed.

## Consequences

- At volumes above 1.0, clips have loud speech and unclipped shouts. Existing
  clips keep their clipping.
- The test uses saved settings, which the page writes on every change, so
  slider moves are heard live. It needs the microphone track on and the engine
  running.
- The monitor's output plays on the default output device. If that device's
  audio is captured as its own track during a test, the test is recorded too.
