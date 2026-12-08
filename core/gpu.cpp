#include "gpu.h"

#include <cstdio>

Device::Device() {
    check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
        device.put(), nullptr, context.put()));
    dxgi = device.as<IDXGIDevice>();
    com_ptr<IDXGIAdapter> adapter;
    check_hresult(dxgi->GetAdapter(adapter.put()));
    DXGI_ADAPTER_DESC desc{};
    check_hresult(adapter->GetDesc(&desc));
    std::wprintf(L"GPU: %ls\n", desc.Description);
    check_hresult(adapter->GetParent(IID_PPV_ARGS(factory.put())));
}
