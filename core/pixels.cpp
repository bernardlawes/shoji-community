#include "pixels.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <d3dcompiler.h>
#include <stdexcept>
#include <numeric>
#include <vector>

namespace {
constexpr auto shader = R"(
Texture2D<float4> sourceTexture : register(t0);

float4 vsMain(uint index : SV_VertexID) : SV_Position {
    float2 corner = float2((index << 1) & 2, index & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 universal(float4 position : SV_Position) : SV_Target {
    float3 rgb = sourceTexture.Load(int3(int2(position.xy), 0)).rgb;
    return float4(1.0 - rgb, 1.0);
}

cbuffer Effects : register(b0) {
    float3 tintRGB;
    float tintAmount;
    float brightness;
    uint invert;
};

// Invert, then blend toward the tint color, then dim. One quantization, opaque alpha.
float4 combined(float4 position : SV_Position) : SV_Target {
    float3 rgb = sourceTexture.Load(int3(int2(position.xy), 0)).rgb;
    if (invert) rgb = 1.0 - rgb;
    return float4(lerp(rgb, tintRGB, tintAmount) * brightness, 1.0);
}
)";

struct EffectConstants {
    float rgb[3], tint, brightness;
    UINT invert;
    float padding[2]{};
};

static_assert(sizeof(EffectConstants) == 32);
static_assert(offsetof(EffectConstants, rgb) == 0);
static_assert(offsetof(EffectConstants, tint) == 12);
static_assert(offsetof(EffectConstants, brightness) == 16);
static_assert(offsetof(EffectConstants, invert) == 20);

com_ptr<ID3DBlob> compile(const char* entry, const char* profile) {
    return compileShader(shader, entry, profile);
}

constexpr UINT rgbMask = 0x00ffffff;
constexpr UINT opaque = 0xff000000;

struct TestSurfaces {
    com_ptr<ID3D11Texture2D> input, output, staging;
    com_ptr<ID3D11ShaderResourceView> source;
    com_ptr<ID3D11RenderTargetView> target;

    TestSurfaces(ID3D11Device* device, UINT width, UINT height) {
        auto desc = textureDesc(width, height, D3D11_BIND_SHADER_RESOURCE);
        check_hresult(device->CreateTexture2D(&desc, nullptr, input.put()));
        desc = textureDesc(width, height, D3D11_BIND_RENDER_TARGET);
        check_hresult(device->CreateTexture2D(&desc, nullptr, output.put()));
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
        check_hresult(device->CreateShaderResourceView(input.get(), nullptr, source.put()));
        check_hresult(device->CreateRenderTargetView(output.get(), nullptr, target.put()));
    }

    void verify(ID3D11DeviceContext* context, const std::vector<UINT>& data,
                UINT width, UINT height) const {
        context->CopyResource(staging.get(), output.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
        for (UINT y = 0; y < height; ++y) {
            const auto row = reinterpret_cast<const UINT*>(
                static_cast<const BYTE*>(mapped.pData) + size_t(y) * mapped.RowPitch);
            for (UINT x = 0; x < width; ++x) {
                const UINT rgb = data[size_t(y) * width + x] & rgbMask;
                const UINT expected = opaque | (rgbMask - rgb);
                if (row[x] != expected) {
                    const UINT actual = row[x];
                    context->Unmap(staging.get(), 0);
                    std::fwprintf(stderr, L"inversion mismatch for RGB #%06X: expected %08X, got %08X\n",
                        rgb, expected, actual);
                    throw std::runtime_error("Pixel readback differed from the reference");
                }
            }
        }
        context->Unmap(staging.get(), 0);
    }
};
}

com_ptr<ID3DBlob> compileShader(const char* source, const char* entry, const char* profile) {
    com_ptr<ID3DBlob> code, errors;
    const auto result = D3DCompile(source, std::strlen(source), "pixels", nullptr, nullptr,
        entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.put(), errors.put());
    if (FAILED(result) && errors)
        std::fprintf(stderr, "%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    check_hresult(result);
    return code;
}

D3D11_TEXTURE2D_DESC textureDesc(UINT width, UINT height, UINT bindFlags) {
    return {width, height, 1, 1, PixelFormat, {1, 0}, D3D11_USAGE_DEFAULT, bindFlags, 0, 0};
}

Pixels::Pixels(ID3D11Device* d, ID3D11DeviceContext* c) : device(d), context(c) {
    auto code = compile("vsMain", "vs_5_0");
    check_hresult(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(),
        nullptr, vertex.put()));
    code = compile("universal", "ps_5_0");
    check_hresult(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(),
        nullptr, universal.put()));
}

void Pixels::setEffects(const Effects& effects) {
    activeEffects = effects.effective();
    if (activeEffects.inversionOnly()) return;
    if (!combined) {
        const auto code = compile("combined", "ps_5_0");
        check_hresult(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(),
            nullptr, combined.put()));
        const D3D11_BUFFER_DESC desc{sizeof(EffectConstants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        check_hresult(device->CreateBuffer(&desc, nullptr, parameters.put()));
    }
    const auto color = activeEffects.color;
    const EffectConstants data{{GetRValue(color) / 255.f, GetGValue(color) / 255.f, GetBValue(color) / 255.f},
        activeEffects.tintPercent / 100.f, 1.f - activeEffects.dimPercent / 100.f,
        activeEffects.invert};
    context->UpdateSubresource(parameters.get(), 0, nullptr, &data, 0, 0);
}

void Pixels::drawEffects(ID3D11ShaderResourceView* source, ID3D11RenderTargetView* output,
                         UINT width, UINT height) {
    if (activeEffects.inversionOnly()) {
        draw(source, output, width, height);
        return;
    }
    auto buffer = parameters.get();
    context->PSSetConstantBuffers(0, 1, &buffer);
    drawPass(source, output, width, height, combined.get());
}

void Pixels::draw(ID3D11ShaderResourceView* source, ID3D11RenderTargetView* output,
                  UINT width, UINT height) {
    drawPass(source, output, width, height, universal.get());
}

void Pixels::drawPass(ID3D11ShaderResourceView* source, ID3D11RenderTargetView* output,
                      UINT width, UINT height, ID3D11PixelShader* pixelShader) {
    const D3D11_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, &output, nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex.get(), nullptr, 0);
    context->PSSetShader(pixelShader, nullptr, 0);
    context->PSSetShaderResources(0, 1, &source);
    context->Draw(3, 0);
    ID3D11ShaderResourceView* unbound = nullptr;
    context->PSSetShaderResources(0, 1, &unbound);
    context->OMSetRenderTargets(0, nullptr, nullptr);
}

void Pixels::validateColors() {
    constexpr UINT width = 4096;
    constexpr UINT height = 256;
    constexpr UINT batchSize = width * height;
    constexpr UINT colorCount = rgbMask + 1;
    static_assert(colorCount % batchSize == 0);
    TestSurfaces surfaces(device, width, height);
    std::vector<UINT> data(batchSize);
    for (UINT first = 0; first < colorCount; first += batchSize) {
        std::iota(data.begin(), data.end(), opaque | first);
        context->UpdateSubresource(surfaces.input.get(), 0, nullptr, data.data(), width * 4, 0);
        draw(surfaces.source.get(), surfaces.target.get(), width, height);
        surfaces.verify(context, data, width, height);
    }
    std::wprintf(L"Exhaustive BGRA8 inversion readback passed: %u RGB values\n", colorCount);
}

void Pixels::validateEffects() {
    constexpr std::array<UINT, 17> input{
        0x00000000, 0xffffffff, 0x7f808080, 0xff404040, 0xffff0000,
        0xff00ff00, 0xff0000ff, 0xff1276e5, 0xfffefffd,
        0xff010101, 0xff020202, 0xff030303, 0xff040404,
        0xff050505, 0xff060606, 0xff070707, 0xff080808};
    constexpr UINT width = static_cast<UINT>(input.size());
    TestSurfaces surfaces(device, width, 1);
    context->UpdateSubresource(surfaces.input.get(), 0, nullptr, input.data(), width * 4, 0);
    unsigned cases{};
    const auto verify = [&](const Effects& config, int dim, int tint, COLORREF color) {
        // Upload the source only once. Each case redraws from it with new parameters.
        setEffects(config);
        const bool expectUniversal = config.invert && dim == 0 && tint == 0;
        drawEffects(surfaces.source.get(), surfaces.target.get(), width, 1);
        com_ptr<ID3D11PixelShader> selected;
        context->PSGetShader(selected.put(), nullptr, nullptr);
        if (selected.get() != (expectUniversal ? universal.get() : combined.get()))
            throw std::runtime_error("Unexpected effect shader dispatch");
        context->CopyResource(surfaces.staging.get(), surfaces.output.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hresult(context->Map(surfaces.staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
        std::array<UINT, width> actual{};
        std::memcpy(actual.data(), mapped.pData, sizeof(actual));
        context->Unmap(surfaces.staging.get(), 0);

        const unsigned target[]{GetBValue(color), GetGValue(color), GetRValue(color)};
        for (UINT x = 0; x < width; ++x) {
            if ((actual[x] & ~rgbMask) != opaque) throw std::runtime_error("Effects output must be opaque");
            for (unsigned channel = 0; channel < 3; ++channel) {
                const auto shift = 8 * channel;
                const unsigned source = (input[x] >> shift) & 255;
                const unsigned inverted = config.invert ? 255 - source : source;
                const double expected = ((100 - tint) * inverted + tint * target[channel]) *
                    (100 - dim) / 10000.0;
                const unsigned value = (actual[x] >> shift) & 255;
                // BGRA8 quantizes once after the full transform. Permit either result at a tie.
                if (std::abs(value - expected) > 0.501) {
                    std::fprintf(stderr, "Effects case %u, input #%06X, channel %u: expected %.4f, got %u\n",
                        cases + 1, input[x] & rgbMask, channel, expected, value);
                    throw std::runtime_error("Effects readback differed from the reference");
                }
            }
        }
        ++cases;
    };

    if (Effects{}.effective().anyActive() ||
        Effects{false, true, true, 0, 0}.effective().anyActive() ||
        Effects{false, false, false, 50, 50}.effective().anyActive())
        throw std::runtime_error("Neutral effects must not be active");

    constexpr COLORREF sample = RGB(231, 106, 19);
    for (unsigned flags = 0; flags < 8; ++flags) {
        const Effects config{bool(flags & 1), bool(flags & 2), bool(flags & 4), 35, 60, sample};
        verify(config, config.dim ? 35 : 0, config.tint ? 60 : 0, sample);
    }
    verify({false, true, true, 0, 0, sample}, 0, 0, sample);
    verify({true, true, true, 0, 0, sample}, 0, 0, sample);
    verify({false, true, false, 90, 100, sample}, 90, 0, sample);
    verify({false, false, true, 90, 100, sample}, 0, 100, sample);
    verify({true, true, true, 90, 100, RGB(0, 255, 0)}, 90, 100, RGB(0, 255, 0));
    verify({false, true, true, -12, -200, sample}, 0, 0, sample);
    verify({false, true, true, 120, 300, sample | 0xff000000}, 90, 100, sample);
    verify({true}, 0, 0, defaultTint);
    std::wprintf(L"Effects BGRA8 readback passed: %u parameter sets, %u source colors each\n", cases, width);
}
