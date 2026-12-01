#pragma once

#include <Windows.h>
#include <d3d11.h>

#include <chrono>
#include <optional>

namespace clipture::capture {

// The capture backend thread's only wait. It returns when the backend is woken
// (CaptureSharedState::wakeBackend), when the capture device is removed, when
// another window comes to the front, or after the timeout if one is given.
// Foreground changes arrive as window events, which need this thread to pump
// messages, so the wait does.
class BackendWait {
public:
    BackendWait(HANDLE wakeEvent, ID3D11Device* device);
    ~BackendWait();
    BackendWait(const BackendWait&) = delete;
    BackendWait& operator=(const BackendWait&) = delete;

    // False on systems that cannot signal device removal: the caller then
    // has to look at the device on a timer.
    bool signalsDeviceRemoval() const { return deviceRemovedEvent_ != nullptr; }
    bool deviceRemovalSignaled() const {
        return deviceRemovedEvent_ && WaitForSingleObject(deviceRemovedEvent_, 0) == WAIT_OBJECT_0;
    }
    void wait(std::optional<std::chrono::milliseconds> timeout);
    // A short wait between polls: window events are not needed then (the
    // next poll sees any change) and stay queued for the next wait().
    // Cheaper than wait(), which goes through the window manager.
    void poll(std::chrono::milliseconds timeout);

private:
    HANDLE wakeEvent_ = nullptr;
    HANDLE deviceRemovedEvent_ = nullptr;
    DWORD deviceRemovedCookie_ = 0;
    ID3D11Device* device_ = nullptr;
    HWINEVENTHOOK foregroundHook_ = nullptr;
};

}  // namespace clipture::capture
