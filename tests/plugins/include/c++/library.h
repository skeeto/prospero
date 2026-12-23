// What inlines.cpp calls as a library: a folder include/c++ is a
// toolchain's, for Prospero's debugger, so none of these lines are the
// plugin's own.
//
// This is free and unencumbered software released into the public domain.

template<typename F>
static inline __attribute((always_inline)) int applied(F f, int v)
{
    int r = f(v);
    return r + 1;
}

template<typename F, typename G>
__attribute((noinline)) static int mixed(F f, G g, int v)
{
    int r = f(v);
    r = g(r) + g(r + 1);
    r += f(r);
    return r;
}
