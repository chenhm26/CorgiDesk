#include "window.hpp"

#include <initguid.h>
#include <oleacc.h>

namespace fit {
namespace {
// Keep the existing Windows edit controls and their native protected-password behavior.
ComPtr<IAccPropServices> annotations() {
    ComPtr<IAccPropServices> props;
    if (FAILED(CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IAccPropServices, reinterpret_cast<void**>(props.GetAddressOf()))))
        OutputDebugStringW(L"CorgiDesk: accessibility annotations unavailable.\n");
    return props;
}
}

void Window::nameFields(bool clear) {
    auto props = annotations();
    if (!props) return;
    auto name = [&](HWND edit, const wchar_t* text) {
        if (!IsWindow(edit)) return;
        auto hr = clear ? props->ClearHwndProps(edit, OBJID_CLIENT, CHILDID_SELF, &PROPID_ACC_NAME, 1) :
            props->SetHwndPropStr(edit, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_NAME, text);
        if (FAILED(hr)) OutputDebugStringW(L"CorgiDesk: cannot annotate edit field.\n");
    };
    std::wstring addressLabel = tr(L"Mac 地址和端口", L"Mac address and port");
    if (probe) addressLabel += std::wstring(L" · ") + checkTitle(probe->status);
    name(address, addressLabel.c_str());
    name(username, tr(L"Mac 用户名", L"Mac username"));
    name(password, tr(L"Mac 登录密码", L"Mac login password"));
    name(search, tr(L"搜索别名、分组或地址", L"Search name, group or address"));
    name(homeSearch, tr(L"搜索我的 Mac", L"Search my Macs"));
}

Window::FocusInfo Window::focusInfo() const {
    const Id id = sideFocus != Empty ? sideFocus : focus;
    if (id == Empty || !selected || GetFocus() != hwnd) return {};
    FocusInfo info{focusLabel, ROLE_SYSTEM_PUSHBUTTON, STATE_SYSTEM_FOCUSABLE | STATE_SYSTEM_FOCUSED};
    auto check = [&](bool checked, long role = ROLE_SYSTEM_CHECKBUTTON) {
        info.role = role;
        if (checked) info.state |= STATE_SYSTEM_CHECKED;
    };
    if (sideFocus != Empty) {
        if (id == SideClose) info.name = tr(L"关闭会话设置", L"Close session settings");
        else {
            auto it = std::ranges::find(sideItems, id, &SideItem::id);
            if (it == sideItems.end()) return {};
            info.name = it->label;
            if (!it->value.empty()) info.name += L" · " + it->value;
            if (!it->note.empty()) info.name += L" · " + it->note;
            if (!it->enabled) info.state |= STATE_SYSTEM_UNAVAILABLE;
            if (id == ViewOnly) {
                check(readOnly);
                info.name = shortcutHint(info.name.c_str(), shortcut::ViewOnly);
            }
        }
        info.name = displayName + L" · " + info.name;
        return info;
    }
    if (id >= AddTab && id < TabEnd) {
        info.name = toolName(id);
        if (id >= TabRow) {
            info.role = ROLE_SYSTEM_PAGETAB;
            if (size_t(id - TabRow) < drawnTabs.size() && drawnTabs[id - TabRow] == this)
                info.state |= STATE_SYSTEM_SELECTED;
        }
    } else if (viewing) {
        info.name = toolName(id);
        if (id == Details) info.name = displayName + L" · " + tabPermission() + L" · " + info.name;
        if (id == QuickText) check(clip.textOnly());
        if (id == Clipboard) info.name += clip.textOnly() ? tr(L" · 仅文字", L" · Text only") :
            clip.full() ? tr(L" · 已开", L" · On") : tr(L" · 已关", L" · Off");
        if (id == TransferMenu) info.name = tr(L"传输 · ", L"Transfer · ") + info.name;
        if (inputPaused()) info.name += tr(L" · 连接不稳定，操作已暂停", L" · Connection unstable. Input paused.");
    } else if (id >= DeviceRow && id < DeviceEnd) {
        auto index = rowOffset + (id - DeviceRow) % 4;
        if (index >= rows.size()) return {};
        const auto& item = rows[index];
        if (id < StarRow) info.role = ROLE_SYSTEM_LISTITEM;
        else if (id < EditRow) {
            auto saved = devices.find(item.address);
            info.name = tr(L"收藏", L"Favorite");
            check(saved && saved->favorite);
        }
        info.name = (item.alias.empty() ? item.address : item.alias) + L" · " + info.name;
    } else if (id >= RemoveRow && id < RecentEnd) {
        info.name = tr(L"移除 ", L"Remove ") + info.name;
    } else switch (id) {
    case NewConnection: info.name = tr(L"新建连接", L"New connection"); break;
    case SaveDevice: info.name = tr(L"保存为设备", L"Save as device"); break;
    case Recent: info.name = tr(L"最近连接", L"Recent connections"); break;
    case ClearRecent: info.name = tr(L"清空历史", L"Clear history"); break;
    case ReviewTarget: info.name = tr(L"核对目标", L"Review target"); break;
    case Reveal: info.name = reveal ? tr(L"隐藏密码", L"Hide password") : tr(L"显示密码", L"Show password"); break;
    case CtrlInfo: info.name = tr(L"左 Ctrl 映射说明", L"Left Ctrl mapping details"); break;
    case Tasks: info.name = tr(L"传输任务", L"Transfer tasks"); break;
    case NextPage: info.name = tr(L"下一页", L"Next page"); break;
    case PreviousPage: info.name = tr(L"上一页", L"Previous page"); break;
    case ViewOnly: check(readOnly); break;
    case RememberAddress: check(rememberAddress); break;
    case RememberAccount: check(rememberAccount); break;
    case RememberPassword: check(rememberPassword); break;
    case ControlMac: check(!readOnly, ROLE_SYSTEM_RADIOBUTTON); break;
    case WatchMac: check(readOnly, ROLE_SYSTEM_RADIOBUTTON); break;
    case Clipboard: check(shareClipboard); break;
    case CopyKeys: check(copyKeys); break;
    case MacKeys: check(macKeys); break;
    case UserHelp:
        info.state |= userHelp ? STATE_SYSTEM_EXPANDED : STATE_SYSTEM_COLLAPSED;
        info.name = userHelp ?
            tr(L"在访达中选「前往」→「个人」，文件夹名就是 Mac 短用户名。收起帮助。",
               L"In Finder choose Go, Home. The folder name is your short name. Close help.") :
            tr(L"在哪里查看 Mac 短用户名？", L"Where can I find my Mac short name?");
        break;
    case CustomizeModes:
        info.state |= customizeModes ? STATE_SYSTEM_EXPANDED : STATE_SYSTEM_COLLAPSED;
        if (!customizeModes) {
            info.name += autoProfile ? tr(L" · 自动画质", L" · Auto picture") : tr(L" · 手动画质", L" · Manual picture");
            info.name += std::wstring(L" · ") + profileName(selectedProfile());
            if (virtualSession()) info.name += highPerformance ? L" · UDP" : L" · TCP";
        }
        break;
    case UseRecommendation:
        if (virtualSession()) info.name += tr(L" · 兼容 TCP，无声音", L" · Compatible TCP, no audio");
        if (hasAdvice()) info.name += std::wstring(L" · ") + profileName(suggestion());
        break;
    case StandardMode: case VirtualDisplay: case TcpVirtual: case HighPerformance:
    case Balanced: case Bandwidth: case Local:
        check(id == selectedChoice(id), ROLE_SYSTEM_RADIOBUTTON);
        break;
    default: break;
    }
    if (info.name.empty()) return {};
    return info;
}

// A Direct2D control has no child HWND. Expose the current keyboard target on the
// client object only for the duration of local focus. Never annotate remote content.
void Window::announceFocus(FocusInfo next) {
    if (next == spoken) return;
    auto props = annotations();
    spoken = std::move(next);
    if (!props) return;
    const MSAAPROPID keys[]{PROPID_ACC_NAME, PROPID_ACC_ROLE, PROPID_ACC_STATE};
    auto number = [&](MSAAPROPID id, long value) {
        VARIANT v{};
        v.vt = VT_I4;
        v.lVal = value;
        return props->SetHwndProp(hwnd, OBJID_CLIENT, CHILDID_SELF, id, v);
    };
    if (spoken.name.empty()) {
        if (FAILED(props->ClearHwndProps(hwnd, OBJID_CLIENT, CHILDID_SELF, keys, 3)))
            OutputDebugStringW(L"CorgiDesk: cannot clear accessible focus.\n");
        return;
    }
    if (FAILED(props->SetHwndPropStr(hwnd, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_NAME, spoken.name.c_str())) ||
        FAILED(number(PROPID_ACC_ROLE, spoken.role)) || FAILED(number(PROPID_ACC_STATE, spoken.state))) {
        props->ClearHwndProps(hwnd, OBJID_CLIENT, CHILDID_SELF, keys, 3);
        OutputDebugStringW(L"CorgiDesk: cannot describe accessible focus.\n");
        return;
    }
    NotifyWinEvent(EVENT_OBJECT_FOCUS, hwnd, OBJID_CLIENT, CHILDID_SELF);
}

} // namespace fit
