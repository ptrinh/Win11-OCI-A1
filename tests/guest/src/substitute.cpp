// Vietnamese with the keys of the US keyboard, as an input method installs it (HKCU\Keyboard Layout\Substitutes: 0000042a is
// 00000409). The handle has the language of the one and the number of the other, and the keys type Latin letters and digits,
// not the letters that Windows' own Vietnamese layout has on the digits.
#include <windows.h>
#include <stdio.h>

static void types(UINT vk) {
    BYTE keys[256] = {};
    WCHAR b[8] = {};
    const int n = ToUnicode(vk, MapVirtualKeyW(vk, MAPVK_VK_TO_VSC), keys, b, 8, 0);
    printf("  %c types %d %04x\n", vk, n, n > 0 ? b[0] : 0);
}

int main() {
    HKL list[4] = {};
    const int n = GetKeyboardLayoutList(4, list);
    printf("list: %d %08lx %08lx\n", n, static_cast<unsigned long>(reinterpret_cast<ULONG_PTR>(list[0])),
           static_cast<unsigned long>(reinterpret_cast<ULONG_PTR>(list[1])));
    HWND h = CreateWindowExW(0, L"STATIC", L"substitute", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 200, 100, nullptr, nullptr, nullptr, nullptr);
    SetForegroundWindow(h);
    types('2');
    const HKL before = ActivateKeyboardLayout(list[1], 0);
    printf("activated: was %08lx, is %08lx, language %04x\n", static_cast<unsigned long>(reinterpret_cast<ULONG_PTR>(before)),
           static_cast<unsigned long>(reinterpret_cast<ULONG_PTR>(GetKeyboardLayout(0))), LOWORD(reinterpret_cast<ULONG_PTR>(GetKeyboardLayout(0))));
    types('2');
    types('A');
    printf("the 2 key of that layout: %c\n", static_cast<int>(MapVirtualKeyExW('2', MAPVK_VK_TO_CHAR, list[1])));
    return 0;
}
