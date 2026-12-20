// End-to-end native checks that need no administrator rights:
// the shared frame channel, the bridge producer, and the media source consumer
// are exercised in one process by loading the DLLs directly.
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
#include <cstdio>
#include <filesystem>
#include <vector>
#include <chrono>
#include "Common.h"
#include "FrameChannel.h"
#include "Transform.h"
#include "CameraSource/MediaSupport.h"
using Microsoft::WRL::ComPtr;

static int failures = 0;
static void require(bool ok, const char* name) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++failures;
}
static void requireHr(HRESULT hr, const char* name) {
    if (FAILED(hr)) std::printf("  hr=0x%08lx %hs\n", hr, name);
    require(SUCCEEDED(hr), name);
}

static std::filesystem::path moduleDirectory() {
    wchar_t path[32768];
    DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    return std::filesystem::path(std::wstring(path, n)).parent_path();
}

static HRESULT provisionFrames(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return HRESULT_FROM_WIN32(ec.value());
    Handle file;
    auto path = dir / L"frames.bin";
    file.reset(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.value == INVALID_HANDLE_VALUE) return lastError();
    LARGE_INTEGER size{};
    size.QuadPart = sizeof(SharedFrames);
    if (!SetFilePointerEx(file.value, size, nullptr, FILE_BEGIN)) return lastError();
    if (!SetEndOfFile(file.value)) return lastError();
    return S_OK;
}

static void testChannel(const std::filesystem::path& dir) {
    FrameChannel writer, reader;
    requireHr(writer.open(dir, true), "open frame channel for writing");
    writer.configure(640, 480, 30);
    std::vector<uint32_t> green(640 * 480, 0xff00ff00u);
    writer.publish(green.data(), 640, 480);
    std::vector<uint32_t> out(640 * 480);
    int w = 0, h = 0;
    require(writer.copy(out.data(), out.size(), w, h) && w == 640 && h == 480, "writer reads its own frame");
    require(out[100] == 0xff00ff00u, "channel preserves pixels");

    requireHr(reader.open(dir, false), "open frame channel read-only");
    int rw = 0, rh = 0, rfps = 0;
    reader.profile(rw, rh, rfps);
    require(rw == 640 && rh == 480 && rfps == 30, "profile follows publisher");
    require(reader.copy(out.data(), out.size(), w, h) && out[100] == 0xff00ff00u, "second mapping sees frame");

    std::vector<uint32_t> red(640 * 480, 0xff0000ffu);
    writer.publish(red.data(), 640, 480);
    require(reader.copy(out.data(), out.size(), w, h) && out[100] == 0xff0000ffu, "latest frame replaces previous");
}

static void testMissingFrames(const std::filesystem::path& dir) {
    auto folder = dir / L"litecam-missing-frames";
    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
    std::filesystem::create_directories(folder, ec);
    auto copy = folder / L"LiteCamSource.dll";
    if (!CopyFileW((dir / L"LiteCamSource.dll").c_str(), copy.c_str(), FALSE)) {
        require(false, "copy source DLL for missing-frame test");
        return;
    }
    HMODULE module = LoadLibraryW(copy.c_str());
    require(module != nullptr, "load source DLL without frames.bin");
    if (module) {
        auto getClass = reinterpret_cast<HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**)>(
            GetProcAddress(module, "DllGetClassObject"));
        HRESULT hr = E_FAIL;
        if (getClass) {
            ComPtr<IClassFactory> factory;
            hr = getClass(LiteCamClsid, IID_PPV_ARGS(&factory));
            ComPtr<IMFActivate> activate;
            if (SUCCEEDED(hr)) hr = factory->CreateInstance(nullptr, IID_PPV_ARGS(&activate));
            ComPtr<IMFMediaSource> source;
            if (SUCCEEDED(hr)) hr = activate->ActivateObject(IID_PPV_ARGS(&source));
        activate.Reset(); // Frame Server releases the activation after handing over the source.
            if (source) source->Shutdown();
            require(FAILED(hr), "source activation fails when frames.bin is missing");
        } else {
            require(false, "missing-frame source exports DllGetClassObject");
        }
        FreeLibrary(module);
    }
    std::filesystem::remove_all(folder, ec);
}

static void testFitFrame() {
    require(validProfile(1920,1080,60) && validProfile(3840,2160,15), "accept Full HD 60 and 4K output profiles");
    require(!validProfile(1920,1080,45) && !validProfile(800,600,30), "reject unsupported output profiles");
    std::vector<uint32_t> input(64 * 48, 0xff0000ffu); // opaque red in BGRA order
    std::vector<uint32_t> output(160 * 90);
    requireHr(fitFrame(reinterpret_cast<const BYTE*>(input.data()), 64, 48, 64 * 4, false, 0, false,
        output.data(), 160, 90), "fitFrame letterboxes");
    require(output[0] == 0xff000000u, "letterbox is black");
    require((output[45 * 160 + 80] & 0x00ffffffu) == 0x000000ffu, "fitFrame keeps centre colour");
}

static void testNv12Conversion() {
    bool allMatch = true;
    for (int w : {640, 720, 1280, 1920, 642}) {
        const int h = 6, pitch = w;
        std::vector<uint32_t> pixels(size_t(w) * h);
        uint32_t state = 0x12345678u;
        for (auto& p : pixels) {
            state = state * 1664525u + 1013904223u;
            p = 0xff000000u | (state >> 8 & 0x00ffffffu);
        }
        std::vector<BYTE> yRef(size_t(pitch) * h), uvRef(size_t(pitch) * (h / 2));
        std::vector<BYTE> ySimd(yRef.size()), uvSimd(uvRef.size());
        convertNv12Scalar(pixels.data(), w, h, yRef.data(), uvRef.data(), pitch);
        convertNv12(pixels.data(), w, h, ySimd.data(), uvSimd.data(), pitch);
        if (yRef != ySimd || uvRef != uvSimd) allMatch = false;
    }
    require(allMatch, "SSE2 NV12 conversion matches scalar reference");
}

static void testFastFitFramePaths() {
    // 4x4 source into 8x8: exact 1:1 two-times nearest scaling with white alpha.
    std::vector<uint32_t> input(16);
    for (int i = 0; i < 16; ++i) input[i] = 0x00112233u + uint32_t(i) * 0x00010101u;
    std::vector<uint32_t> out(64);
    requireHr(fitFrame(reinterpret_cast<const BYTE*>(input.data()), 4, 4, 16, false, 0, false, out.data(), 8, 8), "fitFrame scales up");
    bool scaled = true;
    for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
        const uint32_t expect = input[(y / 2) * 4 + (x / 2)] | 0xff000000u;
        if (out[y * 8 + x] != expect) scaled = false;
    }
    require(scaled, "fitFrame scaled pixels match nearest neighbour");

    // 4x4 source into 8x4: pillarbox, including the fast 1:1 copy path.
    std::vector<uint32_t> pillar(32);
    requireHr(fitFrame(reinterpret_cast<const BYTE*>(input.data()), 4, 4, 16, false, 0, false, pillar.data(), 8, 4), "fitFrame pillarboxes");
    require(pillar[0] == 0xff000000u && pillar[7] == 0xff000000u, "fitFrame draws side bars");
    require(pillar[2] == input[0] && pillar[5] == input[3] && pillar[8 + 5] == input[7], "fitFrame copies centre rows");

    // Horizontal mirror in the 1:1 path.
    requireHr(fitFrame(reinterpret_cast<const BYTE*>(input.data()), 4, 4, 16, false, 0, true, pillar.data(), 8, 4), "fitFrame mirrors");
    require(pillar[2] == (input[3] | 0xff000000u) && pillar[5] == (input[0] | 0xff000000u), "fitFrame mirror reverses rows");

    // RGBA browser input swaps to BGRA with opaque alpha (SIMD fast path and a scalar tail).
    std::vector<uint32_t> rgba(16, 0x80102030u); // memory R=30 G=20 B=10
    std::vector<uint32_t> rgbaOut(16);
    requireHr(fitFrame(reinterpret_cast<const BYTE*>(rgba.data()), 4, 4, 16, true, 0, false, rgbaOut.data(), 4, 4), "fitFrame converts RGBA");
    require(rgbaOut[5] == 0xff302010u, "fitFrame RGBA produces BGRA");
    std::vector<uint32_t> rgbaWide(6 * 2, 0x80102030u + 0x00010101u);
    std::vector<uint32_t> rgbaWideOut(6 * 2);
    requireHr(fitFrame(reinterpret_cast<const BYTE*>(rgbaWide.data()), 6, 2, 24, true, 0, false, rgbaWideOut.data(), 6, 2), "fitFrame converts RGBA with scalar tail");
    require(rgbaWideOut[5] == 0xff312111u && rgbaWideOut[11] == 0xff312111u, "fitFrame RGBA tail matches");

    // 90 degree rotation preserves size swap and colour.
    std::vector<uint32_t> rotated(16);
    requireHr(fitFrame(reinterpret_cast<const BYTE*>(input.data()), 4, 4, 16, false, 90, false, rotated.data(), 4, 4), "fitFrame rotates 90 degrees");
    require(rotated[0] == (input[12] | 0xff000000u) && rotated[15] == (input[3] | 0xff000000u), "fitFrame rotation maps corners");
}

struct BridgeApi {
    HMODULE module = nullptr;
    HRESULT (*open)(int, int, int) = nullptr;
    HRESULT (*publish)(const void*, int, int, int, int, int, int) = nullptr;
    HRESULT (*play)(const wchar_t*, int, int, int) = nullptr;
    HRESULT (*playDevice)(const wchar_t*, int, int) = nullptr;
    int (*deviceCount)() = nullptr;
    HRESULT (*stopPlayer)() = nullptr;
    HRESULT (*close)() = nullptr;
    HRESULT (*copyLatest)(void*, int) = nullptr;
    HRESULT (*status)(int64_t*, int*) = nullptr;
    bool load() {
        module = LoadLibraryW(L"LiteCamBridge.dll");
        if (!module) return false;
        open = reinterpret_cast<decltype(open)>(GetProcAddress(module, "LC_Open"));
        publish = reinterpret_cast<decltype(publish)>(GetProcAddress(module, "LC_Publish"));
        play = reinterpret_cast<decltype(play)>(GetProcAddress(module, "LC_Play"));
        playDevice = reinterpret_cast<decltype(playDevice)>(GetProcAddress(module, "LC_PlayDevice"));
        deviceCount = reinterpret_cast<decltype(deviceCount)>(GetProcAddress(module, "LC_DeviceCount"));
        stopPlayer = reinterpret_cast<decltype(stopPlayer)>(GetProcAddress(module, "LC_StopPlayer"));
        close = reinterpret_cast<decltype(close)>(GetProcAddress(module, "LC_Close"));
        copyLatest = reinterpret_cast<decltype(copyLatest)>(GetProcAddress(module, "LC_CopyLatest"));
        status = reinterpret_cast<decltype(status)>(GetProcAddress(module, "LC_Status"));
        return open && publish && play && stopPlayer && close && copyLatest && status && playDevice && deviceCount;
    }
    ~BridgeApi() { if (module) FreeLibrary(module); }
};

static bool allBlack(const std::vector<uint32_t>& pixels) {
    for (uint32_t p : pixels) if (p & 0x00ffffffu) return false;
    return true;
}

static std::filesystem::path findTestVideo() {
    wchar_t value[32768];
    DWORD n = GetEnvironmentVariableW(L"LITECAM_TEST_VIDEO", value, static_cast<DWORD>(std::size(value)));
    if (n && n < std::size(value)) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(value, ec)) return value;
    }
    // Windows 11 ships this 4-second H.264 sample; it exercises a real decoder,
    // hardware path and loop seeking rather than a synthetic container.
    const wchar_t* candidates[] = {
        L"C:\\Windows\\SystemApps\\Microsoft.Windows.CloudExperienceHost_cw5n1h2txyewy\\media\\oobe-intro.mp4",
    };
    std::error_code ec;
    for (auto candidate : candidates)
        if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
    return {};
}

static void testFourKSource(const std::filesystem::path& dir) {
    FrameChannel writer;
    requireHr(writer.open(dir, true), "open 4K frame channel");
    writer.configure(3840, 2160, 30);
    std::vector<uint32_t> frame(3840u * 2160u, 0xff0000ffu); // BGR memory: blue=ff, red=00
    writer.publish(frame.data(), 3840, 2160);
    HMODULE sourceModule = LoadLibraryW(L"LiteCamSource.dll");
    require(sourceModule != nullptr, "load source DLL for 4K reader");
    if (sourceModule) {
        auto getClass = reinterpret_cast<HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**)>(GetProcAddress(sourceModule, "DllGetClassObject"));
        ComPtr<IClassFactory> factory; ComPtr<IMFActivate> activate; ComPtr<IMFMediaSource> source;
        HRESULT hr = getClass ? getClass(LiteCamClsid, IID_PPV_ARGS(&factory)) : E_FAIL;
        if (SUCCEEDED(hr)) hr = factory->CreateInstance(nullptr, IID_PPV_ARGS(&activate));
        if (SUCCEEDED(hr)) hr = activate->ActivateObject(IID_PPV_ARGS(&source));
        activate.Reset(); // Frame Server releases the activation after handing over the source.
        ComPtr<IMFSourceReader> reader;
        if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromMediaSource(source.Get(), nullptr, &reader);
        ComPtr<IMFMediaType> type;
        if (SUCCEEDED(hr)) hr = MFCreateMediaType(&type);
        if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (SUCCEEDED(hr)) hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type.Get());
        bool found = false;
        if (SUCCEEDED(hr)) {
            auto end = GetTickCount64() + 5000;
            while (!found && GetTickCount64() < end) {
                DWORD flags = 0; ComPtr<IMFSample> sample;
                hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, nullptr, &sample);
                if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
                if (!sample) continue;
                ComPtr<IMFMediaBuffer> buffer;
                if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
                BYTE* data = nullptr; DWORD size = 0;
                if (FAILED(buffer->Lock(&data, nullptr, &size))) continue;
                if (size >= 3840u * 2160u * 4) {
                    const BYTE* centre = data + (1080u * 3840u + 1920u) * 4;
                    found = centre[0] == 0xff && centre[1] == 0 && centre[2] == 0;
                }
                buffer->Unlock();
            }
        }
        require(found, "4K source reader receives a 3840x2160 frame");
        reader.Reset(); activate.Reset(); source.Reset(); factory.Reset();
        FreeLibrary(sourceModule);
    }
    writer.close();
}

static void readSourceFrame() {
    HMODULE sourceModule = LoadLibraryW(L"LiteCamSource.dll");
    require(sourceModule != nullptr, "load LiteCamSource.dll directly");
    if (!sourceModule) return;
    require(GetProcAddress(sourceModule, "DllRegisterServer") != nullptr, "source exports DllRegisterServer");
    require(GetProcAddress(sourceModule, "DllUnregisterServer") != nullptr, "source exports DllUnregisterServer");
    auto getClass = reinterpret_cast<HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**)>(
        GetProcAddress(sourceModule, "DllGetClassObject"));
    require(getClass != nullptr, "source exports DllGetClassObject");
    if (!getClass) { FreeLibrary(sourceModule); return; }
    HRESULT hr = E_FAIL;
    {
        ComPtr<IClassFactory> factory;
        hr = getClass(LiteCamClsid, IID_PPV_ARGS(&factory));
        ComPtr<IMFActivate> activate;
        if (SUCCEEDED(hr)) hr = factory->CreateInstance(nullptr, IID_PPV_ARGS(&activate));
        ComPtr<IMFMediaSource> source;
        if (SUCCEEDED(hr)) hr = activate->ActivateObject(IID_PPV_ARGS(&source));
        activate.Reset(); // Frame Server releases the activation after handing over the source.
        ComPtr<IMFSourceReader> reader;
        if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromMediaSource(source.Get(), nullptr, &reader);
        ComPtr<IMFMediaType> type;
        if (SUCCEEDED(hr)) hr = MFCreateMediaType(&type);
        if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (SUCCEEDED(hr)) hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type.Get());
        requireHr(hr, "activate media source and negotiate RGB32");
        if (SUCCEEDED(hr)) {
            bool found = false;
            auto end = GetTickCount64() + 3000;
            int attempts = 0;
            while (!found && GetTickCount64() < end) {
                DWORD flags = 0;
                ComPtr<IMFSample> sample;
                hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, nullptr, &sample);
                ++attempts;
                if (FAILED(hr)) { std::printf("  ReadSample hr=0x%08lx\n", hr); break; }
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { std::printf("  end of stream\n"); break; }
                if (!sample) continue;
                ComPtr<IMFMediaBuffer> buffer;
                if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
                BYTE* data = nullptr; DWORD size = 0;
                if (FAILED(buffer->Lock(&data, nullptr, &size))) continue;
                if (size >= 640 * 480 * 4) {
                    const BYTE* centre = data + (240 * 640 + 320) * 4;
                    found = centre[2] == 0x0a && centre[1] == 0xc8 && centre[0] == 0x1e;
                    if (!found && attempts <= 3)
                        std::printf("  frame size=%lu centre=%02x%02x%02x%02x flags=%lu\n",
                            size, centre[0], centre[1], centre[2], centre[3], flags);
                }
                buffer->Unlock();
            }
            require(found, "source reader receives published frame");
        }
        if (source) source->Shutdown();
        reader.Reset();
        activate.Reset();
        source.Reset();
        factory.Reset();
    }
    FreeLibrary(sourceModule);
}

int wmain() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    std::printf("stage: start\n");
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) || FAILED(MFStartup(MF_VERSION))) {
        std::printf("FAIL initialise Media Foundation\n");
        return 1;
    }
    auto dir = moduleDirectory();
    std::wprintf(L"stage: module dir %ls\n", dir.c_str());
    _wputenv_s(L"LITECAM_FRAMES_DIR", dir.c_str());
    _wputenv_s(L"LITECAM_NO_VCAM", L"1");
    requireHr(provisionFrames(dir), "provision frames.bin beside source DLL");

    testChannel(dir);
    testMissingFrames(dir);
    testFitFrame();
    testFastFitFramePaths();
    testNv12Conversion();
    std::printf("stage: bridge\n");

    BridgeApi api;
    bool loaded = api.load();
    require(loaded, "load LiteCamBridge.dll exports");
    if (loaded) {
        requireHr(api.open(640, 480, 30), "open bridge 640x480x30");
        require(api.deviceCount() >= 0, "enumerate video capture devices");
        require(FAILED(api.playDevice(L"Z:\\definitely-missing-camera", 0, 0)), "reject missing camera device");
        std::vector<uint32_t> rgba(640 * 480, 0);
        for (auto& p : rgba) p = 0xff1ec80au; // memory bytes R=10, G=200, B=30, A=255
        requireHr(api.publish(rgba.data(), 640, 480, 640 * 4, 1, 0, 0), "publish browser-style RGBA frame");
        std::vector<uint32_t> copied(640 * 480);
        requireHr(api.copyLatest(copied.data(), static_cast<int>(copied.size() * 4)), "copy latest frame for preview");
        require(!allBlack(copied), "preview is not black");
        std::printf("stage: source reader\n");
        readSourceFrame();

        auto video = findTestVideo();
        require(!video.empty(), "find a real H.264 sample video");
        if (!video.empty()) {
            std::wprintf(L"stage: play %ls\n", video.c_str());
            requireHr(api.play(video.c_str(), 1, 0, 0), "open video player");
            std::this_thread::sleep_for(std::chrono::milliseconds(5200));
            int64_t frames = 0; int state = 0;
            api.status(&frames, &state);
            require(frames >= 80, "video loops and publishes frames");
            require(state == 1 || state == 2, "player reports running or ended");
        }
        requireHr(api.stopPlayer(), "stop video player");
        requireHr(api.copyLatest(copied.data(), static_cast<int>(copied.size() * 4)), "copy after stop");
        require(allBlack(copied), "stop clears the last frame");
        int64_t stoppedFrames = 0; int stoppedState = -1;
        api.status(&stoppedFrames, &stoppedState);
        require(stoppedState == 0, "player reports stopped");
        requireHr(api.close(), "close bridge");
        testFourKSource(dir);
        require(FAILED(api.play(L"Z:\\definitely-missing.mp4", 0, 0, 0)), "reject missing video file");
    }

    std::error_code ignored;
    std::filesystem::remove(dir / L"litecam-native-test.mp4", ignored);
    MFShutdown();
    CoUninitialize();
    if (failures) { std::printf("%d native checks failed\n", failures); return 1; }
    std::printf("All native checks passed\n");
    return 0;
}
