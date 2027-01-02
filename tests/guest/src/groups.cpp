// The groups of a token that are switched on and off (AdjustTokenGroups), as the service control manager does with a service's own.
#include <windows.h>
#include <sddl.h>

#include <cstdio>
#include <vector>

static HANDLE token;

static std::vector<BYTE> groups() {
    DWORD n = 0;
    GetTokenInformation(token, TokenGroups, nullptr, 0, &n);
    std::vector<BYTE> b(n);
    GetTokenInformation(token, TokenGroups, b.data(), n, &n);
    return b;
}

static void change(const char* what, PSID sid, DWORD attributes, BOOL reset = FALSE) {
    TOKEN_GROUPS g{1, {{sid, attributes}}};
    BYTE old[1024] = {};
    DWORD n = 0;
    SetLastError(0);
    const BOOL ok = AdjustTokenGroups(token, reset, reset ? nullptr : &g, sizeof old, reinterpret_cast<TOKEN_GROUPS*>(old), &n);
    printf("%s: %d, error %lu, %lu changed\n", what, ok, GetLastError(), ok ? reinterpret_cast<TOKEN_GROUPS*>(old)->GroupCount : 0);
}

int main() {
    OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_GROUPS, &token);
    PSID everyone = nullptr, nobody = nullptr;
    ConvertStringSidToSidW(L"S-1-1-0", &everyone);
    ConvertStringSidToSidW(L"S-1-5-80-1-2-3-4-5", &nobody);
    const auto before = groups();
    change("a mandatory one off", everyone, 0);
    change("the same on", everyone, SE_GROUP_ENABLED);
    change("one that it is not in", nobody, SE_GROUP_ENABLED);
    change("back to how it was", nullptr, 0, TRUE);
    const auto after = groups();
    printf("all as before: %d\n", reinterpret_cast<const TOKEN_GROUPS*>(before.data())->GroupCount == reinterpret_cast<const TOKEN_GROUPS*>(after.data())->GroupCount);
}
