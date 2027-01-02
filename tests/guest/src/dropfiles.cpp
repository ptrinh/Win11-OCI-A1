// Files that are dropped on a window of another program: who posts WM_DROPFILES gives the list away, and the window gets its own copy of it.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static int g_got;

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_APP) return g_got;
    if (m == 0x49) printf("  the window sees message 49\n");
    if (m != WM_DROPFILES) return DefWindowProcW(w, m, wp, lp);
    HDROP drop = reinterpret_cast<HDROP>(wp);
    POINT at{};
    DragQueryPoint(drop, &at);
    const UINT files = DragQueryFileW(drop, ~0u, nullptr, 0);
    printf("  files: %u, at %ld %ld\n", files, at.x, at.y);
    for (UINT i = 0; i < files; i += files - 1) {
        wchar_t name[100];
        DragQueryFileW(drop, i, name, 100);
        for (wchar_t* p = name; *p; ++p) printf(*p < 128 ? "%s%c" : "%s<%x>", p == name ? "  " : "", *p);
        printf("\n");
    }
    DragFinish(drop);
    printf("  freed: %d\n", !GlobalSize(drop));
    return ++g_got, 7;
}

static HGLOBAL list(int files, bool wide) {
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + static_cast<SIZE_T>(files) * 32 * 2 + 2);
    auto* d = static_cast<DROPFILES*>(GlobalLock(g));
    d->pFiles = sizeof *d, d->pt = {12, 34}, d->fWide = wide;
    char* to = reinterpret_cast<char*>(d + 1);
    for (int i = 0; i < files; ++i) {
        wchar_t name[32];
        wsprintfW(name, wide ? L"C:\\f\\\x4f60\x597d %d.txt" : L"C:\\f\\old %d.txt", i);
        const int n = lstrlenW(name) + 1;
        if (wide) std::memcpy(to, name, static_cast<size_t>(n) * 2), to += n * 2;
        else WideCharToMultiByte(CP_ACP, 0, name, n, to, n, nullptr, nullptr), to += n;
    }
    GlobalUnlock(g);
    return g;
}

int main(int count, char**) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    WNDCLASSW c{};
    c.lpfnWndProc = proc, c.lpszClassName = L"dropfiles";
    RegisterClassW(&c);
    HWND own = CreateWindowExW(WS_EX_ACCEPTFILES, L"dropfiles", count > 1 ? L"other" : L"own", WS_OVERLAPPED, 0, 0, 9, 9, nullptr, nullptr, nullptr, nullptr);
    MSG m;
    if (count > 1) {
        while (GetMessageW(&m, nullptr, 0, 0) > 0 && m.message != WM_APP + 1) DispatchMessageW(&m);
        return 0;
    }
    char line[MAX_PATH + 8];
    GetModuleFileNameA(nullptr, line, MAX_PATH);
    lstrcatA(line, " other");
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(nullptr, line, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) return 1;
    HWND other = nullptr;
    for (int i = 0; i < 200 && !other; ++i) Sleep(50), other = FindWindowW(L"dropfiles", L"other");
    for (HWND to : {own, other})
        for (int files : {2, -2, 3000}) {
            HGLOBAL g = list(files < 0 ? -files : files, files > 0);
            const LRESULT before = SendMessageW(to, WM_APP, 0, 0);
            printf("%s window:\n", to == own ? "own" : "another program's");
            const BOOL posted = PostMessageW(to, WM_DROPFILES, reinterpret_cast<WPARAM>(g), 0);
            for (int i = 0; i < 100 && posted && SendMessageW(to, WM_APP, 0, 0) == before; ++i) {
                while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
                Sleep(20);
            }
            Sleep(50);  // it prints once more
            printf("  posted: %d, the sender has it still: %d\n", posted, GlobalSize(g) != 0);
        }
    PostMessageW(other, WM_APP + 1, 0, 0);
    WaitForSingleObject(pi.hProcess, 5000);
}
