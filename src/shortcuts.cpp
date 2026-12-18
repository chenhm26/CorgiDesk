#include "window.hpp"
#include "dialog.hpp"
#include "windows_clip.hpp"

#include <commctrl.h>
#include <imm.h>

namespace fit {
namespace {

constexpr int firstRow[] = {0, shortcut::Fit, shortcut::NewTab, shortcut::Count};
constexpr int sendEnd = 1020 + int(macShortcuts.size());

struct Recorder {
    HWND button{};
    UINT modifiers{};
    std::function<void(ShortcutKey)> finish;

    static LRESULT CALLBACK capture(HWND control, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<Recorder*>(data);
        if (control != self.button) return DefSubclassProc(control, msg, wp, lp);
        switch (msg) {
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        case WM_KILLFOCUS:
            self.finish({});
            break;
        case WM_KEYDOWN: case WM_SYSKEYDOWN: {
            if (lp & (1 << 30)) return 0;
            UINT key = UINT(wp);
            if (UINT bit = shortcutModifier(key)) self.modifiers |= bit;
            else if (key == VK_ESCAPE && !(self.modifiers | heldModifiers())) self.finish({});
            else self.finish({key, self.modifiers | heldModifiers()});
            return 0;
        }
        case WM_KEYUP: case WM_SYSKEYUP:
            self.modifiers &= ~shortcutModifier(UINT(wp));
            return 0;
        case WM_CHAR: case WM_SYSCHAR: return 0;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        case WM_XBUTTONDOWN: case WM_MOUSEWHEEL:
            self.finish({mouseTrigger(msg, wp), self.modifiers | mouseModifiers(wp)});
            return TRUE;
        }
        return DefSubclassProc(control, msg, wp, lp);
    }
};

} // namespace

std::wstring Window::shortcutName(ShortcutKey binding) const {
    auto [key, mods] = binding;
    std::wstring name;
    if (mods & MOD_CONTROL) name += L"Ctrl + ";
    if (mods & MOD_ALT) name += L"Alt + ";
    if (mods & MOD_SHIFT) name += L"Shift + ";
    if (key >= VK_F1 && key <= VK_F12) return name + L"F" + std::to_wstring(key - VK_F1 + 1);
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return name + wchar_t(key);
    switch (key) {
    case VK_LBUTTON: return name + tr(L"鼠标左键", L"Left click");
    case VK_RBUTTON: return name + tr(L"鼠标右键", L"Right click");
    case VK_MBUTTON: return name + tr(L"鼠标中键", L"Middle click");
    case VK_XBUTTON1: return name + tr(L"鼠标侧键 1", L"Mouse 4");
    case VK_XBUTTON2: return name + tr(L"鼠标侧键 2", L"Mouse 5");
    case shortcut::wheelUp: return name + tr(L"滚轮向上", L"Wheel up");
    case shortcut::wheelDown: return name + tr(L"滚轮向下", L"Wheel down");
    case VK_ESCAPE: return name + L"Esc";
    case VK_TAB: return name + L"Tab";
    case VK_SPACE: return name + tr(L"空格", L"Space");
    case VK_RETURN: return name + L"Enter";
    }
    UINT scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);
    LONG flags = LONG((scan & 255) << 16) | (scan & 0xff00 ? 1 << 24 : 0);
    wchar_t label[48]{};
    if (GetKeyNameTextW(flags, label, int(std::size(label)))) return name + label;
    return name + L"VK " + std::to_wstring(key);
}

std::wstring Window::shortcutHint(const wchar_t* label, shortcut::Action id) const {
    auto binding = workspace.shortcuts[id];
    return binding.key ? std::wstring(label) + L"   " + shortcutName(binding) : label;
}

void Window::showShortcuts() {
    if (!viewing || inputPaused() || !current()) return;
    resetInput();
    auto before = interruptions;
    auto draft = workspace.shortcuts;
    bool viaMenu = forceQuitViaMenu;
    const wchar_t* labels[] = {
        tr(L"切换应用   Command + Tab", L"Switch apps   Command + Tab"),
        tr(L"聚焦搜索   Command + 空格", L"Spotlight   Command + Space"),
        tr(L"强制退出窗口   Command + Option + Esc", L"Force Quit   Command + Option + Esc"),
        L"F8", L"F9", L"F10", L"F11",
        tr(L"聚焦菜单栏   Control + F2", L"Focus menu bar   Control + F2"),
        tr(L"自适应窗口", L"Fit to window"), tr(L"原始尺寸", L"Actual size"),
        tr(L"切换只读与控制", L"Toggle view only"), tr(L"切换全屏", L"Toggle full screen"),
        tr(L"退出全屏", L"Exit full screen"), tr(L"放大", L"Zoom in"), tr(L"缩小", L"Zoom out"),
        tr(L"按住并移动鼠标平移画面", L"Hold and move mouse to pan"),
        tr(L"新建连接", L"New connection"), tr(L"下一标签", L"Next tab"),
        tr(L"上一标签", L"Previous tab"), tr(L"关闭当前标签", L"Close current tab"),
        tr(L"从 Mac 取回文字", L"Get text from Mac"), tr(L"发送 Windows 文字", L"Send Windows text"),
        tr(L"跨设备复制", L"Copy from Mac"), tr(L"跨设备粘贴", L"Paste to Mac")
    };
    static_assert(std::size(labels) == shortcut::Count);
    Dialog panel{Dialog::Shortcuts, chinese, tr(L"快捷键", L"Shortcuts")};
    Recorder recorder;
    int page = 0;
    auto hint = [&](HWND d, const wchar_t* error = nullptr) {
        panel.invalidPath = error != nullptr;
        const wchar_t* text = tr(L"点按键框后，在框内按键、点鼠标或滚动滚轮。设置在本次运行的所有标签中生效。",
                                 L"Click a binding, then press a key, click or scroll there. Changes cover all tabs until you exit.");
        if (recorder.button)
            text = tr(L"可搭配 Ctrl、Alt、Shift。鼠标左右键需搭配修饰键。按 Esc 取消录入。",
                      L"Use Ctrl, Alt or Shift with a key or mouse button. Left and right clicks need a modifier. Esc cancels.");
        else if (page == 0 && viaMenu)
            text = tr(L"仅本次连接改用 Control + F2，再按 ↓ 展开菜单。请手动选择「强制退出…」。\r\n请先试用「聚焦菜单栏」。如果 Mac 未启用它，↓ 会发给当前应用。",
                      L"This connection only. Select Force Quit yourself when the menu opens.\r\nTest Focus menu bar first. If disabled on Mac, ↓ goes to the active app.");
        else if (page == 0)
            text = tr(L"点按键框录入键盘或鼠标快捷键，本次运行所有标签共用。「发送」立即生效。\r\n若强制退出窗口未弹出，可开启下方的苹果菜单选项，仅本次连接有效。",
                      L"Click to bind a key or mouse button for all tabs until exit. Send acts immediately.\r\nIf Force Quit fails, enable the Apple menu option below for this connection.");
        else if (page == 2)
            text = tr(L"本次运行所有标签共用。共享开启后才可传输，跨设备复制和粘贴还需开启 Command 映射及复制粘贴选项。",
                      L"Applies to all tabs until exit. Transfers require sharing. Copy and paste also need Command mapping and clipboard shortcuts.");
        SetDlgItemTextW(d, 405, error ? error : text);
    };
    auto refresh = [&](HWND d) {
        panel.selectedButton = 1050 + page;
        ShowWindow(GetDlgItem(d, 1031), page == 0 ? SW_SHOW : SW_HIDE);
        CheckDlgButton(d, 1031, viaMenu ? BST_CHECKED : BST_UNCHECKED);
        for (int tab = 0; tab < 3; ++tab) InvalidateRect(GetDlgItem(d, 1050 + tab), nullptr, TRUE);
        for (int row = 0; row < 8; ++row) {
            int i = firstRow[page] + row;
            bool visible = i < firstRow[page + 1];
            for (int base : {1000, 1010, 1020, 1040}) ShowWindow(GetDlgItem(d, base + row), visible ? SW_SHOW : SW_HIDE);
            if (!visible) continue;
            auto label = i == shortcut::ForceQuit && viaMenu
                ? tr(L"强制退出菜单   Control + F2，再按 ↓", L"Force Quit menu   Control + F2, then ↓")
                : labels[i];
            SetDlgItemTextW(d, 1000 + row, label);
            auto name = draft[i].key ? shortcutName(draft[i]) :
                        page ? tr(L"未设置", L"Unassigned") : tr(L"仅菜单", L"Menu only");
            SetDlgItemTextW(d, 1010 + row, name.c_str());
            EnableWindow(GetDlgItem(d, 1040 + row), draft[i].key != 0);
            SetDlgItemTextW(d, 1020 + row, page ? tr(L"默认", L"Default") : tr(L"发送", L"Send"));
            EnableWindow(GetDlgItem(d, 1020 + row), page ? draft[i] != defaultShortcuts[i] : !readOnly);
        }
        hint(d);
    };
    auto assign = [&](HWND d, int row, ShortcutKey binding) {
        int index = firstRow[page] + row;
        auto old = draft[index];
        draft[index] = binding;
        auto conflict = checkShortcuts(draft);
        if (conflict != KeyConflict::None) draft[index] = old;
        refresh(d);
        if (conflict == KeyConflict::Duplicate) {
            auto other = findShortcut(draft, binding);
            auto text = tr(L"已用于「", L"Already used by “") + std::wstring(labels[other]) +
                        tr(L"」。请先清除原绑定，或换一个快捷键。", L"”. Clear that binding first or choose another shortcut.");
            hint(d, text.c_str());
        } else if (conflict == KeyConflict::Reserved) {
            hint(d, tr(L"无法使用这个组合。左右键需搭配修饰键，平移需用可按住的键。",
                       L"Unsupported shortcut. Left and right clicks need a modifier. Pan requires a key you can hold."));
        }
    };
    panel.initialize = [&](HWND d) {
        SetDlgItemTextW(d, 1050, tr(L"发送到 Mac", L"Send to Mac"));
        SetDlgItemTextW(d, 1051, tr(L"画面与控制", L"Display and control"));
        SetDlgItemTextW(d, 1052, tr(L"标签与剪贴板", L"Tabs and clipboard"));
        SetDlgItemTextW(d, 401, tr(L"操作", L"Action"));
        SetDlgItemTextW(d, 403, tr(L"Windows 快捷键", L"Windows shortcut"));
        SetDlgItemTextW(d, 1030, tr(L"全部恢复默认", L"Reset all defaults"));
        SetDlgItemTextW(d, 1031, tr(L"强制退出用苹果菜单", L"Use Apple menu for Force Quit"));
        SetDlgItemTextW(d, IDOK, tr(L"应用", L"Apply"));
        SetDlgItemTextW(d, IDCANCEL, tr(L"取消", L"Cancel"));
        for (int row = 0; row < 8; ++row) {
            SetDlgItemTextW(d, 1040 + row, tr(L"清除", L"Clear"));
            auto box = GetDlgItem(d, 1010 + row);
            ImmAssociateContext(box, nullptr);
            if (!SetWindowSubclass(box, Recorder::capture, 1, reinterpret_cast<DWORD_PTR>(&recorder))) {
                EndDialog(d, -1);
                return;
            }
        }
        recorder.finish = [&, d](ShortcutKey key) {
            int row = GetDlgCtrlID(recorder.button) - 1010;
            recorder.button = nullptr;
            if (key.key) assign(d, row, key);
            else refresh(d);
        };
        refresh(d);
    };
    panel.command = [&](HWND d, int id, int event) {
        if (event != BN_CLICKED) return false;
        if (recorder.button) recorder.finish({});
        if (id >= 1050 && id < 1053) {
            page = id - 1050;
            refresh(d);
        } else if (id == 1030) {
            draft = defaultShortcuts;
            viaMenu = false;
            refresh(d);
        } else if (id == 1031) {
            viaMenu = IsDlgButtonChecked(d, 1031) == BST_CHECKED;
            refresh(d);
        } else if (id >= 1010 && id < 1018) {
            recorder.button = GetDlgItem(d, id);
            recorder.modifiers = 0;
            SetFocus(recorder.button);
            SetDlgItemTextW(d, id, tr(L"请按键或点击鼠标…", L"Press a key or click…"));
            hint(d);
        } else if (id >= 1040 && id < 1048) {
            assign(d, id - 1040, {});
        } else if (id >= 1020 && id < 1028) {
            if (page) assign(d, id - 1020, defaultShortcuts[firstRow[page] + id - 1020]);
            else if (!readOnly && id < sendEnd) EndDialog(d, id);
        } else return false;
        return true;
    };
    auto choice = panel.show(hwnd);
    if (!viewing || !current() || inputPaused() || interruptions != before ||
        checkShortcuts(draft) != KeyConflict::None) return;
    if (choice == IDOK) {
        workspace.shortcuts = draft;
        forceQuitViaMenu = viaMenu;
        if (viaMenu)
            clipNotice(tr(L"已应用快捷键。本次连接通过苹果菜单选择强制退出",
                          L"Shortcuts applied. Force Quit uses the Apple menu for this connection."));
        else clipNotice(tr(L"快捷键已应用到所有标签，本次运行有效", L"Shortcuts applied to all tabs until exit."));
    } else if (choice >= 1020 && choice < sendEnd && !readOnly && GetFocus() == hwnd) {
        sendMacShortcut(size_t(choice - 1020), viaMenu);
    } else if (choice == -1) clipNotice(tr(L"无法打开快捷键设置", L"Cannot open shortcuts"));
}

void Window::sendMacShortcut(size_t id, bool viaAppleMenu) {
    if (id == shortcut::ForceQuit && viaAppleMenu) {
        session->openAppleMenu();
        return clipNotice(tr(L"请在苹果菜单点「强制退出…」，按 Esc 取消",
                             L"Choose Force Quit in the Apple menu. Esc cancels."));
    }
    session->shortcut(id);
    if (id == shortcut::ForceQuit)
        clipNotice(tr(L"若未弹出，请在 Mac 左上角苹果菜单选「强制退出…」",
                      L"If no window opens, choose Force Quit from the Mac Apple menu."));
    else if (id == shortcut::FocusMenuBar)
        clipNotice(tr(L"苹果标志高亮后按 ↓ 展开菜单，也可以直接点击苹果标志",
                      L"Press ↓ when the Apple logo is highlighted, or click the logo."));
}

void Window::composeText() {
    if (!viewing || !current() || transferRestriction()) return;
    if (transferDeadline || pendingCopy) return clipNotice(tr(L"请先等待当前传输完成", L"Wait for the current transfer."));
    resetInput();
    auto before = interruptions;
    Dialog panel{Dialog::Compose, chinese, tr(L"发送一段文字", L"Send text")};
    auto target = displayName + L"   ·   " + sessionUser;
    std::string preview;
    auto edit = [&](HWND d) {
        preview.clear();
        panel.invalidPath = false;
        SendDlgItemMessageW(d, 402, EM_SETREADONLY, FALSE, 0);
        SetDlgItemTextW(d, 401, target.c_str());
        SetDlgItemTextW(d, 405, tr(L"输入或粘贴文字，最多 64 KiB。发送会替换 Mac 剪贴板，核对成功后粘贴。",
            L"Type or paste up to 64 KiB. Sending will replace the Mac clipboard and paste after verification."));
        SetDlgItemTextW(d, IDOK, tr(L"预览", L"Preview"));
        ShowWindow(GetDlgItem(d, 701), SW_HIDE);
    };
    panel.initialize = [&](HWND d) {
        SetDlgItemTextW(d, 701, tr(L"返回编辑", L"Edit"));
        SetDlgItemTextW(d, IDCANCEL, tr(L"取消", L"Cancel"));
        auto field = GetDlgItem(d, 402);
        SetWindowLongW(field, GWL_STYLE, GetWindowLongW(field, GWL_STYLE) | ES_WANTRETURN);
        SendMessageW(field, EM_SETLIMITTEXT, clipLimit + 1, 0);
        edit(d);
    };
    panel.command = [&](HWND d, int id, int event) {
        if (event != BN_CLICKED || (id != IDOK && id != 701)) return false;
        if (id == 701) {
            edit(d);
            SetFocus(GetDlgItem(d, 402));
            return true;
        }
        auto result = fromWindows(getText(GetDlgItem(d, 402)));
        if (result.code != ClipCode::Text) {
            panel.invalidPath = true;
            SetDlgItemTextW(d, 405, tr(L"请填写有效文字，UTF-8 编码最多 64 KiB。",
                                      L"Enter valid text of up to 64 KiB in UTF-8."));
            return true;
        }
        if (result.text == preview) return false;
        panel.invalidPath = false;
        preview = std::move(result.text);
        SendDlgItemMessageW(d, 402, EM_SETREADONLY, TRUE, 0);
        SendDlgItemMessageW(d, 402, EM_SETSEL, 0, 0);
        SendDlgItemMessageW(d, 402, EM_SCROLLCARET, 0, 0);
        SetDlgItemTextW(d, 405, tr(L"请核对目标和全文。将替换 Mac 剪贴板，核对成功后粘贴，不额外发送回车。",
            L"Check the target and text. This replaces the Mac clipboard and pastes after verification. No extra Return."));
        SetDlgItemTextW(d, IDOK, tr(L"发送并粘贴", L"Send and paste"));
        ShowWindow(GetDlgItem(d, 701), SW_SHOW);
        SetFocus(GetDlgItem(d, IDCANCEL));
        return true;
    };
    if (panel.show(hwnd) != IDOK || preview.empty() || !viewing || !current() || before != interruptions ||
        transferRestriction() || transferDeadline || pendingCopy || !clipboardFocus(hwnd)) return;
    clipSequence = clipboardSequence(hwnd);
    pasteOnSuccess = true;
    transferDeadline = GetTickCount64() + 10000;
    session->pushClipboard(std::move(preview));
}

} // namespace fit
