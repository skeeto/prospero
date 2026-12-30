// Win32 platform layer: no CRT and no headers
// $ cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/Toolchain-Mingw64.cmake
// $ c++ -std=c++20 -nostartfiles -o prospero.exe src/main_win32.cpp
//       src/deskwin32.cpp -ladvapi32 -lwinhttp -luser32 -lgdi32
//
// Imports only kernel32.dll, advapi32.dll (RtlGenRandom), and winhttp.dll,
// and user32.dll and gdi32.dll for the desktop helper (deskwin32.cpp),
// with nothing newer than Windows XP SP3, so the XP engine, an i686 build
// with PROSPERO_GUI off, comes from this file too. tests/imports.py checks
// the imports against XP's own export lists. Newer functions are looked
// up at run time (GetProcAddress), as are Winsock's and Schannel's, and
// newer options tried first with a fallback (the automatic proxy). On XP,
// neither https nor TLS on a connection can work, since it has no TLS 1.2,
// and tools leave the harness's own job when it has one, since jobs do not
// nest there (jobcheck).
//
// Each tool process runs in its own job object that kills the whole tree
// when its last handle closes, which includes this process dying by any
// means. HTTP goes through WinHTTP in synchronous mode, one thread per
// request, cancelled by closing the request handle from another thread.
// Other connections (os_net) go through Winsock, with Schannel for TLS.
//
// Paths are UTF-8 with either separator. Each is made absolute and
// extended-length (\\?\) before use, so MAX_PATH never applies. A path
// or name holding a null byte names nothing, rather than being cut short
// at the system call.
//
// This is free and unencumbered software released into the public domain.
#define PROSPERO_DESKTOP 1  // its own desktop helper (deskwin32.cpp)
#if PROSPERO_GUI
#  include "imgui.h"
#  include "imgui_internal.h"
#  include "misc/freetype/imgui_freetype.h"
#  include "md4c.h"
#endif
#include "prospero.cpp"
#include "wide.cpp"

enum : i32 {
    CREATE_NEW                        = 1,
    DELETE_                           = 0x00010000,
    ERROR_ACCESS_DENIED               = 5,
    ERROR_ALREADY_EXISTS              = 183,
    ERROR_BAD_NETPATH                 = 53,
    ERROR_BAD_PATHNAME                = 161,
    ERROR_CANT_ACCESS_FILE            = 1920,
    ERROR_DIRECTORY                   = 267,
    ERROR_DIRECTORY_NOT_SUPPORTED     = 336,
    ERROR_DIR_NOT_EMPTY               = 145,
    ERROR_FILE_EXISTS                 = 80,
    ERROR_FILE_NOT_FOUND              = 2,
    ERROR_HANDLE_EOF                  = 38,
    ERROR_INSUFFICIENT_BUFFER         = 122,
    ERROR_INVALID_DRIVE               = 15,
    ERROR_INVALID_NAME                = 123,
    ERROR_INVALID_PARAMETER           = 87,
    ERROR_LOCK_VIOLATION              = 33,
    ERROR_NO_MORE_FILES               = 18,
    ERROR_PATH_NOT_FOUND              = 3,
    ERROR_SHARING_VIOLATION           = 32,
    ERROR_USER_MAPPED_FILE            = 1224,
    ERROR_WRITE_PROTECT               = 19,
    FILE_APPEND_DATA                  = 4,
    FILE_ATTRIBUTE_DEVICE             = 0x40,
    FILE_ATTRIBUTE_DIRECTORY          = 0x10,
    FILE_ATTRIBUTE_NORMAL             = 0x80,
    FILE_ATTRIBUTE_READONLY           = 0x01,
    FILE_ATTRIBUTE_REPARSE_POINT      = 0x400,
    FILE_BEGIN                        = 0,
    FILE_FLAG_BACKUP_SEMANTICS        = 0x02000000,
    FILE_FLAG_OPEN_REPARSE_POINT      = 0x00200000,
    FILE_SHARE_ALL                    = 7,
    FILE_TYPE_DISK                    = 1,
    FILE_TYPE_CHAR                    = 2,
    FIND_FIRST_EX_LARGE_FETCH         = 2,
    FSCTL_GET_REPARSE_POINT           = 0x000900a8,
    MAXIMUM_REPARSE_DATA_BUFFER_SIZE  = 16*1024,
    FindExInfoBasic                   = 1,
    FindExInfoStandard                = 0,
    FindExSearchNameMatch             = 0,
    FILE_LIST_DIRECTORY               = 1,
    FILE_READ_ATTRIBUTES              = 0x80,
    GENERIC_READ                      = (i32)0x80000000,
    GENERIC_WRITE                     = 0x40000000,
    GetFileExInfoStandard             = 0,
    INFINITE                          = -1,
    INVALID_FILE_ATTRIBUTES           = -1,
    IO_REPARSE_TAG_NAME_SURROGATE     = 0x20000000,  // symlinks, junctions
    MEM_COMMIT                        = 0x1000,
    MEM_DECOMMIT                      = 0x4000,
    MEM_RELEASE                       = 0x8000,
    MEM_RESERVE                       = 0x2000,
    MOVEFILE_REPLACE_EXISTING         = 1,
    MOVEFILE_WRITE_THROUGH            = 8,
    OPEN_ALWAYS                       = 4,
    OPEN_EXISTING                     = 3,
    PAGE_NOACCESS                     = 1,
    PAGE_READWRITE                    = 4,
    STACK_SIZE_PARAM_IS_A_RESERVATION = 0x10000,
    STD_ERROR_HANDLE                  = -12,
    SYNCHRONIZE                       = 0x00100000,
    WAIT_OBJECT_0                     = 0,
    WAIT_TIMEOUT                      = 0x102,
    // ntdll
    FILE_CREATE                       = 2,
    FILE_DIRECTORY_FILE               = 0x00000001,
    FILE_NON_DIRECTORY_FILE           = 0x00000040,
    FILE_OPEN                         = 1,
    FILE_OPEN_REPARSE_POINT           = 0x00200000,
    FILE_SYNCHRONOUS_IO_NONALERT      = 0x00000020,
    FILE_WRITE_THROUGH                = 0x00000002,
    FileDispositionInformation        = 13,
    FileDispositionInformationEx      = 64,
    FileFullDirectoryInformation      = 2,
    FileRenameInformation             = 10,
    FileRenameInformationEx           = 65,
    OBJ_CASE_INSENSITIVE              = 0x40,
    OBJ_DONT_REPARSE                  = 0x1000,
    STATUS_FILE_IS_A_DIRECTORY        = (i32)0xc00000ba,
    STATUS_INVALID_PARAMETER          = (i32)0xc000000d,
    STATUS_OBJECT_NAME_INVALID        = (i32)0xc0000033,
    STATUS_REPARSE_POINT_ENCOUNTERED  = (i32)0xc000050b,
    // Processes
    CREATE_NEW_PROCESS_GROUP          = 0x00000200,
    CREATE_NEW_CONSOLE                = 0x00000010,
    CREATE_NO_WINDOW                  = 0x08000000,
    CREATE_SUSPENDED                  = 0x00000004,
    CREATE_UNICODE_ENVIRONMENT        = 0x00000400,
    CREATE_ALWAYS                     = 2,
    ERROR_BROKEN_PIPE                 = 109,
    ERROR_MORE_DATA                   = 234,
    ERROR_NOT_ENOUGH_MEMORY           = 8,
    ERROR_NOT_SUPPORTED               = 50,
    FORMAT_MESSAGE_FROM_HMODULE       = 0x00000800,
    FORMAT_MESSAGE_FROM_SYSTEM        = 0x00001000,
    FORMAT_MESSAGE_IGNORE_INSERTS     = 0x00000200,
    HANDLE_FLAG_INHERIT               = 1,
    HEAP_ZERO_MEMORY                  = 8,
    JOB_KILL_ON_JOB_CLOSE             = 0x2000,
    JOB_DIE_ON_UNHANDLED_EXCEPTION    = 0x400,
    JobObjectExtendedLimitInformation = 9,
    PROCESS_QUERY_LIMITED_INFORMATION = 0x1000,
    SEM_FAILCRITICALERRORS            = 0x0001,
    SEM_NOGPFAULTERRORBOX             = 0x0002,
    SEM_NOOPENFILEERRORBOX            = 0x8000,
    STARTF_USESTDHANDLES              = 0x100,
    STARTF_FORCEOFFFEEDBACK           = 0x80,
    STD_INPUT_HANDLE                  = -10,
    STD_OUTPUT_HANDLE                 = -11,
    ATTACH_PARENT_PROCESS             = -1,
    CTRL_C_EVENT                      = 0,
    CTRL_BREAK_EVENT                  = 1,
    CTRL_CLOSE_EVENT                  = 2,
    // WinHTTP
    ERROR_WINHTTP_OPERATION_CANCELLED = 12017,
    ERROR_WINHTTP_SECURE_CERT_DATE_INVALID = 12037,
    ERROR_WINHTTP_SECURE_CERT_CN_INVALID   = 12038,
    ERROR_WINHTTP_SECURE_INVALID_CA        = 12045,
    ERROR_WINHTTP_SECURE_INVALID_CERT      = 12169,
    ERROR_WINHTTP_SECURE_CERT_REVOKED      = 12170,
    ERROR_WINHTTP_SECURE_FAILURE           = 12175,
    ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE  = 12179,
    WINHTTP_ACCESS_TYPE_AUTOMATIC     = 4,
    WINHTTP_ACCESS_TYPE_DEFAULT       = 0,
    WINHTTP_ACCESS_TYPE_NO_PROXY      = 1,
    WINHTTP_DISABLE_REDIRECTS         = 2,
    WINHTTP_FLAG_SECURE               = 0x00800000,
    WINHTTP_OPTION_DISABLE_FEATURE    = 63,
    WINHTTP_OPTION_PROXY              = 38,
    WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT = 7,
    WINHTTP_QUERY_FLAG_NUMBER         = 0x20000000,
    WINHTTP_QUERY_RAW_HEADERS_CRLF    = 22,
    WINHTTP_QUERY_STATUS_CODE         = 19,
    // Windows XP compatibility
    CREATE_BREAKAWAY_FROM_JOB         = 0x01000000,
    ERROR_NOTLS12                     = 0x20000001,  // ours (bit 29)
    ERROR_PIPEOWNER                   = 0x20000002,  // ours
    ERROR_PIPETAKEN                   = 0x20000003,  // ours
    ERROR_PORTELSEWHERE               = 0x20000004,  // ours
    JOB_BREAKAWAY_OK                  = 0x800,
    JOB_SILENT_BREAKAWAY_OK           = 0x1000,
    WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 = 0x800,
    WINHTTP_OPTION_SECURE_PROTOCOLS   = 84,
};

enum : uz {
    INVALID_HANDLE_VALUE = (uz)-1,
};

struct Filetime {
    u32 lo;
    u32 hi;
};

struct Systemtime {
    unsigned short year, month, weekday, day, hour, minute, second, ms;
};

struct FileAttributes {  // WIN32_FILE_ATTRIBUTE_DATA
    u32      attr;
    Filetime ctime;
    Filetime atime;
    Filetime mtime;
    u32      sizehi;
    u32      sizelo;
};
static_assert(sizeof(FileAttributes) == 36);

struct FileInfo {  // BY_HANDLE_FILE_INFORMATION
    u32      attr;
    Filetime ctime;
    Filetime atime;
    Filetime mtime;
    u32      volume;
    u32      sizehi;
    u32      sizelo;
    u32      links;
    u32      indexhi;
    u32      indexlo;
};
static_assert(sizeof(FileInfo) == 52);

struct FindData {  // WIN32_FIND_DATAW
    u32      attr;
    Filetime ctime;
    Filetime atime;
    Filetime mtime;
    u32      sizehi;
    u32      sizelo;
    u32      reparsetag;
    u32      reserved;
    c16      name[260];
    c16      altname[14];
};
static_assert(sizeof(FindData) == 592);

struct NtName {  // UNICODE_STRING, its lengths in bytes
    c16  len;
    c16  cap;
    c16 *s;
};

struct NtAttrs {  // OBJECT_ATTRIBUTES
    u32     len;
    uz      root;
    NtName *name;
    u32     attr;
    void   *security;
    void   *qos;
};
static_assert(sizeof(NtAttrs) == (sizeof(uz)==8 ? 48 : 24));

struct NtIo {  // IO_STATUS_BLOCK
    uz status;
    uz info;
};

struct NtRename {  // FILE_RENAME_INFORMATION
    u32 replace;  // FileRenameInformationEx: flags, 3 for one that is open too
    uz  root;     // the folder, or null for the one it is in
    u32 len;  // of the name, in bytes
    c16 name[2];
};
static_assert(sizeof(NtRename) == (sizeof(uz)==8 ? 24 : 16));

struct NtEntry {  // FILE_FULL_DIR_INFORMATION
    u32      next;  // bytes to the next, 0 at the last
    u32      index;
    Filetime ctime;
    Filetime atime;
    Filetime mtime;
    Filetime chtime;
    u32      sizelo;
    u32      sizehi;
    u32      alloc[2];
    u32      attr;
    u32      len;  // of the name, in bytes
    u32      tag;  // a reparse point's, else the size of its extended attributes
    c16      name[2];
};
static_assert(sizeof(NtEntry) == 72);

struct Overlapped {  // OVERLAPPED
    uz  internal;
    uz  internalhigh;
    u32 offlo;
    u32 offhi;
    uz  event;
};
static_assert(sizeof(Overlapped) == (sizeof(uz)==8 ? 32 : 20));

struct CriticalSection {  // CRITICAL_SECTION
    uz  debuginfo;
    i32 lockcount;
    i32 recursion;
    uz  owner;
    uz  semaphore;
    uz  spincount;
};
static_assert(sizeof(CriticalSection) == (sizeof(uz)==8 ? 40 : 24));
static_assert(sizeof(CriticalSection) <= sizeof(Lock));
static_assert(alignof(CriticalSection) <= alignof(Lock));

struct StartupInfo {  // STARTUPINFOW
    i32  cb;
    c16 *reserved;
    c16 *desktop;
    c16 *title;
    i32  x, y, xsize, ysize, xchars, ychars, fill;
    i32  flags;
    c16  show;
    c16  reserved2;
    u8  *reserved3;
    uz   input;
    uz   output;
    uz   error;
};

struct ProcessInfo {  // PROCESS_INFORMATION
    uz  process;
    uz  thread;
    i32 pid;
    i32 tid;
};

struct JobLimits {  // JOBOBJECT_EXTENDED_LIMIT_INFORMATION
    i64 proctime;
    i64 jobtime;
    u32 flags;
    uz  minws;
    uz  maxws;
    u32 activeprocs;
    uz  affinity;
    u32 priority;
    u32 scheduling;
    u64 io[6];
    uz  procmem;
    uz  jobmem;
    uz  peakprocmem;
    uz  peakjobmem;
};
static_assert(sizeof(JobLimits) == (sizeof(uz)==8 ? 144 : 112));

struct ProxyInfo {  // WINHTTP_PROXY_INFO
    u32  access;
    c16 *proxy;
    c16 *bypass;
};

#define W32(r, p) extern "C" __declspec(dllimport) r __stdcall p noexcept
W32(b32,    CloseHandle(uz));
W32(b32,    CreateDirectoryW(c16 *, uz));
W32(uz,     CreateEventW(uz, b32, b32, c16 *));
W32(uz,     CreateFileW(c16 *, i32, i32, uz, i32, i32, uz));
W32(uz,     CreateThread(uz, iz, u32 (__stdcall *)(void *), void *, i32,
                         i32 *));
W32(b32,    DeleteFileW(c16 *));
W32(b32,    DeviceIoControl(uz, i32, void *, i32, void *, i32, i32 *,
                            Overlapped *));
W32(void,   EnterCriticalSection(CriticalSection *));
W32(void,   ExitProcess[[noreturn]](i32));
W32(b32,    FileTimeToSystemTime(Filetime *, Systemtime *));
W32(b32,    FindClose(uz));
W32(uz,     FindFirstFileExW(c16 *, i32, FindData *, i32, uz, i32));
W32(b32,    FindNextFileW(uz, FindData *));
W32(b32,    FlushFileBuffers(uz));
W32(c16 *,  GetCommandLineW());
W32(b32,    GetConsoleMode(uz, i32 *));
W32(i32,    GetEnvironmentVariableW(c16 *, c16 *, i32));
W32(b32,    GetComputerNameExW(i32, c16 *, u32 *));
W32(b32,    GetFileAttributesExW(c16 *, i32, FileAttributes *));
W32(i32,    GetFileAttributesW(c16 *));
W32(b32,    GetFileInformationByHandle(uz, FileInfo *));
W32(b32,    GetFileSizeEx(uz, i64 *));
W32(i32,    GetFileType(uz));
W32(i32,    GetFullPathNameW(c16 *, i32, c16 *, c16 **));
W32(i32,    GetLongPathNameW(c16 *, c16 *, i32));
W32(i32,    GetLastError());
W32(i32,    GetModuleFileNameW(uz, c16 *, i32));
W32(uz,     GetProcessHeap());
W32(uz,     GetStdHandle(i32));
W32(void,   GetSystemTimeAsFileTime(Filetime *));
W32(void *, HeapAlloc(uz, i32, iz));
W32(b32,    HeapFree(uz, i32, void *));
W32(b32,    InitializeCriticalSectionAndSpinCount(CriticalSection *, i32));
W32(void,   LeaveCriticalSection(CriticalSection *));
W32(b32,    MoveFileExW(c16 *, c16 *, i32));
W32(b32,    QueryPerformanceCounter(i64 *));
W32(b32,    QueryPerformanceFrequency(i64 *));
W32(b32,    ReadFile(uz, u8 *, i32, i32 *, Overlapped *));
W32(b32,    RemoveDirectoryW(c16 *));
W32(b32,    SetEndOfFile(uz));
W32(b32,    SetEvent(uz));
W32(b32,    SetFilePointerEx(uz, i64, i64 *, i32));
W32(i32,    RegCloseKey(uz));
W32(i32,    RegEnumKeyExW(uz, i32, c16 *, i32 *, uz, uz, uz, uz));
W32(i32,    RegOpenKeyExW(uz, c16 const *, i32, i32, uz *));
W32(i32,    RegQueryValueExW(uz, c16 const *, uz, i32 *, void *, i32 *));
W32(void,   SetLastError(i32));
W32(u8,     SystemFunction036(void *, i32));  // RtlGenRandom (advapi32)
W32(b32,    SystemTimeToFileTime(Systemtime *, Filetime *));
W32(b32,    SystemTimeToTzSpecificLocalTime(void *, Systemtime *, Systemtime *));
W32(byte *, VirtualAlloc(uz, iz, i32, i32));
W32(b32,    VirtualFree(uz, iz, i32));
W32(i32,    WaitForSingleObject(uz, i32));
W32(uz,     OpenProcess(i32, b32, i32));
W32(b32,    GetProcessTimes(uz, Filetime *, Filetime *, Filetime *, Filetime *));
W32(b32,    WriteConsoleW(uz, c16 *, i32, i32 *, uz));
W32(b32,    WriteFile(uz, u8 *, i32, i32 *, Overlapped *));
W32(void,   DeleteCriticalSection(CriticalSection *));
W32(void *, GetProcAddress(uz, char *));
W32(void,   Sleep(i32));
W32(u32,    GetTickCount());
W32(b32,    AttachConsole(i32));
W32(b32,    FreeConsole());
W32(u32,    GetConsoleProcessList(u32 *, u32));
W32(i32,    GetCurrentProcessId());  // again below, where the rest are
W32(b32,    GenerateConsoleCtrlEvent(i32, i32));
W32(b32,    SetConsoleCtrlHandler(uz, b32));
W32(b32,    SetStdHandle(i32, uz));
W32(b32,    AssignProcessToJobObject(uz, uz));
W32(uz,     CreateJobObjectW(uz, c16 *));
W32(b32,    CreatePipe(uz *, uz *, uz, i32));
W32(b32,    CreateProcessW(c16 *, c16 *, uz, uz, b32, i32, c16 *, c16 *,
                           StartupInfo *, ProcessInfo *));
W32(i32,    FormatMessageW(i32, uz, i32, i32, c16 *, i32, uz));
W32(b32,    FreeEnvironmentStringsW(c16 *));
W32(c16 *,  GetEnvironmentStringsW());
W32(b32,    GetExitCodeProcess(uz, i32 *));
W32(uz,     GetModuleHandleW(c16 *));
W32(i32,    ResumeThread(uz));
W32(i32,    SetErrorMode(i32));
W32(b32,    SetHandleInformation(uz, i32, i32));
W32(uz,     LoadLibraryW(c16 *));
W32(b32,    SetInformationJobObject(uz, i32, void *, i32));
W32(b32,    TerminateJobObject(uz, i32));
W32(b32,    TerminateProcess(uz, i32));
W32(b32,    WinHttpCloseHandle(uz));
W32(uz,     WinHttpConnect(uz, c16 *, c16, i32));  // INTERNET_PORT
W32(uz,     WinHttpOpen(c16 *, i32, c16 *, c16 *, i32));
W32(uz,     WinHttpOpenRequest(uz, c16 *, c16 *, c16 *, c16 *, c16 **, i32));
W32(b32,    WinHttpQueryHeaders(uz, i32, c16 *, void *, i32 *, i32 *));
W32(b32,    WinHttpQueryDataAvailable(uz, i32 *));
W32(b32,    WinHttpReadData(uz, u8 *, i32, i32 *));
W32(b32,    WinHttpReceiveResponse(uz, uz));
W32(b32,    WinHttpSendRequest(uz, c16 *, i32, void *, i32, i32, uz));
W32(b32,    WinHttpSetOption(uz, i32, void *, i32));
W32(b32,    WinHttpSetTimeouts(uz, i32, i32, i32, i32));
// Windows XP compatibility
W32(uz,     GetCurrentProcess());
W32(u32,    GetVersion());
W32(b32,    IsProcessInJob(uz, uz, b32 *));
W32(b32,    QueryInformationJobObject(uz, i32, void *, i32, i32 *));

// GCC emits calls to these even without a CRT. Defining them keeps
// msvcrt.dll out of the imports. GUI builds have the CRT's. Under LTO
// those calls appear only after the definitions would be dropped as
// unused, so they are marked used.
#if !PROSPERO_GUI && (defined(__x86_64__) || defined(__i386__))
extern "C" __attribute((used)) void *memcpy(void *dst, void const *src, uz len)
{
    void *r = dst;
    __asm volatile ("rep movsb" : "+D"(dst), "+S"(src), "+c"(len) : : "memory");
    return r;
}

extern "C" __attribute((used)) void *memmove(void *dst, void const *src, uz len)
{
    void *r = dst;
    if ((uz)dst-(uz)src >= len) {  // forward is safe
        __asm volatile ("rep movsb" : "+D"(dst), "+S"(src), "+c"(len) : : "memory");
    } else {
        dst = (u8 *)dst + len - 1;
        src = (u8 *)src + len - 1;
        __asm volatile ("std; rep movsb; cld"
                        : "+D"(dst), "+S"(src), "+c"(len) : : "memory");
    }
    return r;
}

extern "C" __attribute((used)) void *memset(void *dst, i32 c, uz len)
{
    void *r = dst;
    __asm volatile ("rep stosb" : "+D"(dst), "+c"(len) : "a"(c) : "memory");
    return r;
}

extern "C" __attribute((used)) void *memchr(void const *s, i32 c, uz len)
{
    u8 *p = (u8 *)s;
    for (uz i = 0; i < len; i++) {
        if (p[i] == (u8)c) {
            return p + i;
        }
    }
    return 0;
}

extern "C" __attribute((used)) i32 memcmp(void const *a, void const *b, uz len)
{
    u8 *x = (u8 *)a;
    u8 *y = (u8 *)b;
    for (uz i = 0; i < len; i++) {
        if (x[i] != y[i]) {
            return x[i] - y[i];
        }
    }
    return 0;
}

// For __builtin_strlen on a pointer (memreport.cpp), which GCC makes a
// call to strlen. In asm, since GCC turns a plain loop into a call to
// strlen, itself.
extern "C" __attribute((used)) uz strlen(char const *s)
{
    uz n = (uz)-1;
    __asm volatile ("repne scasb" : "+D"(s), "+c"(n) : "a"(0) : "memory");
    return ~n - 1;
}
#endif

struct Os {
    i64             freq;   // performance counter ticks per second
    CriticalSection spawn;  // held while child handles are inheritable
    CriticalSection console;  // held while attached to a child's console
    uz              std[3];   // standard handles, as at startup
    b32             stdinread;  // os_stdin was called: a reader may block
    b32             fromconsole;  // GUI builds: a console's prompt, no stderr
    void           *gui;    // GUI builds: the window's state (gui_win32.cpp)
    // GetFinalPathNameByHandleW, from Vista on, else null
    u32 (__stdcall *finalpath)(uz, c16 *, u32, u32);
    // ntdll's NtCreateFile, NtSetInformationFile, NtQueryDirectoryFile and
    // RtlNtStatusToDosError, on every Windows: what opens a Real
    i32 (__stdcall *ntcreate)(uz *, u32, NtAttrs *, NtIo *, i64 *, u32, u32,
                              u32, u32, void *, u32);
    i32 (__stdcall *ntset)(uz, NtIo *, void *, u32, i32);
    i32 (__stdcall *ntlist)(uz, uz, uz, uz, NtIo *, void *, u32, i32, u8,
                            NtName *, u8);
    i32 (__stdcall *nterror)(i32);
    b32             oldreal;  // os_oldreal
    // ConPTY, from Windows 10 1809 on, else null: Create, Resize, Close,
    // and from 11 24H2 on, Release (ptyload). Sizes are COORDs, X low.
    i32  (__stdcall *pcreate)(u32, uz, uz, u32, uz *);
    i32  (__stdcall *presize)(uz, u32);
    void (__stdcall *pclose)(uz);
    i32  (__stdcall *prelease)(uz);
    // Set{Thread,Process}Information, from Windows 8 on, else null: the
    // GUI's power throttling (os_guithreadfast, os_guibusy)
    b32  (__stdcall *setthreadinfo)(uz, i32, void *, u32);
    b32  (__stdcall *setprocinfo)(uz, i32, void *, u32);
    // K32GetProcessMemoryInfo, from Windows 7 on, else psapi.dll's
    // GetProcessMemoryInfo, else null: os_memstat
    b32  (__stdcall *meminfo)(uz, void *, u32);
    i32             breakaway;  // a creation flag: tools leave our job
    b32             jobless;    // tools run without jobs (jobcheck)
    i32             warned;     // atomic: jobless was reported
    i32             tls12;      // atomic: WinHTTP has TLS 1.2 (1) or not (-1)
};

enum : iz {
    THREAD_STACK = (iz)1 << 19,
};

static i32 chunk(iz len)  // bound a single ReadFile/WriteFile
{
    i32 max = 1<<21;
    return len<max ? (i32)len : max;
}

static b32 writeall(uz h, Str s)
{
    for (iz off = 0; off < s.len;) {
        i32 len = chunk(s.len - off);
        if (!WriteFile(h, s.data+off, len, &len, 0) || !len) {
            return 0;
        }
        off += len;
    }
    return 1;
}

// FILETIME (100 ns units since 1601) to Unix epoch milliseconds.
static i64 unixms(Filetime t)
{
    u64 ticks = (u64)t.hi<<32 | t.lo;
    return (i64)(ticks/10000) - 11644473600000;
}

// True if a string cannot cross the system call boundary intact.
static b32 hasnul(Str s)
{
    return cut(s, 0).ok;
}

// Absolute, extended-length, null-terminated form of a path. Falls back
// to the plain conversion if the system rejects the path, leaving the
// error for the caller's system call to report. Unlike ssg, it sizes the
// buffer exactly, since a growable arena's committed tail may be short.
static Str16 widepath(Arena *a, Str path)
{
    Str16 rel = towide(a, path);
    i32   cap = GetFullPathNameW(rel.data, 0, 0, 0);  // with terminator
    if (cap <= 0) {
        return rel;
    }
    c16 *buf = alloc<c16>(a, (iz)cap+6);  // room for \\?\UNC before it
    i32  len = GetFullPathNameW(rel.data, cap, buf+6, 0);
    if (!len || len>=cap) {
        return rel;
    }
    return extendpath(buf, len);
}

[[noreturn]] static void os_oom()
{
    writeall(GetStdHandle(STD_ERROR_HANDLE), "prospero: out of memory\n");
    ExitProcess(2);
}

#if PROSPERO_ARENACHECK
static void os_arenafault(Str msg)
{
    writeall(GetStdHandle(STD_ERROR_HANDLE), "prospero: ");
    writeall(GetStdHandle(STD_ERROR_HANDLE), msg);
}
#endif

// Reservations are committed on demand, a page at a time at minimum.
static Region *os_reserve(Os *, iz cap, char const *file, i32 line)
{
    iz    page = 1<<12;
    byte *p    = VirtualAlloc(0, cap, MEM_RESERVE, PAGE_NOACCESS);
    if (!p) {
        return 0;
    }
    if (!VirtualAlloc((uz)p, page, MEM_COMMIT, PAGE_READWRITE)) {
        VirtualFree((uz)p, 0, MEM_RELEASE);
        return 0;
    }
    iz      hdr = (iz)sizeof(Region) + (-(iz)sizeof(Region) & 63);
    Region *r   = (Region *)p;
    r->base      = p + hdr;
    r->cap       = cap - hdr;
    r->committed = page - hdr;
    regionlink(r, file, line);
    return r;
}

static b32 os_commit(Region *r, iz upto)
{
    if (upto <= r->committed) {
        return 1;
    }
    iz    len = upto - r->committed;
    byte *beg = r->base + r->committed;
    if (!VirtualAlloc((uz)beg, len, MEM_COMMIT, PAGE_READWRITE)) {
        return 0;
    }
    regioncommitted(r, upto);
    return 1;
}

static b32 os_committop(Region *r, iz n)
{
    if (n<=0 || n>r->cap) {
        return n == 0;
    } else if (!VirtualAlloc((uz)(r->base + r->cap - n), n, MEM_COMMIT, PAGE_READWRITE)) {
        return 0;
    }
    iz head = (1<<12) - (r->base - (byte *)r);  // the header's page's
    iz have = (n + head + (1<<12) - 1) & -(iz)(1<<12);
    regioncommitted(r, have>r->committed ? have : r->committed);
    return 1;
}

static void os_decommit(Region *r, iz keep)
{
    if (keep >= r->committed) {
        return;
    }
    uz    page = 1<<12;
    byte *lo   = (byte *)((uz)(r->base + keep + page - 1) & -page);
    byte *hi   = r->base + r->committed;
    if (lo < hi) {  // never a size of 0, which means the whole reservation
#if PROSPERO_ARENACHECK
        arenaforget(lo, hi);
#endif
        VirtualFree((uz)lo, hi - lo, MEM_DECOMMIT);
    }
    regioncommitted(r, keep);
}

static void os_release(Os *, Region *r)
{
    regionunlink(r);
#if PROSPERO_ARENACHECK
    arenaforget(r, r->base+r->cap);
#endif
    VirtualFree((uz)r, 0, MEM_RELEASE);
}

// PROCESS_MEMORY_COUNTERS_EX2, whose last two fields came with Windows
// 10 1809: before that, the call takes it only up to privws.
struct W32MemCounters {
    u32 cb;
    u32 faults;
    uz  peakws;
    uz  ws;
    uz  quota[4];
    uz  pagefile;
    uz  peakpagefile;
    uz  priv;
    uz  privws;
    u64 sharedcommit;
};

static MemStat os_memstat(Os *os, Arena)
{
    MemStat r = {-1, -1};
    if (!os->meminfo) {
        return r;
    }
    W32MemCounters m = {};
    m.cb = sizeof(m);
    if (os->meminfo(GetCurrentProcess(), &m, m.cb)) {
        r.commit   = (i64)m.priv;
        r.resident = (i64)m.privws;
        return r;
    }
    m = {};
    m.cb = (u32)((byte *)&m.privws - (byte *)&m);
    if (os->meminfo(GetCurrentProcess(), &m, m.cb)) {
        r.commit   = (i64)m.priv;
        r.resident = (i64)m.ws;  // shared pages too, for want of better
    }
    return r;
}


// Time and entropy

static i64 os_ticks(Os *os)
{
    i64 count = 0;
    QueryPerformanceCounter(&count);
    return count/os->freq*1000000 + count%os->freq*1000000/os->freq;
}

static i64 os_time(Os *)
{
    Filetime ft = {};
    GetSystemTimeAsFileTime(&ft);
    return unixms(ft);
}

static i64 os_utcoffset(Os *, i64 ms)
{
    u64        ticks = (u64)(ms + 11644473600000) * 10000;
    Filetime   utc   = {(u32)ticks, (u32)(ticks>>32)}, loc = {};
    Systemtime su = {}, sl = {};
    if (!FileTimeToSystemTime(&utc, &su) ||
            !SystemTimeToTzSpecificLocalTime(0, &su, &sl) ||
            !SystemTimeToFileTime(&sl, &loc)) {
        return 0;
    }
    return (unixms(loc) - unixms(utc)) / 1000;
}

static b32 os_randbytes(Os *, u8 *buf, iz len)
{
    return SystemFunction036(buf, (i32)len);
}

static u64 os_random(Os *os)
{
    u64 r = 0;
    if (os_randbytes(os, (u8 *)&r, sizeof(r))) {
        return r;
    }
    // Last resort: weak, but still differs between calls and processes.
    r = (u64)os_time(os) ^ (u64)os_ticks(os)<<20 ^ (uz)&r;
    r *= 1111111111111111111u;
    return r ^ r>>32;
}


// Files

static b32 notfound(i32 err)
{
    switch (err) {
    case ERROR_BAD_NETPATH:
    case ERROR_BAD_PATHNAME:
    case ERROR_FILE_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
    case ERROR_INVALID_NAME:
    case ERROR_PATH_NOT_FOUND:
        return 1;
    }
    return 0;
}

static Stat statattr(u32 attr, Filetime mtime, u32 sizehi, u32 sizelo)
{
    Stat r = {};
    r.size  = (i64)sizehi<<32 | sizelo;
    r.mtime = unixms(mtime);
    r.type  = attr&FILE_ATTRIBUTE_DIRECTORY ? STAT_DIR   :
              attr&FILE_ATTRIBUTE_DEVICE    ? STAT_OTHER :
              STAT_FILE;
    return r;
}

// What an open file is.
static Stat statopen(uz h)
{
    Stat     r  = {};
    FileInfo fi = {};
    if (GetFileInformationByHandle(h, &fi) && GetFileType(h)==FILE_TYPE_DISK) {
        r    = statattr(fi.attr, fi.mtime, fi.sizehi, fi.sizelo);
        r.id = ((u64)fi.indexhi<<32 | fi.indexlo) ^ (u64)fi.volume*0x9e3779b97f4a7c15;
        return r;
    }
    r.type = STAT_OTHER;  // a device, pipe, or console
    return r;
}

// The same, and close it.
static Stat stathandle(uz h)
{
    Stat r = statopen(h);
    CloseHandle(h);
    return r;
}

// Stat a null-terminated path, following links.
static Stat statwide(c16 *p)
{
    Stat r = {};

    // Opening with no access rights follows links, and backup semantics
    // permits directories.
    uz h = CreateFileW(
        p, 0, FILE_SHARE_ALL, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0
    );
    if (h != INVALID_HANDLE_VALUE) {
        return stathandle(h);
    }

    // Some system files refuse even that: fall back to the directory
    // entry, which does not follow links. The paging file refuses this
    // too, but its sharing violation shows that the path names an entry,
    // and so is no wildcard pattern, which makes it safe to search for.
    FileAttributes fa = {};
    if (GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) {
        if (!(fa.attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
            return statattr(fa.attr, fa.mtime, fa.sizehi, fa.sizelo);
        }
    } else if (GetLastError() != ERROR_SHARING_VIOLATION) {
        return r;
    }

    FindData fd = {};
    uz       f  = FindFirstFileExW(
        p, FindExInfoStandard, &fd, FindExSearchNameMatch, 0, 0
    );
    if (f == INVALID_HANDLE_VALUE) {
        return r;
    }
    FindClose(f);
    if (fd.attr&FILE_ATTRIBUTE_REPARSE_POINT &&
            fd.reparsetag&IO_REPARSE_TAG_NAME_SURROGATE) {
        // A symlink or junction that would not open has a missing or
        // unreachable target, so like stat(2) report it missing. Other
        // reparse points, such as app execution aliases, are files.
        return r;
    }
    return statattr(fd.attr, fd.mtime, fd.sizehi, fd.sizelo);
}

// Why a file did not open for reading, with that error: opening a
// directory fails with ERROR_ACCESS_DENIED, and so does a directory link
// with a missing target.
static i32 openerr(c16 *p, i32 err)
{
    i32 type = statwide(p).type;
    if (type == STAT_DIR) {
        return READ_NOTFILE;
    } else if (type==STAT_MISSING || notfound(err)) {
        return READ_NOTFOUND;
    }
    return READ_IO;
}

static void os_oldreal(Os *os, b32 on)
{
    os->oldreal = on;
}

// NtCreateFile: a full name, \??\C:\x, or one in the folder dir. Null on
// failure, with its status and the last error. A link met is as a file
// that isn't there.
static uz ntopen(Os *os, uz dir, Str16 name, i32 access, i32 share, i32 how, i32 options,
                 i32 attr, i32 *status)
{
    uz h = 0;
    *status = STATUS_OBJECT_NAME_INVALID;
    if (name.len && name.len<=0x7ffe) {
        c16      bytes = (c16)(2*name.len);
        NtName   n     = {bytes, bytes, name.data};
        NtAttrs  at    = {(u32)sizeof(at), dir, &n, (u32)(OBJ_CASE_INSENSITIVE|attr), 0, 0};
        NtIo     io    = {};
        *status = os->ntcreate(
            &h, (u32)(access|FILE_READ_ATTRIBUTES), &at, &io, 0, FILE_ATTRIBUTE_NORMAL,
            (u32)share, (u32)how, (u32)options, 0, 0
        );
    }
    if (*status >= 0) {
        return h;
    }
    SetLastError(*status==STATUS_REPARSE_POINT_ENCOUNTERED ? ERROR_FILE_NOT_FOUND :
                 *status==STATUS_FILE_IS_A_DIRECTORY ? ERROR_DIRECTORY_NOT_SUPPORTED :
                 os->nterror(*status));
    return 0;
}

// Whether an open file is where p, \\?\C:\x, says it is. Before Vista the
// system can't tell.
static b32 isat(Os *os, Arena scratch, uz h, Str16 p)
{
    if (!os->finalpath) {
        return 1;
    }
    u32   need = os->finalpath(h, 0, 0, 0);  // with terminator
    Str16 at   = {alloc<c16>(&scratch, (iz)need+1), 0};
    u32   got  = need ? os->finalpath(h, at.data, need, 0) : 0;
    at.len = got<need ? (iz)got : 0;
    for (; at.len && at.data[at.len-1]=='\\'; at.len--) {}
    for (; p.len && p.data[p.len-1]=='\\'; p.len--) {}
    b32 same = at.len && at.len==p.len;
    for (iz i = 0; same && i<p.len; i++) {
        c16 x = at.data[i];
        c16 y = p.data[i];
        same = (x>='A' && x<='Z' ? x+32 : x) == (y>='A' && y<='Z' ? y+32 : y);
    }
    return same;
}

// Open what is at a Real, p from widepath, with no link followed on the
// way, or null with the last error. The system refuses them itself
// (OBJ_DONT_REPARSE), from Windows 10 1511 on, but also a volume mounted
// in a folder, which is a part of its files' real paths. There, and where
// it doesn't know the flag, the path is opened by its name, and has to
// have led to where it says.
static uz openreal(Os *os, Arena scratch, Str16 p, i32 access, i32 share, i32 options)
{
    if (!rootlen(p) || p.data[2]!='?') {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return 0;
    }
    i32 status = STATUS_INVALID_PARAMETER;
    uz  h      = 0;
    p.data[1] = '?';  // \\?\ is \??\ to ntdll
    if (!os->oldreal) {
        h = ntopen(os, 0, p, access, share, FILE_OPEN, options, OBJ_DONT_REPARSE, &status);
    }
    p.data[1] = '\\';
    if (h || (status!=STATUS_INVALID_PARAMETER && status!=STATUS_REPARSE_POINT_ENCOUNTERED)) {
        return h;
    }
    if (diskpath(p)) {
        Arena tmp  = scratch;
        Str   path = fromwide(&tmp, p.data, p.len);
        if (os_linkfar(os, tmp, path)) {
            SetLastError(ERROR_FILE_NOT_FOUND);  // to the network, or a device
            return 0;
        }
    }
    p.data[1] = '?';
    i32 kinds = FILE_DIRECTORY_FILE|FILE_NON_DIRECTORY_FILE;
    h = ntopen(os, 0, p, access, share, FILE_OPEN, options&~kinds, 0, &status);
    p.data[1] = '\\';
    if (!h) {
        return 0;
    }
    FileInfo fi  = {};
    b32      dir = GetFileInformationByHandle(h, &fi) && fi.attr&FILE_ATTRIBUTE_DIRECTORY;
    i32      err = !isat(os, scratch, h, p) ? ERROR_FILE_NOT_FOUND :
                   dir && options&FILE_NON_DIRECTORY_FILE ? ERROR_DIRECTORY_NOT_SUPPORTED :
                   !dir && options&FILE_DIRECTORY_FILE ? ERROR_DIRECTORY :
                   0;
    if (err) {
        CloseHandle(h);
        SetLastError(err);
        return 0;
    }
    return h;
}

// Open the folder a Real is in, where the last part of its name, *name,
// is then made, renamed or looked up alone: no link can come between.
static uz openparent(Os *os, Arena *a, Str path, Str16 *name)
{
    Str16 p    = widepath(a, path);
    iz    root = rootlen(p);
    iz    cut  = p.len;
    for (; cut>root && p.data[cut-1]!='\\'; cut--) {}
    *name = {p.data+cut, p.len-cut};
    return openreal(os, *a, {p.data, cut>root ? cut-1 : cut}, FILE_READ_ATTRIBUTES,
                    FILE_SHARE_ALL, FILE_DIRECTORY_FILE);
}

// Create a file in an open folder, never over one, or where a link says:
// without FILE_OPEN_REPARSE_POINT, what a dangling one leads to is made.
// 0 on failure.
static uz createin(Os *os, uz dir, Str16 name, i32 access, i32 share, i32 options)
{
    i32 status = 0;
    return ntopen(os, dir, name, access|SYNCHRONIZE, share, FILE_CREATE,
                  options|FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT|
                  FILE_OPEN_REPARSE_POINT, 0, &status);
}

// Give an open file another name, in the open folder dir or, null, the
// one it is in, over any file that has it, or else set the last error.
// open: over one that somebody has open too, and over an empty folder, as
// Windows can from 10 1709 on.
static b32 ntrename(Os *os, Arena scratch, uz h, uz dir, Str16 name, b32 open)
{
    iz        size = (iz)sizeof(NtRename) + 2*name.len;
    NtRename *r    = (NtRename *)alloc<u64>(&scratch, size/8+1);
    r->replace = open ? 3 : 1;
    r->root    = dir;
    r->len     = (u32)(2*name.len);
    copybytes(r->name, name.data, 2*name.len);
    NtIo io     = {};
    i32  status = os->ntset(h, &io, r, (u32)size,
                            open ? FileRenameInformationEx : FileRenameInformation);
    if (status < 0) {
        SetLastError(os->nterror(status));
    }
    return status >= 0;
}

// The attributes of what has a name in an open folder, a link's own, as
// GetFileAttributesW gives them.
static i32 attrin(Os *os, uz dir, Str16 name)
{
    FileInfo fi     = {};
    i32      status = 0;
    uz       h      = ntopen(os, dir, name, FILE_READ_ATTRIBUTES, FILE_SHARE_ALL,
                             FILE_OPEN, FILE_OPEN_REPARSE_POINT, 0, &status);
    b32      ok     = h && GetFileInformationByHandle(h, &fi);
    if (h) {
        CloseHandle(h);
    }
    return ok ? (i32)fi.attr : (i32)INVALID_FILE_ATTRIBUTES;
}

// Delete an open file or empty folder: its name goes at once, even with
// others having it open, where the system can (Windows 10 1709), as with
// DeleteFileW, else when the last one closes it. Or else set the last
// error.
static b32 ntdelete(Os *os, uz h)
{
    NtIo     io  = {};
    u32      how = 3;  // FILE_DISPOSITION_DELETE|FILE_DISPOSITION_POSIX_SEMANTICS
    u8       yes = 1;
    if (os->ntset(h, &io, &how, sizeof(how), FileDispositionInformationEx) >= 0) {
        return 1;
    }
    i32 status = os->ntset(h, &io, &yes, sizeof(yes), FileDispositionInformation);
    if (status < 0) {
        SetLastError(os->nterror(status));
    }
    return status >= 0;
}

static uz openread(Os *os, Arena scratch, Str path)
{
    Str16 p = widepath(&scratch, path);
    return openreal(os, scratch, p, GENERIC_READ|SYNCHRONIZE, FILE_SHARE_ALL,
                    FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
}

static i32 realerr(i32 err)
{
    return notfound(err) ? READ_NOTFOUND :
           err==ERROR_DIRECTORY_NOT_SUPPORTED ? READ_NOTFILE :
           READ_IO;
}

// Read all of a file just opened.
static Read readall(Arena *a, uz h, iz max)
{
    Read r    = {};
    i64  size = 0;
    if (GetFileType(h) != FILE_TYPE_DISK) {
        CloseHandle(h);
        r.err = READ_NOTFILE;
        return r;
    } else if (!GetFileSizeEx(h, &size)) {
        CloseHandle(h);
        r.err = READ_IO;
        return r;
    }
    r.size = size;
    if (size > max) {
        CloseHandle(h);
        r.err = READ_TOOBIG;
        return r;
    }

    Arena save = *a;
    Str   data = {allocbytes(a, (iz)size), 0};
    while (data.len < size) {
        i32 len = chunk((iz)size - data.len);
        if (!ReadFile(h, data.data+data.len, len, &len, 0)) {
            CloseHandle(h);
            *a = save;
            r.err = READ_IO;
            return r;
        } else if (!len) {
            break;  // shrank while reading
        }
        data.len += len;
    }
    CloseHandle(h);
    a->beg = (byte *)(data.data + data.len);
    r.data = data;
    r.size = data.len;
    return r;
}

static Read os_read(Os *, Arena *a, Str path, iz max)
{
    Read r = {};
    if (hasnul(path)) {
        r.err = READ_NOTFOUND;
        return r;
    }
    Arena tmp = *a;
    c16  *p   = widepath(&tmp, path).data;
    uz    h   = CreateFileW(
        p, GENERIC_READ, FILE_SHARE_ALL, 0, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, 0
    );
    if (h == INVALID_HANDLE_VALUE) {
        r.err = openerr(p, GetLastError());
        return r;
    }
    return readall(a, h, max);
}

static Read os_read(Os *os, Arena *a, Real path, iz max)
{
    Read r = {};
    if (path.byname) {
        return os_read(os, a, path.path, max);
    } else if (hasnul(path.path)) {
        r.err = READ_NOTFOUND;
        return r;
    }
    uz h = openread(os, *a, path.path);
    if (!h) {
        r.err = realerr(GetLastError());
        return r;
    }
    return readall(a, h, max);
}

// Windows refuses to put a file in the place of one that anybody has
// open, as another thread that reads it has for a moment, or a virus
// scanner. After a try that failed with err: whether to try again, having
// waited, for an eighth of a second in all, but not where a directory is,
// or what may not be written (attr).
static b32 replaceagain(i32 err, i32 attr, i32 *ms)
{
    b32 busy = (err==ERROR_ACCESS_DENIED || err==ERROR_SHARING_VIOLATION) &&
               (attr==INVALID_FILE_ATTRIBUTES ||
                !(attr & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_READONLY)));
    if (!busy || *ms>64) {
        return 0;
    }
    Sleep(*ms);
    *ms *= 2;
    return 1;
}

// Put the file tmp in dst's place.
static b32 replacewide(c16 *tmp, c16 *dst)
{
    for (i32 ms = 1;;) {
        if (MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
            return 1;
        }
        i32 err = GetLastError();
        if (!replaceagain(err, GetFileAttributesW(dst), &ms)) {
            return 0;
        }
    }
}

// The temporary sibling has a random name so that concurrent writers of
// the same path never share one, and it reaches the disk before the
// rename makes it visible.
static b32 os_write(Os *os, Arena scratch, Str path, Str data)
{
    if (hasnul(path)) {
        return 0;
    }
    Buf b(&scratch, path.len+32);
    print(&b, path);
    putbyte(&b, '.');
    printhex(&b, os_random(os), 16);
    print(&b, ".tmp");
    c16 *tmp = widepath(&scratch, finish(&b)).data;
    c16 *dst = widepath(&scratch, path).data;

    uz h = CreateFileW(
        tmp, GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0
    );
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    b32 ok = writeall(h, data) && FlushFileBuffers(h);
    ok &= !!CloseHandle(h);
    ok = ok && replacewide(tmp, dst);
    if (!ok) {
        DeleteFileW(tmp);
    }
    return ok;
}

// A random name beside a file's, for what is to take its place or gives
// it up.
static Str16 tmpname(Os *os, Arena *a, Str16 name)
{
    Buf b(a, 32);
    putbyte(&b, '.');
    printhex(&b, os_random(os), 16);
    print(&b, ".tmp");
    Str16 ext = towide(a, finish(&b));
    Str16 r   = {alloc<c16>(a, name.len+ext.len), name.len+ext.len};
    copybytes(r.data, name.data, name.len*(iz)sizeof(c16));
    copybytes(r.data+name.len, ext.data, ext.len*(iz)sizeof(c16));
    return r;
}

// The same in the folder, open, where the file's handle renames it.
static b32 os_write(Os *os, Arena scratch, Real path, Str data)
{
    if (path.byname) {
        return os_write(os, scratch, path.path, data);
    } else if (hasnul(path.path)) {
        return 0;
    }
    Str16 name = {};
    uz    dir  = openparent(os, &scratch, path.path, &name);
    if (!dir) {
        return 0;
    }
    Str16 tmp = tmpname(os, &scratch, name);

    uz  h  = createin(os, dir, tmp, GENERIC_WRITE|DELETE_, 0, FILE_WRITE_THROUGH);
    b32 ok = h && writeall(h, data) && FlushFileBuffers(h);
    for (i32 ms = 1; ok && !ntrename(os, scratch, h, 0, name, 0);) {
        i32 err = GetLastError();
        ok = replaceagain(err, attrin(os, dir, name), &ms);
    }
    CloseHandle(dir);
    if (!h) {
        return 0;
    }
    if (!ok) {
        ntdelete(os, h);
    }
    return CloseHandle(h) && ok;
}

static b32 os_writemode(Os *os, Arena scratch, Str path, Str data, i32)
{
    return os_write(os, scratch, path, data);
}

static i32 os_writenew(Os *, Arena scratch, Str path, Str data)
{
    if (hasnul(path)) {
        return -1;
    }
    c16 *p = widepath(&scratch, path).data;
    uz   h = CreateFileW(p, GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) {
        i32 err = GetLastError();
        return err==ERROR_FILE_EXISTS || err==ERROR_ALREADY_EXISTS ? 0 : -1;
    }
    b32 ok = writeall(h, data) && FlushFileBuffers(h);
    ok &= !!CloseHandle(h);
    if (!ok) {
        DeleteFileW(p);
    }
    return ok ? 1 : -1;
}

static i32 os_writenew(Os *os, Arena scratch, Real path, Str data)
{
    if (path.byname) {
        return os_writenew(os, scratch, path.path, data);
    } else if (hasnul(path.path)) {
        return -1;
    }
    Str16 name = {};
    uz    dir  = openparent(os, &scratch, path.path, &name);
    if (!dir) {
        return -1;
    }
    uz  h   = createin(os, dir, name, GENERIC_WRITE|DELETE_, 0, 0);
    i32 err = h ? 0 : GetLastError();
    CloseHandle(dir);
    if (!h) {
        return err==ERROR_FILE_EXISTS || err==ERROR_ALREADY_EXISTS ? 0 : -1;
    }
    b32 ok = writeall(h, data) && FlushFileBuffers(h);
    if (!ok) {
        ntdelete(os, h);
    }
    return CloseHandle(h) && ok ? 1 : -1;
}

static b32 os_mkdirs(Os *, Arena scratch, Str path)
{
    if (!path.len || hasnul(path)) {
        return 0;
    }
    Str16 p    = widepath(&scratch, path);
    c16  *s    = p.data;
    iz    root = rootlen(p);

    // Walk up to the nearest existing ancestor, usually the path itself...
    iz end = p.len;
    while (end > root) {
        c16 save = s[end];
        s[end] = 0;
        b32 exists = GetFileAttributesW(s) != INVALID_FILE_ATTRIBUTES;
        s[end] = save;
        if (exists) {
            break;
        }
        for (end--; end>root && s[end]!='\\' && s[end]!='/'; end--) {}
    }

    // ...then create the missing directories on the way back down.
    while (end < p.len) {
        iz next = end + 1;
        for (; next<p.len && s[next]!='\\' && s[next]!='/'; next++) {}
        c16 save = s[next];
        s[next] = 0;
        b32 ok = CreateDirectoryW(s, 0) ||
                 GetLastError()==ERROR_ALREADY_EXISTS;
        s[next] = save;
        if (!ok) {
            return 0;
        }
        end = next;
    }

    // Like mkdir -p, a non-directory in the way is an error, including a
    // link to a missing directory.
    return statwide(s).type == STAT_DIR;
}

// From the deepest folder on the path that is there, each one after it is
// made in the one before. One that came meanwhile is opened as itself, so
// that it is no link.
static b32 os_mkdirs(Os *os, Arena scratch, Real path)
{
    if (path.byname) {
        return os_mkdirs(os, scratch, path.path);
    } else if (!path.path.len || hasnul(path.path)) {
        return 0;
    }
    Str16 p    = widepath(&scratch, path.path);
    iz    root = rootlen(p);
    iz    end  = p.len;
    uz    dir  = 0;
    for (;;) {
        dir = openreal(os, scratch, {p.data, end}, FILE_READ_ATTRIBUTES, FILE_SHARE_ALL,
                       FILE_DIRECTORY_FILE);
        if (dir || end<=root || !notfound(GetLastError())) {
            break;
        }
        for (end--; end>root && p.data[end]!='\\'; end--) {}
    }
    while (dir && end<p.len) {
        iz beg = end + (p.data[end]=='\\');
        for (end = beg; end<p.len && p.data[end]!='\\'; end++) {}
        Str16 name   = {p.data+beg, end-beg};
        i32   how    = FILE_DIRECTORY_FILE|FILE_OPEN_REPARSE_POINT;  // as createin
        i32   status = 0;
        uz    next   = ntopen(os, dir, name, FILE_READ_ATTRIBUTES, FILE_SHARE_ALL,
                              FILE_CREATE, how, 0, &status);
        if (!next && GetLastError()==ERROR_ALREADY_EXISTS) {
            FileInfo fi = {};
            next = ntopen(os, dir, name, FILE_READ_ATTRIBUTES, FILE_SHARE_ALL, FILE_OPEN,
                          how, 0, &status);
            if (next && (!GetFileInformationByHandle(next, &fi) ||
                         fi.attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
                CloseHandle(next);
                next = 0;
            }
        }
        CloseHandle(dir);
        dir = next;
    }
    return dir && CloseHandle(dir);
}

static b32 os_mkprivate(Os *os, Arena scratch, Str path)
{
    return os_mkdirs(os, scratch, path);
}

static Dirent *os_list(Os *, Arena *a, Str path, i32 also, b32 *part)
{
    b32 unused;
    part  = part ? part : &unused;
    *part = 0;
    if (!path.len || hasnul(path)) {
        return 0;  // fail like opendir(""), not list \* (the drive root)
    }

    Arena tmp = *a;
    Str16 dir = widepath(&tmp, path);
    c16  *pat = alloc<c16>(&tmp, dir.len+3);
    iz    len = dir.len;
    copybytes(pat, dir.data, len*(iz)sizeof(c16));
    if (!len || (pat[len-1]!='\\' && pat[len-1]!='/')) {
        pat[len++] = '\\';
    }
    pat[len] = '*';

    FindData fd = {};  // not in the arena: entries are allocated there
    uz h = FindFirstFileExW(
        pat, FindExInfoBasic, &fd, FindExSearchNameMatch, 0,
        FIND_FIRST_EX_LARGE_FETCH
    );
    if (h==INVALID_HANDLE_VALUE && GetLastError()==ERROR_INVALID_PARAMETER) {
        // Before Windows 7: no basic info level or large fetch
        h = FindFirstFileExW(
            pat, FindExInfoStandard, &fd, FindExSearchNameMatch, 0, 0
        );
    }
    if (h == INVALID_HANDLE_VALUE) {
        i32 err = GetLastError();
        *part = !notfound(err) && err!=ERROR_DIRECTORY;
        return 0;
    }

    Dirent *head = 0;
    do {
        c16 *name = fd.name;
        if (name[0]=='.' && (!name[1] || (name[1]=='.' && !name[2]))) {
            continue;
        }
        if (fd.attr & FILE_ATTRIBUTE_DEVICE) {
            continue;
        }
        b32 link = fd.attr&FILE_ATTRIBUTE_REPARSE_POINT &&
                   fd.reparsetag&IO_REPARSE_TAG_NAME_SURROGATE;
        if (link && !(also&LIST_LINKS)) {
            continue;
        }
        iz namelen = 0;
        for (; namelen<countof(fd.name) && name[namelen]; namelen++) {}
        Dirent *d = alloc<Dirent>(a);
        d->name  = fromwide(a, name, namelen);
        d->size  = (i64)fd.sizehi<<32 | fd.sizelo;
        d->mtime = unixms(fd.mtime);
        d->isdir = !link && fd.attr&FILE_ATTRIBUTE_DIRECTORY;
        d->link  = link;
        d->next  = head;
        head = d;
    } while (FindNextFileW(h, &fd));
    *part = GetLastError() != ERROR_NO_MORE_FILES;
    FindClose(h);
    return head;
}

static Listing os_listall(Os *, Arena *a, Str path, b32 dirs, iz max,
                          void (*beat)(void *), void *ctx)
{
    Listing r = {};
    if (!path.len || hasnul(path)) {
        return r;
    }

    // Kept below the entries, not in scratch past them: each link's name
    // is written into it, which would run over the entries allocated so far
    Str16 dir = widepath(a, path);
    iz    len = dir.len;
    c16  *pat = alloc<c16>(a, len + 2 + 260);  // and for a name (FindData)
    copybytes(pat, dir.data, len*(iz)sizeof(c16));
    if (!len || (pat[len-1]!='\\' && pat[len-1]!='/')) {
        pat[len++] = '\\';
    }
    pat[len]   = '*';
    pat[len+1] = 0;

    FindData fd = {};
    uz h = FindFirstFileExW(
        pat, FindExInfoBasic, &fd, FindExSearchNameMatch, 0,
        FIND_FIRST_EX_LARGE_FETCH
    );
    if (h==INVALID_HANDLE_VALUE && GetLastError()==ERROR_INVALID_PARAMETER) {
        h = FindFirstFileExW(
            pat, FindExInfoStandard, &fd, FindExSearchNameMatch, 0, 0
        );
    }
    if (h == INVALID_HANDLE_VALUE) {
        return r;
    }
    r.ok = 1;
    do {
        if (beat) {
            beat(ctx);
        }
        c16 *name = fd.name;
        if (name[0]=='.' && (!name[1] || (name[1]=='.' && !name[2]))) {
            continue;
        }
        if (fd.attr & FILE_ATTRIBUTE_DEVICE) {
            continue;
        }
        iz namelen = 0;
        for (; namelen<countof(fd.name) && name[namelen]; namelen++) {}
        b32 isdir = !!(fd.attr & FILE_ATTRIBUTE_DIRECTORY);
        if (fd.attr&FILE_ATTRIBUTE_REPARSE_POINT &&
                fd.reparsetag&IO_REPARSE_TAG_NAME_SURROGATE) {
            // A symlink or junction: what it names, if anything
            copybytes(pat+len, name, (namelen+1)*(iz)sizeof(c16));
            i32 type = statwide(pat).type;
            if (type==STAT_MISSING || type==STAT_OTHER) {
                continue;
            }
            isdir = type == STAT_DIR;
        }
        if (dirs && !isdir) {
            continue;
        }
        if (r.len == max) {
            r.more = 1;
            break;
        }
        Dirent *d = alloc<Dirent>(a);
        d->name  = fromwide(a, name, namelen);
        d->size  = (i64)fd.sizehi<<32 | fd.sizelo;
        d->mtime = unixms(fd.mtime);
        d->isdir = isdir;
        d->next  = r.head;
        r.head = d;
        r.len++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return r;
}

static Stat os_stat(Os *, Arena scratch, Str path)
{
    if (hasnul(path)) {
        return {};
    }
    return statwide(widepath(&scratch, path).data);
}

// With only the right to read attributes, which listing its folder gives,
// even for a file nothing else can open.
static Stat os_stat(Os *os, Arena scratch, Real path)
{
    Stat r = {};
    if (path.byname) {
        return os_stat(os, scratch, path.path);
    } else if (hasnul(path.path)) {
        return r;
    }
    Str16 p = widepath(&scratch, path.path);
    uz    h = openreal(os, scratch, p, FILE_READ_ATTRIBUTES, FILE_SHARE_ALL, 0);
    if (!h && GetLastError()==ERROR_CANT_ACCESS_FILE) {
        // A reparse point nothing here can open, as an app's alias: itself
        h = openreal(os, scratch, p, FILE_READ_ATTRIBUTES, FILE_SHARE_ALL,
                     FILE_OPEN_REPARSE_POINT);
    }
    if (!h) {
        r.type = GetLastError()==ERROR_SHARING_VIOLATION ? STAT_FILE : STAT_MISSING;
        return r;
    }
    return stathandle(h);
}

enum : i32 {
    LINKS_NONE,    // left out
    LINKS_TARGET,  // listed as what they lead to
    LINKS_SELF,    // listed as links
};

static b32 islinkin(Os *os, Arena scratch, uz dir, Str16 name);

// List an open folder, and close it.
static Listing listopen(Os *os, Arena *a, uz h, i32 links, b32 dirs, iz max,
                        void (*beat)(void *), void *ctx)
{
    Listing r = {};
    r.ok = 1;
    for (b32 first = 1; !r.more; first = 0) {
        alignas(8) u8 buf[1<<13];  // not in the arena: entries are allocated there
        NtIo io = {};
        i32  s  = os->ntlist(h, 0, 0, 0, &io, buf, sizeof(buf),
                             FileFullDirectoryInformation, 0, 0, (u8)first);
        if (s<0 || !io.info) {
            break;
        }
        NtEntry *e = 0;
        for (u8 *at = buf; !e || e->next; at += e->next) {
            e = (NtEntry *)at;
            if (beat) {
                beat(ctx);
            }
            iz  len = e->len / 2;
            b32 dot = len==1 && e->name[0]=='.';
            dot |= len==2 && e->name[0]=='.' && e->name[1]=='.';
            if (dot || e->attr&FILE_ATTRIBUTE_DEVICE) {
                continue;
            }
            b32 isdir = !!(e->attr & FILE_ATTRIBUTE_DIRECTORY);
            b32 link  = e->attr&FILE_ATTRIBUTE_REPARSE_POINT &&
                        e->tag&IO_REPARSE_TAG_NAME_SURROGATE;
            if (link && links==LINKS_SELF) {
                link   = islinkin(os, *a, h, {e->name, len});
                isdir &= !link;
            } else if (link) {
                // A symlink or junction: what it names, if anything
                link = 0;
                i32 status = 0;
                uz  t      = !links ? 0 : ntopen(os, h, {e->name, len}, FILE_READ_ATTRIBUTES,
                                                 FILE_SHARE_ALL, FILE_OPEN, 0, 0, &status);
                i32 type   = t ? stathandle(t).type : STAT_MISSING;
                if (type!=STAT_FILE && type!=STAT_DIR) {
                    continue;
                }
                isdir = type == STAT_DIR;
            }
            if (dirs && !isdir) {
                continue;
            } else if (r.len == max) {
                r.more = 1;
                break;
            }
            Dirent *d = alloc<Dirent>(a);
            d->name  = fromwide(a, e->name, len);
            d->size  = (i64)e->sizehi<<32 | e->sizelo;
            d->mtime = unixms(e->mtime);
            d->isdir = isdir;
            d->link  = link;
            d->next  = r.head;
            r.head   = d;
            r.len++;
        }
    }
    CloseHandle(h);
    return r;
}

static Listing listreal(Os *os, Arena *a, Str path, i32 links, b32 dirs, iz max,
                        void (*beat)(void *), void *ctx)
{
    if (!path.len || hasnul(path)) {
        return {};
    }
    Arena tmp = *a;
    Str16 p   = widepath(&tmp, path);
    uz    h   = openreal(os, tmp, p, FILE_LIST_DIRECTORY|SYNCHRONIZE, FILE_SHARE_ALL,
                         FILE_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    return h ? listopen(os, a, h, links, dirs, max, beat, ctx) : Listing{};
}

static Dirent *os_list(Os *os, Arena *a, Real path)
{
    if (path.byname) {
        return os_list(os, a, path.path);
    }
    return listreal(os, a, path.path, LINKS_NONE, 0, (iz)((uz)-1 >> 1), 0, 0).head;
}

static Listing os_listall(Os *os, Arena *a, Real path, b32 dirs, iz max,
                          void (*beat)(void *), void *ctx)
{
    if (path.byname) {
        return os_listall(os, a, path.path, dirs, max, beat, ctx);
    }
    return listreal(os, a, path.path, LINKS_TARGET, dirs, max, beat, ctx);
}

static b32 os_rename(Os *, Arena scratch, Str from, Str to)
{
    if (hasnul(from) || hasnul(to)) {
        return 0;
    }
    c16 *src = widepath(&scratch, from).data;
    c16 *dst = widepath(&scratch, to).data;
    return MoveFileExW(src, dst, MOVEFILE_REPLACE_EXISTING);
}

// Also removes an empty directory, like remove(3).
static b32 os_remove(Os *, Arena scratch, Str path)
{
    if (hasnul(path)) {
        return 0;
    }
    c16 *p = widepath(&scratch, path).data;
    if (DeleteFileW(p)) {
        return 1;
    }
    i32 attr = GetFileAttributesW(p);
    return attr!=INVALID_FILE_ATTRIBUTES && attr&FILE_ATTRIBUTE_DIRECTORY &&
           RemoveDirectoryW(p);
}

static b32 os_remove(Os *os, Arena scratch, Real path)
{
    if (path.byname) {
        return os_remove(os, scratch, path.path);
    } else if (hasnul(path.path)) {
        return 0;
    }
    Str16 p = widepath(&scratch, path.path);
    uz    h = openreal(os, scratch, p, DELETE_|SYNCHRONIZE, FILE_SHARE_ALL,
                       FILE_OPEN_REPARSE_POINT|FILE_SYNCHRONOUS_IO_NONALERT);
    if (!h) {
        return 0;
    }
    b32 ok = ntdelete(os, h);
    return CloseHandle(h) && ok;
}

// Consoles display UTF-16 correctly regardless of code page.
static b32 writeconsole(uz h, Str s)
{
    c16 buf[512];
    i32 len = 0;
    for (iz i = 0; i < s.len;) {
        len += (i32)utf16encode(buf+len, utf8decode(s, &i));
        if (len>countof(buf)-2 || i==s.len) {
            i32 dummy;
            if (!WriteConsoleW(h, buf, len, &dummy, 0)) {
                return 0;
            }
            len = 0;
        }
    }
    return 1;
}

// Standard handles come from startup, since stopping a child (ctrlbreak)
// changes those of the process for a moment.
static b32 os_print(Os *os, i32 fd, Str s)
{
    uz h = os->std[fd];
    if (GetFileType(h) != FILE_TYPE_CHAR) {
        return writeall(h, s);
    }
    // A console, which this process leaves for a moment to stop a child,
    // and whose handle it then replaces
    EnterCriticalSection(&os->console);
    h = os->std[fd];
    i32 mode = 0;
    b32 ok   = GetConsoleMode(h, &mode) ? writeconsole(h, s) : writeall(h, s);
    LeaveCriticalSection(&os->console);
    return ok;
}


// Process environment
//
// Results are converted into space reserved at the front of the arena
// before the UTF-16 scratch behind it, then the unused tail is returned.

static Str os_getenv(Os *, Arena *a, Str name)
{
    if (hasnul(name)) {
        return {};
    }
    for (;;) {
        Arena tmp   = *a;
        c16  *wname = towide(&tmp, name).data;
        i32   cap   = GetEnvironmentVariableW(wname, 0, 0);  // with terminator
        if (!cap) {
            return {};
        }

        Arena o   = carve(a, 3*(iz)cap);
        byte *out = o.beg;
        tmp   = *a;
        wname = towide(&tmp, name).data;
        c16 *buf = alloc<c16>(&tmp, cap);
        SetLastError(0);
        i32 len = GetEnvironmentVariableW(wname, buf, cap);
        if (!len && GetLastError()) {
            a->beg = out;
            return {};  // removed meanwhile
        } else if (len < cap) {
            Str r = fromwide(&o, buf, len);  // non-null even when empty  // non-null even when empty
            a->beg = (byte *)(r.data + r.len);
            return r;
        }
        a->beg = out;  // grew meanwhile: retry
    }
}

// For `prospero --sandbox`, this executable: renamed aside by a deploy,
// the guard's version makes the one it finds refuse, never run a
// command unconfined.
static Str os_exepath(Os *, Arena *a);
static Str os_self(Os *os, Arena *a)
{
    return os_exepath(os, a);
}

static b32 os_canenter(Os *, Arena scratch, Str dir)
{
    if (!dir.len || hasnul(dir)) return 0;
    return statwide(widepath(&scratch, dir).data).type == STAT_DIR;
}

static Str os_exepath(Os *, Arena *a)
{
    for (i32 cap = 260; cap <= 1<<16; cap *= 4) {
        Arena o   = carve(a, 3*(iz)cap);
        byte *out = o.beg;
        Arena tmp = *a;
        c16  *buf = alloc<c16>(&tmp, cap);
        i32   len = GetModuleFileNameW(0, buf, cap);
        if (len>0 && len<cap) {
            Str r = fromwide(&o, buf, len);
            a->beg = (byte *)(r.data + r.len);
            return r;
        }
        a->beg = out;
        if (!len) {
            break;
        }
    }
    return {};
}


// Threads, locks, and events

struct ThreadStart {
    void (*fn)(void *);
    void  *arg;
};

// The i686 ABI only promises 4-byte stack alignment at entry.
__attribute((force_align_arg_pointer))
static u32 __stdcall threadentry(void *p)
{
    ThreadStart s = *(ThreadStart *)p;
    HeapFree(GetProcessHeap(), 0, p);
    s.fn(s.arg);
    return 0;
}

// The start record is the one heap allocation in this layer: it must
// outlive this call, and the new thread frees it.
static b32 os_thread(Os *, void (*fn)(void *), void *arg)
{
    uz           heap = GetProcessHeap();
    ThreadStart *s    = (ThreadStart *)HeapAlloc(heap, 0, sizeof(ThreadStart));
    if (!s) {
        return 0;
    }
    s->fn  = fn;
    s->arg = arg;
    uz h = CreateThread(
        0, THREAD_STACK, threadentry, s, STACK_SIZE_PARAM_IS_A_RESERVATION, 0
    );
    if (!h) {
        HeapFree(heap, 0, s);
        return 0;
    }
    CloseHandle(h);
    return 1;
}

static void os_lockinit(Lock *l)
{
    InitializeCriticalSectionAndSpinCount((CriticalSection *)l->opaque, 4000);
}

static void os_lock(Lock *l)
{
    EnterCriticalSection((CriticalSection *)l->opaque);
}

static void os_unlock(Lock *l)
{
    LeaveCriticalSection((CriticalSection *)l->opaque);
}

// An auto-reset event handle in h[0].
static b32 os_eventinit(Event *e)
{
    e->h[0] = (iz)CreateEventW(0, 0, 0, 0);
    e->h[1] = 0;
    return e->h[0] != 0;
}

static void os_signal(Event *e)
{
    SetEvent((uz)e->h[0]);
}

static b32 os_wait(Event *e, i32 ms)
{
    i32 r = WaitForSingleObject((uz)e->h[0], ms<0 ? INFINITE : ms);
    return r == WAIT_OBJECT_0;
}


// Append-only logs: handles are file handles
//
// Truncation needs write access (SetEndOfFile), which FILE_APPEND_DATA
// alone lacks, so logs open with GENERIC_WRITE and get their append
// semantics per write instead: an offset of 0xffffffff:ffffffff writes
// at the current end of file atomically, as FILE_APPEND_DATA would.

static iz os_logopen(Os *, Arena scratch, Str path)
{
    if (hasnul(path)) {
        return -1;
    }
    uz h = CreateFileW(
        widepath(&scratch, path).data, GENERIC_WRITE, FILE_SHARE_ALL, 0,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0
    );
    return (iz)h;  // INVALID_HANDLE_VALUE is -1
}

// Open the file at a Real, made there if it is missing. Null on failure.
static uz openmake(Os *os, Arena scratch, Str path, i32 access, i32 share)
{
    for (i32 n = 0; n < 2; n++) {  // again, where another made it first
        Arena t = scratch;
        Str16 p = widepath(&t, path);
        uz    h = openreal(os, t, p, access|SYNCHRONIZE, share,
                           FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
        if (h || !notfound(GetLastError())) {
            return h;
        }
        Str16 name = {};
        uz    dir  = openparent(os, &t, path, &name);
        if (!dir) {
            return 0;
        }
        h = createin(os, dir, name, access, share, 0);
        CloseHandle(dir);
        if (h) {
            return h;
        }
    }
    return 0;
}

static iz os_logopen(Os *os, Arena scratch, Real path)
{
    if (path.byname) {
        return os_logopen(os, scratch, path.path);
    }
    uz h = hasnul(path.path) ? 0
         : openmake(os, scratch, path.path, GENERIC_WRITE, FILE_SHARE_ALL);
    return h ? (iz)h : -1;
}

static b32 os_logwrite(Os *, iz log, Str record)
{
    for (iz off = 0; off < record.len;) {
        iz         max = (iz)1 << 30;
        i32        len = record.len-off<max ? (i32)(record.len-off) : (i32)max;
        Overlapped ov  = {};
        ov.offlo = 0xffffffff;
        ov.offhi = 0xffffffff;
        if (!WriteFile((uz)log, record.data+off, len, &len, &ov) || !len) {
            return 0;
        }
        off += len;
    }
    return 1;
}

static b32 os_logsync(Os *, iz log)
{
    return FlushFileBuffers((uz)log);
}

static b32 os_logtrunc(Os *, iz log, i64 len)
{
    return SetFilePointerEx((uz)log, len, 0, FILE_BEGIN) &&
           SetEndOfFile((uz)log);
}

static void os_logclose(Os *, iz log)
{
    CloseHandle((uz)log);
}

static b32 os_logprivate(Os *, iz)
{
    return 1;
}


// Open files, and links as themselves: handles are file handles

static i32 fileerr(i32 err)  // the FILE_* of an error
{
    if (notfound(err)) {
        return FILE_ENOTFOUND;
    }
    switch (err) {
    case ERROR_DIRECTORY:  // a file where its folder would be
        return FILE_ENOTFOUND;
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        return FILE_EEXIST;
    case ERROR_CANT_ACCESS_FILE:  // an app's alias, or a socket
    case ERROR_DIRECTORY_NOT_SUPPORTED:
        return FILE_ETYPE;
    case ERROR_ACCESS_DENIED:
    case ERROR_INVALID_PARAMETER:  // a folder moved into itself
    case ERROR_LOCK_VIOLATION:
    case ERROR_SHARING_VIOLATION:
    case ERROR_USER_MAPPED_FILE:
    case ERROR_WRITE_PROTECT:
        return FILE_EDENIED;
    case ERROR_DIR_NOT_EMPTY:
        return FILE_ENOTEMPTY;
    }
    return FILE_EIO;
}

// Something open as itself, with what it is.
struct Itself {
    uz       h;      // null with the last error
    FileInfo fi;
    b32      dir;    // a folder, no link to one
    b32      mount;  // which a volume is mounted in
    b32      link;   // a symlink, a junction, or another link
    Reparse  to;     // and what it holds, but for that other
};

// Close it, for its last error to be told still.
static void closeitself(Itself *t)
{
    if (t->h) {
        i32 err = GetLastError();
        CloseHandle(t->h);
        SetLastError(err);
        t->h = 0;
    }
}

// Open what has a name in an open folder. A volume mounted in a folder is
// a reparse point as a junction is, but a part of its files' real paths
// (openreal), and so a folder.
static Itself openitself(Os *os, Arena *a, uz dir, Str16 name, i32 access)
{
    Itself r      = {};
    i32    status = 0;
    r.h = ntopen(os, dir, name, access|FILE_READ_ATTRIBUTES|SYNCHRONIZE, FILE_SHARE_ALL,
                 FILE_OPEN, FILE_OPEN_REPARSE_POINT|FILE_SYNCHRONOUS_IO_NONALERT, 0, &status);
    if (!r.h || !GetFileInformationByHandle(r.h, &r.fi)) {
        closeitself(&r);
        return r;
    }
    if (r.fi.attr & FILE_ATTRIBUTE_REPARSE_POINT) {
        i32 got = 0;
        u8 *buf = (u8 *)alloc<u32>(a, MAXIMUM_REPARSE_DATA_BUFFER_SIZE/4);
        b32 ok  = DeviceIoControl(r.h, FSCTL_GET_REPARSE_POINT, 0, 0, buf,
                                  MAXIMUM_REPARSE_DATA_BUFFER_SIZE, &got, 0);
        r.to    = ok ? reparsedata(buf, got) : Reparse{{}, REPARSE_ODDLINK, 0};
        Str to  = fromwide(a, r.to.name.data, r.to.name.len);
        r.mount = startswith(to, "\\??\\Volume{") && endswith(to, "}\\");
        r.link  = r.to.kind!=REPARSE_NOTLINK && !r.mount;
    }
    r.dir = !r.link && r.fi.attr&FILE_ATTRIBUTE_DIRECTORY;
    return r;
}

static b32 islinkin(Os *os, Arena scratch, uz dir, Str16 name)
{
    Itself t = openitself(os, &scratch, dir, name, 0);
    closeitself(&t);
    return !t.fi.attr || t.link;  // one that won't open, still
}

// The folder that a path's last part, *name, is in, open: openparent, but
// for any Real. The name is empty for a root, which is then what is open.
static uz openin(Os *os, Arena *a, Real path, Str16 *name)
{
    if (hasnul(path.path)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return 0;
    } else if (!path.byname) {
        return openparent(os, a, path.path, name);
    }
    Str16 p    = widepath(a, path.path);
    iz    root = rootlen(p);
    iz    cut  = p.len;
    for (; cut>root && p.data[cut-1]!='\\'; cut--) {}
    *name = {p.data+cut, p.len-cut};
    c16 *dir = alloc<c16>(a, cut+1);
    copybytes(dir, p.data, cut*(iz)sizeof(c16));
    uz h = CreateFileW(dir, FILE_READ_ATTRIBUTES, FILE_SHARE_ALL, 0, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS, 0);
    return h==INVALID_HANDLE_VALUE ? 0 : h;
}

// Open what a path names. A root is a folder that nothing is done to.
static Itself openpath(Os *os, Arena *a, Real path, i32 access)
{
    Itself r    = {};
    Str16  name = {};
    uz     dir  = openin(os, a, path, &name);
    if (!dir) {
        return r;
    } else if (!name.len) {
        r.h     = dir;
        r.dir   = GetFileInformationByHandle(dir, &r.fi);
        r.mount = 1;
        return r;
    }
    r = openitself(os, a, dir, name, access);
    i32 err = GetLastError();
    CloseHandle(dir);
    SetLastError(err);
    return r;
}

// A file by its name, as CreateFileW opens it. Null with the last error.
static uz openbyname(Arena scratch, Str path, i32 access, i32 how)
{
    if (hasnul(path)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return 0;
    }
    c16 *p = widepath(&scratch, path).data;
    if (statwide(p).type == STAT_DIR) {
        SetLastError(how==CREATE_NEW ? ERROR_FILE_EXISTS : ERROR_DIRECTORY_NOT_SUPPORTED);
        return 0;
    }
    uz h = CreateFileW(p, access, FILE_SHARE_ALL, 0, how, FILE_ATTRIBUTE_NORMAL, 0);
    return h==INVALID_HANDLE_VALUE ? 0 : h;
}

// What is there is looked at as itself first, since a link would else be
// as a file that isn't there.
static FileOpen os_fileopen(Os *os, Arena scratch, Real path, i32 how)
{
    FileOpen r      = {-1, FILE_OK};
    b32      make   = how & OF_CREATE;
    b32      fresh  = make && how&OF_NEW;
    b32      writes = how & OF_WRITE;
    b32      reads  = how&OF_READ || !writes;
    i32      access = (writes ? GENERIC_WRITE : 0) | (reads ? GENERIC_READ : 0);
    uz       h      = 0;
    if (path.byname) {
        h = openbyname(scratch, path.path, access, fresh ? CREATE_NEW :
                                                   make  ? OPEN_ALWAYS :
                                                           OPEN_EXISTING);
    } else if (hasnul(path.path)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
    } else {
        Arena  t   = scratch;
        Itself was = openpath(os, &t, path, 0);
        b32    is  = !!was.h;
        closeitself(&was);
        if (is && (fresh || was.dir || was.link)) {
            r.err = fresh ? FILE_EEXIST : FILE_ETYPE;
            return r;
        }
        Str16 name = {};
        uz    dir  = fresh ? openin(os, &t, path, &name) : 0;
        if (dir) {
            h = createin(os, dir, name, access, FILE_SHARE_ALL, 0);
            i32 err = GetLastError();
            CloseHandle(dir);
            SetLastError(err);
        } else if (make && !fresh) {
            h = openmake(os, t, path.path, access, FILE_SHARE_ALL);
        } else if (!fresh) {
            Str16 p = widepath(&t, path.path);
            h = openreal(os, t, p, access|SYNCHRONIZE, FILE_SHARE_ALL,
                         FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
        }
    }
    if (!h) {
        r.err = fileerr(GetLastError());
        r.err = r.err==FILE_EEXIST && !fresh ? (i32)FILE_ETYPE : r.err;  // a link just come
    } else if (GetFileType(h) != FILE_TYPE_DISK) {
        CloseHandle(h);
        r.err = FILE_ETYPE;
    } else if (writes && how&OF_TRUNC && !SetEndOfFile(h)) {  // where it starts, at 0
        r.err = fileerr(GetLastError());
        CloseHandle(h);
    } else {
        r.fd = (iz)h;
    }
    return r;
}

static iz os_fileread(Os *, iz fd, i64 off, u8 *buf, iz len)
{
    if (off<0 || len<0) {
        return -1;
    }
    i64 most = (i64)((u64)-1 >> 1) - off;  // the system takes no end past that
    len = len<most ? len : (iz)most;
    iz got = 0;
    while (got < len) {
        i32        n  = chunk(len - got);
        Overlapped ov = {};
        ov.offlo = (u32)(off + got);
        ov.offhi = (u32)((off + got)>>32);
        if (!ReadFile((uz)fd, buf+got, n, &n, &ov)) {
            if (GetLastError() == ERROR_HANDLE_EOF) {
                break;
            }
            return -1;
        } else if (!n) {
            break;
        }
        got += n;
    }
    return got;
}

static b32 os_filewrite(Os *os, iz fd, i64 off, Str s)
{
    if (off < 0) {
        return off==-1 && os_logwrite(os, fd, s);
    }
    for (iz i = 0; i < s.len;) {
        i32        n  = chunk(s.len - i);
        u64        at = (u64)off + (u64)i;
        Overlapped ov = {};
        ov.offlo = (u32)at;
        ov.offhi = (u32)(at >> 32);
        if (at>>63 || !WriteFile((uz)fd, s.data+i, n, &n, &ov) || !n) {
            return 0;
        }
        i += n;
    }
    return 1;
}

static Stat os_filestat(Os *, iz fd)
{
    FileInfo fi = {};
    return GetFileInformationByHandle((uz)fd, &fi) ? statopen((uz)fd) : Stat{};
}

static b32 os_filesize(Os *, iz fd, i64 len)
{
    return len>=0 && SetFilePointerEx((uz)fd, len, 0, FILE_BEGIN) && SetEndOfFile((uz)fd);
}

// One open only to read may not be flushed, and has nothing to flush.
static b32 os_filesync(Os *, iz fd)
{
    return FlushFileBuffers((uz)fd) || GetLastError()==ERROR_ACCESS_DENIED;
}

static void os_fileclose(Os *, iz fd)
{
    CloseHandle((uz)fd);
}

static Stat os_lstat(Os *os, Arena scratch, Real path)
{
    Stat   r = {};
    Itself t = openpath(os, &scratch, path, 0);
    if (!t.h) {
        r.type = GetLastError()==ERROR_SHARING_VIOLATION ? STAT_FILE : STAT_MISSING;
        return r;  // as os_stat
    }
    r = statopen(t.h);
    if (t.link) {
        r.type = STAT_LINK;
        r.size = 0;
    }
    closeitself(&t);
    return r;
}

// The substitute name, as it can be opened: "C:\x", or "\\h\s\x".
static Str os_readlink(Os *os, Arena *a, Real path)
{
    iz     cap = MAXIMUM_REPARSE_DATA_BUFFER_SIZE/2*3;  // as UTF-8
    u8    *out = allocbytes(a, cap);
    Arena  tmp = *a;
    Itself t   = openpath(os, &tmp, path, 0);
    a->beg = (byte *)out;
    closeitself(&t);
    if (!t.link || t.to.kind!=REPARSE_LINK) {
        return {};
    }
    Str to = fromwide(&tmp, t.to.name.data, t.to.name.len);
    if (startswith(to, "\\??\\UNC\\")) {
        to = cuthead(to, 6);
        to[0] = '\\';
    } else if (startswith(to, "\\??\\")) {
        to = cuthead(to, 4);
    }
    copybytes(out, to.data, to.len);
    a->beg += to.len;
    return {out, to.len};
}

static i32 os_unlink(Os *os, Arena scratch, Real path)
{
    Itself t = openpath(os, &scratch, path, DELETE_);
    i32    r = !t.h                ? fileerr(GetLastError()) :
               t.dir               ? FILE_ETYPE :
               !ntdelete(os, t.h)  ? fileerr(GetLastError()) :
                                     FILE_OK;
    closeitself(&t);
    return r;
}

static i32 os_rmdir(Os *os, Arena scratch, Real path)
{
    Itself t = openpath(os, &scratch, path, DELETE_);
    i32    r = !t.h                ? fileerr(GetLastError()) :
               !t.dir              ? FILE_ETYPE :
               t.mount             ? FILE_EDENIED :
               !ntdelete(os, t.h)  ? fileerr(GetLastError()) :
                                     FILE_OK;
    closeitself(&t);
    return r;
}

// Give an open file the name of another, where the system won't by itself
// (ntrename): the other gives it up first, for one that nobody has, and
// takes it back if that fails. A folder has to be empty, which marking it
// deleted tells.
static i32 renameover(Os *os, Arena scratch, uz h, uz dir, Str16 name)
{
    Str16  aside = tmpname(os, &scratch, name);
    Itself t     = openitself(os, &scratch, dir, name, DELETE_);
    if (!t.h) {
        return fileerr(GetLastError());
    }
    i32 r = FILE_OK;
    if (t.dir) {
        NtIo io     = {};
        u8   yes    = 1;
        u8   no     = 0;
        i32  status = os->ntset(t.h, &io, &yes, sizeof(yes), FileDispositionInformation);
        r = status<0 ? fileerr(os->nterror(status)) : (i32)FILE_OK;
        os->ntset(t.h, &io, &no, sizeof(no), FileDispositionInformation);
    }
    if (!r && !ntrename(os, scratch, t.h, 0, aside, 0)) {
        r = fileerr(GetLastError());
    } else if (!r && !ntrename(os, scratch, h, dir, name, 0)) {
        r = fileerr(GetLastError());
        ntrename(os, scratch, t.h, 0, name, 0);
    } else if (!r) {
        ntdelete(os, t.h);
    }
    closeitself(&t);
    return r;
}

static i32 renamein(Os *os, Arena scratch, Itself *src, uz dir, Str16 name)
{
    Itself dst  = openitself(os, &scratch, dir, name, 0);
    b32    is   = !!dst.h;
    b32    same = is && dst.fi.volume==src->fi.volume && dst.fi.indexhi==src->fi.indexhi &&
                  dst.fi.indexlo==src->fi.indexlo;  // also in another case, or a hard link
    closeitself(&dst);
    if (src->mount || dst.mount) {
        return FILE_EDENIED;
    } else if (is && !same && src->dir!=dst.dir) {
        return FILE_ETYPE;
    } else if (!os->oldreal && ntrename(os, scratch, src->h, dir, name, 1)) {
        return FILE_OK;
    }
    for (i32 ms = 1;;) {
        if (ntrename(os, scratch, src->h, dir, name, 0)) {
            return FILE_OK;
        }
        i32 err = GetLastError();
        if (is && !same && (err==ERROR_ACCESS_DENIED || err==ERROR_ALREADY_EXISTS)) {
            return renameover(os, scratch, src->h, dir, name);
        } else if (!replaceagain(err, attrin(os, dir, name), &ms)) {
            return fileerr(err);
        }
    }
}

static i32 os_rename(Os *os, Arena scratch, Real from, Real to)
{
    Itself src = openpath(os, &scratch, from, DELETE_);
    if (!src.h) {
        return fileerr(GetLastError());
    }
    Str16 name = {};
    uz    dir  = openin(os, &scratch, to, &name);
    i32   r    = !dir      ? fileerr(GetLastError()) :
                 !name.len ? FILE_EDENIED :
                             renamein(os, scratch, &src, dir, name);
    if (dir) {
        CloseHandle(dir);
    }
    closeitself(&src);
    return r;
}

static Listing os_listlinks(Os *os, Arena *a, Real path, iz max, void (*beat)(void *),
                            void *ctx)
{
    if (!path.byname) {
        return listreal(os, a, path.path, LINKS_SELF, 0, max, beat, ctx);
    } else if (!path.path.len || hasnul(path.path)) {
        return {};
    }
    Arena tmp = *a;
    uz    h   = CreateFileW(widepath(&tmp, path.path).data, FILE_LIST_DIRECTORY|SYNCHRONIZE,
                            FILE_SHARE_ALL, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);
    return h!=INVALID_HANDLE_VALUE ? listopen(os, a, h, LINKS_SELF, 0, max, beat, ctx)
                                   : Listing{};
}


// More files and the environment

static Read readpart(Arena *a, uz h, i64 off, iz max)
{
    Read r    = {};
    i64  size = 0;
    if (GetFileType(h)!=FILE_TYPE_DISK || !GetFileSizeEx(h, &size)) {
        CloseHandle(h);
        r.err = READ_NOTFILE;
        return r;
    }
    r.size = size;
    i64 avail = size>off ? size-off : 0;
    iz  want  = avail<max ? (iz)avail : max;
    if (want && !SetFilePointerEx(h, off, 0, FILE_BEGIN)) {
        CloseHandle(h);
        r.err = READ_IO;
        return r;
    }

    Str data = {allocbytes(a, want), 0};
    while (data.len < want) {
        i32 len = chunk(want - data.len);
        if (!ReadFile(h, data.data+data.len, len, &len, 0)) {
            CloseHandle(h);
            r.err = READ_IO;
            return r;
        } else if (!len) {
            break;
        }
        data.len += len;
    }
    CloseHandle(h);
    a->beg = (byte *)(data.data + data.len);
    r.data = data;
    return r;
}

static Read os_readat(Os *, Arena *a, Str path, i64 off, iz max)
{
    Read r = {};
    if (hasnul(path) || off<0 || max<0) {
        r.err = READ_NOTFOUND;
        return r;
    }
    Arena tmp = *a;
    c16  *p   = widepath(&tmp, path).data;
    uz    h   = CreateFileW(
        p, GENERIC_READ, FILE_SHARE_ALL, 0, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, 0
    );
    if (h == INVALID_HANDLE_VALUE) {
        r.err = openerr(p, GetLastError());
        return r;
    }
    return readpart(a, h, off, max);
}

static Read os_readat(Os *os, Arena *a, Real path, i64 off, iz max)
{
    Read r = {};
    if (path.byname) {
        return os_readat(os, a, path.path, off, max);
    } else if (hasnul(path.path) || off<0 || max<0) {
        r.err = READ_NOTFOUND;
        return r;
    }
    uz h = openread(os, *a, path.path);
    if (!h) {
        r.err = realerr(GetLastError());
        return r;
    }
    return readpart(a, h, off, max);
}

static Slice<Str> os_launchenv(Os *os, Arena *a)
{
    return os_environ(os, a);
}

static Slice<Str> os_environ(Os *, Arena *a)
{
    Slice<Str> r   = {};
    c16       *env = GetEnvironmentStringsW();
    if (!env) {
        return r;
    }
    for (c16 *p = env; *p;) {
        iz len = 0;
        for (; p[len]; len++) {}
        r = push(a, r, fromwide(a, p, len));
        p += len + 1;
    }
    FreeEnvironmentStringsW(env);
    return r;
}

static iz os_stdin(Os *os, u8 *buf, iz len)
{
    __atomic_store_n(&os->stdinread, 1, __ATOMIC_RELAXED);
    i32 n = 0;
    if (!ReadFile(os->std[0], buf, chunk(len), &n, 0)) {
        return GetLastError()==ERROR_BROKEN_PIPE ? 0 : -1;
    }
    return n;
}

// Links and junctions are resolved by opening the path, which follows
// them, then asking the handle for its name (Vista and later). Where
// that cannot be done (XP), the path is made absolute, as by
// GetFullPathNameW, with its short (8.3) names spelled out. Results drop
// the \\?\ prefix: "C:\x", "\\h\s\x".
static Str os_hostids(Os *, Arena *) { return {}; }

// Whether this user has a distribution of WSL of that name. Without one,
// a path in its share is looked for on the network, as any other host's.
static b32 wslhas(Arena scratch, Str16 name)
{
    enum { KEY_READ_ = 0x20019, REG_SZ_ = 1, WSL_NAME = 256 };
    uz  user = (uz)(iz)(i32)0x80000001;  // HKEY_CURRENT_USER
    uz  all  = 0;
    b32 r    = 0;
    Str want = fromwide(&scratch, name.data, name.len);
    if (RegOpenKeyExW(user, (c16 *)u"Software\\Microsoft\\Windows\\CurrentVersion\\Lxss", 0,
                      KEY_READ_, &all)) {
        return 0;
    }
    for (i32 i = 0; !r; i++) {
        Arena tmp = scratch;
        c16  *key = alloc<c16>(&tmp, WSL_NAME);
        c16  *val = alloc<c16>(&tmp, WSL_NAME);
        i32   len = WSL_NAME;
        i32   cap = (WSL_NAME-1) * (i32)sizeof(c16);
        i32   typ = 0;
        uz    one = 0;
        if (RegEnumKeyExW(all, i, key, &len, 0, 0, 0, 0)) {
            break;  // no more
        } else if (RegOpenKeyExW(all, key, 0, KEY_READ_, &one)) {
            continue;
        }
        if (!RegQueryValueExW(one, (c16 *)u"DistributionName", 0, &typ, val, &cap) && typ==REG_SZ_) {
            iz n = 0;
            for (; val[n]; n++) {}
            r = equalfold(fromwide(&tmp, val, n), want);
        }
        RegCloseKey(one);
    }
    RegCloseKey(all);
    return r;
}

// Walk the path a component at a time, opening each as itself, never
// what it links to, and through each symlink or junction to its target,
// as the system would, at most LINKFAR_HOPS of them.
static b32 os_linkfar(Os *, Arena scratch, Str path)
{
    enum { LINKFAR_HOPS = 32 };
    if (hasnul(path)) {
        return 0;  // names nothing
    }
    Str16 p    = widepath(&scratch, path);
    i32   hops = 0;
    u8   *buf  = (u8 *)alloc<u32>(&scratch, MAXIMUM_REPARSE_DATA_BUFFER_SIZE/4);
    for (b32 again = 1; again;) {
        again = 0;
        if (!diskpath(p)) {
            Str16 distro = wsldistro(p);
            if (!distro.len || !wslhas(scratch, distro)) {
                return 1;  // \\?\UNC\, \\.\: off the disks
            }
        }
        for (iz i = rootlen(p); i < p.len;) {
            iz end = i;
            for (; end<p.len && p.data[end]!='\\'; end++) {}
            Arena tmp = scratch;
            c16  *pre = alloc<c16>(&tmp, end+1);
            copybytes(pre, p.data, end*(iz)sizeof(c16));
            uz h = CreateFileW(
                pre, 0, FILE_SHARE_ALL, 0, OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT, 0
            );
            if (h == INVALID_HANDLE_VALUE) {
                return 0;  // missing or shut: nothing opens past it
            }
            FileInfo fi = {};
            b32      ok = GetFileInformationByHandle(h, &fi);
            if (!ok || !(fi.attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
                CloseHandle(h);
                i = end + 1;
                continue;
            }
            i32 got = 0;
            ok = DeviceIoControl(
                h, FSCTL_GET_REPARSE_POINT, 0, 0,
                buf, MAXIMUM_REPARSE_DATA_BUFFER_SIZE, &got, 0
            );
            CloseHandle(h);
            Reparse t = ok ? reparsedata(buf, got) : Reparse{{}, REPARSE_ODDLINK, 0};
            if (t.kind == REPARSE_NOTLINK) {
                i = end + 1;
                continue;
            } else if (t.kind!=REPARSE_LINK || ++hops>LINKFAR_HOPS) {
                return 1;
            }
            p = linkpath(&scratch, {p.data, end}, t, {p.data+end, p.len-end});
            if (!p.data) {
                return 1;
            }
            again = 1;
            break;
        }
    }
    return 0;
}

// Each part opened as itself (FILE_FLAG_OPEN_REPARSE_POINT): a reparse
// point that is a link, or one that can't be told, is a link; others
// (dedup, cloud placeholders) are not.
static b32 os_haslink(Os *, Arena scratch, Str path, iz from)
{
    if (hasnul(path) || from<0) {
        return 0;
    }
    u8 *buf = (u8 *)alloc<u32>(&scratch, MAXIMUM_REPARSE_DATA_BUFFER_SIZE/4);
    for (iz end = from; end <= path.len; end++) {
        b32 sep = end<path.len && (path[end]=='/' || path[end]=='\\');
        if ((end<path.len && !sep) || end==from ||
                path[end-1]=='/' || path[end-1]=='\\') {
            continue;
        }
        Arena tmp = scratch;
        Str16 p   = widepath(&tmp, takehead(path, end));
        if (!diskpath(p)) {
            return 1;  // \\?\UNC\, \\.\: off the disks
        }
        uz h = CreateFileW(
            p.data, 0, FILE_SHARE_ALL, 0, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT, 0
        );
        if (h == INVALID_HANDLE_VALUE) {
            return 0;  // missing or shut: nothing opens past it
        }
        FileInfo fi = {};
        b32      ok = GetFileInformationByHandle(h, &fi);
        if (!ok || !(fi.attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
            CloseHandle(h);
            continue;
        }
        i32 got = 0;
        ok = DeviceIoControl(
            h, FSCTL_GET_REPARSE_POINT, 0, 0,
            buf, MAXIMUM_REPARSE_DATA_BUFFER_SIZE, &got, 0
        );
        CloseHandle(h);
        Reparse t = ok ? reparsedata(buf, got) : Reparse{{}, REPARSE_ODDLINK, 0};
        if (t.kind != REPARSE_NOTLINK) {
            return 1;
        }
    }
    return 0;
}

static Str os_readlink(Os *, Arena *, Str)
{
    return {};
}

static Str os_realpath(Os *os, Arena *a, Str path)
{
    if (hasnul(path)) {
        return {};
    }
    Arena tmp = *a;
    c16  *rel = towide(&tmp, path).data;
    i32   cap = GetFullPathNameW(rel, 0, 0, 0);
    if (cap <= 0) {
        return {};
    }
    c16 *buf  = alloc<c16>(&tmp, cap);
    i32  len  = GetFullPathNameW(rel, cap, buf, 0);
    c16 *full = widepath(&tmp, path).data;
    if (!len || len>=cap || GetFileAttributesW(full)==INVALID_FILE_ATTRIBUTES) {
        return {};
    }

    b32 final = 0;
    uz  h     = CreateFileW(
        full, 0, FILE_SHARE_ALL, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0
    );
    if (h == INVALID_HANDLE_VALUE) {
        if (notfound(GetLastError())) {
            return {};  // a link to something missing
        }
    } else if (os->finalpath) {
        u32  need = os->finalpath(h, 0, 0, 0);  // with terminator
        c16 *fin  = need ? alloc<c16>(&tmp, need) : 0;
        u32  got  = fin ? os->finalpath(h, fin, need, 0) : 0;
        if (got && got<need) {
            final = 1;
            buf   = fin;
            len   = (i32)got;
            if (len>=8 && buf[2]=='?' && (buf[4]|0x20)=='u' &&
                    (buf[5]|0x20)=='n' && (buf[6]|0x20)=='c' && buf[7]=='\\') {
                buf += 6;  // \\?\UNC\h\s as \\h\s
                len -= 6;
                buf[0] = '\\';
            } else if (len>=4 && buf[2]=='?') {
                buf += 4;  // \\?\C:\x as C:\x
                len -= 4;
            }
        }
    }
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
    }
    if (!final) {
        i32  need = GetLongPathNameW(buf, 0, 0);  // with terminator
        c16 *lng  = need>0 ? alloc<c16>(&tmp, need) : 0;
        i32  got  = lng ? GetLongPathNameW(buf, lng, need) : 0;
        if (got>0 && got<need) {
            buf = lng;
            len = got;
        }
    }
    for (; len>3 && (buf[len-1]=='\\' || buf[len-1]=='/'); len--) {}

    // Converted behind the scratch, then moved down to the front
    Str r = fromwide(&tmp, buf, len);
    u8 *out = allocbytes(a, r.len);
    __builtin_memmove(out, r.data, (uz)r.len);
    return {out, r.len};
}

// Session locks: the file held open with no sharing, which the system
// closes when the process ends. A test opens it for reading with full
// sharing, so a lock that fails where such an open succeeds met only a
// test, and tries again.
static iz os_lockfile(Os *os, Arena scratch, Real path)
{
    if (hasnul(path.path)) {
        return -1;
    }
    c16 *p = widepath(&scratch, path.path).data;
    for (i32 n = 0; n < 200; n++) {
        uz h = !path.byname ? openmake(os, scratch, path.path, GENERIC_READ|GENERIC_WRITE, 0)
             : CreateFileW(p, GENERIC_READ|GENERIC_WRITE, 0, 0, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, 0);
        if (h && h!=INVALID_HANDLE_VALUE) {
            return (iz)h;
        } else if (GetLastError() != ERROR_SHARING_VIOLATION) {
            return -1;
        }
        uz t = !path.byname ? openread(os, scratch, path.path)
             : CreateFileW(p, GENERIC_READ, FILE_SHARE_ALL, 0, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, 0);
        if (!t || t==INVALID_HANDLE_VALUE) {
            return -1;  // held for real
        }
        CloseHandle(t);
        Sleep(1);
    }
    return -1;
}

static iz os_lockfile(Os *os, Arena scratch, Str path)
{
    return os_lockfile(os, scratch, Real{path, 1});
}

static void os_unlockfile(Os *, iz lock)
{
    CloseHandle((uz)lock);
}

static b32 os_lockheld(Os *, Arena scratch, Str path)
{
    if (hasnul(path)) {
        return 0;
    }
    uz h = CreateFileW(
        widepath(&scratch, path).data, GENERIC_READ, FILE_SHARE_ALL, 0,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0
    );
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return 0;
    }
    return GetLastError() == ERROR_SHARING_VIOLATION;
}

static Str os_lasterr(Os *, Arena *a)
{
    i32 err = GetLastError();
    if (err == ERROR_NOTLS12) {
        return "this system's WinHTTP has no TLS 1.2 (Windows XP), which "
               "https endpoints need: use a plain http:// endpoint, such as "
               "a server on the LAN";
    } else if (err == ERROR_PIPEOWNER) {
        return "another user owns the pipe where this user's host would be, "
               "so it may be posing as the host: nothing goes to it";
    } else if (err == ERROR_PIPETAKEN) {
        return "another process has the pipe where this host would listen: "
               "if no host of this user's runs, it may be posing as one";
    } else if (err == ERROR_PORTELSEWHERE) {
        return "a program has the port at another address of this computer, and "
               "on Windows the two can't both have it: give one another number";
    }
    c16 buf[512];
    i32 flags = FORMAT_MESSAGE_FROM_SYSTEM|FORMAT_MESSAGE_IGNORE_INSERTS;
    uz  mod   = 0;
    if (err>=12000 && err<12200) {
        mod    = GetModuleHandleW((c16 *)u"winhttp.dll");
        flags |= mod ? FORMAT_MESSAGE_FROM_HMODULE : 0;
    }
    i32 len = FormatMessageW(flags, mod, err, 0, buf, countof(buf), 0);
    for (; len>0 && (buf[len-1]=='\r' || buf[len-1]=='\n' || buf[len-1]=='.'); len--) {}
    if (len <= 0) {
        Buf b(a, 32);
        print(&b, "error ");
        print(&b, (i64)err);
        return finish(&b);
    }
    return fromwide(a, buf, len);
}


// Processes
//
// Each spawn gets a job set to kill every process in it when its last
// handle closes, and to die on an unhandled exception rather than show
// a dialog. The child starts suspended, joins the job, then resumes, so
// it cannot start anything outside it first. Its standard handles (NUL
// for input, one pipe for output and errors) are inheritable only
// inside the spawn lock, so no other spawn picks them up.
//
// Each Proc has a reader thread, pumping output into the file, and a
// waiter thread on the process handle. Both hold references, as does
// the engine until os_procfree. The job closes with the last one,
// killing whatever is left. A child from os_spawnio has a pipe for its
// standard input and a writer thread feeding it from a queue, with a
// reference of its own; its reader passes output on as records instead
// of into a file, and its errors go into the file directly.
//
// Before Windows 8 jobs do not nest: a process in a job, such as one an
// SSH server started, cannot put its children in jobs of their own
// (jobcheck). Where its job lets children leave, each tool leaves it for
// its own. That beats relaunching the harness outside the job (as
// escapejob in skeeto/sshd, https://github.com/skeeto/sshd, does): the
// harness stays in the job it started in, so it still ends with that
// session, and its tools with it. Where the job keeps its children,
// tools run without jobs, with a warning: a hard kill ends only the
// tool's own process, and nothing ends it with ours.

enum : iz {
    PROC_TAILMAX  = 1<<12,
    PROC_TAILUS   = 50000,         // a tail at most this often
    PROC_BUFLEN   = 1<<16,
    PROC_QUEUEMAX = (iz)64 << 20,  // bytes waiting for a child's input
};

struct ProcChunk {  // queued input, its bytes following
    ProcChunk *next;
    iz         len;
};

struct Proc {
    i32        refs;      // atomic
    uz         job;
    i32        pid;       // the root, leader of its console process group
    uz         process;   // owned by the waiter until the end
    uz         pipe;      // output read end, owned by the reader
    uz         file;      // the output file, owned by the reader
    Mailbox   *mbox;
    u64        id;
    i64        maxbytes;
    i64        total;     // reader only
    iz         tailpos;   // reader only
    // os_spawnio
    b32        io;
    Lock       lock;
    uz         input;     // input pipe write end, owned by the writer, or
                          // held (Spawn.holdin) until the Proc is freed
    Event      wake;      // for the writer
    ProcChunk *head;      // under lock: the input queue
    ProcChunk *last;      // under lock
    iz         queued;    // under lock: bytes in the queue
    b32        closing;   // under lock: close the input after the queue
    b32        broken;    // under lock: the input is closed
    // os_ptyspawn: the pseudoconsole, the reader's ring
    b32        pty;
    uz         hpc;       // under lock until pcdone, then the closer's
    b32        pcdone;    // under lock: hpc closed, or being closed
    Event      stop;      // wakes the reader: room, hang-up
    b32        hangup;    // under lock: closed, output now discarded
    b32        exited;    // under lock
    b32        full;      // under lock: the reader waits for room
    b32        told;      // under lock: PROC_READY sent, not re-armed
    i64        born;      // the root's creation, in 100 ns units
    u32        lastread;  // under lock: GetTickCount at the last output
    u8        *ring;
    iz         ringcap;
    i64        rpos;      // under lock
    i64        wpos;      // under lock
    u8         tail[PROC_TAILMAX];
    u8         msg[8+PROC_TAILMAX];
    u8         buf[PROC_BUFLEN];
    uz         stopev;    // Spawn.stopevent: what a soft stop sets
};

// How tools get jobs, decided once at startup: Windows 8 and later nest
// them; before, a process in a job needs its children to leave it.
static void jobcheck(Os *os)
{
    u32 ver   = GetVersion();
    u32 major = ver & 0xff;
    u32 minor = ver>>8 & 0xff;
    b32 injob = 0;
    if (major>6 || (major==6 && minor>=2)) {
        return;
    } else if (!IsProcessInJob(GetCurrentProcess(), 0, &injob) || !injob) {
        return;
    }
    JobLimits lim = {};  // a null handle asks about our own job
    if (QueryInformationJobObject(0, JobObjectExtendedLimitInformation,
                                  &lim, sizeof(lim), 0)) {
        if (lim.flags & JOB_SILENT_BREAKAWAY_OK) {
            return;  // children are outside it already
        } else if (lim.flags & JOB_BREAKAWAY_OK) {
            os->breakaway = CREATE_BREAKAWAY_FROM_JOB;
            return;
        }
    }
    os->jobless = 1;
}

// Said once, at the first tool run without a job.
static void joblesswarn(Os *os)
{
    if (!__atomic_exchange_n(&os->warned, 1, __ATOMIC_RELAXED)) {
        os_print(os, 2, "prospero: warning: this process is in a job that "
                        "keeps its children, and before Windows 8 jobs do "
                        "not nest, so tools run without jobs: a tool's own "
                        "children may outlive it\n");
    }
}

// Kill the whole tree, or without a job only the process itself.
static void killproc(uz job, uz process)
{
    if (job) {
        TerminateJobObject(job, 1);
    } else {
        TerminateProcess(process, 1);
    }
}

static void procrelease(Proc *p)
{
    if (!__atomic_sub_fetch(&p->refs, 1, __ATOMIC_ACQ_REL)) {
        if (p->job) {
            CloseHandle(p->job);
        }
        CloseHandle(p->process);
        if (p->io) {
            DeleteCriticalSection((CriticalSection *)p->lock.opaque);
        } else if (p->input) {
            CloseHandle(p->input);  // held, so the child read no end before
        }
        if (p->pty) {
            CloseHandle((uz)p->stop.h[0]);
            HeapFree(GetProcessHeap(), 0, p->ring);
        }
        if (p->stopev) {
            CloseHandle(p->stopev);
        }
        HeapFree(GetProcessHeap(), 0, p);
    }
}

static void put64(u8 *dst, i64 v)
{
    __builtin_memcpy(dst, &v, 8);
}

static void put32(u8 *dst, i32 v)
{
    __builtin_memcpy(dst, &v, 4);
}

// The output's last bytes so far, as PROC_TAIL.
static void posttail(Proc *p)
{
    iz len = p->total<PROC_TAILMAX ? (iz)p->total : PROC_TAILMAX;
    put64(p->msg, p->total);
    for (iz i = 0; i < len; i++) {
        p->msg[8+i] = p->tail[(p->tailpos - len + i) & (PROC_TAILMAX-1)];
    }
    mailpost(p->mbox, PROC_TAIL, p->id, {p->msg, 8+len}, 0);
}

static b32 outpipe(Os *, Arena, uz *, uz *);
static i32 outread(uz, Overlapped *, b32 *, u8 *, i32, i32);

// The reader of a child's output: to its file, and its tail to the
// mailbox at most every PROC_TAILUS. Output read within that of the
// last tail is owed: it goes once the time is up if nothing more comes
// meanwhile, so that a command gone quiet shows its last lines. The
// pipe reads overlapped (outpipe), for a wait that ends with output or
// with the time.
static void procreader(void *arg)
{
    Proc      *p       = (Proc *)arg;
    i64        last    = 0;
    b32        kept    = 1;  // still writing to the file
    b32        owed    = 0;  // read since the last tail
    b32        pending = 0;  // a read waits
    Overlapped ov      = {};
    Os         os      = {};
    QueryPerformanceFrequency(&os.freq);
    ov.event = CreateEventW(0, 1, 0, 0);  // if none, the pipe signals
    for (;;) {
        i32 ms = -1;
        if (owed) {
            i64 left = last + PROC_TAILUS - os_ticks(&os);
            ms = left>0 ? (i32)((left+999)/1000) : 0;
        }
        i32 n = outread(p->pipe, &ov, &pending, p->buf, PROC_BUFLEN, ms);
        if (n < 0) {
            last = os_ticks(&os);
            owed = 0;
            posttail(p);
            continue;
        } else if (!n) {
            break;
        }
        if (kept) {
            iz keep = n;
            if (p->total+n > p->maxbytes) {
                keep = (iz)(p->maxbytes - p->total);
                kept = 0;
            }
            writeall(p->file, {p->buf, keep});
            if (!kept) {
                u8 msg[8];
                put64(msg, p->total + keep);
                mailpost(p->mbox, PROC_LIMIT, p->id, {msg, 8}, 1);
            }
        }
        p->total += n;

        for (iz i = n<PROC_TAILMAX ? 0 : n-PROC_TAILMAX; i < n; i++) {
            p->tail[p->tailpos++ & (PROC_TAILMAX-1)] = p->buf[i];
        }
        i64 now = os_ticks(&os);
        owed = now-last < PROC_TAILUS;
        if (!owed) {
            last = now;
            posttail(p);
        }
    }
    if (ov.event) {
        CloseHandle(ov.event);
    }
    CloseHandle(p->pipe);
    CloseHandle(p->file);
    u8 msg[8];
    put64(msg, p->total);
    mailpost(p->mbox, PROC_EOF, p->id, {msg, 8}, 1);
    procrelease(p);
}

// The reader of a child from os_spawnio: output as records, in order,
// waiting for room in the mailbox.
static void procpipe(void *arg)
{
    Proc *p   = (Proc *)arg;
    iz    max = mailmax(p->mbox);
    for (;;) {
        i32 n = 0;
        if (!ReadFile(p->pipe, p->buf, PROC_BUFLEN, &n, 0) || !n) {
            break;
        }
        for (iz off = 0; off < n; off += max) {
            iz len = n-off<max ? n-off : max;
            mailpost(p->mbox, PROC_DATA, p->id, {p->buf+off, len}, 1);
        }
        p->total += n;
    }
    CloseHandle(p->pipe);
    u8 msg[8];
    put64(msg, p->total);
    mailpost(p->mbox, PROC_EOF, p->id, {msg, 8}, 1);
    procrelease(p);
}

static void freequeue(Proc *p)  // under lock
{
    for (ProcChunk *c = p->head; c;) {
        ProcChunk *next = c->next;
        HeapFree(GetProcessHeap(), 0, c);
        c = next;
    }
    p->head   = 0;
    p->last   = 0;
    p->queued = 0;
}

// Feed queued input to the child until told to close it, or until the
// child stops reading (a broken pipe). Signals to wake it come only
// under the lock while neither closing nor broken, so once it sees
// either, nobody touches its event again and it may close it.
static void procwriter(void *arg)
{
    Proc *p = (Proc *)arg;
    for (;;) {
        os_lock(&p->lock);
        ProcChunk *c = p->head;
        if (c) {
            p->head = c->next;
            p->last = p->head ? p->last : 0;
        }
        b32 done = !c && p->closing;
        os_unlock(&p->lock);
        if (done) {
            break;
        } else if (!c) {
            os_wait(&p->wake, -1);
            continue;
        }

        b32 ok = writeall(p->input, {(u8 *)(c + 1), c->len});
        os_lock(&p->lock);
        p->queued -= c->len;
        if (!ok) {
            p->broken = 1;
            freequeue(p);
        }
        os_unlock(&p->lock);
        HeapFree(GetProcessHeap(), 0, c);
        if (!ok) {
            break;
        }
    }
    CloseHandle(p->input);
    CloseHandle((uz)p->wake.h[0]);
    procrelease(p);
}

static void procwaiter(void *arg)
{
    Proc *p    = (Proc *)arg;
    i32   code = -1;
    WaitForSingleObject(p->process, INFINITE);
    GetExitCodeProcess(p->process, &code);
    u8 msg[8];
    put32(msg, code);
    put32(msg+4, 0);  // no signals
    mailpost(p->mbox, PROC_EXIT, p->id, {msg, 8}, 1);
    procrelease(p);
}

static b32 envless(Str *a, Str *b)
{
    // Sorted by name, ignoring case, as CreateProcess expects
    for (iz i = 0;; i++) {
        u8 x = i<a->len && (*a)[i]!='=' ? lowercase((*a)[i]) : 0;
        u8 y = i<b->len && (*b)[i]!='=' ? lowercase((*b)[i]) : 0;
        if (x != y) return x < y;
        if (!x) return 0;
    }
}

// A double-null-terminated UTF-16 environment block.
static c16 *envblock(Arena *a, Slice<Str> env)
{
    Str *sorted = alloc<Str>(a, env.len);
    for (iz i = 0; i < env.len; i++) {
        sorted[i] = env[i];
    }
    sort(sorted, env.len, envless, *a);
    iz units = 2;
    for (iz i = 0; i < env.len; i++) {
        units += 2*sorted[i].len + 1;  // UTF-16 is never longer
    }
    c16 *block = alloc<c16>(a, units);
    iz   len   = 0;
    for (iz i = 0; i < env.len; i++) {
        Str e = sorted[i];
        if (!e.len || hasnul(e)) continue;
        for (iz k = 0; k < e.len;) {
            len += utf16encode(block+len, utf8decode(e, &k));
        }
        block[len++] = 0;
    }
    block[len++] = 0;
    block[len]   = 0;
    return block;
}

static void closeall(uz *hs, iz n)
{
    for (iz i = 0; i < n; i++) {
        if (hs[i] && hs[i]!=INVALID_HANDLE_VALUE) {
            CloseHandle(hs[i]);
        }
    }
}

// A program named without a directory, as the child's own PATH finds it:
// CreateProcessW would search this process's PATH instead, which may
// lack what the configuration adds (path_prepend), as POSIX children
// find it through the reaper's environment. Like CreateProcessW, a name
// without an extension gets .exe. Null if no directory there has it,
// for CreateProcessW to search as it does.
static Str childpath(Os *os, Arena *a, Slice<Str> env, Str name)
{
    b32 ext = 0;
    for (iz i = 0; i < name.len; i++) {
        if (name[i]=='/' || name[i]=='\\' || name[i]==':') {
            return {};
        }
        ext |= name[i] == '.';
    }
    if (!name.len) {
        return {};
    }
    name = ext ? name : concat(a, name, ".exe");
    for (Str rest = envpath(env, 1); rest.len;) {
        Cut c = cut(rest, ';');
        Str d = trim(c.head);
        rest = c.tail;
        if (d.len>=2 && d[0]=='"' && d[d.len-1]=='"') {
            d = takehead(cuthead(d, 1), d.len-2);
        }
        if (!d.len) {
            continue;
        }
        Arena t = *a;
        Str   p = join(&t, d, name);
        if (os_stat(os, t, p).type == STAT_FILE) {
            *a = t;
            return p;
        }
    }
    return {};
}

// Spawn into a new job. With io, input is a pipe from the writer
// thread, errors go to outpath (or NUL) directly, and the reader passes
// output on as records instead of into the file. Otherwise input is NUL,
// or with holdin a pipe whose write end the Proc holds.
static Proc *spawnproc(Os *os, Spawn *sp, Arena scratch, b32 io)
{
    if (!sp->argv.len || hasnul(sp->cwd) || hasnul(sp->outpath)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    Slice<Str> argv  = sp->argv;
    Str        found = sp->cmdline.len ? Str{} : childpath(os, &scratch, sp->env, argv[0]);
    if (found.len) {
        Slice<Str> copy = {};
        copy = push(&scratch, copy, found);
        for (iz i = 1; i < argv.len; i++) {
            copy = push(&scratch, copy, argv[i]);
        }
        argv = copy;
    }
    Str  line = sp->cmdline.len ? sp->cmdline : quoteargv(&scratch, argv);
    if (sp->wrap.len) {
        line = concat(&scratch, concat(&scratch, quoteargv(&scratch, sp->wrap), " "), line);
    }
    c16 *cmd  = towide(&scratch, line).data;
    c16 *cwd  = towide(&scratch, sp->cwd).data;  // not \\?\, which cmd rejects
    c16 *env  = envblock(&scratch, sp->env);
    c16 *out  = widepath(&scratch, sp->outpath).data;

    uz  job  = os->jobless ? 0 : CreateJobObjectW(0, 0);
    uz  nul  = CreateFileW((c16 *)u"NUL", GENERIC_READ|GENERIC_WRITE, FILE_SHARE_ALL,
                           0, OPEN_EXISTING, 0, 0);
    uz  file = 0;
    b32 ok   = (job || os->jobless) && nul!=INVALID_HANDLE_VALUE;
    if (ok && (!io || sp->outpath.len)) {
        file = CreateFileW(out, GENERIC_WRITE, FILE_SHARE_ALL, 0, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, 0);
        ok   = file != INVALID_HANDLE_VALUE;
    }
    uz    pr = 0, pw = 0, ir = 0, iw = 0;
    Event wake = {};
    ok = ok && (io ? CreatePipe(&pr, &pw, 0, 1<<16) : outpipe(os, scratch, &pr, &pw)) &&
         (!io || (CreatePipe(&ir, &iw, 0, 1<<16) && os_eventinit(&wake))) &&
         (io || !sp->holdin || CreatePipe(&ir, &iw, 0, 1<<16));
    if (ok && job) {
        JobLimits lim = {};
        lim.flags = JOB_KILL_ON_JOB_CLOSE | JOB_DIE_ON_UNHANDLED_EXCEPTION |
                    (sp->breakaway ? JOB_BREAKAWAY_OK : 0);
        ok = SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                     &lim, sizeof(lim));
    }
    uz mine[] = {job, file, pr, iw, (uz)wake.h[0]};  // kept if all goes well
    if (!ok) {
        i32 err = GetLastError();
        uz hs[] = {nul, pw, ir};
        closeall(hs, countof(hs));
        closeall(mine, countof(mine));
        SetLastError(err);
        return 0;
    }

    ProcessInfo pi = {};
    StartupInfo si = {};
    si.cb     = sizeof(si);
    si.flags  = STARTF_USESTDHANDLES | STARTF_FORCEOFFFEEDBACK;  // no busy cursor
    si.input  = ir ? ir : nul;
    si.output = pw;
    si.error  = !io ? pw : file ? file : nul;
    i32 flags = CREATE_SUSPENDED | CREATE_NO_WINDOW |
                CREATE_UNICODE_ENVIRONMENT | CREATE_NEW_PROCESS_GROUP |
                os->breakaway;
    // Held until the child is in its job: exiting takes it too, so no
    // child is left suspended outside one, holding what it inherited
    EnterCriticalSection(&os->spawn);
    for (i32 fd = 0; fd < 3; fd++) {
        SetHandleInformation(os->std[fd], HANDLE_FLAG_INHERIT, 0);  // as in detach
    }
    SetHandleInformation(si.input, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    SetHandleInformation(si.output, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    SetHandleInformation(si.error, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    ok = CreateProcessW(0, cmd, 0, 0, 1, flags, env, cwd, &si, &pi);
    i32 err = GetLastError();
    uz child[] = {nul, pw, ir, io ? file : 0};
    closeall(child, countof(child));
    if (io) {
        file    = 0;
        mine[1] = 0;
    }
    if (!ok) {
        LeaveCriticalSection(&os->spawn);
        closeall(mine, countof(mine));
        SetLastError(err);
        return 0;
    }
    b32 joined = !job || AssignProcessToJobObject(job, pi.process);
    err = GetLastError();
    LeaveCriticalSection(&os->spawn);
    if (!joined) {
        TerminateProcess(pi.process, 1);
        uz hs[] = {pi.thread, pi.process};
        closeall(hs, countof(hs));
        closeall(mine, countof(mine));
        SetLastError(err);
        return 0;
    } else if (!job) {
        joblesswarn(os);
    }
    // Made before it runs, which opens it as it starts; none if the
    // name is taken, so that no one else's event stops it
    uz stopev = 0;
    if (sp->stopevent) {
        Buf name(&scratch, 64);
        print(&name, "Local\\prospero-stop-");
        print(&name, (i64)pi.pid);
        stopev = CreateEventW(0, 1, 0, towide(&scratch, finish(&name)).data);
        if (stopev && GetLastError()==ERROR_ALREADY_EXISTS) {
            CloseHandle(stopev);
            stopev = 0;
        }
    }
    ResumeThread(pi.thread);
    CloseHandle(pi.thread);

    uz    heap = GetProcessHeap();
    Proc *p    = (Proc *)HeapAlloc(heap, HEAP_ZERO_MEMORY, sizeof(Proc));
    if (!p) {
        killproc(job, pi.process);
        CloseHandle(pi.process);
        closeall(mine, countof(mine));
        if (stopev) CloseHandle(stopev);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    p->refs     = io ? 4 : 3;
    p->stopev   = stopev;
    p->job      = job;
    p->pid      = pi.pid;
    p->process  = pi.process;
    p->pipe     = pr;
    p->file     = file;
    p->mbox     = sp->mbox;
    p->id       = sp->id;
    p->maxbytes = sp->maxbytes;
    p->io       = io;
    p->input    = iw;
    p->wake     = wake;
    if (io) {
        os_lockinit(&p->lock);
    }
    if (!os_thread(os, io ? procpipe : procreader, p)) {
        killproc(job, pi.process);
        CloseHandle(pi.process);
        closeall(mine, countof(mine));
        if (io) {
            DeleteCriticalSection((CriticalSection *)p->lock.opaque);
        }
        if (stopev) CloseHandle(stopev);
        HeapFree(heap, 0, p);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    uz input[] = {iw, (uz)wake.h[0]};
    if (!os_thread(os, procwaiter, p)) {
        killproc(job, pi.process);  // the reader then finishes
        closeall(input, countof(input));
        p->input = 0;  // closed just now, not again by procrelease
        if (io) procrelease(p);  // the writer's
        procrelease(p);  // the waiter's
        procrelease(p);  // the caller's
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    if (io && !os_thread(os, procwriter, p)) {
        killproc(job, pi.process);  // the reader and waiter then finish
        closeall(input, countof(input));
        procrelease(p);  // the writer's
        procrelease(p);  // the caller's
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    return p;
}

static Proc *os_spawn(Os *os, Spawn *sp, Arena scratch)
{
    return spawnproc(os, sp, scratch, 0);
}

static Proc *os_spawnio(Os *os, Spawn *sp, Arena scratch)
{
    return spawnproc(os, sp, scratch, 1);
}

static b32 os_procwrite(Os *, Proc *p, Str data)
{
    if (!p->io || data.len>PROC_QUEUEMAX) {
        return 0;
    } else if (p->pty && !data.data) {
        return 1;  // a terminal's input closes with the terminal
    }
    uz         heap = GetProcessHeap();
    ProcChunk *c    = 0;
    if (data.len) {
        c = (ProcChunk *)HeapAlloc(heap, 0, (iz)sizeof(ProcChunk) + data.len);
        if (!c) {
            return 0;
        }
        c->next = 0;
        c->len  = data.len;
        copybytes(c+1, data.data, data.len);
    }

    os_lock(&p->lock);
    b32 ok = !p->closing && !p->broken && data.len<=PROC_QUEUEMAX-p->queued;
    if (ok && c) {
        *(p->last ? &p->last->next : &p->head) = c;
        p->last    = c;
        p->queued += c->len;
        c = 0;
    }
    if (ok && !data.data) {
        p->closing = 1;
    }
    if (ok) {
        os_signal(&p->wake);
    }
    os_unlock(&p->lock);
    if (c) {
        HeapFree(heap, 0, c);  // not queued
    }
    return ok;
}

// The soft stop: CTRL_BREAK to the child's process group, every process
// in it that shares the console the child has (CREATE_NO_WINDOW gave it
// a hidden one). Only a process attached to that console may send it,
// and a process attaches to one console at a time, so this one leaves
// its own, if any, under a lock, for the child's, then comes back.
// Attaching sets the process's standard handles to the console's, so
// they are put back after, a console's opened anew (leaving it spoiled
// the old ones). A console being read for input (os_stdin) would break,
// so then the kill that follows the grace period has to do.
//
// This is the one signal here sent by id rather than by handle, and the
// pid names the child alone: its process handle, held until the Proc is
// freed, keeps the pid from being reused, and a group id of 0 would mean
// every process on the console, so a Proc without a pid sends nothing.
static void ctrlbreak(Os *os, Proc *p)
{
    i32 mode = 0;
    if (p->pid <= 0) {
        return;
    } else if (__atomic_load_n(&os->stdinread, __ATOMIC_RELAXED) &&
            GetConsoleMode(os->std[0], &mode)) {
        return;
    }
    EnterCriticalSection(&os->console);
    // Back afterward to another process of this console, not the parent,
    // which may be on none (started from Explorer, or exited): and if no
    // other is on it, freeing it would destroy it, so not this way
    u32 pids[16];
    u32 n     = GetConsoleProcessList(pids, countof(pids));
    u32 self  = (u32)GetCurrentProcessId();
    u32 other = 0;
    for (u32 i = 0; i<n && i<countof(pids) && !other; i++) {
        other = pids[i]!=self && pids[i]!=(u32)p->pid ? pids[i] : 0;
    }
    if (n && !other) {
        LeaveCriticalSection(&os->console);
        return;
    }
    b32 con[3] = {};
    for (i32 fd = 0; fd < 3; fd++) {
        con[fd] = GetConsoleMode(os->std[fd], &mode);
    }
    b32 had = FreeConsole();
    if (AttachConsole(p->pid)) {
        SetConsoleCtrlHandler(0, 1);  // should it come here, ignore it
        GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, p->pid);
        FreeConsole();
        SetConsoleCtrlHandler(0, 0);
    }
    b32 back = had && AttachConsole((i32)other);
    for (i32 fd = 0; fd < 3; fd++) {
        if (con[fd] && back) {
            c16 *name = fd ? (c16 *)u"CONOUT$" : (c16 *)u"CONIN$";
            uz   h    = CreateFileW(name, GENERIC_READ|GENERIC_WRITE,
                                    FILE_SHARE_ALL, 0, OPEN_EXISTING, 0, 0);
            os->std[fd] = h!=INVALID_HANDLE_VALUE ? h : os->std[fd];
        }
        SetStdHandle(-10 - fd, os->std[fd]);
    }
    LeaveCriticalSection(&os->console);
}

static void os_kill(Os *os, Proc *p, b32 hard)
{
    if (hard) {
        killproc(p->job, p->process);
    } else if (p->stopev) {
        SetEvent(p->stopev);
    } else {
        ctrlbreak(os, p);
    }
}

static void os_letgo(Os *, Proc *) {}  // the job closes with os_procfree

// Pseudo-terminals: ConPTY
//
// A pseudoconsole (conhost, or OpenConsole) between two pipes renders
// what its clients write as VT on the output pipe, and turns VT on the
// input pipe into console input. Its clients are the child and whatever
// attaches to its console after it. The child runs in a job that does
// not kill on close, so a hang-up leaves detached programs running, and
// only os_kill sweeps the tree.
//
// Before Windows 11 24H2, the output pipe never breaks while this side
// holds the pseudoconsole, and ClosePseudoConsole waits until its
// clients are gone, which takes reading its last output: so it runs on
// a thread of its own, never the reader's, while the reader goes on,
// discarding output once hung up. From 24H2, ReleasePseudoConsole right
// after the child starts lets the output pipe break once the clients
// have gone, and ClosePseudoConsole returns at once. Either way, Close
// comes once: at a hang-up (os_procfree), or 200 ms after the child
// exits with nothing to read, sending CTRL_CLOSE_EVENT to whatever is
// left on its console. The output pipe then breaks: PROC_EOF.
// PROSPERO_TEST_PTYCLOSE forces the path before 24H2.
//
// Threads: the reader (ring), the waiter (exit, then the quiet close),
// the writer (input), and on a hang-up a closer, each with a ref.

static void ptyload(Os *os, uz kernel32)
{
    os->pcreate  = (i32 (__stdcall *)(u32, uz, uz, u32, uz *))
                   GetProcAddress(kernel32, (char *)"CreatePseudoConsole");
    os->presize  = (i32 (__stdcall *)(uz, u32))
                   GetProcAddress(kernel32, (char *)"ResizePseudoConsole");
    os->pclose   = (void (__stdcall *)(uz))
                   GetProcAddress(kernel32, (char *)"ClosePseudoConsole");
    os->prelease = (i32 (__stdcall *)(uz))
                   GetProcAddress(kernel32, (char *)"ReleasePseudoConsole");
    if (!os->pcreate || !os->presize || !os->pclose) {
        os->pcreate = 0;
    }
}

static b32 os_ptyable(Os *os)
{
    return os->pcreate != 0;
}

static u32 ptycoord(PtySize z)
{
    i32 cols = z.cols<1 ? 1 : z.cols>0x7fff ? 0x7fff : z.cols;
    i32 rows = z.rows<1 ? 1 : z.rows>0x7fff ? 0x7fff : z.rows;
    return (u32)cols | (u32)rows<<16;
}

// Close the pseudoconsole, once, here: perhaps a long wait before 24H2.
static void ptyclose(Os *os, Proc *p)
{
    os_lock(&p->lock);
    uz hpc = p->pcdone ? 0 : p->hpc;
    p->pcdone = 1;
    os_unlock(&p->lock);
    if (hpc) {
        os->pclose(hpc);
    }
}

struct PtyCloser {
    Os   *os;
    Proc *p;
};

static void ptycloser(void *arg)
{
    PtyCloser *c = (PtyCloser *)arg;
    ptyclose(c->os, c->p);
    procrelease(c->p);
    HeapFree(GetProcessHeap(), 0, c);
}

// Output into the ring until the pipe breaks. A full ring waits for
// room, holding the child back, except once hung up: then output is
// read and dropped, so that closing can finish.
static void ptyreader(void *arg)
{
    Proc *p = (Proc *)arg;
    for (;;) {
        os_lock(&p->lock);
        b32 hang = p->hangup;
        iz  room = p->ringcap - (iz)(p->wpos - p->rpos);
        iz  at   = (iz)(p->wpos % p->ringcap);
        p->full  = !hang && !room;
        os_unlock(&p->lock);
        if (!hang && !room) {
            os_wait(&p->stop, -1);
            continue;
        }

        u8 *dst = p->buf;
        iz  max = PROC_BUFLEN;
        if (!hang) {
            dst = p->ring + at;
            max = p->ringcap - at;
            max = max<room ? max : room;
        }
        i32 got = 0;
        if (!ReadFile(p->pipe, dst, (i32)max, &got, 0) || !got) {
            break;
        }
        p->total += got;
        os_lock(&p->lock);
        b32 tell = 0;
        if (!p->hangup) {  // else the bytes went past the ring's end
            p->wpos    += got;
            tell        = !p->told;
            p->told     = 1;
        }
        p->lastread = GetTickCount();
        os_unlock(&p->lock);
        if (tell) {
            u8 msg[8];
            put64(msg, p->total);
            mailpost(p->mbox, PROC_READY, p->id, {msg, 8}, 1);
        }
    }
    CloseHandle(p->pipe);
    u8 msg[8];
    put64(msg, p->total);
    mailpost(p->mbox, PROC_EOF, p->id, {msg, 8}, 1);
    procrelease(p);
}

// The child's exit, then the close once its output has gone quiet for
// 200 ms with room in the ring (a full ring waits for its reader).
static void ptywaiter(void *arg)
{
    PtyCloser *c = (PtyCloser *)arg;
    Proc      *p = c->p;
    i32     code = -1;
    WaitForSingleObject(p->process, INFINITE);
    GetExitCodeProcess(p->process, &code);
    u8 msg[8];
    put32(msg, code);
    put32(msg+4, 0);
    mailpost(p->mbox, PROC_EXIT, p->id, {msg, 8}, 1);

    os_lock(&p->lock);
    p->exited   = 1;
    p->lastread = GetTickCount();
    os_unlock(&p->lock);
    for (;;) {
        os_lock(&p->lock);
        b32 done = p->pcdone;
        b32 full = p->wpos-p->rpos == p->ringcap;
        u32 idle = GetTickCount() - p->lastread;
        os_unlock(&p->lock);
        if (done || (!full && idle>=200)) {
            break;
        }
        Sleep(full || idle>=200 ? 50 : (i32)(200 - idle));
    }
    ptyclose(c->os, p);
    procrelease(p);
    HeapFree(GetProcessHeap(), 0, c);
}

// The hang-up: input dropped, output discarded, the pseudoconsole closed
// on a thread of its own, since before 24H2 that waits.
static void ptyhangup(Os *os, Proc *p)
{
    os_lock(&p->lock);
    if (!p->closing && !p->broken) {
        os_signal(&p->wake);
    }
    p->closing = 1;
    p->hangup  = 1;
    freequeue(p);
    os_unlock(&p->lock);
    os_signal(&p->stop);

    PtyCloser *c = (PtyCloser *)HeapAlloc(GetProcessHeap(), 0, sizeof(PtyCloser));
    if (c) {
        c->os = os;
        c->p  = p;
        __atomic_add_fetch(&p->refs, 1, __ATOMIC_ACQ_REL);
        if (os_thread(os, ptycloser, c)) {
            return;
        }
        __atomic_sub_fetch(&p->refs, 1, __ATOMIC_ACQ_REL);
        HeapFree(GetProcessHeap(), 0, c);
    }
    ptyclose(os, p);  // no thread: wait here, the reader draining
}

static void os_procfree(Os *os, Proc *p)
{
    if (p->pty) {
        ptyhangup(os, p);
    } else if (p->io) {
        os_procwrite(os, p, {});  // close the input after the queue
    }
    procrelease(p);
}

enum : i32 {
    EXTENDED_STARTUPINFO_PRESENT  = 0x00080000,
};

enum : uz {
    PROC_THREAD_ATTRIBUTE_HANDLE_LIST = 0x20002,
};

struct StartupInfoEx {  // STARTUPINFOEXW
    StartupInfo si;
    void       *attrs;
};

// Vista's attribute lists, looked up at run time
using InitAttrs   = b32  (__stdcall *)(void *, i32, i32, uz *);
using UpdateAttr  = b32  (__stdcall *)(void *, i32, uz, void *, uz, void *, uz *);
using DeleteAttrs = void (__stdcall *)(void *);

struct JobPids {  // JOBOBJECT_BASIC_PROCESS_ID_LIST
    u32 assigned;
    u32 listed;
    uz  pids[64];
};

struct JobAccounting {  // JOBOBJECT_BASIC_ACCOUNTING_INFORMATION
    i64 user;
    i64 kernel;
    i64 thisuser;
    i64 thiskernel;
    u32 faults;
    u32 total;
    u32 active;
    u32 terminated;
};

enum : uz {
    PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE = 0x20016,
};

// The child on a new pseudoconsole, inheriting no handles: the console's
// are its standard ones. In a job that doesn't kill on close.
// When a process started, in 100 ns units, else 0.
static i64 procborn(uz h)
{
    Filetime t[4] = {};
    if (!GetProcessTimes(h, t+0, t+1, t+2, t+3)) {
        return 0;
    }
    return (i64)((u64)t[0].hi<<32 | t[0].lo);
}

static Proc *os_ptyspawn(Os *os, Spawn *sp, PtySize z, iz ring, Arena scratch)
{
    if (!os->pcreate) {
        SetLastError(ERROR_NOT_SUPPORTED);
        return 0;
    } else if (!sp->argv.len || hasnul(sp->cwd) || ring<=0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uz k32 = GetModuleHandleW((c16 *)u"kernel32.dll");
    InitAttrs   init   = (InitAttrs)GetProcAddress(k32, (char *)"InitializeProcThreadAttributeList");
    UpdateAttr  update = (UpdateAttr)GetProcAddress(k32, (char *)"UpdateProcThreadAttribute");
    DeleteAttrs del    = (DeleteAttrs)GetProcAddress(k32, (char *)"DeleteProcThreadAttributeList");
    if (!init || !update || !del) {
        SetLastError(ERROR_NOT_SUPPORTED);
        return 0;
    }

    Slice<Str> argv  = sp->argv;
    Str        found = sp->cmdline.len ? Str{} : childpath(os, &scratch, sp->env, argv[0]);
    if (found.len) {
        Slice<Str> copy = {};
        copy = push(&scratch, copy, found);
        for (iz i = 1; i < argv.len; i++) {
            copy = push(&scratch, copy, argv[i]);
        }
        argv = copy;
    }
    if (!sp->cmdline.len) {
        // With Windows' own separators: cmd reads switches anywhere in
        // its command line, its own name too, so C:/Windows/System32/
        // cmd.exe is "cmd /c md.exe", and the shell is gone at once
        Str exe = clone(&scratch, argv[0]);
        for (iz i = 0; i < exe.len; i++) {
            exe.data[i] = exe[i]=='/' ? '\\' : exe[i];
        }
        Slice<Str> copy = {};
        copy = push(&scratch, copy, exe);
        for (iz i = 1; i < argv.len; i++) {
            copy = push(&scratch, copy, argv[i]);
        }
        argv = copy;
    }
    Str  line = sp->cmdline.len ? sp->cmdline : quoteargv(&scratch, argv);
    c16 *cmd  = towide(&scratch, line).data;
    c16 *cwd  = towide(&scratch, sp->cwd).data;
    c16 *env  = envblock(&scratch, sp->env);

    uz    heap = GetProcessHeap();
    Proc *p    = (Proc *)HeapAlloc(heap, HEAP_ZERO_MEMORY, sizeof(Proc));
    u8   *buf  = (u8 *)HeapAlloc(heap, 0, ring);
    uz    job  = CreateJobObjectW(0, 0);
    uz    ir = 0, iw = 0, pr = 0, pw = 0, hpc = 0;
    Event wake = {}, stop = {};
    b32   ok = p && buf && job &&
               CreatePipe(&ir, &iw, 0, 1<<16) && CreatePipe(&pr, &pw, 0, 1<<16) &&
               os_eventinit(&wake) && os_eventinit(&stop);
    if (ok) {
        JobLimits lim = {};
        lim.flags = JOB_DIE_ON_UNHANDLED_EXCEPTION | (sp->breakaway ? JOB_BREAKAWAY_OK : 0);
        ok = SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                     &lim, sizeof(lim));
    }
    // CreatePseudoConsole briefly holds inheritable handles, which a
    // concurrent spawnproc would hand on; and osexit must not leave the
    // shell suspended. So, as spawnproc, under the spawn lock until the
    // shell runs.
    EnterCriticalSection(&os->spawn);
    if (ok) {
        i32 hr = os->pcreate(ptycoord(z), ir, pw, 0, &hpc);
        ok = hr >= 0;
        if (!ok) {
            SetLastError((hr>>16 & 0x1fff)==7 ? hr&0xffff : ERROR_NOT_SUPPORTED);
        }
    }

    // The pseudoconsole's attribute
    uz            size = 0;
    void         *list = 0;
    StartupInfoEx six  = {};
    if (ok) {
        init(0, 1, 0, &size);
        list = alloc<uz>(&scratch, (iz)(size/sizeof(uz) + 1));
        ok   = size && init(list, 1, 0, &size);
        if (ok && !update(list, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                          (void *)hpc, sizeof(hpc), 0, 0)) {
            del(list);
            ok = 0;
        }
    }
    ProcessInfo pi = {};
    if (ok) {
        six.si.cb    = sizeof(six);
        six.si.flags = STARTF_USESTDHANDLES;  // none: the console's
        six.attrs    = list;
        i32 flags = (i32)EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED |
                    CREATE_UNICODE_ENVIRONMENT | os->breakaway;
        ok = CreateProcessW(0, cmd, 0, 0, 0, flags, env, cwd, &six.si, &pi);
        i32 err = GetLastError();
        del(list);
        if (ok && !AssignProcessToJobObject(job, pi.process)) {
            err = GetLastError();
            TerminateProcess(pi.process, 1);
            uz hs[] = {pi.thread, pi.process};
            closeall(hs, countof(hs));
            ok = 0;
        }
        SetLastError(err);
    }
    uz theirs[] = {ir, pw};  // the pseudoconsole has its own
    closeall(theirs, countof(theirs));
    if (!ok) {
        i32 err = GetLastError();
        LeaveCriticalSection(&os->spawn);
        if (hpc) {
            os->pclose(hpc);  // no client: it returns at once
        }
        uz mine[] = {iw, pr, job, (uz)wake.h[0], (uz)stop.h[0]};
        closeall(mine, countof(mine));
        if (buf) HeapFree(heap, 0, buf);
        if (p) HeapFree(heap, 0, p);
        SetLastError(err ? err : ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    ResumeThread(pi.thread);
    LeaveCriticalSection(&os->spawn);
    CloseHandle(pi.thread);
    Str test = os_getenv(os, &scratch, "PROSPERO_TEST_PTYCLOSE");
    if (os->prelease && !test.len) {
        os->prelease(hpc);
    }

    p->refs    = 4;  // caller, reader, waiter, writer
    p->job     = job;
    p->pid     = pi.pid;
    p->process = pi.process;
    p->born    = procborn(pi.process);
    p->pipe    = pr;
    p->mbox    = sp->mbox;
    p->id      = sp->id;
    p->io      = 1;
    p->input   = iw;
    p->wake    = wake;
    p->pty     = 1;
    p->hpc     = hpc;
    p->stop    = stop;
    p->ring    = buf;
    p->ringcap = ring;
    os_lockinit(&p->lock);

    // Without the threads, the child is killed and the pseudoconsole
    // closed (no client left: at once), as the missing threads would
    PtyCloser *wc = (PtyCloser *)HeapAlloc(heap, 0, sizeof(PtyCloser));
    if (wc) {
        wc->os = os;
        wc->p  = p;
    }
    b32 reader = os_thread(os, ptyreader, p);
    b32 waiter = reader && wc && os_thread(os, ptywaiter, wc);
    b32 writer = waiter && os_thread(os, procwriter, p);
    if (!writer) {
        killproc(job, pi.process);
        if (!reader) {
            CloseHandle(pr);
            procrelease(p);
        }
        if (!waiter) {
            if (wc) HeapFree(heap, 0, wc);
            ptyclose(os, p);
            procrelease(p);
        }
        CloseHandle(iw);
        CloseHandle((uz)wake.h[0]);
        procrelease(p);  // the writer's
        procrelease(p);  // the caller's
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    return p;
}

static Str os_ptypeek(Os *, Proc *p, iz off)
{
    os_lock(&p->lock);
    iz avail = (iz)(p->wpos - p->rpos);
    assert(off>=0 && off<=avail);
    avail -= off;
    iz at  = (iz)((p->rpos + off) % p->ringcap);
    iz len = p->ringcap - at;
    len = len<avail ? len : avail;
    p->told = p->told && avail;
    os_unlock(&p->lock);
    return {p->ring + at, len};
}

static void os_ptytake(Os *, Proc *p, iz len)
{
    os_lock(&p->lock);
    assert(len>=0 && len<=p->wpos-p->rpos);
    p->rpos += len;
    b32 full = p->full;
    os_unlock(&p->lock);
    if (full && len) {
        os_signal(&p->stop);
    }
}

static b32 os_ptyresize(Os *os, Proc *p, PtySize z)
{
    os_lock(&p->lock);
    b32 ok = !p->pcdone && os->presize(p->hpc, ptycoord(z))>=0;
    os_unlock(&p->lock);
    return ok;
}

// Busy while the shell's job holds more than the shell.
// A program runs in the console: its job holds a process started later
// than the shell. The shell may be more than one process: a launcher
// such as w64devkit's sh.exe, or Git's bash.exe, starts the real shell
// as its child and waits. That comes within moments of the root, and
// nothing typed at the shell's prompt comes so soon.
// ConPTY keeps the console's modes to itself
static i32 os_ptymode(Os *, Proc *)
{
    return PTY_UNKNOWN;
}

static b32 os_ptybusy(Os *, Proc *p)
{
    enum { SHELLTIME = 200*10000 };  // 200 ms
    JobPids ids = {};
    if (!QueryInformationJobObject(p->job, 3, &ids, sizeof(ids), 0) &&
            GetLastError()!=ERROR_MORE_DATA) {
        return 0;
    }
    if (ids.assigned > ids.listed) {
        return 1;  // more than a shell's few
    }
    for (u32 i = 0; i < ids.listed; i++) {
        if ((i32)ids.pids[i] == p->pid) continue;
        uz h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, (i32)ids.pids[i]);
        if (!h) continue;  // gone meanwhile
        i64 born = procborn(h);
        CloseHandle(h);
        if (!p->born || born-p->born>SHELLTIME) {
            return 1;
        }
    }
    return 0;
}


// Local endpoints: named pipes
//
// A host's pipe is \\.\pipe\prospero-SID-HASH-NAME: SID the user's, HASH
// that of the state directory's real path (os_realpath, so that every
// spelling of it names one pipe), case folded. Its owner is this user,
// and its DACL allows this user alone, since the default DACL grants
// Everyone read access. Anyone may compute the name, and take it while
// no host runs, so a client checks the owner of what it reaches, and
// talks only to a pipe of this user's (ERROR_PIPEOWNER otherwise).
// A pipe also takes clients over SMB, which PIPE_REJECT_REMOTE_CLIENTS
// refuses from Vista on (on XP, where it is refused and left out, such
// a client needs this user's own credentials). Denying network logons
// (S-1-5-2) in the DACL instead would lock out the user's own ssh
// sessions, whose tokens carry that group. The first instance is
// created with FILE_FLAG_FIRST_PIPE_INSTANCE, which fails if another
// process holds the name, and the listener keeps an instance waiting at
// all times, making the next before it hands over a connected one.
// Clients connect at identification level only, so that a pipe server
// cannot act as them. Everything else here dates from XP.
//
// I/O is overlapped, with an event for each direction, so that a pending
// read never holds up a write, and a manual-reset stop event that ends
// either wait. The waiting thread then cancels its own I/O (CancelIo,
// as XP has nothing finer) and waits for it to finish, so that the
// handle closes, with the last reference, only once nothing uses it.
// A pipe has no half close: ending the output once the queue is written
// stops the whole connection, which the peer sees as the end once it
// has read what came before.

enum : i32 {
    DETACHED_PROCESS              = 0x00000008,
    ERROR_IO_PENDING              = 997,
    ERROR_PIPE_BUSY               = 231,
    ERROR_PIPE_CONNECTED          = 535,
    FILE_FLAG_FIRST_PIPE_INSTANCE = 0x00080000,
    FILE_FLAG_OVERLAPPED          = 0x40000000,
    OWNER_SECURITY_INFORMATION    = 1,
    PIPE_ACCESS_DUPLEX            = 3,
    PIPE_ACCESS_INBOUND           = 1,
    PIPE_REJECT_REMOTE_CLIENTS    = 8,
    PIPE_UNLIMITED_INSTANCES      = 255,
    SECURITY_IDENTIFICATION       = 1 << 16,
    SECURITY_SQOS_PRESENT         = 0x00100000,
    SE_KERNEL_OBJECT              = 6,
    TOKEN_QUERY                   = 8,
    TokenUser                     = 1,
};

struct SecurityAttributes {  // SECURITY_ATTRIBUTES
    i32   len;
    void *descriptor;
    b32   inherit;
};
static_assert(sizeof(SecurityAttributes) == (sizeof(uz)==8 ? 24 : 12));

W32(b32,    CancelIo(uz));
W32(b32,    ConnectNamedPipe(uz, Overlapped *));
W32(uz,     CreateNamedPipeW(c16 *, i32, i32, i32, i32, i32, i32, SecurityAttributes *));
W32(uz,     GetCurrentProcess());
W32(i32,    GetCurrentProcessId());
W32(b32,    GetOverlappedResult(uz, Overlapped *, i32 *, b32));
W32(void *, LocalFree(void *));
W32(b32,    ResetEvent(uz));
W32(i32,    WaitForMultipleObjects(i32, uz *, b32, i32));
W32(b32,    WaitNamedPipeW(c16 *, i32));
W32(b32,    ConvertSidToStringSidW(void *, c16 **));
W32(b32,    EqualSid(void *, void *));
W32(i32,    GetSecurityInfo(uz, i32, i32, void **, void **, void **, void **, void **));
W32(b32,    ConvertStringSecurityDescriptorToSecurityDescriptorW(c16 *, i32, void **,
                                                                 i32 *));
W32(b32,    GetTokenInformation(uz, i32, void *, i32, i32 *));
W32(b32,    OpenProcessToken(uz, i32, uz *));

enum : iz {
    CONN_BUFLEN   = 1<<16,
    CONN_QUEUEMAX = (iz)64 << 20,  // bytes waiting to be written
};

struct ConnChunk {  // queued output, its bytes following
    ConnChunk *next;
    iz         len;
};

struct Conn {
    i32        refs;     // atomic: the owner, the reader, the writer
    i32        hrefs;    // atomic: the reader and the writer, for h
    uz         h;
    Listener  *port;     // of os_listenport's, h being a socket, or null
    uz         stop;     // manual reset: the connection is over
    uz         rev;      // the reader's
    uz         wev;      // the writer's
    Mailbox   *mbox;
    u64        id;
    Lock       lock;
    Event      wake;     // for the writer
    ConnChunk *head;     // under lock: the output queue
    ConnChunk *last;     // under lock
    iz         queued;   // under lock: bytes in the queue
    b32        closing;  // under lock: end the connection after the queue
    b32        broken;   // under lock: the output failed, or was dropped
    u8         buf[CONN_BUFLEN];
};

struct Listener {
    i32      refs;   // atomic: the owner, the thread, and each of a port's
                     // connections
    uz       pipe;   // the instance waiting for a client, or 0
    uz       socks[4];  // or the sockets (os_listenport), 0 for none: 0, 1
                        // and 3 listen, and 2 is the port's reservation
    uz       lock;   // a port's, or 0
    uz       stop;
    uz       ev;
    c16     *name;
    void    *sd;     // the security descriptor (LocalAlloc)
    Mailbox *mbox;
    u64      nextid;
    i32      most;   // a port's connections at once
    i32      port;
    u32      at;     // the address of the last socket, if this computer has it
    u64      token;  // of the reservation (portreserve)
    b32      used;   // atomic: os_listenused's
};

// Connections to ports that aren't freed yet. Any program on this
// computer can make them, each costs handles and two threads, and their
// owner closes one only as it comes to it.
static i32 portconns;  // atomic

static void sockclose(uz sock);   // below, with Winsock
static void sockfinish(uz sock);
static void listenrelease(Listener *);

// A thread is done with the pipe: the last closes it, so that the peer
// sees the end even while the owner holds on to the Conn.
static void connunpipe(Conn *c)
{
    if (!__atomic_sub_fetch(&c->hrefs, 1, __ATOMIC_ACQ_REL)) {
        if (c->port) {
            sockclose(c->h);
        } else {
            CloseHandle(c->h);
        }
    }
}

static void connrelease(Conn *c)
{
    if (!__atomic_sub_fetch(&c->refs, 1, __ATOMIC_ACQ_REL)) {
        if (c->hrefs) {
            c->hrefs = 1;
            connunpipe(c);  // which no thread got to have
        }
        uz hs[] = {c->stop, c->rev, c->wev, (uz)c->wake.h[0]};
        closeall(hs, countof(hs));
        DeleteCriticalSection((CriticalSection *)c->lock.opaque);
        if (c->port) {
            __atomic_sub_fetch(&portconns, 1, __ATOMIC_RELAXED);
            listenrelease(c->port);
        }
        HeapFree(GetProcessHeap(), 0, c);
    }
}

static void connfreequeue(Conn *c)  // under lock
{
    for (ConnChunk *k = c->head; k;) {
        ConnChunk *next = k->next;
        HeapFree(GetProcessHeap(), 0, k);
        k = next;
    }
    c->head   = 0;
    c->last   = 0;
    c->queued = 0;
}

// One overlapped read or write, waiting for it or for stop. Returns the
// bytes moved, or -1 on failure or stop, when it is cancelled and done.
static i32 pipeio(uz h, uz ev, uz stop, u8 *buf, i32 len, b32 write)
{
    Overlapped ov = {};
    ov.event = ev;
    ResetEvent(ev);
    i32 n  = 0;
    b32 ok = write ? WriteFile(h, buf, len, &n, &ov) : ReadFile(h, buf, len, &n, &ov);
    if (!ok && GetLastError()!=ERROR_IO_PENDING) {
        return -1;
    }
    uz  hs[] = {ev, stop};
    i32 w    = WaitForMultipleObjects(2, hs, 0, INFINITE);
    if (w != WAIT_OBJECT_0) {
        CancelIo(h);
        GetOverlappedResult(h, &ov, &n, 1);
        return -1;
    }
    return GetOverlappedResult(h, &ov, &n, 0) ? n : -1;
}

static void connreader(void *arg)
{
    Conn *c   = (Conn *)arg;
    iz    max = mailmax(c->mbox);
    b32   end = 0;  // a socket's peer ended its side, and may read on
    while (!end) {
        i32 n = pipeio(c->h, c->rev, c->stop, c->buf, CONN_BUFLEN, 0);
        if (n < 0) {
            break;
        }
        end = c->port && !n;
        for (iz off = 0; off < n; off += max) {
            iz len = n-off<max ? n-off : max;
            mailpost(c->mbox, CONN_DATA, c->id, {c->buf+off, len}, 1);
        }
    }
    if (!end) {
        SetEvent(c->stop);  // the writer has nobody to write to
    }
    connunpipe(c);
    mailpost(c->mbox, CONN_EOF, c->id, {}, 1);
    connrelease(c);
}

static void connwriter(void *arg)
{
    Conn *c = (Conn *)arg;
    for (;;) {
        os_lock(&c->lock);
        ConnChunk *k = c->head;
        if (k) {
            c->head = k->next;
            c->last = c->head ? c->last : 0;
        }
        b32 done = !k && (c->closing || c->broken);
        os_unlock(&c->lock);
        if (done) {
            break;
        } else if (!k) {
            uz hs[] = {(uz)c->wake.h[0], c->stop};
            WaitForMultipleObjects(2, hs, 0, INFINITE);
            if (WaitForSingleObject(c->stop, 0) == WAIT_OBJECT_0) {
                os_lock(&c->lock);
                c->broken = 1;
                connfreequeue(c);
                os_unlock(&c->lock);
            }
            continue;
        }

        b32 ok = 1;
        for (iz off = 0; ok && off<k->len;) {
            i32 n = pipeio(c->h, c->wev, c->stop, (u8 *)(k+1)+off, chunk(k->len-off), 1);
            ok   = n > 0;
            off += n;
        }
        os_lock(&c->lock);
        c->queued -= k->len;
        if (!ok) {
            c->broken = 1;
            connfreequeue(c);
        }
        os_unlock(&c->lock);
        HeapFree(GetProcessHeap(), 0, k);
    }
    os_lock(&c->lock);
    b32 half = c->port && !c->broken;
    os_unlock(&c->lock);
    if (half) {
        sockfinish(c->h);  // the peer reads the end, and then ends its own
    } else {
        SetEvent(c->stop);  // written, or broken: the connection is over
    }
    connunpipe(c);
    connrelease(c);
}

// A connection on a connected pipe handle, or socket (port), its threads started.
// Announced, it is posted as CONN_NEW first, before any record of its
// own; should its threads then fail to start, its CONN_EOF follows at
// once, and the owner has a connection that is over. Otherwise null on
// failure, the handle closed.
static Conn *newconn(Os *os, uz h, Mailbox *mbox, u64 id, b32 announce, Listener *port = 0)
{
    uz    heap = GetProcessHeap();
    Conn *c    = (Conn *)HeapAlloc(heap, HEAP_ZERO_MEMORY, sizeof(Conn));
    if (!c) {
        if (port) {
            sockclose(h);
        } else {
            CloseHandle(h);
        }
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    c->h     = h;
    c->port  = port;
    c->stop  = CreateEventW(0, 1, 0, 0);
    c->rev   = CreateEventW(0, 1, 0, 0);
    c->wev   = CreateEventW(0, 1, 0, 0);
    c->mbox  = mbox;
    c->id    = id;
    c->refs  = 1;
    c->hrefs = 1;  // closing h with the Conn, until the threads take it
    if (port) {
        __atomic_add_fetch(&portconns, 1, __ATOMIC_RELAXED);
        __atomic_add_fetch(&port->refs, 1, __ATOMIC_RELAXED);
    }
    os_lockinit(&c->lock);
    if (!c->stop || !c->rev || !c->wev || !os_eventinit(&c->wake)) {
        connrelease(c);
        return 0;
    }
    c->refs  = 3;
    c->hrefs = 2;
    if (announce) {
        mailpost(mbox, CONN_NEW, id, {(u8 *)&c, sizeof(c)}, 1);
    }
    b32 reader = os_thread(os, connreader, c);
    b32 writer = reader && os_thread(os, connwriter, c);
    if (writer) {
        return c;
    }
    __atomic_sub_fetch(&c->refs, 2-reader, __ATOMIC_ACQ_REL);  // not started
    os_lock(&c->lock);
    c->broken = 1;
    os_unlock(&c->lock);
    SetEvent(c->stop);  // a reader that started ends, with CONN_EOF
    connunpipe(c);      // the writer's
    if (!reader) {
        connunpipe(c);
    }
    if (announce && !reader) {
        mailpost(mbox, CONN_EOF, id, {}, 1);
    }
    if (announce) {
        return c;
    }
    connrelease(c);
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

static iz os_connqueued(Os *, Conn *c)
{
    os_lock(&c->lock);
    iz r = c->queued;
    os_unlock(&c->lock);
    return r;
}

static b32 os_connwrite(Os *, Conn *c, Str data)
{
    if (data.len > CONN_QUEUEMAX) {
        return 0;
    }
    uz         heap = GetProcessHeap();
    ConnChunk *k    = 0;
    if (data.len) {
        k = (ConnChunk *)HeapAlloc(heap, 0, (iz)sizeof(ConnChunk) + data.len);
        if (!k) {
            return 0;
        }
        k->next = 0;
        k->len  = data.len;
        copybytes(k+1, data.data, data.len);
    }

    os_lock(&c->lock);
    b32 ok = !c->closing && !c->broken && data.len<=CONN_QUEUEMAX-c->queued;
    if (ok && k) {
        *(c->last ? &c->last->next : &c->head) = k;
        c->last    = k;
        c->queued += k->len;
        k = 0;
    }
    if (ok && !data.data) {
        c->closing = 1;
    }
    if (ok) {
        os_signal(&c->wake);
    }
    os_unlock(&c->lock);
    if (k) {
        HeapFree(heap, 0, k);  // not queued
    }
    return ok;
}

static void os_connclose(Os *, Conn *c)
{
    os_lock(&c->lock);
    c->broken = 1;
    connfreequeue(c);
    os_unlock(&c->lock);
    SetEvent(c->stop);  // ends any wait, read or write
    connrelease(c);
}

// The user's SID, in the arena, or null.
static void *tokenuser(Arena *a)
{
    uz tok = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        return 0;
    }
    void *buf = alloc<uz>(a, 64);  // TOKEN_USER and its SID
    i32   len = 0;
    b32   ok  = GetTokenInformation(tok, TokenUser, buf, 64*(i32)sizeof(uz), &len);
    CloseHandle(tok);
    return ok ? *(void **)buf : 0;
}

// The user's SID as a string, in the arena, or null.
static Str usersid(Arena *a)
{
    void *sid = tokenuser(a);
    c16  *s   = 0;
    if (!sid || !ConvertSidToStringSidW(sid, &s)) {
        return {};
    }
    iz n = 0;
    for (; s[n]; n++) {}
    Str r = fromwide(a, s, n);
    LocalFree(s);
    return r;
}

static Str os_endpoint(Os *os, Arena *a, Str statedir, Str name)
{
    if (hasnul(statedir) || hasnul(name)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return {};
    }
    // The directory as it is, so that each spelling of it names one
    // pipe, as on POSIX; as written while it does not exist
    Arena tmp  = *a;
    Str   real = os_realpath(os, &tmp, statedir);
    Str16 full = widepath(&tmp, real.len ? real : statedir);
    u64   h    = 0x100;
    for (iz i = 0; i < full.len; i++) {
        c16 c = full.data[i];
        c = c>='A' && c<='Z' ? (c16)(c + 32) : c=='/' ? (c16)'\\' : c;
        h ^= c;
        h *= 1111111111111111111u;
    }
    Str sid = usersid(&tmp);
    if (!sid.len) {
        return {};
    }
    Buf b(&tmp, 128 + sid.len + name.len);
    print(&b, "\\\\.\\pipe\\prospero-");
    print(&b, sid);
    putbyte(&b, '-');
    printhex(&b, h, 16);
    putbyte(&b, '-');
    print(&b, name);

    // Built behind the scratch, then moved down to the front
    Str r   = finish(&b);
    u8 *out = allocbytes(a, r.len);
    __builtin_memmove(out, r.data, (uz)r.len);
    return {out, r.len};
}

// A child's output pipe, as CreatePipe makes one (a named pipe of a
// name of its own, one instance, the default security), but read
// overlapped (outread), so that procreader can wait for output with a
// timeout, which an anonymous pipe cannot. The name is unguessable and
// its first instance is ours, or none is made; remote clients are
// refused where that exists (Vista on), and only this end can read.
// The child's end is an ordinary handle, as CreatePipe's write end.
static b32 outpipe(Os *os, Arena scratch, uz *r, uz *w)
{
    Buf b(&scratch, 96);
    print(&b, "\\\\.\\pipe\\prospero-out-");
    print(&b, (i64)GetCurrentProcessId());
    putbyte(&b, '-');
    printhex(&b, os_random(os), 16);
    c16 *name = towide(&scratch, finish(&b)).data;
    i32  open = PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE;
    uz   rh   = INVALID_HANDLE_VALUE;
    for (i32 mode = PIPE_REJECT_REMOTE_CLIENTS;; mode = 0) {
        rh = CreateNamedPipeW(name, open, mode, 1, 1<<16, 1<<16, 0, 0);
        if (rh!=INVALID_HANDLE_VALUE || !mode || GetLastError()!=ERROR_INVALID_PARAMETER) {
            break;  // else XP: without the Vista flag
        }
    }
    if (rh == INVALID_HANDLE_VALUE) {
        return 0;
    }
    uz wh = CreateFileW(name, GENERIC_WRITE|FILE_READ_ATTRIBUTES, 0, 0, OPEN_EXISTING,
                        FILE_ATTRIBUTE_NORMAL, 0);
    if (wh == INVALID_HANDLE_VALUE) {
        i32 err = GetLastError();
        CloseHandle(rh);
        SetLastError(err);
        return 0;
    }
    *r = rh;
    *w = wh;
    return 1;
}

// Read a child's output from its pipe (outpipe), waiting up to ms, -1
// for as long as it takes. Returns the bytes read, 0 at the end (the
// last writer gone), or -1 if ms passed first, the read still pending
// (*pending) for the next call to wait on again.
static i32 outread(uz pipe, Overlapped *ov, b32 *pending, u8 *buf, i32 len, i32 ms)
{
    if (!*pending) {
        if (!ReadFile(pipe, buf, len, 0, ov) && GetLastError()!=ERROR_IO_PENDING) {
            return 0;  // ERROR_BROKEN_PIPE
        }
        *pending = 1;
    }
    uz ev = ov->event ? ov->event : pipe;
    if (WaitForSingleObject(ev, ms<0 ? INFINITE : ms) == WAIT_TIMEOUT) {
        return -1;
    }
    *pending = 0;
    i32 n = 0;
    return GetOverlappedResult(pipe, ov, &n, 1) ? n : 0;
}

// A new instance of a listener's pipe, the first of its name or not.
static uz pipeinstance(Listener *l, b32 first)
{
    SecurityAttributes sa = {};
    sa.len        = sizeof(sa);
    sa.descriptor = l->sd;
    i32 open = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED |
               (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
    for (i32 mode = PIPE_REJECT_REMOTE_CLIENTS;; mode = 0) {
        uz h = CreateNamedPipeW(l->name, open, mode, PIPE_UNLIMITED_INSTANCES,
                                CONN_BUFLEN, CONN_BUFLEN, 0, &sa);
        if (h!=INVALID_HANDLE_VALUE || !mode || GetLastError()!=ERROR_INVALID_PARAMETER) {
            return h;  // else XP: without the Vista flag
        }
    }
}

// A port's sockets go before its lock.
static void listensocks(Listener *l)
{
    for (iz i = 0; i < countof(l->socks); i++) {
        if (l->socks[i]) {
            sockclose(l->socks[i]);
            l->socks[i] = 0;
        }
    }
}

static void listenrelease(Listener *l)
{
    if (!__atomic_sub_fetch(&l->refs, 1, __ATOMIC_ACQ_REL)) {
        listensocks(l);
        uz hs[] = {l->pipe, l->stop, l->ev, l->lock};
        closeall(hs, countof(hs));
        if (l->name) {
            LocalFree(l->sd);
            HeapFree(GetProcessHeap(), 0, l->name);
        }
        HeapFree(GetProcessHeap(), 0, l);
    }
}

static void listenthread(void *arg)
{
    Listener *l  = (Listener *)arg;
    Os        os = {};
    while (WaitForSingleObject(l->stop, 0) != WAIT_OBJECT_0) {
        if (l->pipe == INVALID_HANDLE_VALUE) {
            l->pipe = pipeinstance(l, 0);
            if (l->pipe == INVALID_HANDLE_VALUE) {
                WaitForSingleObject(l->stop, 100);  // until handles free up
                continue;
            }
        }
        Overlapped ov = {};
        ov.event = l->ev;
        ResetEvent(l->ev);
        b32 connected = ConnectNamedPipe(l->pipe, &ov);
        i32 err       = connected ? 0 : GetLastError();
        if (err == ERROR_IO_PENDING) {
            uz  hs[] = {l->ev, l->stop};
            i32 w    = WaitForMultipleObjects(2, hs, 0, INFINITE);
            i32 n    = 0;
            if (w != WAIT_OBJECT_0) {
                CancelIo(l->pipe);
                GetOverlappedResult(l->pipe, &ov, &n, 1);
                break;
            }
            connected = GetOverlappedResult(l->pipe, &ov, &n, 0);
        } else {
            connected = connected || err==ERROR_PIPE_CONNECTED;
        }
        if (!connected) {
            CloseHandle(l->pipe);  // a client that came and went
            l->pipe = INVALID_HANDLE_VALUE;
            continue;
        }

        // The next instance waits before this one goes
        uz h = l->pipe;
        l->pipe = pipeinstance(l, 0);
        newconn(&os, h, l->mbox, ++l->nextid, 1);
    }
    listenrelease(l);
}

// The loopback listeners (os_loopback, os_listenport) and connections
// (os_net) through Winsock, loaded at run time so that the engine imports
// no more than it did.
struct WsAddr {
    c16 family;
    c16 port;  // network order
    u32 addr;
    u8  zero[8];
};

struct WsAddr6 {
    c16 family;
    c16 port;
    u32 flow;
    u8  addr[16];
    u32 scope;
};

struct WsSet {
    u32 count;
    uz  socks[1];
};

struct WsTime {
    i32 sec;
    i32 usec;
};

struct WsEvents {  // WSANETWORKEVENTS
    i32 events;
    i32 errs[10];
};

struct WsInfo {  // ADDRINFOW
    i32     flags;
    i32     family;
    i32     type;
    i32     protocol;
    uz      len;
    c16    *canon;
    WsAddr *addr;
    WsInfo *next;
};

struct Winsock {
    i32 (__stdcall *startup)(c16, void *);
    uz  (__stdcall *socket)(i32, i32, i32);
    i32 (__stdcall *bind)(uz, void *, i32);
    i32 (__stdcall *listen)(uz, i32);
    i32 (__stdcall *getsockname)(uz, WsAddr *, i32 *);
    i32 (__stdcall *getpeername)(uz, WsAddr *, i32 *);
    i32 (__stdcall *select)(i32, WsSet *, WsSet *, WsSet *, WsTime *);
    uz  (__stdcall *accept)(uz, WsAddr *, i32 *);
    i32 (__stdcall *recv)(uz, u8 *, i32, i32);
    i32 (__stdcall *send)(uz, u8 *, i32, i32);
    i32 (__stdcall *closesocket)(uz);
    i32 (__stdcall *shutdown)(uz, i32);
    i32 (__stdcall *setsockopt)(uz, i32, i32, void *, i32);
    i32 (__stdcall *ioctlsocket)(uz, i32, u32 *);
    i32 (__stdcall *eventselect)(uz, uz, i32);
    i32 (__stdcall *ioctl)(uz, u32, void *, i32, void *, i32, i32 *, void *, void *);
    i32 (__stdcall *connect)(uz, WsAddr *, i32);
    i32 (__stdcall *enumevents)(uz, uz, WsEvents *);
    i32 (__stdcall *getaddrinfo)(c16 *, c16 *, WsInfo *, WsInfo **);
    void (__stdcall *freeaddrinfo)(WsInfo *);
};

enum : i32 {
    WSAEACCES            = 10013,
    WSAEWOULDBLOCK       = 10035,
    WSAEPROTONOSUPPORT   = 10043,
    WSAESOCKTNOSUPPORT   = 10044,
    WSAEAFNOSUPPORT      = 10047,
    WSAEADDRINUSE        = 10048,
    WSAEADDRNOTAVAIL     = 10049,
    WSAENETUNREACH       = 10051,
    WSAHOST_NOT_FOUND    = 11001,
    WS_AF_INET           = 2,
    WS_AF_INET6          = 23,
    WS_SD_SEND           = 1,
    WS_SOL_SOCKET        = 0xffff,
    WS_IPPROTO_TCP       = 6,
    WS_TCP_NODELAY       = 1,
    WS_EXCLUSIVEADDRUSE  = ~4,
    WS_FD_READ           = 1,
    WS_FD_WRITE          = 2,
    WS_FD_ACCEPT         = 8,
    WS_FD_CONNECT        = 16,
    WS_FD_CLOSE          = 32,
    WS_KEEPALIVE         = (i32)0x98000004,  // SIO_KEEPALIVE_VALS
    WS_FIONBIO           = (i32)0x8004667e,
    WS_ACQUIREPORT       = (i32)0x98000064,  // SIO_ACQUIRE_PORT_RESERVATION
    WS_ASSOCIATEPORT     = (i32)0x98000066,  // SIO_ASSOCIATE_PORT_RESERVATION
};

// From any thread: two at once here at first load the same twice.
static Winsock *winsock()
{
    static Winsock ws;
    static i32     state;  // 0 unknown, 1 ready, -1 missing
    i32 r = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
    if (!r) {
        uz      dll = LoadLibraryW((c16 *)u"ws2_32.dll");
        u8      data[1024];
        Winsock got = {};
        void  **f   = (void **)&got;
        static char const *const names[] = {
            "WSAStartup", "socket", "bind", "listen", "getsockname",
            "getpeername", "select", "accept", "recv", "send", "closesocket",
            "shutdown", "setsockopt", "ioctlsocket", "WSAEventSelect",
            "WSAIoctl", "connect", "WSAEnumNetworkEvents", "GetAddrInfoW",
            "FreeAddrInfoW",
        };
        static_assert(sizeof(Winsock) == countof(names)*sizeof(void *));
        r = dll ? 1 : -1;
        for (iz i = 0; r==1 && i < countof(names); i++) {
            f[i] = GetProcAddress(dll, (char *)names[i]);
            r    = f[i] ? 1 : -1;
        }
        r  = r==1 && !got.startup(0x0202, data) ? 1 : -1;
        ws = got;
        __atomic_store_n(&state, r, __ATOMIC_RELEASE);
    }
    return r==1 ? &ws : 0;
}

static void sockclose(uz sock)
{
    i32 err = GetLastError();
    winsock()->closesocket(sock);
    SetLastError(err);
}

// End the output of a socket, whose peer reads it to there.
static void sockfinish(uz sock)
{
    winsock()->shutdown(sock, WS_SD_SEND);
}

// A socket can be bound to it, then.
static b32 os_addrours(Os *, u32 addr)
{
    Winsock *ws = winsock();
    WsAddr   sa = {WS_AF_INET, 0, __builtin_bswap32(addr), {}};
    uz       s  = ws ? ws->socket(WS_AF_INET, 2, 0) : (uz)-1;  // SOCK_DGRAM
    if (s == (uz)-1) {
        return 1;
    }
    b32 r = !ws->bind(s, &sa, sizeof(sa)) || GetLastError()!=WSAEADDRNOTAVAIL;
    sockclose(s);
    return r;
}

static u32 os_connfar(Os *os, Conn *c)
{
    Winsock *ws = winsock();
    WsAddr6  at = {}, by = {};  // room for either
    WsAddr  *a  = (WsAddr *)&at;
    WsAddr  *b  = (WsAddr *)&by;
    i32      n  = sizeof(at);
    i32      m  = sizeof(by);
    if (!c->port || ws->getsockname(c->h, a, &n) || a->family!=WS_AF_INET ||
            ws->getpeername(c->h, b, &m) || b->family!=WS_AF_INET ||
            (a->addr&0xff)==127 || (b->addr&0xff)==127) {
        return 0;
    }
    b32 far = GetEnvironmentVariableW((c16 *)u"PROSPERO_TEST_PHONE_FAR", 0, 0) ||
              !os_addrours(os, __builtin_bswap32(b->addr));
    return far ? __builtin_bswap32(b->addr) : 0;
}

static u32 os_lanaddr(Os *)
{
    Winsock *ws = winsock();
    WsAddr   sa = {WS_AF_INET, 0x0900, 0x010200c0, {}};  // 192.0.2.1, nobody's: UDP
                                                         // sends nothing as it connects
    i32      n  = sizeof(sa);
    uz       s  = ws ? ws->socket(WS_AF_INET, 2, 0) : (uz)-1;  // SOCK_DGRAM
    if (s == (uz)-1) {
        return 0;
    }
    b32 ok    = !ws->connect(s, &sa, sizeof(sa)) && !ws->getsockname(s, &sa, &n);
    u32 route = ok ? __builtin_bswap32(sa.addr) : 0;

    // The networks it is on, but for a VPN's (point to point)
    struct {
        u32    flags;
        WsAddr addr;       // each of these in the room of an IPv6 one,
        u8     pad[8];     // 24 bytes
        u8     others[48];
    } list[16];
    static_assert(sizeof(list[0]) == 76);
    i32 size  = 0;
    u32 first = 0;
    b32 there = 0;
    ws->ioctl(s, 0x4004747f, 0, 0, list, sizeof(list), &size, 0, 0);  // SIO_GET_INTERFACE_LIST
    for (i32 i = 0; i < size/(i32)sizeof(list[0]); i++) {
        u32 addr = __builtin_bswap32(list[i].addr.addr);
        if ((list[i].flags&13)==1 && addr && addr>>16!=0xa9fe) {  // up, and no loopback
            first  = first ? first : addr;
            there |= addr == route;
        }
    }
    sockclose(s);
    return there || !first ? route : first;
}

// Take the connection that waits at a socket of a port's listener, if
// one does. Returns 0 if there is no room for it.
static b32 porttake(Listener *l, Os *os, uz sock)
{
    if (__atomic_load_n(&portconns, __ATOMIC_RELAXED) >= l->most) {
        return 0;
    }
    Winsock *ws = winsock();
    uz       s  = ws->accept(sock, 0, 0);
    if (s == (uz)-1) {
        if (GetLastError() != WSAEWOULDBLOCK) {
            WaitForSingleObject(l->stop, 100);  // until handles free up
            SetEvent(l->ev);
        }
        return 1;
    }
    // It begins as the listener's socket is: not waiting, with its event
    u32 off = 0;
    i32 one = 1;  // each line goes as it comes, without waiting for more
    SetHandleInformation(s, HANDLE_FLAG_INHERIT, 0);
    ws->eventselect(s, 0, 0);
    ws->ioctlsocket(s, WS_FIONBIO, &off);
    ws->setsockopt(s, WS_IPPROTO_TCP, WS_TCP_NODELAY, &one, sizeof(one));
    newconn(os, s, l->mbox, ++l->nextid, 1, l);
    return 1;
}

static uz  portsocket(i32 family, i32 port, u64 token, u32 v4addr);
static b32 portused(i32 port, b32 elsewhere = 0, b32 own = 0);

static b32 portlisten(Listener *l, uz sock)
{
    return !winsock()->eventselect(sock, l->ev, WS_FD_ACCEPT) && !winsock()->listen(sock, 64);
}

// Follow the address at which a port's listener is for others, as this
// computer's networks come and go. A connection of its own that is still
// there may be in the way for a while.
static void portlook(Listener *l, Os *os)
{
    b32 here = os_addrours(os, l->at);
    if (l->socks[3] && !here) {
        sockclose(l->socks[3]);
        l->socks[3] = 0;
    } else if (!l->socks[3] && here) {
        uz  sock = portsocket(WS_AF_INET, l->port, l->token, l->at);
        i32 err  = sock ? 0 : GetLastError();
        if (sock && portlisten(l, sock)) {
            l->socks[3] = sock;
        } else if (sock) {
            sockclose(sock);
        } else if ((err==WSAEADDRINUSE || err==WSAEACCES) && portused(l->port, 1, 0) &&
                   !__atomic_exchange_n(&l->used, 1, __ATOMIC_RELAXED)) {
            mailpoke(l->mbox);
        }
    }
}

static b32 os_listenused(Os *, Listener *l)
{
    return __atomic_load_n(&l->used, __ATOMIC_RELAXED);
}

// A port's listener (os_listenport): each connection that comes to one of
// its sockets sets the event, as does accept while more wait there.
static void portthread(void *arg)
{
    Listener *l  = (Listener *)arg;
    Os        os = {};
    b32       looks  = l->at && l->at!=LISTEN_ANY;
    u32       lookat = GetTickCount();
    for (;;) {
        if (looks && (i32)(GetTickCount()-lookat)>=0) {
            portlook(l, &os);
            lookat = GetTickCount() + 5000;
        }
        uz  hs[] = {l->stop, l->ev};
        i32 w    = WaitForMultipleObjects(2, hs, 0, looks ? 5000 : INFINITE);
        if (w == WAIT_TIMEOUT) {
            continue;
        } else if (w != WAIT_OBJECT_0+1) {
            break;
        }
        ResetEvent(l->ev);
        b32 room = 1;
        for (iz i = 0; i < countof(l->socks); i++) {
            room = room && (i==2 || !l->socks[i] || porttake(l, &os, l->socks[i]));
        }
        if (!room) {
            SetEvent(l->ev);
            WaitForSingleObject(l->stop, 20);  // until one is freed
        }
    }
    listensocks(l);
    listenrelease(l);
}

static c16 netport(i32 port)
{
    return (c16)((port&0xff)<<8 | (port>>8&0xff));
}

// A socket that holds a port at every address for as long as it is open
// (Vista and later): only one with its token is bound to it from then on.
// That is refused, and there is no token, if another is at any of them,
// or if the port is reserved already. Returns 0 on failure.
static uz portreserve(i32 port, u64 *token, b32 *refused)
{
    struct {
        c16 start;
        c16 count;
        u64 token;
    } r = {netport(port), 1, 0};
    *token = 0;
    Winsock *ws   = winsock();
    uz       sock = ws ? ws->socket(WS_AF_INET6, 1, WS_IPPROTO_TCP) : 0;  // SOCK_STREAM
    if (sock == (uz)-1) {
        sock = ws->socket(WS_AF_INET, 1, WS_IPPROTO_TCP);
    }
    if (!sock || sock==(uz)-1) {
        return 0;
    }
    SetHandleInformation(sock, HANDLE_FLAG_INHERIT, 0);
    i32 n   = 0;
    i32 err = ws->ioctl(sock, (u32)WS_ACQUIREPORT, &r, 4, &r, sizeof(r), &n, 0, 0)
            ? GetLastError() : 0;
    *refused = err==WSAEADDRINUSE || err==WSAEACCES;
    *token   = err ? 0 : r.token;
    return sock;
}

// Whether another program, or this one too (own), listens on a port of
// this computer's own addresses, or has a connection there: one that it
// took while the port was free, say, which somebody goes on using. Or
// with elsewhere, whether that is so at its other addresses.
static b32 portused(i32 port, b32 elsewhere, b32 own)
{
    using Table = u32 (__stdcall *)(void *, u32 *, b32, u32, i32, u32);
    uz    dll   = LoadLibraryW((c16 *)u"iphlpapi.dll");
    Table table = (Table)(dll ? GetProcAddress(dll, (char *)"GetExtendedTcpTable") : 0);
    b32   used  = 0;
    for (i32 six = 0; table && six < 2; six++) {
        u32 size = 1<<16;
        u8 *data = 0;
        u32 err  = ERROR_INSUFFICIENT_BUFFER;
        for (i32 i = 0; err==ERROR_INSUFFICIENT_BUFFER && i < 8; i++) {
            if (data) {
                HeapFree(GetProcessHeap(), 0, data);
            }
            size += size/2;  // more may come meanwhile
            data  = (u8 *)HeapAlloc(GetProcessHeap(), 0, size);
            err   = data ? table(data, &size, 0, six ? WS_AF_INET6 : WS_AF_INET, 5, 0) : 1;
        }
        // Rows of i32s: state, address, port, their peer's, process, or
        // an address of four, scope, port, the peer's six, state, process
        i32 *v   = (i32 *)data;
        i32  row = six ? 14 : 6;
        for (i32 i = 0; !err && i < v[0]; i++) {
            i32 *r     = v + 1 + (iz)i*row;
            i32  state = r[six ? 12 : 0];
            i32  zero  = six ? r[0]|r[1]|r[2] : 0;
            u32  addr  = (u32)r[six ? 3 : 0];
            b32  here  = six ? !zero && (!addr || addr==0x01000000)  // ::, ::1
                             : !r[1] || (r[1]&0xff)==127;
            used |= here!=elsewhere && (c16)r[six ? 5 : 2]==netport(port) &&
                    state>=2 && state<=5 &&  // LISTEN to ESTABLISHED
                    (own || r[row-1]!=GetCurrentProcessId());
        }
        if (data) {
            HeapFree(GetProcessHeap(), 0, data);
        }
    }
    return used;
}

// A socket bound to a port of 127.0.0.1 (or v4addr), or of ::1, or 0.
static uz portsocket(i32 family, i32 port, u64 token, u32 v4addr)
{
    Winsock *ws = winsock();
    WsAddr   v4 = {WS_AF_INET, netport(port), __builtin_bswap32(v4addr), {}};
    WsAddr6  v6 = {WS_AF_INET6, netport(port), 0, {}, 0};
    v6.addr[15] = 1;
    b32   six = family == WS_AF_INET6;
    void *sa  = six ? (void *)&v6 : (void *)&v4;
    i32   len = six ? (i32)sizeof(v6) : (i32)sizeof(v4);

    uz sock = ws->socket(family, 1, WS_IPPROTO_TCP);  // SOCK_STREAM
    if (sock == (uz)-1) {
        return 0;
    }
    SetHandleInformation(sock, HANDLE_FLAG_INHERIT, 0);
    // Without this another program could take the port over (SO_REUSEADDR).
    // Early XPs keep it for administrators.
    i32 one = 1;
    i32 n   = 0;
    ws->setsockopt(sock, WS_SOL_SOCKET, WS_EXCLUSIVEADDRUSE, &one, sizeof(one));
    if ((token && ws->ioctl(sock, (u32)WS_ASSOCIATEPORT, &token, sizeof(token), 0, 0, &n, 0, 0)) ||
            ws->bind(sock, sa, len)) {
        sockclose(sock);
        return 0;
    }
    return sock;
}

static Listener *os_listenport(Os *os, i32 port, iz lock, Mailbox *mbox, u64 first, i32 most,
                               b32 *used, u32 addr)
{
    *used = 0;
    Listener *l = (Listener *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(Listener));
    if (!l) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    l->refs   = 1;
    l->mbox   = mbox;
    l->nextid = first;
    l->most   = most;
    l->stop   = CreateEventW(0, 1, 0, 0);
    l->ev     = CreateEventW(0, 1, 0, 0);
    u64 token   = 0;
    b32 refused = 0;
    b32 ok      = l->stop && l->ev && (l->socks[2] = portreserve(port, &token, &refused));
    for (i32 i = 0; ok && i < 2; i++) {
        l->socks[i] = portsocket(i ? WS_AF_INET6 : WS_AF_INET, port, token,
                                 addr==LISTEN_ANY ? 0 : 0x7f000001);
        i32 err = l->socks[i] ? 0 : GetLastError();
        ok = !err || (i && (err==WSAEAFNOSUPPORT || err==WSAEPROTONOSUPPORT ||
                            err==WSAESOCKTNOSUPPORT || err==WSAEADDRNOTAVAIL));  // no IPv6 here
    }
    if (ok && addr && addr!=LISTEN_ANY &&
            (first || !GetEnvironmentVariableW((c16 *)u"PROSPERO_TEST_LISTEN_LATE", 0, 0))) {
        l->socks[3] = portsocket(WS_AF_INET, port, token, addr);
        ok          = l->socks[3] || GetLastError()==WSAEADDRNOTAVAIL;  // it may come (portlook)
    }
    // Without the reservation these aren't enough: as they close, one
    // that has the port at every address gets what is sent to them. Who is
    // at another address alone gets nothing (it may be the user's own front
    // end), and where nobody shows, a socket has it that doesn't listen yet.
    if (ok && (refused || portused(port))) {
        b32 here = portused(port) || !portused(port, 1);
        SetLastError(here ? (i32)WSAEADDRINUSE : (i32)ERROR_PORTELSEWHERE);
        ok = 0;
    }
    for (i32 i = 0; ok && i < countof(l->socks); i++) {
        ok = i==2 || !l->socks[i] || portlisten(l, l->socks[i]);
    }
    if (!ok) {
        // Access is denied where another program has it for good, at every
        // address, and where Windows keeps the port for itself
        i32 err = GetLastError();
        *used = err==WSAEADDRINUSE || (err==WSAEACCES && portused(port, 0, 1));
        listenrelease(l);
        SetLastError(err);
        return 0;
    }
    l->refs  = 2;
    l->port  = port;
    l->at    = addr;
    l->token = token;
    if (!os_thread(os, portthread, l)) {
        l->refs = 1;
        listenrelease(l);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    l->lock = lock>=0 ? (uz)lock : 0;  // looked at only once this reference is gone too
    return l;
}

struct Loopback {
    Os      *os;
    uz       sock;
    Mailbox *mbox;
    u32      type;
    u64      id;
    i64      by;  // ticks
    iz       pathlen;
    u8       path[256];
};

// Wait up to ms for a socket to be readable.
static b32 wsready(Winsock *ws, uz sock, i64 ms)
{
    WsSet  set = {1, {sock}};
    WsTime t   = {(i32)(ms/1000), (i32)(ms%1000*1000)};
    return ws->select(0, &set, 0, 0, &t) > 0;
}

static void loopthread(void *arg)
{
    Loopback *l      = (Loopback *)arg;
    Winsock  *ws     = winsock();
    Str       target = {};
    u8        buf[1<<13];
    while (!target.data) {
        i64 left = (l->by - os_ticks(l->os)) / 1000;
        if (left<=0 || !wsready(ws, l->sock, left)) {
            break;
        }
        uz c = ws->accept(l->sock, 0, 0);
        if (c == (uz)-1) {
            continue;
        }
        iz len = 0;
        while (len<(iz)sizeof(buf) && wsready(ws, c, 5000)) {
            i32 n = ws->recv(c, buf+len, (i32)(sizeof(buf)-(uz)len), 0);
            if (n <= 0) {
                break;
            }
            len += n;
            if (find(Str{buf, len}, "\r\n\r\n") >= 0) {
                break;
            }
        }
        Str t   = loopbacktarget(Str{buf, len}, Str{l->path, l->pathlen});
        Str ans = t.data ? loopbackpage : loopbackmissing;
        ws->send(c, ans.data, (i32)ans.len, 0);
        ws->closesocket(c);
        target = t;
    }
    ws->closesocket(l->sock);
    mailpost(l->mbox, l->type, l->id, target.data ? target : Str{}, 1);
    HeapFree(GetProcessHeap(), 0, l);
}

static b32 os_loopback(Os *os, Mailbox *mbox, u32 type, u64 id, i32 ms, Str path, i32 *port)
{
    Winsock *ws = winsock();
    if (!ws || path.len>(iz)sizeof(Loopback::path)) {
        return 0;
    }
    uz sock = ws->socket(2, 1, 6);  // AF_INET, SOCK_STREAM, IPPROTO_TCP
    if (sock == (uz)-1) {
        return 0;
    }
    SetHandleInformation(sock, HANDLE_FLAG_INHERIT, 0);
    WsAddr    sa  = {};
    i32       len = sizeof(sa);
    Loopback *l   = 0;
    sa.family = 2;
    sa.addr   = 0x0100007f;  // 127.0.0.1, in network order
    sa.port   = (c16)((*port&0xff)<<8 | (*port>>8&0xff));
    if (ws->bind(sock, &sa, sizeof(sa)) || ws->listen(sock, 4) ||
            ws->getsockname(sock, &sa, &len) ||
            !(l = (Loopback *)HeapAlloc(GetProcessHeap(), 0, sizeof(Loopback)))) {
        ws->closesocket(sock);
        return 0;
    }
    l->os   = os;
    l->sock = sock;
    l->mbox = mbox;
    l->type = type;
    l->id   = id;
    l->by   = os_ticks(os) + (i64)ms*1000;
    l->pathlen = path.len;
    copybytes(l->path, path.data, path.len);
    if (!os_thread(os, loopthread, l)) {
        ws->closesocket(sock);
        HeapFree(GetProcessHeap(), 0, l);
        return 0;
    }
    *port = (i32)((sa.port&0xff)<<8 | sa.port>>8);
    return 1;
}

static Listener *os_listen(Os *os, Arena scratch, Str endpoint, Mailbox *mbox)
{
    if (hasnul(endpoint)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    Str sid = usersid(&scratch);
    if (!sid.len) {
        return 0;
    }
    Buf sddl(&scratch, 128 + 2*sid.len);
    print(&sddl, "O:");
    print(&sddl, sid);
    print(&sddl, "D:P(A;;GA;;;");
    print(&sddl, sid);
    print(&sddl, ")");
    void *sd = 0;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            towide(&scratch, finish(&sddl)).data, 1, &sd, 0)) {
        return 0;
    }

    uz        heap = GetProcessHeap();
    Listener *l    = (Listener *)HeapAlloc(heap, HEAP_ZERO_MEMORY, sizeof(Listener));
    Str16     name = towide(&scratch, endpoint);
    c16      *copy = (c16 *)HeapAlloc(heap, 0, (name.len+1)*(iz)sizeof(c16));
    if (!l || !copy) {
        if (l) HeapFree(heap, 0, l);
        if (copy) HeapFree(heap, 0, copy);
        LocalFree(sd);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    copybytes(copy, name.data, (name.len+1)*(iz)sizeof(c16));
    l->refs   = 1;
    l->name   = copy;
    l->sd     = sd;
    l->mbox   = mbox;
    l->stop   = CreateEventW(0, 1, 0, 0);
    l->ev     = CreateEventW(0, 1, 0, 0);
    l->pipe   = pipeinstance(l, 1);  // fails if another process has it
    if (l->pipe==INVALID_HANDLE_VALUE || !l->stop || !l->ev) {
        i32 err = GetLastError();
        listenrelease(l);
        b32 taken = err==ERROR_ACCESS_DENIED || err==ERROR_PIPE_BUSY;
        SetLastError(taken ? ERROR_PIPETAKEN : err);
        return 0;
    }
    l->refs = 2;
    if (!os_thread(os, listenthread, l)) {
        l->refs = 1;
        listenrelease(l);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    return l;
}

static void os_unlisten(Os *, Listener *l)
{
    SetEvent(l->stop);
    listenrelease(l);
}

// Whether this user owns the pipe whose client end is h.
static b32 pipemine(Arena scratch, uz h)
{
    void *owner = 0;
    void *sd    = 0;
    if (GetSecurityInfo(h, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION,
                        &owner, 0, 0, 0, &sd)) {
        return 0;
    }
    void *sid = tokenuser(&scratch);
    b32   r   = owner && sid && EqualSid(owner, sid);
    LocalFree(sd);
    return r;
}

// Open the client end of a pipe of this user's, waiting a moment while
// every instance is busy. INVALID_HANDLE_VALUE if nobody listens, or if
// another user does (ERROR_PIPEOWNER).
static uz pipeopen(Arena scratch, Str endpoint)
{
    if (hasnul(endpoint)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    c16 *name = towide(&scratch, endpoint).data;
    for (i32 tries = 0;; tries++) {
        uz h = CreateFileW(name, GENERIC_READ|GENERIC_WRITE, 0, 0, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|
                           SECURITY_IDENTIFICATION, 0);
        if (h!=INVALID_HANDLE_VALUE && !pipemine(scratch, h)) {
            CloseHandle(h);
            SetLastError(ERROR_PIPEOWNER);
            return INVALID_HANDLE_VALUE;
        } else if (h!=INVALID_HANDLE_VALUE || GetLastError()!=ERROR_PIPE_BUSY || tries==20) {
            return h;
        }
        WaitNamedPipeW(name, 250);
    }
}

static Conn *os_connect(Os *os, Arena scratch, Str endpoint, Mailbox *mbox, u64 id)
{
    uz h = pipeopen(scratch, endpoint);
    return h==INVALID_HANDLE_VALUE ? 0 : newconn(os, h, mbox, id, 0);
}

static b32 os_listening(Os *, Arena scratch, Str endpoint)
{
    uz h = pipeopen(scratch, endpoint);
    if (h == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_PIPE_BUSY;
    }
    CloseHandle(h);
    return 1;
}

static i32 os_pid(Os *)
{
    return GetCurrentProcessId();
}

static b32 os_pidalive(Os *, i32 pid)
{
    uz h = pid>0 ? OpenProcess(SYNCHRONIZE, 0, pid) : 0;
    if (!h) {
        return 0;
    }
    b32 alive = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return alive;
}

#if PROSPERO_GUI
static void guiconsole(Os *);
#endif

// A GUI launch goes to gui_main without guiconsole: asked, this attaches
// to the parent's console as guiconsole does, for the launch's messages
static b32 os_fromterminal(Os *os)
{
    #if PROSPERO_GUI
    guiconsole(os);
    #endif
    return os->fromconsole;
}

static Str os_hostname(Os *, Arena *a)
{
    enum { ComputerNameDnsHostname = 1 };
    c16 buf[256];
    u32 len = countof(buf);
    if (!GetComputerNameExW(ComputerNameDnsHostname, buf, &len)) {
        return {};
    }
    return fromwide(a, buf, (iz)len);
}

// Where the console's handler, which has no context of its own, posts.
static Mailbox *quitbox;
static u32      quittype;

static b32 __stdcall quithandler(u32 type)
{
    if (type==CTRL_C_EVENT || type==CTRL_BREAK_EVENT || type==CTRL_CLOSE_EVENT) {
        mailpost(quitbox, quittype, 0, {}, 1);
        if (type == CTRL_CLOSE_EVENT) {
            Sleep(5000);  // the process ends when this returns
        }
        return 1;
    }
    return 0;
}

static b32 os_onquit(Os *, Mailbox *mb, u32 type)
{
    quitbox  = mb;
    quittype = type;
    return SetConsoleCtrlHandler((uz)quithandler, 1);
}

static i32 os_responsible(Os *, i32)
{
    return 0;  // no such thing here
}


// Trees, copies and temporary directories (M8)

W32(b32,    CopyFileW(c16 *, c16 *, b32));
W32(u32,    GetTempPathW(u32, c16 *));
W32(b32,    SetFileAttributesW(c16 *, i32));

enum : i32 {
    RM_TRIES                = 20,  // sharing violations, 10 ms apart
};

// Delete a file or remove an empty directory (dir) by its extended path,
// a reparse point itself rather than its target, with the read-only
// attribute cleared if it stops that, and retried while another process
// has it open without delete sharing, as a scanner may for a moment, or
// while a directory still lists entries whose deletion is pending.
// Gone already counts as done.
static b32 rmentry(c16 *p, b32 dir, b32 readonly)
{
    for (i32 n = 0; n < RM_TRIES; n++) {
        if (dir ? RemoveDirectoryW(p) : DeleteFileW(p)) {
            return 1;
        }
        i32 err = GetLastError();
        if (notfound(err)) {
            return 1;
        } else if (err==ERROR_ACCESS_DENIED && readonly) {
            SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
            readonly = 0;
            continue;
        } else if (err!=ERROR_SHARING_VIOLATION && err!=ERROR_ACCESS_DENIED &&
                   err!=ERROR_DIR_NOT_EMPTY) {
            return 0;
        }
        Sleep(10);
    }
    return 0;
}

// A directory's extended path with "\name" or "\*" after it.
static c16 *rmchild(Arena *a, Str16 dir, c16 *name, iz len)
{
    c16 *p = alloc<c16>(a, dir.len+len+2);
    copybytes(p, dir.data, dir.len*(iz)sizeof(c16));
    iz n = dir.len;
    if (!n || p[n-1]!='\\') {
        p[n++] = '\\';
    }
    copybytes(p+n, name, len*(iz)sizeof(c16));
    return p;
}

// Depth first with a stack of its own. The directory listing tells each
// entry's attributes without following anything, and every reparse point
// (a symlink, a junction, a mount point) is removed as the entry it is,
// never entered: RemoveDirectoryW and DeleteFileW act on the point.
static b32 os_removetree(Os *, Arena scratch, Str path)
{
    if (!path.len || hasnul(path)) {
        return 0;
    }
    Str16 root = widepath(&scratch, path);
    i32   attr = GetFileAttributesW(root.data);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        return notfound(GetLastError());
    }
    b32 ro = !!(attr & FILE_ATTRIBUTE_READONLY);
    if (attr&FILE_ATTRIBUTE_REPARSE_POINT || !(attr&FILE_ATTRIBUTE_DIRECTORY)) {
        return rmentry(root.data, !!(attr & FILE_ATTRIBUTE_DIRECTORY), ro);
    }

    // Each directory is listed when it comes to the top, and removed
    // when it comes there again with its subdirectories done
    struct RmDir {
        Str16 path;
        b32   listed;
        b32   readonly;
    };
    b32          ok    = 1;
    Slice<RmDir> stack = {};
    RmDir        top   = {root, 0, ro};
    stack = push(&scratch, stack, top);
    while (stack.len) {
        RmDir d = stack[stack.len-1];
        if (d.listed) {
            stack.len--;
            ok &= rmentry(d.path.data, 1, d.readonly);
            continue;
        }
        stack[stack.len-1].listed = 1;
        c16     *pat = rmchild(&scratch, d.path, (c16 *)u"*", 1);
        FindData fd  = {};
        uz       h   = FindFirstFileExW(pat, FindExInfoStandard, &fd,
                                        FindExSearchNameMatch, 0, 0);
        if (h == INVALID_HANDLE_VALUE) {
            ok &= notfound(GetLastError());
            continue;
        }
        do {
            c16 *name = fd.name;
            if (name[0]=='.' && (!name[1] || (name[1]=='.' && !name[2]))) {
                continue;
            }
            iz len = 0;
            for (; len<countof(fd.name) && name[len]; len++) {}
            c16 *p    = rmchild(&scratch, d.path, name, len);
            b32  isd  = !!(fd.attr & FILE_ATTRIBUTE_DIRECTORY);
            b32  rdo  = !!(fd.attr & FILE_ATTRIBUTE_READONLY);
            if (fd.attr&FILE_ATTRIBUTE_REPARSE_POINT || !isd) {
                ok &= rmentry(p, isd, rdo);
            } else {
                // As rmchild joined it: a separator only if none ended it
                b32   sep = !d.path.len || d.path.data[d.path.len-1]!='\\';
                iz    n   = d.path.len + sep + len;
                RmDir sub = {{p, n}, 0, rdo};
                stack = push(&scratch, stack, sub);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return ok;
}

static b32 os_copyfile(Os *, Arena scratch, Str from, Str to)
{
    if (hasnul(from) || hasnul(to)) {
        return 0;
    }
    c16 *src = widepath(&scratch, from).data;
    c16 *dst = widepath(&scratch, to).data;
    i32  attr = GetFileAttributesW(src);
    if (attr==INVALID_FILE_ATTRIBUTES ||
            attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) {
        return 0;
    }
    return CopyFileW(src, dst, 1);
}

// GetTempPathW's directory, without its trailing backslash, or null.
static Str temppath(Arena *a)
{
    c16 buf[264];  // MAX_PATH+1 at most, by its documentation
    u32 len = GetTempPathW(countof(buf), buf);
    if (!len || len>=countof(buf)) {
        return {};
    }
    for (; len>3 && (buf[len-1]=='\\' || buf[len-1]=='/'); len--) {}
    return fromwide(a, buf, len);
}

static Str os_scratchdir(Os *, Arena *a)
{
    Arena save = *a;
    Str   tmp  = temppath(a);
    if (!tmp.len) {
        *a = save;
        return {};
    }
    Str   dir     = concat(a, tmp, "\\prospero");
    Arena scratch = *a;
    c16  *p       = widepath(&scratch, dir).data;
    i32   attr    = CreateDirectoryW(p, 0) ? 0 : GetFileAttributesW(p);
    if (attr && (attr==INVALID_FILE_ATTRIBUTES || !(attr&FILE_ATTRIBUTE_DIRECTORY) ||
                 attr&FILE_ATTRIBUTE_REPARSE_POINT)) {
        *a = save;
        return {};
    }
    return dir;
}

static Slice<Str> os_tempdirs(Os *, Arena *a)
{
    Slice<Str> r   = {};
    Str        tmp = temppath(a);
    return tmp.len ? push(a, r, tmp) : r;
}

// No console, a process group of its own, and out of this process's job,
// unless the job forbids that (ERROR_ACCESS_DENIED), as an ssh session's
// may: then in the job, attached. Its standard handles are inheritable
// only inside the spawn lock, as for os_spawn, and from Vista on they
// are all it inherits (PROC_THREAD_ATTRIBUTE_HANDLE_LIST): an ssh
// session hands its programs inheritable handles besides their standard
// ones, and a host holding any of them would hold the session open for
// as long as it runs. On XP it inherits those, but not this process's
// standard handles.
static Detached os_detach(Os *os, Arena scratch, Slice<Str> argv, Str cwd, Str errpath)
{
    Detached r = {};
    if (!argv.len || hasnul(cwd) || hasnul(errpath)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return r;
    }
    Str exe = os_exepath(os, &scratch);
    if (exe.len) {
        Slice<Str> args = {};
        args = push(&scratch, args, exe);  // this executable, whatever argv[0]
        for (iz i = 1; i < argv.len; i++) {
            args = push(&scratch, args, argv[i]);
        }
        argv = args;
    }
    c16 *cmd = towide(&scratch, quoteargv(&scratch, argv)).data;
    c16 *dir = towide(&scratch, cwd).data;
    uz   nul = CreateFileW((c16 *)u"NUL", GENERIC_READ|GENERIC_WRITE, FILE_SHARE_ALL,
                           0, OPEN_EXISTING, 0, 0);
    uz   err = CreateFileW(widepath(&scratch, errpath).data, FILE_APPEND_DATA|SYNCHRONIZE,
                           FILE_SHARE_ALL, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (nul == INVALID_HANDLE_VALUE) {
        if (err != INVALID_HANDLE_VALUE) CloseHandle(err);
        return r;
    }
    err = err!=INVALID_HANDLE_VALUE ? err : nul;

    ProcessInfo   pi  = {};
    StartupInfoEx six = {};
    StartupInfo  *si  = &six.si;
    si->cb     = sizeof(*si);
    si->flags  = STARTF_USESTDHANDLES;
    si->input  = nul;
    si->output = nul;
    si->error  = err;
    i32 flags = CREATE_NEW_PROCESS_GROUP;
    flags |= DETACHED_PROCESS;
    flags |= CREATE_BREAKAWAY_FROM_JOB;

    uz          k32    = GetModuleHandleW((c16 *)u"kernel32.dll");
    InitAttrs   init   = (InitAttrs)
        GetProcAddress(k32, (char *)"InitializeProcThreadAttributeList");
    UpdateAttr  update = (UpdateAttr)
        GetProcAddress(k32, (char *)"UpdateProcThreadAttribute");
    DeleteAttrs del    = (DeleteAttrs)
        GetProcAddress(k32, (char *)"DeleteProcThreadAttributeList");
    uz          list[] = {nul, err};
    uz          size   = 0;
    if (init && update && del && !init(0, 1, 0, &size) && size) {
        void *attrs = alloc<uz>(&scratch, (iz)(size/sizeof(uz) + 1));
        if (init(attrs, 1, 0, &size)) {
            uz n = err!=nul ? 2 : 1;
            if (update(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, list,
                       n*sizeof(uz), 0, 0)) {
                six.attrs = attrs;
                si->cb    = sizeof(six);
                flags    |= EXTENDED_STARTUPINFO_PRESENT;
            } else {
                del(attrs);
            }
        }
    }

    EnterCriticalSection(&os->spawn);
    for (i32 fd = 0; fd < 3; fd++) {
        // This process's own, an ssh session's pipes perhaps, which an
        // heir would hold open, and the session with them, for good
        SetHandleInformation(os->std[fd], HANDLE_FLAG_INHERIT, 0);
    }
    SetHandleInformation(nul, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    SetHandleInformation(err, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    b32 ok = CreateProcessW(0, cmd, 0, 0, 1, flags, 0, dir, si, &pi);
    if (!ok && GetLastError()==ERROR_ACCESS_DENIED) {
        flags &= ~CREATE_BREAKAWAY_FROM_JOB;
        ok = CreateProcessW(0, cmd, 0, 0, 1, flags, 0, dir, si, &pi);
        r.attached = ok;
    }
    i32 e = GetLastError();
    uz  hs[] = {nul, err!=nul ? err : 0};
    closeall(hs, countof(hs));
    LeaveCriticalSection(&os->spawn);
    if (six.attrs) {
        del(six.attrs);
    }
    if (!ok) {
        SetLastError(e);
        r.attached = 0;
        return r;
    }
    CloseHandle(pi.thread);
    CloseHandle(pi.process);
    r.pid = pi.pid;
    return r;
}

// A console of its own, or none for a GUI program (Windows Terminal),
// out of this process's job where the job allows, inheriting no handles.
// With cmdline, that verbatim, not argv quoted; without window, no
// console at all (cmd.exe starting an editor).
static b32 os_launch(Os *os, Arena scratch, Slice<Str> argv, Str cwd, Slice<Str> env,
                     Str cmdline, b32 window)
{
    if (!argv.len || hasnul(cwd)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    Str found = cmdline.len ? Str{} : childpath(os, &scratch, env, argv[0]);
    if (found.len) {
        Slice<Str> copy = {};
        copy = push(&scratch, copy, found);
        for (iz i = 1; i < argv.len; i++) {
            copy = push(&scratch, copy, argv[i]);
        }
        argv = copy;
    }
    Str  line = cmdline.len ? cmdline : quoteargv(&scratch, argv);
    c16 *cmd  = towide(&scratch, line).data;
    c16 *dir  = cwd.len ? towide(&scratch, cwd).data : 0;
    c16 *eb   = envblock(&scratch, env);

    ProcessInfo pi = {};
    StartupInfo si = {};
    si.cb = sizeof(si);
    i32 flags = (window ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW) |
                CREATE_UNICODE_ENVIRONMENT | CREATE_BREAKAWAY_FROM_JOB;
    b32 ok    = CreateProcessW(0, cmd, 0, 0, 0, flags, eb, dir, &si, &pi);
    if (!ok && GetLastError()==ERROR_ACCESS_DENIED) {
        flags &= ~CREATE_BREAKAWAY_FROM_JOB;
        ok = CreateProcessW(0, cmd, 0, 0, 0, flags, eb, dir, &si, &pi);
    }
    if (!ok) {
        return 0;
    }
    CloseHandle(pi.thread);
    CloseHandle(pi.process);
    return 1;
}


// HTTP: WinHTTP, synchronous, one thread per request
//
// A cancel closes the request handle, which makes the worker's blocked
// call fail. The worker checks under the lock before each call, so it
// does not start a call on a handle a cancel already closed, though a
// close can always land just after the check, which WinHTTP tolerates.

struct Http {
    i32      refs;      // atomic: the engine and the worker
    Lock     lock;
    uz       request;   // under lock, 0 once closed
    b32      cancelled; // under lock
    Mailbox *mbox;
    u64      id;
    i64      maxbytes;
    c16     *host;
    c16     *path;
    c16     *method;
    c16     *headers;
    Str      body;
    i32      port;
    i32      connectms;
    i32      readms;
    b32      secure;
    b32      direct;    // never through a proxy
};

static void httprelease(Http *h)
{
    if (!__atomic_sub_fetch(&h->refs, 1, __ATOMIC_ACQ_REL)) {
        HeapFree(GetProcessHeap(), 0, h);
    }
}

static b32 httplive(Http *h)
{
    os_lock(&h->lock);
    b32 live = !h->cancelled;
    os_unlock(&h->lock);
    return live;
}

static void httpdone(Http *h, i32 err, Str text)
{
    u8  msg[260];
    iz  len = text.len<256 ? text.len : 256;
    put32(msg, err);
    copybytes(msg+4, text.data, len);
    mailpost(h->mbox, HTTP_DONE, h->id, {msg, 4+len}, 1);
}

// The certificate errors: the server's certificate was refused. (A
// failed revocation check, which may pass later, is not one of them.)
static b32 untrusted(i32 code)
{
    switch (code) {
    case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
    case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
    case ERROR_WINHTTP_SECURE_INVALID_CA:
    case ERROR_WINHTTP_SECURE_INVALID_CERT:
    case ERROR_WINHTTP_SECURE_CERT_REVOKED:
    case ERROR_WINHTTP_SECURE_FAILURE:
    case ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE:
        return 1;
    }
    return 0;
}

// The worker's error: a cancel, a refused certificate, or the WinHTTP
// error text.
static void httpfail(Http *h, i32 err, u8 *scratch, iz cap)
{
    i32 code = GetLastError();
    if (!httplive(h) || code==ERROR_WINHTTP_OPERATION_CANCELLED) {
        httpdone(h, HTTP_ECANCEL, "cancelled");
        return;
    }
    err = untrusted(code) ? HTTP_ETRUST : err;
    Arena a  = {(byte *)scratch, (byte *)scratch + cap};
    Os    os = {};
    SetLastError(code);
    httpdone(h, err, os_lasterr(&os, &a));
}

static void httpworker(void *arg)
{
    Http *h       = (Http *)arg;
    uz    session = 0;
    uz    connect = 0;
    uz    request = 0;
    u8   *mem     = (u8 *)HeapAlloc(GetProcessHeap(), 0, 1<<16);

    if (!mem) {
        httpdone(h, HTTP_EIO, "out of memory");
        httprelease(h);
        return;
    }

    c16 *agent = (c16 *)u"prospero/" PROSPERO_VERSION;
    session = WinHttpOpen(agent, WINHTTP_ACCESS_TYPE_AUTOMATIC, 0, 0, 0);
    if (!session) {
        // Before Windows 8.1: proxy settings from netsh winhttp
        session = WinHttpOpen(agent, WINHTTP_ACCESS_TYPE_DEFAULT, 0, 0, 0);
    }
    if (!session) {
        httpfail(h, HTTP_ECONNECT, mem, 1<<16);
        goto done;
    }
    WinHttpSetTimeouts(session, 0, h->connectms, 60000, h->readms);
    connect = WinHttpConnect(session, h->host, (c16)h->port, 0);
    if (!connect) {
        httpfail(h, HTTP_ECONNECT, mem, 1<<16);
        goto done;
    }
    request = WinHttpOpenRequest(connect, h->method, h->path, 0, 0, 0,
                                 h->secure ? WINHTTP_FLAG_SECURE : 0);
    if (!request) {
        httpfail(h, HTTP_ECONNECT, mem, 1<<16);
        goto done;
    }
    os_lock(&h->lock);
    if (h->cancelled) {
        os_unlock(&h->lock);
        WinHttpCloseHandle(request);
        request = 0;
        httpdone(h, HTTP_ECANCEL, "cancelled");
        goto done;
    }
    h->request = request;
    os_unlock(&h->lock);

    if (h->direct) {
        ProxyInfo none = {WINHTTP_ACCESS_TYPE_NO_PROXY, 0, 0};
        WinHttpSetOption(request, WINHTTP_OPTION_PROXY, &none, sizeof(none));
    }
    {
        // Waiting for the head belongs to the engine's watchdogs
        i32 wait = h->readms ? h->readms : 0x7fffffff;
        WinHttpSetOption(request, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT,
                         &wait, sizeof(wait));
        // Redirects are the caller's, as on other platforms
        i32 off = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE,
                         &off, sizeof(off));
    }

    if (!httplive(h) ||
            !WinHttpSendRequest(request, h->headers, -1, h->body.data,
                                (i32)h->body.len, (i32)h->body.len, 0)) {
        httpfail(h, HTTP_ECONNECT, mem, 1<<16);
        goto done;
    }
    if (!httplive(h) || !WinHttpReceiveResponse(request, 0)) {
        httpfail(h, HTTP_EIO, mem, 1<<16);
        goto done;
    }

    {
        i32 status = 0;
        i32 size   = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                            0, &status, &size, 0);
        c16 *wide = (c16 *)mem;
        i32  hlen = 1<<16;  // in bytes
        iz   n    = 0;
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, 0,
                                wide, &hlen, 0)) {
            n = hlen / 2;
        }
        u8 *msg = (u8 *)HeapAlloc(GetProcessHeap(), 0, (uz)(4 + 3*n));
        if (!msg) {
            httpdone(h, HTTP_EIO, "out of memory");
            goto done;
        }
        Arena c   = {(byte *)msg + 4, (byte *)msg + 4 + 3*n};
        Str   raw = fromwide(&c, wide, n);
        put32(msg, status);
        mailpost(h->mbox, HTTP_HEAD, h->id, {msg, 4+raw.len}, 1);
        HeapFree(GetProcessHeap(), 0, msg);
    }

    // A synchronous read waits to fill its buffer, so ask what is ready
    // first (waiting for at least a byte), then read only that much.
    for (i64 got = 0;;) {
        i32 avail = 0;
        i32 n     = 0;
        if (!httplive(h) || !WinHttpQueryDataAvailable(request, &avail)) {
            httpfail(h, HTTP_EIO, mem, 1<<16);
            goto done;
        } else if (!avail) {
            break;
        }
        avail = avail<(1<<16) ? avail : 1<<16;
        if (!httplive(h) || !WinHttpReadData(request, mem, avail, &n)) {
            httpfail(h, HTTP_EIO, mem, 1<<16);
            goto done;
        } else if (!n) {
            break;
        }
        if (n > h->maxbytes-got) {
            httpdone(h, HTTP_ETOOBIG, "response too large");
            goto done;
        }
        got += n;
        mailpost(h->mbox, HTTP_BODY, h->id, {mem, n}, 1);
    }
    httpdone(h, HTTP_OK, {});

  done:
    os_lock(&h->lock);
    if (h->request) {
        WinHttpCloseHandle(h->request);
        h->request = 0;
    }
    os_unlock(&h->lock);
    if (connect) WinHttpCloseHandle(connect);
    if (session) WinHttpCloseHandle(session);
    HeapFree(GetProcessHeap(), 0, mem);
    httprelease(h);
}

// Whether WinHTTP can do TLS 1.2, which every https endpoint worth
// reaching requires. XP's cannot, and rejects even being asked for it,
// so https there fails at once with a clear error (ERROR_NOTLS12)
// rather than in a handshake after the connect. Asked once, of a
// session of its own, which no request then inherits.
static b32 hastls12(Os *os)
{
    i32 r = __atomic_load_n(&os->tls12, __ATOMIC_RELAXED);
    if (!r) {
        i32 tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        uz  s   = WinHttpOpen((c16 *)u"prospero", WINHTTP_ACCESS_TYPE_DEFAULT, 0, 0, 0);
        b32 no  = s && !WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS,
                                         &tls, sizeof(tls)) &&
                  GetLastError()==ERROR_INVALID_PARAMETER;
        if (s) {
            WinHttpCloseHandle(s);
        }
        r = no ? -1 : 1;
        __atomic_store_n(&os->tls12, r, __ATOMIC_RELAXED);
    }
    return r > 0;
}

static Http *os_http(Os *os, HttpReq *req, Arena scratch)
{
    Url u = parseurl(req->url);
    if (!u.ok || hasnul(req->method) || hasnul(u.path) || hasnul(req->headers)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    } else if (u.scheme=="https" && !hastls12(os)) {
        SetLastError(ERROR_NOTLS12);
        return 0;
    }
    Str16 whost    = towide(&scratch, u.host);  // an IPv6 address in its brackets
    Str16 wpath    = towide(&scratch, u.path);
    Str16 wmethod  = towide(&scratch, req->method);
    Str16 wheaders = towide(&scratch, req->headers);

    // One block: the record, then the strings
    iz units = whost.len + wpath.len + wmethod.len + wheaders.len + 4;
    iz size  = (iz)sizeof(Http) + units*2 + req->body.len + 8;
    Http *h  = (Http *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
    if (!h) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    c16 *w = (c16 *)(h + 1);
    Str16 parts[] = {whost, wpath, wmethod, wheaders};
    c16 **dst[]   = {&h->host, &h->path, &h->method, &h->headers};
    for (iz i = 0; i < countof(parts); i++) {
        *dst[i] = w;
        copybytes(w, parts[i].data, parts[i].len*2);
        w += parts[i].len;
        *w++ = 0;
    }
    u8 *body = (u8 *)w;
    copybytes(body, req->body.data, req->body.len);
    h->body      = {body, req->body.len};
    h->refs      = 2;
    h->mbox      = req->mbox;
    h->id        = req->id;
    h->maxbytes  = req->maxbytes;
    h->port      = u.port;
    h->connectms = req->connectms;
    h->readms    = req->readms;
    h->secure    = u.scheme == "https";
    h->direct    = localhost(u.host);
    os_lockinit(&h->lock);
    if (!os_thread(os, httpworker, h)) {
        HeapFree(GetProcessHeap(), 0, h);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    return h;
}

static void os_httpcancel(Os *, Http *h)
{
    os_lock(&h->lock);
    h->cancelled = 1;
    if (h->request) {
        WinHttpCloseHandle(h->request);
        h->request = 0;
    }
    os_unlock(&h->lock);
}

static void os_httpfree(Os *, Http *h)
{
    httprelease(h);
}


// Connections (os_net): a thread each, on a socket that never waits
//
// The thread sleeps on two events, the socket's and the owner's. The
// owner's calls leave word under the lock and set its event, so they never
// wait for the network. TLS is Schannel's, loaded at run time as Winsock
// is, and works on bytes that this moves. By its credentials' flags it
// checks the server's certificate itself as the handshake goes, the chain
// and the name, and fails it otherwise.

struct SecHandle {  // CredHandle, CtxtHandle
    uz lo;
    uz hi;
};

struct SecBuf {  // SecBuffer
    u32 len;
    u32 type;
    u8 *data;
};

struct SecBufs {  // SecBufferDesc
    u32     version;
    i32     count;
    SecBuf *bufs;
};

struct SecSizes {  // SecPkgContext_StreamSizes
    u32 header;
    u32 trailer;
    u32 most;       // bytes of a message
    u32 buffers;
    u32 block;
};

struct TlsParams {  // TLS_PARAMETERS
    i32   nalpn;
    void *alpn;
    u32   disabled;  // protocols
    i32   ncrypto;
    void *crypto;
    u32   flags;
};

struct TlsCred {  // SCH_CREDENTIALS, from Windows 10 1809 on
    i32        version;
    i32        format;
    i32        ncreds;
    void      *creds;
    void      *roots;
    i32        nmappers;
    void      *mappers;
    i32        lifespan;
    u32        flags;
    i32        nparams;
    TlsParams *params;
};

struct TlsOldCred {  // SCHANNEL_CRED, which knows nothing past TLS 1.2
    i32   version;
    i32   ncreds;
    void *creds;
    void *roots;
    i32   nmappers;
    void *mappers;
    i32   nalgs;
    void *algs;
    u32   protocols;
    i32   minstrength;
    i32   maxstrength;
    i32   lifespan;
    u32   flags;
    i32   format;
};

struct Schannel {
    i32 (__stdcall *acquire)(c16 *, c16 *, u32, void *, void *, void *, void *,
                             SecHandle *, i64 *);
    i32 (__stdcall *freecred)(SecHandle *);
    i32 (__stdcall *init)(SecHandle *, SecHandle *, c16 *, u32, u32, u32, SecBufs *, u32,
                          SecHandle *, SecBufs *, u32 *, i64 *);
    i32 (__stdcall *freectx)(SecHandle *);
    i32 (__stdcall *control)(SecHandle *, SecBufs *);
    i32 (__stdcall *query)(SecHandle *, u32, void *);
    i32 (__stdcall *freebuf)(void *);
    i32 (__stdcall *encrypt)(SecHandle *, u32, SecBufs *, u32);
    i32 (__stdcall *decrypt)(SecHandle *, SecBufs *, u32, u32 *);
};

enum : i32 {
    SEC_E_OK                   = 0,
    SEC_I_CONTINUE_NEEDED      = 0x00090312,
    SEC_I_CONTEXT_EXPIRED      = 0x00090317,  // the peer said goodbye
    SEC_I_RENEGOTIATE          = 0x00090321,  // or TLS 1.3's messages after
                                              // the handshake, as its tickets
    SEC_E_UNSUPPORTED_FUNCTION = (i32)0x80090302,
    SEC_E_INCOMPLETE_MESSAGE   = (i32)0x80090318,
    SEC_E_WRONG_PRINCIPAL      = (i32)0x80090322,
    SEC_E_UNTRUSTED_ROOT       = (i32)0x80090325,
    SEC_E_CERT_UNKNOWN         = (i32)0x80090327,
    SEC_E_CERT_EXPIRED         = (i32)0x80090328,
    SEC_E_CERT_WRONG_USAGE     = (i32)0x80090349,
    CRYPT_E_REVOKED            = (i32)0x80092010,
};

enum : u32 {
    SECBUFFER_EMPTY            = 0,
    SECBUFFER_DATA             = 1,
    SECBUFFER_TOKEN            = 2,
    SECBUFFER_EXTRA            = 5,
    SECBUFFER_STREAM_TRAILER   = 6,
    SECBUFFER_STREAM_HEADER    = 7,
    SECPKG_CRED_OUTBOUND       = 2,
    SECPKG_ATTR_STREAM_SIZES   = 4,
    SCHANNEL_SHUTDOWN          = 1,
    SCH_CRED_NO_DEFAULT_CREDS  = 0x10,
    SCH_CRED_AUTO_VALIDATION   = 0x20,
    SCH_USE_STRONG_CRYPTO      = 0x400000,
    SP_PROT_TLS1_2_CLIENT      = 0x800,
    SP_PROT_TLS1_3_CLIENT      = 0x2000,
    // ISC_REQ_*: replay and sequence detection, confidentiality, the
    // credentials as they are, memory of its own, alerts, a stream
    NETSEC_FLAGS               = 0x04|0x08|0x10|0x80|0x100|0x4000|0x8000,
};

// From any thread, as winsock().
static Schannel *schannel()
{
    static Schannel sec;
    static i32      state;  // 0 unknown, 1 ready, -1 missing
    i32 r = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
    if (!r) {
        uz       dll = LoadLibraryW((c16 *)u"secur32.dll");
        Schannel got = {};
        void   **f   = (void **)&got;
        static char const *const names[] = {
            "AcquireCredentialsHandleW", "FreeCredentialsHandle",
            "InitializeSecurityContextW", "DeleteSecurityContext", "ApplyControlToken",
            "QueryContextAttributesW", "FreeContextBuffer", "EncryptMessage",
            "DecryptMessage",
        };
        static_assert(sizeof(Schannel) == countof(names)*sizeof(void *));
        r = dll ? 1 : -1;
        for (iz i = 0; r==1 && i < countof(names); i++) {
            f[i] = GetProcAddress(dll, (char *)names[i]);
            r    = f[i] ? 1 : -1;
        }
        sec = got;
        __atomic_store_n(&state, r, __ATOMIC_RELEASE);
    }
    return r==1 ? &sec : 0;
}

enum : iz {
    NET_BUFLEN  = 1<<16,  // above any TLS record, of 16 KiB and some
    NET_SENDMAX = 1<<14,  // bytes encrypted as one
    NET_TEXTMAX = 256,    // of a description
    NET_TRIES   = 16,     // addresses tried
};

enum : i32 {
    NET_STAGGER = 250,    // ms until the next address is tried as well
};

struct Net {
    i32       refs;       // atomic: the owner and the thread
    uz        wake;       // the owner left word
    Lock      lock;
    b32       closed;     // under lock, as all to the blank line
    b32       starttls;
    b32       shut;
    b32       nomem;      // what was to be sent could not be copied
    b32       over;       // the thread takes nothing more
    u8       *out;        // to send, null for nothing, and the thread's
    iz        outlen;     // from when it is set until NET_SENT
    i64       room;

    // The thread's own
    uz        ev;         // the socket's
    uz        sock;       // 0 for none
    Mailbox  *mbox;
    u64       id;
    c16      *host;
    i32       port;
    i32       connectms;
    b32       tls;        // from the start
    i32       broke;      // the error if it breaks now
    b32       hascred;
    b32       hasctx;
    b32       secure;     // under TLS
    b32       partial;    // raw begins with less than a record
    b32       again;      // TLS has more to settle, from raw
    b32       ended;      // the server said goodbye
    b32       bye;        // and this side did
    b32       shutdone;   // nor is there more TCP to come from here
    SecHandle cred;
    SecHandle ctx;
    SecSizes  sizes;
    iz        outoff;
    Str       plain;      // in raw: received, and yet to be posted
    iz        rawbeg;     // received, and yet to be decrypted
    iz        rawend;
    iz        wirebeg;    // on its way out, as it goes over the wire
    iz        wireend;
    i32       err;        // how it ended
    iz        textlen;
    u8        text[NET_TEXTMAX];
    u8        raw[NET_BUFLEN];
    u8        wire[NET_BUFLEN];
};

static Str NET_EARLY = "the server sent more before TLS began";

static void netrelease(Net *n)
{
    if (!__atomic_sub_fetch(&n->refs, 1, __ATOMIC_ACQ_REL)) {
        if (n->out) {
            HeapFree(GetProcessHeap(), 0, n->out);
        }
        uz hs[] = {n->wake, n->ev};
        closeall(hs, countof(hs));
        DeleteCriticalSection((CriticalSection *)n->lock.opaque);
        HeapFree(GetProcessHeap(), 0, n);
    }
}

static b32 netclosed(Net *n)
{
    os_lock(&n->lock);
    b32 r = n->closed;
    os_unlock(&n->lock);
    return r;
}

// It is over, and why: for NET_END. Returns 0, for its callers to return.
static b32 netend(Net *n, i32 err, Str text)
{
    n->err     = err;
    n->textlen = text.len<NET_TEXTMAX ? text.len : NET_TEXTMAX;
    copybytes(n->text, text.data, n->textlen);
    return 0;
}

static b32 netcancel(Net *n)
{
    return netend(n, HTTP_ECANCEL, "closed");
}

// It is over with a system error.
static b32 netfail(Net *n, i32 err, i32 code)
{
    u8    mem[2048];
    Arena a  = {(byte *)mem, (byte *)mem + sizeof(mem)};
    Os    os = {};
    SetLastError(code);
    return netend(n, err, os_lasterr(&os, &a));
}

// Milliseconds until a time by GetTickCount, 0 once it is past.
static i32 netleft(u32 by)
{
    i32 left = (i32)(by - GetTickCount());
    return left>0 ? left : 0;
}

// Sleep until the socket or the owner has something, or ms pass.
static void netwait(Net *n, i32 ms)
{
    uz       hs[] = {n->ev, n->wake};
    WsEvents e    = {};
    WaitForMultipleObjects(2, hs, 0, ms);
    winsock()->enumevents(n->sock, n->ev, &e);  // and resets the event
}

// Looking up a name takes as long as it takes, so a thread of its own
// does it, which the connection leaves behind when it can't wait more.
struct NetName {
    i32     refs;   // atomic: the connection and the thread
    uz      done;   // event
    i32     err;
    WsInfo *list;
    c16    *host;
};

static void namerelease(NetName *q)
{
    if (!__atomic_sub_fetch(&q->refs, 1, __ATOMIC_ACQ_REL)) {
        if (q->list) {
            winsock()->freeaddrinfo(q->list);
        }
        uz hs[] = {q->done};
        closeall(hs, countof(hs));
        HeapFree(GetProcessHeap(), 0, q);
    }
}

static void namethread(void *arg)
{
    NetName *q    = (NetName *)arg;
    WsInfo   hint = {};
    hint.type     = 1;  // SOCK_STREAM
    hint.protocol = WS_IPPROTO_TCP;
    q->err = winsock()->getaddrinfo(q->host, 0, &hint, &q->list);
    SetEvent(q->done);
    namerelease(q);
}

// The addresses of the host, by a time, or null once it is over.
static NetName *netname(Net *n, u32 by)
{
    iz len = 0;
    for (; n->host[len]; len++) {}
    iz       size = (iz)sizeof(NetName) + (len+1)*2;
    NetName *q    = (NetName *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
    if (!q) {
        netend(n, HTTP_ECONNECT, "out of memory");
        return 0;
    }
    q->host = (c16 *)(q + 1);
    copybytes(q->host, n->host, len*2);
    q->refs = 2;
    q->done = CreateEventW(0, 1, 0, 0);
    Os os = {};
    if (!q->done || !os_thread(&os, namethread, q)) {
        q->refs = 1;
        namerelease(q);
        netend(n, HTTP_ECONNECT, "out of memory");
        return 0;
    }
    for (;;) {
        uz  hs[] = {q->done, n->wake};
        i32 left = netleft(by);
        i32 w    = WaitForMultipleObjects(2, hs, 0, left);
        if (netclosed(n)) {
            netcancel(n);
        } else if (w == WAIT_OBJECT_0) {
            if (!q->err && q->list) {
                return q;
            }
            netfail(n, HTTP_ECONNECT, q->err ? q->err : WSAHOST_NOT_FOUND);
        } else if (!left) {
            netend(n, HTTP_ECONNECT, "looking up the server's name took too long");
        } else {
            continue;
        }
        namerelease(q);
        return 0;
    }
}

// A socket on its way to an address, or 0, with *err set.
static uz netdial(Net *n, WsInfo *to, i32 *err)
{
    Winsock *ws = winsock();
    uz       s  = ws->socket(to->family, 1, WS_IPPROTO_TCP);
    if (s == (uz)-1) {
        *err = GetLastError();
        return 0;
    }
    SetHandleInformation(s, HANDLE_FLAG_INHERIT, 0);

    // What is sent goes at once. A server that went without a word is
    // noticed: a probe after a minute's silence, then, unanswered, ten
    // more six seconds apart (XP: five), the system's number.
    i32 one    = 1;
    u32 keep[] = {1, 60000, 6000};
    i32 dummy  = 0;
    ws->setsockopt(s, WS_IPPROTO_TCP, WS_TCP_NODELAY, &one, sizeof(one));
    ws->ioctl(s, (u32)WS_KEEPALIVE, keep, sizeof(keep), 0, 0, &dummy, 0, 0);

    to->addr->port = netport(n->port);  // where IPv6's addresses have it too
    if (ws->eventselect(s, n->ev, WS_FD_CONNECT) ||
            (ws->connect(s, to->addr, (i32)to->len) && GetLastError()!=WSAEWOULDBLOCK)) {
        *err = GetLastError();
        ws->closesocket(s);
        return 0;
    }
    return s;
}

// Connect to one of the addresses, in the system's order. While one takes
// its time, the next is tried beside it, and the first there is it: a
// name with an address nobody answers at would else take long. (Windows
// takes two seconds even over a port of its own that nobody has, so
// "localhost" would, for a server at 127.0.0.1 alone.)
static b32 netconnect(Net *n)
{
    Winsock *ws = winsock();
    u32      by = GetTickCount() + (u32)n->connectms;
    NetName *q  = netname(n, by);
    if (!q) {
        return 0;
    }
    uz      socks[NET_TRIES] = {};
    iz      nsocks  = 0;
    iz      pending = 0;
    WsInfo *next    = q->list;
    u32     nextat  = GetTickCount();
    i32     err     = 0;
    while (!n->sock) {
        b32 more = next && nsocks<NET_TRIES;
        if (netclosed(n)) {
            netcancel(n);
            break;
        } else if (!netleft(by)) {
            netend(n, HTTP_ECONNECT, "the server didn't answer in time");
            break;
        } else if (more && (!pending || !netleft(nextat))) {
            i32 e = 0;
            uz  s = netdial(n, next, &e);
            if (s) {
                socks[nsocks++] = s;
                pending++;
            }
            err    = s || (err && err!=WSAENETUNREACH) ? err : e;
            next   = next->next;
            nextat = GetTickCount() + NET_STAGGER;
            continue;
        } else if (!pending) {
            netfail(n, HTTP_ECONNECT, err);
            break;
        }
        uz  hs[] = {n->ev, n->wake};
        i32 left = netleft(by);
        i32 then = more ? netleft(nextat) : left;
        WaitForMultipleObjects(2, hs, 0, then<left ? then : left);
        ResetEvent(n->ev);
        for (iz i = 0; i < nsocks; i++) {
            WsEvents e = {};
            if (!socks[i] || ws->enumevents(socks[i], 0, &e) || !(e.events&WS_FD_CONNECT)) {
                continue;
            }
            i32 bad = e.errs[4];  // FD_CONNECT_BIT
            if (!bad && !n->sock) {
                n->sock = socks[i];
            } else {
                ws->closesocket(socks[i]);
                err = err && err!=WSAENETUNREACH ? err : bad;
            }
            socks[i] = 0;
            pending--;
        }
    }
    for (iz i = 0; i < nsocks; i++) {
        if (socks[i]) {
            ws->closesocket(socks[i]);
        }
    }
    namerelease(q);
    if (n->sock) {
        ResetEvent(n->ev);
        ws->eventselect(n->sock, n->ev, WS_FD_READ|WS_FD_WRITE|WS_FD_CLOSE);
    }
    return n->sock != 0;
}

// Send what is on its way: 1 once all is out, 0 if the socket takes no
// more now, or -1 when it is over.
static i32 netflush(Net *n)
{
    while (n->wirebeg < n->wireend) {
        i32 k = winsock()->send(n->sock, n->wire+n->wirebeg, (i32)(n->wireend-n->wirebeg), 0);
        if (k < 0) {
            i32 err = GetLastError();
            if (err == WSAEWOULDBLOCK) {
                return 0;
            }
            netfail(n, n->broke, err);
            return -1;
        }
        n->wirebeg += k;
    }
    n->wirebeg = n->wireend = 0;
    return 1;
}

// Receive into raw, where nothing waits to be posted: 1 if there was
// something, 0 if there is nothing now, or -1 when it is over.
static i32 netfill(Net *n)
{
    if (n->rawbeg) {
        iz len = n->rawend - n->rawbeg;
        __builtin_memmove(n->raw, n->raw+n->rawbeg, (uz)len);
        n->rawbeg = 0;
        n->rawend = len;
    }
    if (n->rawend == NET_BUFLEN) {
        netend(n, n->broke, "the server sent TLS that makes no sense");
        return -1;
    }
    i32 k = winsock()->recv(n->sock, n->raw+n->rawend, (i32)(NET_BUFLEN-n->rawend), 0);
    if (k > 0) {
        n->rawend += k;
        return 1;
    }
    i32 err = k ? GetLastError() : 0;
    if (err == WSAEWOULDBLOCK) {
        return 0;
    } else if (err) {
        netfail(n, n->broke, err);
    } else if (n->secure) {
        netend(n, n->broke, "the connection ended without TLS's goodbye");
    } else if (n->broke == HTTP_EIO) {
        netend(n, HTTP_OK, {});
    } else {
        netend(n, n->broke, "the server ended the connection as TLS began");
    }
    return -1;
}

// What a call of Schannel's left of raw: the end of it, or nothing.
static void netkeep(Net *n, SecBuf *b, iz count)
{
    iz left = 0;
    for (iz i = 1; i < count; i++) {
        left = b[i].type==SECBUFFER_EXTRA ? (iz)b[i].len : left;
    }
    n->rawbeg = n->rawend - left;
}

// Put what Schannel would have sent on its way, and free it. Returns 0 if
// there is no room.
static b32 nettoken(Net *n, SecBuf *b)
{
    b32 ok = !b->data || (iz)b->len<=NET_BUFLEN-n->wireend;
    if (b->data) {
        if (ok) {
            copybytes(n->wire+n->wireend, b->data, (iz)b->len);
            n->wireend += (iz)b->len;
        }
        schannel()->freebuf(b->data);
    }
    return ok;
}

// Whether TLS failed over the server's certificate. (A revocation that
// can't be looked up would not be one, as in untrusted.)
static b32 certrefused(i32 code)
{
    switch (code) {
    case SEC_E_WRONG_PRINCIPAL:
    case SEC_E_UNTRUSTED_ROOT:
    case SEC_E_CERT_UNKNOWN:
    case SEC_E_CERT_EXPIRED:
    case SEC_E_CERT_WRONG_USAGE:
    case CRYPT_E_REVOKED:
        return 1;
    }
    return (u32)code>>16==0x800b || (u32)code>>12==0x80096;  // CERT_E_*, TRUST_E_*
}

static b32 nettlsfail(Net *n, i32 code)
{
    if (code == SEC_E_WRONG_PRINCIPAL) {
        return netend(n, HTTP_ETRUST, "the server's certificate is for another name");
    } else if (code == SEC_E_UNSUPPORTED_FUNCTION) {
        return netend(n, n->broke, "the server has no TLS that this system takes (1.2 on)");
    }
    return netfail(n, certrefused(code) ? HTTP_ETRUST : n->broke, code);
}

// Credentials: no certificate of ours, TLS 1.2 at least, and the server's
// certificate checked.
static b32 netcred(Net *n)
{
    u32 v = GetVersion();
    if (n->hascred) {
        return 1;
    } else if (((v&0xff)<<8|(v>>8&0xff)) < 0x601) {
        return netend(n, n->broke, "this system has no TLS 1.2, which servers need (it came "
                                   "with Windows 7): only connections without TLS work here");
    }
    Schannel  *sec    = schannel();
    u32        flags  = SCH_CRED_NO_DEFAULT_CREDS|SCH_CRED_AUTO_VALIDATION|
                        SCH_USE_STRONG_CRYPTO;
    TlsParams  params = {};
    TlsCred    cred   = {};
    TlsOldCred old    = {};
    params.disabled = ~(SP_PROT_TLS1_2_CLIENT|SP_PROT_TLS1_3_CLIENT);
    cred.version    = 5;
    cred.flags      = flags;
    cred.nparams    = 1;
    cred.params     = &params;
    old.version     = 4;
    old.protocols   = SP_PROT_TLS1_2_CLIENT;
    old.flags       = flags;
    c16  *name   = (c16 *)u"Microsoft Unified Security Protocol Provider";
    void *data[] = {&cred, &old};
    i32   code   = ERROR_NOT_SUPPORTED;
    for (iz i = 0; sec && !n->hascred && i < countof(data); i++) {
        i64 expiry = 0;
        code = sec->acquire(0, name, SECPKG_CRED_OUTBOUND, 0, data[i], 0, 0, &n->cred,
                            &expiry);
        n->hascred = code == SEC_E_OK;
    }
    return n->hascred || netfail(n, n->broke, code);
}

// The handshake, or later, where Schannel asks for it (again), what comes
// after it. In connectms, not counting how long the system takes to judge
// the certificate, nor for what comes later, as a ticket of TLS 1.3's, how
// long the server leaves unread what is on the wire already.
static b32 netshake(Net *n, b32 late)
{
    Schannel *sec   = schannel();
    u32       by    = GetTickCount() + (u32)n->connectms;
    b32       first = !n->hasctx;
    for (;;) {
        SecBuf  in[2]  = {};
        SecBuf  out[1] = {};
        SecBufs ins    = {0, countof(in), in};
        SecBufs outs   = {0, countof(out), out};
        in[0]       = {(u32)(n->rawend-n->rawbeg), SECBUFFER_TOKEN, n->raw+n->rawbeg};
        out[0].type = SECBUFFER_TOKEN;
        u32 got    = 0;
        i64 expiry = 0;
        i32 r = sec->init(&n->cred, n->hasctx ? &n->ctx : 0, n->host, NETSEC_FLAGS, 0, 0,
                          n->hasctx ? &ins : 0, 0, n->hasctx ? 0 : &n->ctx, &outs, &got,
                          &expiry);
        b32 begun = n->hasctx;
        b32 ok    = r==SEC_E_OK || r==SEC_I_CONTINUE_NEEDED;
        n->hasctx |= ok;
        if (!nettoken(n, out)) {
            return netend(n, n->broke, "TLS has too much to send");
        }

        // Before TLS begins, what came is anyone's, so it is looked for
        // right before the first of it goes out
        if (first && late) {
            i32 f = ok ? netfill(n) : 0;
            if (f) {
                return f<0 ? 0 : netend(n, HTTP_EIO, NET_EARLY);
            }
        }
        first = 0;

        if (ok && begun) {
            netkeep(n, in, countof(in));
        } else if (!ok && r!=SEC_E_INCOMPLETE_MESSAGE) {
            netflush(n);  // its alert, if there is one
            return nettlsfail(n, r);
        }

        if (n->secure && r==SEC_E_OK) {
            return 1;  // netpump sends what there is to send
        }

        // Then more is needed, or all sent
        b32 more = r!=SEC_E_OK && (r!=SEC_I_CONTINUE_NEEDED || n->rawbeg==n->rawend);
        for (;;) {
            i32 f = netflush(n);
            i32 k = f>=0 && more ? netfill(n) : 0;
            if (f<0 || k<0) {
                return 0;
            } else if (r==SEC_E_OK ? f : !more || k) {
                break;
            } else if (netclosed(n)) {
                return netcancel(n);
            } else if (!netleft(by)) {
                return netend(n, n->broke, "TLS didn't begin in time");
            }
            netwait(n, netleft(by));
        }
        if (r == SEC_E_OK) {
            return 1;
        }
        if (!begun && n->raw[0]!=22 && n->raw[0]!=21) {  // a handshake's, or an alert
            return netend(n, n->broke, "the server answered without TLS");
        }
    }
}

// Begin TLS.
static b32 nettls(Net *n, b32 late)
{
    n->broke = HTTP_ECONNECT;
    if (!netcred(n) || !netshake(n, late)) {
        return 0;
    }
    i32 r = schannel()->query(&n->ctx, SECPKG_ATTR_STREAM_SIZES, &n->sizes);
    if (r != SEC_E_OK) {
        return netfail(n, n->broke, r);
    }
    n->secure = 1;
    return 1;
}

// Decrypt a record, if raw has a whole one.
static b32 netdecrypt(Net *n)
{
    SecBuf  b[4] = {};
    SecBufs bs   = {0, countof(b), b};
    b[0] = {(u32)(n->rawend-n->rawbeg), SECBUFFER_DATA, n->raw+n->rawbeg};
    i32 r = schannel()->decrypt(&n->ctx, &bs, 0, 0);
    if (r == SEC_E_INCOMPLETE_MESSAGE) {
        n->partial = 1;
        return 1;
    } else if (r!=SEC_E_OK && r!=SEC_I_RENEGOTIATE && r!=SEC_I_CONTEXT_EXPIRED) {
        return nettlsfail(n, r);
    }
    for (iz i = 1; r==SEC_E_OK && i < countof(b); i++) {
        if (b[i].type == SECBUFFER_DATA) {
            n->plain = {b[i].data, (iz)b[i].len};
        }
    }
    netkeep(n, b, countof(b));
    n->again = r == SEC_I_RENEGOTIATE;
    n->ended = r == SEC_I_CONTEXT_EXPIRED;
    return 1;
}

// Put more of the owner's bytes on the wire, which is empty.
static b32 netseal(Net *n)
{
    iz left = n->outlen - n->outoff;
    iz max  = n->secure ? NET_SENDMAX : NET_BUFLEN;
    max = n->secure && (iz)n->sizes.most<max ? (iz)n->sizes.most : max;
    iz  len = left<max ? left : max;
    u8 *src = n->out + n->outoff;
    n->outoff += len;
    if (!n->secure) {
        copybytes(n->wire, src, len);
        n->wireend = len;
        return 1;
    }
    u32     head = n->sizes.header;
    SecBuf  b[4] = {};
    SecBufs bs   = {0, countof(b), b};
    copybytes(n->wire+head, src, len);
    b[0] = {head, SECBUFFER_STREAM_HEADER, n->wire};
    b[1] = {(u32)len, SECBUFFER_DATA, n->wire+head};
    b[2] = {n->sizes.trailer, SECBUFFER_STREAM_TRAILER, n->wire+head+len};
    i32 r = schannel()->encrypt(&n->ctx, 0, &bs, 0);
    if (r != SEC_E_OK) {
        return netfail(n, n->broke, r);
    }
    n->wireend = (iz)b[0].len + (iz)b[1].len + (iz)b[2].len;
    return 1;
}

// Put TLS's goodbye on its way.
static void netbye(Net *n)
{
    if (!n->secure || n->bye) {
        return;
    }
    n->bye = 1;
    u32     what   = SCHANNEL_SHUTDOWN;
    SecBuf  in[1]  = {{sizeof(what), SECBUFFER_TOKEN, (u8 *)&what}};
    SecBuf  out[1] = {{0, SECBUFFER_TOKEN, 0}};
    SecBufs ins    = {0, 1, in};
    SecBufs outs   = {0, 1, out};
    u32     got    = 0;
    i64     expiry = 0;
    if (schannel()->control(&n->ctx, &ins) == SEC_E_OK) {
        schannel()->init(&n->cred, &n->ctx, n->host, NETSEC_FLAGS, 0, 0, 0, 0, &n->ctx,
                         &outs, &got, &expiry);
        nettoken(n, out);
    }
}

// Post some of what waits, as much as there is room for.
static void netdata(Net *n, i64 room)
{
    iz max = mailmax(n->mbox);
    iz len = n->plain.len<max ? n->plain.len : max;
    len = room<len ? (iz)room : len;
    os_lock(&n->lock);
    n->room -= len;
    os_unlock(&n->lock);
    mailpost(n->mbox, NET_DATA, n->id, takehead(n->plain, len), 1);
    n->plain = cuthead(n->plain, len);
}

// Send and receive, both as far as they go, until it is over.
static void netpump(Net *n)
{
    for (;;) {
        os_lock(&n->lock);
        b32 closed   = n->closed;
        b32 starttls = n->starttls && !n->out && !n->secure;
        b32 shut     = n->shut && !n->out;
        b32 nomem    = n->nomem;
        b32 sending  = n->out != 0;
        i64 room     = n->room;
        os_unlock(&n->lock);
        if (closed) {
            netcancel(n);
            return;
        } else if (nomem) {
            netend(n, HTTP_EIO, "out of memory");
            return;
        }

        i32 f     = netflush(n);
        b32 moved = 0;
        if (f < 0) {
            return;
        } else if (starttls && n->plain.len) {
            netend(n, HTTP_EIO, NET_EARLY);
            return;
        } else if (f && starttls) {
            os_lock(&n->lock);
            n->starttls = 0;
            os_unlock(&n->lock);
            if (!nettls(n, 1)) {
                return;
            }
            n->broke = HTTP_EIO;
            mailpost(n->mbox, NET_UP, n->id, {}, 1);
            continue;
        } else if (f && sending && n->outoff<n->outlen) {
            if (!netseal(n)) {
                return;
            }
            moved = 1;
        } else if (f && sending) {
            os_lock(&n->lock);
            u8 *out = n->out;
            n->out    = 0;
            n->outoff = 0;
            os_unlock(&n->lock);
            HeapFree(GetProcessHeap(), 0, out);
            mailpost(n->mbox, NET_SENT, n->id, {}, 1);
            moved = 1;
        } else if (f && shut && n->secure && !n->bye) {
            netbye(n);
            moved = 1;
        } else if (f && shut && !n->shutdone) {
            sockfinish(n->sock);
            n->shutdone = 1;
        }

        if (n->plain.len) {
            if (room > 0) {
                netdata(n, room);
                moved = 1;
            }
        } else if (n->ended) {
            netend(n, HTTP_OK, {});
            return;
        } else if (n->again) {
            n->again = 0;
            if (!netshake(n, 0)) {
                return;
            }
            moved = 1;
        } else if (room>0 && n->secure && n->rawbeg<n->rawend && !n->partial) {
            if (!netdecrypt(n)) {
                return;
            }
            moved = 1;
        } else if (room > 0) {
            i32 k = netfill(n);
            if (k < 0) {
                return;
            } else if (k) {
                n->partial = 0;
                moved      = 1;
                if (!n->secure) {
                    n->plain  = {n->raw, n->rawend};
                    n->rawbeg = n->rawend = 0;
                }
            }
        }
        if (!moved) {
            netwait(n, INFINITE);
        }
    }
}

static void netthread(void *arg)
{
    Net *n = (Net *)arg;
    n->broke = HTTP_ECONNECT;
    if ((!n->tls || netcred(n)) && netconnect(n) && (!n->tls || nettls(n, 0))) {
        n->broke = HTTP_EIO;
        mailpost(n->mbox, NET_UP, n->id, {}, 1);
        netpump(n);
    }

    u8 msg[4+NET_TEXTMAX];
    iz len = n->textlen;
    put32(msg, n->err);
    copybytes(msg+4, n->text, len);

    os_lock(&n->lock);
    n->over = 1;
    b32 sending = n->out != 0;
    os_unlock(&n->lock);
    b32 whole = n->err==HTTP_OK || n->err==HTTP_ECANCEL;
    if (n->secure && whole && !sending && netflush(n)>0) {
        netbye(n);
        netflush(n);
    }
    if (n->sock) {
        sockclose(n->sock);
    }
    if (n->hasctx) {
        schannel()->freectx(&n->ctx);
    }
    if (n->hascred) {
        schannel()->freecred(&n->cred);
    }
    mailpost(n->mbox, NET_END, n->id, {msg, 4+len}, 1);
    netrelease(n);
}

static Net *os_net(Os *os, NetReq *req, Arena scratch)
{
    // Without a name the certificate's would go unchecked
    if (!req->host.len || hasnul(req->host) || req->port<1 || req->port>65535) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    } else if (!winsock()) {
        SetLastError(ERROR_NOT_SUPPORTED);
        return 0;
    }
    Str16 host = towide(&scratch, req->host);
    iz    size = (iz)sizeof(Net) + (host.len+1)*2;
    Net  *n    = (Net *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
    if (!n) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    n->host = (c16 *)(n + 1);
    copybytes(n->host, host.data, host.len*2);
    n->port      = req->port;
    n->tls       = req->tls;
    n->connectms = req->connectms;
    n->room      = req->room;
    n->mbox      = req->mbox;
    n->id        = req->id;
    n->wake      = CreateEventW(0, 0, 0, 0);
    n->ev        = CreateEventW(0, 1, 0, 0);
    n->refs      = 2;
    os_lockinit(&n->lock);
    if (!n->wake || !n->ev || !os_thread(os, netthread, n)) {
        n->refs = 1;
        netrelease(n);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    return n;
}

static void os_nettls(Os *, Net *n)
{
    os_lock(&n->lock);
    n->starttls = 1;
    os_unlock(&n->lock);
    SetEvent(n->wake);
}

static void os_netsend(Os *, Net *n, Str s)
{
    u8 *out = (u8 *)HeapAlloc(GetProcessHeap(), 0, s.len+1);
    if (out) {
        copybytes(out, s.data, s.len);
    }
    os_lock(&n->lock);
    n->nomem |= !out;
    if (!n->out && !n->over) {
        n->out    = out;
        n->outlen = s.len;
        out = 0;
    }
    os_unlock(&n->lock);
    SetEvent(n->wake);
    if (out) {
        HeapFree(GetProcessHeap(), 0, out);
    }
}

static void os_netshut(Os *, Net *n)
{
    os_lock(&n->lock);
    n->shut = 1;
    os_unlock(&n->lock);
    SetEvent(n->wake);
}

static void os_netroom(Os *, Net *n, i64 more)
{
    os_lock(&n->lock);
    n->room += more;
    os_unlock(&n->lock);
    SetEvent(n->wake);
}

static void os_netclose(Os *, Net *n)
{
    os_lock(&n->lock);
    n->closed = 1;
    os_unlock(&n->lock);
    SetEvent(n->wake);
    netrelease(n);
}


W32(i32, GetDriveTypeW(c16 *));
W32(i32, QueryDosDeviceW(c16 *, c16 *, i32));

enum : i32 {
    DRIVE_UNKNOWN     = 0,
    DRIVE_NO_ROOT_DIR = 1,
    DRIVE_REMOVABLE   = 2,
    DRIVE_FIXED       = 3,
    DRIVE_REMOTE      = 4,
    DRIVE_CDROM       = 5,
    DRIVE_RAMDISK     = 6,
};

// How near a path's drive is, for what may be asked of it on a thread
// that must not wait (w32drive)
enum : i32 {
    DRIVEAT_LOCAL,  // a fixed, removable or RAM disk: may be statted
    DRIVEAT_OTHER,  // an optical drive, none, or not known: left untouched
    DRIVEAT_FAR,    // a network share: left untouched
};

// The one Windows drive classifier, which never waits on a share. The
// drive's DOS device target comes first (QueryDosDeviceW), since that
// only looks up a name: GetDriveTypeW opens the drive's root, which
// on a mapped drive whose server is gone waits for the network. So a
// target dosdrive calls far is far without another call, a subst is
// followed once to the drive it is on, and only then is GetDriveTypeW
// asked, of a local device. UNC paths are far; other paths with no
// drive letter (the device namespace, relative ones) are left alone.
// The path is UTF-8, either separator. A path on a local drive can
// still pass through a junction, symlink or mounted folder to a share,
// which only opening it would tell.
static i32 w32drive(Str path)
{
    u8 d = windriveof(path);
    if (!d) {
        return netpath(path, 1) ? DRIVEAT_FAR : DRIVEAT_OTHER;
    }
    for (i32 hop = 0; hop < 2; hop++) {
        c16 name[]     = {(c16)d, ':', 0};
        c16 target[1024];
        i32 len = QueryDosDeviceW(name, target, countof(target));
        if (len <= 0) {
            return DRIVEAT_OTHER;  // no such drive, or a target too long to tell
        }
        // Its first string, as ASCII: the names it is told by are
        u8 narrow[countof(target)];
        iz n = 0;
        for (; n<len && target[n]; n++) {
            narrow[n] = target[n]<0x80 ? (u8)target[n] : 0x7f;
        }
        DosDrive dd = dosdrive({narrow, n});
        if (dd.kind == DOSDRIVE_FAR) {
            return DRIVEAT_FAR;
        } else if (dd.kind == DOSDRIVE_SUBST) {
            d = dd.onto;
            continue;
        }
        c16 root[] = {(c16)d, ':', '\\', 0};
        switch (GetDriveTypeW(root)) {
        case DRIVE_REMOTE:
            return DRIVEAT_FAR;
        case DRIVE_FIXED:
        case DRIVE_REMOVABLE:
        case DRIVE_RAMDISK:
            return DRIVEAT_LOCAL;
        }
        return DRIVEAT_OTHER;
    }
    return DRIVEAT_OTHER;  // a subst onto a subst: followed once only
}

// A drive w32drive calls far is the mount, whole ("Z:/", a subst onto
// one too), as is a UNC path's share ("//host/share/"); WSL's own
// shares and the device namespace are not.
static Str os_farmount(Os *, Arena *a, Str path)
{
    if (!pathroot(path, 1)) {
        return {};
    }
    Str norm = normpath(a, path, ".", 1);
    Str root = fswinroot(norm);
    return root.len && w32drive(norm)==DRIVEAT_FAR ? root : Str{};
}


#if PROSPERO_GUI
#  include "app.cpp"
#  include "gui_win32.cpp"
#endif


// BaseContainer (decisions.md, 2026-12-07): each of the agent's commands
// in a process security environment of its own (processmodel.dll's
// PSEC, Windows 11 26100.9278 and later), a fresh AppContainer that
// reads and writes only what sandboxpsec lists. `prospero --sandbox`
// makes one and starts the command in it, as main_posix.cpp's host does
// with its own sandbox, and the engine's job holds it. The API has no
// header: notes/basecontainer-spike/api.md has what is known of it. All
// of it is looked up at run time, and only the 64-bit build has it.

W32(uz,     OpenEventW(i32, b32, c16 *));
W32(b32,    ProcessIdToSessionId(i32, u32 *));
W32(u32,    GetLogicalDrives());
W32(uz,     LoadLibraryExW(c16 *, uz, i32));
W32(b32,    ReadProcessMemory(uz, void const *, void *, uz, uz *));
W32(b32,    WriteProcessMemory(uz, void *, void const *, uz, uz *));
W32(void *, VirtualAllocEx(uz, void *, uz, i32, i32));

enum : i32 {
    LOAD_LIBRARY_SEARCH_SYSTEM32 = 0x800,
    PSEC_TERMINATE_ON_CLOSE      = 1,
    PSEC_SUPPORT_FS_DENY         = 1,
    PSEC_SUPPORT_FS_ENUMERATE    = 4,
    STATUS_DLL_INIT_FAILED       = (i32)0xc0000142,
    TokenIsAppContainer          = 29,
};

enum : uz {
    PROC_THREAD_ATTRIBUTE_SECURITY_ENVIRONMENT = 0x20023,
};

using PsecCreate  = i32  (__stdcall *)(void const *, u32, u32, uz *);
using PsecClose   = void (__stdcall *)(uz);
using PsecQuery   = i32  (__stdcall *)(u64 *);
using PsecVersion = i32  (__stdcall *)(u32, u8 *, u32 *);
using NtQueryProc = i32  (__stdcall *)(uz, i32, void *, u32, u32 *);

struct Psec {
    PsecCreate  create;
    PsecClose   close;
    InitAttrs   init;
    UpdateAttr  update;
    DeleteAttrs del;
    u32         minor;  // of version 1
    b32         listing;  // fs_enumerate (1.1)
    Str         why;    // why there is none
};

// The API, if this Windows has it, else why not.
static Psec pseload()
{
    Psec r    = {};
    Str  none = "this Windows has no BaseContainer (Windows 11 26100.9278 or later)";
    uz   kb   = GetModuleHandleW((c16 *)u"kernelbase.dll");
    auto api  = (b32 (__stdcall *)(char const *))
                (kb ? GetProcAddress(kb, (char *)"IsApiSetImplemented") : 0);
    if (!api || !api("api-win-appmodel-processmodel~securityenvironment")) {
        r.why = none;
        return r;
    }
    // From System32 alone: the working directory is a session's
    uz m   = LoadLibraryExW((c16 *)u"processmodel.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    uz k32 = GetModuleHandleW((c16 *)u"kernel32.dll");
    auto get = [&](uz mod, char const *name) {
        return mod ? GetProcAddress(mod, (char *)name) : (void *)0;
    };
    r.create = (PsecCreate)get(m, "CreateProcessSecurityEnvironment");
    r.close  = (PsecClose)get(m, "CloseProcessSecurityEnvironment");
    r.init   = (InitAttrs)get(k32, "InitializeProcThreadAttributeList");
    r.update = (UpdateAttr)get(k32, "UpdateProcThreadAttribute");
    r.del    = (DeleteAttrs)get(k32, "DeleteProcThreadAttributeList");
    PsecQuery   query   = (PsecQuery)get(m, "QueryProcessSecurityEnvironmentSupport");
    PsecVersion version = (PsecVersion)get(m, "IsProcessSecurityEnvironmentVersionSupported");
    if (!r.create || !r.close || !query || !r.init || !r.update || !r.del) {
        r.why = none;
        return r;
    }
    u64 support = 0;
    if (query(&support)<0 || !(support & PSEC_SUPPORT_FS_DENY)) {
        r.why = "this Windows's BaseContainer cannot deny paths";
        return r;
    }
    u8  avail = 1;  // without the export, version 1.0 alone
    u32 minor = 0;
    if (version && (version(1, &avail, &minor)<0 || !avail)) {
        r.why = "this Windows's BaseContainer lacks version 1 of its policy";
        return r;
    }
    r.minor   = minor;
    r.listing = minor>=1 && support&PSEC_SUPPORT_FS_ENUMERATE;
    return r;
}

// The policy as this Windows takes it: without fs_enumerate, a listed
// folder is denied, which git above a repository there cannot stat.
static void psecfit(Psec *ps, Arena *a, PsecPolicy *pol)
{
    if (!ps->listing) {
        for (iz i = 0; i < pol->listed.len; i++) {
            psecdeny(a, pol, pol->listed[i]);
        }
        pol->listed = {};
    }
}

// Whether a process runs in an AppContainer (on XP, never).
static b32 psecconfined(uz process)
{
    uz  tok  = 0;
    u32 isac = 0;
    i32 len  = 0;
    b32 ok   = OpenProcessToken(process, TOKEN_QUERY, &tok) &&
               GetTokenInformation(tok, TokenIsAppContainer, &isac, sizeof(isac), &len) &&
               isac;
    if (tok) {
        CloseHandle(tok);
    }
    return ok;
}

struct PsecChild {
    uz  env;      // the environment, which ends the child when closed
    uz  process;
    uz  thread;
    i32 pid;
    i32 err;      // CreateProcessW's, if it failed
    Str why;      // why it did not start
};

// Command line cmd, its program app, in a new environment for spec,
// suspended, with a hidden console and a process group of its own, as
// spawnproc starts every program, inheriting only std's handles. Why
// not, and the attribute list, go in a.
static PsecChild psecstart(Psec *ps, Arena *a, Str spec, c16 *app, c16 *cmd, c16 *env,
                           uz *std)
{
    PsecChild r  = {};
    i32       hr = ps->create(spec.data, (u32)spec.len, PSEC_TERMINATE_ON_CLOSE, &r.env);
    if (hr < 0) {
        Buf b(a, 64);
        print(&b, "BaseContainer refused its policy (0x");
        printhex(&b, (u32)hr, 8);
        print(&b, ")");
        r.why = finish(&b);
        r.env = 0;
        return r;
    }
    uz  list[3] = {};
    i32 n       = 0;
    for (i32 fd = 0; fd < 3; fd++) {
        uz  h   = std[fd];
        b32 dup = !h || h==INVALID_HANDLE_VALUE;
        for (i32 k = 0; k < n; k++) {
            dup |= list[k] == h;
        }
        if (!dup) {
            SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
            list[n++] = h;
        }
    }
    uz size = 0;
    ps->init(0, 2, 0, &size);
    void *attrs = alloc<uz>(a, (iz)(size/sizeof(uz) + 1));
    b32   made  = size && ps->init(attrs, 2, 0, &size);
    b32   ok    = made &&
        ps->update(attrs, 0, PROC_THREAD_ATTRIBUTE_SECURITY_ENVIRONMENT, &r.env, sizeof(uz), 0, 0) &&
        (!n || ps->update(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, list, n*sizeof(uz), 0, 0));

    StartupInfoEx six = {};
    six.si.cb     = sizeof(six);
    six.si.flags  = STARTF_USESTDHANDLES | STARTF_FORCEOFFFEEDBACK;
    six.si.input  = std[0];
    six.si.output = std[1];
    six.si.error  = std[2];
    six.attrs     = attrs;
    i32 flags = CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP |
                CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT;
    ProcessInfo pi = {};
    ok    = ok && CreateProcessW(app, cmd, 0, 0, n>0, flags, env, 0, &six.si, &pi);
    r.err = ok ? 0 : GetLastError();
    if (made) {
        ps->del(attrs);
    }
    if (!ok) {
        ps->close(r.env);
        r.env = 0;
        SetLastError(r.err);
        r.why = concat(a, "it could not start a program in BaseContainer: ",
                       os_lasterr(0, a));
        return r;
    }
    r.process = pi.process;
    r.thread  = pi.thread;
    r.pid     = pi.pid;
    return r;
}

// One environment block of the suspended child: penv and psize where its
// address and size are (in the native or the 32-bit process
// parameters), wide their size. Each of vars (NAME=VALUE) replaces the
// child's own, or is added.
static b32 psecpatchat(uz h, Arena scratch, uz penv, uz psize, i32 wide, Slice<Str> vars)
{
    u64 envp = 0, size = 0;
    if (!ReadProcessMemory(h, (void *)penv, &envp, (uz)wide, 0) ||
        !ReadProcessMemory(h, (void *)psize, &size, (uz)wide, 0) ||
        size>(u64)1<<24 || size%2) {
        return 0;
    }
    c16 *old = alloc<c16>(&scratch, (iz)size/2 + 2);  // zeroed: it ends
    if (!ReadProcessMemory(h, (void *)(uz)envp, old, (uz)size, 0)) {
        return 0;
    }
    Slice<Str> env = {};
    for (c16 *p = old; *p;) {
        iz len = 0;
        for (; p[len]; len++) {}
        env = push(&scratch, env, fromwide(&scratch, p, len));
        p  += len + 1;
    }
    for (iz i = 0; i < vars.len; i++) {
        Str name = cut(vars[i], '=').head;
        b32 set  = 0;
        for (iz k = 0; k < env.len; k++) {
            Cut c = cut(env[k], '=');
            if (c.ok && c.head.len && equalfold(c.head, name)) {
                env[k] = vars[i];
                set    = 1;
            }
        }
        if (!set) {
            env = push(&scratch, env, vars[i]);
        }
    }
    c16 *block = envblock(&scratch, env);
    iz   units = 0;
    for (; block[units] || block[units+1]; units++) {}
    uz    bytes = (uz)(units + 2) * 2;
    void *at    = VirtualAllocEx(h, 0, bytes, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE);
    if (!at || (wide==4 && (u64)(uz)at+bytes > (u64)1<<32)) {
        return 0;
    }
    u64 addr = (uz)at, nsize = bytes;
    return WriteProcessMemory(h, at, block, bytes, 0) &&
           WriteProcessMemory(h, (void *)penv, &addr, (uz)wide, 0) &&
           WriteProcessMemory(h, (void *)psize, &nsize, (uz)wide, 0);
}

// The suspended child's environment given vars: PSEC put TMP, TEMP and
// LOCALAPPDATA in its own folder for the AppContainer when it made the
// process, where renames fail (uv's cache), and its programs would keep
// their temporary files in the AppContainer's profile. The block is read
// only once the child runs, so putting the run's values back here holds
// for it and all it starts. A 64-bit PEB (x64, ARM64): its parameters
// at 0x20, there the environment at 0x80 and its size at 0x3f0. A WOW64
// child's 32-bit PEB too: its parameters at 0x10, there the environment
// at 0x48 and its size at 0x290.
static b32 psecenv(uz h, Arena scratch, Slice<Str> vars)
{
    uz          ntdll = GetModuleHandleW((c16 *)u"ntdll.dll");
    NtQueryProc query = (NtQueryProc)
        (ntdll ? GetProcAddress(ntdll, (char *)"NtQueryInformationProcess") : 0);
    struct { iz exit; uz peb; uz mask; iz prio; uz pid; uz ppid; } pbi = {};
    if (!query || query(h, 0, &pbi, sizeof(pbi), 0)) {
        return 0;
    }
    uz pp = 0;
    if (!ReadProcessMemory(h, (void *)(pbi.peb + 0x20), &pp, sizeof(pp), 0) ||
        !psecpatchat(h, scratch, pp + 0x80, pp + 0x3f0, 8, vars)) {
        return 0;
    }
    uz peb32 = 0;
    if (!query(h, 26, &peb32, sizeof(peb32), 0) && peb32) {  // ProcessWow64Information
        u32 pp32 = 0;
        return ReadProcessMemory(h, (void *)(peb32 + 0x10), &pp32, 4, 0) &&
               psecpatchat(h, scratch, (uz)pp32 + 0x48, (uz)pp32 + 0x290, 4, vars);
    }
    return 1;
}

// The fixed drives' roots, "C:/": others (network, removable) never
// reach an AppContainer.
static Slice<Str> psecdrives(Arena *a)
{
    Slice<Str> r    = {};
    u32        mask = GetLogicalDrives();
    for (i32 i = 0; i < 26; i++) {
        c16 root[] = {(c16)('A' + i), ':', '\\', 0};
        if (mask>>i & 1 && GetDriveTypeW(root)==DRIVE_FIXED) {
            u8 s[] = {(u8)('A' + i), ':', '/'};
            r = push(a, r, clone(a, Str{s, 3}));
        }
    }
    return r;
}

// A plan's path ("C:/x") as Win32 writes it in a variable ("C:\x")
static Str psecslashes(Arena *a, Str p)
{
    Str r = clone(a, p);
    for (iz i = 0; i < r.len; i++) {
        r.data[i] = r[i]=='/' ? '\\' : r[i];
    }
    return r;
}

// The soft stop, as ctrlbreak sends it, from this launcher, which has
// left its own console (FreeConsole) for this. Attaching resets the
// standard handles, so they are put back.
static void psecbreak(Os *os, i32 pid)
{
    if (AttachConsole(pid)) {
        SetConsoleCtrlHandler(0, 1);
        GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, pid);
        FreeConsole();
    }
    for (i32 fd = 0; fd < 3; fd++) {
        SetStdHandle(-10 - fd, os->std[fd]);
    }
}

// What os_sandboxprobe tries last: cmd.exe in an environment that reads
// every fixed drive, which must exit 0 within 5 seconds, since some
// systems pass every other check and still cannot start a program in
// one (api.md, section 4). Why not goes in a.
static Str psectrial(Os *os, Psec *ps, Arena *a)
{
    c16 root[260];
    i32 n = GetEnvironmentVariableW((c16 *)u"SystemRoot", root, 200);
    if (n<=0 || n>=200) {
        return "SystemRoot is not set";
    }
    Str        sys = fromwide(a, root, n);
    Str        app = concat(a, sys, "\\System32\\cmd.exe");
    PsecPolicy pol = {};
    pol.ro = psecdrives(a);
    for (iz i = 0; i < pol.ro.len; i++) {
        pol.ro[i] = psecpath(a, pol.ro[i]);
    }
    Str spec = psecencode(a, &pol);
    uz  nul  = CreateFileW((c16 *)u"NUL", GENERIC_READ|GENERIC_WRITE, FILE_SHARE_ALL, 0,
                           OPEN_EXISTING, 0, 0);
    if (nul == INVALID_HANDLE_VALUE) {
        return "NUL could not be opened";
    }
    uz        std[3] = {nul, nul, nul};
    c16      *cmd    = towide(a, "cmd.exe /d /c exit 0").data;
    PsecChild c      = psecstart(ps, a, spec, towide(a, app).data, cmd, 0, std);
    CloseHandle(nul);
    if (c.why.len) {
        return c.why;
    }
    Str why = {};
    if (!psecconfined(c.process)) {
        why = "a trial command did not start inside an AppContainer";
    } else {
        ResumeThread(c.thread);
        i32 code = -1;
        if (WaitForSingleObject(c.process, 5000) != WAIT_OBJECT_0) {
            why = "a trial command did not finish within 5 seconds";
        } else if (!GetExitCodeProcess(c.process, &code) || code) {
            Buf b(a, 64);
            print(&b, "a trial command failed (exit 0x");
            printhex(&b, (u32)code, 8);
            print(&b, ")");
            why = finish(&b);
        }
    }
    TerminateProcess(c.process, 1);
    uz hs[] = {c.thread, c.process};
    closeall(hs, countof(hs));
    ps->close(c.env);
    (void)os;
    return why;
}

// In order, each failing with its reason: the 32-bit build, session 0
// (services, OpenSSH), already in an AppContainer, the API, its
// features, then a trial.
static SandboxProbe os_sandboxprobe(Os *os, Arena *a, Str)
{
    SandboxProbe r   = {};
    u32          sid = 1;
    if (sizeof(uz) != 8) {
        r.why = "the 32-bit build has no sandbox";
        return r;
    } else if (ProcessIdToSessionId(GetCurrentProcessId(), &sid) && !sid) {
        r.why = "session 0 (services, OpenSSH): programs that use USER32 cannot "
                "start in BaseContainer";
        return r;
    } else if (psecconfined(GetCurrentProcess())) {
        r.why = "already inside a sandbox";
        return r;
    }
    Psec ps = pseload();
    if (ps.why.len) {
        r.why = ps.why;
        return r;
    }
    Str why = psectrial(os, &ps, a);
    if (why.len) {
        r.why = why;
        return r;
    }
    Buf b(a, 16);
    print(&b, "psec 1.");
    print(&b, (i64)ps.minor);
    r.backend = SANDBOX_BASECONTAINER;
    r.detail  = finish(&b);
    return r;
}

[[noreturn]] static void psecexit(Os *os, Str msg, i32 code)
{
    os_print(os, 2, msg);
    ExitProcess(code);
}

[[noreturn]] static void psecfail(Os *os, Arena *a, Str why, i32 net = SBNET_FULL)
{
    Buf b(a, 128 + why.len);
    print(&b, "prospero: the sandbox did not start: ");
    print(&b, why);
    print(&b, net ? Str("\n") : Str("; [sandbox] mode = off runs commands unsandboxed\n"));
    psecexit(os, finish(&b), 126);
}

// Whether a run's job has processes left once its command has ended,
// given a moment for those ending with it, such as its console's host.
static b32 psecleft(uz job)
{
    for (i32 i = 0;; i++) {
        JobAccounting ja = {};
        if (!QueryInformationJobObject(job, 1, &ja, sizeof(ja), 0) || !ja.active) {
            return 0;
        } else if (i == 20) {
            return 1;
        }
        Sleep(10);
    }
}

// `prospero --sandbox --guard G -- LINE` (sandboxargs.cpp): LINE, the
// rest of the command line as written (cmd.exe's own /s /c "..."), in a
// new BaseContainer for the guard, inside a job of this launcher's,
// which waits for it and exits as it did. Never runs it unconfined. A
// soft stop comes as the event the engine made for this process
// (Spawn.stopevent), and goes on to the command's process group as
// CTRL_BREAK.
[[noreturn]] static void sandboxhost(Os *os, Arena a, Slice<Str> args, Str line)
{
    SandboxArgs sa = sandboxargs(&a, args.data, (i32)args.len, 1);
    if (sa.ok && (sa.confined || sa.state.len || sa.loader.len)) {
        sa.ok  = 0;
        sa.err = "--confined, --state and --loader are for Linux and macOS";
    }
    if (!sa.ok) {
        psecexit(os, concat(&a, concat(&a, "prospero: --sandbox: ", sa.err), "\n"), 2);
    }
    Str  inner = sandboxtail(line, sa.rest - 1);
    auto fail  = [&](Str why) { psecfail(os, &a, why, sa.net); };

    // Its console goes, so that it may attach to the command's
    FreeConsole();
    uz stop = 0;
    {
        Buf name(&a, 64);
        print(&name, "Local\\prospero-stop-");
        print(&name, (i64)GetCurrentProcessId());
        stop = OpenEventW(SYNCHRONIZE, 0, towide(&a, finish(&name)).data);
    }

    Read    rd    = os_read(os, &a, sa.guard, 1<<24);
    SbGuard guard = rd.err ? SbGuard{} : sbguarddecode(&a, rd.data);
    if (!guard.ok) {
        fail(sbguardwhy(rd.err ? Str{} : rd.data));
    } else if (guard.sandbox != SANDBOX_BASECONTAINER) {
        fail("its guard file names no sandbox for Windows");
    } else if (guard.sbfail) {
        fail("the test asked it to fail (PROSPERO_TEST_SANDBOX)");
    } else if (sizeof(uz) != 8) {
        fail("the 32-bit build has no sandbox");
    }
    Psec ps = pseload();
    if (ps.why.len) {
        fail(ps.why);
    }

    guard.net = sa.net;
    SandboxPlan p = sandboxplan(&a, &guard, 0);
    for (iz i = 0; i < p.mkdirs.len; i++) {
        os_mkdirs(os, a, p.mkdirs[i]);
    }
    Slice<Str> drives = psecdrives(&a);
    b32        fixed  = 0;
    for (iz i = 0; i < drives.len; i++) {
        fixed |= pathroot(p.cwd, 1)==3 && equalfold(takehead(p.cwd, 3), drives[i]);
    }
    if (p.cwd.len && !fixed) {
        fail("its working directory is not on a fixed drive, and a "
             "network or removable one is out of BaseContainer's reach");
    }
    PsecPolicy pol  = sandboxpsec(&a, os, &p, drives);
    psecfit(&ps, &a, &pol);
    Str        spec = psecencode(&a, &pol);

    // The run's environment, a TMP or TEMP programs could not write
    // moved into scratch, as sbconfine moves TMPDIR
    Slice<Str> env  = os_environ(os, &a);
    Slice<Str> vars = {};
    Str const  names[] = {"TMP", "TEMP", "LOCALAPPDATA"};
    for (i32 k = 0; k < 3; k++) {
        Str v = envget(env, names[k], 1);
        if (k < 2 && p.tmpdir.len) {
            Str real = v.len ? sbresolve(os, &a, v, 1) : Str{};  // the plan's spelling
            if (!real.len || !sandboxallows(&p, real, 1)) {
                v   = psecslashes(&a, p.tmpdir);
                env = envset(&a, env, names[k], v, 1);
            }
        }
        if (v.len) {
            vars = push(&a, vars, concat(&a, concat(&a, names[k], "="), v));
        }
    }
    // Tools' caches into the repository's own: in the block, which PSEC
    // keeps but for the three above
    env = sbcachesfor(os, &a, &p, env, SBC_WIN, {}, {});

    // The program by its full path, so that nothing is searched for
    Slice<Str> words = splitcmdline(&a, clone(&a, inner));
    Str        prog  = words.len ? words[0] : Str{};
    if (prog.len && !pathroot(prog, 1)) {
        prog = childpath(os, &a, env, prog);
    }
    if (!prog.len || os_stat(os, a, prog).type!=STAT_FILE) {
        Str name = words.len ? words[0] : Str("(none)");
        psecexit(os, concat(&a, concat(&a, "prospero: ", name),
                            ": The system cannot find the file specified\n"), 127);
    }

    // Each pin held open, without FILE_SHARE_DELETE, so that it cannot
    // move while the command runs, which would carry what it protects
    // out of its rule, and a link to a folder itself, for no other to take
    // its place: one missing needs nothing, nor does a file that the user
    // opened, which programs replace as they save it
    for (iz i = 0; i < pol.pins.len; i++) {
        if (os_stat(os, a, pol.pins[i]).type == STAT_FILE) {
            continue;
        }
        uz h = CreateFileW(towide(&a, pol.pins[i]).data, (i32)FILE_LIST_DIRECTORY|SYNCHRONIZE,
                           3, 0, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT, 0);
        i32 err = h==INVALID_HANDLE_VALUE ? GetLastError() : 0;
        if (err && err!=ERROR_FILE_NOT_FOUND && err!=ERROR_PATH_NOT_FOUND) {
            Str msg = concat(&a, concat(&a, "a protected folder could not be held (",
                                        pol.pins[i]), "): ");
            fail(concat(&a, msg, os_lasterr(os, &a)));
        }
    }

    c16      *wprog  = towide(&a, prog).data;
    c16      *winner = towide(&a, inner).data;
    c16      *wenv   = envblock(&a, env);
    PsecChild c      = psecstart(&ps, &a, spec, wprog, winner, wenv, os->std);
    if (c.err==ERROR_FILE_NOT_FOUND || c.err==ERROR_PATH_NOT_FOUND) {
        SetLastError(c.err);
        psecexit(os, concat(&a, concat(&a, concat(&a, "prospero: ", prog), ": "),
                            concat(&a, os_lasterr(os, &a), "\n")), 127);
    } else if (c.why.len) {
        fail(c.why);
    }
    uz         job = CreateJobObjectW(0, 0);
    JobLimits  lim = {};
    lim.flags = JOB_KILL_ON_JOB_CLOSE;
    Str why = {};
    if (!psecconfined(c.process)) {
        why = "the program did not start inside an AppContainer";
    } else if (!psecenv(c.process, a, vars)) {
        why = "the program's environment could not be set";
    } else if (!job ||
               !SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                        &lim, sizeof(lim)) ||
               !AssignProcessToJobObject(job, c.process)) {
        why = concat(&a, "the program could not be put in a job: ", os_lasterr(os, &a));
    }
    if (why.len) {
        TerminateProcess(c.process, 126);
        fail(why);
    }
    ResumeThread(c.thread);
    CloseHandle(c.thread);

    uz  hs[] = {c.process, stop};
    i32 nh   = stop ? 2 : 1;
    for (;;) {
        i32 w = WaitForMultipleObjects(nh, hs, 0, INFINITE);
        if (w == WAIT_OBJECT_0+1) {
            psecbreak(os, c.pid);
            nh = 1;
        } else if (w == WAIT_OBJECT_0) {
            break;
        } else {
            TerminateProcess(c.process, 1);
            break;
        }
    }
    i32 code = 1;
    GetExitCodeProcess(c.process, &code);
    if (nh==1+!!stop && psecleft(job)) {
        // They end with this process, and not later: it holds the pins,
        // which they could else move. Unsandboxed, the engine says so.
        os_print(os, 2, "[processes started by the command were still running "
                        "as it ended, so they were killed]\n");
    }
    if (code == STATUS_DLL_INIT_FAILED) {
        Buf b(&a, 256);
        print(&b, "prospero: ");
        print(&b, prog);
        print(&b, " could not start in the sandbox (0xC0000142: a DLL failed to "
                  "initialize)\n");
        os_print(os, 2, finish(&b));
    }
    ExitProcess(code);
}

// `prospero --sandbox-probe`: what os_sandboxprobe finds, one line.
// `prospero --sandbox-profile GUARD [NETWORK]`: the environment a run with
// that guard file, and the network named, would get (psecprofile).
// For tests and debugging.
[[noreturn]] static void sandboxmain(Os *os, Arena a, Slice<Str> args)
{
    if (args[1] == "--sandbox-probe") {
        SandboxProbe p = os_sandboxprobe(os, &a, {});
        Buf b(&a, 256);
        print(&b, sandboxnames[p.backend]);
        if (p.detail.len) {
            putbyte(&b, ' ');
            print(&b, p.detail);
        }
        if (p.why.len) {
            print(&b, ": ");
            print(&b, p.why);
        }
        putbyte(&b, '\n');
        os_print(os, 1, finish(&b));
        ExitProcess(p.backend==SANDBOX_OFF ? 1 : 0);
    }
    Str netname = args.len==4 ? args[3] : Str("full");
    i32 net     = sbnetof(netname);
    if ((args.len!=3 && args.len!=4) || netname!=sbnetnames[net]) {
        psecexit(os, "usage: prospero --sandbox-profile GUARDFILE [NETWORK]\n", 2);
    }
    Read    rd = os_read(os, &a, args[2], 1<<24);
    SbGuard bg = rd.err ? SbGuard{} : sbguarddecode(&a, rd.data);
    if (!bg.ok) {
        psecexit(os, "prospero: --sandbox-profile: bad guard file\n", 2);
    } else if (bg.sandbox == SANDBOX_OFF) {
        os_print(os, 1, "off\n");
        ExitProcess(0);
    } else if (bg.sandbox != SANDBOX_BASECONTAINER) {
        psecexit(os, "prospero: --sandbox-profile: not this system's backend\n", 1);
    }
    bg.net = net;
    SandboxPlan p   = sandboxplan(&a, &bg, 0);
    PsecPolicy  pol = sandboxpsec(&a, os, &p, psecdrives(&a));
    Psec        ps  = pseload();
    psecfit(&ps, &a, &pol);  // as the host would run it
    os_print(os, 1, psecprofile(&a, &pol));
    ExitProcess(0);
}

#if PROSPERO_GUI
// A GUI program run as a command at a console prompt has no standard
// output or error, so its messages would go nowhere: use its parent's
// console for those it lacks, as ctrlbreak does. The prompt has not
// waited for it, so they come after it. Redirected ones stay.
static void guiconsole(Os *os)
{
    b32 attached = 0;
    for (i32 fd = 1; fd < 3; fd++) {
        uz h = os->std[fd];
        if (h && h!=INVALID_HANDLE_VALUE && GetFileType(h)) {
            continue;
        } else if (!attached && !(attached = AttachConsole(ATTACH_PARENT_PROCESS))) {
            return;  // none: started from a desktop, say
        }
        os->fromconsole |= fd == 2;  // whose prompt may wait (os_fromterminal)
        h = CreateFileW((c16 *)u"CONOUT$", GENERIC_READ|GENERIC_WRITE, FILE_SHARE_ALL,
                        0, OPEN_EXISTING, 0, 0);
        if (h != INVALID_HANDLE_VALUE) {
            os->std[fd] = h;
            SetStdHandle(-10 - fd, h);
        }
    }
}
#endif

// The desktop helper, "prospero desktop" (deskwin32.cpp), which never returns
extern "C" [[noreturn]] void prospero_desktop();

// Exits once no spawn is under way, so that each child is in its job,
// whose closing then ends it
// prospero --tty-probe: a stand-in shell for testing terminals, as in
// main_posix.cpp, on a console instead: it reads key events, so that a
// resize arrives as an event too, and writes through the console, which
// ConPTY renders anew, so tests match its text and not its bytes. A hang
// up is CTRL_CLOSE_EVENT, and "busy" and "nohup" run "--tty-nap MS".
// "args" prints its arguments after its name as there: each in
// brackets, with controls, brackets and backslash as \xHH.

enum : i32 {
    PROBE_KEY_EVENT   = 1,
    PROBE_SIZE_EVENT  = 4,
    PROBE_INMODE      = 0x0008|0x0200,  // window events, VT input
    PROBE_OUTMODE     = 0x0001|0x0004,  // processed, VT output
};

struct ProbeRecord {  // INPUT_RECORD, a key or a buffer size
    c16 type;
    c16 pad;
    i32 down;   // the size's COORD in its own record
    c16 repeat;
    c16 vk;
    c16 scan;
    c16 ch;
    u32 state;
};
static_assert(sizeof(ProbeRecord) == 20);

struct ProbeScreen {  // CONSOLE_SCREEN_BUFFER_INFO
    c16 size[2];
    c16 cursor[2];
    c16 attr;
    c16 window[4];  // left, top, right, bottom, never negative
    c16 most[2];
};
static_assert(sizeof(ProbeScreen) == 22);

W32(b32, SetConsoleMode(uz, i32));
W32(b32, GetConsoleScreenBufferInfo(uz, ProbeScreen *));
W32(b32, ReadConsoleInputW(uz, ProbeRecord *, i32, i32 *));
W32(i32, GetCurrentDirectoryW(i32, c16 *));

static c16 probehup[1024];

static b32 __stdcall probeonclose(u32 type)
{
    if (type == CTRL_CLOSE_EVENT) {
        uz h = CreateFileW(probehup, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
        if (h != INVALID_HANDLE_VALUE) {
            i32 n = 0;
            WriteFile(h, (u8 *)"hup\n", 4, &n, 0);
            CloseHandle(h);
        }
        ExitProcess(129);
    }
    return 0;
}

static void probeline(Os *os, Arena scratch, Str s)
{
    os_print(os, 1, concat(&scratch, s, "\n"));
}

static void probesize(Os *os, Arena scratch, Str what, b32 px)
{
    ProbeScreen sc = {};
    GetConsoleScreenBufferInfo(os->std[1], &sc);
    Buf b(&scratch, 64);
    print(&b, what);
    print(&b, (i64)sc.window[2] - sc.window[0] + 1);
    print(&b, "x");
    print(&b, (i64)sc.window[3] - sc.window[1] + 1);
    if (px) {
        print(&b, " 0x0");  // a console knows no pixels
    }
    probeline(os, scratch, finish(&b));
}

static u8 probefloodbyte(i64 i)  // as main_posix.cpp's floodbyte
{
    return (u8)(i%64==63 ? '\n' : 'a' + (i/64 + i%64)%26);
}

// Run this program again as "--tty-nap MS" on this console, or detached.
static uz probenap(Os *os, Arena scratch, i64 ms, b32 detach)
{
    c16 exe[1024];
    i32 len = GetModuleFileNameW(0, exe, countof(exe));
    if (len<=0 || len>=countof(exe)) {
        return 0;
    }
    Buf b(&scratch, 2048);
    print(&b, "\"");
    print(&b, fromwide(&scratch, exe, len));
    print(&b, "\" --tty-nap ");
    print(&b, ms);
    Str16 line = towide(&scratch, finish(&b));
    StartupInfo si = {};
    si.cb = sizeof(si);
    ProcessInfo pi = {};
    i32 flags = detach ? DETACHED_PROCESS : 0;
    if (!CreateProcessW(exe, line.data, 0, 0, 0, flags, 0, 0, &si, &pi)) {
        return 0;
    }
    CloseHandle(pi.thread);
    if (detach) {
        CloseHandle(pi.process);
        return (uz)(u32)pi.pid;
    }
    return pi.process;
}

[[noreturn]] static void ttyprobe(Os *os, Arena a, Slice<Str> args)
{
    uz in  = os->std[0];
    uz out = os->std[1];
    SetConsoleMode(in, PROBE_INMODE);
    SetConsoleMode(out, PROBE_OUTMODE);
    probeline(os, a, "probe ready");

    u8  line[4096];
    iz  len  = 0;
    b32 pass = 0;  // the next line answers "Password: "
    for (;;) {
        iz nl = 0;
        for (; nl<len && line[nl]!='\n' && line[nl]!='\r'; nl++) {}
        if (nl == len) {
            len = len>countof(line)-8 ? 0 : len;
            ProbeRecord r[64];
            i32 n = 0;
            if (!ReadConsoleInputW(in, r, countof(r), &n) || !n) {
                ExitProcess(0);
            }
            for (i32 i = 0; i < n; i++) {
                if (r[i].type == PROBE_SIZE_EVENT) {
                    probesize(os, a, "winch ", 0);
                } else if (r[i].type==PROBE_KEY_EVENT && r[i].down && r[i].ch) {
                    for (i32 k = 0; k<(r[i].repeat ? r[i].repeat : 1); k++) {
                        if (len <= countof(line)-4) {
                            len += utf8encode(line+len, r[i].ch);
                        }
                    }
                }
            }
            continue;
        }

        Arena scratch = a;
        Str cmd = {line, nl};
        Cut c   = cut(cmd, ' ');
        Str arg = c.tail;
        Int n   = parseint(arg);
        if (pass) {
            // The console never echoes key events read this way, so the
            // password shows only as the program's slip
            pass = 0;
            Str say = concat(&scratch, "pass got ", cmd);
            probeline(os, scratch, "");
            probeline(os, scratch, say);
        } else if (c.head=="pass" && (!arg.len || n.ok)) {
            Sleep(arg.len ? (i32)n.val : 0);
            writeall(out, "Password: ");
            pass = 1;
        } else if (cmd=="cooked" || cmd=="raw") {
            probeline(os, scratch, cmd);  // a console's modes don't show
        } else if (c.head == "say") {
            probeline(os, scratch, arg);
        } else if (c.head=="lines" && n.ok) {
            for (i64 i = 1; i <= n.val; i++) {
                Buf b(&scratch, 32);
                print(&b, "line ");
                print(&b, i);
                probeline(os, scratch, finish(&b));
            }
        } else if (c.head == "title") {
            writeall(out, concat(&scratch, concat(&scratch, "\x1b]2;", arg), "\x07"));
        } else if (c.head == "size") {
            probesize(os, scratch, "size ", 1);
        } else if (c.head == "echo") {
            probeline(os, scratch, arg);
        } else if (c.head=="flood" && n.ok && n.val>=0) {
            u8 buf[4096];
            for (i64 i = 0; i < n.val;) {
                iz k = 0;
                for (; k<countof(buf) && i<n.val; k++, i++) {
                    buf[k] = probefloodbyte(i);
                }
                writeall(out, {buf, k});
            }
            probeline(os, scratch, "flood end");
        } else if (c.head == "env") {
            Str16 name = towide(&scratch, arg);
            c16   val[4096];
            i32   vlen = GetEnvironmentVariableW(name.data, val, countof(val));
            Str   say  = concat(&scratch, "env ", arg);
            if (vlen>0 && vlen<countof(val)) {
                say = concat(&scratch, say, "=");
                say = concat(&scratch, say, fromwide(&scratch, val, vlen));
            } else if (!vlen) {
                say = concat(&scratch, say, " unset");
            }
            probeline(os, scratch, say);
        } else if (cmd == "args") {
            Buf b(&scratch, 4096);
            print(&b, "args");
            for (iz i = 1; i < args.len; i++) {
                print(&b, " [");
                for (iz k = 0; k < args[i].len; k++) {
                    u8 ch = args[i][k];
                    if (ch<0x20 || ch==0x7f || ch=='[' || ch==']' || ch=='\\') {
                        print(&b, "\\x");
                        putbyte(&b, (u8)"0123456789abcdef"[ch>>4]);
                        putbyte(&b, (u8)"0123456789abcdef"[ch&15]);
                    } else {
                        putbyte(&b, ch);
                    }
                }
                putbyte(&b, ']');
            }
            probeline(os, scratch, finish(&b));
        } else if (c.head == "cwd") {
            c16 dir[1024];
            i32 dlen = GetCurrentDirectoryW(countof(dir), dir);
            dlen = dlen>0 && dlen<countof(dir) ? dlen : 0;
            Str d   = fromwide(&scratch, dir, dlen);
            Str say = concat(&scratch, "cwd ", d);
            probeline(os, scratch, say);
        } else if (c.head=="hup" && arg.len) {
            Str16 path = towide(&scratch, arg);
            if (path.len < countof(probehup)) {
                __builtin_memcpy(probehup, path.data, (uz)(path.len+1)*sizeof(c16));
                SetConsoleCtrlHandler((uz)probeonclose, 1);
                probeline(os, scratch, "hup set");
            }
        } else if (c.head=="sleep" && n.ok) {
            Sleep((i32)n.val);
            probeline(os, scratch, "slept");
        } else if (c.head=="busy" && n.ok) {
            uz h = probenap(os, scratch, n.val, 0);
            if (h) {
                WaitForSingleObject(h, -1);
                CloseHandle(h);
            }
            probeline(os, scratch, "busy done");
        } else if (c.head=="nohup" && n.ok) {
            Buf b(&scratch, 32);
            print(&b, "nohup ");
            print(&b, (i64)probenap(os, scratch, n.val*1000, 1));
            probeline(os, scratch, finish(&b));
        } else if (c.head=="exit" && n.ok) {
            ExitProcess((i32)n.val);
        } else if (cmd.len) {
            Str say = concat(&scratch, "? ", cmd);
            probeline(os, scratch, say);
        }
        iz rest = len - nl - 1;
        __builtin_memmove(line, line+nl+1, (uz)rest);
        len = rest;
    }
}


[[noreturn]] static void osexit(Os *os, i32 code)
{
    EnterCriticalSection(&os->spawn);
    ExitProcess(code);
}

// A crash says what it was on standard error before the process dies of
// it, as it would anyway: a window launched from a console runs
// detached, its standard error in gui.log, and this line is all its
// launch can report of a crash (#74). A vectored handler, since it runs
// before any frame-based dispatch and doesn't depend on that dispatch
// reaching the top-level filter. It sees every exception first, those
// that some code handles on purpose too, so it speaks only for a fault
// inside this executable's own image, where nothing handles one (no SEH
// here), and only once. It declines, and the process ends with the
// exception's code, as without it.
struct CrashRecord {
    u32          code;
    u32          flags;
    CrashRecord *next;
    void        *addr;
    u32          nparams;
    uz           params[15];
};
struct CrashPointers {
    CrashRecord *record;
    void        *context;
};
typedef i32 (__stdcall *CrashHandler)(CrashPointers *);
W32(void *, AddVectoredExceptionHandler(u32, CrashHandler));
static uz crashlo, crashhi;  // this executable's image
static i32 crashsaid;

static void crashhex(u8 *buf, i32 *len, uz v, i32 digits)
{
    buf[(*len)++] = '0';
    buf[(*len)++] = 'x';
    i32 shift = (i32)sizeof(uz)*8 - 4;
    while (shift>=digits*4 && !(v>>shift & 15)) shift -= 4;
    for (; shift >= 0; shift -= 4) {
        buf[(*len)++] = (u8)"0123456789ABCDEF"[v>>shift & 15];
    }
}

static i32 __stdcall crashfilter(CrashPointers *p)
{
    CrashRecord *r    = p->record;
    Str          what = {};
    switch (r->code) {
    case 0xc0000005: what = "an access violation";       break;
    case 0xc00000fd: what = "a stack overflow";          break;
    case 0xc000001d: what = "an illegal instruction";    break;
    case 0xc0000094: what = "an integer division by 0";  break;
    case 0xc0000095: what = "an integer overflow";       break;
    case 0x80000003: what = "a breakpoint";              break;
    case 0xc0000409: what = "a fail-fast";               break;
    }
    uz pc = (uz)r->addr;
    if (!what.len || pc<crashlo || pc>=crashhi || crashsaid++) {
        return 0;  // EXCEPTION_CONTINUE_SEARCH
    }
    u8  buf[256];
    i32 len    = 0;
    Str part[] = {"prospero: crashed with ", what, ", code "};
    for (i32 i = 0; i < countof(part); i++) {
        copybytes(buf+len, part[i].data, part[i].len);
        len += (i32)part[i].len;
    }
    crashhex(buf, &len, r->code, 8);
    Str at = r->code==0xc0000005 && r->nparams>=2 ? Str(", at address ") : Str(", at ");
    copybytes(buf+len, at.data, at.len);
    len += (i32)at.len;
    crashhex(buf, &len, at.len>5 ? r->params[1] : pc, 1);
    buf[len++] = '\n';
    i32 n = 0;
    WriteFile(GetStdHandle(-12), buf, len, &n, 0);
    return 0;
}

static void crashnote()
{
    u8 *base = (u8 *)GetModuleHandleW(0);
    i32 nt   = 0;
    copybytes(&nt, base+0x3c, 4);  // e_lfanew
    u32 size = 0;
    copybytes(&size, base+nt+0x50, 4);  // OptionalHeader.SizeOfImage
    crashlo = (uz)base;
    crashhi = (uz)base + size;
    AddVectoredExceptionHandler(0, crashfilter);
}

// PROSPERO_TEST_CRASH: crash on purpose, with an access violation, for
// the checks of what a crash says. "detached" crashes only the window a
// launch from a console starts, and not the launch.
static void crashtest(Os *os, Arena a, Slice<Str> args)
{
    Str v = os_getenv(os, &a, "PROSPERO_TEST_CRASH");
    if (!v.len) {
        return;
    }
    b32 detached = 0;
    for (iz i = 1; i < args.len; i++) {
        detached |= args[i] == "--detached";
    }
    if (!(v == "detached") || detached) {
        u8 *volatile bad = (u8 *)(uz)0x44;  // opaque, or GCC warns
        *bad = 0;
    }
}

#if PROSPERO_GUI
// GUI builds start in the CRT, whose wWinMain (gui_win32.cpp) calls this.
extern "C" void prospero_main()
#else
extern "C" __attribute((force_align_arg_pointer))
void mainCRTStartup()
#endif
{
    Os os = {};
    QueryPerformanceFrequency(&os.freq);
    InitializeCriticalSectionAndSpinCount(&os.spawn, 4000);
    InitializeCriticalSectionAndSpinCount(&os.console, 4000);
    for (i32 fd = 0; fd < 3; fd++) {
        os.std[fd] = GetStdHandle(-10 - fd);
    }
    uz kernel32  = GetModuleHandleW((c16 *)u"kernel32.dll");
    os.finalpath = (u32 (__stdcall *)(uz, c16 *, u32, u32))
                   GetProcAddress(kernel32, (char *)"GetFinalPathNameByHandleW");
    uz ntdll     = GetModuleHandleW((c16 *)u"ntdll.dll");
    os.ntcreate  = (i32 (__stdcall *)(uz *, u32, NtAttrs *, NtIo *, i64 *, u32, u32,
                                      u32, u32, void *, u32))
                   GetProcAddress(ntdll, (char *)"NtCreateFile");
    os.ntset     = (i32 (__stdcall *)(uz, NtIo *, void *, u32, i32))
                   GetProcAddress(ntdll, (char *)"NtSetInformationFile");
    os.ntlist    = (i32 (__stdcall *)(uz, uz, uz, uz, NtIo *, void *, u32, i32, u8,
                                      NtName *, u8))
                   GetProcAddress(ntdll, (char *)"NtQueryDirectoryFile");
    os.nterror   = (i32 (__stdcall *)(i32))
                   GetProcAddress(ntdll, (char *)"RtlNtStatusToDosError");
    ptyload(&os, kernel32);
    os.setthreadinfo = (b32 (__stdcall *)(uz, i32, void *, u32))
                       GetProcAddress(kernel32, (char *)"SetThreadInformation");
    os.setprocinfo   = (b32 (__stdcall *)(uz, i32, void *, u32))
                       GetProcAddress(kernel32, (char *)"SetProcessInformation");
    os.meminfo = (b32 (__stdcall *)(uz, void *, u32))
                 GetProcAddress(kernel32, (char *)"K32GetProcessMemoryInfo");
    if (!os.meminfo) {
        uz psapi   = LoadLibraryW((c16 *)u"psapi.dll");
        os.meminfo = !psapi ? 0 : (b32 (__stdcall *)(uz, void *, u32))
                     GetProcAddress(psapi, (char *)"GetProcessMemoryInfo");
    }
    jobcheck(&os);

    // No dialogs from a crashing child, or from a missing disk
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX |
                 SEM_NOOPENFILEERRORBOX);
    crashnote();

    // A 32-bit process has 2 GiB of address space, which XP fragments
    // into pieces of at most 1 GiB: every reservation is small there.
    iz      cap = sizeof(void *)==8 ? (iz)1<<34 : (iz)1<<26;
    Region *r   = os_reserve(&os, cap);
    if (!r) {
        os_oom();
    }
    Arena a = newarena(r);

    c16 *cmd = GetCommandLineW();
    iz   len = 0;
    for (; cmd[len]; len++) {}
    Str        line = fromwide(&a, cmd, len);
    Slice<Str> args = splitcmdline(&a, clone(&a, line));  // which it rewrites
    crashtest(&os, a, args);

    if (args.len>2 && args[1]=="--tty-nap") {
        Sleep((i32)parseint(args[2]).val);
        ExitProcess(0);
    } else if (args.len>1 && args[1]=="--tty-probe") {
        ttyprobe(&os, a, args);
    } else if (args.len>1 && args[1]=="--sandbox") {
        sandboxhost(&os, a, args, line);
    } else if (args.len>1 && (args[1]=="--sandbox-probe" || args[1]=="--sandbox-profile")) {
        #if PROSPERO_GUI
        guiconsole(&os);
        #endif
        sandboxmain(&os, a, args);
    }

    if (args.len>1 && args[1]=="desktop") {
        prospero_desktop();
    }
    #if PROSPERO_GUI
    if (guiwanted(args.data, (i32)args.len)) {
        osexit(&os, gui_main(&os, a, args.data, (i32)args.len));
    }
    guiconsole(&os);
    #endif
    osexit(&os, app_main(&os, a, args.data, (i32)args.len));
}
