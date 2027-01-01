// User-mode debugging support (Dbgk / Debug Object subsystem)
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../ke.hpp"
#include "../nt.hpp"
#include "../object.hpp"
#include "../thread.hpp"

namespace pn {

enum class DbgState : u32 {
    Idle = 0,
    ReplyPending = 1,
    CreateThread = 2,
    CreateProcess = 3,
    ExitThread = 4,
    ExitProcess = 5,
    Exception = 6,
    Breakpoint = 7,
    SingleStep = 8,
    LoadDll = 9,
    UnloadDll = 10,
};

constexpr u32 DEBUG_KILL_ON_CLOSE = 0x1;
constexpr NTSTATUS DBG_CONTINUE = 0x00010002;
constexpr NTSTATUS DBG_EXCEPTION_NOT_HANDLED = 0x80010001;
constexpr NTSTATUS DBG_TERMINATE_THREAD = 0x40010003;
constexpr NTSTATUS DBG_TERMINATE_PROCESS = 0x40010004;
constexpr u32 DBG_PRINTEXCEPTION_C = 0x40010006;
constexpr u32 DBG_PRINTEXCEPTION_WIDE_C = 0x4001000A;
constexpr u32 DBG_RIPEXCEPTION = 0x40010007;

struct DbgkmCreateThread {
    u32 SubSystemKey = 0;
    u32 pad = 0;
    u64 StartAddress = 0;
};

struct DbgkmCreateProcess {
    u32 SubSystemKey = 0;
    u32 pad = 0;
    u64 FileHandle = 0;
    u64 BaseOfImage = 0;
    u32 DebugInfoFileOffset = 0;
    u32 DebugInfoSize = 0;
    DbgkmCreateThread InitialThread{};
};

struct DbgkmExitThread {
    u32 ExitStatus = 0;
};

struct DbgkmExitProcess {
    u32 ExitStatus = 0;
};

struct DbgkmLoadDll {
    u64 FileHandle = 0;
    u64 BaseOfDll = 0;
    u32 DebugInfoFileOffset = 0;
    u32 DebugInfoSize = 0;
    u64 NamePointer = 0;
};

struct DbgkmUnloadDll {
    u64 BaseOfDll = 0;
};

struct DbgkmException {
    ExceptionRecord ExceptionRecord{};
    u32 FirstChance = 0;
    u32 pad = 0;
};

struct DbgUiCreateThread {
    u64 HandleToThread = 0;
    DbgkmCreateThread NewThread{};
};

struct DbgUiCreateProcess {
    u64 HandleToProcess = 0;
    u64 HandleToThread = 0;
    DbgkmCreateProcess NewProcess{};
};



struct DbgUiWaitStateChange {
    DbgState NewState = DbgState::Idle;
    u32 pad = 0;
    ClientId AppClientId{};
    union {
        DbgkmException Exception;
        DbgUiCreateThread CreateThread;
        DbgUiCreateProcess CreateProcessInfo;
        DbgkmExitThread ExitThread;
        DbgkmExitProcess ExitProcess;
        DbgkmLoadDll LoadDll;
        DbgkmUnloadDll UnloadDll;
    } StateInfo{};
};

// What a debugger is told. Its handles are made when the debugger takes the event.
struct DebugEvent {
    DbgState state = DbgState::Idle;
    u64 pid = 0, tid = 0;
    u64 a4 = 0, a5 = 0;  // the base, the thread's TEB or the exit status; where it starts
    std::string data;    // the path of an image, or the ExceptionRecord
    int waits_in = 0;    // the host process where the thread waits for the answer; 0: nobody waits
};

struct DebugObject : Object {
    explicit DebugObject(u32 flags);
    ~DebugObject() override;

    u64 id = 0;
    std::atomic<bool> kill_on_close{false};

    mutable std::mutex mu;  // not held while wait_mutex() is taken: signaled() is asked with that one held
    std::condition_variable cv;
    std::deque<DebugEvent> events;
    std::unordered_map<u64, DebugEvent> in_flight;  // by process: each has one event at a time with the debugger
    std::unordered_set<u64> attached;               // processes that are debugged and have not ended
    std::unordered_map<u64, std::deque<DebugEvent>> late;  // of a process that is being attached: after the first ones

    bool waitable() const override { return true; }
    bool signaled(Thread*) const override;
    std::deque<DebugEvent>::const_iterator next() const;  // mu held
};

// Who debugs a process: the host process of the debugger, 0 for nobody, and its debug object there.
struct DebuggerLink {
    int host = 0;
    u64 object = 0;
};
DebuggerLink debugger_of(const Process& p);
void set_debugger(Process& p, DebuggerLink link, bool kill);

// Module tracking for loaded images
struct MappedModule {
    std::u16string path;
    u64 base = 0;
    u64 size = 0;
    u64 entry_point = 0;
};

void record_module_load(const std::u16string& path, u64 base, u64 size, u64 entry);
bool record_module_unload(u64 base);
std::vector<MappedModule> get_mapped_modules();

// Debug notification hooks called by kernel
bool is_process_debugged();
bool debug_notify_exception(ucontext_t* uc, const ExceptionRecord& rec, bool first_chance);
void debug_notify_process_create(const std::u16string& path, u64 base, u64 entry);
void debug_notify_thread_create(u64 start);
void debug_notify_thread_exit(u32 status);
void debug_notify_module_load(const std::u16string& path, u64 base, u64 size, u64 entry);
void debug_notify_module_unload(u64 base);
void debug_notify_process_exit(u32 status);
// A process ended without having said so itself. Its debugger hears of it, once. No lock held.
void debug_process_gone(DebuggerLink debugger, u64 pid, u64 tid, u32 status);
// This process ends: the ones that it debugs end with it, unless it wanted otherwise.
void debug_leaving();

// RPC helpers for debug events and thread state
void handle_debug_rpc(const ke::Message& q, ke::Message& a);
std::shared_ptr<DebugObject> find_debug_object_by_id(u64 id);
u64 open_debugger_file(const std::u16string& nt_path);

}  // namespace pn
