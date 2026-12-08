// ShojiReadback: GPU readback regression for the shared core's shaders.
// Exhaustive RGB inversion (16,777,216 values) and the basic invert/tint/dim parameter sets.
// Exits non-zero on any mismatch.
#include "gpu.h"
#include "pixels.h"

#include <cstdio>
#include <exception>

int wmain() try {
    setvbuf(stdout, nullptr, _IONBF, 0);
    Device gpu;
    Pixels pixels(gpu.device.get(), gpu.context.get());
    pixels.validateColors();
    pixels.validateEffects();
    std::wprintf(L"ShojiReadback passed\n");
    return 0;
} catch (const winrt::hresult_error& error) {
    std::fwprintf(stderr, L"Windows error 0x%08X: %ls\n",
        static_cast<unsigned>(error.code().value), error.message().c_str());
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
