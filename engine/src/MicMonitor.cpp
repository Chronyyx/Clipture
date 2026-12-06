#include "clipture/MicMonitor.hpp"
#include "clipture/platform/ThreadName.hpp"

#include <Windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace clipture {
namespace {

int64_t steadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Playback waits for this much audio before starting, and after running dry.
constexpr double kPrimeSeconds = 0.02;
// More queued than this means the output clock fell behind the mic: drop the
// oldest audio down to kCatchUpSeconds so the test stays responsive.
constexpr double kMaxQueuedSeconds = 0.15;
constexpr double kCatchUpSeconds = 0.04;
constexpr REFERENCE_TIME kRenderBuffer100ns = 300'000;  // 30 ms

}  // namespace

MicMonitor::~MicMonitor() {
    stop();
}

void MicMonitor::renewLease() {
    leaseUntilMs_.store(steadyMs() + kLease.count());
}

bool MicMonitor::leaseValid() const {
    return steadyMs() < leaseUntilMs_.load();
}

void MicMonitor::setStatus(std::string status) {
    std::lock_guard lock(statusMutex_);
    status_ = std::move(status);
}

void MicMonitor::start() {
    renewLease();
    if (active_.load()) return;
    if (thread_.joinable()) thread_.join();
    {
        std::lock_guard lock(audioMutex_);
        count_ = 0;
        readIndex_ = 0;
        primed_ = false;
    }
    setStatus("Waiting for the microphone");
    active_.store(true);
    thread_ = std::thread(&MicMonitor::run, this);
}

void MicMonitor::stop() {
    active_.store(false);
    if (thread_.joinable()) thread_.join();
    setStatus("Stopped");
}

MicMonitor::Snapshot MicMonitor::poll(uint64_t since) {
    Snapshot snapshot;
    snapshot.active = active_.load();
    if (snapshot.active) renewLease();
    {
        std::lock_guard lock(statusMutex_);
        snapshot.status = status_;
    }
    snapshot.levels = levels_.since(since);
    snapshot.seq = snapshot.levels.empty() ? std::max(since, levels_.latest()) : snapshot.levels.back().seq;
    return snapshot;
}

void MicMonitor::pushFrame(const float* samples, int count, unsigned sampleRate,
                           float inputRms, bool gateOpen, bool limited) {
    if (!active() || count <= 0 || sampleRate == 0) return;

    float peak = 0.0f;
    for (int i = 0; i < count; ++i) peak = std::max(peak, std::abs(samples[i]));
    levels_.addFrame(inputRms, peak / 32768.0f, gateOpen, limited);

    std::lock_guard lock(audioMutex_);
    if (sampleRate != sampleRate_ || ring_.empty()) {
        sampleRate_ = sampleRate;
        ring_.assign(sampleRate, 0.0f);  // one second
        readIndex_ = 0;
        count_ = 0;
        primed_ = false;
    }
    const std::size_t capacity = ring_.size();
    for (int i = 0; i < count; ++i) {
        ring_[(readIndex_ + count_) % capacity] = samples[i] / 32768.0f;
        if (count_ < capacity) ++count_; else readIndex_ = (readIndex_ + 1) % capacity;
    }
    const auto maxQueued = static_cast<std::size_t>(kMaxQueuedSeconds * sampleRate_);
    if (count_ > maxQueued) {
        const auto keep = static_cast<std::size_t>(kCatchUpSeconds * sampleRate_);
        readIndex_ = (readIndex_ + (count_ - keep)) % capacity;
        count_ = keep;
    }
}

std::size_t MicMonitor::pull(float* out, std::size_t frames) {
    std::lock_guard lock(audioMutex_);
    if (!primed_) {
        if (count_ < static_cast<std::size_t>(kPrimeSeconds * sampleRate_)) return 0;
        primed_ = true;
    }
    const std::size_t taken = std::min(frames, count_);
    for (std::size_t i = 0; i < taken; ++i) {
        out[i] = ring_[(readIndex_ + i) % ring_.size()];
    }
    readIndex_ = (readIndex_ + taken) % ring_.size();
    count_ -= taken;
    if (count_ == 0) primed_ = false;
    return taken;
}

void MicMonitor::run() {
    nameCurrentThread(L"mic-monitor");
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool coInitialized = SUCCEEDED(coHr);

    std::vector<float> scratch;
    while (active_.load() && leaseValid()) {
        unsigned rate = 0;
        {
            std::lock_guard lock(audioMutex_);
            rate = sampleRate_;
        }
        if (rate == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }

        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        Microsoft::WRL::ComPtr<IMMDevice> device;
        Microsoft::WRL::ComPtr<IAudioClient> client;
        Microsoft::WRL::ComPtr<IAudioRenderClient> render;
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);

        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        format.nChannels = 1;
        format.nSamplesPerSec = rate;
        format.wBitsPerSample = 32;
        format.nBlockAlign = 4;
        format.nAvgBytesPerSec = rate * 4;

        UINT32 bufferFrames = 0;
        const bool opened = event &&
            SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator))) &&
            SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
            SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()))) &&
            SUCCEEDED(client->Initialize(
                AUDCLNT_SHAREMODE_SHARED,
                AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                kRenderBuffer100ns, 0, &format, nullptr)) &&
            SUCCEEDED(client->GetBufferSize(&bufferFrames)) &&
            SUCCEEDED(client->GetService(IID_PPV_ARGS(&render))) &&
            SUCCEEDED(client->SetEventHandle(event)) &&
            SUCCEEDED(client->Start());

        if (!opened) {
            if (event) CloseHandle(event);
            setStatus("No speakers or headphones found");
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }

        setStatus("Listening");
        scratch.resize(bufferFrames);
        while (active_.load() && leaseValid()) {
            WaitForSingleObject(event, 100);
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding))) break;  // device changed
            const std::size_t taken = pull(scratch.data(), bufferFrames - padding);
            if (taken == 0) continue;
            BYTE* buffer = nullptr;
            if (FAILED(render->GetBuffer(static_cast<UINT32>(taken), &buffer))) break;
            std::memcpy(buffer, scratch.data(), taken * sizeof(float));
            render->ReleaseBuffer(static_cast<UINT32>(taken), 0);
        }
        client->Stop();
        CloseHandle(event);
    }

    active_.store(false);
    setStatus("Stopped");
    if (coInitialized) CoUninitialize();
}

}  // namespace clipture
