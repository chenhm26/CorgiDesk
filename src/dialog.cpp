#include "dialog.hpp"
#include "window.hpp"

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <windowsx.h>

namespace fit {
namespace {
constexpr UINT_PTR iconTimer = 1;

struct Layout {
    int resource, width, height;
    wchar_t icon;
    int focus;
};

Layout layoutFor(Dialog::Kind kind) {
    switch (kind) {
    case Dialog::About:     return {21, 688, 594, L'\uE946', IDOK};
    case Dialog::Updates:   return {31, 680, 562, L'\uE895', IDCANCEL};
    case Dialog::Privacy:   return {21, 646, 550, L'\uEA18', IDOK};
    case Dialog::Clipboard: return {20, 568, 354, L'\uE77F', 211};
    case Dialog::Send:      return {22, 600, 490, L'\uE898', IDCANCEL};
    case Dialog::Receive:   return {22, 600, 364, L'\uE896', IDCANCEL};
    case Dialog::SaveFiles: return {22, 600, 434, L'\uE896', IDCANCEL};
    case Dialog::Legacy:    return {23, 576, 338, L'\uE81C', IDCANCEL};
    case Dialog::Clear:     return {24, 480, 234, L'\uE74D', IDNO};
    case Dialog::Guide:     return {25, 646, 510, L'\uE736', IDOK};
    case Dialog::Target:    return {26, 638, 556, L'\uE7F4', IDCANCEL};
    case Dialog::Diagnostics: return {26, 598, 580, L'\uE9D9', IDOK};
    case Dialog::Wake: return {32, 624, 444, L'\uE7E8', IDCANCEL};
    case Dialog::DeviceEditor: return {27, 600, 676, L'\uE7F4', 801};
    case Dialog::Sessions: return {26, 640, 480, L'\uE8A7', IDCANCEL};
    case Dialog::Tasks: return {28, 758, 572, L'\uE9D5', 901};
    case Dialog::Manager: return {29, 744, 520, L'\uE8B7', 955};
    case Dialog::Conflict: return {26, 620, 420, L'\uE7BA', IDCANCEL};
    case Dialog::Shortcuts: return {30, 792, 648, L'\uE765', 1010};
    case Dialog::Compose: return {26, 624, 460, L'\uE8D2', 402};
    case Dialog::Departure: return {33, 684, 628, L'\uE9D5', IDOK};
    case Dialog::Troubleshoot: return {34, 680, 556, L'\uE9D9', IDOK};
    }
    throw std::invalid_argument("Unknown dialog");
}

struct Frame {
    Dialog& spec;
    const Window& window;
    Layout layout;
    float scale = 1;
    HFONT body{}, emphasis{}, icon{};
    IconMotion tile{}, close{};
    ~Frame() {
        if (icon) DeleteObject(icon);
        if (body) DeleteObject(body);
        if (emphasis) DeleteObject(emphasis);
    }

    int px(int n) const { return int(std::lround(n * scale)); }
    void arrange(HWND dialog, const RECT* suggested = nullptr);
    void paint(HWND dialog, HDC dc) const;
};

void Frame::arrange(HWND dialog, const RECT* suggested) {
    auto owner = GetWindow(dialog, GW_OWNER);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    auto screen = suggested ? MonitorFromRect(suggested, MONITOR_DEFAULTTONEAREST)
                            : MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(screen, &monitor);
    auto area = monitor.rcWork;
    RECT parent{};
    GetWindowRect(owner, &parent);
    const int w = layout.width, h = layout.height;
    scale = std::min({GetDpiForWindow(dialog) / 96.f, (area.right - area.left) / float(w + 24),
                      (area.bottom - area.top) / float(h + 24)});
    LONG x = suggested ? suggested->left : (parent.left + parent.right - px(w)) / 2;
    LONG y = suggested ? suggested->top : (parent.top + parent.bottom - px(h)) / 2;
    SetWindowPos(dialog, nullptr, std::clamp(x, area.left, area.right - px(w)),
                 std::clamp(y, area.top, area.bottom - px(h)), px(w), px(h),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    auto font = [&](const wchar_t* face, int weight) {
        return CreateFontW(-px(14), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
    };
    auto face = spec.chinese ? L"Microsoft YaHei UI" : L"Segoe UI";
    auto oldBody = body, oldEmphasis = emphasis, oldIcon = icon;
    body = font(face, FW_NORMAL);
    emphasis = font(face, FW_SEMIBOLD);
    icon = font(L"Segoe MDL2 Assets", FW_NORMAL);
    auto place = [&](int id, int left, int top, int width, int height, HFONT type) {
        auto control = GetDlgItem(dialog, id);
        MoveWindow(control, px(left), px(top), px(width), px(height), FALSE);
        if (type) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(type), FALSE);
    };
    place(IDCLOSE, w - 56, 18, 36, 36, icon);
    if (spec.kind == Dialog::Legacy) {
        place(IDNO, 28, h - 55, 130, 38, body);
        place(IDCANCEL, w - 294, h - 55, 108, 38, body);
        place(IDYES, w - 174, h - 55, 146, 38, emphasis);
    } else {
        if (spec.kind == Dialog::Guide)
            place(602, w - 256, h - 55, 108, 38, body);
        else if (spec.kind != Dialog::Privacy && spec.kind != Dialog::About)
            place(spec.kind == Dialog::Clear ? IDNO : IDCANCEL, w - 256, h - 55, 108, 38, body);
        place(spec.kind == Dialog::Clear ? IDYES : IDOK, w - 136, h - 55, 108, 38, emphasis);
    }

    switch (spec.kind) {
    case Dialog::Departure:
        place(401, 28, 86, w - 56, 28, emphasis);
        place(402, 42, 136, w - 84, 111, body);
        ShowScrollBar(GetDlgItem(dialog, 402), SB_VERT, FALSE);
        place(404, 28, 278, w - 56, 28, emphasis);
        for (int i = 0; i < 4; ++i) place(1201 + i, 28, 312 + 40 * i, w - 56, 32, body);
        place(405, 28, 476, w - 56, 72, body);
        place(1205, 28, h - 55, 150, 38, body);
        place(1206, w - 366, h - 55, 218, 38, body);
        break;
    case Dialog::Troubleshoot:
        place(1211, 28, 86, 306, 36, emphasis);
        place(1212, 346, 86, 306, 36, emphasis);
        place(401, 28, 140, w - 56, 46, emphasis);
        place(402, 42, 198, w - 84, 191, body);
        ShowScrollBar(GetDlgItem(dialog, 402), SB_VERT, FALSE);
        place(405, 28, 418, w - 56, 56, body);
        place(1214, 28, h - 55, 192, 38, body);
        place(1213, w - 402, h - 55, 254, 38, body);
        break;
    case Dialog::Shortcuts:
        for (int i = 0; i < 3; ++i) place(1050 + i, 28 + 248 * i, 86, 240, 36, emphasis);
        place(401, 28, 139, 320, 24, emphasis);
        place(403, 350, 139, 238, 24, emphasis);
        for (int i = 0; i < 8; ++i) {
            int y = 166 + i * 41;
            place(1000 + i, 28, y + 7, 318, 24, body);
            place(1010 + i, 350, y, 238, 34, body);
            place(1040 + i, 598, y, 76, 34, body);
            place(1020 + i, 684, y, 80, 34, body);
        }
        place(405, 28, 492, w - 56, 44, body);
        place(1032, 28, 538, 470, 32, body);
        place(1033, 508, 536, w - 536, 34, body);
        place(1030, 28, h - 55, 166, 38, body);
        place(1031, 216, h - 52, 288, 32, body);
        break;
    case Dialog::Tasks:
        place(401, 28, 84, 504, 48, emphasis);
        place(902, 538, 90, 92, 32, body);
        place(903, 638, 90, 92, 32, body);
        place(901, 36, 148, w - 72, 142, body);
        place(402, 36, 316, w - 72, 87, body);
        place(405, 28, 419, w - 56, 42, body);
        place(908, 28, 461, w - 56, 30, body);
        place(904, 28, h - 55, 106, 38, body);
        place(905, 142, h - 55, 106, 38, body);
        place(906, 256, h - 55, 98, 38, body);
        place(907, 362, h - 55, 124, 38, body);
        place(IDCANCEL, w - 264, h - 55, 100, 38, body);
        place(IDOK, w - 156, h - 55, 128, 38, emphasis);
        break;
    case Dialog::Manager:
        for (int i = 0; i < 2; ++i) {
            place(961 + i, 28 + i * 354, 87, 334, 25, emphasis);
            place(951 + i, 38 + i * 354, 130, 314, 116, body);
        }
        for (int i = 0; i < 3; ++i) place(955 + i, 28 + i * 114, 266, 106, 34, body);
        place(958, 382, 266, 334, 34, body);
        place(963, 28, 313, 688, 24, emphasis);
        place(953, 38, 349, 544, 24, body);
        place(954, 602, 341, 114, 39, body);
        place(405, 28, 391, 688, 46, body);
        place(IDCANCEL, 28, h - 55, 112, 38, body);
        place(959, 300, h - 55, 204, 38, body);
        place(IDOK, 512, h - 55, 204, 38, emphasis);
        break;
    case Dialog::DeviceEditor:
        for (int i = 0; i < 4; ++i) {
            int x = i == 1 ? 310 : 28, y = 88 + (i < 2 ? 0 : i - 1) * 78;
            int span = i == 2 ? 544 : 262;
            place(811 + i, x, y, span, 23, emphasis);
            place(801 + i, x + 10, y + 34, span - 20, 22, body);
        }
        place(805, 310, 244, 262, 30, body);
        place(819, 310, 278, 262, 30, body);
        for (int i = 0; i < 4; ++i)
            place(806 + i, 28 + 282 * (i % 2), 326 + 42 * (i / 2), 262, 30, body);
        place(810, 28, 412, 544, 38, emphasis);
        place(816, 28, 460, 544, 22, emphasis);
        place(815, 38, 494, 292, 22, body);
        place(818, 350, 486, 130, 38, body);
        place(817, 488, 486, 84, 38, body);
        place(405, 28, 536, 544, 60, body);
        break;
    case Dialog::Wake:
        place(403, 28, 87, w - 56, 56, emphasis);
        ShowScrollBar(GetDlgItem(dialog, 403), SB_VERT,
                      SendDlgItemMessageW(dialog, 403, EM_GETLINECOUNT, 0, 0) > 2);
        place(404, 28, 151, w - 56, 26, emphasis);
        place(402, 40, 192, 316, 22, body);
        place(406, 384, 183, 212, 40, body);
        place(407, 384, 183, 212, 40, body);
        place(401, 28, 238, w - 56, 52, emphasis);
        place(405, 28, 295, w - 56, 70, body);
        place(IDCANCEL, w - 318, h - 55, 124, 38, body);
        place(IDOK, w - 184, h - 55, 156, 38, emphasis);
        break;
    case Dialog::Compose:
    case Dialog::Conflict:
    case Dialog::Sessions:
    case Dialog::Target:
    case Dialog::Diagnostics:
        place(401, 28, 86, w - 56, 44, emphasis);
        place(402, 42, 150, w - 84, h - 311, body);
        ShowScrollBar(GetDlgItem(dialog, 402), SB_VERT, FALSE);
        if (spec.kind == Dialog::Compose || SendDlgItemMessageW(dialog, 402, EM_GETLINECOUNT, 0, 0) * px(21) > px(h - 311))
            ShowScrollBar(GetDlgItem(dialog, 402), SB_VERT, TRUE);
        place(405, 28, h - 136, w - 56, 50, body);
        if (spec.kind == Dialog::Conflict || spec.kind == Dialog::Compose) {
            place(701, 28, h - 55, 132, 38, body);
            place(IDCANCEL, w - 288, h - 55, 112, 38, body);
            place(IDOK, w - 166, h - 55, 138, 38, emphasis);
            SendMessageW(dialog, DM_SETDEFID, IDCANCEL, 0);
        } else if (spec.kind == Dialog::Sessions) {
            ShowWindow(GetDlgItem(dialog, 701), SW_HIDE);
            place(IDCANCEL, 28, h - 55, 276, 38, spec.primaryButton == IDCANCEL ? emphasis : body);
            place(IDOK, 316, h - 55, 296, 38, spec.primaryButton == IDOK ? emphasis : body);
            SendMessageW(dialog, DM_SETDEFID, IDCANCEL, 0);
        } else {
            ShowWindow(GetDlgItem(dialog, spec.kind != Dialog::Diagnostics ? 701 : IDCANCEL), SW_HIDE);
            place(spec.kind == Dialog::Target ? IDCANCEL : 701, w - 298, h - 55, 150, 38, body);
        }
        break;
    case Dialog::Guide:
        place(601, 28, 91, w - 56, 68, body);
        break;
    case Dialog::Updates:
        place(401, 28, 82, w - 56, 34, emphasis);
        place(402, 42, 138, w - 84, 154, body);
        place(405, 28, 318, w - 56, 58, body);
        place(1101, 28, 388, w - 56, 36, body);
        place(1102, 28, 436, w - 56, 36, body);
        place(1104, 28, h - 55, 152, 38, body);
        place(IDCANCEL, 190, h - 55, 106, 38, body);
        place(1103, 308, h - 55, 166, 38, body);
        place(IDOK, 484, h - 55, 168, 38, emphasis);
        SendMessageW(dialog, DM_SETDEFID, IDCANCEL, 0);
        break;
    case Dialog::About: case Dialog::Privacy:
        if (spec.kind == Dialog::About) {
            place(303, 28, h - 55, 154, 38, body);
            place(304, 190, h - 55, 110, 38, body);
            place(305, 308, h - 55, 116, 38, body);
            place(302, w - 256, h - 55, 108, 38, body);
        } else {
            for (int id = 302; id <= 305; ++id) ShowWindow(GetDlgItem(dialog, id), SW_HIDE);
        }
        place(301, 28, 90, w - 40, h - (spec.kind == Dialog::About ? 218 : 190), nullptr);
        break;
    case Dialog::Clipboard:
        place(211, 28, 88, w - 56, 30, emphasis);
        place(212, 28, 123, w - 56, 46, body);
        place(205, 28, 189, w - 56, 30, emphasis);
        place(208, 28, 224, w - 56, 46, body);
        place(213, 28, h - 55, 140, 38, body);
        break;
    case Dialog::Send:
    case Dialog::SaveFiles:
    case Dialog::Receive: {
        place(401, 28, 89, w - 56, 26, emphasis);
        const bool send = spec.kind == Dialog::Send;
        const int listHeight = send ? 84 : 92;
        place(402, 40, 130, w - 80, listHeight, body);
        auto list = GetDlgItem(dialog, 402);
        ShowScrollBar(list, SB_VERT, FALSE);
        auto dc = GetDC(list);
        auto saved = SelectObject(dc, body);
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        SelectObject(dc, saved);
        ReleaseDC(list, dc);
        if (SendMessageW(list, EM_GETLINECOUNT, 0, 0) * metrics.tmHeight > px(listHeight))
            ShowScrollBar(list, SB_VERT, TRUE);
        if (send) {
            place(404, 28, 240, w - 56, 24, emphasis);
            place(403, 66, 276, w - 272, 23, body);
            // After a Finder selection the last component identifies the folder.
            if (!suggested) {
                auto path = GetDlgItem(dialog, 403);
                int end = GetWindowTextLengthW(path);
                SendMessageW(path, EM_SETSEL, end, end);
                SendMessageW(path, EM_SCROLLCARET, 0, 0);
            }
            place(406, w - 182, 266, 154, 42, emphasis);
            for (int i = 0; i < 4; ++i)
                place(407 + i, 28 + i * 138, 320, 130, 32, body);
            place(411, 28, h - 55, 116, 38, body);
            place(412, 154, h - 55, 152, 38, body);
        }
        if (spec.kind == Dialog::SaveFiles) {
            place(413, 28, 294, w - 56, 32, emphasis);
            place(414, 28, 329, w - 56, 28, body);
        }
        place(405, 28, send ? 364 : 247, w - 56, 44, body);
        break;
    }
    case Dialog::Legacy:
        place(501, 28, 94, w - 56, 50, body);
        place(502, 28, 150, w - 56, 50, body);
        place(503, 28, 206, w - 56, 50, body);
        break;
    case Dialog::Clear:
        place(501, 28, 94, w - 56, 60, body);
        break;
    }
    if (oldBody) DeleteObject(oldBody);
    if (oldEmphasis) DeleteObject(oldEmphasis);
    if (oldIcon) DeleteObject(oldIcon);
}

void Frame::paint(HWND dialog, HDC dc) const {
    RECT r{};
    GetClientRect(dialog, &r);
    const auto& ui = window.colors();
    const float w = r.right / scale, h = r.bottom / scale;
    Canvas c;
    c.preparePrint(dc, r);
    c.begin(ui.surface);
    c.ui(scale);
    bool danger = spec.kind == Dialog::Clear;
    c.fill(box(28, 17, 38, 38), danger ? ui.dangerFill : ui.wash, 10);
    c.symbol(layout.icon, box(28, 17, 38, 38), 21, danger ? ui.danger : ui.accent, tile.at(GetTickCount64()));
    c.label(spec.title, box(80, 0, w - 152, 72), 20, ui.ink, true);
    c.line(0, 72, w, 72, ui.separator);
    c.line(0, h - 72, w, h - 72, ui.separator);
    if (spec.kind == Dialog::About) c.label(spec.footer, box(28, h - 121, w - 56, 48), 13, ui.muted);
    else if (!spec.footer.empty()) c.label(spec.footer, box(28, h - 72, w - 180, 72), 13, ui.muted);
    if (spec.kind == Dialog::Clipboard) c.line(28, 177, w - 28, 177, ui.separator);
    if (spec.kind == Dialog::Guide) spec.drawGuide(c, ui);
    if (spec.kind == Dialog::DeviceEditor) {
        for (int i = 0; i < 4; ++i) {
            bool active = GetFocus() == GetDlgItem(dialog, 801 + i);
            c.outline(box(i == 1 ? 310 : 28, 114 + (i < 2 ? 0 : i - 1) * 78, i == 2 ? 544 : 262, 38),
                      active ? ui.accent : ui.border, 7, active ? 1.8f : 1.f);
        }
    }
    auto field = [&](int id, Rect panel, bool fill = true) {
        if (fill) c.fill(panel, ui.panel, 8);
        c.outline(panel, GetFocus() == GetDlgItem(dialog, id) ? ui.accent : ui.border, 8);
    };
    if (spec.kind == Dialog::DeviceEditor) field(815, box(28, 486, 312, 38), false);
    if (spec.kind == Dialog::Wake) field(402, box(28, 183, 340, 40));
    if (spec.kind == Dialog::Updates) field(402, box(28, 124, w - 56, 182));
    if (spec.kind == Dialog::Tasks) {
        field(901, box(28, 140, w - 56, 158));
        field(402, box(28, 308, w - 56, 103));
    }
    if (spec.kind == Dialog::Manager) {
        field(951, box(28, 120, 334, 136));
        field(952, box(382, 120, 334, 136));
        field(953, box(28, 341, 564, 39), false);
    }
    if (spec.kind == Dialog::Departure || spec.kind == Dialog::Troubleshoot) {
        auto panel = spec.kind == Dialog::Departure ? box(28, 124, w - 56, 135) : box(28, 186, w - 56, 215);
        c.fill(panel, ui.panel, 8);
        c.outline(panel, GetFocus() == GetDlgItem(dialog, 402) ? ui.accent : ui.border, 8);
    }
    if (spec.kind == Dialog::Diagnostics || spec.kind == Dialog::Target || spec.kind == Dialog::Sessions ||
        spec.kind == Dialog::Conflict || spec.kind == Dialog::Compose) {
        auto panel = box(28, 138, w - 56, h - 287);
        c.fill(panel, ui.panel, 8);
        c.outline(panel, GetFocus() == GetDlgItem(dialog, 402) ? ui.accent : ui.border, 8);
    }
    if (spec.kind == Dialog::Send || spec.kind == Dialog::Receive || spec.kind == Dialog::SaveFiles) {
        auto list = box(28, 120, w - 56, spec.kind == Dialog::Send ? 104 : 112);
        bool active = GetFocus() == GetDlgItem(dialog, 402);
        c.fill(list, ui.panel, 8);
        c.outline(list, active ? ui.accent : ui.border, 8, active ? 1.8f : 1.f);
        if (spec.kind == Dialog::Send) {
            active = GetFocus() == GetDlgItem(dialog, 403);
            auto stroke = spec.invalidPath ? ui.danger : active ? ui.accent : ui.border;
            c.outline(box(28, 266, w - 222, 42), stroke, 8, active || spec.invalidPath ? 1.8f : 1.f);
            c.symbol(L'\uF12B', box(40, 266, 18, 42), 16, active || spec.invalidPath ? stroke : ui.muted);
        }
    }
    c.finish();
}

// Keep the buttons' native keyboard and accessibility semantics.
INT_PTR drawButton(HWND dialog, LPARAM lp, Frame& frame) {
    const auto& ui = frame.window.colors();
    auto draw = reinterpret_cast<NMCUSTOMDRAW*>(lp);
    if (draw->hdr.code != NM_CUSTOMDRAW || draw->dwDrawStage != CDDS_PREPAINT) return FALSE;
    auto control = draw->hdr.hwndFrom;
    auto type = GetWindowLongW(control, GWL_STYLE) & BS_TYPEMASK;
    bool toggle = type == BS_AUTOCHECKBOX;
    if (!toggle && type != BS_PUSHBUTTON && type != BS_DEFPUSHBUTTON) return FALSE;
    auto id = draw->hdr.idFrom;
    auto now = GetTickCount64();
    if (id == IDCLOSE && frame.window.motionEnabled()) {
        float next = draw->uItemState & CDIS_SELECTED ? -1.f : draw->uItemState & CDIS_HOT ? 1.f : 0.f;
        if (next != frame.close.target) {
            frame.close.move(next, now);
            SetTimer(dialog, iconTimer, 16, nullptr);
        }
    }
    auto dc = draw->hdc;
    auto saved = SaveDC(dc);
    if (!saved) return FALSE;
    RECT r = draw->rc;
    FillRect(dc, &r, background(dc, ui.surface));
    SelectObject(dc, GetStockObject(NULL_PEN));
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0)));
    SetBkMode(dc, TRANSPARENT);
    bool hot = draw->uItemState & (CDIS_HOT | CDIS_SELECTED);
    COLORREF accent = nativeColor(hot ? ui.primaryHot : ui.primary);
    wchar_t caption[128]{};
    GetWindowTextW(control, caption, int(std::size(caption)));
    if (toggle) {
        bool on = SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
        bool enabled = IsWindowEnabled(control);
        int h = (r.bottom - r.top) * 2 / 3, y = (r.bottom + r.top - h) / 2;
        if (frame.spec.kind == Dialog::Updates) {
            // Update preferences are immediate. The other dialogs commit on Apply or Save.
            int w = h * 7 / 4, x = r.right - w - 2;
            SetDCBrushColor(dc, !enabled ? nativeColor(ui.separator) : on ? accent : nativeColor(ui.track));
            RoundRect(dc, x, y, x + w, y + h, h, h);
            SetDCBrushColor(dc, RGB(255, 255, 255));
            if (on) x += w - h;
            Ellipse(dc, x + 2, y + 2, x + h - 2, y + h - 2);
            r.right -= w + 10;
        } else {
            int x = r.left + 1, radius = h / 2;
            SetDCBrushColor(dc, !enabled ? nativeColor(ui.border) : on || hot ? accent : nativeColor(ui.muted));
            RoundRect(dc, x, y, x + h, y + h, radius, radius);
            if (!on) {
                int edge = std::max(1, h / 12);
                SetDCBrushColor(dc, nativeColor(enabled ? ui.surface : ui.raised));
                RoundRect(dc, x + edge, y + edge, x + h - edge, y + h - edge, radius, radius);
            } else if (auto pen = CreatePen(PS_SOLID, std::max(2, h / 9), nativeColor(ui.primaryInk))) {
                auto previous = SelectObject(dc, pen);
                MoveToEx(dc, x + h / 4, y + h / 2, nullptr);
                LineTo(dc, x + h * 2 / 5, y + h * 2 / 3);
                LineTo(dc, x + h * 3 / 4, y + h / 3);
                SelectObject(dc, previous);
                DeleteObject(pen);
            }
            r.left += h + h / 2;
        }
        SetTextColor(dc, nativeColor(enabled ? ui.ink : ui.disabled));
    } else {
        bool primary = IsWindowEnabled(control) && (id == frame.spec.primaryButton ||
                       (id == IDYES && frame.spec.kind == Dialog::Legacy));
        bool danger = (id == IDYES && frame.spec.kind == Dialog::Clear) ||
                      (id == IDNO && frame.spec.kind == Dialog::Legacy);
        bool closeIcon = id == IDCLOSE;
        int corner = (r.bottom - r.top) * 2 / 5;
        const bool selected = frame.spec.selectedButton && id == UINT(frame.spec.selectedButton);
        auto fill = hot ? ui.hover : selected ? ui.selected : ui.raised;
        if (danger) fill = hot ? blend(ui.dangerFill, ui.dangerBorder, 0.5f) : ui.dangerFill;
        if (id == 406) fill = hot ? ui.selected : ui.wash;
        if (closeIcon) fill = hot ? ui.dangerFill : ui.surface;
        SetDCBrushColor(dc, primary ? accent : nativeColor(fill));
        RoundRect(dc, r.left, r.top, r.right, r.bottom, corner, corner);
        auto ink = !IsWindowEnabled(control) ? ui.disabled :
                   danger || (closeIcon && hot) ? ui.danger : (selected || id == 406) ? ui.accent : ui.ink;
        SetTextColor(dc, nativeColor(primary ? ui.primaryInk : ink));
        if (closeIcon) {
            lstrcpyW(caption, L"\uE8BB");
            OffsetRect(&r, 0, -std::lround(2 * frame.close.at(now) * frame.scale));
        }
    }
    DrawTextW(dc, caption, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (toggle ? DT_LEFT : DT_CENTER));
    if ((draw->uItemState & CDIS_FOCUS) && !(SendMessageW(control, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        if (toggle) {
            SIZE size{};
            GetTextExtentPoint32W(dc, caption, lstrlenW(caption), &size);
            r.right = std::min(r.right, r.left + size.cx + 4);
        }
        InflateRect(&r, toggle ? 0 : -5, -4);
        DrawFocusRect(dc, &r);
    }
    RestoreDC(dc, saved);
    SetWindowLongPtrW(dialog, DWLP_MSGRESULT, CDRF_SKIPDEFAULT);
    return TRUE;
}

void applyTheme(HWND dialog, Frame& frame) {
    BOOL dark = frame.window.colors().dark;
    DwmSetWindowAttribute(dialog, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    for (int id : {402, 901, 951, 952})
        if (auto list = GetDlgItem(dialog, id))
            SetWindowTheme(list, frame.window.colors().highContrast ? nullptr : dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    if (frame.spec.applyTheme) frame.spec.applyTheme(dialog);
    RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

INT_PTR CALLBACK dialogProc(HWND dialog, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCALCSIZE) return TRUE;
    auto frame = reinterpret_cast<Frame*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        frame = reinterpret_cast<Frame*>(lp);
        SetWindowLongPtrW(dialog, DWLP_USER, lp);
        auto& spec = frame->spec;
        SetWindowTextW(dialog, spec.title.c_str());
        SetDlgItemTextW(dialog, IDCLOSE, spec.chinese ? L"关闭" : L"Close");
        if (spec.initialize) spec.initialize(dialog);
        if (spec.tick) SetTimer(dialog, 2, 500, nullptr);
        frame->arrange(dialog);
        applyTheme(dialog, *frame);
        if (frame->window.motionEnabled()) {
            frame->tile.play(GetTickCount64());
            SetTimer(dialog, iconTimer, 16, nullptr);
        }
        auto focus = GetDlgItem(dialog, frame->layout.focus);
        if (spec.kind == Dialog::Target && !(GetWindowLongW(focus, GWL_STYLE) & WS_VISIBLE))
            focus = GetDlgItem(dialog, IDOK);
        SetFocus(IsWindowEnabled(focus) ? focus : GetDlgItem(dialog, IDCANCEL));
        return FALSE;
    }
    if (!frame) return FALSE;
    auto& spec = frame->spec;
    switch (msg) {
    case WM_ACTIVATE:
        if (spec.activate) spec.activate(dialog, LOWORD(wp) != WA_INACTIVE);
        if (spec.cancelOnDeactivate && LOWORD(wp) == WA_INACTIVE && IsWindowVisible(dialog))
            EndDialog(dialog, IDCANCEL);
        return FALSE;
    case WM_TIMER: {
        if (wp == 2 && spec.tick) {
            spec.tick(dialog);
            return TRUE;
        }
        if (wp != iconTimer) return FALSE;
        if (!frame->window.motionEnabled()) {
            frame->tile = {};
            frame->close = {};
        }
        if (GetTickCount64() >= std::max(frame->tile.until(), frame->close.until())) KillTimer(dialog, iconTimer);
        RECT tile{0, 0, frame->px(76), frame->px(72)};
        InvalidateRect(dialog, &tile, FALSE);
        InvalidateRect(GetDlgItem(dialog, IDCLOSE), nullptr, FALSE);
        return TRUE;
    }
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(dialog, &p);
        int hit = p.y < frame->px(72) && ChildWindowFromPoint(dialog, p) == dialog ? HTCAPTION : HTCLIENT;
        SetWindowLongPtrW(dialog, DWLP_MSGRESULT, hit);
        return TRUE;
    }
    case WM_DPICHANGED:
        frame->arrange(dialog, reinterpret_cast<RECT*>(lp));
        InvalidateRect(dialog, nullptr, TRUE);
        return TRUE;
    case refreshPalette:
        applyTheme(dialog, *frame);
        return TRUE;
    case WM_ERASEBKGND: return TRUE;
    case WM_PAINT: case WM_PRINTCLIENT: {
        PAINTSTRUCT paint{};
        HDC dc = wp ? reinterpret_cast<HDC>(wp) : BeginPaint(dialog, &paint);
        try {
            frame->paint(dialog, dc);
        } catch (HRESULT) {
            OutputDebugStringW(L"CorgiDesk could not render a dialog.\n");
        }
        if (!wp) EndPaint(dialog, &paint);
        return TRUE;
    }
    case WM_CLOSE:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    case WM_COMMAND: {
        int id = LOWORD(wp), event = HIWORD(wp);
        if (event == EN_SETFOCUS || event == EN_KILLFOCUS) InvalidateRect(dialog, nullptr, FALSE);
        if (spec.command && spec.command(dialog, id, event)) return TRUE;
        if (id == IDCLOSE) id = IDCANCEL;
        if (id != IDCANCEL && id != IDOK && id != IDYES && id != IDNO) return FALSE;
        EndDialog(dialog, id);
        return TRUE;
    }
    case WM_CTLCOLORDLG: case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_NOTIFY: {
        HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW), 0, nullptr};
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
            (contrast.dwFlags & HCF_HIGHCONTRASTON)) return FALSE;
        if (msg == WM_NOTIFY) return drawButton(dialog, lp, *frame);
        const auto& ui = frame->window.colors();
        auto dc = reinterpret_cast<HDC>(wp);
        int id = GetDlgCtrlID(reinterpret_cast<HWND>(lp));
        bool muted = id == 212 || id == 208 || id == 405 || id == 502 || id == 503;
        auto ink = id == 405 && spec.invalidPath ? ui.danger : muted ? ui.muted : ui.ink;
        SetTextColor(dc, nativeColor(ink));
        bool panel = id == 402 || id == 901 || id == 951 || id == 952;
        return reinterpret_cast<INT_PTR>(background(dc, panel ? ui.panel : ui.surface));
    }
    }
    return FALSE;
}
} // namespace

INT_PTR Dialog::show(HWND owner) {
    auto window = reinterpret_cast<Window*>(GetWindowLongPtrW(owner, GWLP_USERDATA));
    if (!window) return -1;
    Frame frame{*this, *window, layoutFor(kind)};
    return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(frame.layout.resource), owner,
                           dialogProc, reinterpret_cast<LPARAM>(&frame));
}

} // namespace fit
