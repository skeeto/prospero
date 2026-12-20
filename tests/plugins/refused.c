// refused: modules Prospero's tests expect it to refuse, one per macro:
//   UNSTABLE  imports wasi_unstable.fd_write, an older WASI's
//   WASINAME  imports wasi_snapshot_preview1.fd_nosuch, which isn't one
//             of WASI preview 1's
//   ENV       imports env.compute, which its build left undefined
//   EMSCJS    imports env._emscripten_system, Emscripten's for
//             JavaScript to provide
//   EMSCJMP   imports env.invoke_ii, Emscripten's setjmp in JavaScript
//   MEMORY    imports env.memory, which isn't a function (built with
//             --import-memory)
//   WRONGSIG  imports prospero.input with the wrong type
//   UNKNOWN   imports prospero.nosuch, which isn't one of Prospero's
//   WRONGSIG64  for wasm64: imports prospero.input with a 64-bit size
//   WASI64    for wasm64: imports wasi_snapshot_preview1.fd_write with
//             64-bit pointers and sizes
//   EMSC64    for wasm64, loaded: imports Emscripten's
//             env.emscripten_notify_memory_growth, whose size_t is i64
//   PTR64     for wasm64: loads, then by its input's length mod 3 passes
//             prospero_log its memory's end with length 0 (allowed) or
//             1, or 4 GiB past its start, which Prospero must trap on
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#define IMPORT(name) __attribute((import_module("prospero"), import_name(#name)))

#if UNSTABLE
__attribute((import_module("wasi_unstable"), import_name("fd_write")))
int fd_write(int fd, void *iovs, int niovs, int *written);
int prospero_on_tool_call(int len) { return fd_write(1, 0, len, 0); }
#elif WASINAME
__attribute((import_module("wasi_snapshot_preview1"), import_name("fd_nosuch")))
int fd_nosuch(int fd);
int prospero_on_tool_call(int len) { return fd_nosuch(len); }
#elif ENV
__attribute((import_module("env"), import_name("compute")))
int compute(int);
int prospero_on_tool_call(int len) { return compute(len); }
#elif EMSCJS
__attribute((import_module("env"), import_name("_emscripten_system")))
int emscripten_system(char *);
int prospero_on_tool_call(int len) { return emscripten_system(0) + len; }
#elif EMSCJMP
__attribute((import_module("env"), import_name("invoke_ii")))
int invoke_ii(int, int);
int prospero_on_tool_call(int len) { return invoke_ii(0, len); }
#elif MEMORY
static int calls;
int prospero_on_tool_call(int len) { return calls++ + len; }
#elif WRONGSIG
IMPORT(input) long long prospero_input(void *dst);
int prospero_on_tool_call(int len) { return (int)prospero_input(0) + len; }
#elif WRONGSIG64
IMPORT(input) int prospero_input(void *dst, __SIZE_TYPE__ cap);
int prospero_on_tool_call(int len) { return prospero_input(0, 0) + len; }
#elif WASI64
__attribute((import_module("wasi_snapshot_preview1"), import_name("fd_write")))
int fd_write(int fd, void *iovs, __SIZE_TYPE__ niovs, __SIZE_TYPE__ *written);
int prospero_on_tool_call(int len) { return fd_write(1, 0, 0, 0) + len; }
#elif EMSC64
__attribute((import_module("env"), import_name("emscripten_notify_memory_growth")))
void emscripten_notify_memory_growth(__SIZE_TYPE__ memory_index);
int prospero_on_tool_call(int len) { emscripten_notify_memory_growth(0); return len; }
#elif PTR64
IMPORT(log) void prospero_log(int level, void *msg, int len);
int prospero_on_tool_call(int len)
{
    unsigned long long end = __builtin_wasm_memory_size(0) * 65536ull;
    switch (len % 3) {
    case 0:  prospero_log(1, (void *)end, 0); break;
    case 1:  prospero_log(1, (void *)end, 1); break;
    default: prospero_log(1, (void *)((1ull << 32) + 16), 5); break;
    }
    return 0;
}
#elif UNKNOWN
IMPORT(nosuch) int prospero_nosuch(void);
int prospero_on_tool_call(int len) { return prospero_nosuch() + len; }
#endif
