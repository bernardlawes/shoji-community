#pragma once
#include <windows.h>
#include <d3d11.h>
#include <winrt/base.h>
#include "effects.h"

using winrt::com_ptr;
using winrt::check_hresult;

class Pixels {
public:
    Pixels(ID3D11Device* device, ID3D11DeviceContext* context);
    // RGB inversion fast path.
    void draw(ID3D11ShaderResourceView* source, ID3D11RenderTargetView* output,
              UINT width, UINT height);
    void validateColors();
    void validateEffects();
    void setEffects(const Effects& effects);
    void drawEffects(ID3D11ShaderResourceView* source, ID3D11RenderTargetView* output,
                     UINT width, UINT height);

private:
    ID3D11Device* device;
    ID3D11DeviceContext* context;
    com_ptr<ID3D11VertexShader> vertex;
    com_ptr<ID3D11PixelShader> universal;
    com_ptr<ID3D11PixelShader> combined;
    com_ptr<ID3D11Buffer> parameters;
    Effects activeEffects;
    void drawPass(ID3D11ShaderResourceView* source, ID3D11RenderTargetView* output,
                  UINT width, UINT height, ID3D11PixelShader* shader);
};

inline constexpr DXGI_FORMAT PixelFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
D3D11_TEXTURE2D_DESC textureDesc(UINT width, UINT height, UINT bindFlags);
