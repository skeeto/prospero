// Sessions sidebar tests: the tree's rows from sessions on two hosts,
// grouped across them, archived, in the Trash, subagents under their
// parents, and what folds and what stays open.

// The rows, one a line: indentation, then G group, H host, S sid, A
// for Archived or T for the Trash, with + folded, ! open regardless, @ away, and the count
// of a heading, as sidecount has it.
static Str siderows(Arena *a, SideIn *in, Slice<SideRow> rows)
{
    Buf b(a, 512);
    for (iz i = 0; i < rows.len; i++) {
        SideRow *r = &rows[i];
        for (i32 d = 0; d < r->depth; d++) {
            putbyte(&b, ' ');
        }
        switch (r->kind) {
        case SROW_GROUP:
            print(&b, "G ");
            print(&b, r->group);
            break;
        case SROW_HOST:
            print(&b, "H ");
            print(&b, in->hosts[r->host].key);
            break;
        case SROW_SESSION:
            print(&b, "S ");
            print(&b, in->sess[r->sess].sid);
            break;
        case SROW_ARCHIVED:
            print(&b, "A");
            break;
        case SROW_TRASH:
            print(&b, "T");
            break;
        case SROW_DONE:
            print(&b, "D");
            break;
        case SROW_FOLDER:
            print(&b, "F ");
            print(&b, r->folder.len ? r->label : Str("-"));
            break;
        }
        if (r->kind != SROW_SESSION) {
            putbyte(&b, ' ');
            if (r->kind == SROW_DONE) {
                print(&b, (i64)r->count);
            } else {
                sidecount(&b, r);
            }
        }
        print(&b, r->folded ? Str("+") : Str(""));
        print(&b, r->forced ? Str("!") : Str(""));
        print(&b, r->away ? Str("@") : Str(""));
        putbyte(&b, '\n');
    }
    return finish(&b);
}

static SideSess sidesess(i32 host, Str sid, Str parent, Str group, b32 archived)
{
    SideSess s = {};
    s.host     = host;
    s.sid      = sid;
    s.parent   = parent;
    s.group    = group;
    s.archived = archived;
    return s;
}

static void test_sidebar(Test *t)
{
    Arena a = t->perm;

    // One host: no headings, the newest first, subagents oldest first
    SideIn in = {};
    in.hosts = push(&a, in.hosts, SideHost{"this", 1, 0});
    in.sess  = push(&a, in.sess, sidesess(0, "s3", {}, {}, 0));
    in.sess  = push(&a, in.sess, sidesess(0, "s2b", "s2", {}, 0));
    in.sess  = push(&a, in.sess, sidesess(0, "s2a", "s2", {}, 0));
    in.sess  = push(&a, in.sess, sidesess(0, "s2", {}, {}, 0));
    in.sess  = push(&a, in.sess, sidesess(0, "s1", {}, {}, 0));
    expect(t, "sidebar.flat", siderows(&a, &in, sidetree(&a, &in)),
           "S s3\nS s2\n S s2a\n S s2b\nS s1\n");

    // While a session is dragged, Archived is there to drop it on
    in.archive = 1;
    Slice<SideRow> drag = sidetree(&a, &in);
    expect(t, "sidebar.dragarchive", siderows(&a, &in, drag),
           "S s3\nS s2\n S s2a\n S s2b\nS s1\nA 0+\n");
    expect(t, "sidebar.dragarchived", istr(&a, drag[5].archived*10 + drag[0].archived), "10");
    in.archive = 0;

    // A session with subagents folds, by its key
    *upsert(&in.folds, "s:this:s2", &a) = 1;
    Slice<SideRow> rows = sidetree(&a, &in);
    expect(t, "sidebar.foldsess", siderows(&a, &in, rows), "S s3\nS s2+\nS s1\n");
    expect(t, "sidebar.foldkey", rows[1].key, "s:this:s2");
    expect(t, "sidebar.kids", istr(&a, rows[1].kids*10 + rows[0].kids), "10");

    // A subagent at work keeps it open; one asking too
    in.sess[1].active = 1;
    expect(t, "sidebar.activeopen", siderows(&a, &in, sidetree(&a, &in)),
           "S s3\nS s2!\n S s2a\n S s2b\nS s1\n");
    in.sess[1].active = 0;
    in.sess[2].asks   = 1;
    expect(t, "sidebar.askopen", siderows(&a, &in, sidetree(&a, &in)),
           "S s3\nS s2!\n S s2a\n S s2b\nS s1\n");
    in.sess[2].asks = 0;
    // The session itself at work does not
    in.sess[3].active = 1;
    expect(t, "sidebar.selfactive", siderows(&a, &in, sidetree(&a, &in)),
           "S s3\nS s2+\nS s1\n");
    in.sess[3].active = 0;

    // Three or more finished subagents fold into a row of their own,
    // folded unless opened, after those at work, asking or in view; a
    // finished one's own subagents go with it
    {
        SideIn d = {};
        d.hosts = push(&a, d.hosts, SideHost{"this", 1, 0});
        d.sess  = push(&a, d.sess, sidesess(0, "k5", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "k4", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "k3x", "k3", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "k3", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "k2", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "k1", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "p", {}, {}, 0));
        d.sess[1].active = 1;  // k4
        d.sess[4].active = 1;  // k2
        d.sess[5].asks   = 1;  // k1
        expect(t, "sidebar.donefew", siderows(&a, &d, sidetree(&a, &d)),
               "S p!\n S k1\n S k2\n S k3\n  S k3x\n S k4\n S k5\n");
        d.sess[1].active = 0;
        d.sess[4].active = 0;
        Slice<SideRow> rows = sidetree(&a, &d);
        expect(t, "sidebar.done", siderows(&a, &d, rows), "S p!\n S k1\n D 5+\n");
        expect(t, "sidebar.donekey", rows[2].key, "d:this:p");
        d.sess[4].shown = 1;  // k2, in view, stays out
        expect(t, "sidebar.doneshown", siderows(&a, &d, sidetree(&a, &d)),
               "S p!\n S k1\n S k2\n D 4+\n");
        d.sess[4].shown = 0;
        d.sess[2].active = 1;  // k3x keeps k3 out
        expect(t, "sidebar.donedeep", siderows(&a, &d, sidetree(&a, &d)),
               "S p!\n S k1\n S k3!\n  S k3x\n D 3+\n");
        d.sess[2].active = 0;
        d.sess[5].asks   = 0;
        *upsert(&d.folds, "d:this:p", &a) = 0;
        expect(t, "sidebar.doneopen", siderows(&a, &d, sidetree(&a, &d)),
               "S p\n D 6\n  S k1\n  S k2\n  S k3\n   S k3x\n  S k4\n  S k5\n");

        // Between turns with background jobs is not finished (#99), but
        // does not hold the session open as work or a question does
        d.sess[1].jobs = 1;  // k4
        expect(t, "sidebar.donejobs", siderows(&a, &d, sidetree(&a, &d)),
               "S p\n S k4\n D 5\n  S k1\n  S k2\n  S k3\n   S k3x\n  S k5\n");
        *upsert(&d.folds, "s:this:p", &a) = 1;
        expect(t, "sidebar.donejobsfold", siderows(&a, &d, sidetree(&a, &d)), "S p+\n");
        *upsert(&d.folds, "s:this:p", &a) = 0;

        // With byat, the finished by their subtrees' latest time, most
        // recent first (#99); those kept still as they came
        d.byat = 1;
        i64 at[] = {30, 70, 60, 20, 50, 10, 0};  // k5 k4 k3x k3 k2 k1 p
        for (iz i = 0; i < countof(at); i++) {
            d.sess[i].at = at[i];
        }
        expect(t, "sidebar.doneat", siderows(&a, &d, sidetree(&a, &d)),
               "S p\n S k4\n D 5\n  S k3\n   S k3x\n  S k2\n  S k5\n  S k1\n");
        d.sess[0].shown = 1;  // k5 kept: kept ones still oldest first
        expect(t, "sidebar.doneatkept", siderows(&a, &d, sidetree(&a, &d)),
               "S p\n S k4\n S k5\n D 4\n  S k3\n   S k3x\n  S k2\n  S k1\n");
        d.sess[0].shown = 0;
        d.byat = 0;
        expect(t, "sidebar.doneatoff", siderows(&a, &d, sidetree(&a, &d)),
               "S p\n S k4\n D 5\n  S k1\n  S k2\n  S k3\n   S k3x\n  S k5\n");
    }

    // Finished subagents on another host than their root's, another
    // clock, come after the rest with byat, as they came
    {
        SideIn d = {};
        d.hosts = push(&a, d.hosts, SideHost{"this", 1, 0});
        d.hosts = push(&a, d.hosts, SideHost{"remote:r", 1, 0});
        d.sess  = push(&a, d.sess, sidesess(0, "k4", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(1, "r2", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "k3", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(1, "r1", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "k2", "p", {}, 0));
        d.sess  = push(&a, d.sess, sidesess(0, "p", {}, {}, 0));
        d.sess[1].phost = 1;
        d.sess[3].phost = 1;
        i64 at[] = {10, 90, 30, 80, 20, 0};  // k4 r2 k3 r1 k2 p
        for (iz i = 0; i < countof(at); i++) {
            d.sess[i].at = at[i];
        }
        d.byat = 1;
        *upsert(&d.folds, "d:this:p", &a) = 0;
        expect(t, "sidebar.doneataway", siderows(&a, &d, sidetree(&a, &d)),
               "S p\n D 5\n  S k3\n  S k2\n  S k4\n  S r1@\n  S r2@\n");
    }

    // Two hosts: headings, every host listed always even if empty, a
    // group merged across hosts, its subagents following their root,
    // and a placeholder group in the GUI's order before it
    SideIn two = {};
    two.heads  = 1;
    two.hosts  = push(&a, two.hosts, SideHost{"this", 1, 0});
    two.hosts  = push(&a, two.hosts, SideHost{"remote:vm", 1, 0});
    two.hosts  = push(&a, two.hosts, SideHost{"remote:pi", 1, 0});
    two.hosts  = push(&a, two.hosts, SideHost{"remote:off", 0, 0});
    two.groups = push(&a, two.groups, Str("empty"));
    two.sess   = push(&a, two.sess, sidesess(0, "a3", {}, "work", 0));
    two.sess   = push(&a, two.sess, sidesess(0, "a2", {}, {}, 0));
    two.sess   = push(&a, two.sess, sidesess(0, "a1k", "a1", "other", 0));
    two.sess   = push(&a, two.sess, sidesess(0, "a1", {}, "work", 0));
    two.sess   = push(&a, two.sess, sidesess(1, "b2", {}, "work", 0));
    two.sess   = push(&a, two.sess, sidesess(1, "b1", {}, {}, 1));
    two.sess   = push(&a, two.sess, sidesess(1, "b1k", "b1", {}, 0));
    two.sess   = push(&a, two.sess, sidesess(0, "a0", {}, "work", 1));
    expect(t, "sidebar.hosts", siderows(&a, &two, sidetree(&a, &two)),
           "G empty 0\n"
           "G work 3 (4)\n"
           " H this 2 (3)\n"
           "  S a3\n"
           "  S a1\n"
           "   S a1k\n"
           " H remote:vm 1\n"
           "  S b2\n"
           "H this 1\n"
           " S a2\n"
           "H remote:vm 0\n"
           "H remote:pi 0\n"
           "A 2 (3)+\n");

    // The Archived heading opened, by host; a group and a host folded
    *upsert(&two.folds, "a", &a)              = 0;
    *upsert(&two.folds, "g:work", &a)         = 1;
    *upsert(&two.folds, "h:remote:vm", &a)    = 1;
    expect(t, "sidebar.archived", siderows(&a, &two, sidetree(&a, &two)),
           "G empty 0\n"
           "G work 3 (4)+\n"
           "H this 1\n"
           " S a2\n"
           "H remote:vm 0+\n"
           "H remote:pi 0\n"
           "A 2 (3)\n"
           " H this 1\n"
           "  S a0\n"
           " H remote:vm 1 (2)\n"
           "  S b1\n"
           "   S b1k\n");

    // An ask inside opens the group, and the host heading under it, but
    // not the heading of a host it is not on
    two.sess[2].asks = 1;  // a1k
    *upsert(&two.folds, "g:work|h:this", &a)      = 1;
    *upsert(&two.folds, "g:work|h:remote:vm", &a) = 1;
    expect(t, "sidebar.askgroup", siderows(&a, &two, sidetree(&a, &two)),
           "G empty 0\n"
           "G work 3 (4)!\n"
           " H this 2 (3)!\n"
           "  S a3\n"
           "  S a1!\n"
           "   S a1k\n"
           " H remote:vm 1+\n"
           "H this 1\n"
           " S a2\n"
           "H remote:vm 0+\n"
           "H remote:pi 0\n"
           "A 2 (3)\n"
           " H this 1\n"
           "  S a0\n"
           " H remote:vm 1 (2)\n"
           "  S b1\n"
           "   S b1k\n");
    two.sess[2].asks = 0;

    // In the Trash: out of its group and out of Archived, its subagent
    // following, under a heading folded by default, then opened
    two.sess[3].trashed = 1;  // a1, in work, with a1k
    two.sess[7].trashed = 1;  // a0, archived
    *upsert(&two.folds, "g:work", &a)             = 0;
    *upsert(&two.folds, "g:work|h:this", &a)      = 0;
    *upsert(&two.folds, "g:work|h:remote:vm", &a) = 0;
    *upsert(&two.folds, "a", &a)                  = 1;
    expect(t, "sidebar.trash", siderows(&a, &two, sidetree(&a, &two)),
           "G empty 0\n"
           "G work 2\n"
           " H this 1\n"
           "  S a3\n"
           " H remote:vm 1\n"
           "  S b2\n"
           "H this 1\n"
           " S a2\n"
           "H remote:vm 0+\n"
           "H remote:pi 0\n"
           "A 1 (2)+\n"
           "T 2 (3)+\n");
    *upsert(&two.folds, "t", &a) = 0;
    Slice<SideRow> trows = sidetree(&a, &two);
    expect(t, "sidebar.trashopen", siderows(&a, &two, trows),
           "G empty 0\n"
           "G work 2\n"
           " H this 1\n"
           "  S a3\n"
           " H remote:vm 1\n"
           "  S b2\n"
           "H this 1\n"
           " S a2\n"
           "H remote:vm 0+\n"
           "H remote:pi 0\n"
           "A 1 (2)+\n"
           "T 2 (3)\n"
           " H this 2 (3)\n"
           "  S a1\n"
           "   S a1k\n"
           "  S a0\n");
    expect(t, "sidebar.trashrows", istr(&a, trows[14].trashed*100 + trows[13].trashed*10 +
                                            trows[3].trashed), "110");
    expect(t, "sidebar.trashkey", trows[12].key, "t|h:this");

    // A group whose sessions are all in the Trash is a group no more,
    // unless the GUI keeps it
    two.sess[0].trashed = 1;  // a3
    two.sess[4].trashed = 1;  // b2
    expect(t, "sidebar.trashgroup", siderows(&a, &two, sidetree(&a, &two)),
           "G empty 0\n"
           "H this 1\n"
           " S a2\n"
           "H remote:vm 0+\n"
           "H remote:pi 0\n"
           "A 1 (2)+\n"
           "T 4 (5)\n"
           " H this 3 (4)\n"
           "  S a3\n"
           "  S a1\n"
           "   S a1k\n"
           "  S a0\n"
           " H remote:vm 1\n"
           "  S b2\n");
    for (iz i = 0; i < two.sess.len; i++) {
        two.sess[i].trashed = 0;
    }

    // Subagents on another host than their parent's (phost), under it in
    // its group and heading, marked away; one whose parent is not here
    // a root on its own host; and the same sid on each host kept apart
    SideIn far = {};
    far.heads = 1;
    far.hosts = push(&a, far.hosts, SideHost{"this", 1, 0});
    far.hosts = push(&a, far.hosts, SideHost{"remote:r", 1, 0});
    far.sess  = push(&a, far.sess, sidesess(0, "p", {}, "work", 0));
    far.sess  = push(&a, far.sess, sidesess(1, "k2", "p", {}, 0));
    far.sess  = push(&a, far.sess, sidesess(1, "k1", "p", {}, 0));
    far.sess  = push(&a, far.sess, sidesess(1, "o", {}, {}, 0));
    far.sess  = push(&a, far.sess, sidesess(1, "p", {}, {}, 0));
    far.sess  = push(&a, far.sess, sidesess(1, "q", "p", {}, 0));
    far.sess[1].phost = 1;
    far.sess[2].phost = 1;
    Slice<SideRow> frows = sidetree(&a, &far);
    expect(t, "sidebar.away", siderows(&a, &far, frows),
           "G work 1 (3)\n"
           " H this 1 (3)\n"
           "  S p\n"
           "   S k1@\n"
           "   S k2@\n"
           "H this 0\n"
           "H remote:r 2 (3)\n"
           " S o\n"
           " S p\n"
           "  S q\n");
    expect(t, "sidebar.awayhost", istr(&a, frows[3].host), "1");

    // Folded under its parent, unless one asks
    *upsert(&far.folds, "s:this:p", &a) = 1;
    expect(t, "sidebar.awayfold", siderows(&a, &far, sidetree(&a, &far)),
           "G work 1 (3)\n"
           " H this 1 (3)\n"
           "  S p+\n"
           "H this 0\n"
           "H remote:r 2 (3)\n"
           " S o\n"
           " S p\n"
           "  S q\n");
    far.sess[1].asks = 1;
    expect(t, "sidebar.awayask", siderows(&a, &far, sidetree(&a, &far)),
           "G work 1 (3)!\n"
           " H this 1 (3)!\n"
           "  S p!\n"
           "   S k1@\n"
           "   S k2@\n"
           "H this 0\n"
           "H remote:r 2 (3)\n"
           " S o\n"
           " S p\n"
           "  S q\n");

    // Parents in a cycle still show, each once, after the roots (one
    // its own parent is one)
    SideIn cyc = {};
    cyc.hosts = push(&a, cyc.hosts, SideHost{"this", 1, 0});
    cyc.sess  = push(&a, cyc.sess, sidesess(0, "x", "y", {}, 0));
    cyc.sess  = push(&a, cyc.sess, sidesess(0, "y", "x", {}, 0));
    cyc.sess  = push(&a, cyc.sess, sidesess(0, "z", "z", {}, 0));
    expect(t, "sidebar.cycle", siderows(&a, &cyc, sidetree(&a, &cyc)),
           "S z\nS x\n S y\n");

    // Nothing at all, one host: no rows; two hosts: their headings
    SideIn none = {};
    none.hosts = push(&a, none.hosts, SideHost{"this", 1, 0});
    expect(t, "sidebar.none", siderows(&a, &none, sidetree(&a, &none)), "");
    none.heads = 1;
    none.hosts = push(&a, none.hosts, SideHost{"remote:vm", 1, 0});
    expect(t, "sidebar.emptyhosts", siderows(&a, &none, sidetree(&a, &none)),
           "H this 0\nH remote:vm 0\n");

    // Hosts under another's heading, the containers under their runtime:
    // after its sessions, a level in, counted in it, and folded with it
    SideIn ctr = {};
    ctr.heads = 1;
    ctr.hosts = push(&a, ctr.hosts, SideHost{"this", 1, 0});
    ctr.hosts = push(&a, ctr.hosts, SideHost{"ctr", 1, 0});
    ctr.hosts = push(&a, ctr.hosts, SideHost{"remote:ctr:a", 1, 2});
    ctr.hosts = push(&a, ctr.hosts, SideHost{"remote:ctr:b", 1, 2});
    ctr.sess  = push(&a, ctr.sess, sidesess(0, "s1", {}, {}, 0));
    ctr.sess  = push(&a, ctr.sess, sidesess(2, "c1", {}, {}, 0));
    expect(t, "sidebar.under", siderows(&a, &ctr, sidetree(&a, &ctr)),
           "H this 1\n S s1\nH ctr 1\n H remote:ctr:a 1\n  S c1\n H remote:ctr:b 0\n");
    *upsert(&ctr.folds, "h:ctr", &a) = 1;
    expect(t, "sidebar.underfolded", siderows(&a, &ctr, sidetree(&a, &ctr)),
           "H this 1\n S s1\nH ctr 1+\n");

    // By activity (byat): roots by the latest time in their subtrees,
    // subagents still oldest first under them; ties as given
    {
        SideIn r = {};
        r.hosts = push(&a, r.hosts, SideHost{"this", 1, 0});
        r.sess  = push(&a, r.sess, sidesess(0, "s3", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "s2b", "s2", {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "s2a", "s2", {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "s2", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "s1", {}, {}, 0));
        r.byat  = 1;
        expect(t, "sidebar.attie", siderows(&a, &r, sidetree(&a, &r)),
               "S s3\nS s2\n S s2a\n S s2b\nS s1\n");
        i64 at[] = {30, 5, 50, 10, 40};
        for (iz i = 0; i < countof(at); i++) {
            r.sess[i].at = at[i];
        }
        expect(t, "sidebar.at", siderows(&a, &r, sidetree(&a, &r)),
               "S s2\n S s2a\n S s2b\nS s1\nS s3\n");
        r.byat = 0;
        expect(t, "sidebar.atoff", siderows(&a, &r, sidetree(&a, &r)),
               "S s3\nS s2\n S s2a\n S s2b\nS s1\n");
    }

    // A subagent on another host, under a parent here, is on another
    // clock: its time is not its parent's
    {
        SideIn r = {};
        r.hosts = push(&a, r.hosts, SideHost{"this", 1, 0});
        r.hosts = push(&a, r.hosts, SideHost{"remote:vm", 1, 0});
        r.sess  = push(&a, r.sess, sidesess(0, "q", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "p", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(1, "k", "p", {}, 0));
        r.sess[0].at    = 20;
        r.sess[1].at    = 10;
        r.sess[2].at    = 99;
        r.sess[2].phost = 1;
        r.byat = 1;
        expect(t, "sidebar.atremote", siderows(&a, &r, sidetree(&a, &r)),
               "S q\nS p\n S k@\n");
    }

    // Each section by activity: a group's sessions, the rest, Archived;
    // the groups the roots name keep the order they are named in
    {
        SideIn r = {};
        r.hosts = push(&a, r.hosts, SideHost{"this", 1, 0});
        r.sess  = push(&a, r.sess, sidesess(0, "g2", {}, "B", 0));
        r.sess  = push(&a, r.sess, sidesess(0, "g1", {}, "A", 0));
        r.sess  = push(&a, r.sess, sidesess(0, "b2", {}, "B", 0));
        r.sess  = push(&a, r.sess, sidesess(0, "n2", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "n1", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "x2", {}, {}, 1));
        r.sess  = push(&a, r.sess, sidesess(0, "x1", {}, {}, 1));
        i64 at[] = {1, 9, 2, 3, 4, 5, 6};
        for (iz i = 0; i < countof(at); i++) {
            r.sess[i].at = at[i];
        }
        *upsert(&r.folds, "a", &a) = 0;
        r.byat = 1;
        expect(t, "sidebar.atsections", siderows(&a, &r, sidetree(&a, &r)),
               "G B 2\n S b2\n S g2\nG A 1\n S g1\nS n1\nS n2\nA 2\n S x1\n S x2\n");
    }

    // By folder: no groups, a heading for each folder in the order of
    // its newest root, sessions of no folder under their own; subagents
    // under their parents whatever their folder; Archived as before
    {
        SideIn r = {};
        r.hosts = push(&a, r.hosts, SideHost{"this", 1, 0});
        r.sess  = push(&a, r.sess, sidesess(0, "p3", {}, "G", 0));
        r.sess  = push(&a, r.sess, sidesess(0, "k", "p3", {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "q2", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "n", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "p1", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "x", {}, {}, 1));
        r.sess[0].folder = "/src/p";
        r.sess[1].folder = "/elsewhere";
        r.sess[2].folder = "/src/q";
        r.sess[4].folder = "/src/p";
        r.sess[5].folder = "/src/z";
        r.byfolder = 1;
        expect(t, "sidebar.folders", siderows(&a, &r, sidetree(&a, &r)),
               "F p 2 (3)\n S p3\n  S k\n S p1\nF q 1\n S q2\nF - 1\n S n\nA 1+\n");

        // With byat, a folder ranks by its newest root
        i64 at[] = {1, 2, 3, 9, 4, 0};
        for (iz i = 0; i < countof(at); i++) {
            r.sess[i].at = at[i];
        }
        r.byat = 1;
        expect(t, "sidebar.foldersat", siderows(&a, &r, sidetree(&a, &r)),
               "F - 1\n S n\nF p 2 (3)\n S p1\n S p3\n  S k\nF q 1\n S q2\nA 1+\n");

        // Folded, and open while something under it asks
        *upsert(&r.folds, "f:this:/src/p", &a) = 1;
        expect(t, "sidebar.foldersfold", siderows(&a, &r, sidetree(&a, &r)),
               "F - 1\n S n\nF p 2 (3)+\nF q 1\n S q2\nA 1+\n");
        r.sess[1].asks = 1;
        expect(t, "sidebar.foldersasks", siderows(&a, &r, sidetree(&a, &r)),
               "F - 1\n S n\nF p 2 (3)!\n S p1\n S p3!\n  S k\nF q 1\n S q2\nA 1+\n");
    }

    // Held (#95): a folder whose newest session goes to the Trash keeps
    // its place while the GUI holds the rows; a new folder takes its own
    {
        SideIn r = {};
        r.hosts = push(&a, r.hosts, SideHost{"this", 1, 0});
        r.sess  = push(&a, r.sess, sidesess(0, "a", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "a2", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "b", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "c", {}, {}, 0));
        Str folder[] = {"/a", "/a", "/b", "/c"};
        i64 at[]     = {9, 1, 5, 3};
        for (iz i = 0; i < countof(at); i++) {
            r.sess[i].folder = folder[i];
            r.sess[i].at     = at[i];
        }
        r.byfolder = 1;
        r.byat     = 1;
        expect(t, "sidebar.heldbefore", siderows(&a, &r, sidetree(&a, &r)),
               "F a 2\n S a\n S a2\nF b 1\n S b\nF c 1\n S c\n");
        u64 held[] = {hash("f:this:/a"), hash("f:this:/b"), hash("f:this:/c")};
        r.sess[0].trashed = 1;
        expect(t, "sidebar.heldfree", siderows(&a, &r, sidetree(&a, &r)),
               "F b 1\n S b\nF c 1\n S c\nF a 1\n S a2\nT 1+\n");
        r.held = {held, countof(held)};
        expect(t, "sidebar.held", siderows(&a, &r, sidetree(&a, &r)),
               "F a 1\n S a2\nF b 1\n S b\nF c 1\n S c\nT 1+\n");
        r.sess = push(&a, r.sess, sidesess(0, "d", {}, {}, 0));
        r.sess[r.sess.len-1].folder = "/d";
        r.sess[r.sess.len-1].at     = 7;
        expect(t, "sidebar.heldnew", siderows(&a, &r, sidetree(&a, &r)),
               "F d 1\n S d\nF a 1\n S a2\nF b 1\n S b\nF c 1\n S c\nT 1+\n");
    }

    // A Shift-click's picks (#95): the rows between, those that may be
    // picked, in the clicked one's place (the Trash or not)
    {
        SideIn r = {};
        r.hosts = push(&a, r.hosts, SideHost{"this", 1, 0});
        r.sess  = push(&a, r.sess, sidesess(0, "a", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "k", "a", {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "b", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "c", {}, {}, 1));
        r.sess  = push(&a, r.sess, sidesess(0, "t", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(0, "u", {}, {}, 0));
        r.sess[4].trashed = 1;
        r.sess[5].trashed = 1;
        for (iz i = 0; i < r.sess.len; i++) {
            r.sess[i].pick = i != 1;  // not the subagent
        }
        *upsert(&r.folds, "a", &a) = 0;  // Archived and the Trash open
        *upsert(&r.folds, "t", &a) = 0;
        Slice<SideRow> rows = sidetree(&a, &r);
        expect(t, "sidebar.pickrows", siderows(&a, &r, rows),
               "S a\n S k\nS b\nA 1\n S c\nT 2\n S t\n S u\n");
        struct { Str name; i32 from, to; Str want; } cases[] = {
            {"sidebar.pickdown",  0,  3, "0 2 3 "},  // past the subagent, into Archived
            {"sidebar.pickup",    3,  0, "0 2 3 "},  // in the rows' order either way
            {"sidebar.pickother", 0,  4, "4 "},      // the anchor not in the Trash
            {"sidebar.picktrash", 4,  5, "4 5 "},
            {"sidebar.picknone", -1,  2, "2 "},      // no anchor
            {"sidebar.pickself",  2,  2, "2 "},
        };
        for (iz c = 0; c < countof(cases); c++) {
            Slice<i32> p = sidepickrange(&a, &r, rows, cases[c].from, cases[c].to);
            Buf        b(&a, 64);
            for (iz i = 0; i < p.len; i++) {
                print(&b, (i64)p[i]);
                putbyte(&b, ' ');
            }
            expect(t, cases[c].name, finish(&b), cases[c].want);
        }
        // An anchor folded away counts as none
        *upsert(&r.folds, "a", &a) = 1;
        rows = sidetree(&a, &r);
        Slice<i32> p = sidepickrange(&a, &r, rows, 3, 2);
        expect(t, "sidebar.pickfolded", istr(&a, p.len==1 && p[0]==2), "1");
        expect(t, "sidebar.pickhidden", istr(&a, sidepickrange(&a, &r, rows, 0, 3).len), "0");
    }

    // By folder under host headings: each host's own folders
    {
        SideIn r = {};
        r.hosts = push(&a, r.hosts, SideHost{"this", 1, 0});
        r.hosts = push(&a, r.hosts, SideHost{"remote:vm", 1, 0});
        r.sess  = push(&a, r.sess, sidesess(0, "a", {}, {}, 0));
        r.sess  = push(&a, r.sess, sidesess(1, "b", {}, {}, 0));
        r.sess[0].folder = "/w/p";
        r.sess[1].folder = "/w/p";
        r.heads    = 1;
        r.byfolder = 1;
        expect(t, "sidebar.foldershosts", siderows(&a, &r, sidetree(&a, &r)),
               "H this 1\n F p 1\n  S a\nH remote:vm 1\n F p 1\n  S b\n");
    }

    // A folder's label: its last segment, with those before it that
    // tell it apart from the others
    {
        Str        f[] = {"/home/u/src/harness", "/old/harness", "/home/u/src/w64",
                          "C:\\work\\w64", "/x", "/"};
        Slice<Str> fs  = {f, countof(f)};
        expect(t, "sidebar.label0", sidelabel(&a, fs, 0), "src/harness");
        expect(t, "sidebar.label1", sidelabel(&a, fs, 1), "old/harness");
        expect(t, "sidebar.label2", sidelabel(&a, fs, 2), "src/w64");
        expect(t, "sidebar.label3", sidelabel(&a, fs, 3), "work\\w64");
        expect(t, "sidebar.label4", sidelabel(&a, fs, 4), "x");
        expect(t, "sidebar.label5", sidelabel(&a, fs, 5), "/");
        Str        g[] = {"/a/b", "/x/a/b"};
        Slice<Str> gs  = {g, countof(g)};
        expect(t, "sidebar.label6", sidelabel(&a, gs, 0), "/a/b");
        expect(t, "sidebar.label7", sidelabel(&a, gs, 1), "x/a/b");
    }
}

// An export as Markdown: the title and what the session is, messages
// under their authors, reasoning and tool calls only when asked for,
// and a call's output fenced longer than any run of backticks in it.
static void test_viewexport(Test *t)
{
    Arena a = t->perm;
    View *v = testview(&a);
    apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m","endpoint":"e"})");
    apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"title","text":"Fix it"})");
    apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"user","text":"go","via":"prompt"})");
    apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"turn","n":1})");
    apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                R"({"t":"think","text":"why\nso"},{"t":"text","text":"Looking."},)"
                R"({"t":"call","id":"c1","name":"shell","args":"{\"command\":\"ls\"}"}]})");
    apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"tool.start","call":"c1","name":"shell","args":"{}","cwd":"/w"})");
    apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"tool.end","call":"c1","status":"ok","exit":0,"text":"a ```b```\n","ms":5})");
    apply(v, a, R"({"sid":"s","seq":8,"ts":0,"ev":"assistant","turn":1,"attempt":2,"blocks":[{"t":"text","text":"Done."}]})");

    Buf b(&a, 1024);
    viewexport(&b, v, "s", 0, 0, 0);
    expect(t, "export.plain", finish(&b),
           "# Fix it\n\nSession s, m, in `/w`\n"
           "\n## You\n\ngo\n"
           "\n## Agent\n\nLooking.\n"
           "\n## Agent\n\nDone.\n");

    Buf c(&a, 1024);
    viewexport(&c, v, "s", 1, 1, 1);
    expect(t, "export.all", finish(&c),
           "# Fix it\n\nSession s, m, in `/w`\n"
           "\n## You\n\ngo\n"
           "\n## Agent\n\n> **Reasoning**\n>\n> why\n> so\n"
           "\nLooking.\n"
           "\n**Tool: shell** `ls`\n\n````\na ```b```\n````\n"
           "\n## Agent\n\nDone.\n");
}
