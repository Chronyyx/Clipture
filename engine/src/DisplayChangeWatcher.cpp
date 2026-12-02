#include "DisplayChangeWatcher.hpp"

#include "clipture/platform/ThreadName.hpp"

#include <algorithm>
#include <atomic>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

namespace clipture::capture::display_changes {
namespace {

std::mutex mutex;
std::vector<HANDLE> subscribers;  // guarded by mutex
std::atomic<uint64_t> changes = 0;
std::once_flag started;

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_DISPLAYCHANGE) {
        changes.fetch_add(1, std::memory_order_acq_rel);
        std::lock_guard lock(mutex);
        for (HANDLE event : subscribers) SetEvent(event);
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void run() {
    nameCurrentThread(L"display-changes");
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = L"CliptureDisplayChanges";
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        std::cerr << "[capture] Display change watcher unavailable: RegisterClassEx failed.\n";
        return;
    }
    // Top-level (broadcasts skip message-only windows), never shown, never in
    // the taskbar or Alt+Tab.
    const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, windowClass.lpszClassName, L"",
        WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!window) {
        std::cerr << "[capture] Display change watcher unavailable: CreateWindowEx failed.\n";
        return;
    }
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
}

}  // namespace

void subscribe(HANDLE event) {
    std::call_once(started, [] { std::thread(run).detach(); });
    std::lock_guard lock(mutex);
    subscribers.push_back(event);
}

void unsubscribe(HANDLE event) {
    std::lock_guard lock(mutex);
    subscribers.erase(std::remove(subscribers.begin(), subscribers.end(), event), subscribers.end());
}

uint64_t generation() {
    return changes.load(std::memory_order_acquire);
}

}  // namespace clipture::capture::display_changes
