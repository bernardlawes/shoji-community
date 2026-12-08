#pragma once
#include <windows.h>

namespace community {
// Runs the Shoji Community window until it closes. Settings live in HKCU\Software\Shoji\Community.
int runApp(HINSTANCE instance, int show);
}
