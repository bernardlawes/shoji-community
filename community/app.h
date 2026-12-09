#pragma once
#include <windows.h>

namespace community {
// Runs the Shoji Community window until it exits from the tray. Settings live in
// HKCU\Software\Shoji\Community. `hidden`: start in the tray only (start with Windows).
// Returns 0 at once when another instance is running (that one is brought forward).
int runApp(HINSTANCE instance, int show, bool hidden = false);
}
