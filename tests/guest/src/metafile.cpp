// Metafiles: what is drawn is written down, counted and measured, kept as bytes and in a file, and drawn again (#1436, #1437).
#include <windows.h>
#include <stdio.h>

static const char *yes(bool b) { return b ? "yes" : "no"; }

static int CALLBACK record(HDC, HANDLETABLE *, const ENHMETARECORD *r, int, LPARAM) {
    if (r->iType == EMR_RECTANGLE) {
        const RECTL &b = ((const EMRRECTANGLE *)r)->rclBox;
        printf(" rectangle(%ld,%ld,%ld,%ld)", b.left, b.top, b.right, b.bottom);
    } else {
        printf(" %lu", r->iType);
    }
    return 1;
}

static void about(const char *name, HENHMETAFILE m) {
    ENHMETAHEADER h = {};
    const UINT n = GetEnhMetaFileHeader(m, sizeof h, &h);
    printf("%s: header %s, %lu records, bounds %ld,%ld,%ld,%ld, size right %s\n", name, yes(n >= 100 && h.dSignature == ENHMETA_SIGNATURE), h.nRecords, h.rclBounds.left,
           h.rclBounds.top, h.rclBounds.right, h.rclBounds.bottom, yes(h.nBytes == GetEnhMetaFileBits(m, 0, nullptr)));
}

static int CALLBACK one(HDC on, HANDLETABLE *table, const ENHMETARECORD *r, int n, LPARAM) { return PlayEnhMetaFileRecord(on, table, r, n); }

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    // With nothing named: in memory, like the screen.
    HDC d = CreateEnhMetaFileW(nullptr, nullptr, nullptr, nullptr);
    printf("made: %s, kind %lu\n", yes(d), GetObjectType(d));
    HDC screen = GetDC(nullptr);
    printf("as wide as the screen: %s\n", yes(GetDeviceCaps(d, HORZRES) == GetDeviceCaps(screen, HORZRES)));
    HBITMAP bitmap = CreateBitmap(4, 4, 1, 32, nullptr);
    printf("takes a bitmap: %s\n", yes(SelectObject(d, bitmap)));
    HBRUSH red = CreateSolidBrush(RGB(255, 0, 0));
    SelectObject(d, red);
    SelectObject(d, GetStockObject(NULL_PEN));
    Rectangle(d, 10, 20, 51, 41);
    HENHMETAFILE m = CloseEnhMetaFile(d);
    printf("closed: %s, kind %lu\n", yes(m), GetObjectType(m));
    about("one rectangle", m);
    printf("records:");
    EnumEnhMetaFile(nullptr, m, record, nullptr, nullptr);
    printf("\n");

    // Filled and far to the left of 0.
    d = CreateEnhMetaFileW(nullptr, nullptr, nullptr, nullptr);
    RECT far_left = {-300, -200, -100, 5};
    FillRect(d, &far_left, red);
    HENHMETAFILE left = CloseEnhMetaFile(d);
    about("filled, left of 0", left);
    DeleteEnhMetaFile(left);

    // With nothing in it, and with a frame that is given.
    RECT frame = {0, 0, 10000, 5000};
    d = CreateEnhMetaFileW(nullptr, nullptr, &frame, L"PocketNT\0A picture\0");
    HENHMETAFILE empty = CloseEnhMetaFile(d);
    about("empty", empty);
    ENHMETAHEADER h = {};
    GetEnhMetaFileHeader(empty, sizeof h, &h);
    wchar_t text[40] = {};
    const UINT length = GetEnhMetaFileDescriptionW(empty, 40, text);
    printf("frame %ld,%ld,%ld,%ld, description %u: %ls, %ls\n", h.rclFrame.left, h.rclFrame.top, h.rclFrame.right, h.rclFrame.bottom, length, text, text + 9);
    DeleteEnhMetaFile(empty);

    // As bytes, and drawn again in its own size.
    const UINT size = GetEnhMetaFileBits(m, 0, nullptr);
    BYTE *bits = (BYTE *)malloc(size);
    GetEnhMetaFileBits(m, size, bits);
    HENHMETAFILE copy = SetEnhMetaFileBits(size, bits);
    about("from its bytes", copy);
    HDC to = CreateCompatibleDC(screen);
    HBITMAP shows = CreateCompatibleBitmap(screen, 100, 100);
    SelectObject(to, shows);
    PatBlt(to, 0, 0, 100, 100, WHITENESS);
    RECT where = {10, 20, 50, 40};
    EnumEnhMetaFile(to, m, one, nullptr, &where);
    printf("drawn again: in it %06lx, before it %06lx, after it %06lx\n", GetPixel(to, 30, 30), GetPixel(to, 5, 30), GetPixel(to, 30, 45));

    // All of it, where its bounds are. The one is counted in hundredths of a millimetre and the other in pixels: a pixel may be between them.
    PatBlt(to, 0, 0, 100, 100, WHITENESS);
    printf("played: %s, in it %06lx, far from it %06lx\n", yes(PlayEnhMetaFile(to, m, &where)), GetPixel(to, 30, 30), GetPixel(to, 70, 30));

    // Within a region: nothing of it shows outside, and the next region of the program is within that one until the old state is back.
    PatBlt(to, 0, 0, 100, 100, WHITENESS);
    SaveDC(to);
    IntersectClipRect(to, 20, 20, 40, 40);
    const int meta = SetMetaRgn(to);
    SelectClipRgn(to, nullptr);
    PatBlt(to, 0, 0, 100, 100, BLACKNESS);
    printf("limit %d: in it %06lx, outside %06lx", meta, GetPixel(to, 30, 30), GetPixel(to, 10, 30));
    RestoreDC(to, -1);
    PatBlt(to, 0, 0, 100, 100, BLACKNESS);
    printf(", without it %06lx\n", GetPixel(to, 10, 30));

    // In a file.
    wchar_t file[MAX_PATH];
    GetTempPathW(MAX_PATH, file);
    lstrcatW(file, L"metafile.emf");
    d = CreateEnhMetaFileW(screen, file, nullptr, nullptr);
    MoveToEx(d, 5, 5, nullptr);
    LineTo(d, 60, 5);
    DeleteEnhMetaFile(CloseEnhMetaFile(d));
    HENHMETAFILE read = GetEnhMetaFileW(file);
    about("from a file", read);
    DeleteEnhMetaFile(read);
    printf("the file goes: %s\n", yes(DeleteFileW(file)));

    // The old kind, and the one made into the other.
    HDC old = CreateMetaFileW(nullptr);
    printf("old: %s, kind %lu\n", yes(old), GetObjectType(old));
    SetWindowExtEx(old, 100, 100, nullptr);
    Rectangle(old, 1, 2, 30, 40);
    HMETAFILE w = CloseMetaFile(old);
    printf("closed: %s, kind %lu, %u bytes\n", yes(w), GetObjectType(w), GetMetaFileBitsEx(w, 0, nullptr));
    printf("deleted: %s, again: %s\n", yes(DeleteMetaFile(w)), yes(DeleteMetaFile(w)));

    // Many, one after the other: each gives back what it took.
    int made = 0;
    for (int i = 0; i < 3000; ++i) {
        HDC one = CreateEnhMetaFileW(nullptr, nullptr, nullptr, nullptr);
        if (!one) break;
        Rectangle(one, 0, 0, 10, 10);
        made += DeleteEnhMetaFile(CloseEnhMetaFile(one)) != 0;
    }
    printf("3000 in a row: %s\n", yes(made == 3000));
    printf("deleted: %s\n", yes(DeleteEnhMetaFile(m) && DeleteEnhMetaFile(copy)));
    free(bits);
    return 0;
}
