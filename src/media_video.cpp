#include "media_video.hpp"
#include <windows.h>
#include <d3d10.h>
#include <d3d11.h>
#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <wrl/client.h>
#include <bit>

namespace fit::apple::media {
using Microsoft::WRL::ComPtr;
namespace {
// Load only for a high-performance connection. Standard mode also works on Windows N.
struct Platform {
    HMODULE library = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    bool apartment{}, started{};

    template<class T> T load(const char* name) {
        return library ? std::bit_cast<T>(GetProcAddress(library, name)) : nullptr;
    }
    decltype(&MFCreateSample) sample = load<decltype(sample)>("MFCreateSample");
    decltype(&MFCreateMemoryBuffer) buffer = load<decltype(buffer)>("MFCreateMemoryBuffer");
    decltype(&MFCreateMediaType) mediaType = load<decltype(mediaType)>("MFCreateMediaType");
    decltype(&MFTEnumEx) enumerate = load<decltype(enumerate)>("MFTEnumEx");
    decltype(&MFCreateDXGIDeviceManager) manager = load<decltype(manager)>("MFCreateDXGIDeviceManager");
    decltype(&MFShutdown) shutdown = load<decltype(shutdown)>("MFShutdown");

    void start() {
        auto startup = load<decltype(&MFStartup)>("MFStartup");
        apartment = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        if (!apartment || !startup || !sample || !buffer || !mediaType || !enumerate ||
            !shutdown || FAILED(startup(MF_VERSION, MFSTARTUP_LITE))) throw Failure::Media;
        started = true;
    }
    ~Platform() {
        if (started) shutdown();
        if (apartment) CoUninitialize();
        if (library) FreeLibrary(library);
    }
};

struct Lock {
    IMFMediaBuffer* buffer;
    BYTE* data{};
    DWORD length{};
    explicit Lock(IMFMediaBuffer* b) : buffer(b) {
        if (FAILED(b->Lock(&data, nullptr, &length))) buffer = nullptr;
    }
    ~Lock() { if (buffer) buffer->Unlock(); }
};

struct Format {
    UINT32 width{}, height{}, stride{};
    bool ayuv{}, full{}, hd{};

    bool read(IMFMediaType* type, Point visible) {
        GUID subtype{};
        if (FAILED(type->GetGUID(MF_MT_SUBTYPE, &subtype))) return false;
        ayuv = subtype == MFVideoFormat_AYUV;
        if (!ayuv && subtype != MFVideoFormat_NV12) return false;
        UINT64 dimensions{};
        if (FAILED(type->GetUINT64(MF_MT_FRAME_SIZE, &dimensions))) return false;
        width = UINT32(dimensions >> 32);
        height = UINT32(dimensions);
        if (width != UINT32(visible.x) || height != UINT32(visible.y)) {
            // Some MFTs round dimensions up to macroblock boundaries.
            MFVideoArea crop{};
            if (width < UINT32(visible.x) || height < UINT32(visible.y) ||
                width > 4096 || height > 4096 ||
                FAILED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<BYTE*>(&crop),
                                     sizeof(crop), nullptr)) ||
                crop.OffsetX.value || crop.OffsetY.value ||
                crop.Area.cx != visible.x || crop.Area.cy != visible.y) return false;
        }
        if (!ayuv && ((width | height) & 1)) return false;
        UINT32 minimum = width * (ayuv ? 4 : 1);
        if (FAILED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride))) stride = minimum;
        UINT32 range{}, matrix{};
        type->GetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, &range);
        type->GetUINT32(MF_MT_YUV_MATRIX, &matrix);
        full = range == MFNominalRange_0_255;
        hd = matrix ? matrix == MFVideoTransferMatrix_BT709 : height >= 720;
        return stride >= minimum && stride <= 32768;
    }

    bool convert(IMFSample* sample, Point size, std::vector<uint32_t>& pixels) const {
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) return false;
        Lock src(buffer.Get());
        if (!src.buffer || src.length < size_t(stride) * (ayuv ? height : height + height / 2)) return false;
        convert(src.data, stride, height, size, pixels);
        return true;
    }

    void convert(const BYTE* data, UINT pitch, UINT rows, Point size, std::vector<uint32_t>& pixels) const {
        pixels.resize(size_t(size.x) * size.y);
        // Fixed-point BT.601/709, with separate coefficients for full-range samples.
        int rv = hd ? (full ? 403 : 459) : (full ? 359 : 409);
        int gu = hd ? (full ? 48 : 55) : (full ? 88 : 100);
        int gv = hd ? (full ? 120 : 136) : (full ? 183 : 208);
        int bu = hd ? (full ? 475 : 541) : (full ? 454 : 516);
        auto clip = [](int n) { return uint32_t(std::clamp((n + 128) >> 8, 0, 255)); };
        for (int y = 0; y < size.y; ++y) {
            auto row = data + y * pitch;
            auto uv = ayuv ? row : data + (rows + y / 2) * pitch;
            auto dst = pixels.data() + y * size.x;
            for (int x = 0; x < size.x; ++x) {
                int luma = ayuv ? row[4*x+2] : row[x];
                int u = (ayuv ? uv[4*x+1] : uv[x & ~1]) - 128;
                int v = (ayuv ? uv[4*x] : uv[x | 1]) - 128;
                int l = full ? luma * 256 : (luma - 16) * 298;
                dst[x] = 0xff000000u | (clip(l + rv * v) << 16) |
                         (clip(l - gu * u - gv * v) << 8) | clip(l + bu * u);
            }
        }
    }
};

// The decoder owns the DXGI samples. Copy just the selected array slice into a
// reusable staging texture, then use the same colour conversion as the CPU path.
struct VideoDevice {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IMFDXGIDeviceManager> manager;
    ComPtr<ID3D11Texture2D> staging;

    bool start(const Platform& mf, IMFTransform* transform) {
        if (!mf.manager) return false;
        // D3D11 workers can outlive the device. Load on first use and keep one
        // reference until process exit, including across resizes and reconnects.
        static const auto module = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) return false;
        auto create = std::bit_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(module, "D3D11CreateDevice"));
        constexpr UINT flags = D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        if (!create || FAILED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
                                     D3D11_SDK_VERSION, &device, nullptr, &context))) return false;
        ComPtr<ID3D10Multithread> threads;
        if (FAILED(device.As(&threads))) return false;
        threads->SetMultithreadProtected(TRUE);
        UINT token{};
        return SUCCEEDED(mf.manager(&token, &manager)) && SUCCEEDED(manager->ResetDevice(device.Get(), token)) &&
               SUCCEEDED(transform->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, ULONG_PTR(manager.Get())));
    }

    bool read(IMFSample* sample, const Format& format, Point size, std::vector<uint32_t>& pixels) {
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFDXGIBuffer> dxgi;
        ComPtr<ID3D11Texture2D> texture;
        UINT index{};
        if (format.ayuv || FAILED(sample->GetBufferByIndex(0, &buffer)) || FAILED(buffer.As(&dxgi)) ||
            FAILED(dxgi->GetResource(IID_PPV_ARGS(&texture))) || FAILED(dxgi->GetSubresourceIndex(&index)))
            return false;
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        ComPtr<ID3D11Device> source;
        texture->GetDevice(&source);
        if (source.Get() != device.Get() || desc.Format != DXGI_FORMAT_NV12 ||
            !(desc.BindFlags & D3D11_BIND_DECODER) || desc.MipLevels != 1 || index >= desc.ArraySize ||
            desc.Width < format.width || desc.Height < format.height || desc.SampleDesc.Count != 1) return false;
        if (staging) {
            D3D11_TEXTURE2D_DESC previous{};
            staging->GetDesc(&previous);
            if (previous.Width != desc.Width || previous.Height != desc.Height) staging.Reset();
        }
        if (!staging) {
            desc.ArraySize = 1;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.BindFlags = desc.MiscFlags = 0;
            if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) return false;
        }
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), index, nullptr);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
        struct Unmap {
            VideoDevice& owner;
            ~Unmap() { owner.context->Unmap(owner.staging.Get(), 0); }
        } unmap{*this};
        // The NV12 chroma plane starts after all allocated rows, including padding.
        if (!mapped.pData || mapped.RowPitch < desc.Width) return false;
        format.convert(static_cast<const BYTE*>(mapped.pData), mapped.RowPitch, desc.Height, size, pixels);
        return true;
    }
};

// Synthetic red 320x180 HEVC RExt IDR (x265, i444, 8 bit, full range, BT.709).
// An installed Main/Main10 decoder alone cannot decode the Mac's 4:4:4 stream.
constexpr char probe[] =
    "\x00\x00\x00\x01\x40\x01\x0c\x01\xff\xff\x04\x08\x00\x00\x03\x00\x9e\x38\x00\x00\x03\x00\x00\x3c"
    "\x92\x80\x90\x00\x00\x00\x01\x42\x01\x01\x04\x08\x00\x00\x03\x00\x9e\x38\x00\x00\x03\x00\x00\x3c"
    "\x90\x01\x41\x01\x73\xe5\xcb\x25\x49\x26\x57\x37\x02\x02\x01\x04\x00\x00\x0f\xa0\x00\x01\xd4\xc0"
    "\x20\x00\x00\x00\x01\x44\x01\xc1\x72\x86\x0c\x42\x24\x00\x00\x01\x28\x01\xaf\x08\x60\xf9\xee\x97"
    "\x7f\xfa\x91\x9f\xc9\x85\x2e\x6b\xfb\xf9\xfc\xae\xa4\xd9\xb6\x01\x44\x2b\x89\xc0\x00\x00\x03\x00"
    "\x00\x03\x00\x00\x03\x00\x00\x03\x00\x00\x03\x00\x00\x03\x00\x00\x09\x08";

struct Candidates {
    IMFActivate** list{};
    UINT32 count{};
    ~Candidates() {
        for (UINT32 i = 0; i < count; ++i) list[i]->Release();
        CoTaskMemFree(list);
    }
};
} // namespace

struct VideoDecoder::Impl {
    Platform mf;
    std::unique_ptr<VideoDevice> gpu;
    bool allowHardware{}, hardwareActive{};
    ComPtr<IMFActivate> activation;
    ComPtr<IMFTransform> transform;
    ComPtr<IMFActivate> hevc;
    ComPtr<IMFSample> output;
    Format format;
    Point size{};
    int codec{};
    unsigned refreshHz{};
    int64_t frameIndex{};
    std::vector<uint32_t> pixels;

    ~Impl() { reset(); }

    void reset() {
        if (codec) {
            transform->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
            transform->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        }
        output.Reset();
        if (gpu) transform->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, 0);
        // DetachObject is optional. Shut down the cached transform before
        // dropping its device or reusing this activation for software fallback.
        if (activation) activation->ShutdownObject();
        transform.Reset();
        activation.Reset();
        gpu.reset();
        hardwareActive = false;
        codec = 0;
        frameIndex = 0;
    }

    bool configureOutput() {
        output.Reset();
        if (gpu) gpu->staging.Reset();
        for (DWORD i = 0; i < 32; ++i) {
            ComPtr<IMFMediaType> type;
            if (FAILED(transform->GetOutputAvailableType(0, i, &type))) return false;
            if (!format.read(type.Get(), size) || FAILED(transform->SetOutputType(0, type.Get(), 0))) continue;
            MFT_OUTPUT_STREAM_INFO info{};
            if (FAILED(transform->GetOutputStreamInfo(0, &info))) return false;
            if (info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) return true;
            if (gpu) return (info.dwFlags & MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES) != 0;
            if (!info.cbSize || info.cbSize > 64 * 1024 * 1024) return false;
            ComPtr<IMFMediaBuffer> buffer;
            return SUCCEEDED(mf.sample(&output)) && SUCCEEDED(mf.buffer(info.cbSize, &buffer)) &&
                   SUCCEEDED(output->AddBuffer(buffer.Get()));
        }
        return false;
    }

    bool open(IMFActivate* candidate, int type, Point target, bool useDevice = false) {
        reset();
        size = target;
        if (FAILED(candidate->ActivateObject(IID_PPV_ARGS(&transform)))) return false;
        activation = candidate;
        ComPtr<IMFAttributes> attributes;
        if (SUCCEEDED(transform->GetAttributes(&attributes))) attributes->SetUINT32(MF_LOW_LATENCY, TRUE);
        if (useDevice) {
            UINT32 aware{};
            if (!attributes || FAILED(attributes->GetUINT32(MF_SA_D3D11_AWARE, &aware)) || !aware) return false;
            auto device = std::make_unique<VideoDevice>();
            if (!device->start(mf, transform.Get())) return false;
            gpu = std::move(device);
        }
        ComPtr<IMFMediaType> input;
        if (FAILED(mf.mediaType(&input)) || FAILED(input->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
            FAILED(input->SetGUID(MF_MT_SUBTYPE, type == 100 ? MFVideoFormat_HEVC : MFVideoFormat_H264)) ||
            FAILED(input->SetUINT64(MF_MT_FRAME_SIZE, (UINT64(size.x) << 32) | size.y)) ||
            FAILED(input->SetUINT64(MF_MT_FRAME_RATE, (UINT64(refreshHz) << 32) | 1)) ||
            FAILED(input->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)) ||
            FAILED(transform->SetInputType(0, input.Get(), 0)) || !configureOutput()) return false;
        transform->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        transform->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        codec = type;
        return true;
    }

    bool decode(std::string_view unit, bool& produced) {
        ComPtr<IMFSample> input;
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(mf.sample(&input)) || FAILED(mf.buffer(DWORD(unit.size()), &buffer))) return false;
        {
            Lock dest(buffer.Get());
            if (!dest.buffer) return false;
            std::memcpy(dest.data, unit.data(), unit.size());
        }
        const auto pts = videoSampleTime(frameIndex, refreshHz);
        const auto duration = videoSampleTime(frameIndex + 1, refreshHz) - pts;
        if (FAILED(buffer->SetCurrentLength(DWORD(unit.size()))) || FAILED(input->AddBuffer(buffer.Get())) ||
            FAILED(input->SetSampleTime(pts)) || FAILED(input->SetSampleDuration(duration))) return false;
        const bool first = frameIndex == 0;
        ++frameIndex;
        auto hr = transform->ProcessInput(0, input.Get(), 0);
        if (hr == MF_E_NOTACCEPTING && readPictures(produced))
            hr = transform->ProcessInput(0, input.Get(), 0);
        if (FAILED(hr) || !readPictures(produced)) return false;
        // The Windows H.264 software MFT can ask for input just before the
        // initial format change. Check once more without resubmitting the IDR.
        if (first && !produced && !gpu && codec == 123) return readPictures(produced);
        return true;
    }

    bool readPictures(bool& produced) {
        // Drain a synchronous MFT until it asks for more input. Reordered pictures can
        // yield zero or several outputs. Keep the latest image for the next UI upload.
        for (int i = 0; i < 32; ++i) {
            MFT_OUTPUT_DATA_BUFFER result{};
            // A reused MFT buffer must be empty before each ProcessOutput.
            if (output) {
                ComPtr<IMFMediaBuffer> previous;
                if (FAILED(output->GetBufferByIndex(0, &previous)) ||
                    FAILED(previous->SetCurrentLength(0))) return false;
            }
            result.pSample = output.Get();
            DWORD status{};
            auto hr = transform->ProcessOutput(0, 1, &result, &status);
            if (result.pEvents) result.pEvents->Release();
            ComPtr<IMFSample> supplied;
            if (result.pSample != output.Get()) supplied.Attach(result.pSample);
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return true;
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE && configureOutput()) continue;
            if (FAILED(hr)) return false;
            if ((result.dwStatus & MFT_OUTPUT_DATA_BUFFER_NO_SAMPLE) == MFT_OUTPUT_DATA_BUFFER_NO_SAMPLE)
                continue;
            if (!result.pSample) return false;
            if (gpu) {
                if (!gpu->read(result.pSample, format, size, pixels)) return false;
            } else if (!format.convert(result.pSample, size, pixels)) return false;
            produced = true;
        }
        return false;
    }

    bool select(int type, Point target) {
        if (hevc && type == 100) return open(hevc.Get(), type, target);
        Candidates choices;
        MFT_REGISTER_TYPE_INFO input{MFMediaType_Video, type == 100 ? MFVideoFormat_HEVC : MFVideoFormat_H264};
        if (FAILED(mf.enumerate(MFT_CATEGORY_VIDEO_DECODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER,
                                &input, nullptr, &choices.list, &choices.count))) return false;
        if (type == 123 && allowHardware) {
            for (UINT32 i = 0; i < choices.count; ++i)
                if (open(choices.list[i], type, target, true)) return true;
            allowHardware = false;
        }
        for (UINT32 i = 0; i < choices.count; ++i) {
            if (!open(choices.list[i], type, target)) continue;
            if (type == 123) return true;
            bool produced = false;
            if (decode({probe, sizeof(probe)-1}, produced) && produced &&
                (pixels.front() & 0xff0000) > 0xc00000 &&
                (pixels.front() & 0xffff) < 0x3030) {
                hevc = choices.list[i];
                return true;
            }
        }
        return false;
    }
};

VideoDecoder::VideoDecoder(bool allowHardware, unsigned refreshHz) : impl(std::make_unique<Impl>()) {
    impl->refreshHz = std::max(minimumVirtualHz, refreshHz);
    impl->allowHardware = allowHardware;
    impl->mf.start();
    impl->select(100, {320, 180});
    reset();
}
VideoDecoder::~VideoDecoder() = default;
void VideoDecoder::reset() { impl->reset(); }
bool VideoDecoder::hardwareActive() const { return impl->hardwareActive; }
bool VideoDecoder::supportsHevc() const { return impl->hevc != nullptr; }

VideoResult VideoDecoder::submit(int type, std::string_view unit, bool keyframe, Point size, Frames& frames) {
    if ((type != 123 && (type != 100 || !supportsHevc())) || unit.empty() || unit.size() > 13 * 1024 * 1024 ||
        size.x <= 0 || size.y <= 0 || size.x > 4096 || size.y > 4096 || size.x * size.y > 4096 * 2304)
        return VideoResult::NeedKeyframe;
    if (impl->codec != type || impl->size != size) {
        if (!keyframe) return VideoResult::NeedKeyframe;
        if (!impl->select(type, size)) throw Failure::Media;
    }
    bool produced = false;
    if (!impl->decode(unit, produced)) {
        // After a device failure, retry an IDR immediately. A delta frame needs
        // a fresh IDR from the existing PLI recovery path before switching.
        bool retry = impl->gpu && keyframe;
        if (impl->gpu) impl->allowHardware = false;
        reset();
        produced = false;
        if (!retry || !impl->select(type, size) || !impl->decode(unit, produced)) {
            reset();
            return VideoResult::NeedKeyframe;
        }
    }
    if (!produced) return VideoResult::Buffered;
    impl->hardwareActive = bool(impl->gpu);
    bool wake = frames.publish(size.x, size.y, impl->pixels.data(), size.x, {{0, 0, size.x, size.y}});
    return wake ? VideoResult::PublishedAndWake : VideoResult::Published;
}
} // namespace fit::apple::media
