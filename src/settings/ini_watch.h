// Dead Space 2 United by Richard Hafer.
#pragma once
#include <windows.h>

namespace settings_ini {
class Watch {
public:
    void Start(const char* path) { known_ = Read(path, stamp_); }

    // 0.1.3.399: true when the file is as last seen (no write since). A writer that applies its
    // own change can call this before writing and Start after it, so its write is not taken for
    // news and the next Changed does not set off a reload of everything.
    bool Same(const char* path) const {
        WIN32_FILE_ATTRIBUTE_DATA current{};
        if (!known_ || !*path || !Read(path, current)) return false;
        return CompareFileTime(&current.ftLastWriteTime, &stamp_.ftLastWriteTime) == 0 &&
               CompareFileTime(&current.ftCreationTime, &stamp_.ftCreationTime) == 0 &&
               current.nFileSizeLow == stamp_.nFileSizeLow && current.nFileSizeHigh == stamp_.nFileSizeHigh;
    }

    // Call from the owning runtime thread. Missing or inaccessible files keep
    // the current settings. An initial save can create the file.
    bool Changed(const char* path, DWORD now) {
        if (!*path || now - checkedAt_ < 1000) return false;
        checkedAt_ = now;
        WIN32_FILE_ATTRIBUTE_DATA current{};
        if (!Read(path, current)) return false;
        const bool changed = !known_ ||
            CompareFileTime(&current.ftLastWriteTime, &stamp_.ftLastWriteTime) != 0 ||
            CompareFileTime(&current.ftCreationTime, &stamp_.ftCreationTime) != 0 ||
            current.nFileSizeLow != stamp_.nFileSizeLow || current.nFileSizeHigh != stamp_.nFileSizeHigh;
        stamp_ = current;
        known_ = true;
        return changed;
    }

private:
    static bool Read(const char* path, WIN32_FILE_ATTRIBUTE_DATA& stamp) {
        return GetFileAttributesExA(path, GetFileExInfoStandard, &stamp) &&
               !(stamp.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    }

    WIN32_FILE_ATTRIBUTE_DATA stamp_{};
    DWORD checkedAt_ = 0;
    bool known_ = false;
};
}  // namespace settings_ini
