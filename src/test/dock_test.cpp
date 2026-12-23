// Dock layout tests: the presets, the layout file's lines both ways,
// what is refused or dropped in reading them, and the names a saved
// layout may have.

static Str dockstr(Arena *a, DockLayout *l)
{
    Buf b(a, 512);
    dockwrite(&b, l);
    return finish(&b);
}

// A layout from its lines, as the layout file gives them, then checked.
static DockLayout dockread(Str text, b32 *ok)
{
    DockLayout l = {};
    for (Str rest = text; rest.len;) {
        Cut line = cut(rest, '\n');
        Cut kv   = cut(line.head, '=');
        rest = line.tail;
        if (kv.ok) {
            dockline(&l, kv.head, kv.tail);
        }
    }
    *ok = dockdone(&l);
    return l;
}

// Read, then written again: "!" if refused.
static Str dockagain(Arena *a, Str text)
{
    b32        ok = 0;
    DockLayout l  = dockread(text, &ok);
    return ok ? dockstr(a, &l) : Str("!");
}

static void test_dock(Test *t)
{
    Arena a = t->perm;

    // Standard is the layout the window always had, and the terminal
    // as a tab beside Plan
    DockLayout std = dockpreset(PRESET_STANDARD);
    expect(t, "dock.standard", dockstr(&a, &std),
           "Shown=Sessions,Transcript,Prompt,Todo,Plan,Jobs,Log,Terminal\n"
           "Split=X,0.75\n"
           "Split=X,0.44\n"
           "Split=Y,0.75\n"
           "Tabs=Sessions\n"
           "Tabs=Todo\n"
           "Split=Y,0.72\n"
           "Center=*Transcript,Settings\n"
           "Tabs=Prompt\n"
           "Split=Y,0.5\n"
           "Tabs=*Jobs,Log,Plugins,Debug,Help,Hosts\n"
           "Tabs=*Plan,Terminal,Changes,Files,Permissions\n");

    // Compact keeps the left column's width, with no right column, and
    // the terminal a tab behind the prompt, its tab bar shown
    DockLayout compact = dockpreset(PRESET_COMPACT);
    expect(t, "dock.compact", dockstr(&a, &compact),
           "Shown=Sessions,Transcript,Prompt,Todo,Plan,Jobs,Terminal\n"
           "Split=X,0.33\n"
           "Split=Y,0.75\n"
           "Tabs=Sessions\n"
           "Tabs=*Todo,Jobs,Log,Plugins,Debug\n"
           "Split=Y,0.72\n"
           "Center=*Transcript,Plan,Changes,Files,Permissions,Help,Settings,Hosts\n"
           "Tabs=*Prompt,Terminal\n");

    // Focus shows four panes, and is home to the rest above the prompt
    DockLayout focus = dockpreset(PRESET_FOCUS);
    expect(t, "dock.focus", dockstr(&a, &focus),
           "Shown=Transcript,Prompt,Todo,Plan\n"
           "Split=Y,0.72\n"
           "Center=*Transcript,Todo,Plan,Changes,Files,Permissions,Sessions,Jobs,Log,Plugins,Debug,Help,Settings,Hosts\n"
           "Tabs=Prompt\n"
           "TabBar=Hidden\n");

    // Every preset is whole, places every pane but the metrics and the
    // terminal once (Focus leaves it out), and reads back as written;
    // only Focus hides Help and the rest; none keeps the terminal as it
    // is
    u32 all = (1u<<PANE_COUNT) - 1;
    for (i32 i = 0; i < PRESET_COUNT; i++) {
        DockLayout l    = dockpreset(i);
        Str        text = dockstr(&a, &l);
        Str        name = concat(&a, "dock.preset.", presetnames[i]);
        i32        tabs = 0;
        for (i32 p = 0; p < l.nparts; p++) {
            tabs += l.parts[p].ntabs;
        }
        expect(t, concat(&a, name, ".bad"), istr(&a, l.bad), "0");
        b32 focus = i == PRESET_FOCUS;
        u32 out   = 1u<<PANE_METRICS | (focus ? 1u<<PANE_TERMINAL : 0);
        expect(t, concat(&a, name, ".placed"), istr(&a, dockplaced(&l)), istr(&a, all & ~out));
        expect(t, concat(&a, name, ".once"), istr(&a, tabs),
               istr(&a, focus ? PANE_COUNT-2 : PANE_COUNT-1));
        expect(t, concat(&a, name, ".again"), dockagain(&a, text), text);
        expect(t, concat(&a, name, ".keep"), istr(&a, l.keep==0),
               i==PRESET_FOCUS ? Str("1") : Str("0"));
        expect(t, concat(&a, name, ".keepterm"), istr(&a, l.keep>>PANE_TERMINAL & 1), "0");
        expect(t, concat(&a, name, ".keepfiles"), istr(&a, l.keep>>PANE_FILES & 1),
               focus ? Str("0") : Str("1"));
        expect(t, concat(&a, name, ".hidefiles"), istr(&a, l.shown>>PANE_FILES & 1), "0");
        expect(t, concat(&a, name, ".hidesettings"),
               istr(&a, (l.shown|l.keep)>>PANE_SETTINGS & 1), "0");
        b32 done = dockdone(&l);
        expect(t, concat(&a, name, ".done"), istr(&a, done), "1");
        expect(t, concat(&a, name, ".pruned"), dockstr(&a, &l), text);
    }

    // The terminal's home: under the transcript and prompt, once, in a
    // layout that has none (Standard's before it had one)
    DockLayout withterm = {};
    {
        b32 ok = 0;
        withterm = dockread("Shown=Sessions,Transcript,Prompt,Todo,Plan,Jobs,Log\n"
                            "Split=X,0.75\n"
                            "Split=X,0.44\n"
                            "Split=Y,0.75\n"
                            "Tabs=Sessions\n"
                            "Tabs=Todo\n"
                            "Split=Y,0.72\n"
                            "Center=Transcript\n"
                            "Tabs=Prompt\n"
                            "Split=Y,0.5\n"
                            "Tabs=*Jobs,Log,Help,Settings,Hosts\n"
                            "Tabs=Plan,Changes\n", &ok);
        expect(t, "dock.addterm.read", istr(&a, ok), "1");
    }
    DockLayout standard = dockpreset(PRESET_STANDARD);
    expect(t, "dock.addterm.placed", istr(&a, dockaddterm(&standard)), "0");
    expect(t, "dock.addterm", istr(&a, dockaddterm(&withterm)), "1");
    expect(t, "dock.addterm.again", istr(&a, dockaddterm(&withterm)), "0");
    expect(t, "dock.addterm.standard", dockstr(&a, &withterm),
           "Shown=Sessions,Transcript,Prompt,Todo,Plan,Jobs,Log\n"
           "Split=X,0.75\n"
           "Split=X,0.44\n"
           "Split=Y,0.75\n"
           "Tabs=Sessions\n"
           "Tabs=Todo\n"
           "Split=Y,0.6\n"
           "Split=Y,0.72\n"
           "Center=Transcript\n"
           "Tabs=Prompt\n"
           "Tabs=Terminal\n"
           "Split=Y,0.5\n"
           "Tabs=*Jobs,Log,Help,Settings,Hosts\n"
           "Tabs=Plan,Changes\n");
    withterm = dockpreset(PRESET_FOCUS);
    dockaddterm(&withterm);
    expect(t, "dock.addterm.focus", dockstr(&a, &withterm),
           "Shown=Transcript,Prompt,Todo,Plan\n"
           "Split=Y,0.6\n"
           "Split=Y,0.72\n"
           "Center=*Transcript,Todo,Plan,Changes,Files,Permissions,Sessions,Jobs,Log,Plugins,Debug,Help,Settings,Hosts\n"
           "Tabs=Prompt\n"
           "TabBar=Hidden\n"
           "Tabs=Terminal\n");
    expect(t, "dock.addterm.done", istr(&a, dockdone(&withterm)), "1");
    // With no prompt, under the center; one placed floating is left there
    {
        b32        ok = 0;
        DockLayout l  = dockread("Shown=Terminal\nSplit=X,0.3\nTabs=Todo\n"
                                 "Center=Transcript\nFloat=Terminal,0,0,0.5,0.5\n", &ok);
        expect(t, "dock.addterm.floated", istr(&a, dockaddterm(&l)), "0");
        l.floats = 0;
        dockaddterm(&l);
        expect(t, "dock.addterm.nocenter", dockstr(&a, &l),
               "Shown=Terminal\nSplit=X,0.3\nTabs=Todo\nSplit=Y,0.6\n"
               "Center=Transcript\nTabs=Terminal\n");
    }

    // Files' home, in a layout saved without it: a tab with Plan, else
    // in the center; none if it has one, docked or floating
    {
        b32        ok = 0;
        DockLayout l  = dockread("Shown=Transcript,Plan\nSplit=X,0.7\nCenter=Transcript\n"
                                 "Tabs=*Plan,Changes\n", &ok);
        expect(t, "dock.addfiles.read", istr(&a, ok), "1");
        expect(t, "dock.addfiles", istr(&a, dockaddfiles(&l)), "1");
        expect(t, "dock.addfiles.again", istr(&a, dockaddfiles(&l)), "0");
        expect(t, "dock.addfiles.plan", dockstr(&a, &l),
               "Shown=Transcript,Plan\nSplit=X,0.7\nCenter=Transcript\n"
               "Tabs=*Plan,Changes,Files\n");
        l = dockread("Shown=Transcript\nSplit=Y,0.7\nCenter=Transcript,Todo\nTabs=Prompt\n", &ok);
        expect(t, "dock.addfiles.center", istr(&a, dockaddfiles(&l)), "1");
        expect(t, "dock.addfiles.centered", dockstr(&a, &l),
               "Shown=Transcript\nSplit=Y,0.7\nCenter=Transcript,Todo,Files\nTabs=Prompt\n");
        l = dockread("Shown=Files\nCenter=Transcript\nFloat=Files,0,0,0.5,0.5\n", &ok);
        expect(t, "dock.addfiles.floated", istr(&a, dockaddfiles(&l)), "0");
        DockLayout std2 = dockpreset(PRESET_STANDARD);
        expect(t, "dock.addfiles.placed", istr(&a, dockaddfiles(&std2)), "0");

        // Plugins, newer than layouts saved before it, goes beside Log
        l = dockread("Shown=Log\nSplit=X,0.7\nCenter=Transcript\nTabs=*Jobs,Log\n", &ok);
        expect(t, "dock.addplugins", istr(&a, dockaddplugins(&l)), "1");
        expect(t, "dock.addplugins.beside", dockstr(&a, &l),
               "Shown=Log\nSplit=X,0.7\nCenter=Transcript\nTabs=*Jobs,Log,Plugins\n");
        expect(t, "dock.addplugins.again", istr(&a, dockaddplugins(&l)), "0");
        expect(t, "dock.plugins.hidden", istr(&a, panehidden(PANE_PLUGINS)), "1");

        // Debug, newer still, goes beside Plugins, else beside Log
        expect(t, "dock.adddebug", istr(&a, dockadddebug(&l)), "1");
        expect(t, "dock.adddebug.beside", dockstr(&a, &l),
               "Shown=Log\nSplit=X,0.7\nCenter=Transcript\nTabs=*Jobs,Log,Plugins,Debug\n");
        expect(t, "dock.adddebug.again", istr(&a, dockadddebug(&l)), "0");
        l = dockread("Shown=Log\nSplit=X,0.7\nCenter=Transcript,Plugins\nTabs=*Jobs,Log\n", &ok);
        dockadddebug(&l);
        expect(t, "dock.adddebug.plugins", dockstr(&a, &l),
               "Shown=Log\nSplit=X,0.7\nCenter=Transcript,Plugins,Debug\nTabs=*Jobs,Log\n");
        l = dockread("Shown=Log\nSplit=X,0.7\nCenter=Transcript\nTabs=*Jobs,Log\n", &ok);
        dockadddebug(&l);
        expect(t, "dock.adddebug.log", dockstr(&a, &l),
               "Shown=Log\nSplit=X,0.7\nCenter=Transcript\nTabs=*Jobs,Log,Debug\n");
        expect(t, "dock.debug.hidden", istr(&a, panehidden(PANE_DEBUG)), "1");
    }
    // Files comes after Terminal in the panes' order, and the layout
    // file names them all
    expect(t, "dock.panes", istr(&a, PANE_COUNT), "17");
    expect(t, "dock.filesname", panestr(PANE_FILES), "Files");
    expect(t, "dock.filesafter", istr(&a, PANE_FILES == PANE_TERMINAL+1), "1");

    // A pane floating at its place, which is kept within the dock space
    Str floats = "Shown=Transcript,Metrics,Help\n"
                 "Center=Transcript\n"
                 "Float=Metrics,0.3,0.2,0.4,0.5\n"
                 "Float=Help,0.9,-1,0.5,2\n";
    expect(t, "dock.floats", dockagain(&a, floats),
           "Shown=Transcript,Help,Metrics\n"
           "Center=Transcript\n"
           "Float=Help,0.5,0,0.5,1\n"
           "Float=Metrics,0.3,0.2,0.4,0.5\n");

    // An empty center, shares clamped, and the front marked
    expect(t, "dock.emptycenter", dockagain(&a,
               "Shown=\nSplit=X,1.5\nCenter=\nSplit=Y,-2\nTabs=Todo,*Jobs\nTabs=Log\n"),
           "Shown=\nSplit=X,0.95\nCenter=\nSplit=Y,0.05\nTabs=Todo,*Jobs\nTabs=Log\n");

    // Unknown keys and panes are skipped, a pane placed again too, and
    // a leaf left empty is dropped with its split
    expect(t, "dock.unknown", dockagain(&a,
               "Shown=Transcript,Gizmo\n"
               "Zoom=2\n"
               "Split=X,0.3\n"
               "Tabs=Gizmo,*Widget\n"
               "Split=Y,0.6\n"
               "Center=Transcript,Prompt\n"
               "Tabs=Prompt,Todo\n"
               "Float=Todo,0.1,0.1,0.5,0.5\n"
               "Float=Gizmo,0.1,0.1,0.5,0.5\n"),
           "Shown=Transcript\n"
           "Split=Y,0.6\n"
           "Center=Transcript,Prompt\n"
           "Tabs=Todo\n");
    expect(t, "dock.extrafields", dockagain(&a,
               "Split=Y,0.6,1\nCenter=Transcript\nTabs=Prompt\n"
               "Float=Help,0.1,0.2,0.3,0.4,9\n"),
           "Shown=\nSplit=Y,0.6\nCenter=Transcript\nTabs=Prompt\n"
           "Float=Help,0.1,0.2,0.3,0.4\n");

    // A tab bar hidden is its leaf's, the leaf just before: on a split
    // it is skipped, and a value but Hidden shows it
    expect(t, "dock.tabbar", dockagain(&a,
               "TabBar=Hidden\n"
               "Split=Y,0.6\n"
               "TabBar=Hidden\n"
               "Center=Transcript\n"
               "TabBar=Shown\n"
               "Tabs=Prompt\n"
               "TabBar=Hidden\n"),
           "Shown=\n"
           "Split=Y,0.6\n"
           "Center=Transcript\n"
           "Tabs=Prompt\n"
           "TabBar=Hidden\n");

    // What is refused
    expect(t, "dock.empty", dockagain(&a, ""), "!");
    expect(t, "dock.shownonly", dockagain(&a, "Shown=Transcript\n"), "!");
    expect(t, "dock.nochild", dockagain(&a, "Split=X,0.5\nCenter=Transcript\n"), "!");
    expect(t, "dock.tworoots", dockagain(&a, "Center=Transcript\nTabs=Prompt\n"), "!");
    expect(t, "dock.nocenter", dockagain(&a, "Split=X,0.5\nTabs=Sessions\nTabs=Prompt\n"), "!");
    expect(t, "dock.twocenters", dockagain(&a, "Split=X,0.5\nCenter=Sessions\nCenter=Prompt\n"), "!");
    expect(t, "dock.axis", dockagain(&a, "Split=Z,0.5\nCenter=Sessions\nTabs=Prompt\n"), "!");
    expect(t, "dock.share", dockagain(&a, "Split=X,half\nCenter=Sessions\nTabs=Prompt\n"), "!");
    expect(t, "dock.noshare", dockagain(&a, "Split=X\nCenter=Sessions\nTabs=Prompt\n"), "!");
    expect(t, "dock.float", dockagain(&a, "Center=Sessions\nFloat=Help,0.1,0.2,0.3\n"), "!");

    // Too many parts for a layout
    Buf many(&a, 1024);
    for (i32 i = 0; i < DOCK_PARTS/2; i++) {
        print(&many, "Split=X,0.5\nTabs=\n");
    }
    print(&many, "Center=Transcript\n");
    expect(t, "dock.many", dockagain(&a, finish(&many)), "!");

    // The front of a leaf, of the panes shown
    DockPart *jobs = std.parts + 9;
    u32       log  = 1u << PANE_LOG;
    expect(t, "dock.front", istr(&a, dockfront(jobs, all)), istr(&a, PANE_JOBS));
    expect(t, "dock.fronthidden", istr(&a, dockfront(jobs, all & ~(1u<<PANE_JOBS))),
           istr(&a, PANE_LOG));
    expect(t, "dock.frontlate", istr(&a, dockfront(jobs, log | 1u<<PANE_HOSTS)),
           istr(&a, PANE_LOG));
    expect(t, "dock.frontnone", istr(&a, dockfront(jobs, 1u<<PANE_PLAN)), "-1");
    expect(t, "dock.frontfirst", istr(&a, dockfront(std.parts + 10, all)),
           istr(&a, PANE_PLAN));

    // The subtrees, as the window builds them
    expect(t, "dock.skip", istr(&a, dockskip(&std, 1)), "8");
    expect(t, "dock.skipleaf", istr(&a, dockskip(&std, 4)), "5");
    expect(t, "dock.centered", istr(&a, dockcentered(&std, 1)*10 + dockcentered(&std, 8)),
           "10");

    // Names
    expect(t, "dock.name", docknamewhy("Review 2"), "");
    expect(t, "dock.nameempty", docknamewhy(trim(Str("   "))), "A layout needs a name");
    expect(t, "dock.namepreset", docknamewhy("standard"), "A built-in layout has that name");
    expect(t, "dock.namefocus", docknamewhy("FOCUS"), "A built-in layout has that name");
    expect(t, "dock.namecontrol", docknamewhy("a\tb"), "A name cannot have control characters");
    expect(t, "dock.namehash", docknamewhy("C## notes"), "A name cannot have ##");
    expect(t, "dock.namehash1", docknamewhy("C# notes"), "");
    Str long64 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    expect(t, "dock.name64", docknamewhy(long64), "");
    expect(t, "dock.name65", docknamewhy(concat(&a, long64, "x")), "A name is at most 64 bytes");
}
