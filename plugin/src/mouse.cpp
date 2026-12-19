// The layers lock and hide the cursor for the camera. VODKA lets go of it with F6, so that key is pressed for the player
// when the menu opens and again when it closes. Where the cursor stays locked, a low-level hook collects the moves for a
// pointer the menu draws itself, as ViceHook's menu does it (src/input.cpp, MIT License).
#include "mouse.h"

#include "main.h"

#include <atomic>
#include <cwchar>

namespace mouse {
namespace {

std::atomic<bool> g_wanted{false}, g_running{false}, g_busy{false};
std::atomic<int> g_dx{0}, g_dy{0};

bool inFront() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}
bool locked() {
    RECT c{};
    return GetClipCursor(&c) && c.right - c.left <= 4 && c.bottom - c.top <= 4;
}
bool held() {
    CURSORINFO c{};
    c.cbSize = sizeof(c);
    return locked() || (GetCursorInfo(&c) && !(c.flags & CURSOR_SHOWING));
}

void pressF6() {
    INPUT key{};
    key.type = INPUT_KEYBOARD;
    key.ki.wVk = VK_F6, key.ki.wScan = 0x40;
    SendInput(1, &key, sizeof(key));
    Sleep(80);  // long enough for a layer that looks once a frame
    key.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &key, sizeof(key));
}

LRESULT CALLBACK onMouse(int code, WPARAM msg, LPARAM l) {
    POINT at{};
    if (code != HC_ACTION || msg != WM_MOUSEMOVE || !g_wanted || !inFront() || !held() || !GetCursorPos(&at)) return CallNextHookEx(nullptr, code, msg, l);
    const POINT to = reinterpret_cast<const MSLLHOOKSTRUCT*>(l)->pt;  // where the cursor would have gone
    g_dx += to.x - at.x, g_dy += to.y - at.y;
    return 1;
}

DWORD WINAPI run(void* self) {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* const name = wcsrchr(exe, L'\\');
    bool undo = false;
    if (name && !_wcsicmp(name + 1, L"vodka.exe") && locked() && inFront()) {
        pressF6();
        for (int i = 0; i < 50 && locked(); ++i) Sleep(10);
        undo = !locked();
    }
    g_busy = false;
    const HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, onMouse, static_cast<HMODULE>(self), 0);
    while (g_wanted) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
    }
    if (hook) UnhookWindowsHookEx(hook);
    if (undo && !locked() && inFront()) pressF6();
    g_running = false;
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
}

}  // namespace

void take(bool wanted) {
    g_wanted = wanted;
    if (!wanted || g_running) return;
    HMODULE self = nullptr;  // one more hold on the plugin: it can't be unloaded under the thread
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&take), &self)) return;
    g_running = g_busy = true, g_dx = g_dy = 0;
    if (const HANDLE t = CreateThread(nullptr, 0, run, self, 0, nullptr)) CloseHandle(t);
    else g_running = g_busy = false, FreeLibrary(self);
}

bool busy() { return g_busy; }

bool moved(int* dx, int* dy) {
    if (!g_wanted || g_busy || !inFront() || !held()) return false;
    *dx = g_dx.exchange(0), *dy = g_dy.exchange(0);
    return true;
}

}  // namespace mouse
