// Phones' tests: their keys and names in the state directory, what a
// phone's request comes to for the engine, and a log's lines by their
// heads

// The phones there are: "NAME|NAME", the oldest first.
static Str phnames(PhoneFiles *f, Arena *a)
{
    Buf b(a, 256);
    for (Phone *p = phonelist(f, a); p; p = p->next) {
        print(&b, b.len ? Str("|") : Str(""));
        print(&b, p->name);
    }
    return finish(&b);
}

static Str phread(Os *os, Arena *a, Str path)
{
    Read rd = os_read(os, a, path, 1<<16);
    return rd.err==READ_OK ? rd.data : Str("(none)");
}

static void test_phonekeys(Test *t)
{
    Arena a  = t->perm;
    Arena s  = carve(&a, (iz)4<<20);
    Os   *os = newos(&a, (iz)8<<20);
    os->now  = (i64)1000*1000*1000*1000;  // 1e9 ms

    PhoneFiles f = phonefiles(os, &a, "/st");
    expect(t, "phones.none", phnames(&f, &a), "");
    Str id = {};
    expect(t, "phones.none.change", phonechange(&f, &a, s, "Pixel", 0, &id), "no such device");
    expect(t, "phones.none.folder", os_stat(os, s, "/st/phones").type ? Str("made") :
           Str("no"), "no");

    // One, and what is kept of it
    PhoneNew one = phoneadd(&f, &a, s, " Pixel\t8\n");
    expect(t, "phones.add", one.err, "");
    expect(t, "phones.add.name", one.phone.name, "Pixel 8");
    expect(t, "phones.add.key", istr(&a, one.key.len), "43");
    expect(t, "phones.add.hash", one.phone.hash, cfgsha256(&a, one.key));
    expect(t, "phones.add.id", one.phone.id, takehead(one.phone.hash, 16));
    Str file = phonepath(&f, &a, one.phone.id, ".json");
    Buf b(&a, 256);
    print(&b, "{\"key\":\"");
    print(&b, one.phone.hash);
    print(&b, "\",\"name\":\"Pixel 8\",\"paired\":1000000000}\n");
    expect(t, "phones.add.file", phread(os, &a, file), finish(&b));
    expect(t, "phones.unlocked", os_lockheld(os, s, "/st/phones/lock") ? Str("held") : Str("free"),
           "free");

    // By its key alone
    expect(t, "phones.key", phonebykey(&f, &a, one.key).name, "Pixel 8");
    expect(t, "phones.key.hash", phonebykey(&f, &a, one.phone.hash).id, "");
    expect(t, "phones.key.none", phonebykey(&f, &a, {}).id, "");
    expect(t, "phones.key.short", phonebykey(&f, &a, cuttail(one.key, 1)).id, "");
    expect(t, "phones.key.long", phonebykey(&f, &a, concat(&a, one.key, "A")).id, "");
    b32 opened = 0;
    for (iz i = 0; i < one.key.len; i++) {
        Str k = clone(&a, one.key);
        k.data[i] ^= 1;
        opened |= phonebykey(&f, &a, k).id.len != 0;
    }
    expect(t, "phones.key.changed", opened ? Str("opens") : Str("no"), "no");
    Str two43 = clone(&a, one.key);  // a key of no phone
    two43.data[0] ^= 1;
    Str kept  = phread(os, &a, file);
    Str other = clone(&a, kept);  // another key's digest that begins alike
    other.data[8+63] = other[8+63]=='0' ? '1' : '0';
    os_write(os, s, file, other);
    expect(t, "phones.key.alike", phonebykey(&f, &a, one.key).id, "");
    expect(t, "phones.key.alike.there", phnames(&f, &a), "Pixel 8");
    os_write(os, s, file, kept);

    // Nor is it unknown for a file that can't be read just now
    os->failreads = 1;
    Phone q = phonebykey(&f, &a, one.key);
    expect(t, "phones.key.fault", q.fault && !q.id.len ? Str("can't tell") : Str("tells"),
           "can't tell");
    q = phonebykey(&f, &a, two43);
    expect(t, "phones.key.fault.none", q.fault || q.id.len ? Str("can't tell") : Str("none"),
           "none");
    os->failreads = 0;
    q = phonebykey(&f, &a, one.key);
    expect(t, "phones.key.fault.over", q.fault ? Str{} : q.name, "Pixel 8");

    // No two of one name, whatever the case
    static struct {
        Str text;
        Str want;
    } const names[] = {
        {"PIXEL 8", "PIXEL 8 (2)"},
        {"pixel 8", "pixel 8 (3)"},
        {"Pixel 8 (2)", "Pixel 8 (2) (2)"},
        {"", "Mobile"},
        {" \n\t", "Mobile (2)"},
        {"\x01", "Mobile (3)"},
        {"\"\\", "\"\\"},
        {"0123456789012345678901234567890123456789", "0123456789012345678901234567890123456789"},
        {"0123456789012345678901234567890123456789 0", "0123456789012345678901234567890123456789…"},
        {"0123456789012345678901234567890123456789 1",
         "0123456789012345678901234567890123456789… (2)"},
        // As many bytes as leave room for a number, whole characters
        {"ああああああああああああああああああああ", "ああああああああああああああああああ"},
        {"ああああああああああああああああああああ", "ああああああああああああああああああ (2)"},
    };
    for (iz i = 0; i < countof(names); i++) {
        os->now += 1000*1000;
        PhoneNew n = phoneadd(&f, &a, s, names[i].text);
        expect(t, "phones.names", n.phone.name, names[i].want);
        expect(t, "phones.names.read", phonebykey(&f, &a, n.key).name, names[i].want);
    }
    PhoneNew two = phoneadd(&f, &a, s, one.phone.id);
    expect(t, "phones.names.id", two.phone.name, concat(&a, one.phone.id, " (2)"));

    // Renamed: it keeps its key
    Str name = "pixel 8";
    os->now += 1000*1000;
    expect(t, "phones.rename.own", phonechange(&f, &a, s, one.phone.id, &name, &id), "");
    expect(t, "phones.rename.id", id, one.phone.id);
    expect(t, "phones.rename.own.name", phonebykey(&f, &a, one.key).name, "pixel 8");
    expect(t, "phones.rename.own.paired", istr(&a, phonebykey(&f, &a, one.key).paired),
           "1000000000");
    name = "mobile";
    expect(t, "phones.rename.other", phonechange(&f, &a, s, "PIXEL 8", &name, &id), "");
    expect(t, "phones.rename.other.name", phonebykey(&f, &a, one.key).name, "mobile (4)");
    name = " \n";
    expect(t, "phones.rename.empty", phonechange(&f, &a, s, "mobile (4)", &name, &id),
           "a mobile device needs a name");
    expect(t, "phones.rename.empty.name", phonebykey(&f, &a, one.key).name, "mobile (4)");
    expect(t, "phones.rename.none", phonechange(&f, &a, s, "nobody", &name, &id), "no such device");
    expect(t, "phones.rename.unlocked", os_lockheld(os, s, "/st/phones/lock") ? Str("held") :
           Str("free"), "free");

    // Seen: noted now and then
    Str   seen = phonepath(&f, &a, one.phone.id, ".seen");
    Phone p    = phonebykey(&f, &a, one.key);
    expect(t, "phones.seen.none", istr(&a, p.seen), "0");
    phoneseen(&f, s, &p);
    i64 first = os_time(os);
    expect(t, "phones.seen", phread(os, &a, seen), istr(&a, first));
    expect(t, "phones.seen.read", istr(&a, phonebykey(&f, &a, one.key).seen), istr(&a, first));
    os->now += (PHONE_SEENMS-1)*(i64)1000;
    p = phonebykey(&f, &a, one.key);
    phoneseen(&f, s, &p);
    expect(t, "phones.seen.soon", phread(os, &a, seen), istr(&a, first));
    os->now += 1000;
    iz lock = os_lockfile(os, s, "/st/phones/lock");
    phoneseen(&f, s, &p);
    expect(t, "phones.seen.locked", phread(os, &a, seen), istr(&a, first));
    os_unlockfile(os, lock);
    phoneseen(&f, s, &p);
    expect(t, "phones.seen.later", phread(os, &a, seen), istr(&a, first+PHONE_SEENMS));
    os->now -= (i64)3600*1000*1000;  // a clock set back
    phoneseen(&f, s, &p);
    expect(t, "phones.seen.back", phread(os, &a, seen), istr(&a, os_time(os)));

    // While another changes them, which may take too long
    lock = os_lockfile(os, s, "/st/phones/lock");
    Str busy = "can't write to phones/ in the state directory";
    expect(t, "phones.locked.add", phoneadd(&f, &a, s, "x").err, busy);
    expect(t, "phones.locked.add.key", phoneadd(&f, &a, s, "x").key, "");
    expect(t, "phones.locked.revoke", phonechange(&f, &a, s, "mobile (4)", 0, &id), busy);
    expect(t, "phones.locked.still", phonebykey(&f, &a, one.key).name, "mobile (4)");
    PhoneFiles g = phonefiles(os, &a, "/st");
    testnoevent  = 1;
    expect(t, "phones.locked.noevent", phoneadd(&g, &a, s, "x").err, busy);
    testnoevent  = 0;
    os_unlockfile(os, lock);

    // Unpaired: its key opens nothing, and nothing of it stays
    expect(t, "phones.revoke", phonechange(&f, &a, s, "MOBILE (4)", 0, &id), "");
    expect(t, "phones.revoke.id", id, one.phone.id);
    expect(t, "phones.revoke.key", phonebykey(&f, &a, one.key).id, "");
    expect(t, "phones.revoke.file", phread(os, &a, file), "(none)");
    expect(t, "phones.revoke.seen", phread(os, &a, seen), "(none)");
    expect(t, "phones.revoke.again", phonechange(&f, &a, s, "mobile (4)", 0, &id), "no such device");
    os->now += (i64)3600*1000*1000;
    p.seen = 0;
    phoneseen(&f, s, &p);  // one that came just before
    expect(t, "phones.revoke.late", phread(os, &a, seen), "(none)");
    expect(t, "phones.revoke.others", phonebykey(&f, &a, two.key).name, two.phone.name);

    // An id goes before a name: a phone can't be named to be taken for
    // another
    Str idname = two.phone.id;
    os_write(os, s, "/st/phones/0123456789abcdef.json",
             concat(&a, concat(&a, "{\"key\":\"0123456789abcdef0123456789abcdef0123456789abcdef"
                               "0123456789abcdef\",\"name\":\"", idname), "\",\"paired\":1}"));
    expect(t, "phones.which.id", phonechange(&f, &a, s, idname, 0, &id), "");
    expect(t, "phones.which.id.id", id, idname);
}

// Files that no phone made are none, and nothing in one can break the
// list.
static void test_phonefiles(Test *t)
{
    Arena      a  = t->perm;
    Arena      s  = carve(&a, (iz)1<<20);
    Os        *os = newos(&a, (iz)1<<20);
    PhoneFiles f  = phonefiles(os, &a, "/st");
    static struct {
        Str name;
        Str data;
        Str want;
    } const files[] = {
        {"00000000000000a1", "{\"key\":\"00000000000000a1000000000000000000000000000000000000000000000000\","
                             "\"name\":\"A\",\"paired\":5}", "A"},
        {"00000000000000a2", "{\"key\":\"00000000000000a2000000000000000000000000000000000000000000000000\","
                             "\"name\":\"Older\",\"paired\":4}", "Older|A"},
        {"00000000000000a3", "{\"key\":\"00000000000000a3000000000000000000000000000000000000000000000000\","
                             "\"name\":\"B\",\"paired\":5}", "Older|A|B"},
        {"00000000000000b1", "", "Older|A|B"},
        {"00000000000000b2", "{", "Older|A|B"},
        {"00000000000000b3", "[]", "Older|A|B"},
        {"00000000000000b4", "{\"key\":\"00000000000000b5000000000000000000000000000000000000000000000000\"}",
         "Older|A|B"},
        {"00000000000000b5", "{\"key\":\"00000000000000b5\"}", "Older|A|B"},
        {"00000000000000b6", "{\"key\":7}", "Older|A|B"},
        {"00000000000000B7", "{\"key\":\"00000000000000B7000000000000000000000000000000000000000000000000\"}",
         "Older|A|B"},
        {"0000000000000b8", "{\"key\":\"0000000000000b80000000000000000000000000000000000000000000000000\"}",
         "Older|A|B"},
        {"notes", "{\"key\":\"notes\"}", "Older|A|B"},
        {"00000000000000c1", "{\"key\":\"00000000000000c1000000000000000000000000000000000000000000000000\","
                             "\"paired\":6}", "Older|A|B|00000000000000c1"},
        {"00000000000000c2", "{\"key\":\"00000000000000c2000000000000000000000000000000000000000000000000\","
                             "\"name\":\"a\\nb\\u0000\\tc \",\"paired\":7}",
         "Older|A|B|00000000000000c1|a b c"},
        {"00000000000000c3", "{\"key\":\"00000000000000c3000000000000000000000000000000000000000000000000\","
                             "\"name\":[\"x\"],\"paired\":\"8\"}",
         "00000000000000c3|Older|A|B|00000000000000c1|a b c"},
    };
    for (iz i = 0; i < countof(files); i++) {
        Str path = concat(&a, concat(&a, "/st/phones/", files[i].name), ".json");
        os_write(os, s, path, files[i].data);
        expect(t, concat(&a, "phonefiles.", files[i].name), phnames(&f, &a), files[i].want);
    }
    os_mkdirs(os, s, "/st/phones/00000000000000d1.json");
    os_write(os, s, "/st/phones/00000000000000a1.seen", "junk");
    Buf big(&a, PHONE_FILEMAX+1);
    print(&big, files[0].data);
    while (big.len <= PHONE_FILEMAX) {
        putbyte(&big, ' ');
    }
    os_write(os, s, "/st/phones/00000000000000a1.json", finish(&big));
    expect(t, "phonefiles.big", phnames(&f, &a), "00000000000000c3|Older|B|00000000000000c1|a b c");
}

static void test_phonedo(Test *t)
{
    static struct {
        Str body;
        Str want;  // what follows the command's head, or why not
    } const tests[] = {
        {R"({"do":"prompt","sid":"S","text":"hi","once":"a"})",
         R"(prompt,"text":"hi","once":"a"})"},
        {R"({"do":"steer","sid":"S","text":"\u0000\"\\\n é","once":"0123456789012345678901234567890123456789012345678901234567890123"})",
         R"(steer,"text":"\u0000\"\\\n é","once":"0123456789012345678901234567890123456789012345678901234567890123"})"},
        {R"({"do":"prompt","sid":"S","text":"hi","once":"01234567890123456789012345678901234567890123456789012345678901234"})",
         "once must name what is sent, in at most 64 bytes"},
        {R"({"do":"prompt","sid":"S","text":"hi"})",
         "once must name what is sent, in at most 64 bytes"},
        {R"({"do":"prompt","sid":"S","text":" \n","once":"a"})", "text is required"},
        {R"({"do":"prompt","sid":"S","text":["hi"],"once":"a"})", "text is required"},

        // Nothing else that it says goes along, nor twice
        {R"({"do":"prompt","sid":"S","text":"hi","once":"a","id":1,"cmd":"quit","phone":"me","images":["img/1.png"],"files":["f"],"skill":"x","mode":"bypass","attended":1,"always":1,"on":1,"req":"r"})",
         R"(prompt,"text":"hi","once":"a"})"},
        {R"({"do":"cancel","sid":"S","text":"hi","on":1})", "cancel}"},
        {R"({"do":"pause","sid":"S","text":"hi"})", "pause}"},
        {R"({"do":"continue","sid":"S"})", "continue}"},
        {R"({"do":"unqueue","sid":"S","item":3,"x":1})", R"(unqueue,"item":3})"},
        {R"({"do":"unqueue","sid":"S"})", R"(unqueue,"item":0})"},
        {R"({"do":"ask.touch","sid":"S","req":"c1/ask","on":1})", R"(ask.touch,"req":"c1/ask"})"},
        {R"({"do":"unqueue","sid":"S","item":3,"once":"b"})", R"(unqueue,"item":3,"once":"b"})"},
        {R"({"do":"cancel","sid":"S","once":7})", "cancel}"},
        {R"({"do":"cancel","sid":"S","once":"01234567890123456789012345678901234567890123456789012345678901234"})",
         "once must name what is sent, in at most 64 bytes"},
        {R"({"do":"job.kill","sid":"S","job":4})", R"(job.kill,"job":4})"},
        {R"({"do":"job.kill","sid":"S","job":"all"})", R"(job.kill,"job":0})"},
        {R"({"do":"call.stop","sid":"S"})", "call.stop}"},
        {R"({"do":"call.stop","sid":"S","call":"c1"})", R"(call.stop,"call":"c1"})"},
        {R"({"do":"background","sid":"S","call":"c1","all":1})", R"(background,"call":"c1"})"},
        {R"({"do":"background","sid":"S","call":7})", "background}"},
        {R"({"do":"unshare","sid":"S","on":1,"seen":1,"state":1})", R"(share,"on":0})"},

        // An answer is yes or no, once
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow"})",
         R"(answer,"req":"r1","decision":"allow"})"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"deny","note":"no \"x\"","always":1,"scope":"all","mode":"build"})",
         R"(answer,"req":"r1","decision":"deny","note":"no \"x\""})"},
        {R"({"do":"answer","sid":"S","decision":"allow"})",
         R"(answer,"req":"","decision":"allow"})"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"always"})",
         R"(decision must be "allow" or "deny")"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"Allow"})",
         R"(decision must be "allow" or "deny")"},
        {R"({"do":"answer","sid":"S","req":"r1"})", R"(decision must be "allow" or "deny")"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":true})",
         R"(decision must be "allow" or "deny")"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":[{"pick":[0,2]},{"text":"so"},{},{"pick":[],"text":"","x":1}]})",
         R"(answer,"req":"r1","decision":"allow","answers":[{"pick":[0,2]},{"text":"so"},{},{"pick":[],"text":""}]})"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":[{"pick":["0",1.5,null,-3]}]})",
         R"(answer,"req":"r1","decision":"allow","answers":[{"pick":[-1,-1,-1,-3]}]})"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":[]})",
         R"(answer,"req":"r1","decision":"allow","answers":[]})"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":{}})",
         "answers must be a list of {pick, text}, one for each question"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":null})",
         "answers must be a list of {pick, text}, one for each question"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":[{"pick":1}]})",
         "answers must be a list of {pick, text}, one for each question"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":[{},{"text":1},{}]})",
         "answers must be a list of {pick, text}, one for each question"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":[{},[]]})",
         "answers must be a list of {pick, text}, one for each question"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":[{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{}]})",
         "answers must be a list of {pick, text}, one for each question"},
        {R"({"do":"answer","sid":"S","req":"r1","decision":"allow","answers":[{"pick":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0]}]})",
         "answers must be a list of {pick, text}, one for each question"},

        // Everything else is the computer's
        {R"({"do":"mode","sid":"S","mode":"bypass"})", "a mobile device can't do this"},
        {R"({"do":"share","sid":"S","on":1})", "a mobile device can't do this"},
        {R"({"do":"grant","sid":"S"})", "a mobile device can't do this"},
        {R"({"do":"quit"})", "a mobile device can't do this"},
        {R"({"do":"","sid":"S"})", "a mobile device can't do this"},
        {R"({"do":"PROMPT","sid":"S"})", "a mobile device can't do this"},
        {R"({"do":["prompt"],"sid":"S"})", "a mobile device can't do this"},
        {R"({"sid":"S"})", "a mobile device can't do this"},
        {R"([])", "a mobile device can't do this"},
        {R"()", "a mobile device can't do this"},
        {R"({"do":"cancel"})", "sid must name the session"},
        {R"({"do":"cancel","sid":""})", "sid must name the session"},
        {R"({"do":"cancel","sid":"../S"})", "sid must name the session"},
        {R"({"do":"cancel","sid":["S"]})", "sid must name the session"},
    };
    Str sid = "20261227-222558-5e86";
    for (iz i = 0; i < countof(tests); i++) {
        Arena a    = t->perm;
        Str   key  = "\"sid\":\"S\"";
        Buf   b(&a, tests[i].body.len + 64);
        for (iz k = 0; k < tests[i].body.len;) {
            b32 at = startswith(cuthead(tests[i].body, k), key);
            print(&b, at ? concat(&a, concat(&a, "\"sid\":\"", sid), "\"")
                         : takehead(cuthead(tests[i].body, k), 1));
            k += at ? key.len : 1;
        }
        PhoneDo d = phonedo(&a, finish(&b), "My \"phone\"", 7);
        Str got = d.err;
        if (!d.err.len) {
            // {"cmd":NAME,"id":7,"sid":...,"phone":...,REST
            Buf  head(&a, 256);
            print(&head, "\",\"id\":7,\"sid\":\"");
            print(&head, sid);
            print(&head, "\",\"phone\":\"My \\\"phone\\\"\"");
            Str  start = "{\"cmd\":\"";
            Str  mid   = finish(&head);
            Str  line  = cuthead(d.line, startswith(d.line, start) ? start.len : 0);
            iz   n     = find(line, mid);
            got = n<0 ? d.line : concat(&a, takehead(line, n), trim(cuthead(line, n+mid.len)));
            expect(t, "phonedo.line", istr(&a, jsonparse(&a, d.line).root->type),
                   istr(&a, JSON_OBJECT));
        } else {
            expect(t, "phonedo.noline", d.line, "");
        }
        expect(t, concat(&a, "phonedo.", takehead(tests[i].body, tests[i].body.len<60 ?
                                                  tests[i].body.len : 60)), got, tests[i].want);
    }
}

static void test_linksto(Test *t)
{
    static struct {
        Str text;
        Str src;
        b32 want;
    } const tests[] = {
        {"![A](a.png)", "a.png", 1},
        {"See [it](a.png).", "a.png", 1},
        {"![A]( a.png \"A title\")", "a.png", 1},
        {"![A](<a b.png>)", "a b.png", 1},
        {"![A]( <a b.png> )", "a b.png", 1},
        {"![A][1]\n\n[1]: a.png\n", "a.png", 1},
        {"![A][1]\n\n[1]:\n  <a.png>", "a.png", 1},
        {"[1]: a.png", "a.png", 1},
        {"<img width=3 src=\"a.png\">", "a.png", 1},
        {"<img SRC='a.png'/>", "a.png", 1},
        {"<img src=a.png>", "a.png", 1},
        {"![A](my\\_a.png)", "my_a.png", 1},
        {"![A](d\\e.png)", "d\\e.png", 1},
        {"![A](d\\_e.png)", "d\\_e.png", 1},
        {"![A](x.png) ![B](a.png)", "a.png", 1},
        {"![A](a.png)", "a.pn", 0},
        {"![A](a.png)", ".png", 0},
        {"![A](d/a.png)", "a.png", 0},
        {"![A](a.png.txt)", "a.png", 0},
        {"![A](a.png)", "", 0},
        {"![A](a.png", "a.png", 1},  // as if a line ended there
        {"![A](a.pn", "a.png", 0},
        {"![A](a.png\\", "a.png", 0},
        {"I wrote a.png for you", "a.png", 0},
        {"I wrote (a.png) for you", "a.png", 0},
        {"It is: a.png", "a.png", 0},
        {"x = \"a.png\"", "a.png", 0},
        {"`a.png`", "a.png", 0},
        {"a.png", "a.png", 0},
        {"](", "a", 0},
        {"", "a.png", 0},
    };
    for (i32 i = 0; i < countof(tests); i++) {
        expect(t, tests[i].text, linksto(tests[i].text, tests[i].src) ? Str("yes") : Str("no"),
               tests[i].want ? Str("yes") : Str("no"));
    }
    expect(t, "png", imagetype("\x89PNG\r\n\x1a\nmore"), "image/png");
    expect(t, "webp", imagetype("RIFF1234WEBPVP8 "), "image/webp");
    expect(t, "wave", imagetype("RIFF1234WAVEfmt "), "");
    expect(t, "riff", imagetype("RIFF1"), "");
    static u8 const bmp[26] = {'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 40};
    expect(t, "bmp", imagetype({(u8 *)bmp, countof(bmp)}),
           "image/bmp");
    expect(t, "bmi", imagetype("BMI,age,name,and,more,of,a,table"), "");
    static struct {
        Str line;
        Str want;
    } const recs[] = {
        {R"x({"seq":3,"ev":"user","text":"![A](a.png)"})x", "yes"},
        {R"x({"seq":3,"ev":"assistant","blocks":[{"t":"think","text":"![A](a.png)"},{"t":"text","text":"No"}]})x", "no"},
        {R"x({"seq":3,"ev":"assistant","blocks":[{"t":"text","text":"No"},{"t":"text","text":"![A](a.png)"}]})x", "yes"},
        {R"x({"seq":3,"ev":"ask","kind":"plan","detail":"![A](a.png)"})x", "yes"},
        {R"x({"seq":3,"ev":"ask","kind":"command","detail":"![A](a.png)"})x", "no"},
        {R"x({"seq":3,"ev":"compact","summary":"![A](a.png)"})x", "yes"},
        {R"x({"seq":3,"ev":"tool_result","text":"![A](a.png)"})x", "no"},
    };
    for (i32 i = 0; i < countof(recs); i++) {
        Arena a   = t->perm;
        EvRec rec = evparse(&a, recs[i].line);
        expect(t, recs[i].line, reclinks(&rec, "a.png") ? Str("yes") : Str("no"), recs[i].want);
    }
    expect(t, "html", imagetype("<html>"), "");
    expect(t, "nothing", imagetype({}), "");
}

static void test_lineseq(Test *t)
{
    static struct {
        Str line;
        Str want;
    } const tests[] = {
        {R"({"sid":"S1","seq":1,"ts":5,"ev":"session"})", "1"},
        {R"({"sid":"S1","seq":123456789012345678,"ts":5})", "123456789012345678"},
        {R"({"sid":"S1","seq":0,"ts":5})", "0"},
        {R"({"sid":"S1","seq":1234567890123456789,"ts":5})", "-1"},
        {R"({"sid":"S1","seq":12)", "-1"},   // cut short
        {R"({"sid":"S1","seq":12})", "-1"},
        {R"({"sid":"S1","seq":,"ts":5})", "-1"},
        {R"({"sid":"S1","seq":-1,"ts":5})", "-1"},
        {R"({"sid":"S1","seq": 1,"ts":5})", "-1"},
        {R"({"sid":"S1","seq":"1","ts":5})", "-1"},
        {R"({"sid":"S2","seq":1,"ts":5})", "-1"},
        {R"({"sid":"S1x","seq":1,"ts":5})", "-1"},
        {R"({"seq":1,"sid":"S1","ts":5})", "-1"},
        {R"( {"sid":"S1","seq":1,"ts":5})", "-1"},
        {"", "-1"},
        {"{", "-1"},
    };
    for (iz i = 0; i < countof(tests); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "lineseq.", tests[i].line), istr(&a, lineseq(tests[i].line, "S1")),
               tests[i].want);
    }

    // As the log's writer has it
    Arena a = t->perm;
    Buf   b(&a, 256);
    EvOut w = evbegin(&b, "S1", 42, 7, EV_USER);
    putstrkey(&w.json, "text", "hi");
    expect(t, "lineseq.evbegin", istr(&a, lineseq(evend(&w), "S1")), "42");
}

static void test_phones(Test *t)
{
    test_phonekeys(t);
    test_phonefiles(t);
    test_phonedo(t);
    test_linksto(t);
    test_lineseq(t);
}
