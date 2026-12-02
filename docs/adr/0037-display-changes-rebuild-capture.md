# ADR 0037: Rebuild monitor capture on display changes

Date: 2026-12-01

Status: accepted.

## Context

1.9.8 added a stall watch: monitor capture that publishes no new picture for
3 s with a known game in front of the recorded monitor is rebuilt. On
2026-12-01 it was blind for five hours on the developer's PC (1.9.9, Roblox):

| Time | Telemetry |
| --- | --- |
| 1:27:16 PM | the whole recorder stalled 1.27 s (capture, scheduler and encoder at once); Clipture's VRAM rose 264 to 543 MB |
| 1:28 to 6:32 PM | 0 frames acquired; Roblox in front 58-60 s of every minute; `capture_stale` every minute |
| 6:32:53 PM | `capture_restarted`: silent 5 h 5 min, 0 acquired, 0 rejected |
| 6:33 PM on | about 4,200 frames acquired a minute again |

The developer had switched the monitors off (power button) at about 1:27 PM and
on again at about 6:30 PM. A monitor switched off this way usually leaves the
desktop: a display topology change, which explains the stall and the VRAM
reallocation, and after which WGC capture of that monitor delivers nothing.
Windows' Kernel-Power 566 events record only Windows' own display-off and
cannot show it.

The watch did not fire because its game-in-front check compared the game
window's `HMONITOR` with the recorded output's. A display change can give the
same monitor a new handle, so the game counted as on another monitor until the
monitors came back. That is an inference: nothing recorded the handles.

Rebuilding while every monitor is off also had a hazard: `selectOutput` fails
with no display, the rebuild started on the vanished output, WGC failed, the
DXGI fallback failed, and capture stopped for good.

## Decision

- `DisplayChangeWatcher`: one hidden top-level window on its own thread (it
  sleeps in `GetMessage`) receives `WM_DISPLAYCHANGE`, which is broadcast to
  top-level windows only. Each change sets every capture backend's wake event.
  WGC monitor capture rebuilds 0.75 s after the last change of a burst, so a
  monitor switched back on records again within a second, not when a stall is
  next noticed. Window capture is left alone.
- A rebuild with no display waits for the next display change (or stop)
  instead of starting on an output that is gone.
- The stall watch checks the game window against the recorded monitor's
  desktop area (`IntersectRect`), not its handle. Detection reports the known
  game in front on any monitor.
- A source that just started has 3 s before silence counts: right after a
  rebuild, nothing has been published yet, which otherwise read as a long
  silence and fired a second rebuild.
- Telemetry: `capture_display_rebuilt` per display rebuild, and
  `capture_rebuild_held` when capture is silent past the delay with a game in
  front by GPU priority's view but the watch held off, with the reason. The
  next blind spot names itself.

## Verification

Stress window as `cs2.exe` (`frame-stability` skill), `WM_DISPLAYCHANGE`
posted to the test engine's own watcher window only:

| Trial | Result |
| --- | --- |
| display change, monitor and hybrid | one display rebuild, no stall rebuild, no freeze in the clip |
| reject / silent fault | rebuilt after 3.0 s, a 3.1 s freeze, as in 1.9.8 |
| no fault | no rebuild |

## Consequences

- Any display change rebuilds monitor capture once: a resolution change or a
  second monitor plugged in costs a moment of repeated frames.
- While the chosen monitor is off and another is on, the rebuild records the
  other one (`selectOutput` falls back to the primary); the next display change
  returns to the chosen one.
