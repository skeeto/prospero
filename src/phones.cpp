// Paired phones: who may ask anything of this computer's engine
//
// A phone is paired once, by a code that the user shows it (phone.pair,
// phoneserve.cpp), and gets a key: 32 random bytes, which it sends with
// every request from then on. The key isn't kept here, only its SHA-256,
// in a file of the phone's own in the state directory:
//
//   phones/ID.json     {"key":"<64 hex digits>","name":"Pixel 8","paired":T}
//   phones/ID.seen     when it came last, to a few minutes (epoch ms)
//   phones/PORT.lock   locked by the Prospero that listens for them there
//   phones/taken       made when another program was found at their port:
//                      it may know the key of any that was paired before
//
// ID is the digest's first 16 digits, so that a key leads to its file,
// and without the file it opens nothing. A phone is unpaired by removing
// it, which any process of the user's can do, with no engine at all:
// "prospero mobile revoke NAME", over ssh too, if the phone is lost.
// Changes are made under a lock (phones/lock), or one process could
// write back what another just removed.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    PHONE_KEYBYTES = 32,
    PHONE_KEYLEN   = 43,           // in base64url
    PHONE_IDLEN    = 16,
    PHONE_FILEMAX  = 4096,
    PHONE_SEENMS   = 5*60*1000,    // ID.seen is at most this old
    PHONE_LOCKMS   = 2000,         // and a lock is waited for this long
};

struct Phone {
    Phone *next;
    Str    id;      // null: no such phone
    Str    name;    // one line, unlike every other phone's
    Str    hash;    // of its key
    i64    paired;  // epoch ms
    i64    seen;    // likewise, or 0
    b32    fault;   // without an id: its file can't be read now
};

// Whoever works with the phones' files, on one thread.
struct PhoneFiles {
    Os   *os;
    Str   dir;
    Event nap;   // to wait for a lock that another has
    b32   naps;  // it was made
};

static PhoneFiles phonefiles(Os *os, Arena *a, Str statedir)
{
    PhoneFiles f = {};
    f.os  = os;
    f.dir = join(a, statedir, "phones");
    return f;
}

// Make their folder, a private one: else another account here could hold
// a lock in it, and no phone could be revoked.
static b32 phonesdir(PhoneFiles *f, Arena scratch)
{
    return os_mkdirs(f->os, scratch, parentdir(f->dir)) &&
           os_mkprivate(f->os, scratch, f->dir);
}

static iz phonelock(PhoneFiles *f, Arena scratch)
{
    Str path = join(&scratch, f->dir, "lock");
    if (!phonesdir(f, scratch)) {
        return -1;
    }
    for (i32 ms = 0;; ms += 20) {
        iz lock = os_lockfile(f->os, scratch, path);
        f->naps = f->naps || (lock<0 && os_eventinit(&f->nap));
        if (lock>=0 || !f->naps || ms>=PHONE_LOCKMS) {
            return lock;
        }
        os_wait(&f->nap, 20);
    }
}

static Str phonepath(PhoneFiles *f, Arena *a, Str id, Str suffix)
{
    return concat(a, join(a, f->dir, id), suffix);
}

// The lock of whoever listens for the phones on a port, which tells
// another Prospero that finds the port taken that it isn't a stranger's.
static Str phoneport(PhoneFiles *f, Arena *a, i32 port)
{
    Buf b(a, 16);
    print(&b, (i64)port);
    return phonepath(f, a, finish(&b), ".lock");
}

// When another program was last found at the phones' port, or 0.
static i64 phonestaken(PhoneFiles *f, Arena scratch)
{
    Str path = phonepath(f, &scratch, "taken", {});
    return os_stat(f->os, scratch, path).mtime;
}

// A phone by its id, or one without an id if there is none, or if that
// can't be told (fault).
static Phone phoneread(PhoneFiles *f, Arena *a, Str id)
{
    Phone p  = {};
    b32   ok = id.len == PHONE_IDLEN;
    for (iz i = 0; ok && i < id.len; i++) {
        ok = digit(id[i]) || (id[i]>='a' && id[i]<='f');
    }
    if (!ok) {
        return p;
    }
    Read  rd   = os_read(f->os, a, phonepath(f, a, id, ".json"), PHONE_FILEMAX);
    Json *j    = rd.err==READ_OK ? jsonparse(a, rd.data).root : 0;
    Str   hash = j ? jsonstr(jsonget(j, "key")) : Str{};
    if (hash.len!=64 || !startswith(hash, id)) {
        p.fault = rd.err == READ_IO;
        return p;
    }
    Str name = cleantitle(a, jsonstr(jsonget(j, "name")), PHONE_NAMEMAX);
    Str seen = os_read(f->os, a, phonepath(f, a, id, ".seen"), 32).data;
    Int at   = parseint(trim(seen));
    p.id     = clone(a, id);
    p.name   = name.len && name.len<=PHONE_NAMEMAX ? name : p.id;
    p.hash   = hash;
    p.paired = jsonint(jsonget(j, "paired"), 0);
    p.seen   = at.ok ? at.val : 0;
    return p;
}

// Every paired phone, the oldest first.
static Phone *phonelist(PhoneFiles *f, Arena *a)
{
    Phone *head = 0;
    for (Dirent *d = os_list(f->os, a, f->dir); d; d = d->next) {
        if (d->isdir || !endswith(d->name, ".json")) {
            continue;
        }
        Phone p = phoneread(f, a, takehead(d->name, d->name.len-5));
        if (!p.id.len) {
            continue;
        }
        Phone **at = &head;
        for (; *at && ((*at)->paired<p.paired ||
                       ((*at)->paired==p.paired && compare((*at)->id, p.id)<0));) {
            at = &(*at)->next;
        }
        Phone *n = alloc<Phone>(a);
        *n       = p;
        n->next  = *at;
        *at      = n;
    }
    return head;
}

// Whether any phone is paired. One whose file can't be read now may be,
// and so may one in a folder that can't be listed whole. set gets a
// number that differs as others are paired.
static b32 phonesany(PhoneFiles *f, Arena scratch, u64 *set = 0)
{
    b32 part = 0;
    b32 any  = 0;
    u64 sum  = 0;
    for (Dirent *d = os_list(f->os, &scratch, f->dir, 0, &part); d; d = d->next) {
        if (!d->isdir && endswith(d->name, ".json") && d->name.len==PHONE_IDLEN+5) {
            any  = 1;
            sum += hash(d->name);  // in whatever order they come
        }
    }
    if (set) {
        *set = sum;
    }
    return any || part;
}

// The phone that a key belongs to, or one without an id (phoneread).
// Digests are compared, so how long that takes says nothing of a key.
static Phone phonebykey(PhoneFiles *f, Arena *a, Str key)
{
    if (key.len != PHONE_KEYLEN) {
        return {};
    }
    Str   hash = cfgsha256(a, key);
    Phone p    = phoneread(f, a, takehead(hash, PHONE_IDLEN));
    return p.hash==hash || p.fault ? p : Phone{};
}

// A phone by its id, else by its name, or null.
static Phone *phonewhich(Phone *head, Str which)
{
    for (Phone *p = head; p; p = p->next) {
        if (p->id == which) {
            return p;
        }
    }
    for (Phone *p = head; p; p = p->next) {
        if (equalfold(p->name, which)) {
            return p;
        }
    }
    return 0;
}

// A name for phone id out of text, or null if there is nothing to show
// in it: a number follows it where another phone has that name, so that
// to name a phone is to name one alone.
static Str phonename(Arena *a, Str text, Phone *others, Str id)
{
    Str name = trim(utf8head(cleantitle(a, text, 40), PHONE_NAMEMAX-8));
    for (i64 n = 1; name.len && n < 10000; n++) {
        Buf b(a, PHONE_NAMEMAX);
        print(&b, name);
        if (n > 1) {
            print(&b, " (");
            print(&b, n);
            putbyte(&b, ')');
        }
        Str got   = finish(&b);
        b32 taken = 0;
        for (Phone *p = others; p; p = p->next) {
            taken |= !(p->id==id) && (p->id==got || equalfold(p->name, got));
        }
        if (!taken) {
            return got;
        }
    }
    return {};
}

static b32 phonewrite(PhoneFiles *f, Arena scratch, Phone p)
{
    Buf     b(&scratch, 512);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "key", p.hash);
    putstrkey(&w, "name", p.name);
    putintkey(&w, "paired", p.paired);
    putend(&w);
    putbyte(&b, '\n');
    Str data = finish(&b);
    Str path = phonepath(f, &scratch, p.id, ".json");
    return os_writemode(f->os, scratch, path, data, 0600);
}

// A phone that isn't paired, let in from its address where none has to be
// ([mobile] pairing): that is its name, and with marks around it its id,
// which no paired phone has.
static Phone phoneguest(Arena *a, u32 addr)
{
    Phone p = {};
    Buf   b(a, PHONE_IDLEN);
    putbyte(&b, '~');
    printipv4(&b, addr);
    iz end = b.len;
    while (b.len < PHONE_IDLEN) {
        putbyte(&b, '~');
    }
    p.id   = finish(&b);
    p.name = takehead(p.id, end);
    p.name = cuthead(p.name, 1);
    return p;
}

// The name of such a phone by its id, or null if it is a paired one's.
static Str guestname(Str id)
{
    return startswith(id, "~") ? cut(cuthead(id, 1), '~').head : Str{};
}

struct PhoneNew {
    Phone phone;
    Str   key;  // the phone's to keep: this computer doesn't
    Str   err;  // why there is none, else null
};

static PhoneNew phoneadd(PhoneFiles *f, Arena *a, Arena scratch, Str name)
{
    PhoneNew r = {};
    u8       raw[PHONE_KEYBYTES];
    if (!os_randbytes(f->os, raw, sizeof(raw))) {
        r.err = "this computer gives no random numbers to make a key of";
        return r;
    }
    iz lock = phonelock(f, scratch);
    if (lock < 0) {
        r.err = "can't write to phones/ in the state directory";
        return r;
    }
    Phone p  = {};
    r.key    = base64url(a, Str{raw, (iz)sizeof(raw)});
    p.hash   = cfgsha256(a, r.key);
    p.id     = takehead(p.hash, PHONE_IDLEN);
    p.name   = phonename(a, name, phonelist(f, &scratch), p.id);
    p.name   = p.name.len ? p.name : phonename(a, "Mobile", phonelist(f, &scratch), p.id);
    p.paired = os_time(f->os);
    if (!phonewrite(f, scratch, p)) {
        r.err = concat(a, "can't keep the device: ", os_lasterr(f->os, a));
        r.key = {};
    }
    r.phone = p;
    os_unlockfile(f->os, lock);
    return r;
}

// Rename a phone, or with no name unpair it. Returns why not, else null.
// Its id, once found, goes to *id.
static Str phonechange(PhoneFiles *f, Arena *a, Arena scratch, Str which, Str *name,
                       Str *id)
{
    if (!phonewhich(phonelist(f, &scratch), which)) {
        return "no such device";  // and no folder made for it
    }
    iz lock = phonelock(f, scratch);
    if (lock < 0) {
        return "can't write to phones/ in the state directory";
    }
    Str    err  = {};
    Phone *head = phonelist(f, &scratch);
    Phone *p    = phonewhich(head, which);
    if (!p) {
        err = "no such device";
    } else if (name) {
        Phone n = *p;
        *id    = clone(a, p->id);
        n.name = phonename(a, *name, head, p->id);
        if (!n.name.len) {
            err = "a mobile device needs a name";
        } else if (!phonewrite(f, scratch, n)) {
            err = concat(a, "can't rename the device: ", os_lasterr(f->os, a));
        }
    } else {
        *id = clone(a, p->id);
        if (!os_remove(f->os, scratch, phonepath(f, a, p->id, ".json"))) {
            err = concat(a, "can't unpair the device: ", os_lasterr(f->os, a));
        } else {
            os_remove(f->os, scratch, phonepath(f, a, p->id, ".seen"));
        }
    }
    os_unlockfile(f->os, lock);
    return err;
}

// Note that a phone is here, unless that was noted a short while ago.
static void phoneseen(PhoneFiles *f, Arena scratch, Phone *p)
{
    i64 now = os_time(f->os);
    if (p->seen<=now && now-p->seen<PHONE_SEENMS) {
        return;
    }
    // Under the lock, or the note could outlast the phone. If another
    // has it, there is a next time.
    Str path = join(&scratch, f->dir, "lock");
    iz  lock = os_lockfile(f->os, scratch, path);
    if (lock < 0) {
        return;
    }
    if (phoneread(f, &scratch, p->id).id.len) {
        Buf b(&scratch, 24);
        print(&b, now);
        Str data = finish(&b);
        Str seen = phonepath(f, &scratch, p->id, ".seen");
        os_writemode(f->os, scratch, seen, data, 0600);
        p->seen = now;
    }
    os_unlockfile(f->os, lock);
}

// Whether the program that was found at the phones' port then may know a
// phone's key (phonestaken).
static b32 phoneknown(Phone *p, i64 taken)
{
    return taken && p->paired<=taken;
}

static void putphone(JsonOut *w, Phone *p, i64 taken)
{
    putstrkey(w, "id", p->id);
    putstrkey(w, "name", p->name);
    putintkey(w, "paired", p->paired);
    if (p->seen) {
        putintkey(w, "seen", p->seen);
    }
    if (phoneknown(p, taken)) {
        putintkey(w, "taken", taken);
    }
}

static Str defaultstate(Os *, Arena *);  // cli.cpp

// prospero mobile: the paired phones as JSONL, or one of them unpaired.
static i32 phonesmain(Os *os, Arena perm, Arena scratch, Str *args, i32 nargs)
{
    Str state  = {};
    Str which  = {};
    b32 revoke = 0;
    for (i32 i = 2; i < nargs; i++) {
        if (args[i]=="--state" && i+1<nargs) {
            state = args[++i];
        } else if (args[i]=="revoke" && i+1<nargs && !revoke) {
            revoke = 1;
            which  = args[++i];
        } else {
            os_print(os, 2, "usage: prospero mobile [revoke NAME] [--state DIR]\n");
            return 2;
        }
    }
    state = state.len ? state : defaultstate(os, &perm);
    PhoneFiles f = phonefiles(os, &perm, state);
    if (revoke) {
        Str id  = {};
        Str err = phonechange(&f, &perm, scratch, which, 0, &id);
        if (err.len) {
            Buf b(&scratch, 64 + which.len + err.len);
            print(&b, "prospero: ");
            print(&b, which);
            print(&b, ": ");
            print(&b, err);
            putbyte(&b, '\n');
            os_print(os, 2, finish(&b));
        }
        return err.len ? 1 : 0;
    }
    i64 taken = phonestaken(&f, scratch);
    for (Phone *p = phonelist(&f, &perm); p; p = p->next) {
        Arena   a = scratch;
        Buf     b(&a, 512);
        JsonOut w = {&b};
        putobject(&w);
        putphone(&w, p, taken);
        putend(&w);
        putbyte(&b, '\n');
        os_print(os, 1, finish(&b));
    }
    return 0;
}
