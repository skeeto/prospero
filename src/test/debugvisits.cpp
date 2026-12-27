// What a breakpoint on each line of a plugin's stops at, for
// tests/debugvisits.py, which knows how often the lines run:
//
//   $ prospero_test --visits g.wasm g.c /visits/g.c
//
// The source is under the path that the module's debug info has for it.
// For each line with a mark, //@, this prints "break LINE AT STOPS", where
// AT is the line that the breakpoint moved to, 0 for none; then, stepping
// into all from the line marked //@go on, "step LINE STOPS" for each line
// that it stopped at.
// This is free and unencumbered software released into the public domain.

static Str dvread(Arena *a, char *path)
{
    Str   r = {};
    FILE *f = fopen(path, "rb");
    if (f) {
        iz cap = 4<<20;
        r.data = alloc<u8>(a, cap);
        r.len  = (iz)fread(r.data, 1, (uz)cap, f);
        fclose(f);
    }
    return r;
}

static DbRig *dvrig(Arena *a, Str wasm, Str path, i32 line, Str text)
{
    DbRig   *r = dbrig(a, wasm);
    DbgBreak b = {};
    b.id     = 1;
    b.source = path;
    b.line   = line;
    b.text   = dbgtext(text);
    dbgkeep(r->os, &r->d, push(a, Slice<DbgBreak>{}, b), r->x);
    dbload(r);
    dbtool(r, "visits");
    dbrun(r);
    return r;
}

static int debugvisits(Arena *a, char **args)
{
    enum : i32 { STOPS = 1000, STEPS = 20000 };
    Str wasm   = dvread(a, args[0]);
    Str source = dvread(a, args[1]);
    Str path   = {(u8 *)args[2], (iz)strlen(args[2])};
    Str go     = {};
    i32 from   = 0;
    i32 line   = 1;
    for (Str rest = source; rest.len; line++) {
        Cut c = cut(rest, '\n');
        rest = c.tail;
        if (find(c.head, "//@") < 0) {
            continue;
        }
        if (find(c.head, "//@go") >= 0) {
            from = line;
            go   = c.head;
        }
        Arena  x  = *a;
        DbRig *r  = dvrig(&x, wasm, path, line, c.head);
        i32    at = r->p->npoints ? r->p->points[0].line : 0;
        i32    n  = 0;
        for (; plugheld(r->p) && n<STOPS; n++) {
            dbgo(r, GO_ON);
            dbrun(r);
        }
        printf("break %d %d %d\n", (int)line, (int)at, (int)n);
        plugfree(r->p);
    }
    if (!from) {
        fprintf(stderr, "prospero_test: %s: no line has //@go\n", args[1]);
        return 1;
    }

    i32   *stops = alloc<i32>(a, line);
    DbRig *r     = dvrig(a, wasm, path, from, go);
    for (i32 n = 0; plugheld(r->p) && n<STEPS; n++) {
        Arena            x = r->x;
        Slice<PlugFrame> f = plugframes(r->p, &x);
        if (f.len && f[0].line>0 && f[0].line<line) {
            stops[f[0].line]++;
        }
        dbgo(r, GO_INTO);
        dbrun(r);
    }
    for (i32 i = 0; i < line; i++) {
        if (stops[i]) {
            printf("step %d %d\n", (int)i, (int)stops[i]);
        }
    }
    plugfree(r->p);
    return 0;
}
