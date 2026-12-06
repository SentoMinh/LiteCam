#pragma once
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mfvirtualcamera.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

using Microsoft::WRL::ComPtr;
#define LC_TRY(expr) do { const HRESULT lcResult = (expr); if (FAILED(lcResult)) return lcResult; } while (false)
inline constexpr CLSID LiteCamClsid = {0x595169c8,0x9647,0x47da,{0xa2,0xdf,0x13,0x79,0xfd,0xaf,0x83,0x47}};
inline constexpr wchar_t LiteCamId[] = L"{595169C8-9647-47DA-A2DF-1379FDAF8347}";
inline bool validProfile(int w, int h, int fps) {
    return ((w == 640 && h == 480) || (w == 1280 && h == 720) ||
            (w == 1920 && h == 1080) || (w == 3840 && h == 2160)) && (fps == 15 || fps == 30 || fps == 60);
}
inline bool validRotation(int r) { return r == 0 || r == 90 || r == 180 || r == 270; }
struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { reset(); }
    void reset(HANDLE v = nullptr) {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = v;
    }
};
inline HRESULT lastError() { return HRESULT_FROM_WIN32(GetLastError()); }
