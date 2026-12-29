#include "window.hpp"
#include "dialog.hpp"
#include "windows_clip.hpp"

#include <bit>

namespace fit {
namespace {

const wchar_t* failureCode(Failure reason) {
    switch (reason) {
    case Failure::None: return L"OK";
    case Failure::Dns: return L"DNS";
    case Failure::Connect: return L"CONNECT";
    case Failure::Timeout: return L"TIMEOUT";
    case Failure::Auth: return L"AUTH";
    case Failure::SavedPassword: return L"SAVED_PASSWORD_UNAVAILABLE";
    case Failure::Method: return L"LOGIN_METHOD";
    case Failure::Size: return L"DESKTOP_SIZE";
    case Failure::Protocol: return L"PROTOCOL";
    case Failure::Closed: return L"CLOSED";
    case Failure::AppleRequired: return L"MAC_REQUIRED";
    case Failure::AppleSession: return L"SHARING_DENIED";
    case Failure::EncryptionRequired: return L"ENCRYPTION_REQUIRED";
    case Failure::VirtualDisplay: return L"TCP_VIRTUAL_DISPLAY";
    case Failure::Media: return L"MEDIA";
    case Failure::MediaNoUdp: return L"MEDIA_NO_UDP";
    case Failure::MediaNoPicture: return L"MEDIA_NO_PICTURE";
    case Failure::RemoteEnded: return L"REMOTE_END";
    }
    return L"UNKNOWN";
}

std::wstring windowsVersion() {
    using Version = LONG (WINAPI*)(OSVERSIONINFOW*);
    auto read = std::bit_cast<Version>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW os{};
    os.dwOSVersionInfoSize = sizeof(os);
    if (!read || read(&os) != 0) return L"–";
    return std::to_wstring(os.dwMajorVersion) + L"." + std::to_wstring(os.dwMinorVersion) +
           L"." + std::to_wstring(os.dwBuildNumber);
}

} // namespace

Window::Report Window::report(Failure failure) {
    Report snapshot{};
    snapshot.progress = session->connectionProgress();
    snapshot.failure = failure;
    snapshot.profile = profile;
    snapshot.highPerformance = highPerformance;
    snapshot.tcpVirtual = tcpVirtual;
    snapshot.interrupted = session->interrupted;
    snapshot.codec = currentCodec();
    snapshot.rttUs = session->rttUs;
    snapshot.decodeUs = session->decodeUs;
    snapshot.updateMs = session->updateMs;
    snapshot.pushIntervalUs = session->pushIntervalUs;
    snapshot.reorderWaitMs = session->reorderWaitMs;
    snapshot.published = session->updates;
    snapshot.drawn = renderedFrames;
    snapshot.received = session->videoReceived;
    snapshot.missing = session->videoMissing;
    snapshot.recovered = session->videoRecovered;
    snapshot.units = session->videoUnits;
    snapshot.requests = session->keyRequests;
    if (auto since = session->waitingSince.load()) {
        snapshot.waiting = true;
        snapshot.waitingMs = GetTickCount64() - since;
    }
    snapshot.recoveryMs = session->recoveryMs;
    if (viewing) {
        if (!highPerformance) snapshot.profile = session->picture().profile;
        snapshot.dimensions = canvas.desktopSize();
        snapshot.zoom = int(std::lround(view.scale() * 100));
        snapshot.rate = rate;
    }
    return snapshot;
}

void Window::restorePicture() {
    auto previous = resume;
    resume.reset();
    unfinishedTransfer = false;
    if (!previous || previous->highPerformance != highPerformance || previous->tcpVirtual != tcpVirtual) return;
    auto picture = session->picture();
    // Never apply a different monitor's magnification to the first frame.
    if (!previous->screen && !picture.selected) restoreZoom = previous->zoom;
    if (!picture.available) return;
    if (previous->screen && previous->screen != picture.selected) {
        if (picture.canSelect && std::ranges::any_of(picture.screens, [&](const auto& screen) {
            return screen.id == previous->screen;
        })) session->selectScreen(previous->screen);
        else {
            if (picture.canSelect) session->selectScreen(0);
            clipNotice(tr(L"原显示器不可用，已返回完整桌面", L"Previous display unavailable. Showing all displays."));
        }
    }
    if (previous->profile != profile) return;
    if ((picture.canScale || tcpVirtual) && picture.profile != previous->activeProfile) {
        session->lowBandwidth(previous->activeProfile == Profile::Bandwidth);
        if (tcpVirtual) scheduleDisplay();
        picture.lossless = previous->activeProfile == Profile::Local;
        picture.limit = previous->activeProfile == Profile::Bandwidth ? -1 : 0;
    }
    if (picture.lossless != previous->lossless) session->fullQuality(previous->lossless);
    if (picture.canScale && previous->limit != picture.limit) session->limitPicture(previous->limit);
}

std::wstring Window::diagnosticText(const Report& data) const {
    auto& timing = data.progress;
    // Build from a fixed set of fields. Never copy window titles, exception
    // messages, connection options, remote metadata or transfer paths.
    std::wstring text = L"CorgiDesk " CORGIDESK_VERSION L"    Windows " + windowsVersion() + L" x64\r\n";
    text += modeName(data.tcpVirtual, data.highPerformance);
    text += data.profile == Profile::Local ? tr(L" · 局域网", L" · Local network") :
            data.profile == Profile::Bandwidth ? tr(L" · 省流量", L" · Low bandwidth") :
                                                tr(L" · 均衡", L" · Balanced");
    text += L"    ";
    text += data.interrupted && data.failure == Failure::None ? L"PAUSED" : failureCode(data.failure);
    text += L"\r\n";
    if (data.failure == Failure::MediaNoUdp) {
        text += tr(L"\r\n已协商媒体，但未收到 UDP。请检查双向通路和网关是否改写源端口。"
                   L"\r\n可选兼容 TCP 保留虚拟屏幕，或切回共享原屏。两者均无声音。\r\n",
                   L"\r\nNo UDP after negotiation. Check both directions and whether a gateway rewrites source ports."
                   L"\r\nUse Compatible TCP for a virtual display or Share Mac screen. Both options have no audio.\r\n");
    } else if (data.failure == Failure::MediaNoPicture) {
        text += tr(L"\r\n收到了 UDP 数据，但没有可显示的首帧。请检查视频收包、组帧和解码支持。\r\n",
                   L"\r\nUDP arrived without a usable first picture. Check video packets, frame assembly and decoding.\r\n");
    } else if (data.failure == Failure::RemoteEnded) {
        text += tr(L"\r\nMac 未说明原因。共享可能已到期或被停止。核对目标后可重新登录。\r\n",
                   L"\r\nNo reason was supplied. Sharing may have expired or been stopped. Verify the Mac and sign in again.\r\n");
    }
    if (timing.phase == Phase::Desktop) {
        text += tr(L"\r\n桌面时长    ", L"\r\nDesktop time    ");
        text += std::to_wstring(timing.elapsed(Phase::Desktop) / 1000) + L" s";
        if (data.dimensions.x) {
            text += L"    " + std::to_wstring(data.dimensions.x) + L" × " + std::to_wstring(data.dimensions.y);
            text += tr(L"    本机缩放 ", L"    Local zoom ") + std::to_wstring(data.zoom) + L"%";
        }
        text += L"\r\n" + data.codec.label(chinese);
        if (!data.rate.empty()) text += L"    " + data.rate;
        if (data.codec.audioState() == AudioState::OutputError)
            text += chinese ? L"    AUDIO_UNAVAILABLE · 请检查 Windows 声音输出" : L"    AUDIO_UNAVAILABLE · Check Windows audio output";
        else if (data.codec.soundError) text += L"    AUDIO_UNAVAILABLE";
    }
    if (timing.phase == Phase::Desktop || data.received || data.requests ||
        data.failure == Failure::MediaNoUdp || data.failure == Failure::MediaNoPicture) {
        auto ms = [](uint64_t us) -> std::wstring {
            if (!us) return L"–";
            if (us < 100) return L"<0.1 ms";
            return std::to_wstring(us / 1000) + L"." + std::to_wstring(us / 100 % 10) + L" ms";
        };
        text += L"\r\nTCP RTT    " + ms(data.rttUs) + tr(L"    仅当前 TCP 连接", L"    Current TCP hop only");
        if (data.highPerformance) {
            text += tr(L"\r\n视频 RTP    收到 ", L"\r\nVideo RTP    Received ") + std::to_wstring(data.received);
            text += tr(L"    缺失 ", L"    Missing ") + std::to_wstring(data.missing);
            if (data.received || data.missing) {
                auto tenths = 1000 * data.missing / (data.received + data.missing);
                text += data.missing && !tenths ? L" (<0.1%)" :
                        L" (" + std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10) + L"%)";
            }
            text += tr(L"    乱序补回 ", L"    Recovered ") + std::to_wstring(data.recovered);
            if (data.reorderWaitMs)
                text += tr(L"    乱序等待上限 ", L"    Reorder limit ") + std::to_wstring(data.reorderWaitMs) + L" ms";
            text += tr(L"\r\n组帧 ", L"\r\nAssembled ") + std::to_wstring(data.units);
            text += tr(L"    请求关键帧 ", L"    PLI ") + std::to_wstring(data.requests);
            if (data.waiting) text += tr(L"    等待恢复 ", L"    Waiting ") +
                std::to_wstring(data.waitingMs) + L" ms";
            else if (data.requests) text += tr(L"    上次恢复 ", L"    Last recovery ") +
                std::to_wstring(data.recoveryMs) + L" ms";
        } else {
            text += tr(L"\r\n最近图像更新（含接收）  ", L"\r\nLast update incl. transfer  ");
            text += std::to_wstring(data.updateMs) + L" ms";
            if (data.pushIntervalUs == UINT32_MAX)
                text += tr(L"\r\n画面更新  按需获取", L"\r\nScreen updates  On demand");
            else if (data.pushIntervalUs)
                text += tr(L"\r\n请求推送间隔  ", L"\r\nRequested push interval  ") + ms(data.pushIntervalUs);
        }
        text += tr(L"\r\n最近解码处理  ", L"\r\nDecode & convert  ") + ms(data.decodeUs);
        if (auto path = data.codec.decoder(chinese); !path.empty()) text += L"    " + path;
        text += tr(L"\r\n提交画面 ", L"\r\nPublished ") + std::to_wstring(data.published);
        text += tr(L"    Windows 已绘制 ", L"    Windows drawn ") + std::to_wstring(data.drawn);
    }
    text += L"\r\n\r\n";
    for (size_t i = 0; i <= size_t(timing.phase) && i < size_t(Phase::Desktop); ++i) {
        auto step = Phase(i);
        text += phaseName(step);
        text += L"    " + std::to_wstring(timing.elapsed(step)) + L" ms";
        if (step == timing.phase) text += tr(L"   ·   未完成", L"   ·   Incomplete");
        text += L"\r\n";
    }
    return text;
}

void Window::showDiagnostics() {
    if (!viewing && !lastReport) return;
    if (viewing) resetInput();
    auto data = viewing ? report(Failure::None) : *lastReport;
    auto text = diagnosticText(data);
    auto& timing = data.progress;
    Dialog panel{Dialog::Diagnostics, chinese, tr(L"连接详情", L"Connection details")};
    panel.initialize = [&](HWND dialog) {
        auto heading = data.failure != Failure::None ? explain(data.failure, timing.phase) :
            data.interrupted ? tr(L"操作已暂停，正在等待新的画面。", L"Input paused. Waiting for a new picture.") :
            tr(L"桌面已加密。客户端无法核验这台 Mac 的身份。",
               L"Desktop encrypted. The identity of this Mac is unverified.");
        SetDlgItemTextW(dialog, 401, heading);
        SetDlgItemTextW(dialog, 402, text.c_str());
        SetDlgItemTextW(dialog, 405, tr(L"仅复制框内摘要，不含地址、账号或操作内容。不会自动发送。",
            L"Only the summary above is copied. No addresses, accounts or inputs. Nothing is sent automatically."));
        SetDlgItemTextW(dialog, 701, tr(L"复制诊断摘要", L"Copy summary"));
        SetDlgItemTextW(dialog, IDOK, tr(L"关闭", L"Close"));
    };
    auto opened = session.get();
    if (viewing) panel.tick = [&](HWND dialog) {
        if (!viewing || session.get() != opened) return;
        auto field = GetDlgItem(dialog, 402);
        DWORD start{}, end{};
        SendMessageW(field, EM_GETSEL, WPARAM(&start), LPARAM(&end));
        if (start != end) return; // Do not disturb a selection while copying.
        auto next = diagnosticText(report(Failure::None));
        if (next == text) return;
        auto line = SendMessageW(field, EM_GETFIRSTVISIBLELINE, 0, 0);
        text = std::move(next);
        SetWindowTextW(field, text.c_str());
        SendMessageW(field, EM_LINESCROLL, 0, line);
    };
    panel.command = [&](HWND dialog, int id, int event) {
        if (id != 701 || event != BN_CLICKED) return false;
        auto value = fromWindows(text);
        bool copied = value.code == ClipCode::Text &&
                      writeWindowsText(hwnd, clipboardSequence(hwnd), value.text) == ClipCode::Text;
        SetDlgItemTextW(dialog, 405, copied ? tr(L"已复制到 Windows 剪贴板。", L"Copied to the Windows clipboard.") :
            tr(L"未能复制。请稍后重试。", L"Could not copy. Please try again."));
        return true;
    };
    if (panel.show(hwnd) == -1) {
        auto problem = tr(L"无法打开连接详情。", L"Could not open connection details.");
        if (viewing) clipNotice(problem);
        else { error = problem; redraw(); }
    }
}

} // namespace fit
