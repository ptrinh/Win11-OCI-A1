#pragma once
#include "ui.hpp"

// Alt+Tab, Task View, and Virtual Desktops (Desktop 1, Desktop 2, ...).
namespace switcher {
void init();  // on the taskbar's thread
void step(bool back);  // Alt+Tab, once more
void toggle();
void fit();  // to the screen and the colours as they are now
void hide();
// A small picture of a window, or null if it is minimized or empty. `until`, as GetTickCount64 counts: how long programs may take to paint for it.
Canvas *capture(HWND w, int max_w, int max_h, ULONGLONG until);
void forget_wallpaper();  // there is another one

int desktop_count();
int current_desktop();
int desktop_number(int index);
void switch_desktop(int index);
void add_desktop(bool enter = true);
void close_desktop(int index);
void move_window_to_desktop(HWND w, int target_index);
void restore_all_desktops();  // shows what is on any of them, also from another process
bool away(HWND w);            // whether it is on another desktop
void follow(HWND w);          // the one that is in front now: to the desktop that it is on
void tidy();                  // now and then
}
