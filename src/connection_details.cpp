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
    case Failure::Method: return L"LOGIN_METHOD";
    case Failure::Size: return L"DESKTOP_SIZE";
    case Failure::Protocol: return L"PROTOCOL";
    case Failure::Closed: return L"CLOSED";
    case Failure::AppleRequired: return L"MAC_REQUIRED";
    case Failure::AppleSession: return L"SHARING_DENIED";
    case Failure::EncryptionRequired: return L"ENCRYPTION_REQUIRED";
    case Failure::Media: return L"MEDIA";
    case Failure::MediaNoUdp: return L"MEDIA_NO_UDP";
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
    snapshot.interrupted = session->interrupted;
    snapshot.codec = currentCodec();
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
    if (!previous || previous->highPerformance != highPerformance) return;
    restoreZoom = previous->zoom;
    auto picture = session->picture();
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
    if (picture.canScale && picture.profile != previous->activeProfile) {
        session->lowBandwidth(previous->activeProfile == Profile::Bandwidth);
        picture.lossless = previous->activeProfile == Profile::Local;
        picture.limit = previous->activeProfile == Profile::Bandwidth ? -1 : 0;
    }
    if (picture.lossless != previous->lossless) session->fullQuality(previous->lossless);
    if (picture.canScale && previous->limit != picture.limit) session->limitPicture(previous->limit);
}

void Window::showDiagnostics() {
    if (!viewing && !lastReport) return;
    if (viewing) resetInput();
    auto data = viewing ? report(Failure::None) : *lastReport;
    auto& timing = data.progress;
    // Build from a fixed set of fields. Never copy window titles, exception
    // messages, connection options, remote metadata or transfer paths.
    std::wstring text = L"CorgiDesk " CORGIDESK_VERSION L"    Windows " + windowsVersion() + L" x64\r\n";
    text += data.highPerformance ? tr(L"高性能", L"High Performance") : tr(L"标准模式", L"Standard");
    text += data.profile == Profile::Local ? tr(L" · 局域网", L" · Local network") :
            data.profile == Profile::Bandwidth ? tr(L" · 省流量", L" · Low bandwidth") :
                                                tr(L" · 均衡", L" · Balanced");
    text += L"    ";
    text += data.interrupted && data.failure == Failure::None ? L"PAUSED" : failureCode(data.failure);
    text += L"\r\n\r\n";
    for (size_t i = 0; i <= size_t(timing.phase) && i < size_t(Phase::Desktop); ++i) {
        auto step = Phase(i);
        text += phaseName(step);
        text += L"    " + std::to_wstring(timing.elapsed(step)) + L" ms";
        if (step == timing.phase) text += tr(L"   ·   未完成", L"   ·   Incomplete");
        text += L"\r\n";
    }
    if (timing.phase == Phase::Desktop) {
        text += tr(L"\r\n桌面时长    ", L"\r\nDesktop time    ");
        text += std::to_wstring(timing.elapsed(Phase::Desktop) / 1000) + L" s";
        if (data.dimensions.x) {
            text += L"    " + std::to_wstring(data.dimensions.x) + L" × " + std::to_wstring(data.dimensions.y);
            text += tr(L"    本机缩放 ", L"    Local zoom ") + std::to_wstring(data.zoom) + L"%";
        }
        if (!data.rate.empty()) text += L"\r\n" + data.rate + L"    " + data.codec.label();
        text += tr(L"\r\n延迟和丢包    暂无数据", L"\r\nLatency and packet loss    No data");
        if (data.codec.soundError) text += L"    AUDIO_UNAVAILABLE";
    }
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
