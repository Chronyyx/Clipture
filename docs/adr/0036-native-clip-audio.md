# ADR 0036: Play clip audio from the window's own process

Date: 2026-12-01

Status: accepted.

## Context

Sharing the Clipture window in Discord (an application share with sound)
sent no clip audio; sharing the whole screen did. Discord, like other apps
that share one window's sound, records it with Windows process loopback on
the window's process and its descendants.

The window belongs to the UI process (`clipture.exe --ui-worker`, ADR 0004).
WebView2 plays media and Web Audio from its own audio service process. A
process-loopback probe of each process while a clip played:

| Target (process tree) | Clip audio |
| --- | --- |
| UI process (the window's owner) | silent |
| WebView2 audio service | -0.1 to -40 dBFS |
| WebView2 browser process | -4 to -42 dBFS |

WebView2's browser process lists the UI process as its parent, but Windows
does not count it in the UI process's tree for loopback. Moving Chromium's
audio into its browser process would not help: that process is outside the
tree too.

The window also had an empty title and no small icon (1.5.1, for a clean
caption), so share pickers showed it unnamed with a generic icon.

## Decision

The UI process plays clip audio itself:

- The page's `clip_audio_*` commands are answered in the UI process, not
  forwarded to the host. The player there fetches the same audio chunks the
  page used (16-bit WAV, 48 kHz, through the media protocol), mixes them
  (`media::clip_audio`, the former Web Audio mixer's levels and meters) and
  plays them through a shared-mode WASAPI stream (`platform::windows::
  AudioOutput`).
- The video stays the clock. The page sends play, pause, seek and its
  position on each `timeupdate`; the player jumps to the video when they drift
  more than 60 ms apart.
- Every clip with audio plays from chunks (`mixed` whenever a track is
  selected), so the video element never plays sound itself.
- Cost: the device thread waits on the device's event and commands only; a
  paused player releases the stream and sleeps. Only the chunk being heard and
  the next two stay in memory (at most about 10 MB with tracks apart).
- The host serves two audio chunks at a time. The player keeps one slot for
  the chunk needed now and prefetches only when nothing else loads, so a seek
  never waits behind stale prefetches.
- Chunks seek on the input to 2 s before their start, then trim exactly after
  the alignment filters. Across about 130 chunks of real clips with track gaps,
  both ways matched the per-track audio at 0 ms offset; seeking near the end of
  a 2-minute clip got 1.8-3.6x faster, more on longer clips.
- The window is titled "Clipture" and keeps its icon; `WTNCA_NODRAWCAPTION |
  WTNCA_NODRAWICON` keep the caption clean.

Hosts without native audio (Electron reference, web demo) keep the page's Web
Audio mixer; `CliptureApi.clipAudio` is optional.

## Consequences

- A friend's clip that is still streaming in plays from the video element
  until it has fully arrived, as before, so its sound is not carried by a
  window share until then.
- The in-process UI path (`CLIPTURE_UI_PROCESS=0`, a migration oracle) has no
  `clip_audio_*` commands, so it plays clips without sound.
