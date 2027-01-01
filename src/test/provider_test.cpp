// Provider tests: URLs, classification, Retry-After, backoff, discovery,
// argument repair, streamed chunks, request encoding, and text cycles

static Str urlshow(Arena *a, Str s)
{
    Url u = parseurl(s);
    if (!u.ok) {
        return "invalid";
    }
    Buf b(a, 128);
    print(&b, urlorigin(a, u));
    putbyte(&b, ' ');
    print(&b, u.path);
    return finish(&b);
}

// Feed chunks (JSON texts) into a partial response.
static Partial *feed(Arena *a, Str *chunks, iz n, Slice<Delta> *deltas)
{
    Partial *p = newpartial(a);
    for (iz i = 0; i < n; i++) {
        JsonDoc d = jsonparse(a, chunks[i]);
        Chunk   c = applychunk(p, d.root, a);
        for (iz k = 0; deltas && k<c.deltas.len; k++) {
            *deltas = push(a, *deltas, c.deltas[k]);
        }
    }
    return p;
}

static Str blocksshow(Arena *a, Slice<Block> blocks)
{
    Buf b(a, 256);
    for (iz i = 0; i < blocks.len; i++) {
        Block *k = &blocks[i];
        if (i) putbyte(&b, '|');
        print(&b, blockname(k->type));
        putbyte(&b, ':');
        if (k->type == BLOCK_CALL) {
            print(&b, k->id);
            putbyte(&b, ',');
            print(&b, k->name);
            putbyte(&b, ',');
            print(&b, k->args);
        } else {
            print(&b, k->text);
        }
    }
    return finish(&b);
}

// The messages of a request in letters: the user's (U), the assistant's
// (A) or its calls (C), a tool's result (T), and what the harness has the
// assistant say between two of the user's (k).
static Str ordershow(Arena *a, Str body)
{
    Buf     b(a, 64);
    JsonDoc d = jsonparse(a, body);
    for (Json *m = jsonget(d.root, "messages")->child; m; m = m->next) {
        Str role = jsonstr(jsonget(m, "role"));
        putbyte(&b, role=="user" ? 'U' : role=="tool" ? 'T' :
                    jsonget(m, "tool_calls")->type==JSON_ARRAY ? 'C' :
                    jsonstr(jsonget(m, "content"))=="Ok." ? 'k' : 'A');
    }
    return finish(&b);
}

static void test_provider(Test *t)
{
    Arena *a = &t->perm;

    // An attached PDF's images, labelled, each after a caption naming it;
    // one with no label, or not sent, has none
    {
        ModelConf mc = {};
        mc.name = "m";
        MsgImage g[3] = {};
        g[0].mime  = "image/png";
        g[0].b64   = "QUJD";
        g[0].label = "image 3 (page 2) of x.pdf";
        g[1].mime  = "image/jpeg";
        g[1].b64   = "REVG";
        g[2].mime  = "image/png";
        g[2].label = "image 4 (page 2) of x.pdf";
        g[2].alt   = "[image lost: img/3.png, its file could not be read]";
        Msg h[1] = {};
        h[0].role   = ROLE_USER;
        h[0].text   = "look";
        h[0].images = {g, 3, 3};
        ChatReq r = {};
        r.mc      = &mc;
        r.tools   = "[]";
        r.history = {h, 1, 1};
        Arena tmp = *a;
        tmp.beg  += (tmp.end - tmp.beg)/2;
        Str  one  = encodechat(a, tmp, &r);
        Str  rest = cuthead(one, find(one, "[{\"type\":\"text\""));
        expect(t, "user image captions", takehead(rest, find(rest, ",\"tools\"")),
               "[{\"type\":\"text\",\"text\":\"look\"},{\"type\":\"text\",\"text\":"
               "\"Image 3 (page 2) of x.pdf:\"},{\"type\":\"image_url\",\"image_url\":{\"url\":"
               "\"data:image/png;base64,QUJD\"}},{\"type\":\"image_url\",\"image_url\":{\"url\":"
               "\"data:image/jpeg;base64,REVG\"}},{\"type\":\"text\",\"text\":\"[image lost: "
               "img/3.png, its file could not be read]\"}]}]");
    }

    // URLs
    {
        expect(t, "url plain", urlshow(a, "http://localhost/"), "http://localhost:80 /");
        expect(t, "url bare", urlshow(a, "http://h"), "http://h:80 /");
        expect(t, "url port and query", urlshow(a, "HTTPS://h:8443/v1?x=1"),
               "https://h:8443 /v1?x=1");
        expect(t, "url ipv6", urlshow(a, "http://[::1]:8080/x"), "http://[::1]:8080 /x");
        expect(t, "url ftp", urlshow(a, "ftp://h/"), "invalid");
        expect(t, "url empty host", urlshow(a, "http:///x"), "invalid");
        expect(t, "url credentials", urlshow(a, "http://u:p@h/"), "invalid");
        expect(t, "url port 0", urlshow(a, "http://h:0/"), "invalid");
        expect(t, "url port big", urlshow(a, "http://h:65536/"), "invalid");
        expect(t, "url no scheme", urlshow(a, "localhost:80"), "invalid");
        expect(t, "url query only", urlshow(a, "http://h?x"), "invalid");

        Str local[] = {"localhost", "LOCALHOST", "127.0.0.1", "127.9.9.9", "10.0.0.1",
                       "172.16.0.1", "172.31.255.255", "192.168.0.10", "169.254.1.1",
                       "box.local", "[::1]", "x.localhost"};
        Str remote[] = {"example.com", "8.8.8.8", "172.32.0.1", "172.15.0.1",
                        "192.169.0.1", "local", "1.2.3", "1.2.3.4.5", "300.1.1.1"};
        for (iz i = 0; i < countof(local); i++) {
            expect(t, local[i], istr(a, localhost(local[i])), "1");
        }
        for (iz i = 0; i < countof(remote); i++) {
            expect(t, remote[i], istr(a, localhost(remote[i])), "0");
        }

        expect(t, "apiurl /", apiurl(a, "http://h/", "models"), "http://h/v1/models");
        expect(t, "apiurl /v1", apiurl(a, "http://h/v1", "models"), "http://h/v1/models");
        expect(t, "apiurl /v1/", apiurl(a, "http://h/v1/", "chat/completions"),
               "http://h/v1/chat/completions");
        expect(t, "apiurl prefix", apiurl(a, "https://h/api", "models"),
               "https://h/api/v1/models");
        expect(t, "apiurl full", apiurl(a, "https://h/auto/chat/completions", "models"),
               "https://h/auto/models");
        expect(t, "apiurl full chat", apiurl(a, "https://h/auto/chat/completions/",
                                             "chat/completions"),
               "https://h/auto/chat/completions");
        expect(t, "apiurl full v1", apiurl(a, "https://h/v1/chat/completions", "models"),
               "https://h/v1/models");
        expect(t, "apiurl full v4", apiurl(a, "https://h/api/v4/chat/completions",
                                           "chat/completions/control"),
               "https://h/api/v4/chat/completions/control");
        expect(t, "apiurl full messages", apiurl(a, "https://h/x/messages",
                                                 "models?limit=1000"),
               "https://h/x/models?limit=1000");
    }

    // OpenCode's inference takes the conversation's ID in
    // x-opencode-session, and only at its own host
    {
        Endpoint ep = {};
        ep.url = "https://opencode.ai/inference/go/openai/v1";
        Str h = authheaders(a, &ep, "text/event-stream", {},
                            "20260101-000000-abcd");
        expect(t, "opencode session header",
               istr(a, find(h, "x-opencode-session: 20260101-000000-abcd\r\n")>=0), "1");
        Str none = authheaders(a, &ep, "application/json");
        expect(t, "opencode header needs a session",
               istr(a, find(none, "x-opencode-session")>=0), "0");

        Str hosts[][2] = {
            {"https://api.opencode.ai/v1", "1"},
            {"https://opencode.ai:443/v1", "1"},
            {"https://OPENCODE.AI/v1", "1"},
            {"https://api.openai.com/v1", "0"},
            {"https://opencode.ai.example/v1", "0"},
            {"https://xopencode.ai/v1", "0"},
        };
        for (iz i = 0; i < countof(hosts); i++) {
            ep.url = hosts[i][0];
            Str x = authheaders(a, &ep, "application/json", {}, "sid");
            expect(t, hosts[i][0],
                   istr(a, find(x, "x-opencode-session: sid\r\n")>=0), hosts[i][1]);
        }
    }

    // Classification
    {
        struct { i32 status; Str text; i32 want; } cases[] = {
            {500, "{\"error\":{\"message\":\"Failed to parse tool call arguments as JSON\"}}", CLASS_DETERMINISTIC},
            {500, "Context size has been exceeded.", CLASS_TRANSIENT},
            {400, "{\"error\":{\"type\":\"exceed_context_size_error\"}}", CLASS_OVERFLOW},
            {400, "This model's maximum context length is 8192 tokens", CLASS_OVERFLOW},
            {400, "{\"error\":{\"code\":\"invalid_parameter_error\",\"message\":"
                  "\"Range of input length should be [1, 983616]\","
                  "\"type\":\"invalid_request_error\"}}", CLASS_OVERFLOW},
            {400, "{\"error\":{\"code\":\"invalid_parameter_error\",\"message\":"
                  "\"Range of max_tokens should be [1, 65536]\","
                  "\"type\":\"invalid_request_error\"}}", CLASS_DETERMINISTIC},
            {400, "Error rendering prompt with jinja template", CLASS_DETERMINISTIC},
            {400, "bad request", CLASS_DETERMINISTIC},
            {401, "", CLASS_FATAL},
            {403, "", CLASS_FATAL},
            {404, "", CLASS_DETERMINISTIC},
            {408, "", CLASS_TRANSIENT},
            {429, "slow down", CLASS_TRANSIENT},
            {429, "{\"error\":{\"details\":{\"error_code\":\"enforced_spend_limit_reached\"}}}", CLASS_LIMIT},
            {429, "You exceeded your current quota", CLASS_LIMIT},
            {402, "", CLASS_LIMIT},
            {502, "", CLASS_TRANSIENT},
            {503, "Loading model", CLASS_TRANSIENT},
            {529, "overloaded", CLASS_TRANSIENT},
            {599, "", CLASS_TRANSIENT},
            {0, "boom", CLASS_TRANSIENT},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Buf name(a, 64);
            print(&name, "classify ");
            print(&name, (i64)cases[i].status);
            putbyte(&name, ' ');
            print(&name, cases[i].text);
            expect(t, finish(&name), classname(classify(cases[i].status, cases[i].text)),
                   classname(cases[i].want));
        }
        expect(t, "errormessage object",
               errormessage(a, "{\"error\":{\"message\":\"m1\",\"code\":5}}"), "m1");
        expect(t, "errormessage string", errormessage(a, "{\"error\":\"m2\"}"), "m2");
        expect(t, "errormessage top", errormessage(a, "{\"message\":\"m3\"}"), "m3");
        expect(t, "errormessage text", errormessage(a, "  plain text \n"), "plain text");
    }

    // A server that wants the roles to take turns, calls and results aside:
    // told by its refusal, and then the assistant has a word before a user
    // message that follows another, or a tool's result, and before the one
    // that holds the images of results (I)
    {
        struct { Str text; Str want; } refusals[] = {
            {"While executing CallExpression at line 48: {{- raise_exception('After the "
             "optional system message, con...\nError: Jinja Exception: After the optional "
             "system message, conversation roles must alternate user and assistant roles "
             "except for tool calls and results.", "1"},
            {"Conversation roles must alternate user/assistant/user/assistant/...", "1"},
            {"Unexpected role 'user' after role 'tool'", "1"},
            {"Unexpected role 'system' after role 'tool'", "0"},
            {"Error rendering prompt with jinja template", "0"},
        };
        for (iz i = 0; i < countof(refusals); i++) {
            expect(t, concat(a, "roles refused ", refusals[i].text),
                   istr(a, rolesrefused(refusals[i].text)), refusals[i].want);
        }
        expect(t, "roles class", classname(classify(500, refusals[1].text)), "deterministic");

        struct { Str turns; Str any; Str alternate; } orders[] = {
            {"UCTCTAU",   "UCTCTAU",   "UCTCTAU"},
            {"UCTU",      "UCTU",      "UCTkU"},       // a Stop, or steering
            {"UCTAUCTU",  "UCTAUCTU",  "UCTAUCTkU"},   // a todo list ticked off
            {"UUAU",      "UUAU",      "UkUAU"},
            {"UCTTUUCTA", "UCTTUUCTA", "UCTTkUkUCTA"},
            {"UCIA",      "UCTUA",     "UCTkUA"},
            {"UCIU",      "UCTUU",     "UCTkUkU"},
            {"UCI",       "UCTU",      "UCTkU"},
        };
        ModelConf mc = {};
        mc.name = "m";
        Block said = {}, call = {};
        said.type = BLOCK_TEXT;
        said.text = "Done.";
        call.type = BLOCK_CALL;
        call.id   = "c1";
        call.name = "read";
        call.args = "{}";
        for (iz i = 0; i < countof(orders); i++) {
            Msg h[16] = {};
            iz  n     = orders[i].turns.len;
            for (iz k = 0; k < n; k++) {
                u8 c = orders[i].turns[k];
                h[k].role   = c=='U' ? ROLE_USER : c=='A' || c=='C' ? ROLE_ASSISTANT : ROLE_TOOL;
                h[k].text   = "x";
                h[k].callid = "c1";
                h[k].blocks = {c=='C' ? &call : &said, h[k].role==ROLE_ASSISTANT, 1};
                h[k].imgb64 = c=='I' ? Str("QUJD") : Str{};
            }
            ChatReq r = {};
            r.mc      = &mc;
            r.history = {h, n, n};
            expect(t, concat(a, "roles any ", orders[i].turns),
                   ordershow(a, encodechat(a, t->room, &r)), orders[i].any);
            r.alternate = 1;
            expect(t, concat(a, "roles alternate ", orders[i].turns),
                   ordershow(a, encodechat(a, t->room, &r)), orders[i].alternate);
        }
    }

    // Retry-After and backoff
    {
        expect(t, "retry-after seconds", istr(a, retryafter("Retry-After: 2\r\n", 0)), "2000");
        expect(t, "retry-after case", istr(a, retryafter("x: y\r\nretry-after:  3600 \r\n", 0)),
               "3600000");
        expect(t, "retry-after-ms wins",
               istr(a, retryafter("Retry-After: 9\r\nRetry-After-Ms: 150\r\n", 0)), "150");
        expect(t, "retry-after absent", istr(a, retryafter("Content-Type: x\r\n", 0)), "-1");
        expect(t, "retry-after negative", istr(a, retryafter("Retry-After: -5\r\n", 0)), "-1");
        i64 at = httpdate("Sun, 06 Nov 1994 08:49:37 GMT");
        expect(t, "httpdate", istr(a, at), "784111777000");
        expect(t, "retry-after date",
               istr(a, retryafter("Retry-After: Sun, 06 Nov 1994 08:49:47 GMT\r\n", at)),
               "10000");
        expect(t, "retry-after past date",
               istr(a, retryafter("Retry-After: Sun, 06 Nov 1994 08:49:27 GMT\r\n", at)), "0");
        expect(t, "httpdate bad", istr(a, httpdate("yesterday")), "-1");
        expect(t, "httpdate huge day", istr(a, httpdate("Sun, 9223372036854775807 Nov "
                                                       "1994 08:49:37 GMT")), "-1");
        expect(t, "httpdate huge year", istr(a, httpdate("Sun, 06 Nov "
                                                        "922337203685477580 08:49:37 GMT")), "-1");

        i64 bases[] = {500, 1000, 2000, 4000, 8000, 8000, 8000, 8000, 8000, 8000};
        for (i32 n = 1; n <= 10; n++) {
            i64 lo = backoffms(n, 0);
            i64 hi = backoffms(n, ~(u64)0);
            Buf name(a, 32);
            print(&name, "backoff ");
            print(&name, (i64)n);
            expect(t, finish(&name), istr(a, lo==bases[n-1]*3/4 && hi<=bases[n-1] &&
                                            hi>=bases[n-1]-1), "1");
        }
    }

    // Discovery
    {
        Str loaded =
            "{\"data\":[{\"id\":\"gemma\",\"owned_by\":\"llamacpp\","
            "\"meta\":{\"n_ctx_train\":262144,\"n_ctx\":131072},"
            "\"status\":{\"value\":\"loaded\",\"args\":[\"llama-server\","
            "\"--ctx-size\",\"131072\",\"--kv-unified\",\"--parallel\",\"8\"]}},"
            "{\"id\":\"qwen\",\"owned_by\":\"llamacpp\","
            "\"status\":{\"value\":\"unloaded\",\"args\":[\"llama-server\","
            "\"--ctx-size\",\"524288\",\"--kv-unified\",\"--parallel\",\"8\"]}},"
            "{\"id\":\"split\",\"owned_by\":\"llamacpp\","
            "\"status\":{\"value\":\"unloaded\",\"args\":[\"llama-server\","
            "\"-c\",\"65536\",\"-np\",\"4\"]}},"
            "{\"id\":\"yarn\",\"owned_by\":\"llamacpp\","
            "\"meta\":{\"n_ctx_train\":262144,\"n_ctx\":1048576},"
            "\"status\":{\"value\":\"loaded\",\"args\":[\"--rope-scale\",\"4\","
            "\"--rope-scaling\",\"yarn\",\"--ctx-size\",\"1048576\"]}},"
            "{\"id\":\"large\",\"owned_by\":\"remote\",\"status\":{\"value\":\"loaded\"}}]}";
        ModelInfo m = parsemodels(*a, loaded, "gemma", 0);
        expect(t, "models loaded", istr(a, m.found && m.llamacpp && m.loaded && m.learned), "1");
        expect(t, "models loaded ctx", istr(a, m.ctx), "131072");
        expect(t, "models trained", istr(a, m.trained), "262144");
        m = parsemodels(*a, loaded, "qwen", 0);
        expect(t, "models unloaded pool", istr(a, m.ctx), "524288");
        expect(t, "models unloaded not learned", istr(a, m.learned), "0");
        m = parsemodels(*a, loaded, "qwen", 262144);
        expect(t, "models cached trained", istr(a, m.ctx), "262144");
        m = parsemodels(*a, loaded, "split", 0);
        expect(t, "models per slot", istr(a, m.ctx), "16384");
        m = parsemodels(*a, loaded, "yarn", 0);
        expect(t, "models yarn", istr(a, m.ctx), "1048576");
        m = parsemodels(*a, loaded, "large", 0);
        expect(t, "models remote", istr(a, m.found && !m.llamacpp && !m.ctx), "1");
        m = parsemodels(*a, loaded, "nope", 0);
        expect(t, "models missing", istr(a, m.found), "0");
        m = parsemodels(*a, "not json", "gemma", 0);
        expect(t, "models garbage", istr(a, m.found), "0");

        // Slots, the concurrency the scheduler allows a model
        expect(t, "models slots", istr(a, parsemodels(*a, loaded, "gemma", 0).slots), "8");
        expect(t, "models slots -np", istr(a, parsemodels(*a, loaded, "split", 0).slots), "4");
        expect(t, "models slots unknown", istr(a, parsemodels(*a, loaded, "yarn", 0).slots), "0");
    }

    // Overflow errors: the sizes they report
    {
        struct { Str body; i64 prompt, ctx; } cases[] = {
            {"{\"error\":{\"code\":400,\"type\":\"exceed_context_size_error\","
             "\"message\":\"request (40000 tokens) exceeds the available context "
             "size (32768 tokens)\",\"n_prompt_tokens\":40000,\"n_ctx\":32768}}",
             40000, 32768},
            {"{\"error\":{\"message\":\"This model's maximum context length is "
             "8192 tokens. However, you requested 9000 tokens (8000 in the "
             "messages, 1000 in the completion).\"}}", 8000, 8192},
            {"maximum context length is 4096 tokens", 0, 4096},
            {"{\"error\":{\"code\":\"invalid_parameter_error\",\"param\":null,"
             "\"message\":\"Range of input length should be [1, 983616]\","
             "\"type\":\"invalid_request_error\"},\"id\":\"x\"}", 0, 983616},
            {"prompt is too long", 0, 0},
            {"", 0, 0},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Overflow o = overflowsizes(*a, cases[i].body);
            Str got  = concat(a, concat(a, istr(a, o.prompt), " "), istr(a, o.ctx));
            Str want = concat(a, concat(a, istr(a, cases[i].prompt), " "),
                              istr(a, cases[i].ctx));
            expect(t, concat(a, "overflowsizes ", cases[i].body), got, want);
        }
        expect(t, "rooturl", rooturl(a, "http://h/v1/", "props"), "http://h/props");
        expect(t, "rooturl path", rooturl(a, "http://h/r1/", "props"), "http://h/r1/props");
        expect(t, "rooturl full", rooturl(a, "http://h/x/chat/completions", "props"),
               "http://h/x/props");
        expect(t, "rooturl full v1", rooturl(a, "http://h/v1/chat/completions", "props"),
               "http://h/props");
    }

    // Unexpected stops: final responses that announce work, and some
    // that only sound like it
    {
        struct { Str text; b32 want; } cases[] = {
            {"Let me run the tests now.", 1},
            {"Looked at it. Next, I will check the output:", 1},
            {"Done with the parser.\n\nI'll now run the build.", 1},
            {"**I'm going to fix it.**", 1},
            {"It says hello. Now I\xe2\x80\x99ll check the rest", 1},
            {"Let me check main.c now.", 1},
            {"The config is wrong. Let's fix it.", 1},
            {"Here is the plan:", 1},
            {"Hello! This is a plain answer.", 0},
            {"All done. Let me know if you need more.", 0},
            {"Should I run the tests?", 0},
            {"If you want, I'll run the benchmarks.", 0},
            {"I'll run it once you confirm", 0},
            {"The outlet media server works.", 0},
            {"Let me run the tests.\n\nAll 12 tests pass.", 0},
            {"", 0},
            {"   ", 0},
        };
        for (iz i = 0; i < countof(cases); i++) {
            expect(t, concat(a, "announces ", cases[i].text),
                   istr(a, announces(cases[i].text)), istr(a, cases[i].want));
        }
    }

    // Arguments
    {
        struct { Str raw; Str want; } cases[] = {
            {"{\"a\":1}", "{\"a\":1}"},
            {"", "{}"},
            {"  ", "{}"},
            {"\"{\\\"a\\\":2}\"", "{\"a\":2}"},
            {"{\"a\":\"x\ny\"}", "{\"a\":\"x\\ny\"}"},
            {"{\"a\":{\"b\":1}", "{\"a\":{\"b\":1}}"},
            {"{\"a\":1}}", "{\"a\":1}"},
            {"{\"a\":[1,2}", "{\"a\":[1,2]}"},
            {"{\"a\":\"trunc", ""},
            {"[1,2]", ""},
            {"nonsense", ""},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Repair r = repairargs(a, cases[i].raw);
            Str    got = {};
            if (r.root->type == JSON_OBJECT) {
                Buf     b(a, 64);
                JsonOut w = {&b};
                putjson(&w, r.root);
                got = finish(&b);
            }
            expect(t, concat(a, "repair ", cases[i].raw), got, cases[i].want);
        }
        expect(t, "wireargs valid", wireargs(a, "{\"b\": 2, \"a\": 1}"), "{\"b\": 2, \"a\": 1}");
        expect(t, "wireargs repaired", wireargs(a, "{\"a\":1"), "{\"a\":1}");
        expect(t, "wireargs hopeless", wireargs(a, "{\"a\":\"x"), "{}");
    }

    // Streamed chunks
    {
        Str chunks[] = {
            "{\"choices\":[{\"delta\":{\"role\":\"assistant\"}}]}",
            "{\"choices\":[{\"delta\":{\"reasoning_content\":\"hmm \"}}]}",
            "{\"choices\":[{\"delta\":{\"reasoning_content\":\"ok\"}}]}",
            "{\"choices\":[{\"delta\":{\"content\":\"Let me \"}}]}",
            "{\"choices\":[{\"delta\":{\"content\":\"look.\"}}]}",
            "{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"c 1\","
                "\"type\":\"function\",\"function\":{\"name\":\"read\",\"arguments\":\"\"}}]}}]}",
            "{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,"
                "\"function\":{\"arguments\":\"{\\\"path\\\":\"}}]}}]}",
            "{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,"
                "\"function\":{\"arguments\":\"\\\"a\\\"}\"}}]}}]}",
            "{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":1,\"id\":\"c 1\","
                "\"function\":{\"name\":\"shell\",\"arguments\":\"{\\\"command\\\":\\\"ls\\\"}\"}}]}}]}",
            "{\"choices\":[{\"delta\":{},\"finish_reason\":\"tool_calls\"}]}",
            "{\"choices\":[],\"usage\":{\"prompt_tokens\":50,\"completion_tokens\":7,"
                "\"prompt_tokens_details\":{\"cached_tokens\":40}},\"timings\":{\"cache_n\":45}}",
        };
        Slice<Delta> ds = {};
        Partial *p = feed(a, chunks, countof(chunks), &ds);
        expect(t, "chunks finish", p->finish, "tool_calls");
        expect(t, "chunks usage", istr(a, p->usage.in*10000 + p->usage.out*100 + p->usage.cached),
               "500745");
        expect(t, "chunks deltas", istr(a, ds.len), "8");
        expect(t, "chunks first call delta names it",
               concat(a, ds[4].id, concat(a, "/", ds[4].name)), "c 1/read");
        expect(t, "chunks committed", istr(a, committed(p)), "1");
        Finished f = finishpartial(a, p, 1, 3, 2);
        expect(t, "chunks blocks", blocksshow(a, f.blocks),
               "think:hmm ok|text:Let me look.|call:c_1,read,{\"path\":\"a\"}|"
               "call:c_1_dup2,shell,{\"command\":\"ls\"}");
        Finished g = finishpartial(a, p, 0, 3, 2);
        expect(t, "chunks interrupted drops the last call", blocksshow(a, g.blocks),
               "think:hmm ok|text:Let me look.|call:c_1,read,{\"path\":\"a\"}");
        expect(t, "chunks dropped", istr(a, g.dropped), "1");

        Str only[] = {"{\"choices\":[{\"delta\":{\"reasoning\":\"just thinking\"}}]}"};
        p = feed(a, only, 1, 0);
        expect(t, "reasoning alone is not committed", istr(a, committed(p)), "0");
        Str blank[] = {"{\"choices\":[{\"delta\":{\"content\":\" \\n \"}}]}"};
        p = feed(a, blank, 1, 0);
        expect(t, "whitespace is not committed", istr(a, committed(p)), "0");

        Str noid[] = {
            "{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,"
                "\"function\":{\"name\":\"read\",\"arguments\":\"{}\"}}]}}]}",
        };
        p = feed(a, noid, 1, 0);
        f = finishpartial(a, p, 1, 3, 2);
        expect(t, "missing call ids are made up", f.blocks[0].id, "call_3_2_0");

        Partial *q   = newpartial(a);
        JsonDoc  err = jsonparse(a, "{\"error\":{\"code\":500,\"message\":\"boom\"}}");
        Chunk    c   = applychunk(q, err.root, a);
        expect(t, "error chunk", concat(a, c.error, istr(a, c.errcode)), "boom500");
        JsonDoc  pp  = jsonparse(a, "{\"choices\":[],\"prompt_progress\":"
                                    "{\"total\":100,\"cache\":10,\"processed\":40}}");
        c = applychunk(q, pp.root, a);
        expect(t, "progress chunk",
               istr(a, c.prefill*1000000 + c.ptotal*10000 + c.pdone*100 + c.pcached),
               "2004010");
        expect(t, "progress chunk: no time", istr(a, c.pms), "-1");
        pp = jsonparse(a, "{\"choices\":[],\"prompt_progress\":"
                          "{\"total\":100,\"cache\":0,\"processed\":40,\"time_ms\":1234}}");
        c  = applychunk(q, pp.root, a);
        expect(t, "progress chunk: the server's time", istr(a, c.pms), "1234");
        JsonDoc bad = jsonparse(a, "[1]");
        expect(t, "bad chunk", istr(a, applychunk(q, bad.root, a).bad), "1");
    }

    // Request encoding
    {
        ModelConf mc = {};
        mc.name      = "m";
        mc.reasoning = "reasoning_content";
        Msg   msgs[3] = {};
        msgs[0].role = ROLE_USER;
        msgs[0].text = "hi";
        Block blocks[3] = {};
        blocks[0].type = BLOCK_THINK;
        blocks[0].text = "think";
        blocks[1].type = BLOCK_TEXT;
        blocks[1].text = "ok";
        blocks[2].type = BLOCK_CALL;
        blocks[2].id   = "c1";
        blocks[2].name = "read";
        blocks[2].args = "{\"path\":\"x\"";  // missing its brace
        msgs[1].role   = ROLE_ASSISTANT;
        msgs[1].blocks = {blocks, 3, 3};
        msgs[2].role   = ROLE_TOOL;
        msgs[2].callid = "c1";
        msgs[2].text   = "data";
        ChatReq r = {};
        r.mc      = &mc;
        r.system  = "sys";
        r.tools   = "[]";
        r.history = {msgs, 3, 3};
        Arena tmp  = *a;
        tmp.beg   += (tmp.end - tmp.beg)/2;
        Str   one  = encodechat(a, tmp, &r);
        Str   two  = encodechat(a, tmp, &r);
        expect(t, "encoding is deterministic", istr(a, one==two), "1");
        expect(t, "encoding", one,
               "{\"model\":\"m\",\"messages\":[{\"role\":\"system\",\"content\":\"sys\"},"
               "{\"role\":\"user\",\"content\":\"hi\"},{\"role\":\"assistant\","
               "\"content\":\"ok\",\"reasoning_content\":\"think\",\"tool_calls\":[{"
               "\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"read\","
               "\"arguments\":\"{\\\"path\\\":\\\"x\\\"}\"}}]},{\"role\":\"tool\","
               "\"tool_call_id\":\"c1\",\"content\":\"data\"}],\"tools\":[],"
               "\"stream\":true,\"stream_options\":{\"include_usage\":true}}");

        mc.reasoning = {};
        mc.llamacpp  = 1;
        Extra x = {"temperature", "0.7"};
        mc.extras = {&x, 1, 1};
        Str three = encodechat(a, tmp, &r);
        expect(t, "no reasoning sent back",
               istr(a, find(three, "reasoning_content")), "-1");
        expect(t, "llama.cpp and sampling extras",
               istr(a, endswith(three, ",\"return_progress\":true,"
                                "\"reasoning_control\":true,\"temperature\":0.7}")), "1");
    }

    // Copilot's reasoning_opaque (Gemini's thought signature): kept with
    // the reasoning, as the latest that came, in a think block of its own
    // when no reasoning text came, after the blocks already numbered
    {
        Str withtext[] = {
            "{\"choices\":[{\"delta\":{\"reasoning_text\":\"plan\"}}]}",
            "{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"c1\","
                "\"function\":{\"name\":\"read\",\"arguments\":\"{}\"}}],"
                "\"reasoning_opaque\":\"OP1\"}}]}",
            "{\"choices\":[{\"delta\":{\"reasoning_opaque\":\"OP2\"},"
                "\"finish_reason\":\"tool_calls\"}]}",
        };
        Partial *p = feed(a, withtext, countof(withtext), 0);
        Finished f = finishpartial(a, p, 1, 1, 1);
        expect(t, "opaque: blocks", blocksshow(a, f.blocks), "think:plan|call:c1,read,{}");
        expect(t, "opaque: the latest", f.blocks[0].sig, "OP2");

        Str bare[] = {
            "{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"c2\","
                "\"function\":{\"name\":\"grep\",\"arguments\":\"{}\"}}]}}]}",
            "{\"choices\":[{\"delta\":{\"reasoning_opaque\":\"OP3\"},"
                "\"finish_reason\":\"tool_calls\"}]}",
        };
        p = feed(a, bare, countof(bare), 0);
        f = finishpartial(a, p, 1, 1, 2);
        expect(t, "opaque alone: blocks", blocksshow(a, f.blocks), "call:c2,grep,{}|think:");
        expect(t, "opaque alone: sig", f.blocks[1].sig, "OP3");
        expect(t, "opaque alone is not committed",
               istr(a, committed(feed(a, bare+1, 1, 0))), "0");

        // Sent back as it came, with the reasoning as the model's
        // setting names, or without it; never from before thinkfrom
        ModelConf mc = {};
        mc.name      = "m";
        mc.reasoning = "reasoning_text";
        Block think[2] = {};
        think[0].type = BLOCK_CALL;
        think[0].id   = "c2";
        think[0].name = "grep";
        think[0].args = "{}";
        think[1].type = BLOCK_THINK;
        think[1].sig  = "OP3";
        Block old[1] = {};
        old[0].type = BLOCK_THINK;
        old[0].text = "before";
        old[0].sig  = "OP0";
        Msg msgs[3] = {};
        msgs[0].role   = ROLE_ASSISTANT;
        msgs[0].blocks = {old, 1, 1};
        msgs[0].seq    = 3;
        msgs[1].role   = ROLE_USER;
        msgs[1].text   = "go";
        msgs[1].seq    = 5;
        msgs[2].role   = ROLE_ASSISTANT;
        msgs[2].blocks = {think, 2, 2};
        msgs[2].seq    = 6;
        ChatReq r = {};
        r.mc        = &mc;
        r.history   = {msgs, 3, 3};
        r.thinkfrom = 5;
        Arena tmp = *a;
        tmp.beg  += (tmp.end - tmp.beg)/2;
        Str one = encodechat(a, tmp, &r);
        expect(t, "opaque: encoded",
               takehead(one, find(one, ",\"stream\"")),
               "{\"model\":\"m\",\"messages\":[{\"role\":\"assistant\",\"content\":\"\","
               "\"reasoning_text\":\"before\"},{\"role\":\"user\",\"content\":\"go\"},"
               "{\"role\":\"assistant\",\"content\":\"\",\"reasoning_opaque\":\"OP3\","
               "\"tool_calls\":[{\"id\":\"c2\",\"type\":\"function\",\"function\":"
               "{\"name\":\"grep\",\"arguments\":\"{}\"}}]}]");
        r.thinkfrom  = 0;
        mc.reasoning = {};
        Str two = encodechat(a, tmp, &r);
        expect(t, "opaque: sent with no reasoning field",
               istr(a, find(two, "\"content\":\"\",\"reasoning_opaque\":\"OP0\"},") > 0), "1");
        expect(t, "opaque: no reasoning text", istr(a, find(two, "before")), "-1");
    }

    // Cycles
    {
        Cycle *c = alloc<Cycle>(a);
        b32    hit = 0;
        for (i32 i = 0; i < 200 && !hit; i++) {
            hit = cyclefeed(c, "ab") >= 0;
        }
        expect(t, "short cycle found", istr(a, hit), "1");
        expect(t, "short cycle covers 180 bytes", istr(a, c->unit*c->reps >= 180), "1");

        c = alloc<Cycle>(a);
        Buf text(a, 8192);
        for (i32 i = 0; i < 300; i++) {
            print(&text, "word");
            print(&text, (i64)i);
            putbyte(&text, ' ');
        }
        expect(t, "no cycle in counting", istr(a, cyclefeed(c, finish(&text))), "-1");

        c = alloc<Cycle>(a);
        Buf unit(a, 128);
        for (i32 i = 0; i < 100; i++) putbyte(&unit, (u8)('a' + i%26 + (i/26)));
        Str u = finish(&unit);
        expect(t, "long unit thrice is short of 1 KiB",
               istr(a, cyclefeed(c, concat(a, concat(a, u, u), u))), "-1");
        b32 found = 0;
        for (i32 i = 0; i < 20 && !found; i++) {
            found = cyclefeed(c, u) >= 0;
        }
        expect(t, "long unit repeated past 1 KiB", istr(a, found && c->unit==100), "1");
    }
}
