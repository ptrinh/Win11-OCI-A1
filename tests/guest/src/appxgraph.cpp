#include <windows.h>
#include <stdio.h>

static bool read_dword(HKEY key, const wchar_t* name, DWORD expected) {
    DWORD val = 0xFFFFFFFF;
    DWORD type = 0;
    DWORD size = sizeof(val);
    LONG rc = RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&val), &size);
    return rc == ERROR_SUCCESS && type == REG_DWORD && val == expected;
}

int main() {
    const wchar_t* key_path =
        L"SOFTWARE\\Microsoft\\WindowsRuntime\\ActivatableClassId\\PocketNT.Test.SampleClass";
    HKEY key = nullptr;
    LONG rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, key_path, 0, KEY_READ | KEY_WOW64_64KEY, &key);
    if (rc != ERROR_SUCCESS) {
        printf("activatable class key missing: %ld\n", rc);
        return 1;
    }
    printf("class key ok\n");

    wchar_t dll_path[MAX_PATH]{};
    DWORD type = 0;
    DWORD size = sizeof(dll_path);
    rc = RegQueryValueExW(key, L"DllPath", nullptr, &type, reinterpret_cast<BYTE*>(dll_path), &size);
    if (rc != ERROR_SUCCESS || type != REG_SZ || dll_path[0] == L'\0') {
        printf("dll path missing: %ld\n", rc);
        RegCloseKey(key);
        return 2;
    }
    printf("dll path ok\n");

    if (!read_dword(key, L"ActivationType", 0) ||
        !read_dword(key, L"Threading", 0) ||
        !read_dword(key, L"TrustLevel", 0)) {
        printf("class metadata mismatch\n");
        RegCloseKey(key);
        return 3;
    }
    printf("class metadata ok\n");
    RegCloseKey(key);

    HMODULE mod = LoadLibraryW(dll_path);
    if (!mod) {
        printf("load dll failed: %lu\n", GetLastError());
        return 4;
    }
    auto fn = GetProcAddress(mod, "DllGetActivationFactory");
    if (!fn) {
        printf("export missing\n");
        FreeLibrary(mod);
        return 5;
    }
    printf("dll export ok\n");
    FreeLibrary(mod);
    return 0;
}
