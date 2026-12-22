// See lines.c.

static volatile int zero;

static inline int die(int n)
{
    if (n == zero) {
        __builtin_trap();  //@trap
    }
    return n;
}
