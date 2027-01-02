// The rules for auditing of an object may be read and written with ACCESS_SYSTEM_SECURITY, which is given for SeSecurityPrivilege and not
// by the object's own list. Installers set such rules for their services (Okta Verify).
#include <windows.h>
#include <sddl.h>
#include <stdio.h>

static bool privilege(bool on) {
    HANDLE token;
    TOKEN_PRIVILEGES p = {1, {{{0, 0}, on ? (DWORD)SE_PRIVILEGE_ENABLED : 0u}}};
    OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token);
    LookupPrivilegeValueW(nullptr, L"SeSecurityPrivilege", &p.Privileges[0].Luid);
    bool ok = AdjustTokenPrivileges(token, FALSE, &p, 0, nullptr, nullptr) && GetLastError() == 0;
    CloseHandle(token);
    return ok;
}

static void check(const char *what, DWORD desired) {
    PSECURITY_DESCRIPTOR sd;
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAG:BAD:(A;;GR;;;WD)", 1, &sd, nullptr);
    GENERIC_MAPPING map = {STANDARD_RIGHTS_READ | 1, STANDARD_RIGHTS_WRITE | 2, STANDARD_RIGHTS_EXECUTE | 4, STANDARD_RIGHTS_REQUIRED | 7};
    HANDLE token, mine;
    OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &token);
    DuplicateToken(token, SecurityImpersonation, &mine);
    PRIVILEGE_SET set;
    DWORD length = sizeof set, granted = 0;
    BOOL ok = FALSE;
    SetLastError(0);
    BOOL done = AccessCheck(sd, mine, desired, &map, &set, &length, &granted, &ok);
    printf("  %s: %s, granted %08lx, error %lu\n", what, !done ? "failed" : ok ? "yes" : "no", granted, ok ? 0 : GetLastError());
    CloseHandle(mine), CloseHandle(token);
    LocalFree(sd);
}

static void checks() {
    check("read", 1);
    check("audit", ACCESS_SYSTEM_SECURITY);
    check("read and audit", 1 | ACCESS_SYSTEM_SECURITY);
    check("write and audit", 2 | ACCESS_SYSTEM_SECURITY);
}

int main() {
    printf("off: %d\n", privilege(false));
    checks();
    printf("on: %d\n", privilege(true));
    checks();

    SC_HANDLE m = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (SC_HANDLE old = OpenServiceW(m, L"PntAudit", DELETE)) DeleteService(old), CloseServiceHandle(old);
    SC_HANDLE s = CreateServiceW(m, L"PntAudit", L"PntAudit", SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START,
                                 SERVICE_ERROR_NORMAL, L"C:\\nowhere.exe", nullptr, nullptr, nullptr, nullptr, nullptr);
    printf("service made: %d\n", s != nullptr);
    SC_HANDLE a = OpenServiceW(m, L"PntAudit", ACCESS_SYSTEM_SECURITY);
    printf("opened for auditing: %d, error %lu\n", a != nullptr, a ? 0 : GetLastError());
    PSECURITY_DESCRIPTOR sd;
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"S:(AU;FA;CCDCLCSWRPWPDTLOCRSDRCWDWO;;;WD)", 1, &sd, nullptr);
    BOOL set = SetServiceObjectSecurity(a, SACL_SECURITY_INFORMATION, sd);
    printf("rules set: %d, error %lu\n", set, set ? 0 : GetLastError());
    BYTE got[1024];
    DWORD need = 0;
    BOOL read = QueryServiceObjectSecurity(a, SACL_SECURITY_INFORMATION, got, sizeof got, &need);
    printf("rules read: %d, error %lu\n", read, read ? 0 : GetLastError());
    LPWSTR text = nullptr;
    if (read && ConvertSecurityDescriptorToStringSecurityDescriptorW(got, 1, SACL_SECURITY_INFORMATION, &text, nullptr)) printf("  %ls\n", text);
    if (a) CloseServiceHandle(a);
    printf("off: %d\n", privilege(false));
    a = OpenServiceW(m, L"PntAudit", ACCESS_SYSTEM_SECURITY);
    printf("opened for auditing: %d, error %lu\n", a != nullptr, a ? 0 : GetLastError());
    if (a) CloseServiceHandle(a);
    DeleteService(s);
    CloseServiceHandle(s), CloseServiceHandle(m);
}
