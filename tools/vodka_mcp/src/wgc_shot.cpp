// tools/vodka_mcp/src/wgc_shot.cpp
// Captures a single frame from any non-minimized Win32 HWND (including D3D12 / VODKA)
// using Windows.Graphics.Capture WITHOUT focusing or raising the target window.
// Usage: wgc_shot.exe <hwnd_decimal_or_hex> <out.bmp|out.bgra> [--bgra]

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <inspectable.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "windowsapp.lib")

namespace wgc = winrt::Windows::Graphics::Capture;
namespace dx  = winrt::Windows::Graphics::DirectX;
namespace d3d = winrt::Windows::Graphics::DirectX::Direct3D11;

struct __declspec(uuid("A9B3D012-3DF2-4EE3-B8D1-8695F457D3C1")) IDirect3DDxgiInterfaceAccess : ::IUnknown {
    virtual HRESULT __stdcall GetInterface(GUID const& id, void** object) = 0;
};

struct __declspec(uuid("F2CDD966-22AE-5EA1-9596-39289448C273")) IGraphicsCaptureSession3Compat : ::IInspectable {
    virtual HRESULT __stdcall get_IsBorderRequired(boolean* value) = 0;
    virtual HRESULT __stdcall put_IsBorderRequired(boolean value)  = 0;
};

static bool writeBmp24(const char* path, int w, int h, const uint8_t* bgra, int pitch) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const int rowBytes = ((w * 3) + 3) & ~3;
    const uint32_t imgSize = static_cast<uint32_t>(rowBytes * h);

    BITMAPFILEHEADER bfh{};
    bfh.bfType      = 0x4D42;  // 'BM'
    bfh.bfOffBits   = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize      = bfh.bfOffBits + imgSize;

    BITMAPINFOHEADER bih{};
    bih.biSize        = sizeof(BITMAPINFOHEADER);
    bih.biWidth       = w;
    bih.biHeight      = -h;  // top-down
    bih.biPlanes      = 1;
    bih.biBitCount    = 24;
    bih.biCompression = BI_RGB;
    bih.biSizeImage   = imgSize;

    std::fwrite(&bfh, sizeof(bfh), 1, f);
    std::fwrite(&bih, sizeof(bih), 1, f);

    std::vector<uint8_t> row(static_cast<size_t>(rowBytes), 0);
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = bgra + static_cast<size_t>(y) * static_cast<size_t>(pitch);
        for (int x = 0; x < w; ++x) {
            row[static_cast<size_t>(x) * 3 + 0] = src[static_cast<size_t>(x) * 4 + 0];
            row[static_cast<size_t>(x) * 3 + 1] = src[static_cast<size_t>(x) * 4 + 1];
            row[static_cast<size_t>(x) * 3 + 2] = src[static_cast<size_t>(x) * 4 + 2];
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    return true;
}

static bool writeRawBgra(const char* path, int w, int h, const uint8_t* bgra, int pitch) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    uint32_t hdr[2] = {static_cast<uint32_t>(w), static_cast<uint32_t>(h)};
    std::fwrite(hdr, sizeof(uint32_t), 2, f);
    const size_t rowBytes = static_cast<size_t>(w) * 4;
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = bgra + static_cast<size_t>(y) * static_cast<size_t>(pitch);
        std::fwrite(src, 1, rowBytes, f);
    }
    std::fclose(f);
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: wgc_shot.exe <hwnd> <out.bmp> [--bgra]\n");
        return 2;
    }
    HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(std::strtoull(argv[1], nullptr, 0)));
    const char* outPath = argv[2];
    const bool rawBgra = (argc >= 4 && std::strcmp(argv[3], "--bgra") == 0);
    if (!hwnd || !IsWindow(hwnd)) {
        std::fprintf(stderr, "invalid hwnd\n");
        return 3;
    }

    winrt::init_apartment(winrt::apartment_type::multi_threaded);

    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL fl{};
    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION,
        device.put(), &fl, ctx.put());
    if (FAILED(hr)) {
        std::fprintf(stderr, "D3D11CreateDevice failed: 0x%08lX\n", hr);
        return 4;
    }

    winrt::com_ptr<IDXGIDevice> dxgiDevice = device.as<IDXGIDevice>();
    winrt::com_ptr<::IInspectable> inspectable;
    hr = CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice.get(), inspectable.put());
    if (FAILED(hr)) {
        std::fprintf(stderr, "CreateDirect3D11DeviceFromDXGIDevice failed: 0x%08lX\n", hr);
        return 5;
    }
    d3d::IDirect3DDevice winrtDevice = inspectable.as<d3d::IDirect3DDevice>();

    auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    wgc::GraphicsCaptureItem item{nullptr};
    hr = interop->CreateForWindow(
        hwnd,
        winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>(),
        winrt::put_abi(item));
    if (FAILED(hr) || !item) {
        std::fprintf(stderr, "CreateForWindow failed: 0x%08lX\n", hr);
        return 6;
    }

    auto size = item.Size();
    if (size.Width <= 0 || size.Height <= 0) {
        std::fprintf(stderr, "window has zero size\n");
        return 7;
    }

    auto pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
        winrtDevice,
        dx::DirectXPixelFormat::B8G8R8A8UIntNormalized,
        1,
        size);
    auto session = pool.CreateCaptureSession(item);
    try { session.IsCursorCaptureEnabled(false); } catch (...) {}
    try {
        auto s3 = session.try_as<IGraphicsCaptureSession3Compat>();
        if (s3) s3->put_IsBorderRequired(false);
    } catch (...) {}

    HANDLE gotFrame = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    winrt::com_ptr<ID3D11Texture2D> staging;
    int capW = 0, capH = 0;

    auto token = pool.FrameArrived([&](wgc::Direct3D11CaptureFramePool const& sender, winrt::Windows::Foundation::IInspectable const&) {
        auto frame = sender.TryGetNextFrame();
        if (!frame) return;
        auto access = frame.Surface().as<IDirect3DDxgiInterfaceAccess>();
        winrt::com_ptr<ID3D11Texture2D> tex;
        if (SUCCEEDED(access->GetInterface(__uuidof(ID3D11Texture2D), tex.put_void())) && tex) {
            D3D11_TEXTURE2D_DESC desc{};
            tex->GetDesc(&desc);
            capW = static_cast<int>(desc.Width);
            capH = static_cast<int>(desc.Height);
            desc.Usage          = D3D11_USAGE_STAGING;
            desc.BindFlags      = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags      = 0;
            if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.put()))) {
                ctx->CopyResource(staging.get(), tex.get());
                SetEvent(gotFrame);
            }
        }
        frame.Close();
    });

    session.StartCapture();
    DWORD wr = WaitForSingleObject(gotFrame, 3000);
    pool.FrameArrived(token);
    session.Close();
    pool.Close();
    CloseHandle(gotFrame);

    if (wr != WAIT_OBJECT_0 || !staging) {
        std::fprintf(stderr, "timeout waiting for WGC frame\n");
        return 8;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = ctx->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        std::fprintf(stderr, "Map failed: 0x%08lX\n", hr);
        return 9;
    }
    bool ok = rawBgra
        ? writeRawBgra(outPath, capW, capH, static_cast<const uint8_t*>(mapped.pData), static_cast<int>(mapped.RowPitch))
        : writeBmp24(outPath, capW, capH, static_cast<const uint8_t*>(mapped.pData), static_cast<int>(mapped.RowPitch));
    ctx->Unmap(staging.get(), 0);
    return ok ? 0 : 10;
}
