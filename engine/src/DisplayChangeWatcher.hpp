#pragma once

#include <Windows.h>

#include <cstdint>

namespace clipture::capture {

// Windows' display changes (a monitor switched off or on, plugged in or out, a
// resolution or layout change) for the capture backends. A monitor switched
// off is often removed from the desktop altogether, and monitor capture of it
// then goes silent until it is rebuilt (ADR 0037).
//
// One hidden window on its own thread receives WM_DISPLAYCHANGE (broadcast to
// top-level windows only, never message-only ones); the thread sleeps in
// GetMessage otherwise. Each change adds one to `generation()` and sets every
// subscribed event.
namespace display_changes {

// Starts the watcher on first use. `event` is set on each change until
// unsubscribed; the caller keeps it open until then.
void subscribe(HANDLE event);
void unsubscribe(HANDLE event);
// Changes seen since the engine started.
uint64_t generation();

}  // namespace display_changes

}  // namespace clipture::capture
