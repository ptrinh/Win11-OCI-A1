// Reads and writes that call a routine when they are done: ReadFileEx and WriteFileEx. "The ReadFileEx function ignores the OVERLAPPED structure's
// hEvent member" (Microsoft's page of it), so programs keep there what the request is about, and find it by the address that the routine gets.
#include <windows.h>
#include <stdio.h>
#include <string.h>

struct Request {
    OVERLAPPED o;
    const char *name;
    DWORD error, bytes;
    int calls;
};
static OVERLAPPED *g_given;

static void WINAPI done(DWORD error, DWORD bytes, OVERLAPPED *o) {
    g_given = o;
    if (IsBadReadPtr(o, sizeof *o) || !o->hEvent) return;  // not one of ours
    Request *r = static_cast<Request *>(o->hEvent);
    r->error = error;
    r->bytes = bytes;
    ++r->calls;
}

static void begin(Request &r, const char *name, DWORD at = 0) {
    r = {};
    r.name = name;
    r.o.Offset = at;
    r.o.hEvent = &r;
    g_given = nullptr;
}

static void end(Request &r, BOOL began) {
    for (int i = 0; began && !g_given && i < 100; ++i) SleepEx(50, TRUE);
    printf("%s: %s, %s, called %d times, error %lu, %lu bytes, block %lu and %lu\n", r.name, began ? "began" : "failed",
           g_given == &r.o ? "the same request" : g_given ? "another address" : "no call", r.calls, r.error, r.bytes,
           static_cast<DWORD>(r.o.Internal), static_cast<DWORD>(r.o.InternalHigh));
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    Request r, s;
    char text[32] = {}, more[32] = {};

    HANDLE f = CreateFileW(L"C:\\t\\routines.tmp", GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    begin(r, "write");
    end(r, WriteFileEx(f, "a file of 20 letters", 20, &r.o, done));
    begin(r, "read");
    end(r, ReadFileEx(f, text, 6, &r.o, done));
    printf("  \"%s\"\n", text);

    // Two at once: each routine gets its own.
    begin(r, "first", 2);
    begin(s, "second", 10);
    memset(text, 0, sizeof text);
    const BOOL one = ReadFileEx(f, text, 4, &r.o, done), two = ReadFileEx(f, more, 10, &s.o, done);
    for (int i = 0; r.calls + s.calls < 2 && i < 100; ++i) SleepEx(50, TRUE);
    printf("two: %d %d, called %d and %d times, %lu and %lu bytes, \"%s\" and \"%s\"\n", one, two, r.calls, s.calls, r.bytes, s.bytes, text, more);
    CloseHandle(f);

    // A pipe: one read finds something there, the other has to wait for it.
    HANDLE server = CreateNamedPipeW(L"\\\\.\\pipe\\routines", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE, 1, 4096, 4096, 0, nullptr);
    HANDLE client = CreateFileW(L"\\\\.\\pipe\\routines", GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD n;
    memset(text, 0, sizeof text);
    WriteFile(client, "there", 5, &n, nullptr);
    begin(r, "pipe, at once");
    end(r, ReadFileEx(server, text, sizeof text, &r.o, done));
    begin(r, "pipe, later");
    const BOOL began = ReadFileEx(server, text, sizeof text, &r.o, done);
    WriteFile(client, "later", 5, &n, nullptr);
    end(r, began);
    printf("  \"%s\"\n", text);
}
