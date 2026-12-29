// imports: every import prospero.h declares, so that Prospero's tests
// load it as wasm32 and wasm64 and find each of the right type. Never
// called: its export only keeps the calls.
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

__attribute((export_name("imports")))
int imports(void)
{
    prospero_Stat st;
    int r = 0;
    r += prospero_input(0, 0);
    r += prospero_body(0, 0);
    r += prospero_reply(0, 0);
    r += prospero_reply_body(0, 0);
    r += prospero_display(0, 0);
    prospero_log(PROSPERO_INFO, 0, 0);
    r += prospero_json_text(0, 0, 0, 0, 0, 0);
    r += prospero_json_raw(0, 0, 0, 0, 0, 0);
    r += (int)prospero_time();
    prospero_random(0, 0);
    r += prospero_sleep(0);
    r += prospero_fs_read(0, 0, 0, 0, 0);
    r += prospero_fs_write(0, 0, 0, 0, 0);
    r += prospero_fs_stat(0, 0, &st);
    r += prospero_fs_list(0, 0, 0, 0);
    r += prospero_fs_mkdir(0, 0);
    r += prospero_fs_remove(0, 0);
    r += prospero_http_open(0, 0, 0, 0);
    r += prospero_http_head(0, 0, 0);
    r += prospero_http_read(0, 0, 0);
    prospero_http_close(0);
    r += prospero_net_open(0, 0, 0, 0);
    r += prospero_net_tls(0);
    r += prospero_net_read(0, 0, 0, 0);
    r += prospero_net_line(0, 0, 0, 0);
    r += prospero_net_write(0, 0, 0, 0);
    prospero_net_close(0);
    r += prospero_agent_fs_read(0, 0, 0, 0, 0);
    r += prospero_agent_fs_write(0, 0, 0, 0, 0);
    r += prospero_agent_fs_stat(0, 0, &st);
    r += prospero_agent_fs_list(0, 0, 0, 0);
    r += prospero_agent_http_open(0, 0, 0, 0);
    r += prospero_notify(0, 0, 0, 0, 0);
    r += prospero_job_read(0, 0, 0, 0, 0, 0);
    r += prospero_compact(0, 0, 0, 0, 0);
    return r;
}
