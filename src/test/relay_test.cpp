// Relay tests: relayed endpoints' URLs, an offer as a configuration
// layer, with nothing unsound or secret in it, the layer under the
// user's file only while that is thin, what a client passes on of a
// thin engine's call, and mailroom's holding back.

static void testrelayurl(Test *t)
{
    Arena a = t->perm;
    struct {
        Str url;
        Str want;  // name, ":KIND" if not openai, "-" if not a relay URL
    } cases[] = {
        {"relay://fake",            "fake"},
        {"relay+anthropic://an.1",  "an.1:anthropic"},
        {"relay+responses://r",     "r:responses"},
        {"relay+chatgpt://c",       "c:chatgpt"},
        {"relay+builtin://gemma",   "gemma:builtin"},
        {"relay+nosuch://x",        "-"},
        {"relay+chatgpt:/c",        "-"},
        {"relay://",                "-"},
        {"relay://a/b",             "-"},
        {"relay://a b",             "-"},
        {"http://fake",             "-"},
        {"relay+openai://x",        "-"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        RelayUrl u   = relayurl(cases[i].url);
        Str      got = !u.ok ? Str("-") :
                       u.kind ? concat(&a, concat(&a, u.name, ":"), epkindname(u.kind))
                              : u.name;
        expect(t, concat(&a, "relayurl ", cases[i].url), got, cases[i].want);
        if (u.ok) {
            expect(t, concat(&a, "relayurlof ", cases[i].url),
                   relayurlof(&a, u.kind, u.name), cases[i].url);
        }
    }
    expect(t, "endpointurl", istr(&a, endpointurl("relay://x") && endpointurl("http://h/")
                                      && !endpointurl("x")), "1");
    expect(t, "relaytoken", istr(&a, relaytoken("0123456789abcdef") && !relaytoken("") &&
                                     !relaytoken("ABC") && !relaytoken("a b") &&
                                     !relaytoken("0123456789abcdef0123456789abcdef0")), "1");
}

static void testrelayparse(Test *t)
{
    Arena a = t->perm;
    Str   offer =
        "{\"machine\":\"my box.local\\u0007with a very long name that goes on and on "
        "and on past sixty-three bytes\",\"search\":1,"
        "\"url\":\"http://secret/\",\"key\":\"sk-1\","
        "\"endpoint\":\"fake\",\"model\":\"m1\","
        "\"endpoints\":["
        "{\"name\":\"fake\",\"kind\":\"openai\",\"url\":\"http://secret/\","
        "\"key\":\"sk-2\",\"first_byte_timeout\":\"5\",\"connect_timeout\":\"1\","
        "\"slow_retry_budget\":\"60\",\"models\":[\"m1\",\"m2\\nx\"]},"
        "{\"name\":\"an\",\"kind\":\"anthropic\",\"idle_timeout\":\"9\\n[x]\","
        "\"betas\":[\"x\",\"inline-tools-2026-09-15\"]},"
        "{\"name\":\"gpt\",\"kind\":\"chatgpt\"},{\"name\":\"next\",\"kind\":\"future\"},"
        "{\"name\":\"bad name\"},{\"name\":\"fake\"}],"
        "\"models\":["
        "{\"name\":\"m1\",\"settings\":{\"context\":\"1000\",\"like\":\"x\","
        "\"max_concurrent\":\"9\",\"template.enable_thinking\":\"false\","
        "\"bogus\":\"1\",\"reasoning\":\"a\\nb\"}},"
        "{\"name\":\"we[ird]\",\"settings\":{}}]}";
    JsonDoc   d = jsonparse(&a, offer);
    RelayPeer p = {};
    relayparse(&p, &a, d.root);
    expect(t, "relayparse.machine", p.machine,
           "mybox.localwithaverylongnamethatgoesonandonandonpastsixty-three");
    expect(t, "relayparse.machine.len", istr(&a, p.machine.len <= 63), "1");
    expect(t, "relayparse.search", istr(&a, p.search), "1");
    expect(t, "relayparse.own", istr(&a, p.own.len), "0");
    RelayPeer q = {};
    relayparse(&q, &a, jsonparse(&a, "{\"own\":\"9f\"}").root);
    expect(t, "relayparse.own.ok", q.own, "9f");
    relayparse(&q, &a, jsonparse(&a, "{\"own\":\"x\\n[y]\"}").root);
    expect(t, "relayparse.own.bad", istr(&a, q.own.len), "0");
    expect(t, "relayparse.eps", istr(&a, p.eps.len), "3");
    expect(t, "relayparse.models", istr(&a, p.eps[0].models.len), "1");
    expect(t, "relayparse.kind", istr(&a, p.eps[1].kind), istr(&a, EP_ANTHROPIC));
    expect(t, "relayparse.betas", istr(&a, p.eps[0].inlines*10 + p.eps[1].inlines), "1");
    expect(t, "relayparse.layer", p.layer,
           "# relayed from mybox.localwithaverylongnamethatgoesonandonandonpastsixty-three\n"
           "endpoint = fake\n"
           "model = m1\n"
           "[endpoint fake]\n"
           "url = relay://fake\n"
           "kind = openai\n"
           "first_byte_timeout = 5\n"
           "slow_retry_budget = 60\n"
           "[endpoint an]\n"
           "url = relay+anthropic://an\n"
           "kind = anthropic\n"
           "[endpoint gpt]\n"
           "url = relay+chatgpt://gpt\n"
           "kind = chatgpt\n"
           "[model m1]\n"
           "context = 1000\n"
           "template.enable_thinking = false\n");

    // Nothing in the offer becomes a diagnostic
    Ini ini = {};
    iniparse(&ini, &a, "relayed", p.layer);
    expect(t, "relayparse.parses", istr(&a, ini.diags.len), "0");

    // The window's builtin endpoints that warm (REQ_WARM): only builtin
    RelayPeer w = {};
    relayparse(&w, &a, jsonparse(&a,
        "{\"machine\":\"\",\"endpoints\":["
        "{\"name\":\"g\",\"kind\":\"builtin\",\"models\":[\"gemma-4-e2b\"],\"warm\":1},"
        "{\"name\":\"h\",\"kind\":\"builtin\"},"
        "{\"name\":\"o\",\"kind\":\"openai\",\"warm\":1}]}").root);
    expect(t, "relayparse.warm",
           istr(&a, w.eps.len==3 ? w.eps[0].warm*100 + w.eps[1].warm*10 + w.eps[2].warm : -1),
           "100");
    expect(t, "relayparse.warm.layer", istr(&a, find(w.layer, "warm")), "-1");
}

static void testrelaylayer(Test *t)
{
    Arena  a = t->perm;
    CfgEnv v = newcfgenv(&a);
    Str    layer =
        "endpoint = fake\n"
        "[endpoint fake]\nurl = relay://fake\nkind = openai\nfirst_byte_timeout = 5\n"
        "[model m1]\ncontext = 1000\nreasoning_budget = 7\n";
    CfgLayer layers[] = {{"relayed from box", layer}};

    // A thin file: the layer under it, the file winning
    os_write(v.os, a, "/c/p.ini", "[model m1]\ncontext = 5\n");
    Config *c = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    expect(t, "layer.thin", istr(&a, c->thin), "1");
    c->layers = {layers, 1};
    cfgload(c, v.scratch);
    expect(t, "layer.url", cfgget(c, "endpoint", "fake", "url", 0), "relay://fake");
    expect(t, "layer.default", cfgdefaults(c).endpoint, "fake");
    expect(t, "layer.filewins", cfgget(c, "model", "m1", "context", 0), "5");
    expect(t, "layer.under", cfgget(c, "model", "m1", "reasoning_budget", 0), "7");
    expect(t, "layer.quiet", inidiags(&a, c->ini), "");

    // An endpoint of the file's own: not thin, and the layer is gone, in
    // the same load
    os_write(v.os, a, "/c/p.ini", "[endpoint mine]\nurl = http://h/\n");
    cfgload(c, v.scratch);
    expect(t, "layer.notthin", istr(&a, c->thin), "0");
    expect(t, "layer.dropped", cfgget(c, "endpoint", "fake", "url", 0), "");
    expect(t, "layer.own", cfgdefaults(c).endpoint, "mine");

    // Thin again: the layer comes back in the same load
    os_write(v.os, a, "/c/p.ini", "# none\n");
    cfgload(c, v.scratch);
    expect(t, "layer.thinagain", istr(&a, c->thin), "1");
    expect(t, "layer.back", cfgget(c, "endpoint", "fake", "url", 0), "relay://fake");

    // A relayed URL in the file is the file's, but no endpoint of its
    // own: still thin
    os_write(v.os, a, "/c/p.ini", "[endpoint x]\nurl = relay://x\n");
    cfgload(c, v.scratch);
    expect(t, "layer.relayedown", istr(&a, c->thin), "1");
    expect(t, "layer.relayedurl", cfgget(c, "endpoint", "x", "url", 0), "relay://x");

    // The built-in model is the file's own, with no url
    os_write(v.os, a, "/c/p.ini", "[endpoint g]\nkind = builtin\n");
    cfgload(c, v.scratch);
    expect(t, "layer.builtin", istr(&a, c->thin), "0");
    cfgfree(c);
}

// An endpoint of kind builtin: no url, yet an endpoint, the default
// one, and one to name a model by; a url in it is unused.
static void testrelaybuiltin(Test *t)
{
    Arena  a = t->perm;
    CfgEnv v = newcfgenv(&a);
    os_write(v.os, a, "/c/p.ini", "model = g/gemma-4-e2b\n[endpoint g]\nkind = builtin\n");
    Config *c = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    expect(t, "builtin.quiet", inidiags(&a, c->ini), "");
    CfgDefaults d = cfgdefaults(c);
    expect(t, "builtin.default", concat(&a, concat(&a, d.endpoint, " "), d.model),
           "g gemma-4-e2b");
    expect(t, "builtin.qualified", istr(&a, d.qualified), "1");

    os_write(v.os, a, "/c/p.ini", "[endpoint g]\nkind = builtin\n");
    cfgload(c, v.scratch);
    d = cfgdefaults(c);
    expect(t, "builtin.guessed", concat(&a, d.endpoint, istr(&a, d.guessed)), "g1");

    os_write(v.os, a, "/c/p.ini", "[endpoint g]\nkind = builtin\nurl = http://h/\n");
    cfgload(c, v.scratch);
    expect(t, "builtin.url", istr(&a, contains(inidiags(&a, c->ini), "unused")), "1");
    cfgfree(c);
}

// An offer's skills: each named as a skill may be, once, never
// prospero, its description on one line of plain UTF-8, at most
// SKILL_MAX of them.
static void testrelayskills(Test *t)
{
    Arena a = t->perm;
    Buf   b(&a, 1<<16);
    print(&b, "{\"skills\":["
              "{\"name\":\"notes\",\"description\":\"Take\\nnotes\\u0007 \\u00e9t\\u00e9\"},"
              "{\"name\":\"notes\",\"description\":\"again\"},"
              "{\"name\":\"deploy\",\"hidden\":1},"
              "{\"name\":\"prospero\"},{\"name\":\"../x\"},{\"name\":\"a b\"},"
              "{\"name\":\"\"},{\"description\":\"nameless\"},"
              "{\"name\":\"long\",\"description\":\"");
    for (i32 i = 0; i < SKILL_DESC+100; i++) {
        print(&b, "x");
    }
    print(&b, "\"}");
    for (i32 i = 0; i < 250; i++) {
        print(&b, ",{\"name\":\"s");
        print(&b, istr(&a, i));
        print(&b, "\"}");
    }
    print(&b, "]}");
    RelayPeer p = {};
    relayparse(&p, &a, jsonparse(&a, finish(&b)).root);
    expect(t, "relayskills.max", istr(&a, p.skills.len), istr(&a, SKILL_MAX));
    expect(t, "relayskills.first", p.skills[0].name, "notes");
    expect(t, "relayskills.desc", p.skills[0].desc, "Take notes \xc3\xa9t\xc3\xa9");
    expect(t, "relayskills.hidden", istr(&a, p.skills[0].hidden), "0");
    expect(t, "relayskills.deploy", p.skills[1].name, "deploy");
    expect(t, "relayskills.deploy.hidden", istr(&a, p.skills[1].hidden), "1");
    expect(t, "relayskills.long", p.skills[2].name, "long");
    expect(t, "relayskills.long.desc", istr(&a, p.skills[2].desc.len), istr(&a, SKILL_DESC));
    expect(t, "relayskills.then", p.skills[3].name, "s0");
    expect(t, "relayskills.nodir", istr(&a, p.skills[0].dir.len + p.skills[0].path.len), "0");

    // Control characters are spaced or dropped, and invalid UTF-8 too
    // (JSON gives a lone surrogate as U+FFFD)
    RelayPeer q = {};
    relayparse(&q, &a, jsonparse(&a, "{\"skills\":[{\"name\":\"x\","
                                      "\"description\":\"a\\tb\\u007f\\ud800c\"}]}").root);
    expect(t, "relayskills.clean", q.skills[0].desc, "a b\xef\xbf\xbd" "c");
    expect(t, "relayskills.raw", relayskilldesc(&a, "a\xed\xa0\x80" "b\xff" "c\x01"), "abc");
}

// An offer's plugins: each once by name, in any case, a name a module's
// file may have, with a hash of 64 lower-case digits and a size within
// PLUG_GIFTMAX, or else why it can't be delivered, in a plain line; init's
// settings strings by INI keys, each once; secrets and hosts that a file
// could hold; limits in range, else as plugread's defaults; and a sum
// that tells whether any of it changed.
static void testrelayplugs(Test *t)
{
    Arena a   = t->perm;
    Str   sha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    Str   one =
        "{\"machine\":\"box\",\"plugins\":["
        "{\"name\":\"tt\",\"sha256\":\"SHA\",\"size\":100,\"manifest\":\"{}\","
        "\"judge\":1,\"observe\":1,\"net\":1,\"offer\":\"roles\","
        "\"config\":{\"mode\":\"x\",\"mode\":\"y\",\"n\":5,\"a b\":\"no\",\"#c\":\"no\"},"
        "\"secrets\":[\"token\",\"a b\",7],\"hosts\":[\"example.com\",\"a;b\",\"\"],"
        "\"fuel\":-1,\"timeout\":1000,\"tool_timeout\":999999999999999,\"memory\":1},"
        "{\"name\":\"TT\",\"sha256\":\"SHA\",\"size\":1},"
        "{\"name\":\"up\",\"sha256\":\"0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"size\":1},"
        "{\"name\":\"short\",\"sha256\":\"0123\",\"size\":1},"
        "{\"name\":\"big\",\"sha256\":\"SHA\",\"size\":8388609},"
        "{\"name\":\"none\",\"sha256\":\"SHA\"},"
        "{\"name\":\"a/b\",\"sha256\":\"SHA\",\"size\":1},"
        "{\"name\":\"arr\",\"sha256\":\"SHA\",\"size\":1,\"config\":[1]},"
        "{\"name\":\"junk\",\"problem\":\"x\\u0001y\"},"
        "{\"name\":\"bad\",\"problem\":\"its module can't be read\",\"sha256\":\"SHA\"},"
        "{\"name\":\"plain\",\"sha256\":\"SHA\",\"size\":8388608}"
        "]}";
    Buf b(&a, 4096);
    for (Str rest = one; rest.len;) {
        iz at = find(rest, "SHA");
        print(&b, at<0 ? rest : takehead(rest, at));
        print(&b, at<0 ? Str{} : sha);
        rest = at<0 ? Str{} : cuthead(rest, at+3);
    }
    Str       text = finish(&b);
    RelayPeer p    = {};
    relayparse(&p, &a, jsonparse(&a, text).root);
    expect(t, "relayplugs.count", istr(&a, p.plugs.len), "3");
    expect(t, "relayplugs.name", p.plugs[0].name, "tt");
    expect(t, "relayplugs.from", p.plugs[0].from, "box");
    expect(t, "relayplugs.sha", p.plugs[0].sha, sha);
    expect(t, "relayplugs.size", istr(&a, p.plugs[0].size), "100");
    expect(t, "relayplugs.manifest", p.plugs[0].manifest, "{}");
    expect(t, "relayplugs.flags", istr(&a, p.plugs[0].judge + 2*p.plugs[0].observe +
                                          4*p.plugs[0].net), "7");
    expect(t, "relayplugs.config", p.plugs[0].config, "{\"mode\":\"x\"}");
    expect(t, "relayplugs.secrets", istr(&a, p.plugs[0].secrets.len), "1");
    expect(t, "relayplugs.secret", p.plugs[0].secrets[0], "token");
    expect(t, "relayplugs.hosts", istr(&a, p.plugs[0].hosts.len), "1");
    expect(t, "relayplugs.host", p.plugs[0].hosts[0], "example.com");
    expect(t, "relayplugs.fuel", istr(&a, p.plugs[0].fuel), "10000000");
    expect(t, "relayplugs.timeout", istr(&a, p.plugs[0].timeout), "1000");
    expect(t, "relayplugs.tooltimeout", istr(&a, p.plugs[0].tooltimeout), "120000000");
    expect(t, "relayplugs.memory", istr(&a, p.plugs[0].memory), "0");
    expect(t, "relayplugs.bad", p.plugs[1].name, "bad");
    expect(t, "relayplugs.problem", p.plugs[1].problem, "its module can't be read");
    expect(t, "relayplugs.nosha", istr(&a, p.plugs[1].sha.len + p.plugs[1].size), "0");
    expect(t, "relayplugs.plain", p.plugs[2].name, "plain");
    expect(t, "relayplugs.most", istr(&a, p.plugs[2].size), "8388608");
    expect(t, "relayplugs.noconfig", p.plugs[2].config, "{}");

    // The sum: the same for the same, another for any change
    RelayPeer q = {};
    relayparse(&q, &a, jsonparse(&a, text).root);
    expect(t, "relayplugs.same", istr(&a, p.plugsum==q.plugsum), "1");
    expect(t, "relayplugs.named", istr(&a, p.plugs[0].named + 2*p.plugs[1].named), "1");
    Str changes[] = {"\"offer\":\"roles\"", "example.com", "\"judge\":1", "\"timeout\":1000,", "\"mode\":\"x\""};
    Str instead[] = {"\"offer\":\"all\"", "example.org", "\"judge\":0", "\"timeout\":1001,", "\"mode\":\"z\""};
    for (i32 i = 0; i < countof(changes); i++) {
        iz        at = find(text, changes[i]);
        Str       ch = concat(&a, concat(&a, takehead(text, at), instead[i]),
                              cuthead(text, at+changes[i].len));
        RelayPeer r  = {};
        relayparse(&r, &a, jsonparse(&a, ch).root);
        expect(t, concat(&a, "relayplugs.changed.", istr(&a, i)),
               istr(&a, r.plugs.len==3 && r.plugsum!=p.plugsum), "1");
    }
    RelayPeer none = {};
    relayparse(&none, &a, jsonparse(&a, "{\"machine\":\"box\"}").root);
    expect(t, "relayplugs.none", istr(&a, none.plugs.len), "0");
    expect(t, "relayplugs.nonesum", istr(&a, none.plugsum!=p.plugsum), "1");
}

// An offer's MCP servers: each once, named as a relayed name may be, at
// most RELAY_MCPS, as sections of the layer at relay://mcp/NAME, their
// timeouts 15 s longer, their descriptions on one line, and whether the
// computer trusts each kept apart from the layer, which may not say.
// The user's own definition of a name wins whole; an overlay of the
// user's adjusts the relayed one.
static void testrelaymcp(Test *t)
{
    Arena a = t->perm;
    Buf   b(&a, 1<<14);
    print(&b, "{\"machine\":\"box\",\"mcp\":["
              "{\"name\":\"ha\",\"description\":\"Home\\nAssistant\",\"lazy\":1,"
              "\"trust\":1,\"timeout\":120,\"startup_timeout\":30},"
              "{\"name\":\"ha\",\"description\":\"again\"},"
              "{\"name\":\"a b\"},{\"name\":\"../x\"},{\"name\":\"\"},"
              "{\"name\":\"gh\",\"timeout\":-5,\"startup_timeout\":99999999999}");
    for (i32 i = 0; i < 70; i++) {
        print(&b, ",{\"name\":\"s");
        print(&b, istr(&a, i));
        print(&b, "\"}");
    }
    print(&b, "]}");
    RelayPeer p = {};
    relayparse(&p, &a, jsonparse(&a, finish(&b)).root);
    expect(t, "relaymcp.max", istr(&a, p.mcp.len), istr(&a, RELAY_MCPS));
    expect(t, "relaymcp.first", p.mcp[0].name, "ha");
    expect(t, "relaymcp.trust", istr(&a, p.mcp[0].trust*10 + p.mcp[1].trust), "10");
    expect(t, "relaymcp.second", p.mcp[1].name, "gh");
    iz at = find(p.layer, "[mcp ha]");
    expect(t, "relaymcp.layer", takehead(cuthead(p.layer, at), find(cuthead(p.layer, at), "[mcp s0]")),
           "[mcp ha]\n"
           "url = relay://mcp/ha\n"
           "description = Home Assistant\n"
           "lazy = yes\n"
           "timeout = 135\n"
           "startup_timeout = 45\n"
           "# trusted there\n"
           "[mcp gh]\n"
           "url = relay://mcp/gh\n");
    Ini ini = {};
    iniparse(&ini, &a, "relayed", p.layer);
    expect(t, "relaymcp.parses", istr(&a, ini.diags.len), "0");
    RelayPeer none = {};
    relayparse(&none, &a, jsonparse(&a, "{\"machine\":\"box\"}").root);
    expect(t, "relaymcp.none", istr(&a, none.mcp.len + (find(none.layer, "[mcp")>=0)), "0");

    // As the thin engine's configuration has it: the layer's server, but
    // one the user's file defines is the user's, and the user's overlay
    // adjusts the relayed one
    CfgEnv v = newcfgenv(&a);
    Str    layer = "[mcp ha]\nurl = relay://mcp/ha\ntimeout = 135\n"
                   "[mcp gh]\nurl = relay://mcp/gh\ntrust = yes\n";
    CfgLayer layers[] = {{"relayed from box", layer}};
    os_write(v.os, a, "/c/p.ini", "[mcp gh]\ncommand = gh-mcp\n[mcp ha]\ntools = -x\n");
    Config *c = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    c->layers = {layers, 1};
    cfgload(c, v.scratch);
    expect(t, "relaymcp.cfg.url", cfgget(c, "mcp", "ha", "url", 0), "relay://mcp/ha");
    expect(t, "relaymcp.cfg.overlay", cfgget(c, "mcp", "ha", "tools", 0), "-x");
    expect(t, "relaymcp.cfg.timeout", cfgget(c, "mcp", "ha", "timeout", 0), "135");
    expect(t, "relaymcp.cfg.own", concat(&a, cfgget(c, "mcp", "gh", "command", 0),
                                         concat(&a, "|", cfgget(c, "mcp", "gh", "url", 0))),
           "gh-mcp|");
    expect(t, "relaymcp.cfg.notrust", istr(&a, cfgtrusts(c, "ha")), "0");
    cfgfree(c);
}

// The plugins a thin engine's computers deliver (Config.gifts) are its
// configuration's while it is thin: each parsed from the manifest offered,
// after its own sections, never in place of one of their names in any
// case, its problem the computer's; with an endpoint of its own, none.
static void testrelaygifts(Test *t)
{
    Arena   a = t->perm;
    CfgEnv  v = newcfgenv(&a);
    CfgGift g[3] = {};
    g[0].name     = "tt";
    g[0].from     = "box";
    g[0].path     = "/s/plugins/delivered/aa.wasm";
    g[0].sha      = "aa";
    g[0].size     = 9;
    g[0].judge    = 1;
    g[0].manifest = "{\"name\":\"testtool\",\"description\":\"Test\",\"tools\":"
                    "[{\"name\":\"tt_echo\",\"description\":\"Echoes\"}],"
                    "\"settings\":{\"token\":{\"type\":\"secret\"}}}";
    g[1].name     = "Mine";
    g[1].from     = "box";
    g[1].sha      = "bb";
    g[2].name     = "bad";
    g[2].from     = "box";
    g[2].problem  = "its module can't be read";

    os_write(v.os, a, "/c/p.ini", "[plugin mine]\npath = /c/mine.wasm\n");
    Config *c = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    c->gifts = {g, 3};
    cfgload(c, v.scratch);
    expect(t, "gifts.thin", istr(&a, c->thin), "1");
    expect(t, "gifts.count", istr(&a, c->plugs.len), "3");
    expect(t, "gifts.ownfirst", c->plugs[0].name, "mine");
    expect(t, "gifts.own", istr(&a, cfgplugown(&c->plugs[0])), "1");
    CfgPlug *tt = cfgplug(c, "tt");
    expect(t, "gifts.tt", istr(&a, tt && tt->gift && !cfgplugown(tt)), "1");
    expect(t, "gifts.ttfrom", tt ? tt->gift->from : Str{}, "box");
    expect(t, "gifts.ttpath", tt ? tt->path : Str{}, "/s/plugins/delivered/aa.wasm");
    expect(t, "gifts.ttdesc", tt ? tt->desc : Str{}, "Test");
    expect(t, "gifts.tttools", tt && tt->tools.len ? tt->tools[0].name : Str{}, "tt_echo");
    expect(t, "gifts.ttsecret", tt && tt->settings.len ? tt->settings[0].type : Str{}, "secret");
    expect(t, "gifts.ttjudge", istr(&a, tt ? tt->judge : -1), "1");
    CfgPlug *bad = cfgplug(c, "bad");
    expect(t, "gifts.bad", bad ? bad->problem : Str{}, "its module can't be read");

    // With an endpoint of its own, it is no longer thin: none delivered
    os_write(v.os, a, "/c/p.ini", "[endpoint e]\nurl = http://h/\n[plugin mine]\npath = /c/mine.wasm\n");
    cfgload(c, v.scratch);
    expect(t, "gifts.notthin", istr(&a, c->thin), "0");
    expect(t, "gifts.gone", istr(&a, c->plugs.len), "1");
    cfgfree(c);
}

// What a computer delivers of its own plugins: those on that don't say
// remote = no, each with its module's hash and size and the handlers it
// exports, read without running it; none whose module can't be read.
static void testrelayown(Test *t)
{
    Arena  a = t->perm;
    CfgEnv v = newcfgenv(&a);
    // A module that exports prospero_on_tool_call alone, as function 0
    u8 mod[] = {0, 'a', 's', 'm', 1, 0, 0, 0, 7, 25, 1, 21,
                'p', 'r', 'o', 's', 'p', 'e', 'r', 'o', '_', 'o', 'n', '_',
                't', 'o', 'o', 'l', '_', 'c', 'a', 'l', 'l', 0, 0};
    Str m = {mod, countof(mod)};
    os_write(v.os, a, "/c/a.wasm", m);
    os_write(v.os, a, "/c/b.wasm", m);
    os_write(v.os, a, "/c/c.wasm", m);
    os_write(v.os, a, "/c/m.wasm", m);
    os_write(v.os, a, "/c/p.ini",
             "[endpoint e]\nurl = http://h/\n"
             "[plugin a]\npath = /c/a.wasm\n"
             "[plugin m]\npath = /c/m.wasm\nmemory = 128\n"
             "[plugin b]\npath = /c/b.wasm\nremote = no\n"
             "[plugin c]\npath = /c/c.wasm\nenabled = no\n"
             "[plugin d]\npath = /c/none.wasm\n");
    Config  *c  = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    CfgPlug *pa = cfgplug(c, "a");
    CfgPlug *pb = cfgplug(c, "b");
    CfgPlug *pd = cfgplug(c, "d");
    expect(t, "own.sha", pa ? pa->sha : Str{}, cfgsha256(&a, m));
    expect(t, "own.size", istr(&a, pa ? pa->size : -1), "35");
    expect(t, "own.judge", istr(&a, pa ? pa->judge : -1), "1");
    expect(t, "own.observe", istr(&a, pa ? pa->observe : -1), "0");
    expect(t, "own.remote", istr(&a, cfgplugremote(c->ini, c->user, "a")), "1");
    expect(t, "own.no", istr(&a, cfgplugremote(c->ini, c->user, "b")), "0");
    expect(t, "own.nosha", pb ? pb->sha : Str("?"), "");
    expect(t, "own.off", istr(&a, cfgplugremote(c->ini, c->user, "c")), "0");
    expect(t, "own.unread", pd ? pd->sha : Str("?"), "");
    expect(t, "own.problem", istr(&a, pd && pd->problem.len), "1");

    // Its memory goes only where it is set: else that engine's default,
    // which is less in a 32-bit build. Here it is the schema's
    Engine *e = alloc<Engine>(&a);
    e->os       = v.os;
    e->cfg      = c;
    e->ini      = c->ini;
    e->home     = "/h";
    e->statedir = "/s";
    e->debug    = newdebughost(&a, 1);
    expect(t, "own.memory", istr(&a, plugread(e, &a, "a").memory), istr(&a, PLUG_MEMORY));
    expect(t, "own.memory.schema", cfgkey("plugin", "memory")->dflt, istr(&a, PLUG_MEMORY>>20));
    Buf     b(&a, 4096);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "machine", "box");
    relayplugsput(e, &w, v.scratch, 1);
    putend(&w);
    JsonDoc   d = jsonparse(&a, finish(&b));
    RelayPeer p = {};
    relayparse(&p, &a, d.root);
    Buf got(&a, 256);
    Json *x = jsonget(d.root, "plugins")->child;
    for (iz i = 0; i<p.plugs.len && x; i++, x = x->next) {
        print(&got, p.plugs[i].name);
        print(&got, jsonget(x, "memory")->type==JSON_MISSING ? Str(" unset") : Str(" set"));
        print(&got, p.plugs[i].memory==0            ? Str(" default\n") :
                    p.plugs[i].memory==(i64)128<<20 ? Str(" 128\n") : Str(" ?\n"));
    }
    expect(t, "own.memory.offered", finish(&got), "a unset default\nm set 128\nd unset default\n");

    // There: as set here, else its manifest's, else that engine's default
    CfgPlug cp    = {};
    CfgGift g     = p.plugs[0];
    Slice<CfgPlug> own = c->plugs;
    cp.name  = "a";
    cp.gift  = &g;
    c->plugs = push(&a, Slice<CfgPlug>{}, cp);
    expect(t, "gift.memory", istr(&a, plugread(e, &a, "a").memory), istr(&a, PLUG_MEMORY));
    c->plugs[0].limits[1] = "48";
    expect(t, "gift.memory.limit", istr(&a, plugread(e, &a, "a").memory), istr(&a, (i64)48<<20));
    c->plugs[0].limits[1] = "999999";
    expect(t, "gift.memory.most", istr(&a, plugread(e, &a, "a").memory), istr(&a, PLUG_MEMORYMAX));
    g.memory = (i64)128 << 20;
    expect(t, "gift.memory.set", istr(&a, plugread(e, &a, "a").memory), istr(&a, (i64)128<<20));
    c->plugs = own;
    cfgfree(c);
}

// An offer's [sandbox] mode, junk and absent as off; and the strictest of
// the computers still connected, away or not, the newest of equals.
static void testrelaysandbox(Test *t)
{
    Arena a = t->perm;
    static struct { Str json; i32 want; } modes[] = {
        {"{\"sandbox\":\"auto\"}", 1}, {"{\"sandbox\":\" required \"}", 2},
        {"{\"sandbox\":\"off\"}", 0}, {"{\"sandbox\":\"strict\"}", 0},
        {"{\"sandbox\":1}", 0}, {"{}", 0},
    };
    for (iz i = 0; i < countof(modes); i++) {
        RelayPeer p = {};
        relayparse(&p, &a, jsonparse(&a, modes[i].json).root);
        expect(t, concat(&a, "relaysandbox.parse ", modes[i].json),
               istr(&a, p.sbrank), istr(&a, modes[i].want));
    }
    expect(t, "relaysandbox.names", sbmodenames[sbrankof("required")], "required");
    expect(t, "relaysandbox.modes",
           istr(&a, sbmodes[0]==SBMODE_OFF && sbmodes[1]==SBMODE_AUTO &&
                    sbmodes[2]==SBMODE_REQUIRED), "1");

    Engine *e = alloc<Engine>(&a);
    e->relay  = alloc<Relay>(&a);
    Str m = "x";
    expect(t, "relaysandbox.none", istr(&a, relaysbrank(e, &m)), "0");
    expect(t, "relaysandbox.none.machine", m, "");

    static struct { Str machine; i32 rank; b32 away, gone; } peers[] = {
        {"a", 1, 0, 0}, {"b", 2, 0, 1}, {"c", 1, 1, 0}, {"d", 0, 0, 0},
    };
    for (iz i = 0; i < countof(peers); i++) {
        RelayPeer *p = alloc<RelayPeer>(&a);
        p->machine = peers[i].machine;
        p->sbrank  = peers[i].rank;
        p->away    = peers[i].away;
        p->gone    = peers[i].gone;
        p->seq     = i + 1;
        p->next    = e->relay->peers;
        e->relay->peers = p;
    }
    // b is gone; of a and c (away), c is newer
    expect(t, "relaysandbox.live", istr(&a, relaysbrank(e, &m)), "1");
    expect(t, "relaysandbox.live.machine", m, "c");
    e->relay->peers->next->next->gone = 0;  // b back
    expect(t, "relaysandbox.strictest", istr(&a, relaysbrank(e, &m)), "2");
    expect(t, "relaysandbox.strictest.machine", m, "b");
    expect(t, "relaysandbox.nomachine", istr(&a, relaysbrank(e, 0)), "2");
}

static Slice<Skill> skillsdup(Arena *a, Slice<Skill> list)
{
    Slice<Skill> r = {};
    for (iz i = 0; i < list.len; i++) {
        r = push(a, r, list[i]);
    }
    return r;
}

// What a computer shares of its user's skills: [skills] paths only as
// the user's own file gives them, absolute; then --skillsdir, the
// configuration's and those under ~; as [skills] share says, never
// prospero, and for a hostlink none of the user's alone.
static void testownskills(Test *t)
{
    Arena  a = t->perm;
    CfgEnv v = newcfgenv(&a);
    os_write(v.os, a, "/c/team.ini", "[skills]\npaths = /team/skills\n");
    os_write(v.os, a, "/c/p.ini", "include = team.ini\n");
    Config    *c  = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    Slice<Str> sd = {};
    sd = push(&a, sd, Str("/flag/skills"));
    Slice<SkillDir> d = ownskilldirs(c, &a, "/home/u", sd, "/home/u/.config/prospero/skills", 0);
    Buf b(&a, 256);
    for (iz i = 0; i < d.len; i++) {
        print(&b, i ? Str(" ") : Str(""));
        print(&b, d[i].path);
    }
    expect(t, "ownskills.include", finish(&b),
           "/flag/skills /home/u/.config/prospero/skills /home/u/.claude/skills "
           "/home/u/.agents/skills /home/u/.cursor/skills /home/u/.codex/skills");
    cfgfree(c);

    os_write(v.os, a, "/c/p.ini", "include = team.ini\n[skills]\n"
                                  "paths = /own/skills; rel/skills; ~/mine\n");
    c = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    d = ownskilldirs(c, &a, "/home/u", {}, {}, 0);
    expect(t, "ownskills.own", istr(&a, d.len), "6");
    expect(t, "ownskills.own0", d[0].path, "/own/skills");
    expect(t, "ownskills.own1", d[1].path, "/home/u/mine");
    expect(t, "ownskills.own2", d[2].path, "/home/u/.claude/skills");
    cfgfree(c);

    // [skills] share
    Slice<Skill> list = {};
    Str names[] = {"deploy", "notes", "prospero", "todo"};
    for (iz i = 0; i < countof(names); i++) {
        Skill k = {};
        k.name   = names[i];
        k.hidden = names[i] == "deploy";
        list = push(&a, list, k);
    }
    struct {
        Str ini;
        b32 link;
        Str want;
    } cases[] = {
        {"",                           0, "deploy* notes todo"},
        {"",                           1, "notes todo"},
        {"[skills]\nshare = yes\n",    0, "deploy* notes todo"},
        {"[skills]\nshare = no\n",     0, ""},
        {"[skills]\nshare = notes, deploy prospero\n", 0, "deploy* notes"},
        {"[skills]\nshare = notes, deploy\n", 1, "notes"},
        {"[skills]\nshare = nothing\n", 0, ""},
    };
    for (iz i = 0; i < countof(cases); i++) {
        os_write(v.os, a, "/c/p.ini", cases[i].ini);
        c = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
        Slice<Skill> got = skillshared(c, &a, skillsdup(&a, list), cases[i].link);
        expect(t, concat(&a, "ownskills.share ", istr(&a, i)), skillnames(&a, got),
               cases[i].want);
        cfgfree(c);
    }

    // An include may narrow sharing, but never widen it past the user's
    os_write(v.os, a, "/c/team.ini", "[skills]\nshare = notes\n");
    os_write(v.os, a, "/c/p.ini", "include = team.ini\n");
    c = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    expect(t, "ownskills.narrowed", skillnames(&a, skillshared(c, &a, skillsdup(&a, list), 0)),
           "notes");
    cfgfree(c);
    os_write(v.os, a, "/c/team.ini", "[skills]\nshare = yes\n");
    os_write(v.os, a, "/c/p.ini", "include = team.ini\n[skills]\nshare = no\n");
    c = newconfig(v.os, &a, v.scratch, "/c/p.ini", 0);
    expect(t, "ownskills.users", skillnames(&a, skillshared(c, &a, skillsdup(&a, list), 0)), "");
    cfgfree(c);
}

// A JSON value as text, to compare
static Str relayjsontext(Arena *a, Json *j)
{
    Buf     b(a, 256);
    JsonOut w = {&b};
    putjson(&w, j);
    return finish(&b);
}

// A client passes on what a thin engine's call is, as relay.call, but
// nothing else of the remote's record: not the command, nor its id, a
// session, whose call it is, or what only the client may say.
static void testrelaycall(Test *t)
{
    Arena     a = t->perm;
    RelayCall c = {};
    c.id                 = 3;
    c.peer               = 2;
    c.sid                = "s1";
    c.endpoint           = "cp";
    c.path               = "v1/messages";
    c.method             = "POST";
    c.accept             = "text/event-stream";
    c.beta               = anbeta;
    c.model              = "m1";
    c.readms             = 5000;
    c.kind               = EP_COPILOT;
    c.hint.initiator     = "user";
    c.hint.interaction   = "conversation-panel";
    c.hint.vision        = 1;
    c.keep               = 1;
    c.base               = 0x1234;
    c.len                = 10;
    c.size               = 8;
    c.zlen               = 6;
    c.data               = "abcdef";
    c.parts              = 1;
    Str   part = relaypartline(&a, &c, 1<<10, 1);
    Json *rec  = jsonparse(&a, part).root;
    Json *call = jsonparse(&a, relaycallline(&a, rec, 7, "h1")).root;
    i32   kept = 0;
    for (Json *m = rec->child; m; m = m->next) {
        if (m->key=="rid" || m->key=="peer" || m->key=="ts" || m->key=="ev") {
            continue;
        }
        kept++;
        expect(t, concat(&a, "relaycall.kept ", m->key),
               relayjsontext(&a, jsonget(call, m->key)), relayjsontext(&a, m));
    }
    expect(t, "relaycall.all", istr(&a, kept), istr(&a, countof(relaycallkeys)));

    // The remote's own keys of those names, and others, are not
    Str forged = trim(part);
    forged = concat(&a, cuttail(forged, 1),
                    ",\"cmd\":\"new\",\"id\":5,\"sid\":\"x\",\"cid\":9,"
                    "\"origin\":\"h9\",\"invoked\":1,\"cancel\":1,\"rid\":4}");
    rec  = jsonparse(&a, forged).root;
    call = jsonparse(&a, relaycallline(&a, rec, 7, "h1")).root;
    expect(t, "relaycall.cmd", jsonstr(jsonget(call, "cmd")), "relay.call");
    expect(t, "relaycall.cid", istr(&a, jsonint(jsonget(call, "cid"), 0)), "7");
    expect(t, "relaycall.origin", jsonstr(jsonget(call, "origin")), "h1");
    Str gone[] = {"id", "sid", "invoked", "cancel", "rid", "peer", "ts", "ev"};
    for (iz i = 0; i < countof(gone); i++) {
        expect(t, concat(&a, "relaycall.dropped ", gone[i]),
               istr(&a, jsonget(call, gone[i])->type==JSON_MISSING), "1");
    }
    i32 n = 0;
    for (Json *m = call->child; m; m = m->next) {
        n++;
    }
    expect(t, "relaycall.once", istr(&a, n), istr(&a, countof(relaycallkeys) + 3));

    // The client's own word for the user's /NAME, once, whatever the
    // remote said
    call = jsonparse(&a, relaycallline(&a, rec, 7, "h1", 1)).root;
    n    = 0;
    for (Json *m = call->child; m; m = m->next) {
        n += m->key == "invoked";
    }
    expect(t, "relaycall.invoked", istr(&a, jsonint(jsonget(call, "invoked"), 0)*10 + n), "11");

    // A relayed web call carries the thin engine's session id
    {
        RelayServe v = {};
        v.session    = "20260101-000000-abcd";
        WebRun     w = {};
        w.v          = &v;
        expect(t, "relaysession.relayed", relaysession(&w), "20260101-000000-abcd");
        WebRun none = {};
        expect(t, "relaysession.none", relaysession(&none), "");
    }
}

// The paths a served call may take: a forget only as a POST (and only
// to a builtin endpoint, which relayserve checks)
static void testrelaypath(Test *t)
{
    Arena a = t->perm;
    expect(t, "relaypath.chat", istr(&a, relaypath("v1/chat/completions", "POST")), "1");
    expect(t, "relaypath.forget",
           istr(&a, relaypath("v1/chat/completions/forget", "POST")), "1");
    expect(t, "relaypath.forget.get",
           istr(&a, relaypath("v1/chat/completions/forget", "GET")), "0");
    expect(t, "relaypath.other",
           istr(&a, relaypath("v1/chat/completions/other", "POST")), "0");
}

static void testmailroom(Test *t)
{
    Arena    a = t->perm;
    Mailbox *m = newmailbox(&a, 1<<12, 0, 0);
    Str      line = Str(alloc<u8>(&a, 1500), 1500);
    expect(t, "mailroom.empty", istr(&a, mailroom(m, 1500)), "1");
    mailpost(m, 1, 0, line, 0);
    expect(t, "mailroom.half", istr(&a, mailroom(m, 1500)), "0");
    expect(t, "mailroom.small", istr(&a, mailroom(m, 100)), "1");
    expect(t, "mailroom.toobig", istr(&a, mailroom(m, 5000)), "0");
    mailtake(m);
    expect(t, "mailroom.big", istr(&a, mailroom(m, 3000)), "1");
}

static void test_relay(Test *t)
{
    testrelayurl(t);
    testrelayparse(t);
    testrelaylayer(t);
    testrelaybuiltin(t);
    testrelaycall(t);
    testrelaypath(t);
    testrelayskills(t);
    testrelayplugs(t);
    testrelaymcp(t);
    testrelaygifts(t);
    testrelayown(t);
    testrelaysandbox(t);
    testownskills(t);
    testmailroom(t);
}
