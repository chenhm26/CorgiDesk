#include "web_audio.hpp"
#include "local_files.hpp"
#include <shlwapi.h>
#include <wincrypt.h>
#include <wrl/client.h>
#include <WebView2.h>
#include <atomic>
#include <bit>
#include <cstring>
#include <utility>
#include <vector>

// MinGW doesn't synthesize __uuidof from MIDL_INTERFACE attributes.
__CRT_UUID_DECL(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
                0x4e8a3389,0xc9d8,0x4bd2,0xb6,0xb5,0x12,0x4f,0xee,0x6c,0xc1,0x4d)
__CRT_UUID_DECL(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
                0x6c4819f3,0xc9b7,0x4260,0x81,0x27,0xc9,0xf5,0xbd,0xe7,0xf6,0x8c)
__CRT_UUID_DECL(ICoreWebView2WebResourceRequestedEventHandler,
                0xab00b74c,0x15f1,0x4646,0x80,0xe8,0xe7,0x63,0x41,0xd2,0x5d,0x71)
__CRT_UUID_DECL(ICoreWebView2WebMessageReceivedEventHandler,
                0x57213f19,0x00e6,0x49fa,0x8e,0x07,0x89,0x8e,0xa0,0x1e,0xcb,0xd2)
__CRT_UUID_DECL(ICoreWebView2ProcessFailedEventHandler,
                0x79e0aea4,0x990b,0x42d9,0xaa,0x1d,0x0f,0xcc,0x2e,0x5b,0xc7,0xf1)

namespace fit::apple::media {
using Microsoft::WRL::ComPtr;
namespace {
// WebCodecs requires a secure context. Serve only this constant page from memory.
// zDesk (MIT) measured the Apple AAC-ELD config and Chromium's generic AAC label.
constexpr wchar_t origin[] = L"https://audio.invalid/";
constexpr char page[] = R"HTML(<!doctype html><meta charset=utf-8>
<meta http-equiv="Content-Security-Policy"
      content="default-src 'none'; script-src 'unsafe-inline'; base-uri 'none'; form-action 'none'">
<script>
const send = value => chrome.webview.postMessage(value);
function output(frame) {
    try {
        if (frame.sampleRate !== 48000 || frame.numberOfChannels !== 2 || frame.numberOfFrames !== 480)
            throw new Error("Unexpected PCM format");
        const pcm = new Int16Array(960);
        frame.copyTo(pcm, {format: "s16", planeIndex: 0});
        send(btoa(String.fromCharCode(...new Uint8Array(pcm.buffer))));
    } catch {
        send("error");
    } finally {
        frame.close();
    }
}
function openDecoder() {
    const error = e => send(e.name === "EncodingError" ? "rejected" : "error");
    const decoder = new AudioDecoder({output, error});
    decoder.configure({codec: "mp4a.40.2", numberOfChannels: 2, sampleRate: 48000,
                       description: new Uint8Array([248, 230, 80, 0])});
    return decoder;
}
try {
    let timestamp = 0;
    let decoder = openDecoder();
    chrome.webview.addEventListener("message", event => {
        try {
            if (decoder.state === "closed") decoder = openDecoder();
            const data = Uint8Array.from(atob(event.data), c => c.charCodeAt(0));
            decoder.decode(new EncodedAudioChunk({type: "key", timestamp, data}));
            timestamp += 10000;
        } catch {
            send("error");
        }
    });
    send("ready");
} catch {
    send("error");
}
</script>)HTML";

// One loader per controller. Never resolve a DLL from the working directory.
// Hold a read lock while checking the bytes against the embedded, pinned SDK.
struct Loader {
    std::wstring path;
    HMODULE module{};

    bool unpack() {
        auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(51), MAKEINTRESOURCEW(10));
        if (!resource) return false;
        auto data = LockResource(LoadResource(nullptr, resource));
        DWORD size = SizeofResource(nullptr, resource);
        GUID id{};
        wchar_t text[40]{};
        if (!data || !size || FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, text, 40)) return false;
        auto base = localFile(text, true);
        if (base.empty()) return false;
        auto target = base + L".dll";
        std::vector<BYTE> check(size);
        auto file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        path = std::move(target);
        DWORD n{};
        bool ok = WriteFile(file, data, size, &n, nullptr) && n == size;
        CloseHandle(file);
        if (!ok) return false;
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER length{};
        if (GetFileSizeEx(file, &length) && length.QuadPart == size &&
            ReadFile(file, check.data(), size, &n, nullptr) && n == size && !memcmp(check.data(), data, n))
            module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        CloseHandle(file);
        return module != nullptr;
    }
    ~Loader() {
        if (module) FreeLibrary(module);
        if (!path.empty()) DeleteFileW(path.c_str());
    }
};

struct Text {
    LPWSTR data{};
    ~Text() { CoTaskMemFree(data); }
};
} // namespace

using EnvironmentReady = ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
using ControllerReady = ICoreWebView2CreateCoreWebView2ControllerCompletedHandler;
using Resource = ICoreWebView2WebResourceRequestedEventHandler;
using Message = ICoreWebView2WebMessageReceivedEventHandler;
using Crashed = ICoreWebView2ProcessFailedEventHandler;

struct WebAudio::Impl final : EnvironmentReady, ControllerReady, Resource, Message, Crashed {
    std::atomic<ULONG> refs{1};
    Sink sink;
    Loader loader;
    HWND host{};
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
    bool ready{}, failed{}, rejected{};

    explicit Impl(Sink callback) : sink(std::move(callback)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (id == IID_IUnknown || id == __uuidof(EnvironmentReady)) *out = static_cast<EnvironmentReady*>(this);
        else if (id == __uuidof(ControllerReady)) *out = static_cast<ControllerReady*>(this);
        else if (id == __uuidof(Resource)) *out = static_cast<Resource*>(this);
        else if (id == __uuidof(Message)) *out = static_cast<Message*>(this);
        else if (id == __uuidof(Crashed)) *out = static_cast<Crashed*>(this);
        else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto remaining = --refs;
        if (!remaining) delete this;
        return remaining;
    }

    bool start() {
        if (!loader.unpack()) return false;
        auto create = std::bit_cast<decltype(&CreateCoreWebView2EnvironmentWithOptions)>(
            GetProcAddress(loader.module, "CreateCoreWebView2EnvironmentWithOptions"));
        auto profile = localFile(L"WebView2", true);
        if (!create || profile.empty()) return false;
        host = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
        return host && SUCCEEDED(create(nullptr, profile.c_str(), nullptr, this));
    }

    void close() {
        sink = {};
        if (controller) controller->Close();
        view.Reset();
        controller.Reset();
        environment.Reset();
        if (host) DestroyWindow(host);
        host = nullptr;
    }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Environment* env) override {
        if (!host) return S_OK;
        environment = env;
        failed = FAILED(result) || !env || FAILED(env->CreateCoreWebView2Controller(host, this));
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Controller* control) override {
        if (!host) return S_OK;
        controller = control;
        EventRegistrationToken token{};
        // The native popup stays hidden. Background scheduling can stall
        // audio messages for seconds under load, so only hide the standby page.
        failed = FAILED(result) || !control || FAILED(control->put_IsVisible(sink ? TRUE : FALSE)) ||
            FAILED(control->get_CoreWebView2(&view)) ||
            FAILED(view->add_ProcessFailed(this, &token));
        if (failed) return S_OK;
        // A standby controller stays on about:blank. It never receives a
        // session, audio packet, decoder script, or message callback.
        if (!sink) {
            ready = true;
            return S_OK;
        }
        failed = FAILED(view->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL)) ||
            FAILED(view->add_WebResourceRequested(this, &token)) ||
            FAILED(view->add_WebMessageReceived(this, &token)) || FAILED(view->Navigate(origin));
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) override {
        if (!host) return S_OK;
        ComPtr<ICoreWebView2WebResourceRequest> request;
        ComPtr<ICoreWebView2WebResourceResponse> response;
        Text uri;
        bool allowed = SUCCEEDED(args->get_Request(&request)) && SUCCEEDED(request->get_Uri(&uri.data)) &&
                       uri.data && wcscmp(origin, uri.data) == 0;
        ComPtr<IStream> body;
        if (allowed) body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(page), sizeof(page)-1));
        if (FAILED(environment->CreateWebResourceResponse(body.Get(), allowed ? 200 : 403,
                allowed ? L"OK" : L"Forbidden", L"Content-Type: text/html\r\nCache-Control: no-store", &response)) ||
            FAILED(args->put_Response(response.Get()))) failed = true;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) override {
        failed = true;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (!sink) return S_OK;
        Text uri, message;
        if (FAILED(args->get_Source(&uri.data)) || !uri.data || wcscmp(origin, uri.data) ||
            FAILED(args->TryGetWebMessageAsString(&message.data)) || !message.data) return S_OK;
        if (!wcscmp(message.data, L"ready")) {
            ready = true;
            return S_OK;
        }
        if (!wcscmp(message.data, L"rejected")) {
            rejected = true;
            return S_OK;
        }
        Pcm pcm{};
        DWORD n = sizeof(pcm);
        if (wcslen(message.data) == 2560 && CryptStringToBinaryW(message.data, 2560,
                CRYPT_STRING_BASE64, reinterpret_cast<BYTE*>(pcm.data()), &n, nullptr, nullptr) && n == sizeof(pcm))
            sink(pcm);
        else failed = true;
        return S_OK;
    }
};

WebAudio::WebAudio(Sink sink) : impl(new Impl(std::move(sink))) {
    impl->failed = !impl->start();
}
WebAudio::~WebAudio() {
    impl->close();
    impl->Release();
}
bool WebAudio::ready() const { return impl->ready; }
bool WebAudio::failed() const { return impl->failed; }
bool WebAudio::takeRejection() { return std::exchange(impl->rejected, false); }

bool WebAudio::send(std::string_view packet) {
    wchar_t encoded[5500]{};
    DWORD count = std::size(encoded);
    return impl->sink && ready() && packet.size() <= 4096 &&
           CryptBinaryToStringW(reinterpret_cast<const BYTE*>(packet.data()), DWORD(packet.size()),
                                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encoded, &count) &&
           SUCCEEDED(impl->view->PostWebMessageAsString(encoded));
}

AudioStandby::~AudioStandby() {
    if (timer) KillTimer(nullptr, timer);
}

void AudioStandby::touch(uint64_t now) {
    // A thread timer survives closure of the tab that first played audio.
    if (!timer) {
        timer = SetTimer(nullptr, 0, 1000, nullptr);
        if (!timer) return;
        blank.emplace(WebAudio::Sink{});
    }
    deadline = now + idleMs;
}

void AudioStandby::expire(uint64_t now) {
    if (!timer || now < deadline) return;
    KillTimer(nullptr, timer);
    timer = 0;
    blank.reset();
}
} // namespace fit::apple::media
