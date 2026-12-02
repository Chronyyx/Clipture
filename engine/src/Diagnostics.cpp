#include "clipture/Diagnostics.hpp"
#include "clipture/platform/windows/MonitorIdentity.hpp"

#include <Windows.h>
#include <dxgi1_6.h>
#include <propkeydef.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <vector>

namespace clipture {
namespace {

std::string narrow(const wchar_t* value) {
    if (!value) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return {};
    std::string result(static_cast<std::size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, result.data(), needed, nullptr, nullptr);
    return result;
}

std::wstring widen(const std::string& value) {
    if (value.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
    if (needed <= 1) return {};
    std::wstring result(static_cast<std::size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, result.data(), needed);
    return result;
}

std::string jsonEscape(const std::string& value) {
    std::ostringstream out;
    for (const char ch : value) {
        switch (ch) {
            case '\\': out << "\\\\"; break;
            case '"': out << "\\\""; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default: out << ch; break;
        }
    }
    return out.str();
}

struct GpuProbe {
    bool hasNvidia = false;
    std::string adapterName = "No DXGI adapter found";
};

GpuProbe probeGpu() {
    GpuProbe result;
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        result.adapterName = "DXGI factory unavailable";
        return result;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    for (UINT index = 0; factory->EnumAdapters1(index, &adapter) != DXGI_ERROR_NOT_FOUND; ++index) {
        DXGI_ADAPTER_DESC1 desc {};
        if (FAILED(adapter->GetDesc1(&desc))) continue;
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;

        const auto name = narrow(desc.Description);
        if (result.adapterName == "No DXGI adapter found") {
            result.adapterName = name;
        }
        if (desc.VendorId == 0x10DE) {
            result.hasNvidia = true;
            result.adapterName = name;
            return result;
        }
        adapter.Reset();
    }
    return result;
}

bool nvencApiAvailable() {
    HMODULE module = LoadLibraryW(L"nvEncodeAPI64.dll");
    if (!module) {
        module = LoadLibraryW(L"nvEncodeAPI.dll");
    }
    if (!module) return false;
    const auto createInstance = GetProcAddress(module, "NvEncodeAPICreateInstance");
    FreeLibrary(module);
    return createInstance != nullptr;
}

struct ComApartment {
    bool initialized = false;
    bool usable = false;

    ComApartment() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        initialized = SUCCEEDED(hr);
        usable = initialized || hr == RPC_E_CHANGED_MODE;
    }

    ~ComApartment() {
        if (initialized) CoUninitialize();
    }

    bool available() const {
        return usable;
    }
};

std::string propertyStoreName(IPropertyStore* properties) {
    if (!properties) return "Unknown";
    PROPVARIANT value;
    PropVariantInit(&value);
    const HRESULT hr = properties->GetValue(PKEY_Device_FriendlyName, &value);
    std::string name = "Unknown";
    if (SUCCEEDED(hr) && value.vt == VT_LPWSTR && value.pwszVal) {
        name = narrow(value.pwszVal);
    }
    PropVariantClear(&value);
    return name;
}

std::string propertyStoreString(IPropertyStore* properties, const PROPERTYKEY& key) {
    if (!properties) return {};
    PROPVARIANT value;
    PropVariantInit(&value);
    const HRESULT hr = properties->GetValue(key, &value);
    std::string result;
    if (SUCCEEDED(hr) && value.vt == VT_LPWSTR && value.pwszVal) {
        result = narrow(value.pwszVal);
    }
    PropVariantClear(&value);
    return result;
}

std::string deviceFriendlyName(IMMDevice* device) {
    if (!device) return "Unknown";
    Microsoft::WRL::ComPtr<IPropertyStore> properties;
    const HRESULT hr = device->OpenPropertyStore(STGM_READ, &properties);
    if (FAILED(hr) || !properties) return "Unknown";
    return propertyStoreName(properties.Get());
}

std::string deviceId(IMMDevice* device);

std::string deviceMatchKey(IMMDevice* device) {
    if (!device) return {};
    Microsoft::WRL::ComPtr<IPropertyStore> properties;
    const HRESULT hr = device->OpenPropertyStore(STGM_READ, &properties);
    if (SUCCEEDED(hr) && properties) {
        const auto instanceId = propertyStoreString(properties.Get(), PKEY_Device_InstanceId);
        if (!instanceId.empty()) return instanceId;
    }
    return deviceId(device);
}

std::string deviceId(IMMDevice* device) {
    if (!device) return {};
    LPWSTR id = nullptr;
    const HRESULT hr = device->GetId(&id);
    if (FAILED(hr) || !id) return {};
    const std::string result = narrow(id);
    CoTaskMemFree(id);
    return result;
}

Microsoft::WRL::ComPtr<IMMDevice> defaultEndpoint(EDataFlow dataFlow) {
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) return nullptr;

    Microsoft::WRL::ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(dataFlow, eConsole, &device);
    if (FAILED(hr)) return nullptr;
    return device;
}

std::string defaultEndpointName(EDataFlow dataFlow) {
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool coInitialized = SUCCEEDED(coHr);
    if (FAILED(coHr) && coHr != RPC_E_CHANGED_MODE) {
        return "Unavailable";
    }

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) {
        if (coInitialized) CoUninitialize();
        return "Unavailable";
    }

    Microsoft::WRL::ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(dataFlow, eConsole, &device);
    if (FAILED(hr) || !device) {
        if (coInitialized) CoUninitialize();
        return "No default device";
    }

    Microsoft::WRL::ComPtr<IPropertyStore> properties;
    hr = device->OpenPropertyStore(STGM_READ, &properties);
    if (FAILED(hr) || !properties) {
        if (coInitialized) CoUninitialize();
        return "Unknown";
    }

    PROPVARIANT value;
    PropVariantInit(&value);
    hr = properties->GetValue(PKEY_Device_FriendlyName, &value);
    std::string name = "Unknown";
    if (SUCCEEDED(hr) && value.vt == VT_LPWSTR && value.pwszVal) {
        name = narrow(value.pwszVal);
    }
    PropVariantClear(&value);
    if (coInitialized) CoUninitialize();
    return name;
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
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS) return false;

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

}  // namespace

std::string encoderName(EncoderName encoder) {
    switch (encoder) {
        case EncoderName::Nvenc: return "NVENC";
        case EncoderName::MediaFoundationHardware: return "Media Foundation Hardware";
        case EncoderName::Software: return "Software";
        case EncoderName::Unavailable: return "Unavailable";
    }
    return "Unavailable";
}

Diagnostics collectDiagnostics() {
    Diagnostics diagnostics;
    const auto gpu = probeGpu();
    const bool nvenc = gpu.hasNvidia && nvencApiAvailable();

    diagnostics.gpu = gpu.adapterName;
    diagnostics.microphoneDevice = defaultEndpointName(eCapture);
    diagnostics.nvencAvailable = nvenc;
    diagnostics.activeEncoder = nvenc ? EncoderName::Nvenc : EncoderName::Unavailable;
    diagnostics.encoderMode = nvenc ? "NVENC P3 (buffered sync preferred; async compatibility fallback)" : "Unavailable";
    diagnostics.hardwareAcceleration = nvenc;
    diagnostics.degraded = !nvenc;
    diagnostics.status = nvenc
        ? "Direct NVENC is available. Capture engine is ready for the NVENC-first path."
        : "Direct NVENC is unavailable. Install NVIDIA drivers with NVENC support or run on supported NVIDIA hardware.";

    return diagnostics;
}

std::string microphoneDeviceName(const std::string& deviceIdValue) {
    ComApartment com;
    if (!com.available()) return "Unavailable";

    if (deviceIdValue.empty()) {
        auto device = defaultEndpoint(eCapture);
        if (!device) return "No default device";
        return deviceFriendlyName(device.Get());
    }

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) return "Unavailable";

    Microsoft::WRL::ComPtr<IMMDevice> device;
    const auto wideId = widen(deviceIdValue);
    hr = enumerator->GetDevice(wideId.c_str(), &device);
    if (FAILED(hr) || !device) return "Selected device unavailable";
    return deviceFriendlyName(device.Get());
}

std::string audioEndpointMatchKey(const std::string& deviceIdValue) {
    ComApartment com;
    if (!com.available() || deviceIdValue.empty()) return {};

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) return {};

    Microsoft::WRL::ComPtr<IMMDevice> device;
    const auto wideId = widen(deviceIdValue);
    hr = enumerator->GetDevice(wideId.c_str(), &device);
    if (FAILED(hr) || !device) return {};
    return deviceMatchKey(device.Get());
}

std::string audioInputDevicesJson() {
    ComApartment com;
    if (!com.available()) return "[]";

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) return "[]";

    auto defaultDevice = defaultEndpoint(eCapture);
    const auto defaultId = deviceId(defaultDevice.Get());

    Microsoft::WRL::ComPtr<IMMDeviceCollection> collection;
    hr = enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr) || !collection) return "[]";

    UINT count = 0;
    collection->GetCount(&count);

    std::ostringstream out;
    out << "[";
    bool wroteDevice = false;
    for (UINT index = 0; index < count; ++index) {
        Microsoft::WRL::ComPtr<IMMDevice> device;
        if (FAILED(collection->Item(index, &device)) || !device) continue;
        const auto id = deviceId(device.Get());
        const auto name = deviceFriendlyName(device.Get());
        const auto matchKey = deviceMatchKey(device.Get());
        if (wroteDevice) out << ",";
        out << "{"
            << "\"id\":\"" << jsonEscape(id) << "\","
            << "\"name\":\"" << jsonEscape(name) << "\","
            << "\"isDefault\":" << (!id.empty() && id == defaultId ? "true" : "false") << ","
            << "\"state\":\"active\","
            << "\"matchKey\":\"" << jsonEscape(matchKey) << "\""
            << "}";
        wroteDevice = true;
    }
    out << "]";
    return out.str();
}

std::string displayDevicesJson() {
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return "[]";

    std::ostringstream out;
    out << "[";
    bool wroteDisplay = false;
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

            MONITORINFOEXW monitorInfo {};
            monitorInfo.cbSize = sizeof(monitorInfo);
            GetMonitorInfoW(desc.Monitor, &monitorInfo);

            const int width = desc.DesktopCoordinates.right - desc.DesktopCoordinates.left;
            const int height = desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top;
            // The saved choice names the physical monitor; the GDI name
            // (\.\DISPLAYn) can move to another screen and is only kept
            // so settings saved with it can be carried over once.
            const auto legacyId = narrow(desc.DeviceName);
            auto id = clipture::platform::stableMonitorId(desc.DeviceName);
            if (id.empty()) id = legacyId;
            auto name = friendlyMonitorName(desc.DeviceName);
            if (name.empty()) name = legacyId.empty() ? "Display" : legacyId;

            if (wroteDisplay) out << ",";
            out << "{"
                << "\"id\":\"" << jsonEscape(id) << "\","
                << "\"legacyId\":\"" << jsonEscape(legacyId) << "\","
                << "\"name\":\"" << jsonEscape(name) << "\","
                << "\"isPrimary\":" << ((monitorInfo.dwFlags & MONITORINFOF_PRIMARY) ? "true" : "false") << ","
                << "\"width\":" << width << ","
                << "\"height\":" << height << ","
                << "\"x\":" << desc.DesktopCoordinates.left << ","
                << "\"y\":" << desc.DesktopCoordinates.top << ","
                << "\"hdr\":" << (monitorHdrEnabled(desc.DeviceName) ? "true" : "false")
                << "}";
            wroteDisplay = true;
            output.Reset();
        }
        adapter.Reset();
    }

    out << "]";
    return out.str();
}

std::pair<int, int> maxDisplayDimensions() {
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return { 0, 0 };

    int maxWidth = 0;
    int maxHeight = 0;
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
            if (SUCCEEDED(output->GetDesc(&desc))) {
                const int width = desc.DesktopCoordinates.right - desc.DesktopCoordinates.left;
                const int height = desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top;
                maxWidth = std::max(maxWidth, width);
                maxHeight = std::max(maxHeight, height);
            }
            output.Reset();
        }
        adapter.Reset();
    }

    return { maxWidth, maxHeight };
}


void writeVideoCadenceJson(std::ostringstream& out, const VideoCadenceAnalysis& cadence) {
    out << "{"
        << "\"available\":" << (cadence.available ? "true" : "false") << ","
        << "\"targetFps\":" << cadence.targetFps << ","
        << "\"span100ns\":" << cadence.span100ns << ","
        << "\"targetFrameDuration100ns\":" << cadence.targetFrameDuration100ns << ","
        << "\"maximumSampleGap100ns\":" << cadence.maximumSampleGap100ns << ","
        << "\"expectedOutputTicks\":" << cadence.expectedOutputTicks << ","
        << "\"sampleCount\":" << cadence.sampleCount << ","
        << "\"distinctSourceFrames\":" << cadence.distinctSourceFrames << ","
        << "\"repeatedSourceFrames\":" << cadence.repeatedSourceFrames << ","
        << "\"unknownSourceFrames\":" << cadence.unknownSourceFrames << ","
        << "\"desktopPresentSourceFrames\":" << cadence.desktopPresentSourceFrames << ","
        << "\"pointerOnlySourceFrames\":" << cadence.pointerOnlySourceFrames << ","
        << "\"unknownUpdateKindSourceFrames\":" << cadence.unknownUpdateKindSourceFrames << ","
        << "\"longestHeldRunSamples\":" << cadence.longestHeldRunSamples << ","
        << "\"gapEvents\":" << cadence.gapEvents << ","
        << "\"missingFrameSlots\":" << cadence.missingFrameSlots << ","
        << "\"underTargetSeconds\":" << cadence.underTargetSeconds << ","
        << "\"underTargetDesktopPresentSeconds\":" << cadence.underTargetDesktopPresentSeconds << ","
        << "\"distinctSourceFps\":" << cadence.distinctSourceFps << ","
        << "\"desktopPresentSourceFps\":" << cadence.desktopPresentSourceFps << ","
        << "\"repeatRatio\":" << cadence.repeatRatio << ","
        << "\"worstSecondDistinctSourceFps\":" << cadence.worstSecondDistinctSourceFps << ","
        << "\"worstSecondDesktopPresentSourceFps\":" << cadence.worstSecondDesktopPresentSourceFps << ","
        << "\"buckets\":[";
    for (std::size_t index = 0; index < cadence.buckets.size(); ++index) {
        if (index > 0) out << ",";
        const auto& bucket = cadence.buckets[index];
        out << "{"
            << "\"secondIndex\":" << bucket.secondIndex << ","
            << "\"duration100ns\":" << bucket.duration100ns << ","
            << "\"sampleCount\":" << bucket.sampleCount << ","
            << "\"distinctSourceFrames\":" << bucket.distinctSourceFrames << ","
            << "\"repeatedSourceFrames\":" << bucket.repeatedSourceFrames << ","
            << "\"unknownSourceFrames\":" << bucket.unknownSourceFrames << ","
            << "\"desktopPresentSourceFrames\":" << bucket.desktopPresentSourceFrames << ","
            << "\"pointerOnlySourceFrames\":" << bucket.pointerOnlySourceFrames << ","
            << "\"unknownUpdateKindSourceFrames\":" << bucket.unknownUpdateKindSourceFrames << ","
            << "\"maximumSampleGap100ns\":" << bucket.maximumSampleGap100ns << ","
            << "\"distinctSourceFps\":" << bucket.distinctSourceFps() << ","
            << "\"desktopPresentSourceFps\":" << bucket.desktopPresentSourceFps()
            << "}";
    }
    out << "]}";
}

std::string toJson(const Diagnostics& diagnostics) {
    std::ostringstream out;
    out << "{"
        << "\"captureApi\":\"" << jsonEscape(diagnostics.captureApi) << "\","
        << "\"requestedCaptureBackend\":\"" << jsonEscape(diagnostics.requestedCaptureBackend) << "\","
        << "\"activeCaptureBackend\":\"" << jsonEscape(diagnostics.activeCaptureBackend) << "\","
        << "\"captureFallbackReason\":\"" << jsonEscape(diagnostics.captureFallbackReason) << "\","
        << "\"captureTargetKind\":\"" << jsonEscape(diagnostics.captureTargetKind) << "\","
        << "\"captureTargetName\":\"" << jsonEscape(diagnostics.captureTargetName) << "\","
        << "\"displayRefreshNumerator\":" << diagnostics.displayRefreshNumerator << ","
        << "\"displayRefreshDenominator\":" << diagnostics.displayRefreshDenominator << ","
        << "\"displayRefreshHz\":" << diagnostics.displayRefreshHz << ","
        << "\"captureAcquiredUpdates\":" << diagnostics.captureAcquiredUpdates << ","
        << "\"captureDesktopPresents\":" << diagnostics.captureDesktopPresents << ","
        << "\"capturePointerUpdates\":" << diagnostics.capturePointerUpdates << ","
        << "\"capturePublishedFrames\":" << diagnostics.capturePublishedFrames << ","
        << "\"captureAccumulatedFrames\":" << diagnostics.captureAccumulatedFrames << ","
        << "\"captureAccumulationEvents\":" << diagnostics.captureAccumulationEvents << ","
        << "\"captureSamplerRejections\":" << diagnostics.captureSamplerRejections << ","
        << "\"captureNonMonotonicTimestamps\":" << diagnostics.captureNonMonotonicTimestamps << ","
        << "\"captureAcquireTimeouts\":" << diagnostics.captureAcquireTimeouts << ","
        << "\"captureAcquireImmediateMisses\":" << diagnostics.captureAcquireImmediateMisses << ","
        << "\"captureAcquireGraceHits\":" << diagnostics.captureAcquireGraceHits << ","
        << "\"captureAcquireGraceTimeouts\":" << diagnostics.captureAcquireGraceTimeouts << ","
        << "\"captureAccessLosses\":" << diagnostics.captureAccessLosses << ","
        << "\"captureRecreationAttempts\":" << diagnostics.captureRecreationAttempts << ","
        << "\"captureRecreationSuccesses\":" << diagnostics.captureRecreationSuccesses << ","
        << "\"captureFallbacks\":" << diagnostics.captureFallbacks << ","
        << "\"captureStallRestarts\":" << diagnostics.captureStallRestarts << ","
        << "\"captureLastStallSilenceMs\":" << diagnostics.captureLastStallSilenceMs << ","
        << "\"captureLastStallAcquired\":" << diagnostics.captureLastStallAcquired << ","
        << "\"captureLastStallRejectedTimestamps\":" << diagnostics.captureLastStallRejectedTimestamps << ","
        << "\"captureLastStallCallbackErrors\":" << diagnostics.captureLastStallCallbackErrors << ","
        << "\"captureDisplayRestarts\":" << diagnostics.captureDisplayRestarts << ","
        << "\"captureStallHeldReason\":\"" << jsonEscape(diagnostics.captureStallHeldReason) << "\","
        << "\"captureClockMode\":\"" << jsonEscape(diagnostics.captureClockMode) << "\","
        << "\"captureClockTickRequests\":" << diagnostics.captureClockTickRequests << ","
        << "\"captureClockTickWakeups\":" << diagnostics.captureClockTickWakeups << ","
        << "\"captureClockTickCoalesced\":" << diagnostics.captureClockTickCoalesced << ","
        << "\"captureClockTickCompletions\":" << diagnostics.captureClockTickCompletions << ","
        << "\"captureClockTickCompletionWaits\":" << diagnostics.captureClockTickCompletionWaits << ","
        << "\"captureClockTickCompletionTimeouts\":" << diagnostics.captureClockTickCompletionTimeouts << ","
        << "\"desktopPresentFps\":" << diagnostics.desktopPresentFps << ","
        << "\"presentLatchWaits\":" << diagnostics.presentLatchWaits << ","
        << "\"presentLatchHits\":" << diagnostics.presentLatchHits << ","
        << "\"presentLatchTimeouts\":" << diagnostics.presentLatchTimeouts << ","
        << "\"catchUpEvents\":" << diagnostics.catchUpEvents << ","
        << "\"historicalFramesRecovered\":" << diagnostics.historicalFramesRecovered << ","
        << "\"catchUpRepeatedTicks\":" << diagnostics.catchUpRepeatedTicks << ","
        << "\"publishedFreshFps\":" << diagnostics.publishedFreshFps << ","
        << "\"recentPublishedFreshFps\":" << diagnostics.recentPublishedFreshFps << ","
        << "\"recentEncoderInputFps\":" << diagnostics.recentEncoderInputFps << ","
        << "\"recentEncoderOutputFps\":" << diagnostics.recentEncoderOutputFps << ","
        << "\"recentEncoderDistinctSourceFps\":" << diagnostics.recentEncoderDistinctSourceFps << ","
        << "\"encodedRepeatRatio\":" << diagnostics.encodedRepeatRatio << ","
        << "\"encodedMotionRepeatRatioPercent\":" << diagnostics.encodedMotionRepeatRatioPercent << ","
        << "\"recentMotionRepeatRatioPercent\":" << diagnostics.recentMotionRepeatRatioPercent << ","
        << "\"motionFramesTotal\":" << diagnostics.motionFramesTotal << ","
        << "\"motionFramesRepeated\":" << diagnostics.motionFramesRepeated << ","
        << "\"recentMotionFramesTotal\":" << diagnostics.recentMotionFramesTotal << ","
        << "\"recentMotionFramesRepeated\":" << diagnostics.recentMotionFramesRepeated << ","
        << "\"stillFrameDuplicationEnabled\":" << (diagnostics.stillFrameDuplicationEnabled ? "true" : "false") << ","
        << "\"encoderDistinctSourceFrames\":" << diagnostics.encoderDistinctSourceFrames << ","
        << "\"encoderRepeatedSourceFrames\":" << diagnostics.encoderRepeatedSourceFrames << ","
        << "\"encoderUnknownSourceFrames\":" << diagnostics.encoderUnknownSourceFrames << ","
        << "\"recentEncoderRepeatedSourceFrames\":" << diagnostics.recentEncoderRepeatedSourceFrames << ","
        << "\"recentEncoderUnknownSourceFrames\":" << diagnostics.recentEncoderUnknownSourceFrames << ","
        << "\"activeEncoder\":\"" << encoderName(diagnostics.activeEncoder) << "\","
        << "\"encoderMode\":\"" << jsonEscape(diagnostics.encoderMode) << "\","
        << "\"gpu\":\"" << jsonEscape(diagnostics.gpu) << "\","
        << "\"microphoneDevice\":\"" << jsonEscape(diagnostics.microphoneDevice) << "\","
        << "\"display\":\"" << jsonEscape(diagnostics.display) << "\","
        << "\"hdrTonemapping\":" << (diagnostics.hdrTonemapping ? "true" : "false") << ","
        << "\"videoSourceResolution\":\"" << jsonEscape(diagnostics.videoSourceResolution) << "\","
        << "\"videoOutputResolution\":\"" << jsonEscape(diagnostics.videoOutputResolution) << "\","
        << "\"videoScaling\":\"" << jsonEscape(diagnostics.videoScaling) << "\","
        << "\"clipTargetResolution\":\"" << jsonEscape(diagnostics.clipTargetResolution) << "\","
        << "\"codec\":\"" << jsonEscape(diagnostics.codec) << "\","
        << "\"resolution\":\"" << jsonEscape(diagnostics.resolution) << "\","
        << "\"fps\":" << diagnostics.fps << ","
        << "\"bitrateMbps\":" << diagnostics.bitrateMbps << ","
        << "\"hardwareAcceleration\":" << (diagnostics.hardwareAcceleration ? "true" : "false") << ","
        << "\"droppedFrames\":" << diagnostics.droppedFrames << ","
        << "\"captureOverflowDrops\":" << diagnostics.captureOverflowDrops << ","
        << "\"captureCoalescedDrops\":" << diagnostics.captureCoalescedDrops << ","
        << "\"frameQueueMaxDepth\":" << diagnostics.frameQueueMaxDepth << ","
        << "\"sourceFramesSuperseded\":" << diagnostics.sourceFramesSuperseded << ","
        << "\"captureSlotDrops\":" << diagnostics.captureSlotDrops << ","
        << "\"captureTextureSlots\":" << diagnostics.captureTextureSlots << ","
        << "\"captureTextureSlotsPeak\":" << diagnostics.captureTextureSlotsPeak << ","
        << "\"captureTextureSlotIdleReleases\":" << diagnostics.captureTextureSlotIdleReleases << ","
        << "\"captureCallbackErrors\":" << diagnostics.captureCallbackErrors << ","
        << "\"schedulerDroppedFrames\":" << diagnostics.schedulerDroppedFrames << ","
        << "\"schedulerRepeatedFrames\":" << diagnostics.schedulerRepeatedFrames << ","
        << "\"encoderQueueDrops\":" << diagnostics.encoderQueueDrops << ","
        << "\"encoderRepeatCoalesced\":" << diagnostics.encoderRepeatCoalesced << ","
        << "\"encoderAdmissionRejections\":" << diagnostics.encoderAdmissionRejections << ","
        << "\"encoderQueuedFreshFrames\":" << diagnostics.encoderQueuedFreshFrames << ","
        << "\"encoderQueuedRepeatFrames\":" << diagnostics.encoderQueuedRepeatFrames << ","
        << "\"nvencSurfaceDrops\":" << diagnostics.nvencSurfaceDrops << ","
        << "\"nvencInputDrops\":" << diagnostics.nvencInputDrops << ","
        << "\"encoderBackpressureDrops\":" << diagnostics.encoderBackpressureDrops << ","
        << "\"nvencInFlightFrames\":" << diagnostics.nvencInFlightFrames << ","
        << "\"nvencOutputSlots\":" << diagnostics.nvencOutputSlots << ","
        << "\"nvencOutputSlotsPeak\":" << diagnostics.nvencOutputSlotsPeak << ","
        << "\"nvencOutputSlotIdleReleases\":" << diagnostics.nvencOutputSlotIdleReleases << ","
        << "\"maximumCaptureGap100ns\":" << diagnostics.maximumCaptureGap100ns << ","
        << "\"maximumSubmitLatency100ns\":" << diagnostics.maximumSubmitLatency100ns << ","
        << "\"averageScaleLatency100ns\":" << diagnostics.averageScaleLatency100ns << ","
        << "\"maximumScaleLatency100ns\":" << diagnostics.maximumScaleLatency100ns << ","
        << "\"averageInputMapLatency100ns\":" << diagnostics.averageInputMapLatency100ns << ","
        << "\"maximumInputMapLatency100ns\":" << diagnostics.maximumInputMapLatency100ns << ","
        << "\"averageNvencCallLatency100ns\":" << diagnostics.averageNvencCallLatency100ns << ","
        << "\"maximumNvencCallLatency100ns\":" << diagnostics.maximumNvencCallLatency100ns << ","
        << "\"averageOutputDrainLatency100ns\":" << diagnostics.averageOutputDrainLatency100ns << ","
        << "\"maximumOutputDrainLatency100ns\":" << diagnostics.maximumOutputDrainLatency100ns << ","
        << "\"recentCaptureAcquireP95_100ns\":" << diagnostics.recentCaptureAcquireP95_100ns << ","
        << "\"recentCaptureSourceIntervalP50_100ns\":" << diagnostics.recentCaptureSourceIntervalP50_100ns << ","
        << "\"recentCaptureSourceIntervalP95_100ns\":" << diagnostics.recentCaptureSourceIntervalP95_100ns << ","
        << "\"recentCaptureSourceIntervalMaximum100ns\":" << diagnostics.recentCaptureSourceIntervalMaximum100ns << ","
        << "\"recentPublishedPtsIntervalP50_100ns\":" << diagnostics.recentPublishedPtsIntervalP50_100ns << ","
        << "\"recentPublishedPtsIntervalP95_100ns\":" << diagnostics.recentPublishedPtsIntervalP95_100ns << ","
        << "\"recentPublishedPtsIntervalMaximum100ns\":" << diagnostics.recentPublishedPtsIntervalMaximum100ns << ","
        << "\"recentPublishedWallIntervalP50_100ns\":" << diagnostics.recentPublishedWallIntervalP50_100ns << ","
        << "\"recentPublishedWallIntervalP95_100ns\":" << diagnostics.recentPublishedWallIntervalP95_100ns << ","
        << "\"recentPublishedWallIntervalMaximum100ns\":" << diagnostics.recentPublishedWallIntervalMaximum100ns << ","
        << "\"recentCapturePreparationP50_100ns\":" << diagnostics.recentCapturePreparationP50_100ns << ","
        << "\"recentCapturePreparationP95_100ns\":" << diagnostics.recentCapturePreparationP95_100ns << ","
        << "\"recentCaptureCursorP95_100ns\":" << diagnostics.recentCaptureCursorP95_100ns << ","
        << "\"recentCaptureProcessingP50_100ns\":" << diagnostics.recentCaptureProcessingP50_100ns << ","
        << "\"recentCaptureProcessingP95_100ns\":" << diagnostics.recentCaptureProcessingP95_100ns << ","
        << "\"recentSchedulerWakeLatenessP50_100ns\":" << diagnostics.recentSchedulerWakeLatenessP50_100ns << ","
        << "\"recentSchedulerWakeLatenessP95_100ns\":" << diagnostics.recentSchedulerWakeLatenessP95_100ns << ","
        << "\"recentSchedulerWakeLatenessMaximum100ns\":" << diagnostics.recentSchedulerWakeLatenessMaximum100ns << ","
        << "\"recentInputPreparationP50_100ns\":" << diagnostics.recentInputPreparationP50_100ns << ","
        << "\"recentInputPreparationP95_100ns\":" << diagnostics.recentInputPreparationP95_100ns << ","
        << "\"recentInputMapP50_100ns\":" << diagnostics.recentInputMapP50_100ns << ","
        << "\"recentInputMapP95_100ns\":" << diagnostics.recentInputMapP95_100ns << ","
        << "\"recentNvencCallP50_100ns\":" << diagnostics.recentNvencCallP50_100ns << ","
        << "\"recentNvencCallP95_100ns\":" << diagnostics.recentNvencCallP95_100ns << ","
        << "\"recentOutputEventWaitP50_100ns\":" << diagnostics.recentOutputEventWaitP50_100ns << ","
        << "\"recentOutputEventWaitP95_100ns\":" << diagnostics.recentOutputEventWaitP95_100ns << ","
        << "\"recentOutputLockP95_100ns\":" << diagnostics.recentOutputLockP95_100ns << ","
        << "\"recentOutputCopyP95_100ns\":" << diagnostics.recentOutputCopyP95_100ns << ","
        << "\"recentOutputUnmapP95_100ns\":" << diagnostics.recentOutputUnmapP95_100ns << ","
        << "\"recentEncoderQueueResidenceP50_100ns\":" << diagnostics.recentEncoderQueueResidenceP50_100ns << ","
        << "\"recentEncoderQueueResidenceP95_100ns\":" << diagnostics.recentEncoderQueueResidenceP95_100ns << ","
        << "\"recentEncoderQueueResidenceMaximum100ns\":" << diagnostics.recentEncoderQueueResidenceMaximum100ns << ","
        << "\"recentEncoderInputIntervalP50_100ns\":" << diagnostics.recentEncoderInputIntervalP50_100ns << ","
        << "\"recentEncoderInputIntervalP95_100ns\":" << diagnostics.recentEncoderInputIntervalP95_100ns << ","
        << "\"recentEncoderInputIntervalMaximum100ns\":" << diagnostics.recentEncoderInputIntervalMaximum100ns << ","
        << "\"recentEncoderOutputIntervalP50_100ns\":" << diagnostics.recentEncoderOutputIntervalP50_100ns << ","
        << "\"recentEncoderOutputIntervalP95_100ns\":" << diagnostics.recentEncoderOutputIntervalP95_100ns << ","
        << "\"recentEncoderOutputIntervalMaximum100ns\":" << diagnostics.recentEncoderOutputIntervalMaximum100ns << ","
        << "\"nvencZeroCopyFrames\":" << diagnostics.nvencZeroCopyFrames << ","
        << "\"nvencCopyFallbackFrames\":" << diagnostics.nvencCopyFallbackFrames << ","
        << "\"nvencConvertedFrames\":" << diagnostics.nvencConvertedFrames << ","
        << "\"captureEpoch\":" << diagnostics.captureEpoch << ","
        << "\"capturePressure\":\"" << jsonEscape(diagnostics.capturePressure) << "\","
        << "\"adminGame\":\"" << jsonEscape(diagnostics.adminGame) << "\","
        << "\"adminGameInFront\":" << (diagnostics.adminGameInFront ? "true" : "false") << ","
        << "\"adminHotkeyRelay\":\"" << jsonEscape(diagnostics.adminHotkeyRelay) << "\","
        << "\"adminHotkeySetup\":\"" << jsonEscape(diagnostics.adminHotkeySetup) << "\","
        << "\"gpuPriorityBoost\":" << (diagnostics.gpuPriorityBoost ? "true" : "false") << ","
        << "\"gpuPriorityRaised\":" << (diagnostics.gpuPriorityRaised ? "true" : "false") << ","
        << "\"gpuPriorityReason\":\"" << jsonEscape(diagnostics.gpuPriorityReason) << "\","
        << "\"gpuPriorityRememberedGames\":" << diagnostics.gpuPriorityRememberedGames << ","
        << "\"gpuStarvationLossyWindows\":" << diagnostics.gpuStarvationLossyWindows << ","
        << "\"gpuBusyPercent\":" << diagnostics.gpuBusyPercent << ","
        << "\"foregroundGpuPercent\":" << diagnostics.foregroundGpuPercent << ","
        << "\"captureRecordingGameWindow\":" << (diagnostics.captureRecordingGameWindow ? "true" : "false") << ","
        << "\"gpuPacketsInFlight\":" << diagnostics.gpuPacketsInFlight << ","
        << "\"gpuSchedulingRequested\":\"" << jsonEscape(diagnostics.gpuSchedulingRequested) << "\","
        << "\"gpuSchedulingChangeReason\":\"" << jsonEscape(diagnostics.gpuSchedulingChangeReason) << "\","
        << "\"gpuPriorityForeground\":\"" << jsonEscape(diagnostics.gpuPriorityForeground) << "\","
        << "\"gpuPriorityHold\":\"" << jsonEscape(diagnostics.gpuPriorityHold) << "\","
        << "\"gpuPolicyIneffectiveBefore\":" << diagnostics.gpuPolicyIneffectiveBefore << ","
        << "\"gpuPolicyIneffectiveDuring\":" << diagnostics.gpuPolicyIneffectiveDuring << ","
        << "\"gpuSchedulingOverride\":" << (diagnostics.gpuSchedulingOverride ? "true" : "false") << ","
        << "\"gpuSchedulingClass\":\"" << jsonEscape(diagnostics.gpuSchedulingClass) << "\","
        << "\"gpuSchedulingStatus\":" << diagnostics.gpuSchedulingStatus << ","
        << "\"hardwareGpuScheduling\":\"" << jsonEscape(diagnostics.hardwareGpuScheduling) << "\","
        << "\"gpuDriverVersion\":\"" << jsonEscape(diagnostics.gpuDriverVersion) << "\","
        << "\"vramDedicatedMb\":" << diagnostics.vramDedicatedMb << ","
        << "\"vramBudgetMb\":" << diagnostics.vramBudgetMb << ","
        << "\"vramProcessUsageMb\":" << diagnostics.vramProcessUsageMb << ","
        << "\"vramAdapterUsageMb\":" << diagnostics.vramAdapterUsageMb << ","
        << "\"nvencAvailable\":" << (diagnostics.nvencAvailable ? "true" : "false") << ","
        << "\"engineRunning\":" << (diagnostics.engineRunning ? "true" : "false") << ","
        << "\"d3d11Ready\":" << (diagnostics.d3d11Ready ? "true" : "false") << ","
        << "\"captureReady\":" << (diagnostics.captureReady ? "true" : "false") << ","
        << "\"audioReady\":" << (diagnostics.audioReady ? "true" : "false") << ","
        << "\"muxReady\":" << (diagnostics.muxReady ? "true" : "false") << ","
        << "\"bufferedVideoPackets\":" << diagnostics.bufferedVideoPackets << ","
        << "\"bufferedAudioPackets\":" << diagnostics.bufferedAudioPackets << ","
        << "\"videoReplayArchiveHealthy\":" << (diagnostics.videoReplayArchiveHealthy ? "true" : "false") << ","
        << "\"audioReplayArchiveHealthy\":" << (diagnostics.audioReplayArchiveHealthy ? "true" : "false") << ","
        << "\"replayArchiveDiskBytes\":" << diagnostics.replayArchiveDiskBytes << ","
        << "\"replayArchiveRamFallbackBytes\":" << diagnostics.replayArchiveRamFallbackBytes << ","
        << "\"replayArchiveResidentBytes\":" << diagnostics.replayArchiveResidentBytes << ","
        << "\"replayArchiveResidentBudgetBytes\":" << diagnostics.replayArchiveResidentBudgetBytes << ","
        << "\"replayArchiveReadCacheBytes\":" << diagnostics.replayArchiveReadCacheBytes << ","
        << "\"replayArchiveResidentPackets\":" << diagnostics.replayArchiveResidentPackets << ","
        << "\"replayArchiveDiskBackedPackets\":" << diagnostics.replayArchiveDiskBackedPackets << ","
        << "\"replayArchiveQueuedBytes\":" << diagnostics.replayArchiveQueuedBytes << ","
        << "\"replayArchivePersistedPackets\":" << diagnostics.replayArchivePersistedPackets << ","
        << "\"replayArchiveSpillCandidateInspections\":" << diagnostics.replayArchiveSpillCandidateInspections << ","
        << "\"replayArchiveWriteFailures\":" << diagnostics.replayArchiveWriteFailures << ","
        << "\"replayArchiveQueuedPackets\":" << diagnostics.replayArchiveQueuedPackets << ","
        << "\"replayArchiveSegments\":" << diagnostics.replayArchiveSegments << ","
        << "\"replayArchiveMaximumWriteBytes\":" << diagnostics.replayArchiveMaximumWriteBytes << ","
        << "\"pcmRecoveryActive\":" << (diagnostics.pcmRecoveryActive ? "true" : "false") << ","
        << "\"capturedFrames\":" << diagnostics.capturedFrames << ","
        << "\"queuedFrames\":" << diagnostics.queuedFrames << ","
        << "\"encoderAcceptedFrames\":" << diagnostics.encoderAcceptedFrames << ","
        << "\"encoderOutputPackets\":" << diagnostics.encoderOutputPackets << ","
        << "\"audioCapturedPackets\":" << diagnostics.audioCapturedPackets << ","
        << "\"bufferDurationSeconds\":" << diagnostics.bufferDurationSeconds << ","
        << "\"lastClipCadence\":";
    writeVideoCadenceJson(out, diagnostics.lastClipCadence);
    out << ","
        << "\"degraded\":" << (diagnostics.degraded ? "true" : "false") << ","
        << "\"status\":\"" << jsonEscape(diagnostics.status) << "\""
        << "}";
    return out.str();
}

}  // namespace clipture
