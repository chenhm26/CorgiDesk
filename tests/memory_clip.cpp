#include "windows_clip.hpp"
#include "native_image.hpp"
#include <shlobj.h>
#include <cstring>

// Linked only into clipboard_fixture. The UI test never touches the user's
// clipboard or requires stealing foreground focus from another application.
namespace fit {
static std::string contents;

bool openWindowsFolder(HWND owner, const std::wstring& path) {
    wchar_t local[MAX_PATH];
    auto n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, std::size(local));
    if (!n || n >= std::size(local) || path != std::wstring(local) + L"\\save\\") return false;
    constexpr auto opened = L"CorgiDeskTestOpenedFolder";
    auto count = reinterpret_cast<UINT_PTR>(GetPropW(owner, opened));
    return SetPropW(owner, opened, reinterpret_cast<HANDLE>(count + 1)) != FALSE;
}

DWORD clipboardSequence(HWND owner) {
    return GetPropW(owner, L"CorgiDeskTestSequence") ? 1 : 0;
}

ClipCode writeWindowsFiles(HWND owner, DWORD sequence, const std::vector<std::wstring>& paths) {
    if (clipboardSequence(owner) != sequence) return ClipCode::Changed;
    for (const auto& path : paths)
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return ClipCode::Failed;
    SetPropW(owner, L"CorgiDeskTestPublished", reinterpret_cast<HANDLE>(paths.size()));
    return ClipCode::File;
}

void releaseWindowsFiles(HWND owner) {
    RemovePropW(owner, L"CorgiDeskTestPublished");
}

bool clipboardFocus(HWND owner) {
    bool active = !GetPropW(owner, L"CorgiDeskTestInactive");
    SetPropW(owner, L"CorgiDeskTestFocusChecked", reinterpret_cast<HANDLE>(1));
    return active;
}

bool hasWindowsFiles(HWND owner) {
    return GetPropW(owner, L"CorgiDeskTestFiles") != nullptr;
}

bool hasWindowsScreenshot(HWND owner) {
    return GetPropW(owner, L"CorgiDeskTestImage") && !GetPropW(owner, L"CorgiDeskTestMixed");
}

std::string readWindowsImage(HWND owner, DWORD expectedSequence) {
    if (expectedSequence != clipboardSequence(owner)) throw ClipCode::Changed;
    if (!GetPropW(owner, L"CorgiDeskTestImage")) throw ClipCode::Empty;
    SetPropW(owner, L"CorgiDeskTestImageRead", reinterpret_cast<HANDLE>(1));
    if (RemovePropW(owner, L"CorgiDeskTestSwitchDuringRead")) {
        // A delayed clipboard provider can dispatch messages before it returns.
        SendMessageW(owner, WM_KILLFOCUS, 0, 0);
        SendMessageW(owner, WM_SETFOCUS, 0, 0);
    }
    DWORD pixels[]{0x123456, 0xff0000, 0x00ff00, 0x0000ff};
    auto image = CreateBitmap(2, 2, 1, 32, pixels);
    try {
        auto png = encodeBitmap(image);
        DeleteObject(image);
        return png;
    } catch (...) {
        DeleteObject(image);
        throw;
    }
}

std::vector<std::wstring> readWindowsFiles(HWND owner) {
    if (!hasWindowsFiles(owner)) throw ClipCode::Empty;
    wchar_t local[1024]{};
    auto n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, std::size(local));
    if (!n || n >= std::size(local)) throw ClipCode::Invalid;
    if (GetPropW(owner, L"CorgiDeskTestDocuments"))
        return {std::wstring(local) + L"\\Project.pdf", std::wstring(local) + L"\\Project (1).pdf",
                std::wstring(local) + L"\\Notes.pdf"};
    std::vector<std::wstring> paths{std::wstring(local) + L"\\one file.bin", std::wstring(local) + L"\\文件.txt"};
    if (GetPropW(owner, L"CorgiDeskTestDuplicate")) paths[1] = std::wstring(local) + L"\\sub\\one file.bin";
    if (GetPropW(owner, L"CorgiDeskTestNumbered")) paths.push_back(std::wstring(local) + L"\\one file (2).bin");
    if (GetPropW(owner, L"CorgiDeskTestFolder")) paths[1] = std::wstring(local) + L"\\资料";
    if (!RemovePropW(owner, L"CorgiDeskTestDrop")) return paths;

    // Post the same paths as a shell drop from inside the fixture. No cross-process handles.
    std::wstring names;
    for (auto& path : paths) names += path + L'\0';
    size_t bytes = (names.size() + 1) * sizeof(wchar_t);
    auto memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + bytes);
    auto drop = static_cast<DROPFILES*>(GlobalLock(memory));
    if (!drop) throw ClipCode::Failed;
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    RECT area{};
    GetClientRect(owner, &area);
    drop->pt = {area.right / 2, area.bottom / 2};
    if (auto x = RemovePropW(owner, L"CorgiDeskTestDropX")) drop->pt.x = LONG(INT_PTR(x));
    if (auto y = RemovePropW(owner, L"CorgiDeskTestDropY")) drop->pt.y = LONG(INT_PTR(y));
    std::memcpy(drop + 1, names.c_str(), bytes);
    GlobalUnlock(memory);
    // Keep a separate source active until the viewer has received WM_DROPFILES.
    HWND source = nullptr;
    if (RemovePropW(owner, L"CorgiDeskTestDropInactive")) {
        source = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, -100, -100,
                                 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        ShowWindow(source, SW_SHOWNOACTIVATE);
        SetActiveWindow(source);
        if (source && GetActiveWindow() == source)
            SetPropW(owner, L"CorgiDeskTestSourceActive", reinterpret_cast<HANDLE>(1));
    }
    bool posted = PostMessageW(owner, WM_DROPFILES, reinterpret_cast<WPARAM>(memory), 0);
    if (source) PostMessageW(source, WM_CLOSE, 0, 0);
    if (!posted) {
        GlobalFree(memory);
        throw ClipCode::Failed;
    }
    return {};
}

ClipResult readWindowsText(HWND owner, bool textOnly) {
    if (textOnly && (hasWindowsFiles(owner) || hasWindowsScreenshot(owner))) return {ClipCode::NeedsTransfer};
    return checkedText(contents);
}

ClipCode writeWindowsText(HWND owner, DWORD, const std::string& text) {
    contents = text;
    SetPropW(owner, L"CorgiDeskTestCopied", reinterpret_cast<HANDLE>(1));
    return ClipCode::Text;
}
} // namespace fit
