// A DispatcherQueue can ask for an idle notification. It wakes its owner, but
// must not look like posted work (an app draining its posted work may never finish).
#include <windows.h>
#include <stdio.h>

int main() {
    HWND w = CreateWindowW(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    HMODULE dll = LoadLibraryW(L"win32u.dll");
    auto schedule = reinterpret_cast<ULONG_PTR(WINAPI*)(HWND)>(GetProcAddress(dll, "NtUserScheduleDispatchNotification"));
    auto readonly = reinterpret_cast<DWORD(WINAPI*)(DWORD)>(GetProcAddress(dll, "NtUserGetQueueStatusReadonly"));
    if (!w || !schedule || !readonly) return 1;
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    const UINT posted = QS_POSTMESSAGE | QS_ALLPOSTMESSAGE, mask = posted | QS_SENDMESSAGE;
    GetQueueStatus(mask);
    if (schedule(w) != 2) return 2;
    DWORD seen = readonly(mask), status = GetQueueStatus(mask);
    printf("idle: readonly %lx, status %lx\n", seen, status);
    DWORD p = MsgWaitForMultipleObjectsEx(0, nullptr, 0, QS_POSTMESSAGE, MWMO_INPUTAVAILABLE);
    DWORD s = MsgWaitForMultipleObjectsEx(0, nullptr, 0, QS_SENDMESSAGE, MWMO_INPUTAVAILABLE);
    printf("idle: posted wait %lu, sent wait %lu\n", p, s);
    if (!PostMessageW(w, WM_APP, 0, 0)) return 3;
    seen = readonly(posted);
    status = GetQueueStatus(posted);
    printf("posted: readonly %lx, status %lx\n", seen, status);
    BOOL found = PeekMessageW(&m, w, WM_APP, WM_APP, PM_REMOVE);
    printf("ordinary message retrieved: %d, posted status %lx\n", found && m.message == WM_APP, GetQueueStatus(posted));
    DestroyWindow(w);
}
