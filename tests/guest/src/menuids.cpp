// An item that opens a submenu has an identifier of its own (MENUITEMINFO.wID beside hSubMenu), and is changed, grayed and removed
// by it like any other. Tray menus of Go programs (fyne.io/systray) change every item that way, and insert one again when told it is
// not there. A plain item with the same identifier further down is what the identifier names first.
#include <windows.h>

#include <cstdio>

static HMENU g_menu;

static BOOL set(HMENU menu, UINT id, UINT mask, const wchar_t* text, HMENU sub = nullptr) {
    MENUITEMINFOW i{};
    i.cbSize = sizeof i;
    i.fMask = mask;
    i.fType = MFT_STRING;
    i.wID = id;
    i.hSubMenu = sub;
    i.dwTypeData = const_cast<wchar_t*>(text);
    return SetMenuItemInfoW(menu, id, FALSE, &i);
}

// The items of a menu in order: identifier, whether it opens a submenu, state, text.
static void list(const char* what, HMENU menu) {
    printf("%s:", what);
    for (int at = 0; at < GetMenuItemCount(menu); ++at) {
        wchar_t text[40] = L"";
        MENUITEMINFOW i{};
        i.cbSize = sizeof i;
        i.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_STATE | MIIM_STRING;
        i.dwTypeData = text;
        i.cch = 40;
        GetMenuItemInfoW(menu, static_cast<UINT>(at), TRUE, &i);
        printf(" [%u%s%s %ls]", i.wID, i.hSubMenu ? " opens" : "", i.fState & MFS_GRAYED ? " gray" : "", text);
    }
    printf("\n");
}

// What the identifier names, as Windows' own library finds it in the menu.
static void named(UINT id) {
    wchar_t text[40] = L"";
    MENUITEMINFOW i{};
    i.cbSize = sizeof i;
    i.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_STRING;
    i.dwTypeData = text;
    i.cch = 40;
    const BOOL there = GetMenuItemInfoW(g_menu, id, FALSE, &i);
    printf("%u names: %d%s %ls\n", id, there, i.hSubMenu ? " opens" : "", text);
}

int main() {
    g_menu = CreatePopupMenu();
    HMENU sub = CreatePopupMenu();
    AppendMenuW(g_menu, MF_STRING, 10, L"plain");
    AppendMenuW(g_menu, MF_STRING, 20, L"other");
    AppendMenuW(sub, MF_STRING, 30, L"inside");
    printf("gets a submenu: %d\n", set(g_menu, 20, MIIM_SUBMENU, nullptr, sub));
    list("menu", g_menu);
    named(20);
    printf("new text: %d\n", set(g_menu, 20, MIIM_STRING, L"renamed"));
    printf("grayed, was: %x\n", EnableMenuItem(g_menu, 20, MF_BYCOMMAND | MF_GRAYED));
    printf("default: %d, now %u\n", SetMenuDefaultItem(g_menu, 20, FALSE), GetMenuDefaultItem(g_menu, FALSE, GMDI_USEDISABLED));
    list("menu", g_menu);
    printf("inside, by the menu above: %d\n", set(g_menu, 30, MIIM_STRING, L"within"));
    list("submenu", sub);

    // The same identifier on a plain item inside: that one first.
    AppendMenuW(sub, MF_STRING, 20, L"twin");
    named(20);
    printf("new text: %d\n", set(g_menu, 20, MIIM_STRING, L"changed"));
    list("menu", g_menu);
    list("submenu", sub);
    printf("removed: %d\n", DeleteMenu(g_menu, 20, MF_BYCOMMAND));
    list("menu", g_menu);
    list("submenu", sub);
    named(20);
    printf("removed: %d\n", DeleteMenu(g_menu, 20, MF_BYCOMMAND));
    list("menu", g_menu);
    printf("removed: %d\n", DeleteMenu(g_menu, 20, MF_BYCOMMAND));
    DestroyMenu(g_menu);
    return 0;
}
