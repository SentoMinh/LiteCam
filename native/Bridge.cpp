// LiteCam bridge: producer side of the shared frame channel and the native video reader.
// The media source DLL only reads this channel; all source lifetimes are owned here.
#include "Common.h"
#include "FrameChannel.h"
#include "Transform.h"
#include <d3d11.h>
#include <dxgi.h>
#include <mfreadwrite.h>
#include <timeapi.h>
#include <atomic>
#include <cwchar>
#include <filesystem>
#include <future>
#include <string>
#include <thread>

#define LC_EXPORT extern "C" __declspec(dllexport)

namespace {
struct State {
    std::mutex mutex;
    FrameChannel channel;
    int width = 0, height = 0, fps = 0;
    bool open = false;
    bool mfStarted = false;
    ComPtr<IMFVirtualCamera> camera;
    std::atomic<int64_t> frames{0};
    std::atomic<int> playerState{0};
    std::thread player;
    HANDLE stopEvent = nullptr;
};
State state;
std::mutex lifecycle; // serialises Open/Close/Play/Stop; never held while waiting on data locks

bool skipVirtualCamera() {
    wchar_t buffer[8];
    return GetEnvironmentVariableW(L"LITECAM_NO_VCAM", buffer, static_cast<DWORD>(std::size(buffer))) != 0;
}

std::filesystem::path dataDirectory() {
    wchar_t buffer[32768];
    // The frame-directory override is only for test/benchmark processes; a normal app launch
    // always uses the installed camera data so a stray environment variable cannot break Start.
    if (skipVirtualCamera()) {
        DWORD n = GetEnvironmentVariableW(L"LITECAM_FRAMES_DIR", buffer, static_cast<DWORD>(std::size(buffer)));
        if (n && n < std::size(buffer)) return std::filesystem::path(std::wstring(buffer, n));
    }
    DWORD n = GetEnvironmentVariableW(L"ProgramData", buffer, static_cast<DWORD>(std::size(buffer)));
    if (!n || n >= std::size(buffer)) return {};
    return std::filesystem::path(std::wstring(buffer, n)) / L"LiteCam";
}

bool disableD3D() {
    wchar_t buffer[8];
    return GetEnvironmentVariableW(L"LITECAM_DISABLE_D3D", buffer, static_cast<DWORD>(std::size(buffer))) != 0;
}

// Hardware decode/scaling path: Media Foundation decodes into a D3D11 texture, the GPU video
// processor scales and converts to RGB32, and the frame is copied to a reusable staging
// texture for CPU readback into the shared camera slot. Falls back to the CPU reader if D3D
// or any hardware step is unavailable.
struct D3DReader {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IMFDXGIDeviceManager> manager;
    UINT resetToken = 0;
    ComPtr<ID3D11Texture2D> staging;
    DXGI_FORMAT stagingFormat = DXGI_FORMAT_UNKNOWN;
    UINT stagingWidth = 0, stagingHeight = 0;

    bool create() {
        D3D_FEATURE_LEVEL level{};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
            D3D11_SDK_VERSION, &device, &level, &context);
        if (FAILED(hr)) return false;
        ComPtr<IDXGIDevice> dxgiDevice;
        if (SUCCEEDED(device.As(&dxgiDevice))) {
            ComPtr<IDXGIAdapter> adapter;
            DXGI_ADAPTER_DESC desc{};
            if (SUCCEEDED(dxgiDevice->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetDesc(&desc)) &&
                desc.VendorId == 0x1414) return false; // Microsoft Basic Render / WARP
        }
        ComPtr<ID3D10Multithread> multithread;
        if (SUCCEEDED(device.As(&multithread))) multithread->SetMultithreadProtected(TRUE);
        if (FAILED(MFCreateDXGIDeviceManager(&resetToken, &manager))) return false;
        if (FAILED(manager->ResetDevice(device.Get(), resetToken))) return false;
        return true;
    }
    bool ensureStaging(UINT width, UINT height, DXGI_FORMAT format) {
        if (staging && stagingWidth == width && stagingHeight == height && stagingFormat == format) return true;
        staging.Reset();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width; desc.Height = height; desc.MipLevels = 1; desc.ArraySize = 1;
        desc.Format = format; desc.SampleDesc.Count = 1; desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) return false;
        stagingWidth = width; stagingHeight = height; stagingFormat = format;
        return true;
    }
    void reset() {
        staging.Reset(); manager.Reset(); context.Reset(); device.Reset();
        stagingWidth = stagingHeight = 0; stagingFormat = DXGI_FORMAT_UNKNOWN;
    }
};

HRESULT enumerateVideoDevices(std::vector<ComPtr<IMFActivate>>& devices) {
    devices.clear();
    ComPtr<IMFAttributes> attrs;
    LC_TRY(MFCreateAttributes(&attrs, 2));
    LC_TRY(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID));
    IMFActivate** raw = nullptr;
    UINT32 count = 0;
    LC_TRY(MFEnumDeviceSources(attrs.Get(), &raw, &count));
    for (UINT32 index = 0; index < count; ++index) {
        devices.emplace_back();
        devices.back().Attach(raw[index]);
    }
    CoTaskMemFree(raw);
    return S_OK;
}

HRESULT deviceText(int index, REFGUID key, wchar_t* buffer, int capacity) {
    if (!buffer || capacity <= 0 || index < 0) return E_INVALIDARG;
    std::vector<ComPtr<IMFActivate>> devices;
    LC_TRY(enumerateVideoDevices(devices));
    if (index >= static_cast<int>(devices.size())) return E_INVALIDARG;
    wchar_t* value = nullptr;
    UINT32 length = 0;
    HRESULT hr = devices[index]->GetAllocatedString(key, &value, &length);
    if (FAILED(hr) && key == MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK) {
        hr = devices[index]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &value, &length);
    }
    if (FAILED(hr)) return hr;
    wcsncpy_s(buffer, static_cast<size_t>(capacity), value, _TRUNCATE);
    CoTaskMemFree(value);
    return S_OK;
}

void publishBlackLocked() {
    if (!state.open) return;
    state.channel.write(state.width, state.height, [&](uint32_t* dst) {
        std::fill_n(dst, size_t(state.width) * state.height, 0xff000000u);
    });
    state.frames.fetch_add(1, std::memory_order_relaxed);
}

void stopPlayerThread() {
    if (state.stopEvent) SetEvent(state.stopEvent);
    if (state.player.joinable()) state.player.join();
}

void closeChannelLocked() {
    state.channel.clear();
    state.channel.close();
    state.open = false;
    state.width = state.height = state.fps = 0;
    state.frames.store(0);
    state.playerState.store(0);
}

void removeCameraLocked() {
    if (state.camera) {
        state.camera->Remove();
        state.camera.Reset();
    }
}

HRESULT configureReader(IMFSourceReader* reader, int outputWidth, int outputHeight, int rotation,
                        UINT32& width, UINT32& height, UINT32& fpsNumerator, UINT32& fpsDenominator) {
    LC_TRY(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE));
    LC_TRY(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE));
    ComPtr<IMFMediaType> native;
    HRESULT hr = reader->GetNativeMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, &native);
    if (FAILED(hr)) LC_TRY(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &native));
    UINT32 nativeWidth = 0, nativeHeight = 0;
    if (FAILED(MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &nativeWidth, &nativeHeight)) || !nativeWidth || !nativeHeight)
        return MF_E_INVALIDMEDIATYPE;
    if (FAILED(MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &fpsNumerator, &fpsDenominator)) || !fpsNumerator || !fpsDenominator) {
        fpsNumerator = 30;
        fpsDenominator = 1;
    }
    // Scale inside the rotated output bounds before RGB32 readback. Decoding a 4K phone/file
    // into a 480p camera otherwise allocates tens of megabytes per frame for no visible gain.
    int boundWidth = (rotation == 90 || rotation == 270) ? outputHeight : outputWidth;
    int boundHeight = (rotation == 90 || rotation == 270) ? outputWidth : outputHeight;
    int scaledWidth = static_cast<int>(nativeWidth), scaledHeight = static_cast<int>(nativeHeight);
    if (scaledWidth > boundWidth || scaledHeight > boundHeight) {
        if (static_cast<long long>(nativeWidth) * boundHeight > static_cast<long long>(nativeHeight) * boundWidth) {
            scaledWidth = boundWidth;
            scaledHeight = std::max(1, static_cast<int>(static_cast<long long>(nativeHeight) * boundWidth / nativeWidth));
        } else {
            scaledHeight = boundHeight;
            scaledWidth = std::max(1, static_cast<int>(static_cast<long long>(nativeWidth) * boundHeight / nativeHeight));
        }
    }
    scaledWidth &= ~1;
    scaledHeight &= ~1;
    if (scaledWidth < 2) scaledWidth = 2;
    if (scaledHeight < 2) scaledHeight = 2;
    ComPtr<IMFMediaType> output;
    LC_TRY(MFCreateMediaType(&output));
    LC_TRY(output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    LC_TRY(output->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32));
    LC_TRY(output->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    LC_TRY(MFSetAttributeSize(output.Get(), MF_MT_FRAME_SIZE, scaledWidth, scaledHeight));
    LC_TRY(MFSetAttributeRatio(output.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
    LC_TRY(output->SetUINT32(MF_MT_DEFAULT_STRIDE, scaledWidth * 4));
    hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, output.Get());
    if (FAILED(hr)) {
        // Some decoders cannot scale in the reader. Fall back to native pixels; fitFrame still works.
        LC_TRY(MFCreateMediaType(&output));
        LC_TRY(output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        LC_TRY(output->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32));
        LC_TRY(MFSetAttributeSize(output.Get(), MF_MT_FRAME_SIZE, nativeWidth, nativeHeight));
        LC_TRY(output->SetUINT32(MF_MT_DEFAULT_STRIDE, nativeWidth * 4));
        LC_TRY(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, output.Get()));
    }
    ComPtr<IMFMediaType> current;
    LC_TRY(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &current));
    LC_TRY(MFGetAttributeSize(current.Get(), MF_MT_FRAME_SIZE, &width, &height));
    return (width && height) ? S_OK : MF_E_INVALIDMEDIATYPE;
}

ULONGLONG qpcFrequency() {
    LARGE_INTEGER value{};
    QueryPerformanceFrequency(&value);
    return static_cast<ULONGLONG>(value.QuadPart);
}

ULONGLONG qpcNow() {
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return static_cast<ULONGLONG>(value.QuadPart);
}

// Wait until the QPC deadline without dropping the already-decoded sample. A high-resolution
// waitable timer avoids the coarse GetTickCount64 cadence and early wakeups loop until due.
bool paceUntil(HANDLE stopEvent, HANDLE precisionTimer, ULONGLONG frequency, ULONGLONG target) {
    for (;;) {
        if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) return false;
        const ULONGLONG now = qpcNow();
        if (now >= target) return true;
        const ULONGLONG remaining = target - now;
        if (precisionTimer) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>(std::max<ULONGLONG>(1, (remaining * 10000000ull + frequency - 1) / frequency));
            if (SetWaitableTimer(precisionTimer, &due, 0, nullptr, nullptr, FALSE)) {
                HANDLE handles[2] = {stopEvent, precisionTimer};
                if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0) return false;
                continue;
            }
        }
        const ULONGLONG ms = std::max<ULONGLONG>(1, (remaining * 1000 + frequency - 1) / frequency);
        if (WaitForSingleObject(stopEvent, static_cast<DWORD>(std::min<ULONGLONG>(ms, 1000))) == WAIT_OBJECT_0) return false;
    }
}

void playerLoop(std::wstring path, bool loop, int rotation, bool mirror, int outWidth, int outHeight, int outFps,
                std::promise<HRESULT> ready) {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool timerRaised = timeBeginPeriod(1) == TIMERR_NOERROR;
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
    HANDLE precisionTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ComPtr<IMFSourceReader> reader;
    UINT32 sourceWidth = 0, sourceHeight = 0, fpsNumerator = 30, fpsDenominator = 1;
    D3DReader d3d;
    bool useD3D = false;
    HRESULT hr = E_FAIL;
    if (!disableD3D() && d3d.create()) {
        ComPtr<IMFAttributes> attrs;
        hr = MFCreateAttributes(&attrs, 4);
        if (SUCCEEDED(hr)) hr = attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
        if (SUCCEEDED(hr)) hr = attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        if (SUCCEEDED(hr)) hr = attrs->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, d3d.manager.Get());
        if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromURL(path.c_str(), attrs.Get(), &reader);
        if (SUCCEEDED(hr)) hr = configureReader(reader.Get(), outWidth, outHeight, rotation, sourceWidth, sourceHeight, fpsNumerator, fpsDenominator);
        if (SUCCEEDED(hr)) useD3D = true;
        else reader.Reset();
    }
    if (!reader) {
        ComPtr<IMFAttributes> attrs;
        hr = MFCreateAttributes(&attrs, 3);
        if (SUCCEEDED(hr)) hr = attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
        if (SUCCEEDED(hr)) hr = attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromURL(path.c_str(), attrs.Get(), &reader);
        if (SUCCEEDED(hr)) hr = configureReader(reader.Get(), outWidth, outHeight, rotation, sourceWidth, sourceHeight, fpsNumerator, fpsDenominator);
        useD3D = false;
    }
    if (FAILED(hr)) {
        state.playerState.store(hr);
        ready.set_value(hr);
        reader.Reset();
        d3d.reset();
        if (timerRaised) timeEndPeriod(1);
        if (precisionTimer) CloseHandle(precisionTimer);
        if (SUCCEEDED(com)) CoUninitialize();
        return;
    }
    state.playerState.store(1);
    ready.set_value(S_OK);

    const ULONGLONG frequency = qpcFrequency();
    int sourceFps = std::max(1, static_cast<int>((fpsNumerator + fpsDenominator / 2) / fpsDenominator));
    int paceFps = std::max(1, std::min(sourceFps, outFps));
    const ULONGLONG frameTicks = frequency / static_cast<ULONGLONG>(paceFps);
    ULONGLONG nextDue = 0;
    for (;;) {
        if (WaitForSingleObject(state.stopEvent, 0) == WAIT_OBJECT_0) break;
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, nullptr, &sample);
        if (FAILED(hr)) { state.playerState.store(hr); break; }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            if (loop) {
                PROPVARIANT position{};
                position.vt = VT_I8;
                position.hVal.QuadPart = 0;
                hr = reader->SetCurrentPosition(GUID_NULL, position);
                if (FAILED(hr)) { state.playerState.store(hr); break; }
                nextDue = 0;
                continue;
            }
            std::lock_guard lock(state.mutex);
            publishBlackLocked();
            state.playerState.store(2);
            break;
        }
        if (!sample) continue;
        // Sample timestamps can arrive in decoder order (B-frames), so pace by the
        // negotiated source frame rate instead of trusting each timestamp.
        ULONGLONG now = qpcNow();
        if (nextDue && now < nextDue) {
            if (!paceUntil(state.stopEvent, precisionTimer, frequency, nextDue)) break;
            now = qpcNow();
        }

        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->GetBufferByIndex(0, &buffer))) continue;
        ComPtr<IMFDXGIBuffer> dxgiBuffer;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        bool gpuMapped = false, rgbaFrame = false, locked2D = false;
        const BYTE* line = nullptr;
        BYTE* rawLine = nullptr;
        BYTE* base = nullptr;
        LONG pitch = static_cast<LONG>(sourceWidth) * 4;
        DWORD length = 0;
        ComPtr<IMF2DBuffer> twoD;
        if (useD3D && SUCCEEDED(buffer.As(&dxgiBuffer))) {
            ComPtr<ID3D11Texture2D> texture;
            if (FAILED(dxgiBuffer->GetResource(IID_PPV_ARGS(&texture)))) { state.playerState.store(E_FAIL); break; }
            UINT subresource = 0;
            dxgiBuffer->GetSubresourceIndex(&subresource);
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            if (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM || desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) rgbaFrame = true;
            else if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM && desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB &&
                     desc.Format != DXGI_FORMAT_B8G8R8X8_UNORM && desc.Format != DXGI_FORMAT_B8G8R8X8_UNORM_SRGB) {
                state.playerState.store(MF_E_UNSUPPORTED_FORMAT);
                break;
            }
            if (!d3d.ensureStaging(desc.Width, desc.Height, desc.Format)) { state.playerState.store(E_OUTOFMEMORY); break; }
            D3D11_BOX sourceBox{0, 0, 0, sourceWidth, sourceHeight, 1};
            d3d.context->CopySubresourceRegion(d3d.staging.Get(), 0, 0, 0, 0, texture.Get(), subresource, &sourceBox);
            if (FAILED(d3d.context->Map(d3d.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) { state.playerState.store(E_FAIL); break; }
            line = static_cast<const BYTE*>(mapped.pData);
            pitch = static_cast<LONG>(mapped.RowPitch);
            gpuMapped = true;
        } else {
            buffer.Reset();
            if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
            if (SUCCEEDED(buffer.As(&twoD)) && SUCCEEDED(twoD->Lock2D(&rawLine, &pitch))) {
                line = rawLine;
                locked2D = true;
            } else if (FAILED(buffer->Lock(&base, nullptr, &length))) {
                continue;
            } else {
                line = base;
            }
            if (std::abs(static_cast<long long>(pitch)) < 4ll * sourceWidth) {
                if (locked2D) twoD->Unlock2D(); else buffer->Unlock();
                continue;
            }
        }
        HRESULT frameHr = S_OK;
        bool openNow = false;
        {
            std::lock_guard lock(state.mutex);
            openNow = state.open;
            if (openNow) {
                state.channel.write(outWidth, outHeight, [&](uint32_t* dst) {
                    frameHr = fitFrame(line, static_cast<int>(sourceWidth), static_cast<int>(sourceHeight), pitch, rgbaFrame, rotation, mirror,
                        dst, outWidth, outHeight);
                });
                if (SUCCEEDED(frameHr)) state.frames.fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (gpuMapped) d3d.context->Unmap(d3d.staging.Get(), 0);
        else if (locked2D) twoD->Unlock2D();
        else buffer->Unlock();
        if (!openNow) break;
        if (FAILED(frameHr)) { state.playerState.store(frameHr); break; }
        const ULONGLONG finished = qpcNow();
        if (nextDue == 0 || finished >= nextDue + frameTicks) nextDue = (nextDue == 0 ? now : finished) + frameTicks;
        else nextDue += frameTicks;
    }
    if (state.playerState.load() == 1) state.playerState.store(0);
    reader.Reset();
    d3d.reset();
    if (precisionTimer) CloseHandle(precisionTimer);
    if (timerRaised) timeEndPeriod(1);
    if (SUCCEEDED(com)) CoUninitialize();
}

HRESULT openDeviceReader(const std::wstring& id, int outWidth, int outHeight, int rotation,
                          ComPtr<IMFMediaSource>& source, ComPtr<IMFSourceReader>& reader,
                          UINT32& sourceWidth, UINT32& sourceHeight, UINT32& fpsNumerator, UINT32& fpsDenominator) {
    ComPtr<IMFAttributes> attrs;
    LC_TRY(MFCreateAttributes(&attrs, 2));
    LC_TRY(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID));
    LC_TRY(attrs->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, id.c_str()));
    HRESULT hr = MFCreateDeviceSource(attrs.Get(), &source);
    if (FAILED(hr)) {
        std::vector<ComPtr<IMFActivate>> devices;
        LC_TRY(enumerateVideoDevices(devices));
        for (auto& device : devices) {
            wchar_t* link = nullptr; UINT32 linkLength = 0;
            wchar_t* name = nullptr; UINT32 nameLength = 0;
            bool match = false;
            if (SUCCEEDED(device->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, &link, &linkLength)))
                match = _wcsicmp(link, id.c_str()) == 0;
            if (!match && SUCCEEDED(device->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name, &nameLength)))
                match = _wcsicmp(name, id.c_str()) == 0;
            CoTaskMemFree(link); CoTaskMemFree(name);
            if (match) { source.Reset(); hr = device->ActivateObject(IID_PPV_ARGS(&source)); break; }
        }
        if (!source) return FAILED(hr) ? hr : HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }
    ComPtr<IMFAttributes> readerAttrs;
    LC_TRY(MFCreateAttributes(&readerAttrs, 3));
    LC_TRY(readerAttrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE));
    LC_TRY(readerAttrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));
    LC_TRY(MFCreateSourceReaderFromMediaSource(source.Get(), readerAttrs.Get(), &reader));
    return configureReader(reader.Get(), outWidth, outHeight, rotation, sourceWidth, sourceHeight, fpsNumerator, fpsDenominator);
}

void deviceLoop(std::wstring id, int rotation, bool mirror, int outWidth, int outHeight, int outFps,
                std::promise<HRESULT> ready) {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool timerRaised = timeBeginPeriod(1) == TIMERR_NOERROR;
    HANDLE precisionTimer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS);
    ComPtr<IMFMediaSource> source;
    ComPtr<IMFSourceReader> reader;
    UINT32 sourceWidth = 0, sourceHeight = 0, fpsNumerator = outFps, fpsDenominator = 1;
    HRESULT hr = openDeviceReader(id, outWidth, outHeight, rotation, source, reader, sourceWidth, sourceHeight, fpsNumerator, fpsDenominator);
    if (FAILED(hr)) {
        state.playerState.store(hr);
        ready.set_value(hr);
        if (reader) reader.Reset();
        if (source) source->Shutdown();
        if (timerRaised) timeEndPeriod(1);
        if (precisionTimer) CloseHandle(precisionTimer);
        if (SUCCEEDED(com)) CoUninitialize();
        return;
    }
    state.playerState.store(1);
    ready.set_value(S_OK);
    const ULONGLONG frequency = qpcFrequency();
    int sourceFps = std::max(1, static_cast<int>((fpsNumerator + fpsDenominator / 2) / fpsDenominator));
    const ULONGLONG frameTicks = frequency / static_cast<ULONGLONG>(std::max(1, std::min(outFps, sourceFps)));
    ULONGLONG nextDue = 0;
    for (;;) {
        if (WaitForSingleObject(state.stopEvent, 0) == WAIT_OBJECT_0) break;
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, nullptr, &sample);
        if (FAILED(hr)) { state.playerState.store(hr); break; }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { state.playerState.store(MF_E_END_OF_STREAM); break; }
        if (!sample) continue;
        ULONGLONG now = qpcNow();
        if (nextDue && now < nextDue) {
            if (!paceUntil(state.stopEvent, precisionTimer, frequency, nextDue)) break;
            now = qpcNow();
        }
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
        ComPtr<IMF2DBuffer> twoD;
        BYTE* line = nullptr;
        BYTE* base = nullptr;
        LONG pitch = static_cast<LONG>(sourceWidth) * 4;
        DWORD length = 0;
        bool locked2D = false;
        if (SUCCEEDED(buffer.As(&twoD)) && SUCCEEDED(twoD->Lock2D(&line, &pitch))) {
            base = line; locked2D = true;
        } else if (FAILED(buffer->Lock(&base, nullptr, &length))) {
            continue;
        } else {
            line = base;
        }
        if (std::abs(static_cast<long long>(pitch)) < 4ll * sourceWidth) {
            if (locked2D) twoD->Unlock2D(); else buffer->Unlock();
            continue;
        }
        HRESULT frameHr = S_OK;
        bool openNow = false;
        {
            std::lock_guard lock(state.mutex);
            openNow = state.open;
            if (openNow) {
                state.channel.write(outWidth, outHeight, [&](uint32_t* dst) {
                    frameHr = fitFrame(line, static_cast<int>(sourceWidth), static_cast<int>(sourceHeight), pitch, false, rotation, mirror,
                        dst, outWidth, outHeight);
                });
                if (SUCCEEDED(frameHr)) state.frames.fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (locked2D) twoD->Unlock2D(); else buffer->Unlock();
        if (!openNow) break;
        if (FAILED(frameHr)) { state.playerState.store(frameHr); break; }
        const ULONGLONG finished = qpcNow();
        if (nextDue == 0 || finished >= nextDue + frameTicks) nextDue = (nextDue == 0 ? now : finished) + frameTicks;
        else nextDue += frameTicks;
    }
    if (state.playerState.load() == 1) state.playerState.store(0);
    if (reader) reader.Reset();
    if (source) source->Shutdown();
    if (timerRaised) timeEndPeriod(1);
    if (precisionTimer) CloseHandle(precisionTimer);
    if (SUCCEEDED(com)) CoUninitialize();
}

void trimWorkingSet() {
    // Hardware decode leaves driver/MFT allocations cached in the working set after stop.
    // Return those pages to the OS so idle memory stays low; the next start pages them in.
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

HRESULT stopPlayer() {
    stopPlayerThread();
    {
        std::lock_guard lock(state.mutex);
        state.playerState.store(0);
        publishBlackLocked();
    }
    trimWorkingSet();
    return S_OK;
}
} // namespace

LC_EXPORT HRESULT LC_Open(int width, int height, int fps) {
    if (!validProfile(width, height, fps)) return E_INVALIDARG;
    std::lock_guard life(lifecycle);
    {
        std::lock_guard lock(state.mutex);
        if (state.open) return (state.width == width && state.height == height && state.fps == fps) ? S_OK : E_UNEXPECTED;
    }
    HANDLE com = nullptr;
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(comResult)) com = reinterpret_cast<HANDLE>(1);
    bool startedMf = false;
    {
        std::lock_guard lock(state.mutex);
        if (!state.mfStarted) {
            HRESULT mf = MFStartup(MF_VERSION);
            if (FAILED(mf)) {
                if (com) CoUninitialize();
                return mf;
            }
            state.mfStarted = true;
            startedMf = true;
        }
    }
    HRESULT hr = S_OK;
    {
        std::lock_guard lock(state.mutex);
        if (state.open) {
            hr = (state.width == width && state.height == height && state.fps == fps) ? S_OK : E_UNEXPECTED;
        } else {
            auto directory = dataDirectory();
            if (directory.empty()) hr = E_UNEXPECTED;
            if (SUCCEEDED(hr)) hr = state.channel.open(directory, true);
            if (SUCCEEDED(hr)) {
                state.width = width;
                state.height = height;
                state.fps = fps;
                state.channel.configure(width, height, fps);
                state.open = true;
                state.frames.store(0);
                state.playerState.store(0);
                publishBlackLocked();
            }
            if (SUCCEEDED(hr) && !state.camera && !skipVirtualCamera()) {
                ComPtr<IMFVirtualCamera> camera;
                hr = MFCreateVirtualCamera(MFVirtualCameraType_SoftwareCameraSource, MFVirtualCameraLifetime_Session,
                    MFVirtualCameraAccess_CurrentUser, L"LiteCam", LiteCamId, nullptr, 0, &camera);
                if (SUCCEEDED(hr)) hr = camera->Start(nullptr);
                if (SUCCEEDED(hr)) state.camera = camera;
            }
            if (FAILED(hr)) closeChannelLocked();
        }
        if (FAILED(hr)) {
            state.playerState.store(hr);
        }
    }
    if (FAILED(hr)) {
        bool stopMf = false;
        if (startedMf) {
            std::lock_guard lock(state.mutex);
            if (!state.camera && !state.open) { state.mfStarted = false; stopMf = true; }
        }
        if (stopMf) MFShutdown();
        if (com) CoUninitialize();
    }
    return hr;
}

LC_EXPORT int LC_DeviceCount() {
    std::lock_guard life(lifecycle);
    HANDLE com = nullptr;
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(comResult)) com = reinterpret_cast<HANDLE>(1);
    HRESULT mf = MFStartup(MF_VERSION);
    if (FAILED(mf)) { if (com) CoUninitialize(); return -1; }
    std::vector<ComPtr<IMFActivate>> devices;
    HRESULT hr = enumerateVideoDevices(devices);
    int result = SUCCEEDED(hr) ? static_cast<int>(devices.size()) : -1;
    MFShutdown();
    if (com) CoUninitialize();
    return result;
}

LC_EXPORT HRESULT LC_DeviceName(int index, wchar_t* buffer, int capacity) {
    if (!buffer || capacity <= 0) return E_INVALIDARG;
    std::lock_guard life(lifecycle);
    HANDLE com = nullptr;
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(comResult)) com = reinterpret_cast<HANDLE>(1);
    HRESULT mf = MFStartup(MF_VERSION);
    if (FAILED(mf)) { if (com) CoUninitialize(); return mf; }
    HRESULT hr = deviceText(index, MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, buffer, capacity);
    MFShutdown();
    if (com) CoUninitialize();
    return hr;
}

LC_EXPORT HRESULT LC_DeviceId(int index, wchar_t* buffer, int capacity) {
    if (!buffer || capacity <= 0) return E_INVALIDARG;
    std::lock_guard life(lifecycle);
    HANDLE com = nullptr;
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(comResult)) com = reinterpret_cast<HANDLE>(1);
    HRESULT mf = MFStartup(MF_VERSION);
    if (FAILED(mf)) { if (com) CoUninitialize(); return mf; }
    HRESULT hr = deviceText(index, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, buffer, capacity);
    MFShutdown();
    if (com) CoUninitialize();
    return hr;
}


LC_EXPORT HRESULT LC_EnsureCamera() {
    if (skipVirtualCamera()) return S_FALSE;
    std::lock_guard life(lifecycle);
    {
        std::lock_guard lock(state.mutex);
        if (state.camera) return S_OK;
    }
    HANDLE com = nullptr;
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(comResult)) com = reinterpret_cast<HANDLE>(1);
    HRESULT hr = S_OK;
    {
        std::lock_guard lock(state.mutex);
        if (!state.mfStarted) {
            hr = MFStartup(MF_VERSION);
            if (SUCCEEDED(hr)) state.mfStarted = true;
        }
    }
    if (SUCCEEDED(hr)) {
        std::lock_guard lock(state.mutex);
        if (!state.camera) {
            ComPtr<IMFVirtualCamera> camera;
            hr = MFCreateVirtualCamera(MFVirtualCameraType_SoftwareCameraSource, MFVirtualCameraLifetime_Session,
                MFVirtualCameraAccess_CurrentUser, L"LiteCam", LiteCamId, nullptr, 0, &camera);
            if (SUCCEEDED(hr)) hr = camera->Start(nullptr);
            if (SUCCEEDED(hr)) state.camera = camera;
        }
    }
    if (FAILED(hr)) {
        bool stopMf = false;
        {
            std::lock_guard lock(state.mutex);
            if (!state.open && state.mfStarted) { state.mfStarted = false; stopMf = true; }
            state.playerState.store(hr);
        }
        if (stopMf) MFShutdown();
    }
    if (com) CoUninitialize();
    return hr;
}

LC_EXPORT HRESULT LC_ShutdownCamera() {
    std::lock_guard life(lifecycle);
    stopPlayerThread();
    if (state.stopEvent) {
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
    }
    HANDLE com = nullptr;
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(comResult)) com = reinterpret_cast<HANDLE>(1);
    bool stopMf = false;
    {
        std::lock_guard lock(state.mutex);
        if (state.open) closeChannelLocked();
        removeCameraLocked();
        stopMf = state.mfStarted;
        state.mfStarted = false;
    }
    if (stopMf) MFShutdown();
    if (com) CoUninitialize();
    return S_OK;
}

LC_EXPORT HRESULT LC_Publish(const void* pixels, int width, int height, int stride, int rgba, int rotation, int mirror) {
    if (!pixels || width <= 0 || height <= 0 || width > 16384 || height > 16384) return E_INVALIDARG;
    if (stride == 0) stride = width * 4;
    if (std::abs(static_cast<long long>(stride)) < 4ll * width) return E_INVALIDARG;
    std::lock_guard lock(state.mutex);
    if (!state.open) return E_UNEXPECTED;
    HRESULT frameHr = S_OK;
    state.channel.write(state.width, state.height, [&](uint32_t* dst) {
        frameHr = fitFrame(static_cast<const BYTE*>(pixels), width, height, stride, rgba != 0, rotation, mirror != 0,
            dst, state.width, state.height);
    });
    if (FAILED(frameHr)) return frameHr;
    state.frames.fetch_add(1, std::memory_order_relaxed);
    return S_OK;
}

LC_EXPORT HRESULT LC_Play(const wchar_t* path, int loop, int rotation, int mirror) {
    if (!path || !*path || !validRotation(rotation)) return E_INVALIDARG;
    std::lock_guard life(lifecycle);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    int width, height, fps;
    {
        std::lock_guard lock(state.mutex);
        if (!state.open) return E_UNEXPECTED;
        width = state.width; height = state.height; fps = state.fps;
    }
    if (state.player.joinable() || state.stopEvent) {
        SetEvent(state.stopEvent);
        if (state.player.joinable()) state.player.join();
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
    }
    state.stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!state.stopEvent) return lastError();
    std::promise<HRESULT> promise;
    auto result = promise.get_future();
    state.playerState.store(1);
    try {
        state.player = std::thread(playerLoop, std::wstring(path), loop != 0, rotation, mirror != 0, width, height, fps,
            std::move(promise));
    } catch (...) {
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
        state.playerState.store(E_OUTOFMEMORY);
        return E_OUTOFMEMORY;
    }
    HRESULT hr = result.get();
    if (FAILED(hr)) {
        if (state.player.joinable()) state.player.join();
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
        state.playerState.store(hr);
    }
    return hr;
}

LC_EXPORT HRESULT LC_PlayDevice(const wchar_t* id, int rotation, int mirror) {
    if (!id || !*id || !validRotation(rotation)) return E_INVALIDARG;
    std::lock_guard life(lifecycle);
    int width, height, fps;
    {
        std::lock_guard lock(state.mutex);
        if (!state.open) return E_UNEXPECTED;
        width = state.width; height = state.height; fps = state.fps;
    }
    if (state.player.joinable() || state.stopEvent) {
        SetEvent(state.stopEvent);
        if (state.player.joinable()) state.player.join();
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
    }
    state.stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!state.stopEvent) return lastError();
    std::promise<HRESULT> promise;
    auto result = promise.get_future();
    state.playerState.store(1);
    try {
        state.player = std::thread(deviceLoop, std::wstring(id), rotation, mirror != 0, width, height, fps,
            std::move(promise));
    } catch (...) {
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
        state.playerState.store(E_OUTOFMEMORY);
        return E_OUTOFMEMORY;
    }
    HRESULT hr = result.get();
    if (FAILED(hr)) {
        if (state.player.joinable()) state.player.join();
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
        state.playerState.store(hr);
    }
    return hr;
}

LC_EXPORT HRESULT LC_StopPlayer() {
    std::lock_guard life(lifecycle);
    HRESULT hr = stopPlayer();
    if (state.stopEvent) {
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
    }
    return hr;
}

LC_EXPORT HRESULT LC_CopyLatest(void* destination, int capacityBytes) {
    if (!destination || capacityBytes <= 0) return E_INVALIDARG;
    std::lock_guard lock(state.mutex);
    if (!state.open || capacityBytes < state.width * state.height * 4) return E_INVALIDARG;
    const size_t pixels = size_t(state.width) * state.height;
    auto* destinationPixels = static_cast<uint32_t*>(destination);
    int width = 0, height = 0;
    if (state.channel.copy(destinationPixels, pixels, width, height) &&
        width == state.width && height == state.height) return S_OK;
    std::fill_n(destinationPixels, pixels, 0xff000000u);
    return S_OK;
}

LC_EXPORT HRESULT LC_Status(int64_t* frames, int* playerState) {
    if (!frames || !playerState) return E_POINTER;
    std::lock_guard lock(state.mutex);
    *frames = state.frames.load(std::memory_order_relaxed);
    *playerState = state.playerState.load(std::memory_order_relaxed);
    return S_OK;
}

LC_EXPORT HRESULT LC_Close() {
    std::lock_guard life(lifecycle);
    HANDLE com = nullptr;
    // .NET calls this from a UI thread; never uninitialise an apartment we did not create.
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(comResult)) com = reinterpret_cast<HANDLE>(1);
    stopPlayerThread();
    if (state.stopEvent) {
        CloseHandle(state.stopEvent);
        state.stopEvent = nullptr;
    }
    {
        std::lock_guard lock(state.mutex);
        if (state.open) closeChannelLocked();
    }
    if (com) CoUninitialize();
    trimWorkingSet();
    return S_OK;
}
