# What's New

Each release of Prospero, newest first, with the date it was tagged.
Numbers such as #147 are issues on GitHub. The version running is in
Help → About Prospero.

## 0.28.0 (2027-01-01)

- Share a session with a phone or tablet: Prospero serves a page with the
  window's own transcript, to read along, steer the agent and answer what
  it asks. Set it up with Tailscale, a proxy or ssh, or for your own
  network with [mobile] listen; Help → Mobile says how
  ([discussion](https://github.com/skeeto/prospero/discussions/173)).
- Security: fixes several ways around the sandbox in 0.27.0, through git
  and through links swapped as files are opened. Prospero's own git runs
  in the session's sandbox, too.
- In the sandbox, git submodule update now fails for a submodule already
  checked out. Use
  `git submodule foreach 'git fetch && git checkout $sha1'` instead.
- On macOS and Linux the state directory is closed to other accounts on
  the computer.
- Plugins may work by themselves, with no session open, and wake an agent
  with a notice ([#174](https://github.com/skeeto/prospero/issues/174)). They may open network connections, with TLS by
  Prospero, and those built with wasi-libc, Rust or Go use their own
  language's files and sockets. Two new examples, inbox and mail, wake an
  agent for a message or for new mail.
- A plugin's requests go to any host, so [plugin] hosts is no longer used.
  A plugin's manifest may set defaults for its limits.
- Mermaid's Sankey diagrams, git graphs and XY charts draw too.
- New sessions begin with the same prompt whatever their folders, so a
  local server that caches prompts starts them sooner.
- The todo reminder lets an agent that waits for you stop, and /nudge off
  or [tools] nudge = false turns reminders off. Todo items ticked off
  after the final report no longer bring a second one ([#177](https://github.com/skeeto/prospero/issues/177)).
- On macOS, Cmd with the wheel or touchpad scrolls and no longer zooms.
- Fixed: a Stop could break a session on servers strict about the order
  of roles, HTTPS requests that started at once could fail or crash
  Prospero, and a rewind while the session's title was asked for crashed.
- Smaller: a skill sent while a plan waits answers it ([#172](https://github.com/skeeto/prospero/issues/172)), a task's
  result names its subagent's session ([#175](https://github.com/skeeto/prospero/issues/175)), and endpoints at IPv6
  addresses work on Windows.

## 0.27.0 (2026-12-25)

- The sandbox is on by default: the agent's commands run in the
  system's own (Seatbelt on macOS, bubblewrap or Landlock on Linux,
  BaseContainer on recent Windows 11), or as before where there is none.
  [sandbox] mode = off turns it off, and sandbox = no in a [shell NAME]
  makes a shell outside it for you to switch a session to.
- In the sandbox, build tools' caches are the repository's own, so its
  first builds start with empty ones, and Cargo and Gradle don't see
  your settings and credentials in their home folders.
- [sandbox] network limits what commands reach: full, external (all but
  this computer), localhost (this computer alone) or none. A shell may
  have its own, and the Permissions pane sets a session's sandbox and
  network.
- Mermaid blocks draw as diagrams: flowcharts, sequence, state, class
  and ER diagrams, pies, Gantt charts and mindmaps. A click opens one
  larger.
- TeX math in messages and Markdown files draws as formulas, in KaTeX's
  fonts.
- Plugins can be debugged by their source: build one with debug info,
  click Debug in the Plugins pane, and set breakpoints beside its lines
  in Files. View → Debug steps a stopped call, shows its stack,
  variables, globals and watches, and runs a call without an agent.
- Plugins may offer skills, hold tools back until one is loaded, ask for
  a compaction or write its summary, and be built for wasm64 or Wasm GC.
  offer = roles keeps a plugin's or a command's tools to the roles that
  name them ([#168](https://github.com/skeeto/prospero/issues/168)).
- Agents end their commits with an "Assisted-by: Prospero:MODEL"
  trailer. [tools] assisted_by = false stops asking them to.
- Agents read other sessions you mention with read_session, and the
  transcript's menu has Quote in reply, Reference in reply and Copy ID
  ([#161](https://github.com/skeeto/prospero/issues/161), [#164](https://github.com/skeeto/prospero/issues/164)).
- Roles of kind = chat talk as in a messaging app: whole messages under
  the role's name, and dots while one is written.
- Remotes without an endpoint of their own use the MCP servers of the
  computer relaying for them, unless a server says remote = no ([#160](https://github.com/skeeto/prospero/issues/160)).
- Rust, TypeScript, C#, Kotlin, Swift, PowerShell, CSS and Dockerfiles
  are highlighted.
- Smaller: Markdown shows up to 2 MiB ([#162](https://github.com/skeeto/prospero/issues/162)), a skill goes with the
  draft's attachments ([#163](https://github.com/skeeto/prospero/issues/163)), the session's info lists its plugins' tools
  ([#167](https://github.com/skeeto/prospero/issues/167)), no todo reminder while a subagent works ([#170](https://github.com/skeeto/prospero/issues/170)), waiting
  notices outlive a restart, and job_timeout_max may be above two hours.

## 0.26.0 (2026-12-18)

- Plugins: WebAssembly modules that Prospero's engine runs in a
  sandbox, on a budget of fuel, wherever the engine runs, remotes and
  thin engines included ([#8](https://github.com/skeeto/prospero/issues/8)). A plugin may judge the agent's tool
  calls before they run, watch what sessions do, offer the agent tools
  of its own that may show you a display of their own, offer a web
  search service, and leave the agent notices that wake an idle
  session. It reaches only the folders and hosts you grant it, and
  never sees the secrets it uses.
- Each plugin has a page in Settings, from its manifest; a .wasm file
  dropped on Settings installs it, and View → Plugins shows each one's
  state, log and calls. The ABI and seven examples are in the source's
  plugins folder, and modules built with wasi-libc, Rust, Go or
  Emscripten load too.
- Vega-Lite blocks in Markdown draw as charts, with each mark's values
  on hover, in colors the themes now provide.
- Images a message links to a file show inline, and the HTML and SVG
  files an agent makes open in the browser.
- Every session gets a work folder for files the agent keeps, and the
  Session menu opens its scratch folder and the configuration folder
  ([#145](https://github.com/skeeto/prospero/issues/145)).
- A running task row shows its subagent's progress ([#156](https://github.com/skeeto/prospero/issues/156)), a message to
  a subagent that never reported brings its report ([#154](https://github.com/skeeto/prospero/issues/154)), and a
  subagent is asked about background jobs holding its report ([#152](https://github.com/skeeto/prospero/issues/152)).
- Plan mode lets a turn end in talk, and keeps skipped questions open
  ([#149](https://github.com/skeeto/prospero/issues/149)).
- Help → What's New, these notes ([#147](https://github.com/skeeto/prospero/issues/147)).
- Smaller: the jobs listing shows running jobs and the last ten that
  ended ([#153](https://github.com/skeeto/prospero/issues/153)), Enter in a question's field goes on to the next
  ([#155](https://github.com/skeeto/prospero/issues/155)), a side chat starts with no todo list ([#151](https://github.com/skeeto/prospero/issues/151)), a permission
  ask says when its path does not exist ([#159](https://github.com/skeeto/prospero/issues/159)), queued requests take
  a change to max_concurrent at once, and Copilot model listings wait
  for a sign-in's refresh.

## 0.25.0 (2026-12-12)

- Host shells can run sandboxed, opt-in with [sandbox] mode: Seatbelt
  on macOS, bubblewrap or Landlock on Linux, BaseContainer on recent
  Windows 11. In WSL the sandbox hides Windows interop, and a thin
  engine takes its mode from the computers relaying for it.
- bash (builtin) is removed. A session that used it resumes in the
  default shell, where cd no longer carries over; naming it in settings
  warns and uses the default shell.
- Messages only: a zoomed-out view of a session, each turn's work
  folded into one line ([#142](https://github.com/skeeto/prospero/issues/142)).
- Spell checking in the Prompt, by the system's own checker.
- Prompt attachments survive rewind, fork and history, shown as chips.
- Copilot: sign-ins refresh when GitHub's tokens expire, and Gemini
  keeps its reasoning between steps.
- A model's own effort wins over the top-level effort ([#143](https://github.com/skeeto/prospero/issues/143)).
- A URL the user types as an ask_user answer may be fetched ([#144](https://github.com/skeeto/prospero/issues/144)).
- Smaller: grep and glob rows fold with a count, images copy to the
  clipboard from Files and the Screenshot window, slash completion in
  front of text ([#135](https://github.com/skeeto/prospero/issues/135)), todo counts say done and left ([#131](https://github.com/skeeto/prospero/issues/131)).

## 0.24.0 (2026-12-04)

- A 32-bit Arm engine for deploying to the Raspberry Pi 1 and Zero, and
  any Pi on a 32-bit system
- The built-in model loads its weights from a mapped pack, prefills the
  next turn while you type, and spends less on titles and compaction
- [ui] keep_awake holds the system awake while a session works
- Plan mode: Approve with message, from the Prompt's draft
- Skipped questions can be set aside for a message
- The model pickers group by endpoint, recent models first
- Unread sessions show in bold; pane tabs show a dot for changes behind
  another tab
- A "+" under a group makes the session in that group
- Picking the Terminal pane's tab focuses its shell
- Compactor defaults by endpoint and for all models; sessions compacted
  by hand park
- Pause lets the reply finish before it holds
- Changes rows show their file in Files when clicked
- A denial's note shows in the transcript
- Text fields keep pasted tabs; copying within one list item leaves out
  its marker
- Lower memory use, and 32-bit engines fit more sessions
- Linux: the desktop portal's "no preference" means light

## 0.23.0 (2026-11-30)

- Command tools: programs of your own as tools, each with its usage, in
  roles' tool lists and a Settings page; on Windows too
- bash (builtin): bash 5.3 built into Prospero (libunabashed), with cd
  and exports carried between commands; the guard covers what a script
  names; Terminal tabs run it on macOS and Linux, with job control
- Lazy MCP servers, started by the agent when it needs them; MCP tools
  that join mid-session go inline at Anthropic and survive compaction
- Plan mode: Approve with a clean context, Keep planning from the
  Prompt, a [plan] prompt, Edit plan in a Terminal tab's editor; greyed
  out where a session's tools lack it; subagents read their parent's
  plan
- A default role for new sessions; roles may always load skills, and
  [skills] load loads some in every session
- Info: skills as /names grouped by where they come from, each a link
  to its SKILL.md; the session's commands
- Files: a Markdown file's frontmatter shown as a table
- Transcript: a streaming row's last lines under its header, a running
  command's last output once it goes quiet, reminders to the agent
  folded, a streaming message's time on hover
- Read-only sessions follow their log
- macOS: holding a key no longer brings up the accent popup (it did
  again in 0.22.0)
- Deploy: engines up to 128 MiB on 64-bit hosts

## 0.22.0 (2026-11-24)

- Info: a live cost estimate at list prices, subagents included, with a
  [model] price setting for other models
- A top-level effort setting for new sessions
- Sessions pane: pick several sessions, by box too, and act on them together
- FreeBSD hosts: deploy runs Linux's engine under its Linux binary
  compatibility, terminals and shell included
- Thin engines read web pages through the relaying computer
- Windows accessibility: UI Automation sees the window's tree, text
  fields' text and a TSF text store; dictation and Voice Access's
  "new line" is a new line; tabs, lists, links and drop-downs take the
  keyboard
- Roles may name ask_user and plan mode's tools; New session offers
  Plan mode in a role that has exit_plan_mode
- Transcript: the Shell output toggle folds grep's output too; file
  links may list several line ranges
- Sidebar: folders hold still while the pointer is over them; a
  subagent with jobs running isn't "finished"
- Bold prose draws real Roboto Bold, sharp at 1x
- macOS: held keys repeat in the terminal, with no accent picker
- Fixes: loading on Windows 7 again; todo_write matches quoted names;
  a prompt with folded notes still begins its turn

## 0.21.0 (2026-11-21)

- A built-in model: Gemma 4 E2B runs on the CPU inside the window,
  downloaded and set up from it, as an endpoint of kind builtin; thin
  remotes can use it too
- Effort is picked per session, from a list after the model's
- Plan mode holds plans up to 256 KiB, and the Plan pane shows long ones
- A configured context caps the window a server reports
- New sessions start at home, not in a launcher's folder
- Stop keeps queued messages, and rewind gives back the notices that
  waited before its turn
- Anthropic: max_tokens defaults to the model's listed limit, and a tool
  call cut off by the length limit is reported as such, not as bad JSON
- todo_write: an item added can be started in the same call, and the
  agent is told where added items go
- Images an endpoint refuses are left out, and the step goes again
- Terminal: synchronized updates are held, and a drag-select past the
  grid's edge scrolls again
- Fixes: on Windows, Open in editor goes to its line again (a GCC 16
  miscompile had made it line 1); a crash on Windows selecting a
  container subagent's session;
  dozens of memory-safety fixes found by new arena checks and fuzzing,
  across PDFs, the relay, MCP, terminals, Wayland and X11

## 0.20.0 (2026-11-17)

- Subagents in worktrees: task's worktree gives a subagent a git
  worktree and branch of its own, which the agent merges; both go once
  merged
- Terminal shell integration: each tab tracks its commands; the agent
  reads a tab's last commands and waits for one to end, and Ask about
  this attaches a command to the prompt
- Terminal: Cmd/Ctrl+click opens paths and links; Run in Terminal types
  at your shell's prompt, and the agent hears how the command ended
- Permissions pane: a session's grants and denies in one place ([#68](https://github.com/skeeto/prospero/issues/68))
- Context menus on every text field and the terminal ([#66](https://github.com/skeeto/prospero/issues/66))
- Open file appends to its folder, and Tab descends into folders
- After a compaction the agent is told of it, for steps its
  instructions ask then ([#57](https://github.com/skeeto/prospero/issues/57))
- Settings opens as a tab beside the transcript; F1 opens Help
- A first run with no endpoint shows a setup card
- A crash says what it was, also when a window launched from a
  terminal crashes before it opens
- Fixes: a crash at startup with a text size other than the default
  ([#74](https://github.com/skeeto/prospero/issues/74)), Help undocked alone as a loose window ([#73](https://github.com/skeeto/prospero/issues/73)), word and line
  selection in a drag after a double- or triple-click ([#70](https://github.com/skeeto/prospero/issues/70)), Up and
  Down in the '@' picker ([#69](https://github.com/skeeto/prospero/issues/69)), drag destinations in light themes,
  menus closing on a release over an open header

## 0.19.0 (2026-11-16)

- Accessibility on macOS: Dictation and Voice Control edit the prompt,
  and every control has a name an assistive tool can read and press
- Terminal pane: Run buttons on shell code blocks, the agent reads the
  pane's tabs (read_terminal), and terminal editors open in a tab
- Open in editor for remote files: an ssh remote's file or plan opens in
  a local editor, or in an editor on that host ([#53](https://github.com/skeeto/prospero/issues/53), [#54](https://github.com/skeeto/prospero/issues/54), [#62](https://github.com/skeeto/prospero/issues/62))
- Back and Forward through jumps, as in a browser ([#58](https://github.com/skeeto/prospero/issues/58))
- Files tabs survive a restart, a remote session's once its host returns
- Files and folders are read off the window's thread; a share that stops
  answering no longer stalls the window
- A compaction rebuilds the session's prefix: instructions, memory and
  tools as they are now ([#57](https://github.com/skeeto/prospero/issues/57))
- Seconds settings take units: 90s, 15m, 1h30m, 2d ([#59](https://github.com/skeeto/prospero/issues/59))
- Zoom keys follow the keyboard layout ([#55](https://github.com/skeeto/prospero/issues/55)); Ctrl+` is labelled by what
  its key types
- Fixes: a path pick after its dialog reopens ([#56](https://github.com/skeeto/prospero/issues/56)), clearing a setting
  only an include sets ([#63](https://github.com/skeeto/prospero/issues/63)), selected text in the theme's
  selection_text color ([#64](https://github.com/skeeto/prospero/issues/64)), dropped pending text when text is put
  from outside

## 0.18.0 (2026-11-13)

- Files pane: local and remote files, images, Markdown, find bar, Go to
  line, reload on change, drag-and-drop with drop-target feedback, and
  links to files from the transcript, tool rows and code
- Pause and Continue for a running turn; the prompt's buttons in two
  columns
- Color themes of one's own ([theme NAME]), covering tabs, borders,
  scrollbars and their tracks, the menu bar, and tool output apart from
  code spans
- Thin remotes use the skills their computer shares
- Sessions titled by a model after their first turn; the Sessions pane
  groups by folder ([#45](https://github.com/skeeto/prospero/issues/45))
- Compact layout puts Terminal as a tab beside Prompt
- Key repeat follows the OS's settings; Esc closes what is open before
  stopping a turn ([#48](https://github.com/skeeto/prospero/issues/48))
- Subagent reports say what their task spent ([#40](https://github.com/skeeto/prospero/issues/40)); the summarizer sees
  unsurfaced reasoning ([#41](https://github.com/skeeto/prospero/issues/41)); jobs named by description ([#37](https://github.com/skeeto/prospero/issues/37))
- Quitting with background jobs running asks first ([#39](https://github.com/skeeto/prospero/issues/39))
- Shorter todo results and end-of-turn nudges ([#47](https://github.com/skeeto/prospero/issues/47))
- ssh destinations may carry a port (user@host:port)
- Security: a relayed call carries only the keys it should
- Fixes: a lost end-of-stream on macOS sockets, a jump near a file's
  top, a crash reading the clipboard, large packed-refs

## 0.17.0 (2026-11-10)

- Terminal pane: tabs for sessions on remote hosts, WSL and containers,
  each in its own folder there, with Reconnecting while the link is down
- The prompt's terminal button opens the Terminal pane; the old one is
  now "Open in external terminal"
- Layouts: Standard has the Terminal as a tab beside Plan, Compact puts
  it under the Prompt, and Focus leaves it out
- Terminal: COLS×ROWS shown over the grid while its pane is resized
- Terminal: mouse selection, copy and paste (asking before a risky
  paste), wheel scrolling with a scrollbar, a tab bar with per-session
  tab sets, and scrollback and copy_on_select settings
- Sessions pane: fold rails, hover actions on rows, and dragging a row
  as a card onto a drop strip
- Hosts: a failed connect or deploy is a toast, so the pane holds still
- Effort on OpenAI-compatible chat endpoints: effort_as and effort_map
- Asks: ask_timeout defaults to 60 s, 0 waits until answered, and Keep
  waiting drops one ask's deadline
- Fixes: a crash on a row's Trash icon, and the New session dialog's
  model list stuck after a resync

## 0.16.1 (2026-11-08)

- The 32-bit Windows engine builds again: the PDF reader narrows its
  checked 64-bit values explicitly (itch.io deploys to 32-bit Windows)

## 0.16.0 (2026-11-08)

- Terminal pane: a shell in the GUI on macOS, Linux and Windows
  (ConPTY), built on ariel, a new terminal emulation library, with
  history, reflow, selection and mouse tracking
- Sessions are sorted by recent activity, with a sort button in the
  Sessions pane to switch to date created
- Ctrl/Cmd+K palette: go to a session in any layout, or find a layout,
  pane, setting or Help section
- read, web_fetch and attachments extract a PDF's text and images with
  a built-in reader for models that take no PDF document; Anthropic
  endpoints get the document itself, sent since this release
- MCP: a server's tools listed, and each turned on or off in Settings;
  prospero mcp tools
- Web search: Keenable as another keyless service
- Roles: a prompt from a file, prompt_file
- todo_write changes items by name
- The find bar floats over the transcript and matches it as shown
- Containers: open a mounted folder here, and a terminal inside
- Compaction asks once more for a summary that is too long
- Windows: a new device when Direct3D loses one, WARP for a broken
  driver
- --version and About name the build as git describe does
- The GUI shows how long a session and each turn worked

## 0.15.0 (2026-11-06)

- Endpoint kind responses, for the OpenAI Responses API
- Endpoint kind chatgpt: sign in with a ChatGPT subscription
- Endpoint kind copilot: sign in to GitHub Copilot with the device
  flow; each model is called in the format its listing gives (Chat
  Completions, Responses or Messages); client_id and integration_id
  are configurable, at the user's own risk
- Settings asks a new endpoint's kind and fills in its URL from it
- Finished subagents fold into an "N finished" row in the sidebar
- Compaction fails a summary that is over its limit or has no Goal,
  instead of keeping it
- Containers work where SELinux enforces (RHEL, Rocky, Alma, Fedora):
  their mounts are relabeled
- The Linux GUI falls back to OpenGL ES 3.0 where OpenGL 3.2 core is
  missing, such as in VMs with virgl
- The GUI says why its window could not open
- The Linux GUI no longer crashes finding fonts when no locale is set
- itch.io: the Linux GUI needs only glibc 2.28, so it runs on RHEL 8
  and its clones

## 0.14.0 (2026-11-04)

- Fork into another folder: a copy of the conversation that works in
  another directory, with that folder's instructions, memory and skills,
  the original left as it was
- [skills] hidden and disabled change a skill by name without editing
  its SKILL.md: for /NAME alone, or left out altogether
- The Sessions column is wider, up to a cap, and the status line gives
  way when cramped
- A steer never answers a pending ask: it waits behind it
- Plan mode's file tools may write the session's scratch files
- Prompt processing shows its rate in tok/s, as output does
- Word wrap breaks ASCII text at blanks only
- A /compact focus is shown and restated to the agent
- A summary at the threshold delivers its notices at once, in every mode
- Where no file dialog can be shown, a field in the window asks for the
  path
- Pruning counts as enough only if it leaves the prompt at 70% of the
  threshold

## 0.13.0 (2026-11-03)

- '@' in the compose box mentions a file, a folder or another session:
  a picker lists them, a picked file is attached, and a picked session
  gives the agent its ID; [ui] mentions = false turns it off
- The mode, model and shell lists lead the Prompt's status line; Open
  working folder and Open in terminal sit under Attach
- Picking a session in the sidebar readies its compose box, the caret
  after the draft
- A Shell output toggle (Cmd/Ctrl+Shift+S) folds every shell row in a
  session
- The new-container dialog's folder completes with Tab, and ~ is this
  computer's home
- After a summary, the agent is told again of instruction files, memory
  and skills that changed since its system prompt
- Writing a denial's note restarts a permission ask's clock rather than
  letting it run out mid-sentence
- A one-shot command's reaper is let go once the command exits, rather
  than left running until the harness quits
- PROSPERO_DEPS=LOCAL builds with the system's SDL3, FreeType and mbedTLS

## 0.12.0 (2026-11-02)

- Subagents in containers of their own: the task tool's image, with an
  empty or copied /work, no network unless asked, and /out for results;
  an image not in [container] images asks first; the container is
  removed when the subagent ends
- Container subagents show live in the window; their transcripts are
  kept, and open read-only
- Containers run as a chosen user rather than the image's USER
- A subagent's or side chat's bar: an up arrow to its parent (Alt+Up,
  or Cmd+Up on macOS), its kind, and its model
- A message sent while the agent's questions wait no longer skips them:
  the agent reads it with the answers
- Remotes are added in Settings; Hosts opens it
- Settings: booleans picked from a list, fields keep the focus after an
  edit, tooltips wrap
- System fonts fill CJK gaps; CJK line breaking; IME placement on
  Windows
- A web include's url gets no keys, tokens or trust until approved
- Small text at whole pixels, so glyphs keep their bottom row and left
  edge
- A subagent whose parent is gone lists as a root, and can be deleted

## 0.11.0 (2026-11-01)

- Containers: sessions in a new Docker or Podman container from New
  session, with an empty, copied or mounted workspace and the network
  off by default; Trash stops it, restore starts it, delete removes it
- [remote] exec reaches a host through a command, such as
  docker exec -i NAME
- Rewind to here takes the conversation back to a message
- Message times on hover; live times in hours, minutes and seconds
- Prompt progress shows an estimate of the time left
- Folded reasoning shows a word count ([ui] count); the bar at a folding
  message's left folds it
- Endpoint URLs may name their whole request path
- The Community Edition says when the Professional Edition is needed
  for another platform's engine
- Linux GUI builds link SDL with D-Bus

## 0.10.0 (2026-10-31)

- Launched from a terminal, the window detaches and the prompt comes
  back, as with gvim; -f keeps it in the foreground. This includes
  w64devkit's sh and cmd.exe on Windows
- Settings opens with Ctrl+, (Cmd+,), and from Session and the macOS
  application menu
- Ctrl+Shift+V pastes as Ctrl+V does
- [model ENDPOINT/MODEL] sets a model on one endpoint; variants can be
  pinned to an endpoint
- Includes may define [mcp] servers by url and set up [web]; the user's
  file adds to them
- The agent's questions wait question_timeout outside plan mode
- Shell rows show the command in full, with Stop for one command;
  Open in terminal uses the session's shell environment
- A reopened session shows its jobs' output
- Windows: the exe's version resource and manifest carry the version;
  w64devkit's sh gets HOME when Prospero has none
- WSL: waits for a distro to start; Podman's machines are hidden
- The user's messages render as Markdown in the Transcript

## 0.9.0 (2026-10-30)

- Remotes need no configuration: one with no endpoint uses the
  connected computer's models, relayed with its keys, web search too
- Nothing is written to prospero.ini until the first save
- Deleted sessions go to a Trash, by menu or by dragging
- Transcript find skips folded rows; Ctrl+Shift+R opens reasoning
- Compact and Focus layouts hide the Prompt tab bar
- MCP sign-in: a fixed redirect_uri and client_name
- Community Edition: the greeting says what the Professional Edition
  adds; release downloads no longer include the engines zip

## 0.8.3 (2026-10-29)

- First public release, the Community Edition
- Windows (Prospero.exe in a zip), macOS (notarized dmg), and Linux
  (x86_64 and aarch64 tarballs) programs
- Headless engines for remote hosts in one zip, deployed on connect

## 0.8.2 (2026-10-29)

- First public release, the Community Edition
- Windows (Prospero.exe in a zip), macOS (notarized dmg), and Linux
  (x86_64 and aarch64 tarballs) programs
- Headless engines for remote hosts in one zip, for "prospero deploy"

## 0.8.1 (2026-10-29)

- First public release, the Community Edition
- Windows (Prospero.exe in a zip), macOS (notarized dmg), and Linux
  (x86_64 and aarch64 tarballs) programs
- Headless engines for remote hosts in one zip, for "prospero deploy"
