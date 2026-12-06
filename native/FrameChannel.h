#pragma once
#include "Common.h"
#include <filesystem>

constexpr size_t MaxPixels = 3840 * 2160;
constexpr ULONGLONG StaleMs = 1500;
struct FrameSlot {
    alignas(8) volatile LONG64 sequence;
    ULONGLONG updated;
    int width, height;
    uint32_t pixels[MaxPixels];
};
struct SharedFrames {
    volatile LONG current;
    int width, height, fps;
    FrameSlot slots[2];
};
// The installer provisions this exact byte size; NativeTests verifies the layout.
static_assert(sizeof(SharedFrames) == 66355264, "update install-camera.ps1 frame size");

// The installer provisions this fixed-size file beside the registered DLL. Only its
// data is writable by the publishing user. Frame Server maps it read-only in session 0.
class FrameChannel {
    Handle file_, section_;
    SharedFrames* data_ = nullptr;
public:
    ~FrameChannel() { close(); }
    void close() {
        if (data_) UnmapViewOfFile(data_);
        data_ = nullptr; section_.reset(); file_.reset();
    }
    HRESULT open(const std::filesystem::path& directory, bool writer) {
        close();
        auto path = directory / L"frames.bin";
        file_.reset(CreateFileW(path.c_str(), GENERIC_READ | (writer ? GENERIC_WRITE : 0),
            FILE_SHARE_READ | (writer ? 0 : FILE_SHARE_WRITE), nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (file_.value == INVALID_HANDLE_VALUE) return lastError();
        FILE_ATTRIBUTE_TAG_INFO info{};
        if (!GetFileInformationByHandleEx(file_.value, FileAttributeTagInfo, &info, sizeof(info))) return lastError();
        if (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return E_ACCESSDENIED;
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file_.value, &size)) return lastError();
        if (size.QuadPart < sizeof(SharedFrames)) return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        section_.reset(CreateFileMappingW(file_.value, nullptr, writer ? PAGE_READWRITE : PAGE_READONLY, 0,
            static_cast<DWORD>(sizeof(SharedFrames)), nullptr));
        if (!section_.value) return lastError();
        data_ = static_cast<SharedFrames*>(MapViewOfFile(section_.value, writer ? FILE_MAP_WRITE : FILE_MAP_READ, 0, 0, sizeof(SharedFrames)));
        return data_ ? S_OK : lastError();
    }
    void configure(int w, int h, int fps) {
        clear();
        data_->width = w; data_->height = h; data_->fps = fps;
    }
    void profile(int& w, int& h, int& fps) const {
        if (!data_) return;
        const int pw = data_->width, ph = data_->height, pf = data_->fps;
        if (validProfile(pw,ph,pf)) { w = pw; h = ph; fps = pf; }
    }
    void clear() {
        if (!data_) return;
        InterlockedExchange(&data_->current, -1);
        for (auto& slot : data_->slots) {
            InterlockedExchange64(&slot.sequence, 1);
            slot.updated = 0;
            SecureZeroMemory(slot.pixels,sizeof(slot.pixels));
            InterlockedExchange64(&slot.sequence, 0);
        }
    }
    void publish(const uint32_t* pixels, int w, int h) {
        const int index = data_->current == 0 ? 1 : 0;
        auto& slot = data_->slots[index];
        InterlockedIncrement64(&slot.sequence);
        slot.width = w; slot.height = h; slot.updated = GetTickCount64();
        std::memcpy(slot.pixels, pixels, size_t(w)*h*4);
        InterlockedIncrement64(&slot.sequence);
        InterlockedExchange(&data_->current, index);
    }
    bool copy(uint32_t* pixels, size_t capacityPixels, int& w, int& h) const {
        if (!data_) return false;
        for (int retry = 0; retry < 2; ++retry) {
            const LONG index = data_->current;
            if (index < 0 || index > 1) return false;
            MemoryBarrier();
            auto& slot = data_->slots[index];
            const LONG64 before = slot.sequence;
            MemoryBarrier();
            if ((before & 1) || before == 0) continue;
            const int sw = slot.width, sh = slot.height;
            if (!validProfile(sw,sh,30) || size_t(sw)*sh > capacityPixels ||
                GetTickCount64() - slot.updated > StaleMs) return false;
            std::memcpy(pixels, slot.pixels, size_t(sw)*sh*4);
            MemoryBarrier();
            if (before == slot.sequence && data_->current >= 0) { w = sw; h = sh; return true; }
        }
        return false;
    }
};
