#include <windows.h>

extern "C" __declspec(dllexport) HRESULT WINAPI DllGetActivationFactory(void* activatableClassId, void** factory) {
    (void)activatableClassId;
    if (!factory) return E_POINTER;
    *factory = nullptr;
    return CLASS_E_CLASSNOTAVAILABLE;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst;
    (void)reason;
    (void)reserved;
    return TRUE;
}
