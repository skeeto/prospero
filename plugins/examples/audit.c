// audit: log every tool call, and every question about one, to a file
//
// An observer: each record the manifest names goes as one JSON line to
// audit.jsonl in the plugin's own directory. Appending waits on the file
// system, which Prospero does on its own time while this call waits.
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o audit.wasm audit.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero_util.h"

prospero_manifest("audit.json");

int prospero_on_record(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = newarena();

    Str dropped = jsonraw(&scratch, INPUT, S("/dropped"));
    if (dropped.len && !equals(dropped, S("0"))) {
        logstr(PROSPERO_WARN, concat(&scratch, S("records dropped: "), dropped));
    }

    Str line = jsonraw(&scratch, INPUT, S("/record"));
    if (!line.data) {
        return 0;
    }
    line = concat(&scratch, line, S("\n"));  // in place: line is last
    i32 err = prospero_fs_write(prospero_lit("audit.jsonl"), line.data,
                                (i32)line.len, PROSPERO_APPEND);
    if (err) {
        logstr(PROSPERO_ERROR, S("could not append to audit.jsonl"));
    }
    return 0;
}
