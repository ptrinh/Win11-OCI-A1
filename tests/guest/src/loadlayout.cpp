// A keyboard layout that a program loads while Windows runs (LoadKeyboardLayout) joins the list of the session, can be made the
// thread's, types with its own keys, and leaves the list again (UnloadKeyboardLayout).
#include <windows.h>
#include <stdio.h>

static unsigned long n(HKL h) { return static_cast<unsigned long>(reinterpret_cast<ULONG_PTR>(h)); }

static void list(const char* when) {
    HKL l[8] = {};
    const int c = GetKeyboardLayoutList(8, l);
    printf("%s: %d", when, c);
    for (int i = 0; i < c && i < 8; ++i) printf(" %08lx", n(l[i]));
    WCHAR name[KL_NAMELENGTH] = {};
    GetKeyboardLayoutNameW(name);
    printf(", the thread's %08lx %ls\n", n(GetKeyboardLayout(0)), name);
}

// What the key with this scan code types with the thread's layout: 0x10 is Q on the US keyboard and A on the French one,
// 0x15 is Y on the US keyboard and Z on the German one.
static void types(UINT scan) {
    BYTE keys[256] = {};
    WCHAR b[8] = {};
    const UINT vk = MapVirtualKeyW(scan, MAPVK_VSC_TO_VK);
    const int c = ToUnicode(vk, scan, keys, b, 8, 0);
    printf("  the key %02x types %d %04x\n", scan, c, c > 0 ? b[0] : 0);
}

int main() {
    HWND w = CreateWindowExW(0, L"STATIC", L"loadlayout", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 200, 100, nullptr, nullptr, nullptr, nullptr);
    SetForegroundWindow(w);
    list("at first");
    types(0x10);
    SetLastError(0);
    const HKL fr = LoadKeyboardLayoutW(L"0000040c", 0);
    printf("loaded French: %08lx, error %lu\n", n(fr), GetLastError());
    list("then");
    printf("again: %08lx\n", n(LoadKeyboardLayoutW(L"0000040C", 0)));
    list("then");
    printf("the key 10 of that layout: %c\n", static_cast<int>(MapVirtualKeyExW(0x10, MAPVK_VSC_TO_VK, fr)));
    const HKL was = ActivateKeyboardLayout(fr, 0);
    printf("activated, was %08lx\n", n(was));
    list("then");
    types(0x10);
    const HKL de = LoadKeyboardLayoutW(L"00000407", KLF_ACTIVATE);
    printf("loaded German as the thread's: %08lx\n", n(de));
    list("then");
    types(0x15);
    SetLastError(0);
    printf("unloaded French: %d, error %lu\n", UnloadKeyboardLayout(fr), GetLastError());
    list("then");
    printf("unloaded German, the thread's: %d\n", UnloadKeyboardLayout(de));
    list("then");
    types(0x15);
    SetLastError(0);
    printf("unloaded French again: %d, error %lu\n", UnloadKeyboardLayout(fr), GetLastError());
    SetLastError(0);
    const HKL none = LoadKeyboardLayoutW(L"0000zzzz", 0);
    printf("one that is none: %08lx, error %lu\n", n(none), GetLastError());
    list("at last");
    return 0;
}
