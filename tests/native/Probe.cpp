#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
using Microsoft::WRL::ComPtr;
#define CHECK(call) do { HRESULT r = (call); if (FAILED(r)) { std::fwprintf(stderr, L"%hs failed: %08lx\n", #call, r); return r; } } while (0)

HRESULT probe(bool read, int seconds) {
    ComPtr<IMFAttributes> attrs;
    CHECK(MFCreateAttributes(&attrs, 1));
    CHECK(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID));
    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    CHECK(MFEnumDeviceSources(attrs.Get(), &devices, &count));
    ComPtr<IMFActivate> camera;
    for (UINT32 i = 0; i < count; ++i) {
        wchar_t* name = nullptr; UINT32 nameLength=0;
        if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name, &nameLength))) {
            std::wprintf(L"%ls\n", name);
            if (std::wstring(name).starts_with(L"LiteCam")) camera = devices[i];
            CoTaskMemFree(name);
        }
        devices[i]->Release();
    }
    CoTaskMemFree(devices);
    if (!camera) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    if (!read) return S_OK;
    ComPtr<IMFMediaSource> source;
    CHECK(camera->ActivateObject(IID_PPV_ARGS(&source)));
    ComPtr<IMFSourceReader> reader;
    CHECK(MFCreateSourceReaderFromMediaSource(source.Get(), nullptr, &reader));
    ComPtr<IMFMediaType> type;
    CHECK(MFCreateMediaType(&type));
    CHECK(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    CHECK(type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32));
    CHECK(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type.Get()));
    auto end = GetTickCount64() + 1000ull * seconds;
    unsigned frames = 0, dark = 0;
    while (GetTickCount64() < end) {
        ComPtr<IMFSample> sample;
        DWORD flags = 0;
        CHECK(reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, nullptr, &sample));
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!sample) continue;
        ComPtr<IMFMediaBuffer> buffer;
        CHECK(sample->ConvertToContiguousBuffer(&buffer));
        BYTE* data; DWORD size;
        CHECK(buffer->Lock(&data, nullptr, &size));
        bool black = true;
        for (DWORD i = 0; i + 3 < size; i += 4)
            if (data[i] || data[i+1] || data[i+2]) { black = false; break; }
        buffer->Unlock();
        ++frames; dark += black;
    }
    std::wprintf(L"Read %u RGB frames, %u black.\n", frames, dark);
    reader.Reset();
    source->Shutdown();
    return frames ? S_OK : E_FAIL;
}

int wmain(int argc, wchar_t** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) || FAILED(MFStartup(MF_VERSION))) return 1;
    HRESULT hr = probe(argc > 1, argc > 1 ? _wtoi(argv[1]) : 0);
    MFShutdown(); CoUninitialize();
    std::wprintf(L"Probe HRESULT 0x%08lx\n", hr);
    return FAILED(hr) ? 1 : 0;
}