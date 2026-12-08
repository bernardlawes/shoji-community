#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <winrt/base.h>

using winrt::com_ptr;
using winrt::check_hresult;

// One hardware D3D11 device with BGRA support, its immediate context and the DXGI objects
// that composition swap chains and Windows Graphics Capture need. Each worker owns one.
struct Device {
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    com_ptr<IDXGIDevice> dxgi;
    com_ptr<IDXGIFactory2> factory;

    Device();
};
