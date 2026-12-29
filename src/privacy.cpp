#include "window.hpp"
#include "dialog.hpp"

#include <richedit.h>
#include <uxtheme.h>

namespace fit {
namespace {

// The portable executable must be able to show the same notice offline on its own.
std::wstring readNotice(int id) {
    auto module = GetModuleHandleW(nullptr);
    auto resource = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!resource) return {};
    auto bytes = static_cast<const char*>(LockResource(LoadResource(module, resource)));
    int size = int(SizeofResource(module, resource));
    if (!bytes || size <= 0) return {};
    std::wstring decoded(size, L'\0');
    decoded.resize(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, size, decoded.data(), size));
    std::wstring text;
    for (wchar_t ch : decoded) {
        if (ch == L'\r') continue;
        if (ch == L'\n') text += L'\r';
        text += ch;
    }
    return text;
}

struct License {
    int resource;
    const wchar_t* heading;
};

constexpr License licenses[] = {
    {35, L"Microsoft WebView2 Loader"},
    {33, L"remotex / zDesk"},
    {39, L"OrchardScreen"},
    {36, L"zlib"},
    {34, L"MinGW-w64 / winpthreads"},
    {32, L"CorgiDesk, Nettle, Hogweed, GMP (GPL-2.0-or-later)"},
};

std::wstring licenseText() {
    std::wstring text = L"CorgiDesk\r\n";
    for (const auto& license : licenses) {
        auto terms = readNotice(license.resource);
        if (terms.empty()) return {};
        text += license.heading;
        text += L"\r\n";
        text += terms;
        text += L"\r\n\r\n";
    }
    return text;
}

std::wstring aboutText(bool chinese) {
    const std::wstring name = L"CorgiDesk v" CORGIDESK_VERSION;
    std::wstring text = name + L"\r\nCopyright 2026 CorgiDesk contributors\r\n\r\n";
    if (chinese) {
        text += L"官方下载\r\n"
                L"CorgiDesk 免费开源，无需购买或激活。第三方收费服务与项目作者无关。\r\n"
                L"https://github.com/chenhm26/CorgiDesk/releases\r\n\r\n"
                L"开源许可\r\n"
                L"本项目按 GNU GPL 第 2 版或更高版本（GPL-2.0-or-later）发布，"
                L"可以依照许可修改和再分发，不提供担保。点击下方「许可全文」查看条款。\r\n\r\n"
                L"高性能画面使用 Media Foundation，声音使用 WebView2。"
                L"版权及其他组件见 THIRD_PARTY.md 和 licenses 文件夹。\r\n\r\n"
                L"源码与反馈\r\n"
                L"GitHub 项目主页  https://github.com/chenhm26/CorgiDesk\r\n"
                L"验签方法见 SIGNING.md。一般问题请到 Issues 反馈。\r\n"
                L"安全问题请按 SECURITY.md 私下报告，勿附密码或真实连接记录。";
    } else {
        text += L"Official downloads\r\n"
                L"CorgiDesk is free and open source. No purchase or activation is required.\r\n"
                L"Paid third-party services are independent of the project.\r\n"
                L"https://github.com/chenhm26/CorgiDesk/releases\r\n\r\n"
                L"Open source licenses\r\n"
                L"You can modify and redistribute CorgiDesk under GNU GPL version 2 or later "
                L"(GPL-2.0-or-later). It comes without warranty. Select Licenses for the full terms.\r\n\r\n"
                L"High Performance uses Media Foundation for video and WebView2 for audio. "
                L"See THIRD_PARTY.md and the licenses folder for credits and terms.\r\n\r\n"
                L"Source and feedback\r\n"
                L"GitHub project  https://github.com/chenhm26/CorgiDesk\r\n"
                L"See SIGNING.md to verify downloads. Report bugs in Issues.\r\n"
                L"Report security issues privately via SECURITY.md. Omit credentials and connection history.";
    }
    return text;
}

void formatNotice(HWND dialog, const Palette& ui, bool chinese, std::wstring_view text) {
    auto edit = GetDlgItem(dialog, 301);
    SetWindowTheme(edit, ui.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SendMessageW(edit, WM_SETREDRAW, FALSE, 0);
    SendMessageW(edit, EM_SETBKGNDCOLOR, 0, nativeColor(ui.surface));
    CHARRANGE original{};
    POINT position{};
    SendMessageW(edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&original));
    SendMessageW(edit, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&position));

    // Rich Edit counts each CRLF as one character. Keep the original document
    // intact for accessibility, with its title and date presented in the frame.
    std::wstring_view remaining = text;
    LONG offset = 0;
    while (!remaining.empty()) {
        auto end = remaining.find(L"\r\n");
        auto line = remaining.substr(0, end);
        bool heading = line == L"官方下载" || line == L"Official downloads" ||
                       line == L"开源许可" || line == L"源码与反馈" ||
                       line == L"设备资料" || line == L"版本更新" ||
                        line == L"记住密码" || line == L"Saved passwords" ||
                       line == L"Device profiles" || line == L"Software updates" ||
                       line == L"Open source licenses" || line == L"Source and feedback" ||
                       line == L"本机保存" || line == L"查看与删除" || line == L"连接与共享" ||
                       line == L"Local history" || line == L"Review and deletion" || line == L"Connections and sharing";
        for (const auto& license : licenses)
            if (line == license.heading) heading = true;
        LONG next = offset + LONG(line.size()) + 1;
        SendMessageW(edit, EM_SETSEL, offset, next);
        CHARFORMAT2W font{};
        font.cbSize = sizeof(font);
        font.dwMask = CFM_COLOR | CFM_FACE | CFM_SIZE | CFM_BOLD | CFM_HIDDEN;
        if (offset == 0) font.dwEffects = CFE_HIDDEN;
        if (heading) font.dwEffects = CFE_BOLD;
        font.crTextColor = nativeColor(heading ? ui.accent : ui.ink);
        font.yHeight = 15 * (heading ? 16 : line.empty() ? 6 : 14);
        lstrcpyW(font.szFaceName, chinese ? L"Microsoft YaHei UI" : L"Segoe UI");
        SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&font));
        PARAFORMAT2 paragraph{};
        paragraph.cbSize = sizeof(paragraph);
        paragraph.dwMask = PFM_LINESPACING | PFM_RIGHTINDENT;
        paragraph.dxRightIndent = 15 * 14;
        paragraph.bLineSpacingRule = 4;
        paragraph.dyLineSpacing = 15 * (offset == 0 ? 1 : line.empty() ? 10 : heading ? 26 : 23);
        SendMessageW(edit, EM_SETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&paragraph));
        if (end == remaining.npos) break;
        remaining.remove_prefix(end + 2);
        offset = next;
    }
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&original));
    SendMessageW(edit, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&position));
    SendMessageW(edit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(edit, nullptr, TRUE);
}

} // namespace

void Window::showNotice(bool about) {
    auto text = about ? aboutText(chinese) : readNotice(chinese ? 30 : 31);
    auto alternate = about ? licenseText() : std::wstring{};
    int page = 0;
    bool updates = false;
    Dialog notice{about ? Dialog::About : Dialog::Privacy, chinese,
                  about ? tr(L"关于 CorgiDesk", L"About CorgiDesk") : tr(L"隐私说明", L"Privacy notice"),
                  L"CorgiDesk"};
    if (about) {
        notice.footer += L"  ·  v" CORGIDESK_VERSION L"  ·  Windows x64";
        notice.footer += std::wstring_view(CORGIDESK_VERSION).find(L"-beta.") != std::wstring_view::npos
            ? tr(L"  ·  预览版", L"  ·  Preview") : tr(L"  ·  稳定版", L"  ·  Stable");
    } else {
        auto title = text.substr(0, text.find(L'\r'));
        auto separator = title.find(chinese ? L"　" : L" · ");
        if (separator != title.npos) notice.footer += L"  ·  " + title.substr(separator + (chinese ? 1 : 3));
    }
    notice.initialize = [&](HWND dialog) {
        SendDlgItemMessageW(dialog, 301, EM_EXLIMITTEXT, 0, 524288);
        SetDlgItemTextW(dialog, 301, text.c_str());
        SetDlgItemTextW(dialog, IDOK, tr(L"关闭", L"Close"));
        if (about) {
            SetDlgItemTextW(dialog, 302, tr(L"许可全文", L"Licenses"));
            SetDlgItemTextW(dialog, 303, tr(L"检查更新", L"Check for updates"));
            SetDlgItemTextW(dialog, 304, tr(L"更新记录", L"Changelog"));
            SetDlgItemTextW(dialog, 305, tr(L"下载验证", L"Verification"));
        }
    };
    notice.applyTheme = [&](HWND dialog) { formatNotice(dialog, ui, chinese, text); };
    notice.command = [&](HWND dialog, int id, int event) {
        if (!about || id < 302 || id > 305 || event != BN_CLICKED) return false;
        if (id == 303) {
            updates = true;
            EndDialog(dialog, IDOK);
            return true;
        }
        page = page == id ? 0 : id;
        text = page == 302 ? alternate : page == 304 ? update::releaseText(readNotice(37)) :
               page == 305 ? update::releaseText(readNotice(38)) : aboutText(chinese);
        const auto back = tr(L"返回简介", L"Back");
        SetDlgItemTextW(dialog, 302, page == 302 ? back : tr(L"许可全文", L"Licenses"));
        SetDlgItemTextW(dialog, 304, page == 304 ? back : tr(L"更新记录", L"Changelog"));
        SetDlgItemTextW(dialog, 305, page == 305 ? back : tr(L"下载验证", L"Verification"));
        SetDlgItemTextW(dialog, 301, text.c_str());
        formatNotice(dialog, ui, chinese, text);
        SendDlgItemMessageW(dialog, 301, WM_VSCROLL, SB_TOP, 0);
        return true;
    };
    auto library = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library || text.empty() || (about && alternate.empty()) || notice.show(hwnd) == -1)
        error = about ? tr(L"无法打开关于窗口，请查阅 README.zh-CN.md。", L"Cannot open About. See README.md.")
                      : tr(L"无法打开隐私说明，请查阅发行包中的 PRIVACY.md。",
                           L"Cannot open the privacy notice. See PRIVACY.en.md in the package.");
    if (library) FreeLibrary(library);
    if (updates) showUpdates();
}

} // namespace fit
