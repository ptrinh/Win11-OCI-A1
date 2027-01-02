#pragma once
#include "ui.hpp"

#include <string>

namespace taskbar {
bool start();       // makes the taskbar on its own thread; true once its window exists
HWND window();
void set_desktop(HWND desktop);
HWND desktop();     // null until shell32 has made it
void set_edge(int edge);  // what to leave free at both sides, before start()
UINT look_message();      // to its window later on; wParam: as many pixels. The theme may be another one too
constexpr ULONG_PTR kStartProgram = 0x504E5453;  // to its window as WM_COPYDATA: the path of a program from the list

// For the shell's other windows, on the same thread.
bool on_taskbar(HWND w);  // whether it has a button
HICON icon_of(HWND w);
void bring(HWND w);       // to the front, from the taskbar too
bool in_the_middle();     // where the icons are
bool start_on_bar();      // the Start menu rests on the taskbar instead of px(12) above it
void changed();           // draws it again
int arrow();              // the middle of the arrow for hidden icons, from the side that the taskbar begins at
void refresh_now();       // refreshes window list and redraws immediately
RECT tray_rect(int i);    // where an icon of the notification area is, on the screen; the arrow, for one behind it
void show_tip(const wchar_t *text, int middle, int bottom);
void hide_tip();
bool is_pinned(const std::wstring &path, const std::wstring &target = L"");
void toggle_pin(const std::wstring &path, const std::wstring &name = L"", const std::wstring &target = L"");
}
