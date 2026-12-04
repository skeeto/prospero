// The model pickers' rows, apart from ImGui, and the models used last
//
// The picks are modelpicks' (app.cpp): the defaults' row, then for each
// endpoint in the engine's order its models (or its error), then the
// [model] sections none lists. The rows keep that order, grouped. The
// defaults' row comes first, alone, as it stands for following the
// configuration rather than for one endpoint. Then, with no filter, a
// Recent heading over the models used last on the host that are listed
// now. Then a heading for each endpoint, in the order of its first row,
// over its rows, each shown by its model alone: a pinned variant none
// lists joins its endpoint's group, and the sections none lists at all
// come last under "Not listed". A filter matches a row's whole label,
// ENDPOINT/MODEL, ignoring case, so "q/" keeps one endpoint's rows. A
// heading shows only over rows that match, and Recent not at all while
// filtering, since the rows it repeats are then few and just below.
//
// The models used last are kept by host, "" for this computer's hosts
// and a remote by its name, each as its row's label, newest first: at
// most RECENT_SHOWN a host, and RECENT_HOSTS hosts, the one used least
// lately dropped first. A model counts as used when a session switches
// to it or starts on it, by its row's label (pickedlabel): never the
// defaults' row, which comes first anyway, nor a name no row has.
//
// The layout file keeps them in a section of its own:
//
//   [Prospero][Models]
//   Recent=fake/fake:gui_b
//   Recent=q/fake:gui_small
//   Host=box
//   Recent=anthropic/claude-sonnet-5-5
//
// Recent lines before any Host line are this computer's, and each Host
// line begins a host's (empty for this computer's). The hosts go in the
// order they were last used, so that the section read back keeps it.
//
// This is free and unencumbered software released into the public domain.

// A model to pick for a new session, or to switch a session to.
struct ModelPick {
    Str endpoint;  // an endpoint's name, or the default's (maybe a URL)
    Str model;
    Str label;     // as shown: ENDPOINT/MODEL
    Str err;       // an endpoint that failed: a row of its own, disabled
    b32 dflt;      // the defaults, which go first
};

// A row as the pickers draw it.
struct PickRow {
    i32 pick;    // its index in picks, else -1: a heading
    Str text;    // as shown
    b32 recent;  // under Recent: a pick that shows again below
};

enum : i32 {
    RECENT_SHOWN = 6,  // a host's
    RECENT_HOSTS = 8,
    RECENT_MAX   = RECENT_SHOWN*RECENT_HOSTS,
    RECENT_BYTES = 512,  // the longest host or label kept
};

struct RecentModel {
    Str host;   // "" for this computer's hosts, else a remote's name
    Str label;  // its row's, ENDPOINT/MODEL
};

struct RecentModels {
    RecentModel at[RECENT_MAX+1];  // newest first; one more while put
    i32         n;
    Str         readhost;  // the section's last Host line, while read
};

// Whether a host or label fits on a line of the layout file.
static b32 recentok(Str s)
{
    if (s.len > RECENT_BYTES) {
        return 0;
    }
    for (iz i = 0; i < s.len; i++) {
        if (s[i]=='\n' || s[i]=='\r' || !s[i]) {
            return 0;
        }
    }
    return 1;
}

// Drops what is past the caps, the rest kept in order: a host's past
// its RECENT_SHOWN newest, and hosts past the first RECENT_HOSTS.
static void recenttrim(RecentModels *r)
{
    Str hosts[RECENT_HOSTS];
    i32 counts[RECENT_HOSTS] = {};
    i32 nhosts = 0;
    i32 n      = 0;
    for (i32 i = 0; i < r->n; i++) {
        RecentModel e = r->at[i];
        i32         h = 0;
        while (h<nhosts && hosts[h]!=e.host) {
            h++;
        }
        if (h==nhosts && nhosts==RECENT_HOSTS) {
            continue;
        } else if (h == nhosts) {
            hosts[nhosts++] = e.host;
        }
        if (counts[h] < RECENT_SHOWN) {
            counts[h]++;
            r->at[n++] = e;
        }
    }
    r->n = n;
}

// Where (host, label) is, else -1.
static i32 recentfind(RecentModels *r, Str host, Str label)
{
    for (i32 i = 0; i < r->n; i++) {
        if (r->at[i].host==host && r->at[i].label==label) {
            return i;
        }
    }
    return -1;
}

// Puts (host, label) first, the rest trimmed to the caps. A label new to
// the list is copied into perm; one there already moves, so a model used
// again copies nothing. Returns whether the list changed: not for an
// empty label or one already first.
static b32 recentput(RecentModels *r, Arena *perm, Str host, Str label)
{
    if (!label.len || !recentok(host) || !recentok(label)) {
        return 0;
    }
    i32 at = recentfind(r, host, label);
    if (at == 0) {
        return 0;
    }
    RecentModel e = {};
    if (at > 0) {
        e = r->at[at];
    } else {
        e.host  = clone(perm, host);
        e.label = clone(perm, label);
        at      = r->n++;  // trimmed below to RECENT_MAX at most
    }
    for (i32 i = at; i > 0; i--) {
        r->at[i] = r->at[i-1];
    }
    r->at[0] = e;
    recenttrim(r);
    return 1;
}

// One line of the layout file's section, cut at its first '=': Host
// begins a host's lines, and Recent adds its next newest model, under
// the caps. Others, and a model or host that could not be written, are
// passed over.
static void recentline(RecentModels *r, Arena *perm, Str key, Str val)
{
    if (key == "Host") {
        r->readhost = recentok(val) ? clone(perm, val) : Str{};
    } else if (key=="Recent" && val.len && recentok(val) &&
               recentfind(r, r->readhost, val)<0) {
        RecentModel e = {};
        e.host  = r->readhost;
        e.label = clone(perm, val);
        r->at[r->n++] = e;
        recenttrim(r);
    }
}

// The section's text, a blank line ending it, or empty with no model to
// keep: each host's models newest first, the hosts in the order they
// were last used.
static Str recentsection(Arena *a, RecentModels *r)
{
    if (!r->n) {
        return {};
    }
    Buf b(a, 256);
    print(&b, "[Prospero][Models]\n");
    for (i32 i = 0; i < r->n; i++) {
        Str  host = r->at[i].host;
        b32  done = 0;
        for (i32 k = 0; !done && k < i; k++) {
            done = r->at[k].host == host;
        }
        if (done) {
            continue;  // written with its first
        }
        if (i || host.len) {
            print(&b, "Host=");
            print(&b, host);
            putbyte(&b, '\n');
        }
        for (i32 k = i; k < r->n; k++) {
            if (r->at[k].host == host) {
                print(&b, "Recent=");
                print(&b, r->at[k].label);
                putbyte(&b, '\n');
            }
        }
    }
    putbyte(&b, '\n');
    return finish(&b);
}

// The label of the row a model goes by among picks: ENDPOINT/MODEL where
// its endpoint is named; else MODEL at near, the endpoint the engine
// takes a model named alone to (a session's own, a new session's
// default), then MODEL as a row of its own (a [model] section none
// lists). Only a row to pick counts, neither the defaults' nor an
// error's; else empty.
static Str pickedlabel(Arena *a, Slice<ModelPick> picks, Str endpoint, Str model, Str near)
{
    if (!model.len) {
        return {};
    }
    Str want[2] = {};
    if (endpoint.len) {
        want[0] = concat(a, concat(a, endpoint, "/"), model);
    } else {
        want[0] = near.len ? concat(a, concat(a, near, "/"), model) : Str{};
        want[1] = model;
    }
    for (i32 w = 0; w < countof(want); w++) {
        for (iz i = 0; want[w].len && i < picks.len; i++) {
            ModelPick *p = &picks[i];
            if (!p->dflt && !p->err.len && p->label==want[w]) {
                return p->label;
            }
        }
    }
    return {};
}

static b32 pickmatch(ModelPick *p, Str filter)
{
    return !filter.len || contains(p->label, filter);
}

// The rows to draw for picks, as above: those whose label has filter in
// it, Recent being host's models in r (none without r).
static Slice<PickRow> pickrowsof(Arena *a, Slice<ModelPick> picks, RecentModels *r,
                                 Str host, Str filter)
{
    Slice<PickRow> rows = {};
    iz             from = picks.len && picks[0].dflt ? 1 : 0;
    if (from && pickmatch(&picks[0], filter)) {
        rows = push(a, rows, PickRow{0, concat(a, picks[0].label, "  (default)"), 0});
    }

    // Recent: each of the host's that a row to pick has, newest first
    b32 head = 0;
    for (i32 k = 0; r && !filter.len && k < r->n; k++) {
        for (iz i = from; r->at[k].host==host && i < picks.len; i++) {
            ModelPick *p = &picks[i];
            if (!p->err.len && p->label==r->at[k].label) {
                if (!head) {
                    rows = push(a, rows, PickRow{-1, Str("Recent"), 0});
                    head = 1;
                }
                rows = push(a, rows, PickRow{(i32)i, p->label, 1});
                break;
            }
        }
    }

    // Each endpoint's, in the order of its first row
    Slice<Str> eps = {};
    for (iz i = from; i < picks.len; i++) {
        b32 seen = 0;
        for (iz k = 0; !seen && k < eps.len; k++) {
            seen = eps[k] == picks[i].endpoint;
        }
        if (!seen) {
            eps = push(a, eps, picks[i].endpoint);
        }
    }
    for (iz k = 0; k < eps.len; k++) {
        head = 0;
        for (iz i = from; i < picks.len; i++) {
            ModelPick *p = &picks[i];
            if (p->endpoint!=eps[k] || !pickmatch(p, filter)) {
                continue;
            }
            if (!head) {
                rows = push(a, rows, PickRow{-1, eps[k].len ? eps[k] : Str("Not listed"), 0});
                head = 1;
            }
            Str text = p->err.len ? p->err : p->model.len ? p->model : p->label;
            rows = push(a, rows, PickRow{(i32)i, text, 0});
        }
    }
    return rows;
}
