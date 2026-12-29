#include "windows_clip.hpp"
#include "native_image.hpp"
#include "transfer_paths.hpp"

#include <cstring>
#include <shlobj.h>

namespace fit {

bool openWindowsFolder(HWND owner, const std::wstring& path) {
    return reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

namespace {
struct ClipboardLock {
    explicit ClipboardLock(HWND owner) : open(OpenClipboard(owner) != FALSE) {}
    ~ClipboardLock() { if (open) CloseClipboard(); }
    bool open;
};

// SetClipboardData takes ownership only on success.
struct ClipboardBuffer {
    explicit ClipboardBuffer(size_t bytes) : memory(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes)) {}
    ~ClipboardBuffer() { if (memory) GlobalFree(memory); }
    ClipboardBuffer(const ClipboardBuffer&) = delete;
    ClipboardBuffer& operator=(const ClipboardBuffer&) = delete;
    bool publish(UINT format) {
        if (!SetClipboardData(format, memory)) return false;
        memory = nullptr;
        return true;
    }
    HGLOBAL memory;
};
} // namespace

DWORD clipboardSequence(HWND) { return GetClipboardSequenceNumber(); }

ClipCode writeWindowsFiles(HWND owner, DWORD expectedSequence, const std::vector<std::wstring>& paths) {
    if (paths.empty() || paths.size() > fileCountLimit) return ClipCode::InvalidFile;
    std::wstring names;
    for (auto& path : paths) {
        if (path.empty() || path.size() >= 32768 || path.find(L'\0') != path.npos)
            return ClipCode::InvalidFile;
        names += path;
        names += L'\0';
    }
    size_t bytes = (names.size() + 1) * sizeof(wchar_t);
    ClipboardBuffer files(sizeof(DROPFILES) + bytes);
    auto drop = static_cast<DROPFILES*>(GlobalLock(files.memory));
    if (!drop) return ClipCode::Failed;
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    std::memcpy(drop + 1, names.c_str(), bytes);
    GlobalUnlock(files.memory);

    UINT preferred = RegisterClipboardFormatW(L"Preferred DropEffect");
    ClipboardBuffer effect(sizeof(DWORD));
    auto value = static_cast<DWORD*>(GlobalLock(effect.memory));
    if (!value) return ClipCode::Failed;
    *value = DROPEFFECT_COPY;
    GlobalUnlock(effect.memory);

    ClipboardLock lock(owner);
    if (!lock.open) return ClipCode::Busy;
    if (GetClipboardSequenceNumber() != expectedSequence) return ClipCode::Changed;
    if (!EmptyClipboard() || !files.publish(CF_HDROP)) return ClipCode::Failed;
    if (preferred) effect.publish(preferred);
    return ClipCode::File;
}

void releaseWindowsFiles(HWND owner) {
    ClipboardLock lock(owner);
    if (lock.open && GetClipboardOwner() == owner && IsClipboardFormatAvailable(CF_HDROP))
        EmptyClipboard();
}

bool clipboardFocus(HWND owner) {
    return GetForegroundWindow() == owner && GetFocus() == owner;
}

bool hasWindowsFiles(HWND) {
    return IsClipboardFormatAvailable(CF_HDROP);
}

bool hasWindowsScreenshot(HWND owner) {
    // A spreadsheet selection may expose both text and a rendered bitmap.
    return !hasWindowsFiles(owner) && !IsClipboardFormatAvailable(CF_UNICODETEXT) &&
           !IsClipboardFormatAvailable(CF_TEXT) && IsClipboardFormatAvailable(CF_BITMAP);
}

std::string readWindowsImage(HWND owner, DWORD expectedSequence) {
    ClipboardLock lock(owner);
    if (!lock.open) throw ClipCode::Busy;
    if (clipboardSequence(owner) != expectedSequence) throw ClipCode::Changed;
    auto source = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
    if (!source) throw ClipCode::Empty;
    return encodeBitmap(source);
}

std::vector<std::wstring> readWindowsFiles(HWND owner) {
    ClipboardLock lock(owner);
    if (!lock.open) throw ClipCode::Busy;
    return droppedPaths(static_cast<HDROP>(GetClipboardData(CF_HDROP)));
}

ClipResult readWindowsText(HWND owner, bool textOnly) {
    ClipboardLock lock(owner);
    if (!lock.open) return {ClipCode::Busy};
    if (textOnly && (hasWindowsFiles(owner) || hasWindowsScreenshot(owner))) return {ClipCode::NeedsTransfer};
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return {ClipCode::Empty};
    auto memory = GetClipboardData(CF_UNICODETEXT);
    if (!memory) return {ClipCode::Empty};
    size_t capacity = GlobalSize(memory) / sizeof(wchar_t);
    auto start = static_cast<const wchar_t*>(GlobalLock(memory));
    if (!start) return {ClipCode::Busy};
    size_t limit = std::min(capacity, clipLimit + 1);
    auto end = std::find(start, start + limit, L'\0');
    auto value = end == start + limit
        ? ClipResult{capacity > clipLimit ? ClipCode::TooLarge : ClipCode::Invalid}
        : fromWindows(std::wstring_view(start, end - start));
    GlobalUnlock(memory);
    return value;
}

ClipCode writeWindowsText(HWND owner, DWORD expectedSequence, const std::string& text) {
    auto checked = checkedText(text);
    if (checked.code != ClipCode::Text) return checked.code;
    auto wide = toWindows(checked.text);
    if (wide.empty()) return ClipCode::Invalid;
    ClipboardLock lock(owner);
    if (!lock.open) return ClipCode::Busy;
    if (GetClipboardSequenceNumber() != expectedSequence) return ClipCode::Changed;
    size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
    ClipboardBuffer buffer(bytes);
    void* data = GlobalLock(buffer.memory);
    if (data) {
        std::memcpy(data, wide.c_str(), bytes);
        GlobalUnlock(buffer.memory);
        if (EmptyClipboard() && buffer.publish(CF_UNICODETEXT)) return ClipCode::Text;
    }
    return ClipCode::Busy;
}

} // namespace fit
