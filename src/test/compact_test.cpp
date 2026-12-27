// Compaction tests: thresholds, estimates, pruning, the cut, the
// summarizer's request, and the files kept across summaries

static Msg testmsg(Arena *a, i32 role, iz bytes, Str name)
{
    Msg m = {};
    m.role = role;
    if (role == ROLE_ASSISTANT) {
        Block b = {};
        b.type = BLOCK_CALL;
        b.name = name;
        b.args = "{\"path\":\"x.c\"}";
        b.id   = "c";
        m.blocks = push(a, m.blocks, b);
    } else {
        Buf t(a, bytes);
        for (iz i = 0; i < bytes; i++) {
            putbyte(&t, (u8)('a' + i%26));
        }
        m.text = finish(&t);
    }
    return m;
}

static void test_compact(Test *t)
{
    Arena *a   = &t->perm;
    Arena  tmp = *a;  // scratch, apart from what a holds
    tmp.beg += (tmp.end - tmp.beg)/2;

    // Thresholds: max(15%, 16384) kept free, or 15% of a small window
    struct { i64 w, want; } at[] = {
        {262144, 262144 - 39321},
        {65536,  65536 - 16384},
        {32768,  32768 - 16384},
        {24000,  24000 - 3600},
        {8000,   8000 - 1200},
    };
    for (iz i = 0; i < countof(at); i++) {
        expect(t, concat(a, "compactat ", istr(a, at[i].w)),
               istr(a, compactat(at[i].w)), istr(a, at[i].want));
    }
    expect(t, "sumbudget small", istr(a, sumbudget(2000)), "1024");
    expect(t, "sumbudget mid", istr(a, sumbudget(40000)), "10000");
    expect(t, "sumbudget cap", istr(a, sumbudget(1000000)), "16384");

    // Estimates: 4 bytes a token until the server says otherwise
    Rate none = {};
    Rate half = {500, 1000};
    expect(t, "tokens by default", istr(a, tokensof(none, 4000)), "1000");
    expect(t, "tokens by rate", istr(a, tokensof(half, 4000)), "2000");
    expect(t, "bytes by rate", istr(a, bytesof(half, 2000)), "4000");

    // The cut: newest messages up to keep tokens, never at a result
    {
        Slice<Msg> h = {};
        h = push(a, h, testmsg(a, ROLE_USER, 4000, {}));        // 0
        h = push(a, h, testmsg(a, ROLE_ASSISTANT, 0, "read"));  // 1
        h = push(a, h, testmsg(a, ROLE_TOOL, 4000, {}));        // 2
        h = push(a, h, testmsg(a, ROLE_ASSISTANT, 0, "read"));  // 3
        h = push(a, h, testmsg(a, ROLE_TOOL, 4000, {}));        // 4
        h = push(a, h, testmsg(a, ROLE_USER, 400, {}));         // 5
        expect(t, "cut keeps a step", istr(a, cutpoint(h, 0, none, 1150)), "3");
        expect(t, "cut not at a result", istr(a, cutpoint(h, 0, none, 1110)), "5");
        expect(t, "cut keeps nothing", istr(a, cutpoint(h, 0, none, 50)), "6");
        expect(t, "cut keeps all", istr(a, cutpoint(h, 0, none, 100000)), "0");
        expect(t, "cut from start", istr(a, cutpoint(h, 2, none, 100000)), "3");
    }

    // Pruning: the newest 40k tokens of output stay, small ones stay,
    // and only a saving of 20k is worth it
    {
        Slice<Msg> h = {};
        for (i32 i = 0; i < 12; i++) {
            h = push(a, h, testmsg(a, ROLE_ASSISTANT, 0, "read"));
            h = push(a, h, testmsg(a, ROLE_TOOL, i==2 ? 100 : 40000, {}));
        }
        h[1].text = elision(a, 10000, "/s/out/c.log");
        Prune pr = pickprune(a, h, none);
        Buf   b(a, 64);
        for (iz i = 0; i < pr.idx.len; i++) {
            print(&b, (i64)pr.idx[i]);
            putbyte(&b, ' ');
        }
        expect(t, "prune picks", finish(&b), "15 13 11 9 7 3 ");
        expect(t, "prune saves", istr(a, pr.saved > 50000), "1");
        Slice<Msg> few = {h.data+16, 8, 8};
        expect(t, "prune not worth it", istr(a, pickprune(a, few, none).idx.len), "0");
        expect(t, "elision", h[1].text,
               "[output elided: 10000 tokens; full output in /s/out/c.log]");
        expect(t, "elided", istr(a, iselided(h[1].text)), "1");
    }

    // The summarizer's input: reasoning left out, long texts clipped, the
    // newest part only when limited
    {
        Slice<Msg> h = {};
        Msg u = {};
        u.role = ROLE_USER;
        u.user = 1;
        u.text = "Fix the bug.";
        h = push(a, h, u);
        Msg m = {};
        m.role = ROLE_ASSISTANT;
        Block k[3] = {};
        k[0].type = BLOCK_THINK;
        k[0].text = "secret thoughts";
        k[1].type = BLOCK_TEXT;
        k[1].text = "Reading it.";
        k[2].type = BLOCK_CALL;
        k[2].name = "read";
        k[2].args = "{\"path\":\"a.c\"}";
        m.blocks = {k, 3, 3};
        h = push(a, h, m);
        h = push(a, h, testmsg(a, ROLE_TOOL, 10000, {}));
        Str all  = transcript(a, tmp, h, 0, 3, 0);
        Str head = "[user]\nFix the bug.\n\n[assistant]\nReading it.\n\n"
                   "[tool call: read]\n{\"path\":\"a.c\"}\n\n[tool result]\n";
        expect(t, "transcript head", takehead(all, head.len), head);
        expect(t, "transcript no reasoning", istr(a, find(all, "secret")), "-1");
        expect(t, "transcript clipped", istr(a, find(all, " bytes omitted ...]") > 0), "1");
        expect(t, "transcript bounded", istr(a, all.len < 4000), "1");
        Msg n = {};
        n.role = ROLE_USER;
        n.text = "Notice from the plugin ci:\nIt broke.";
        Slice<Msg> late = push(a, Slice<Msg>{}, n);
        expect(t, "transcript not the user's", transcript(a, tmp, late, 0, 1, 0),
               "[notice]\nNotice from the plugin ci:\nIt broke.\n\n");
        Str newest = transcript(a, tmp, h, 0, 3, 3150);
        expect(t, "transcript newest",
               takehead(newest, 42), "[earlier messages omitted]\n\n[tool result]\n");
        expect(t, "transcript newest end",
               istr(a, endswith(newest, taketail(all, 40))), "1");
    }

    // Reasoning the agent never surfaced in a text, within each user
    // turn, goes in, its end (issue #41)
    {
        // Messages of one block each, or a think and then a block
        auto user = [&](Str text) {
            Msg m = {};
            m.role = ROLE_USER;
            m.text = text;
            return m;
        };
        auto said = [&](Str think, i32 type, Str text) {
            Msg m = {};
            m.role = ROLE_ASSISTANT;
            Block k[2] = {};
            k[0].type = BLOCK_THINK;
            k[0].text = think;
            k[1].type = type;
            k[1].text = text;
            k[1].name = "read";
            k[1].args = "{}";
            Block *p = alloc<Block>(a, 2);
            p[0] = k[0];
            p[1] = k[1];
            m.blocks = {p, 2, 2};
            return m;
        };
        Msg tool = testmsg(a, ROLE_TOOL, 10, {});

        // Silent: every step's reasoning
        Slice<Msg> h = {};
        h = push(a, h, user("Find the bug."));
        h = push(a, h, said("think one", BLOCK_CALL, {}));
        h = push(a, h, tool);
        h = push(a, h, said("think two", BLOCK_CALL, {}));
        h = push(a, h, tool);
        Str s = transcript(a, tmp, h, 0, h.len, 0);
        expect(t, "silent one", istr(a, find(s, "[assistant reasoning]\nthink one\n") > 0), "1");
        expect(t, "silent two", istr(a, find(s, "[assistant reasoning]\nthink two\n") > 0), "1");

        // A reply later in the turn surfaces what came before it
        h = push(a, h, said("think three", BLOCK_TEXT, "Found it."));
        s = transcript(a, tmp, h, 0, h.len, 0);
        expect(t, "said", istr(a, find(s, "[assistant reasoning]")), "-1");

        // A new user turn starts again: the earlier turn's silence kept
        Slice<Msg> g = {};
        g = push(a, g, user("Find the bug."));
        g = push(a, g, said("think one", BLOCK_CALL, {}));
        g = push(a, g, tool);
        g = push(a, g, user("And?"));
        g = push(a, g, said("think two", BLOCK_TEXT, "Here."));
        s = transcript(a, tmp, g, 0, g.len, 0);
        expect(t, "turn kept", istr(a, find(s, "think one") > 0), "1");
        expect(t, "turn said", istr(a, find(s, "think two")), "-1");

        // In one message: reasoning after its text is kept
        Slice<Msg> f = {};
        f = push(a, f, user("Go."));
        Msg m = said("before", BLOCK_TEXT, "Reading.");
        Block *p = alloc<Block>(a, 3);
        p[0] = m.blocks[0];
        p[1] = m.blocks[1];
        p[2].type = BLOCK_THINK;
        p[2].text = "after";
        m.blocks = {p, 3, 3};
        f = push(a, f, m);
        s = transcript(a, tmp, f, 0, f.len, 0);
        expect(t, "message before", istr(a, find(s, "before")), "-1");
        expect(t, "message after", istr(a, find(s, "[assistant reasoning]\nafter\n") > 0), "1");

        // Long reasoning: its end, marked as cut
        Buf lb(a, 5000);
        for (i32 i = 0; i < 400; i++) print(&lb, "pondering ");
        print(&lb, "so the fix is in parse.c");
        Slice<Msg> l = {};
        l = push(a, l, user("Go."));
        l = push(a, l, said(finish(&lb), BLOCK_CALL, {}));
        s = transcript(a, tmp, l, 0, l.len, 0);
        expect(t, "long end", istr(a, find(s, "so the fix is in parse.c\n") > 0), "1");
        expect(t, "long cut", istr(a, find(s, "[assistant reasoning]\n[... ") > 0), "1");
        expect(t, "long bounded", istr(a, s.len < 3000), "1");

        // The prompt says what it is only when there is some
        Str with = summaryprompt(a, {}, s, 300, {}, 0);
        Str none = summaryprompt(a, {}, "[user]\nhi\n\n", 300, {}, 0);
        expect(t, "prompt with", istr(a, find(with, "unseen by the user") > 0), "1");
        expect(t, "prompt none", istr(a, find(none, "unseen by the user")), "-1");
    }

    // The request: text only, the template, the previous summary
    {
        ModelConf mc = {};
        mc.name     = "m";
        mc.llamacpp = 1;
        Str     body = encodesummary(a, tmp, &mc, "old", "[user]\nhi\n\n", 300, {}, 0);
        JsonDoc d    = jsonparse(a, body);
        expect(t, "summary request parses", istr(a, d.ok), "1");
        expect(t, "summary no tools",
               istr(a, jsonget(d.root, "tools")->type == JSON_MISSING), "1");
        expect(t, "summary cached",
               istr(a, jsonget(d.root, "cache_prompt")->type == JSON_MISSING), "1");
        Str  lone = encodesummary(a, tmp, &mc, "old", "[user]\nhi\n\n", 300, {}, 0, 0);
        Json *cp  = jsonget(jsonparse(a, lone).root, "cache_prompt");
        expect(t, "summary oneoff", istr(a, cp->type==JSON_BOOL && !cp->boolean), "1");
        Json *msgs = jsonget(d.root, "messages");
        expect(t, "summary system", takehead(jsonstr(jsonget(jsonat(msgs, 0), "content")), 30),
               "You summarize a coding session");
        Str user = jsonstr(jsonget(jsonat(msgs, 1), "content"));
        expect(t, "summary text only", istr(a, find(user, "do not call tools") > 0), "1");
        expect(t, "summary sections", istr(a, find(user, "### Blocked\n") > 0), "1");
        expect(t, "summary words", istr(a, find(user, "under 300 words") > 0), "1");
        expect(t, "summary previous",
               istr(a, find(user, "<previous-summary>\nold\n</previous-summary>") > 0), "1");
        expect(t, "summary conversation",
               istr(a, find(user, "<conversation>\n[user]\nhi\n\n</conversation>\n") > 0), "1");
        // and the task again after it, last, where a long conversation
        // can't bury it
        expect(t, "summary restated",
               istr(a, endswith(user, "</conversation>\n\nWrite the summary of "
                    "the conversation above now, in the sections given before "
                    "it, under 300 words.\n")), "1");
        expect(t, "summary llama.cpp", istr(a, find(body, "\"reasoning_control\":true") > 0), "1");
        expect(t, "summary no focus", istr(a, find(user, "<focus>")), "-1");

        // A focus from the user: a paragraph before the conversation
        Str focused = summaryprompt(a, {}, "[user]\nhi\n\n", 300, "the parser's API", 0);
        iz  at      = find(focused, "<focus>\nthe parser's API\n</focus>\n");
        expect(t, "summary focus", istr(a, at>0 && at<find(focused, "<conversation>")), "1");
        expect(t, "summary focus asks", istr(a, find(focused, "more detail about") > 0), "1");
        // and again after it, last, where a long conversation can't bury it
        expect(t, "summary focus restated",
               istr(a, endswith(focused, "</conversation>\n\nWrite the summary of "
                    "the conversation above now, in the sections given before "
                    "it, under 300 words, keeping more detail about the user's "
                    "focus:\n\n<focus>\nthe parser's API\n</focus>\n")), "1");
        Str an = ansummary(a, tmp, &mc, {}, "[user]\nhi\n\n", 300, "the parser's API", 0);
        expect(t, "summary focus anthropic", istr(a, find(an, "\\u003cfocus>") > 0 ||
               find(an, "<focus>") > 0), "1");

        // Asked again after a summary too long: its size, before the task
        Str again = summaryprompt(a, {}, "[user]\nhi\n\n", 200, {}, 16843);
        expect(t, "summary again",
               istr(a, endswith(again, "</conversation>\n\nYour last summary of "
                    "it was about 16843 tokens, over the 16384 a summary may "
                    "have, so it was not used. Write a shorter one: keep the "
                    "sections, and leave out what the agent does not need, "
                    "such as copies of messages.\n\nWrite the summary of the "
                    "conversation above now, in the sections given before it, "
                    "under 200 words.\n")), "1");
        expect(t, "summary not again", istr(a, find(focused, "Your last summary")), "-1");
    }

    // A summary has its Goal section, or the summarizer wrote something
    // else, as a copy of the conversation (issue #17)
    {
        expect(t, "hasgoal", istr(a, hasgoal("## Goal\nG\n\n## Next steps\nN")), "1");
        expect(t, "hasgoal after a preamble",
               istr(a, hasgoal("Here it is.\n\n# Goals\nG")), "1");
        expect(t, "hasgoal bold", istr(a, hasgoal("**Goal:** G")), "1");
        expect(t, "hasgoal any case", istr(a, hasgoal("  ### GOAL\nG")), "1");
        expect(t, "hasgoal none",
               istr(a, hasgoal("user: hi\n\nuser: my goal is x\n\nassistant: ok")), "0");
        expect(t, "hasgoal not a heading", istr(a, hasgoal("Goal: G")), "0");
        expect(t, "hasgoal short heading", istr(a, hasgoal("##\n# Go\n**")), "0");
        expect(t, "hasgoal empty", istr(a, hasgoal("")), "0");
    }

    // A compaction asked for: the tokens it would summarize, all but the
    // newest COMPACT_KEEP
    {
        Rate       none = {};
        Slice<Msg> h    = {};
        expect(t, "compactable none", istr(a, compactable(h, 0, none)), "0");
        for (i32 i = 0; i < 4; i++) {
            h = push(a, h, testmsg(a, ROLE_USER, 40000, {}));  // 10000 tokens
        }
        i64 one = tokensof(none, msgbytes(&h[0]));  // just over 10000
        expect(t, "compactable", istr(a, compactable(h, 0, none)), istr(a, 3*one));
        expect(t, "compactable after a summary", istr(a, compactable(h, 1, none)),
               istr(a, 2*one));
        expect(t, "compactable all kept", istr(a, compactable(h, 3, none)), "0");
    }

    // A summary given: it replaces what its writer had seen, never part
    // of a step, but for the user's latest messages. Of each history,
    // numbered from 10, u is the user's, n a notice, a and t the agent's
    // calls and their results, and A and T one that a turn ended with
    {
        Rate none = {};
        struct { Str msgs; iz start; i64 from; b32 going; Str want; } at[] = {
            {"uatAunattat", 0, 19, 1, "9 14"},   // a tool's, called in the step of 19
            {"uatAunattat", 0, 21, 1, "11 14"},  // a record's, all of it seen
            {"uatAunattat", 0, 18, 1, "6 14"},   // a step half seen stays whole
            {"uatAunattat", 0, 17, 1, "6 14"},
            {"uatAunattat", 0, 16, 1, "6 14"},
            {"uatAunattat", 0, 14, 1, "4"},      // seen before the user went on
            {"uatAunattat", 0, 10, 1, "0"},
            {"natAunattat", 1, 10, 1, "1"},      // the checkpoint alone,
            {"natatuat",    1, 18, 1, "8 15"},   // never one of the user's

            // Answered, as nobody goes on; but not while the agent waits
            {"uatA",     0, 14, 0, "4"},
            {"uatA",     0, 14, 1, "4 10"},
            {"uatAn",    0, 14, 1, "4 10"},
            {"uatAn",    0, 15, 1, "5 10"},
            {"uatAnat",  0, 15, 0, "5 10"},      // nor if it went on since
            {"uatAnat",  0, 17, 1, "7 10"},
            {"uAnAnA",   0, 16, 1, "6 10"},
            {"uAnAnA",   0, 16, 0, "6"},
            {"uAnAnAu",  0, 16, 1, "6"},
            {"uAnAnAu",  0, 17, 1, "7 16"},
            {"uAna",     0, 14, 0, "4 10"},      // cut short there
            {"uAnatu",   0, 16, 1, "6 10 15"},   // steered there

            // Only the latest answered turn counts, and all said since
            {"uAuAu",    0, 15, 1, "5 14"},
            {"uAuuat",   0, 16, 1, "6 12 13"},

            // Its writer hadn't seen the answer, which stays after it
            {"uatA",     0, 12, 0, "1 10"},
            {"uatAu",    0, 12, 1, "1 10"},
            {"uatA",     0, 11, 0, "1 10"},

            // Nor who spoke after it, past the notices
            {"uatAnu",   0, 14, 1, "4"},
            {"uatAnat",  0, 14, 0, "4 10"},
            {"uatAn",    0, 14, 0, "4"},

            // Cut short, before the agent said anything or after
            {"uuat",     0, 12, 1, "2 10 11"},
            {"uatuat",   0, 14, 1, "4 10 13"},
            {"uAuatuA",  0, 17, 0, "7"},
            {"uAuatuA",  0, 17, 1, "7 12 15"},

            // A side chat's log, cut into the main session's turn
            {"uatTnuat", 0, 16, 1, "6 15"},
            {"Tnuat",    0, 13, 1, "3 12"},

            // Nothing before the end of its copy (N), whoever speaks next
            {"uatNuat",  0, 15, 1, "5 14"},
            {"uatNat",   0, 14, 1, "4"},
            {"uatNatuat", 0, 17, 1, "7 16"},
            {"uANat",    0, 13, 0, "3"},
            {"uatN",     0, 14, 1, "4"},
        };
        for (iz i = 0; i < countof(at); i++) {
            Arena      r   = *a;
            Slice<Msg> h   = {};
            i64        all = 0;
            for (iz k = 0; k < at[i].msgs.len; k++) {
                u8  c = at[i].msgs[k];
                Msg m = testmsg(&r, c=='a' || c=='A' ? ROLE_ASSISTANT :
                                    c=='t' || c=='T' ? ROLE_TOOL      :
                                                       ROLE_USER, 4000, "read");
                m.seq   = 10 + k;
                m.user  = c == 'u';
                m.ended = c=='A' || c=='T';
                m.copied = c == 'N';
                h    = push(&r, h, m);
                all += msgbytes(&m);
            }
            Given g = givencut(&r, h, at[i].start, at[i].from, at[i].going, none, {});
            Buf b(&r, 64);
            print(&b, (i64)g.cut);
            i64 left = 0;
            for (iz k = 0; k < g.kept.len; k++) {
                print(&b, " ");
                print(&b, g.kept[k]);
                left += msgbytes(&h[(iz)g.kept[k]-10]);
            }
            for (iz k = g.cut; k < h.len; k++) {
                left += msgbytes(&h[k]);
            }
            Str name = concat(&r, istr(&r, i), concat(&r, " ", at[i].msgs));
            expect(t, concat(&r, "givencut ", name), finish(&b), at[i].want);
            expect(t, concat(&r, "givencut freed ", name), istr(&r, g.freed),
                   istr(&r, tokensof(none, all - left)));
            g = givencut(&r, h, at[i].start, at[i].from, at[i].going, none,
                         takehead(h[0].text, 400));
            expect(t, concat(&r, "givencut less its own ", name), istr(&r, g.freed),
                   istr(&r, tokensof(none, all - left) - 100));
        }
    }

    // Checkpoints and files
    {
        expect(t, "checkpoint", checkpoint(a, "S"),
               "<conversation-checkpoint>\nThe earlier part of this "
               "conversation was compacted into the summary below. It records "
               "the work so far and is not a new request: carry on from the "
               "messages that follow it, or from its next steps if none do.\n"
               "<summary>\nS\n</summary>\n</conversation-checkpoint>");
        expect(t, "checkpoint given", checkpoint(a, "S", "p", 1),
               "<conversation-checkpoint>\nThe earlier part of this "
               "conversation was compacted into the summary below, which the "
               "plugin p gave. It records the work so far and is not a new "
               "request: carry on from the messages that follow it, or from "
               "its next steps if none do. The user's latest messages follow "
               "it as they were: some of the work they ask for may be done "
               "already, as it says, or stopped by the user.\n"
               "<summary>\nS\n</summary>\n</conversation-checkpoint>");
        Slice<Msg> h = {};
        h = push(a, h, testmsg(a, ROLE_ASSISTANT, 0, "read"));
        h = push(a, h, testmsg(a, ROLE_ASSISTANT, 0, "edit"));
        h = push(a, h, testmsg(a, ROLE_ASSISTANT, 0, "shell"));
        Str prev = "## Goal\nG\n\n## Files (kept by the harness)\n- wrote y.c\n- read x.c";
        expect(t, "summarytext", summarytext(prev), "## Goal\nG");

        // One given leaves out the harness's sections it copied, only
        expect(t, "givensummary", givensummary(a, prev), "## Goal\nG");
        expect(t, "givensummary none", givensummary(a, " G\n\n## Files\n- read x.c\n"),
               "G\n\n## Files\n- read x.c");
        Str twice = concat(a, prev, concat(a, "\n\n## Next\n- read on",
                                           "\n\n## Files (kept by the harness)\n"));
        expect(t, "givensummary twice", givensummary(a, twice),
               "## Goal\nG\n\n## Next\n- read on");
        expect(t, "givensummary all", istr(a, givensummary(a, cuthead(prev, 9)).len), "0");
        expect(t, "givensummary next to it", givensummary(a, concat(a, prev, "\nand more")),
               "## Goal\nG\n\nand more");
        expect(t, "givensummary CR LF", givensummary(a, "\r\n## Goal\r\nG\r\n\r\n"
               "## Files (kept by the harness)\r\n- read x.c\r\n- wrote y.c\r\n\r\nmore\r\n"),
               "## Goal\nG\n\nmore");
        expect(t, "givensummary as it is", givensummary(a, "a \x1b]0;b\rc\x1b[1m\n\td "),
               "a \x1b]0;b\rc\x1b[1m\n\td");
        Files f = summaryfiles(a, prev);
        f = addfiles(a, f, h, 0, h.len);
        expect(t, "withfiles", withfiles(a, "T", f),
               "T\n\n## Files (kept by the harness)\n- wrote y.c\n- wrote x.c\n"
               "- read x.c");
        expect(t, "withfiles none", withfiles(a, "T", {}), "T");
        Str text = clone(a, "T");
        Str bare = withfiles(a, text, {});
        expect(t, "withfiles none copied", bare.data==text.data ? Str("in place")
                                                                : Str("copied"), "copied");
        Slice<Str> many = {};
        for (i32 i = 0; i < COMPACT_FILES+5; i++) {
            many = addfile(a, many, istr(a, i));
        }
        many = addfile(a, many, "3");
        expect(t, "files kept", istr(a, many.len), istr(a, COMPACT_FILES));
        expect(t, "files newest", many[many.len-1], "3");
    }

    // A plan approved with a clean context: the harness's checkpoint
    {
        Slice<Msg> h = {};
        Msg nudge = {};
        nudge.role = ROLE_USER;
        nudge.text = "A REMINDER";
        Msg mine = {};
        mine.role = ROLE_USER;
        mine.user = 1;
        mine.text = "  First, do not commit.  ";
        h = push(a, h, mine);
        h = push(a, h, testmsg(a, ROLE_ASSISTANT, 0, "read"));
        h = push(a, h, nudge);
        mine.text = "Second.";
        h = push(a, h, mine);
        PlanClear pc = {};
        pc.prev     = "## Goal\nOLD GOAL\n\n## Progress\nOLD PROGRESS";
        pc.plan     = "# Plan\n\n- PLANNED";
        pc.planfile = "/s/plan.md";
        pc.todo     = 1;
        Str  s  = planclearsummary(a, h, &pc);
        auto in = [&](Str x) { return find(s, x)>=0 ? Str("in") : Str("out"); };
        expect(t, "planclear goal", istr(a, hasgoal(s)), "1");
        expect(t, "planclear first", in("<user-message>\nFirst, do not commit.\n</user-message>"), "in");
        expect(t, "planclear order", istr(a, find(s, "First,") < find(s, "Second.")), "1");
        expect(t, "planclear no nudge", in("REMINDER"), "out");
        expect(t, "planclear prev goal", in("OLD GOAL"), "in");
        expect(t, "planclear prev progress", in("OLD PROGRESS"), "out");
        expect(t, "planclear plan", in("also in /s/plan.md:\n\n# Plan\n\n- PLANNED"), "in");
        expect(t, "planclear todo", in("todo_write"), "in");

        // Again, after a plan's checkpoint: its user's words, not its
        // plan, which was carried out, nor its intro twice
        PlanClear pc2 = {};
        pc2.prev     = s;
        pc2.plan     = "# Plan two";
        pc2.planfile = "/s/plan.md";
        Str  s2  = planclearsummary(a, h, &pc2);
        auto in2 = [&](Str x) { return find(s2, x)>=0 ? Str("in") : Str("out"); };
        auto n2  = [&](Str x) {
            i64 n = 0;
            for (iz at = find(s2, x); at >= 0; n++) {
                iz next = find(cuthead(s2, at+1), x);
                at = next<0 ? -1 : at+1+next;
            }
            return istr(a, n);
        };
        expect(t, "planclear again first plan", in2("PLANNED"), "out");
        expect(t, "planclear again plan", in2("# Plan two"), "in");
        expect(t, "planclear again words", in2("First, do not commit."), "in");
        expect(t, "planclear again intro", n2("The user approved the plan below"), "1");
        expect(t, "planclear again sections", n2("## Approved plan"), "1");
        expect(t, "planclear again next", n2("## Next steps"), "1");

        // A skill the user invoked: what was typed, not its instructions
        Slice<Msg> sk = {};
        mine.text = "<skill name=\"guide\" dir=\"/d/guide\">\nGUIDE-BODY\n</skill>\n\nGo slow.";
        sk = push(a, sk, mine);
        mine.text = "<skill name=\"mine\" dir=\"/d/mine\">\nMINE-BODY\n</skill>";
        sk = push(a, sk, mine);
        mine.text = "<skill name=\"nodir\">\nNODIR-BODY\n</skill>";
        sk = push(a, sk, mine);
        mine.text = "<skill name=\"bad\">\nNOT CLOSED";  // not a skill's: as is
        sk = push(a, sk, mine);
        mine.text = "<skill name=\"zz\" dir=\">\nTAG-ODD\n</skill>";  // typed, unknown
        sk = push(a, sk, mine);
        PlanClear pc3 = {};
        pc3.planfile = "/s/plan.md";
        Skill k = {};
        k.name = "guide";
        k.dir  = "/d/guide";
        pc3.skills = push(a, pc3.skills, k);
        k.name   = "mine";
        k.dir    = "/d/mine";
        k.hidden = 1;
        pc3.skills = push(a, pc3.skills, k);
        k = {};
        k.name   = "nodir";  // relayed and hidden: no tool, no directory
        k.peer   = 1;
        k.hidden = 1;
        pc3.skills = push(a, pc3.skills, k);
        pc3.skilltool = 1;
        Str  s3  = planclearsummary(a, sk, &pc3);
        auto in3 = [&](Str x) { return find(s3, x)>=0 ? Str("in") : Str("out"); };
        expect(t, "planclear skill typed", in3("<user-message>\n/guide Go slow.\n\n(The skill guide's"), "in");
        expect(t, "planclear skill body", in3("GUIDE-BODY"), "out");
        expect(t, "planclear skill loadable", in3("load it with the skill tool"), "in");
        expect(t, "planclear skill no args", in3("<user-message>\n/mine\n\n(The skill mine's"), "in");
        expect(t, "planclear skill hidden body", in3("MINE-BODY"), "out");
        expect(t, "planclear skill hidden", in3("read its SKILL.md in /d/mine if the work"), "in");
        expect(t, "planclear skill unknown", in3("TAG-ODD"), "in");
        expect(t, "planclear skill nowhere", in3("<user-message>\n<skill name=\"nodir\">\nNODIR-BODY\n</skill>\n</user-message>"), "in");
        expect(t, "planclear skill malformed", in3("<skill name=\"bad\">\nNOT CLOSED"), "in");

        // Too long to repeat, many messages: the file named, the oldest left out
        Slice<Msg> many = {};
        mine.text = testmsg(a, ROLE_USER, 6000, {}).text;
        for (i32 i = 0; i < 6; i++) {
            many = push(a, many, mine);
        }
        pc = {};
        pc.planfile = "/s/plan.md";
        s = planclearsummary(a, many, &pc);
        expect(t, "planclear file", in("In /s/plan.md, too long to repeat here"), "in");
        expect(t, "planclear dropped", in("(3 older ones left out)"), "in");
        expect(t, "planclear cut", in("bytes omitted"), "in");
        expect(t, "planclear no prev", in("summary of the conversation before"), "out");
        expect(t, "planclear no todo", in("todo_write"), "out");
    }
}
