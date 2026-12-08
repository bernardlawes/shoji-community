# core

Shared native library used by Shoji Community and the paid edition. Nothing edition-specific belongs here.

Extracted from DarkScreen V2 (commit e7dcc31) with minimal behavior change.

| File | Contents |
| --- | --- |
| `effects.h` | `Effects`: invert, dim, tint (percent + color), `effective()` clamping, dispatch predicates |
| `gpu.h/.cpp` | `Device`: D3D11 hardware device, context, DXGI device and factory |
| `pixels.h/.cpp` | `Pixels`: inversion fast path, combined invert → tint → dim shader (32-byte constant buffer), GPU readback validation |
| `capture.h/.cpp` | `CaptureTarget` (monitor + crop), `EffectUpdates`, `live()` capture/present loop, `runOverlay()` worker entry (keeps the MTA alive for the process) |
| `monitors.h/.cpp` | `enumerateMonitors()` (device name, bounds, effective DPI, primary), `MonitorIdentity` and `matchMonitor()` |

Target policy (which monitors, restarts on topology changes) belongs to the edition: Community's is `community/controller`.
