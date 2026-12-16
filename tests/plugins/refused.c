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
#elif UNKNOWN
IMPORT(nosuch) int prospero_nosuch(void);
int prospero_on_tool_call(int len) { return prospero_nosuch() + len; }
#endif
