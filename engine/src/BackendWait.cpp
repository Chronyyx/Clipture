#include "BackendWait.hpp"

#include <d3d11_4.h>
#include <wrl/client.h>

namespace clipture::capture {
namespace {

// The message that delivers the event is what ends the wait; nothing else to do.
void CALLBACK onForegroundChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {}

}  // namespace

BackendWait::BackendWait(HANDLE wakeEvent, ID3D11Device* device) : wakeEvent_(wakeEvent) {
    Microsoft::WRL::ComPtr<ID3D11Device4> device4;
    if (device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&device4)))) {
        deviceRemovedEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (deviceRemovedEvent_ && FAILED(device4->RegisterDeviceRemovedEvent(deviceRemovedEvent_, &deviceRemovedCookie_))) {
            CloseHandle(deviceRemovedEvent_);
            deviceRemovedEvent_ = nullptr;
        }
        if (deviceRemovedEvent_) {
            device_ = device;
            device_->AddRef();
        }
    }
    // Rare (one per window switch), unlike location or z-order events.
    foregroundHook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
        onForegroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
}

BackendWait::~BackendWait() {
    if (foregroundHook_) UnhookWinEvent(foregroundHook_);
    if (deviceRemovedEvent_) {
        Microsoft::WRL::ComPtr<ID3D11Device4> device4;
        if (SUCCEEDED(device_->QueryInterface(IID_PPV_ARGS(&device4)))) {
            device4->UnregisterDeviceRemoved(deviceRemovedCookie_);
        }
        device_->Release();
        CloseHandle(deviceRemovedEvent_);
    }
}

void BackendWait::poll(std::chrono::milliseconds timeout) {
    const HANDLE handles[] = {wakeEvent_, deviceRemovedEvent_};
    WaitForMultipleObjects(deviceRemovedEvent_ ? 2 : 1, handles, FALSE, static_cast<DWORD>(timeout.count()));
}

void BackendWait::wait(std::optional<std::chrono::milliseconds> timeout) {
    const HANDLE handles[] = {wakeEvent_, deviceRemovedEvent_};
    const DWORD count = deviceRemovedEvent_ ? 2 : 1;
    const DWORD milliseconds = timeout ? static_cast<DWORD>(timeout->count()) : INFINITE;
    // MWMO_INPUTAVAILABLE: an event queued before the wait began still ends it.
    const DWORD woke = MsgWaitForMultipleObjectsEx(count, handles, milliseconds, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    // Pump only when a message is what ended the wait: an empty peek is a
    // kernel call on every 25 ms pass while the game is in front.
    if (woke != WAIT_OBJECT_0 + count) return;
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
}

}  // namespace clipture::capture
