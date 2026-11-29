# Windows notes

The GUI build's `prospero.exe` is a GUI program, so at an interactive
cmd or PowerShell prompt the prompt returns at once, without waiting
for a command such as `prospero deploy`: its messages still show in
that console, after the prompt, but its exit status is lost. Pipe or
redirect its output to wait for it: `prospero deploy pi | more`, or in
PowerShell `prospero deploy pi | Out-Host`. Over ssh and in scripts it
works as usual, and it serves as the headless engine there too.
w64devkit's `sh` is the exception at a console: it waits for every
program, GUI ones too, so a window launched from it detaches, as from a
POSIX terminal (see [usage](usage.md)), and the prompt comes back once
the window is up. The headless
build (`-DPROSPERO_GUI=OFF`), which is the XP engine and the engine
deployed to Windows machines, is a console program, and works as usual
at a prompt as well.

The agent's shell is a POSIX `sh` when there is one: `sh.exe` or
busybox-w32's `busybox.exe` next to `prospero.exe`, else on the PATH.
Without either, commands run in PowerShell: PowerShell 7 (`pwsh.exe` on
the PATH), else the Windows PowerShell 5.1 that comes with Windows, and
`cmd.exe` only as a last resort. The shell tool's description tells the
agent which it has. `[tools] shell` picks one instead (`sh`,
`powershell`, `cmd`, or an executable by its path or its name on the
PATH, `[tools] path_prepend` included) for new sessions; a
session keeps the shell it began with. PowerShell takes a second or more
to start, so each command is that much slower than in busybox.

`[tools] shell = builtin` picks **bash (builtin)**, the bash 5.3 built
into `prospero.exe`, so the agent has bash with nothing installed. It
never needs a bash.exe, but the programs its commands run are the
machine's own: it looks for Unix tools beside `prospero.exe` (as in
w64devkit's `bin`), then for `ls.exe` on the PATH, then for Git for
Windows' `usr\bin` beside `git.exe`, puts them first on its PATH, and
tells the agent which it found. For MSYS2, Git's and Cygwin's tools,
and busybox-w32, `/` and `~` then mean what they do to those tools,
as in Git Bash, so `/c/Users` is `C:\Users`. With no tools found, there
is no `ls` or `grep`, and `find` and `sort` are Windows' own: the
agent is told to use its file tools. Each command starts in the
directory the last one ended in. A stop reaches it as an event rather
than CTRL_BREAK.

Each tool runs in a job object, so that its whole process tree dies
with it, or with Prospero.

A `[command NAME]` (see [configuration](configuration.md#commands))
runs a `.exe` or `.com` directly, given one command line quoted for
CommandLineToArgvW, with no cmd.exe between, and with
`NoDefaultCurrentDirectoryInExePath` set, so that the programs it starts
by bare name are not looked for in its working directory. Windows still
looks there for a DLL, for a load-time import or a LoadLibrary by bare
name: after the program's own folder and the system's, before PATH. The
working directory is the session's folder, which the agent may write
to, and a parent's SetDllDirectory or SetDefaultDllDirectories does not
carry over to its child, so a command is refused while its working
directory holds any `*.dll` file, checked at every call.

A program that reads its command line through the ANSI API, as a MinGW
C program built without `-municode` does, gets the characters its code
page lacks as best-fit ASCII, some of them `"`, `\`, `-`, `/`, `:` or
`.`. Prospero refuses the look-alikes it knows of, best effort; where
the system code page is UTF-8, or the program reads its line as
Unicode, none arises. A program built with wildcard expansion expands
`*` and `?` even in quotes, so a path value with one is refused.

Windows XP runs only the headless engine (the i686 build): `prospero
run`, or a host reached over ssh. Its WinHTTP has no TLS 1.2, so
endpoints must be plain http, as on a local network. Before Windows 8,
a process in a job cannot put its children in jobs of their own, so
under an ssh server that runs sessions in a job, each tool breaks away
into its own job where the server allows it, and otherwise runs without
one, with a warning.
