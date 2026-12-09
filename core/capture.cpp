#include "capture.h"

#include <dcomp.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <atomic>
#include <cstdio>
#include <iterator>
#include <memory>
#include <stdexcept>

namespace capture = winrt::Windows::Graphics::Capture;
namespace graphics = winrt::Windows::Graphics;
namespace directx = winrt::Windows::Graphics::DirectX;
using directx::Direct3D11::IDirect3DDevice;

namespace {
LRESULT CALLBACK overlayProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(window, message, wParam, lParam);
}

struct Overlay {
    HWND window{};
    HINSTANCE instance{GetModuleHandleW(nullptr)};
    bool visible{};
    com_ptr<IDCompositionDevice> composition;
    com_ptr<IDCompositionTarget> target;
    com_ptr<IDCompositionVisual> visual;
    com_ptr<IDXGISwapChain1> swap, displayed;
    com_ptr<ID3D11RenderTargetView> output;
    com_ptr<ID3D11Texture2D> crop;
    com_ptr<ID3D11ShaderResourceView> input;
    UINT width{}, height{}, displayedWidth{}, displayedHeight{}, fittedWidth{}, fittedHeight{};

    Overlay() = default;
    ~Overlay() {
        if (window) DestroyWindow(window);
    }

    void start(Device& gpu) {
        // All workers use the same process-wide class. Each owns its HWND on its own thread.
        static const ATOM registration = [] {
            WNDCLASSW windowClass{};
            windowClass.lpfnWndProc = overlayProc;
            windowClass.hInstance = GetModuleHandleW(nullptr);
            windowClass.lpszClassName = effectOverlayClass;
            windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
            const auto atom = RegisterClassW(&windowClass);
            if (!atom) winrt::throw_last_error();
            return atom;
        }();
        window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
            WS_EX_TOOLWINDOW, MAKEINTATOM(registration), L"Shoji overlay",
            WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
        if (!window || !SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA))
            winrt::throw_last_error();
        // Every capture must see the desktop before effects from any Shoji worker.
        {
            if (!SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE)) winrt::throw_last_error();
            DWORD affinity{};
            if (!GetWindowDisplayAffinity(window, &affinity) || affinity != WDA_EXCLUDEFROMCAPTURE)
                throw std::runtime_error("Capture exclusion affinity could not be confirmed");
        }
        check_hresult(DCompositionCreateDevice(gpu.dxgi.get(), IID_PPV_ARGS(composition.put())));
        check_hresult(composition->CreateTargetForHwnd(window, TRUE, target.put()));
        check_hresult(composition->CreateVisual(visual.put()));
        check_hresult(target->SetRoot(visual.get()));
    }

    void hide() {
        if (visible) ShowWindow(window, SW_HIDE);
        visible = false;
    }

    // Placement failures hide the overlay; the worker retries on the next frame.
    void place(const RECT& rect, bool show, HWND controls = nullptr) {
        if (!show && !visible) return;
        HWND insertAfter = HWND_TOPMOST;
        UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER;
        if (controls && (GetWindowLongPtrW(controls, GWL_EXSTYLE) & WS_EX_TOPMOST))
            insertAfter = controls;
        // Non-overlapping targets need no relative ordering. Keep them above normal windows
        // and let new targets insert below the controls without fighting existing ones.
        if (visible) flags |= SWP_NOZORDER;
        if (show) flags |= SWP_SHOWWINDOW;
        RECT existing{};
        if (visible && (flags & SWP_NOZORDER) && GetWindowRect(window, &existing) &&
            EqualRect(&existing, &rect)) return;
        if (!SetWindowPos(window, insertAfter, rect.left, rect.top,
            rect.right - rect.left, rect.bottom - rect.top, flags)) {
            hide();
            return;
        }
        if (show) visible = true;
        if (!EqualRect(&existing, &rect) || show) {
            RECT actual{};
            if (!GetWindowRect(window, &actual) || !EqualRect(&actual, &rect)) {
                hide();
                return;
            }
            std::wprintf(L"Overlay bounds: (%ld,%ld)-(%ld,%ld)\n",
                actual.left, actual.top, actual.right, actual.bottom);
        }
    }

    void resize(Device& gpu, UINT newWidth, UINT newHeight) {
        if (width == newWidth && height == newHeight) return;
        width = newWidth;
        height = newHeight;
        output = nullptr;
        crop = nullptr;
        input = nullptr;
        // Retain the displayed chain while the replacement is prepared.
        swap = nullptr;
        {
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = width;
            desc.Height = height;
            desc.Format = PixelFormat;
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.Scaling = DXGI_SCALING_STRETCH;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            check_hresult(gpu.factory->CreateSwapChainForComposition(gpu.device.get(), &desc, nullptr, swap.put()));
        }
        com_ptr<ID3D11Texture2D> buffer;
        check_hresult(swap->GetBuffer(0, IID_PPV_ARGS(buffer.put())));
        check_hresult(gpu.device->CreateRenderTargetView(buffer.get(), nullptr, output.put()));
        const auto desc = textureDesc(width, height, D3D11_BIND_SHADER_RESOURCE);
        check_hresult(gpu.device->CreateTexture2D(&desc, nullptr, crop.put()));
        check_hresult(gpu.device->CreateShaderResourceView(crop.get(), nullptr, input.put()));
    }

    void transformFrame(UINT targetWidth, UINT targetHeight) {
        if (targetWidth == fittedWidth && targetHeight == fittedHeight) return;
        const D2D_MATRIX_3X2_F transform{
            float(targetWidth) / displayedWidth, 0, 0, float(targetHeight) / displayedHeight, 0, 0};
        check_hresult(visual->SetTransform(transform));
        fittedWidth = targetWidth;
        fittedHeight = targetHeight;
    }

    void present(UINT targetWidth, UINT targetHeight) {
        check_hresult(swap->Present(1, 0));
        if (swap.get() != displayed.get()) {
            check_hresult(visual->SetContent(swap.get()));
            displayed = swap;
            displayedWidth = width;
            displayedHeight = height;
            fittedWidth = 0;
            transformFrame(targetWidth, targetHeight);
            check_hresult(composition->Commit());
        }
    }
};

struct Wake {
    winrt::handle event{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    std::atomic_bool closed{false};

    Wake() { if (!event) winrt::throw_last_error(); }
};

struct LiveCapture {
    std::shared_ptr<Wake> wake = std::make_shared<Wake>();
    capture::GraphicsCaptureItem item{nullptr};
    IDirect3DDevice device{nullptr};
    capture::Direct3D11CaptureFramePool pool{nullptr};
    capture::GraphicsCaptureSession session{nullptr};
    capture::GraphicsCaptureItem::Closed_revoker closeEvent;
    capture::Direct3D11CaptureFramePool::FrameArrived_revoker frameEvent;
    graphics::SizeInt32 size{};

    LiveCapture(Device& gpu, HMONITOR monitor) {
        if (!capture::GraphicsCaptureSession::IsSupported())
            throw std::runtime_error("Windows Graphics Capture is unavailable");
        const auto interop = winrt::get_activation_factory<capture::GraphicsCaptureItem,
            IGraphicsCaptureItemInterop>();
        const auto iid = winrt::guid_of<capture::IGraphicsCaptureItem>();
        check_hresult(interop->CreateForMonitor(monitor, iid, winrt::put_abi(item)));
        com_ptr<::IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(gpu.dxgi.get(), inspectable.put()));
        device = inspectable.as<IDirect3DDevice>();
        size = item.Size();
        pool = capture::Direct3D11CaptureFramePool::CreateFreeThreaded(device,
            directx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
        closeEvent = item.Closed(winrt::auto_revoke, [signal = wake](auto&&, auto&&) {
            signal->closed = true;
            SetEvent(signal->event.get());
        });
        frameEvent = pool.FrameArrived(winrt::auto_revoke, [signal = wake](auto&&, auto&&) {
            SetEvent(signal->event.get());
        });
        session = pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        hideCaptureBorder(session);
        session.StartCapture();
    }

    ~LiveCapture() {
        frameEvent.revoke();
        closeEvent.revoke();
        try { if (session) session.Close(); } catch (...) {}
        try { if (pool) pool.Close(); } catch (...) {}
    }

    void updateSize(graphics::SizeInt32 next) {
        size = next;
        pool.Recreate(device, directx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
    }
};

// Screen rectangle to cover (destination) and the captured monitor's bounds (origin).
bool getGeometry(const CaptureTarget& target, RECT& destination, RECT& origin) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(target.monitor, &info)) return false;
    origin = info.rcMonitor;
    if (IsRectEmpty(&target.crop)) {
        destination = origin;
        return true;
    }
    return IntersectRect(&destination, &target.crop, &origin) &&
           EqualRect(&destination, &target.crop);
}

com_ptr<ID3D11Texture2D> frameTexture(const capture::Direct3D11CaptureFrame& frame) {
    const auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::
        IDirect3DDxgiInterfaceAccess>();
    com_ptr<ID3D11Texture2D> source;
    check_hresult(access->GetInterface(IID_PPV_ARGS(source.put())));
    return source;
}
}

void live(Device& gpu, Pixels& pixels, const CaptureTarget& target, HANDLE stop,
          HANDLE changed, EffectUpdates& updates, HWND controls, HANDLE started) {
    Overlay overlay;
    overlay.start(gpu);
    LiveCapture sourceCapture(gpu, target.monitor);
    if (started) SetEvent(started);
    unsigned submittedFrames{};
    // Handle an effect edit separately so a discarded capture frame cannot consume it.
    HANDLE events[]{changed, stop, sourceCapture.wake->event.get()};
    const auto readEffects = [&] {
        std::lock_guard lock(updates.mutex);
        return updates.current.effective();
    };
    Effects effects = readEffects(), presentedEffects;
    if (effects.anyActive()) pixels.setEffects(effects);
    RECT previousCrop{};
    bool ready = false;
    bool warned = false;
    while (!sourceCapture.wake->closed) {
        // A retained frame redraws on reveal, so poll while it is hidden but active.
        const DWORD timeout = ready && !overlay.visible && effects.anyActive() ? 100 : INFINITE;
        const auto wait = MsgWaitForMultipleObjectsEx(DWORD(std::size(events)), events, timeout,
            QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (wait == WAIT_FAILED) winrt::throw_last_error();
        if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) break;
        if (sourceCapture.wake->closed) break;
        if (wait == WAIT_OBJECT_0) {
            const auto next = readEffects();
            if (next != effects && next.anyActive()) pixels.setEffects(next);
            effects = next;
        }
        const bool active = effects.anyActive();
        if (!active) overlay.hide();
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) return;
            DispatchMessageW(&message);
        }

        capture::Direct3D11CaptureFrame frame{nullptr};
        if (wait == WAIT_OBJECT_0 + 2) {
            // The two-buffer pool bounds backlog when capture outpaces presentation.
            for (int index = 0; index < 2; ++index) {
                auto next = sourceCapture.pool.TryGetNextFrame();
                if (!next) break;
                frame = std::move(next);
            }
        }

        RECT destination{}, origin{};
        if (!getGeometry(target, destination, origin)) {
            ready = false;
            overlay.hide();
            continue;
        }
        RECT area = destination;
        OffsetRect(&area, -origin.left, -origin.top);
        if (!EqualRect(&area, &previousCrop)) {
            ready = false;
            previousCrop = area;
        }
        if (frame) {
            const auto size = frame.ContentSize();
            if (size.Width <= 0 || size.Height <= 0) continue;
            if (size.Width != sourceCapture.size.Width || size.Height != sourceCapture.size.Height) {
                frame.Close();
                sourceCapture.updateSize(size);
                ready = false;
                continue;
            }
            if (size.Width != origin.right - origin.left || size.Height != origin.bottom - origin.top ||
                area.left < 0 || area.top < 0 || area.right > size.Width || area.bottom > size.Height) {
                ready = false;
                if (!warned) std::wprintf(L"Waiting for capture and screen geometry to match.\n");
                warned = true;
                continue;
            }

            const auto source = frameTexture(frame);
            D3D11_TEXTURE2D_DESC description{};
            source->GetDesc(&description);
            if (description.Format != PixelFormat)
                throw std::runtime_error("Unexpected SDR capture texture format");
            if (description.Width < UINT(area.right) || description.Height < UINT(area.bottom)) {
                // After a resize, a queued surface can still have the old allocation.
                ready = false;
                if (!warned) std::wprintf(L"Dropped transitional %ux%u surface for %dx%d content\n",
                    description.Width, description.Height, size.Width, size.Height);
                warned = true;
                continue;
            }

            overlay.resize(gpu, UINT(area.right - area.left), UINT(area.bottom - area.top));
            const D3D11_BOX box{UINT(area.left), UINT(area.top), 0, UINT(area.right), UINT(area.bottom), 1};
            gpu.context->CopySubresourceRegion(overlay.crop.get(), 0, 0, 0, 0, source.get(), 0, &box);
        }
        // Redraw the retained crop after an effect change or reveal without waiting for a frame.
        if (active && (frame || (ready && (effects != presentedEffects || !overlay.visible)))) {
            pixels.drawEffects(overlay.input.get(), overlay.output.get(), overlay.width, overlay.height);
            overlay.present(overlay.width, overlay.height);
            if (frame) ++submittedFrames;
            presentedEffects = effects;
            if (!ready) std::wprintf(L"Presenting %ux%u at (%ld,%ld)\n",
                overlay.width, overlay.height, destination.left, destination.top);
        }
        if (frame) {
            ready = true;
            warned = false;
        }
        if (active && ready) overlay.place(destination, !overlay.visible, controls);
    }
    std::wprintf(L"Frames submitted: %u\n", submittedFrames);
}

void runOverlay(const CaptureTarget& target, HANDLE stop, HANDLE changed,
                EffectUpdates& updates, HWND controls, HANDLE started) {
    // Keep the MTA alive for the process. Otherwise, when the last worker leaves it, COM
    // unloads the WinRT capture DLLs while C++/WinRT still caches their activation factories,
    // and the next worker crashes in freed code.
    static const CO_MTA_USAGE_COOKIE mtaUsage = [] {
        CO_MTA_USAGE_COOKIE cookie{};
        check_hresult(CoIncrementMTAUsage(&cookie));
        return cookie;
    }();
    (void)mtaUsage;
    struct Apartment {
        Apartment() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
        ~Apartment() { winrt::uninit_apartment(); }
    } apartment;
    if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) return;
    Device gpu;
    Pixels pixels(gpu.device.get(), gpu.context.get());
    if (WaitForSingleObject(stop, 0) != WAIT_OBJECT_0)
        live(gpu, pixels, target, stop, changed, updates, controls, started);
}

void hideCaptureBorder(const winrt::Windows::Graphics::Capture::GraphicsCaptureSession& session) {
    using winrt::Windows::Foundation::Metadata::ApiInformation;
    namespace capture = winrt::Windows::Graphics::Capture;
    static const bool allowed = [] {
        try {
            if (!ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession",
                    L"IsBorderRequired"))
                return false;
            return capture::GraphicsCaptureAccess::RequestAccessAsync(
                capture::GraphicsCaptureAccessKind::Borderless).get() ==
                winrt::Windows::Security::Authorization::AppCapabilityAccess::AppCapabilityAccessStatus::Allowed;
        } catch (...) {
            return false;
        }
    }();
    if (!allowed) return;
    try {
        session.IsBorderRequired(false);
    } catch (...) {
        // Keep the border rather than fail the capture.
    }
}
