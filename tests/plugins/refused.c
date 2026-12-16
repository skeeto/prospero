// refused: modules Prospero's tests expect it to refuse, one per macro:
//   AGENT     imports prospero.agent_http_open, which this version doesn't
//             provide
//   WRONGSIG  imports prospero.input with the wrong type
//   UNKNOWN   imports prospero.nosuch, which isn't one of Prospero's
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#define IMPORT(name) __attribute((import_module("prospero"), import_name(#name)))

#if AGENT
IMPORT(agent_http_open) int prospero_agent_http_open(void *req, int reqlen, void *body,
                                                     int bodylen);
int prospero_on_tool_call(int len) { return prospero_agent_http_open(0, len, 0, 0); }
#elif WRONGSIG
IMPORT(input) long long prospero_input(void *dst);
int prospero_on_tool_call(int len) { return (int)prospero_input(0) + len; }
#elif UNKNOWN
IMPORT(nosuch) int prospero_nosuch(void);
int prospero_on_tool_call(int len) { return prospero_nosuch() + len; }
#endif
