// Host taps must last long enough for DirectInput's unbuffered keyboard polling, as used by older games.
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <cstdio>

static void pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

static bool tap(IDirectInputDevice8W* keyboard, const char* name, const char* line, unsigned scan) {
    FILE* f = fopen("C:\\t\\keypoll.in", "ab");
    if (!f) return false;
    fputs(line, f);
    fclose(f);
    bool down = false, up = false;
    for (ULONGLONG end = GetTickCount64() + 3000; GetTickCount64() < end && !up; Sleep(5)) {
        pump();
        BYTE keys[256]{};
        if (FAILED(keyboard->GetDeviceState(sizeof keys, keys))) continue;
        if (keys[scan] & 0x80) down = true;
        else if (down) up = true;
    }
    printf("%s: down %d, up %d\n", name, down, up);
    return down && up;
}

// Older games initialize DirectInput on a worker that exits before their main polling loop.
struct Init {
    HWND window;
    IDirectInput8W* di = nullptr;
    IDirectInputDevice8W* keyboard = nullptr;
    HRESULT hr = E_FAIL;
};

static DWORD WINAPI initialize(void* context) {
    auto& i = *static_cast<Init*>(context);
    i.hr = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                             reinterpret_cast<void**>(&i.di), nullptr);
    if (SUCCEEDED(i.hr)) i.hr = i.di->CreateDevice(GUID_SysKeyboard, &i.keyboard, nullptr);
    if (SUCCEEDED(i.hr)) i.hr = i.keyboard->SetDataFormat(&c_dfDIKeyboard);
    if (SUCCEEDED(i.hr)) i.hr = i.keyboard->SetCooperativeLevel(i.window, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE | DISCL_NOWINKEY);
    if (SUCCEEDED(i.hr)) i.hr = i.keyboard->Acquire();
    return 0;
}

int main() {
    WNDCLASSW c{};
    c.lpfnWndProc = DefWindowProcW;
    c.lpszClassName = L"keypoll";
    c.hInstance = GetModuleHandleW(nullptr);
    RegisterClassW(&c);
    HWND w = CreateWindowW(c.lpszClassName, L"keypoll", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                          0, 0, 400, 200, nullptr, nullptr, c.hInstance, nullptr);
    SetForegroundWindow(w);
    pump();
    Init init{w};
    HANDLE thread = CreateThread(nullptr, 0, initialize, &init, 0, nullptr);
    if (!thread) return 1;
    while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
        pump();
        Sleep(1);
    }
    CloseHandle(thread);
    auto* di = init.di;
    auto* keyboard = init.keyboard;
    HRESULT hr = init.hr;
    printf("keyboard acquired: %d\n", SUCCEEDED(hr));
    bool ok = SUCCEEDED(hr);
    if (ok) {
        ok &= tap(keyboard, "key row", "k 90 1\nk 90 0\n", DIK_Z);
        ok &= tap(keyboard, "input method", "t z\n", DIK_Z);
        ok &= tap(keyboard, "arrow", "k 38 1\nk 38 0\n", DIK_UP);
        ok &= tap(keyboard, "escape", "k 27 1\nk 27 0\n", DIK_ESCAPE);
    }
    if (keyboard) keyboard->Unacquire(), keyboard->Release();
    if (di) di->Release();
    DestroyWindow(w);
    return ok ? 0 : 1;
}
