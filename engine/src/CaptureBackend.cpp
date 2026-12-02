#include "CaptureBackend.hpp"
#include "DisplayChangeWatcher.hpp"
#include "clipture/platform/windows/MonitorIdentity.hpp"
#include "clipture/GpuTextureReadState.hpp"
#include "clipture/CapturePipelinePolicy.hpp"
#include "VramTrace.hpp"
#include "clipture/ResourceSizingPolicy.hpp"

#include "clipture/MediaClock.hpp"
#include "clipture/DesktopDuplicationHelpers.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>

namespace clipture::capture {
namespace {

std::string lowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool sourceNameForPath(const DISPLAYCONFIG_PATH_INFO& path, DISPLAYCONFIG_SOURCE_DEVICE_NAME& sourceName) {
    sourceName = {};
    sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    sourceName.header.size = sizeof(sourceName);
    sourceName.header.adapterId = path.sourceInfo.adapterId;
    sourceName.header.id = path.sourceInfo.id;
    return DisplayConfigGetDeviceInfo(&sourceName.header) == ERROR_SUCCESS;
}

bool activeDisplayPathForGdiName(const wchar_t* gdiName, DISPLAYCONFIG_PATH_INFO& matchedPath) {
    if (!gdiName || !*gdiName) return false;

    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) return false;

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(
            QDC_ONLY_ACTIVE_PATHS,
            &pathCount,
            paths.data(),
            &modeCount,
            modes.data(),
            nullptr) != ERROR_SUCCESS) {
        return false;
    }

    for (const auto& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName {};
        if (sourceNameForPath(path, sourceName) && wcscmp(gdiName, sourceName.viewGdiDeviceName) == 0) {
            matchedPath = path;
            return true;
        }
    }
    return false;
}

std::string friendlyMonitorName(const wchar_t* gdiName) {
    DISPLAYCONFIG_PATH_INFO path {};
    if (!activeDisplayPathForGdiName(gdiName, path)) return {};

    DISPLAYCONFIG_TARGET_DEVICE_NAME targetName {};
    targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    targetName.header.size = sizeof(targetName);
    targetName.header.adapterId = path.targetInfo.adapterId;
    targetName.header.id = path.targetInfo.id;
    if (DisplayConfigGetDeviceInfo(&targetName.header) != ERROR_SUCCESS) return {};

    const auto friendly = narrow(targetName.monitorFriendlyDeviceName);
    if (!friendly.empty()) return friendly;
    return narrow(targetName.monitorDevicePath);
}

bool monitorHdrEnabled(const wchar_t* gdiName) {
    DISPLAYCONFIG_PATH_INFO path {};
    if (!activeDisplayPathForGdiName(gdiName, path)) return false;

    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO colorInfo {};
    colorInfo.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
    colorInfo.header.size = sizeof(colorInfo);
    colorInfo.header.adapterId = path.targetInfo.adapterId;
    colorInfo.header.id = path.targetInfo.id;
    if (DisplayConfigGetDeviceInfo(&colorInfo.header) != ERROR_SUCCESS) return false;
    return colorInfo.advancedColorEnabled != 0;
}

void monitorRefreshRate(const wchar_t* gdiName, uint32_t& numerator, uint32_t& denominator) {
    if (!gdiName || !*gdiName) return;
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) return;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(
            QDC_ONLY_ACTIVE_PATHS,
            &pathCount,
            paths.data(),
            &modeCount,
            modes.data(),
            nullptr) != ERROR_SUCCESS) {
        return;
    }
    for (const auto& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName {};
        if (!sourceNameForPath(path, sourceName) || wcscmp(gdiName, sourceName.viewGdiDeviceName) != 0) continue;
        auto refresh = path.targetInfo.refreshRate;
        if ((refresh.Numerator == 0 || refresh.Denominator == 0) &&
            path.targetInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            path.targetInfo.modeInfoIdx < modeCount) {
            const auto& mode = modes[path.targetInfo.modeInfoIdx];
            if (mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET) {
                refresh = mode.targetMode.targetVideoSignalInfo.vSyncFreq;
            }
        }
        if (refresh.Numerator != 0 && refresh.Denominator != 0) {
            numerator = refresh.Numerator;
            denominator = refresh.Denominator;
            return;
        }
    }

    DEVMODEW mode {};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsExW(gdiName, ENUM_CURRENT_SETTINGS, &mode, 0) && mode.dmDisplayFrequency > 1) {
        numerator = mode.dmDisplayFrequency;
        denominator = 1;
    }
}

bool isPrimaryMonitor(HMONITOR monitor) {
    MONITORINFOEXW info {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return false;
    return (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
}

bool monitorIdMatches(const std::string& requestedId, const DXGI_OUTPUT_DESC& desc) {
    if (requestedId.empty() || lowerAscii(requestedId) == "primary") return isPrimaryMonitor(desc.Monitor);
    // A physical monitor, whichever \.\DISPLAYn Windows gave it this time.
    if (clipture::platform::isStableMonitorId(requestedId)) {
        return lowerAscii(requestedId) == clipture::platform::stableMonitorId(desc.DeviceName);
    }
    return lowerAscii(requestedId) == lowerAscii(narrow(desc.DeviceName));
}

std::string monitorKey(IDXGIAdapter1* adapter, const DXGI_OUTPUT_DESC& outputDesc) {
    DXGI_ADAPTER_DESC1 adapterDesc {};
    if (!adapter || FAILED(adapter->GetDesc1(&adapterDesc))) return narrow(outputDesc.DeviceName);
    std::ostringstream key;
    key << std::hex << static_cast<uint32_t>(adapterDesc.AdapterLuid.HighPart)
        << ':' << adapterDesc.AdapterLuid.LowPart << ':' << narrow(outputDesc.DeviceName);
    return key.str();
}

}  // namespace

std::string narrow(const wchar_t* value) {
    if (!value) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return {};
    std::string result(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, result.data(), needed, nullptr, nullptr);
    result.pop_back();
    return result;
}

std::string hresultHex(HRESULT value) {
    std::ostringstream message;
    message << "0x" << std::hex << std::uppercase << static_cast<uint32_t>(value);
    return message.str();
}

float monitorSdrWhiteLevel(HMONITOR monitor) {
    constexpr float fallbackWhiteLevel = 4.5f;
    MONITORINFOEXW monitorInfo {};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (!monitor || !GetMonitorInfoW(monitor, &monitorInfo)) return fallbackWhiteLevel;

    DISPLAYCONFIG_PATH_INFO path {};
    if (!activeDisplayPathForGdiName(monitorInfo.szDevice, path)) return fallbackWhiteLevel;

    DISPLAYCONFIG_SDR_WHITE_LEVEL whiteLevel {};
    whiteLevel.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
    whiteLevel.header.size = sizeof(whiteLevel);
    whiteLevel.header.adapterId = path.targetInfo.adapterId;
    whiteLevel.header.id = path.targetInfo.id;
    if (DisplayConfigGetDeviceInfo(&whiteLevel.header) != ERROR_SUCCESS ||
        whiteLevel.SDRWhiteLevel == 0) {
        return fallbackWhiteLevel;
    }
    return whiteLevel.SDRWhiteLevel / 1000.0f;
}

bool selectOutput(const std::string& requestedId, SelectedOutput& selected) {
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;

    SelectedOutput firstHardwareOutput;
    SelectedOutput primaryOutput;
    bool hasFirstHardwareOutput = false;
    bool hasPrimaryOutput = false;

    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    for (UINT adapterIndex = 0; factory->EnumAdapters1(adapterIndex, &adapter) != DXGI_ERROR_NOT_FOUND; ++adapterIndex) {
        DXGI_ADAPTER_DESC1 adapterDesc {};
        if (FAILED(adapter->GetDesc1(&adapterDesc)) || (adapterDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            adapter.Reset();
            continue;
        }

        Microsoft::WRL::ComPtr<IDXGIOutput> output;
        for (UINT outputIndex = 0; adapter->EnumOutputs(outputIndex, &output) != DXGI_ERROR_NOT_FOUND; ++outputIndex) {
            DXGI_OUTPUT_DESC desc {};
            if (FAILED(output->GetDesc(&desc))) {
                output.Reset();
                continue;
            }

            SelectedOutput candidate;
            candidate.adapter = adapter;
            candidate.output = output;
            candidate.desc = desc;
            candidate.displayName = friendlyMonitorName(desc.DeviceName);
            if (candidate.displayName.empty()) candidate.displayName = narrow(desc.DeviceName);
            candidate.monitorKey = monitorKey(adapter.Get(), desc);
            candidate.hdrEnabled = monitorHdrEnabled(desc.DeviceName);
            monitorRefreshRate(desc.DeviceName, candidate.refreshNumerator, candidate.refreshDenominator);

            if (!hasFirstHardwareOutput) {
                firstHardwareOutput = candidate;
                hasFirstHardwareOutput = true;
            }
            if (isPrimaryMonitor(desc.Monitor)) {
                primaryOutput = candidate;
                hasPrimaryOutput = true;
            }
            if (monitorIdMatches(requestedId, desc)) {
                selected = candidate;
                return true;
            }
            output.Reset();
        }
        adapter.Reset();
    }

    if (hasPrimaryOutput) {
        selected = primaryOutput;
        return true;
    }
    if (hasFirstHardwareOutput) {
        selected = firstHardwareOutput;
        return true;
    }
    return false;
}

HRESULT createD3dDeviceForOutput(
    IDXGIAdapter1* adapter,
    Microsoft::WRL::ComPtr<ID3D11Device>& device,
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>& context) {
    D3D_FEATURE_LEVEL featureLevels[] { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL selectedLevel {};
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    HRESULT hr = D3D11CreateDevice(
        adapter,
        D3D_DRIVER_TYPE_UNKNOWN,
        nullptr,
        flags,
        featureLevels,
        ARRAYSIZE(featureLevels),
        D3D11_SDK_VERSION,
        &device,
        &selectedLevel,
        &context);
    if (FAILED(hr)) {
        flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        hr = D3D11CreateDevice(
            adapter,
            D3D_DRIVER_TYPE_UNKNOWN,
            nullptr,
            flags,
            featureLevels,
            ARRAYSIZE(featureLevels),
            D3D11_SDK_VERSION,
            &device,
            &selectedLevel,
            &context);
    }
    if (FAILED(hr)) return hr;

    Microsoft::WRL::ComPtr<ID3D11Multithread> multithread;
    if (SUCCEEDED(context.As(&multithread)) && multithread) multithread->SetMultithreadProtected(TRUE);

    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    if (SUCCEEDED(device.As(&dxgiDevice)) && dxgiDevice) {
        const INT requestedGpuPriority = capturePipelinePolicy().raisedGpuPriority ? capturePipelinePolicy().gpuThreadPriority : 0;
        INT previousGpuPriority = 0;
        const HRESULT getBeforeHr = dxgiDevice->GetGPUThreadPriority(&previousGpuPriority);
        const HRESULT setHr = dxgiDevice->SetGPUThreadPriority(requestedGpuPriority);
        INT activeGpuPriority = previousGpuPriority;
        const HRESULT getAfterHr = dxgiDevice->GetGPUThreadPriority(&activeGpuPriority);
        std::cerr << "[capture] D3D11 GPU priority requested=" << requestedGpuPriority
                  << " previous=" << (SUCCEEDED(getBeforeHr) ? std::to_string(previousGpuPriority) : "unknown")
                  << " active=" << (SUCCEEDED(getAfterHr) ? std::to_string(activeGpuPriority) : "unknown")
                  << " setHr=" << hresultHex(setHr) << ".\n";
    } else {
        std::cerr << "[capture] D3D11 GPU priority unavailable: IDXGIDevice query failed.\n";
    }
    return S_OK;
}

void CaptureSharedState::resetForStart(
    FrameQueue* queue,
    CaptureTickGate* tickGate,
    const SelectedOutput& output,
    CaptureBackendPreference preference) {
    frameQueue.store(queue, std::memory_order_release);
    captureTickGate.store(tickGate, std::memory_order_release);
    if (tickGate) tickGate->reset();
    if (queue) queue->clear();
    lastFramePts100ns.store(0);
    lastFrameInterval100ns.store(0);
    maximumFrameInterval100ns.store(0);
    lastPublishedPts100ns.store(0);
    lastPublishedSteady100ns.store(0);
    stallWatch = {};  // no backend runs yet, so no tick hook either
    hdrTonemappingActive.store(false);
    running.store(false);
    acquireWaitLatency.clear();
    sourceUpdateInterval.clear();
    publishedPtsInterval.clear();
    publishedWallInterval.clear();
    framePreparationLatency.clear();
    cursorCompositeLatency.clear();
    frameProcessingLatency.clear();
    ++captureEpoch;
    setSelectedOutput(output);
    {
        std::lock_guard lock(stateMutex);
        requestedBackend = std::string(captureBackendPreferenceName(preference));
        activeBackend = "none";
        fallbackReason.clear();
        activeBackendStarted100ns = 0;
        activeBackendPresentBaseline = desktopPresents.load(std::memory_order_relaxed);
        activeBackendPublishedBaseline = publishedFrames.load(std::memory_order_relaxed);
    }
}

void CaptureSharedState::beginEpoch(bool clearQueue) {
    if (clearQueue) {
        if (auto* queue = frameQueue.load(std::memory_order_acquire)) queue->clear();
    }
    lastFramePts100ns.store(0, std::memory_order_relaxed);
    lastFrameInterval100ns.store(0, std::memory_order_relaxed);
    lastPublishedPts100ns.store(0, std::memory_order_relaxed);
    lastPublishedSteady100ns.store(0, std::memory_order_relaxed);
    acquireWaitLatency.clear();
    sourceUpdateInterval.clear();
    publishedPtsInterval.clear();
    publishedWallInterval.clear();
    framePreparationLatency.clear();
    cursorCompositeLatency.clear();
    frameProcessingLatency.clear();
    ++captureEpoch;
}

void CaptureSharedState::setStatus(std::string nextStatus) {
    std::lock_guard lock(stateMutex);
    status = std::move(nextStatus);
}

void CaptureSharedState::setFallbackReason(std::string reason) {
    std::lock_guard lock(stateMutex);
    fallbackReason = std::move(reason);
}

void CaptureSharedState::setSelectedOutput(const SelectedOutput& output) {
    const int width = output.desc.DesktopCoordinates.right - output.desc.DesktopCoordinates.left;
    const int height = output.desc.DesktopCoordinates.bottom - output.desc.DesktopCoordinates.top;
    {
        std::lock_guard lock(stateMutex);
        resolution = std::to_string(width) + "x" + std::to_string(height);
        displayName = output.displayName;
        refreshNumerator = output.refreshNumerator;
        refreshDenominator = std::max<uint32_t>(1, output.refreshDenominator);
        recordedOutputRect = output.desc.DesktopCoordinates;
    }
    activeMonitor.store(output.desc.Monitor, std::memory_order_release);
}

void CaptureSharedState::setCaptureTarget(std::string kind, std::string name) {
    std::lock_guard lock(stateMutex);
    targetKind = std::move(kind);
    targetName = std::move(name);
}

void CaptureSharedState::setActiveBackend(CaptureBackendKind kind) {
    std::lock_guard lock(stateMutex);
    activeBackend = std::string(captureBackendKindName(kind));
    activeBackendStarted100ns = monotonicNow100ns();
    activeBackendPresentBaseline = desktopPresents.load(std::memory_order_relaxed);
    activeBackendPublishedBaseline = publishedFrames.load(std::memory_order_relaxed);
}

void CaptureSharedState::wakeBackend() {
    if (backendWakeEvent) SetEvent(backendWakeEvent);
}

CaptureSharedState::CaptureSharedState() {
    // A display change wakes the backend, which rebuilds monitor capture.
    if (backendWakeEvent) display_changes::subscribe(backendWakeEvent);
}

CaptureSharedState::~CaptureSharedState() {
    if (backendWakeEvent) {
        display_changes::unsubscribe(backendWakeEvent);
        CloseHandle(backendWakeEvent);
    }
}

const char* stallHoldName(StallHold hold) {
    switch (hold) {
        case StallHold::NoGame: return "no-game";
        case StallHold::NotInFront: return "not-in-front";
        case StallHold::Minimized: return "minimized";
        case StallHold::OtherMonitor: return "other-monitor";
        case StallHold::None: break;
    }
    return "";
}

bool CaptureSharedState::selectFrameTimestamp(
    int64_t sourceTimestamp100ns,
    int64_t& outputTimestamp100ns) {
    const int64_t previousTimestamp100ns = lastFramePts100ns.load(std::memory_order_relaxed);
    if (!captureTimestampIsStrictlyNew(previousTimestamp100ns, sourceTimestamp100ns)) {
        ++nonMonotonicTimestamps;
        sourceTimestamp100ns = std::max(previousTimestamp100ns + 1, mediaNow100ns());
    }
    lastFramePts100ns.store(sourceTimestamp100ns, std::memory_order_relaxed);
    if (previousTimestamp100ns > 0) {
        const int64_t interval100ns = sourceTimestamp100ns - previousTimestamp100ns;
        lastFrameInterval100ns.store(interval100ns, std::memory_order_relaxed);
        sourceUpdateInterval.record(monotonicNow100ns(), interval100ns);
        int64_t previousMaximum = maximumFrameInterval100ns.load(std::memory_order_relaxed);
        while (interval100ns > previousMaximum &&
               !maximumFrameInterval100ns.compare_exchange_weak(previousMaximum, interval100ns)) {
        }
    }


    outputTimestamp100ns = sourceTimestamp100ns;
    return true;
}

void CaptureSharedState::publish(
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture,
    std::shared_ptr<void> textureLease,
    int64_t timestamp100ns,
    int width,
    int height,
    bool sourceHadDesktopPresent,
    bool sourceHadPointerUpdate,
    std::shared_ptr<DeferredFramePreparation> preparation,
    std::shared_ptr<GpuTextureReadState> gpuReadState) {
    auto* queue = frameQueue.load(std::memory_order_acquire);
    if (!queue || !texture || !textureLease) return;
    const int64_t publishedAtSteady100ns = monotonicNow100ns();
    const int64_t previousPublishedPts100ns = lastPublishedPts100ns.exchange(
        timestamp100ns,
        std::memory_order_relaxed);
    if (previousPublishedPts100ns > 0 && timestamp100ns > previousPublishedPts100ns) {
        publishedPtsInterval.record(
            publishedAtSteady100ns,
            timestamp100ns - previousPublishedPts100ns);
    }
    const int64_t previousPublishedSteady100ns = lastPublishedSteady100ns.exchange(
        publishedAtSteady100ns,
        std::memory_order_acq_rel);
    if (previousPublishedSteady100ns > 0) {
        publishedWallInterval.record(
            publishedAtSteady100ns,
            publishedAtSteady100ns - previousPublishedSteady100ns);
    }
    ++capturedFrames;
    ++publishedFrames;
    queue->push(CapturedFrame {
        std::move(texture),
        std::move(textureLease),
        timestamp100ns,
        width,
        height,
        publishedAtSteady100ns,
        captureEpoch.load(std::memory_order_relaxed),
        ++frameSequence,
        sourceHadDesktopPresent,
        sourceHadPointerUpdate,
        std::move(preparation),
        std::move(gpuReadState),
    });
}

CaptureRuntimeStats CaptureSharedState::snapshot() const {
    CaptureRuntimeStats result;
    result.acquiredUpdates = acquiredUpdates.load(std::memory_order_relaxed);
    result.recordingGameWindow = recordingGameWindow.load(std::memory_order_relaxed);
    result.recordedSourceSince100ns = recordedSourceSince100ns.load(std::memory_order_relaxed);
    result.desktopPresents = desktopPresents.load(std::memory_order_relaxed);
    result.pointerUpdates = pointerUpdates.load(std::memory_order_relaxed);
    result.publishedFrames = publishedFrames.load(std::memory_order_relaxed);
    result.accumulatedFrames = accumulatedFrames.load(std::memory_order_relaxed);
    result.accumulationEvents = accumulationEvents.load(std::memory_order_relaxed);
    result.samplerRejections = samplerRejections.load(std::memory_order_relaxed);
    result.nonMonotonicTimestamps = nonMonotonicTimestamps.load(std::memory_order_relaxed);
    result.acquireTimeouts = acquireTimeouts.load(std::memory_order_relaxed);
    result.acquireImmediateMisses = acquireImmediateMisses.load(std::memory_order_relaxed);
    result.acquireGraceHits = acquireGraceHits.load(std::memory_order_relaxed);
    result.acquireGraceTimeouts = acquireGraceTimeouts.load(std::memory_order_relaxed);
    result.accessLosses = accessLosses.load(std::memory_order_relaxed);
    result.recreationAttempts = recreationAttempts.load(std::memory_order_relaxed);
    result.recreationSuccesses = recreationSuccesses.load(std::memory_order_relaxed);
    result.fallbackCount = fallbackCount.load(std::memory_order_relaxed);
    result.stallRestarts = stallRestarts.load(std::memory_order_relaxed);
    result.lastStallSilenceMs = lastStallSilenceMs.load(std::memory_order_relaxed);
    result.lastStallAcquired = lastStallAcquired.load(std::memory_order_relaxed);
    result.lastStallRejectedTimestamps = lastStallRejectedTimestamps.load(std::memory_order_relaxed);
    result.lastStallCallbackErrors = lastStallCallbackErrors.load(std::memory_order_relaxed);
    result.displayRestarts = displayRestarts.load(std::memory_order_relaxed);
    result.stallHeldReason = stallHoldName(stallHeld.load(std::memory_order_relaxed));
    if (auto* tickGate = captureTickGate.load(std::memory_order_acquire)) {
        const auto tickStats = tickGate->stats();
        result.clockMode = tickStats.active
            ? (kEnableEncoderDrivenDxgiPrearm ? "encoder-prearmed-dxgi" : "encoder-driven-dxgi")
            : "capture-sampled";
        result.clockTickRequests = tickStats.requests;
        result.clockTickWakeups = tickStats.wakeups;
        result.clockTickCoalesced = tickStats.coalescedRequests;
        result.clockTickCompletions = tickStats.completions;
        result.clockTickCompletionWaits = tickStats.completionWaits;
        result.clockTickCompletionTimeouts = tickStats.completionWaitTimeouts;
    }

    int64_t startedAt100ns = 0;
    uint64_t presentBaseline = 0;
    uint64_t publishedBaseline = 0;
    {
        std::lock_guard lock(stateMutex);
        result.requestedBackend = requestedBackend;
        result.activeBackend = activeBackend;
        result.fallbackReason = fallbackReason;
        result.targetKind = targetKind;
        result.targetName = targetName;
        result.refreshNumerator = refreshNumerator;
        result.refreshDenominator = refreshDenominator;
        result.refreshHz = refreshDenominator > 0
            ? static_cast<double>(refreshNumerator) / refreshDenominator
            : 0.0;
        startedAt100ns = activeBackendStarted100ns;
        presentBaseline = activeBackendPresentBaseline;
        publishedBaseline = activeBackendPublishedBaseline;
    }
    const int64_t now100ns = monotonicNow100ns();
    const int64_t elapsed100ns = startedAt100ns > 0 ? now100ns - startedAt100ns : 0;
    if (elapsed100ns > 0) {
        result.desktopPresentFps = static_cast<double>(result.desktopPresents - presentBaseline) * 10'000'000.0 /
            static_cast<double>(elapsed100ns);
        result.publishedFreshFps = static_cast<double>(result.publishedFrames - publishedBaseline) * 10'000'000.0 /
            static_cast<double>(elapsed100ns);
    }
    result.acquireWaitLatency = acquireWaitLatency.snapshot(now100ns);
    result.sourceUpdateInterval = sourceUpdateInterval.snapshot(now100ns);
    result.publishedPtsInterval = publishedPtsInterval.snapshot(now100ns);
    result.publishedWallInterval = publishedWallInterval.snapshot(now100ns);
    result.framePreparationLatency = framePreparationLatency.snapshot(now100ns);
    result.cursorCompositeLatency = cursorCompositeLatency.snapshot(now100ns);
    result.frameProcessingLatency = frameProcessingLatency.snapshot(now100ns);
    const int64_t recentWindow100ns = std::min<int64_t>(elapsed100ns, 10'000'000LL);
    if (recentWindow100ns > 0) {
        const double rawFreshFps =
            static_cast<double>(result.frameProcessingLatency.samples) * 10'000'000.0 /
            static_cast<double>(recentWindow100ns);

        // Fast Attack, Smooth Decay
        if (smoothedFreshFps <= 0.0 || rawFreshFps >= smoothedFreshFps) {
            smoothedFreshFps = rawFreshFps;
        } else {
            const double deltaSeconds = lastSmoothedFreshTime100ns > 0
                ? static_cast<double>(now100ns - lastSmoothedFreshTime100ns) / 10'000'000.0
                : 0.05;
            const double alpha = 1.0 - std::exp(-std::clamp(deltaSeconds, 0.001, 0.5) / 0.7);
            smoothedFreshFps += alpha * (rawFreshFps - smoothedFreshFps);
        }
        lastSmoothedFreshTime100ns = now100ns;
        result.recentPublishedFreshFps = smoothedFreshFps;
    }
    return result;
}

struct CaptureTexturePool::Slot {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> hdrInputTexture;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> renderTargetView;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> hdrInputView;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> toneOutputView;
    std::atomic<bool> leased = false;
    std::shared_ptr<GpuTextureReadState> gpuReadState;
    std::chrono::steady_clock::time_point lastLeased {};
};

namespace {

// Warm the common case, then grow only when cross-thread leases overlap. Queue
// admission bounds that overlap; a hard texture cap must not turn temporary
// encoder pressure into permanent capture starvation.
std::size_t captureTextureWarmSlots() {
    return static_cast<std::size_t>(resourceSizingPolicy().captureWarmSlots);
}
// Slots grown past the warm set are freed once nothing has leased them for
// this long. Leases prefer low indices, so surplus slots go idle at the back.
constexpr std::chrono::milliseconds kCaptureTextureIdleRelease{2000};

bool createHdrInput(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& outputDesc,
    Microsoft::WRL::ComPtr<ID3D11Texture2D>& texture, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& view) {
    auto hdrDesc = outputDesc;
    hdrDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    hdrDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    hdrDesc.MiscFlags = 0;
    if (FAILED(device->CreateTexture2D(&hdrDesc, nullptr, &texture)) || !texture ||
        FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)) || !view) {
        texture.Reset();
        view.Reset();
        return false;
    }
    return true;
}

// The slot's render target doubles as the tone-mapping output.
HRESULT createSlotViews(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& desc, ID3D11Texture2D* texture,
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView>& renderTarget,
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>& toneOutput) {
    HRESULT hr = device->CreateRenderTargetView(texture, nullptr, &renderTarget);
    if (FAILED(hr) || !renderTarget) return FAILED(hr) ? hr : E_FAIL;
    if ((desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS) == 0) return S_OK;
    hr = device->CreateUnorderedAccessView(texture, nullptr, &toneOutput);
    return FAILED(hr) || !toneOutput ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
}

}  // namespace
CaptureTexturePool::CaptureTexturePool(std::shared_ptr<CaptureSharedState> shared)
    : shared_(std::move(shared)) {}

CaptureTexture CaptureTexturePool::acquire(
    ID3D11Device* device,
    UINT width,
    UINT height,
    bool needsUnorderedAccess,
    std::string& error,
    bool deferredHdr,
    bool sharePrepared,
    bool externalHdrInput) {
    if (!device || width == 0 || height == 0) return {};
    std::lock_guard lock(mutex_);
    const bool needsNewGeneration = slots_.empty() || device_.Get() != device ||
        deferredHdr_ != deferredHdr || sharePrepared_ != sharePrepared ||
        desc_.Width != width || desc_.Height != height ||
        (((desc_.BindFlags & D3D11_BIND_UNORDERED_ACCESS) != 0) != needsUnorderedAccess);
    if (needsNewGeneration) {
        slots_.clear();
        shared_->captureTextureSlots.observe(0);
        device_ = device;
        deferredHdr_ = deferredHdr;
        sharePrepared_ = sharePrepared;
        hdrInputTexture_.Reset();
        hdrInputView_.Reset();
        desc_ = {};
        desc_.Width = width;
        desc_.Height = height;
        desc_.MipLevels = 1;
        desc_.ArraySize = 1;
        desc_.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc_.SampleDesc.Count = 1;
        desc_.Usage = D3D11_USAGE_DEFAULT;
        desc_.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        if (needsUnorderedAccess) desc_.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
        if (sharePrepared) desc_.MiscFlags = D3D11_RESOURCE_MISC_SHARED;

        slots_.reserve(captureTextureWarmSlots());
        for (std::size_t index = 0; index < captureTextureWarmSlots(); ++index) {
            auto slot = std::make_shared<Slot>();
            HRESULT hr = device->CreateTexture2D(&desc_, nullptr, &slot->texture);
            if (FAILED(hr) && desc_.MiscFlags) {
                // Capability fallback keeps the established bridge path usable.
                desc_.MiscFlags = 0;
                hr = device->CreateTexture2D(&desc_, nullptr, &slot->texture);
            }
            if (FAILED(hr) || !slot->texture) {
                error = "CreateTexture2D for capture slot failed: " + hresultHex(hr);
                slots_.clear();
                return {};
            }
            hr = createSlotViews(device, desc_, slot->texture.Get(), slot->renderTargetView, slot->toneOutputView);
            if (FAILED(hr)) {
                error = "Creating capture slot views failed: " + hresultHex(hr);
                slots_.clear();
                return {};
            }
            if (desc_.MiscFlags) slot->gpuReadState = std::make_shared<GpuTextureReadState>();
            slots_.push_back(std::move(slot));
            shared_->captureTextureSlots.observe(static_cast<int>(slots_.size()));
        }

        traceVram(device, "capture-slots");
        if (needsUnorderedAccess && !deferredHdr && !externalHdrInput) {
            if (!createHdrInput(device, desc_, hdrInputTexture_, hdrInputView_)) {
                error = "Creating HDR capture staging failed.";
                slots_.clear();
                return {};
            }
            traceVram(device, "capture-hdr-staging");
        }
    }

    const auto now = std::chrono::steady_clock::now();
    bool gpuPending = false;
    for (std::size_t index = 0; index < slots_.size(); ++index) {
        const auto slot = slots_[index];
        if (slot->leased.load(std::memory_order_acquire)) continue;
        if (slot->gpuReadState && !slot->gpuReadState->reusable()) {
            gpuPending = true;
            continue;
        }
        if (deferredHdr && !slot->hdrInputTexture) {
            if (!createHdrInput(device, desc_, slot->hdrInputTexture, slot->hdrInputView)) {
                error = "Creating leased HDR input failed.";
                return {};
            }
        }
        bool expected = false;
        if (!slot->leased.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) continue;
        slot->lastLeased = now;
        releaseIdleSlots(now);
        auto lease = std::shared_ptr<void>(slot.get(), [slot](void*) {
            slot->leased.store(false, std::memory_order_release);
        });
        return { slot->texture, deferredHdr ? slot->hdrInputTexture : hdrInputTexture_, slot->renderTargetView,
            deferredHdr ? slot->hdrInputView : hdrInputView_, slot->toneOutputView, std::move(lease), slot->gpuReadState };
    }

    // GPU-only pressure must not grow a second unbounded buffering queue.
    // Skip this publication, without waiting or stalling the capture context.
    if (gpuPending) { ++shared_->ownedSlotDrops; return {}; }

    // Grow only under real cross-thread lease pressure. The encoder queue has
    // its own small live-latency budget, so this remains naturally bounded in
    // normal operation while still recovering from a temporary GPU stall.
    auto slot = std::make_shared<Slot>();
    HRESULT hr = device->CreateTexture2D(&desc_, nullptr, &slot->texture);
    if (FAILED(hr) || !slot->texture) {
        error = "Growing the capture texture pool failed: " + hresultHex(hr);
        return {};
    }
    hr = createSlotViews(device, desc_, slot->texture.Get(), slot->renderTargetView, slot->toneOutputView);
    if (FAILED(hr)) {
        error = "Growing the capture slot views failed: " + hresultHex(hr);
        return {};
    }

    slot->leased.store(true, std::memory_order_release);
    slot->lastLeased = now;
    if (deferredHdr) {
        if (!createHdrInput(device, desc_, slot->hdrInputTexture, slot->hdrInputView)) {
            error = "Growing leased HDR input pool failed.";
            return {};
        }
    }
    auto lease = std::shared_ptr<void>(slot.get(), [slot](void*) {
        slot->leased.store(false, std::memory_order_release);
    });
    if (desc_.MiscFlags) slot->gpuReadState = std::make_shared<GpuTextureReadState>();
    slots_.push_back(slot);
    shared_->captureTextureSlots.observe(static_cast<int>(slots_.size()));
    return { slot->texture, deferredHdr ? slot->hdrInputTexture : hdrInputTexture_, slot->renderTargetView,
        deferredHdr ? slot->hdrInputView : hdrInputView_, slot->toneOutputView, std::move(lease), slot->gpuReadState };
}
void CaptureTexturePool::releaseIdleSlots(std::chrono::steady_clock::time_point now) {
    while (slots_.size() > captureTextureWarmSlots()) {
        const auto& slot = slots_.back();
        if (slot->leased.load(std::memory_order_acquire)) return;
        if (slot->gpuReadState && !slot->gpuReadState->reusable()) return;
        if (now - slot->lastLeased < kCaptureTextureIdleRelease) return;
        slots_.pop_back();
        ++shared_->captureTextureSlots.idleReleases;
        shared_->captureTextureSlots.observe(static_cast<int>(slots_.size()));
    }
}

void CaptureTexturePool::reset() {
    std::lock_guard lock(mutex_);
    slots_.clear();
    shared_->captureTextureSlots.observe(0);
    device_.Reset();
    hdrInputTexture_.Reset();
    hdrInputView_.Reset();
    desc_ = {};
}
}  // namespace clipture::capture
