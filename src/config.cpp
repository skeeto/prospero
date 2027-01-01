// Configuration: schema, layering, validation, edits and hot reload
//
// The user's file (cfgdefault: ~/.config/prospero/prospero.ini) is read
// with its includes (ini.cpp) over built-in defaults: every setting has
// a default in the schema below, so an empty file, or none, is a whole
// configuration. An include's settings land where its line is, and
// includes come before the first section, so the user's own sections
// override a shared file's. No file is the same as an empty one, and
// nothing writes it on its own: the first save (cfgset, cfgcreate)
// starts it from the embedded seed (assets/prospero.ini), which
// documents every key, byte for byte.
//
// The schema is one table: each key's section kind, type, default,
// settings-window group and description. Loading checks every line
// against it and adds what it finds to the reader's diagnostics, with
// file, line and column. Nothing stops the harness from starting: a bad
// value is an error and falls back to its default, while an unknown key,
// section kind or enum value is a warning. Secrets are references, key =
// env:NAME or key = file:PATH, resolved when used. A plaintext secret in
// the user's own file is used, with a warning; in an included (shared)
// file it is an error and ignored, as is file:PATH there, which could
// send any of the user's files (as could a role's prompt_file, refused
// in a file from the web), and any setting of a [remote] section, which
// chooses a program to run and where (ssh, path, state, config, deploy),
// of a [shell] section, which chooses a program to run, or of a
// [command] section, which chooses a program and what the agent may give
// it, or of the [desktop] section, which lets the agent use the screen,
// an [mcp] section's command, cwd and env.NAME, which run a server, its
// trust = true and [web] ask = false, which let the agent act unasked,
// and any other setting that chooses a program to run here (cfgruns):
// [tools] path_prepend and path_append, which say where programs are
// found, a [tools] shell other than a keyword (auto, sh, powershell,
// cmd, or builtin, which is gone), [tools] shells and git, and [ui]
// editor, editor_line, editor_remote and terminal. A [shell] or
// [command] section counts only where the user's own file has its header
// (cfgownsection), and an included file's settings in an [mcp] or [web]
// section that the user's own file defines (its url or command, its
// search or url) are ignored (cfgsealed): it may define those, but not
// change the user's. The user's file may add to an included one's, a
// token or key say. What an endpoint or MCP server would send to a url a
// web include gives (an env:NAME, a secret or header of the user's own,
// trust = true) holds only for a url the user approved it for
// (cfgcreds), as the engine keeps them.
//
// Edits (cfgset) go to the user's file only, never into an include,
// through iniedit: one changed line, with comments, blank lines and
// order kept. Deleting a section (cfgdelete, through inidelsection)
// takes its lines and the comment just above it, and only from the
// user's file: a section an include defines stays as the include has
// it. The file is replaced atomically (os_write) and reloaded.
// The engine thread owns the Config. It polls the fingerprint of the
// files (type, size and mtime of the user's file and of every include
// target) at most once a second while it has work, and reloads when
// that changes. A load builds a new Ini in the other of two regions,
// so whatever outlives a load must be copied before the next one.
//
// URL includes ("include = https://host/team.ini", or with a pin,
// "include = URL sha256=HEX") load from a cache, <state>/includes/<the
// URL's SHA-256 in hex>, which holds the URL, the fetch time, the ETag
// and Last-Modified validators, then the text. A load never touches the
// network; fetches fill the cache, and a fetch that changes what a load
// would see reloads:
//
// - At startup (newconfig with CFG_NETWAIT), a URL with no usable cached
//   copy is fetched while the caller waits, 30 s at most for all of them,
//   nested includes too. One with a copy loads from it, and the engine
//   refreshes it in the background once it starts. A host (prospero serve,
//   CFG_NETLATER) never waits, as whoever started it waits for it to
//   listen: it loads what is cached, and its engine fetches the rest in
//   the background, to apply once it arrives.
// - While running, a URL is fetched again at most every 10 minutes,
//   when the engine has work, and at once on config.get {refresh:1},
//   whose reply waits for the fetches. Refreshes are conditional GETs.
// - A fetch connects within 10 s, ends within 30 s, follows at most 5
//   redirects (never from https to http), and takes at most 1 MiB. Up
//   to 4 run at once. A failure keeps the cached copy, with a warning at
//   the include line saying why and how old the copy is; with no copy,
//   the include is skipped with a warning.
// - A pin is the SHA-256 of the text. A fetched text that does not match
//   is an error and is ignored, never cached, so a cached copy that does
//   match stays in use; a cached copy that does not match is never used.
//
// Only the user's own file chooses what runs: its [remote], [shell] and
// [command] sections, its MCP servers' commands, a shell, git, the
// editor, and where programs are found. An included file's [remote],
// [shell], [command], [container] and [desktop] settings, those of
// cfgruns and plaintext secrets are ignored, so a shared file, local or
// from the web, can point the harness at endpoints, models, MCP
// servers by url and search services, and reach the environment
// variables that env:NAME names, but cannot run anything, nor let the
// agent act without asking.
// (A shared [role] may list desktop in its tools, which matters only
// once the user's own [desktop] offer says roles.)
//
// Protocol, as engine.cpp answers it ("..." elides values):
//
//   {"cmd":"config.get","id":N}
//   {"ts":T,"ev":"reply","id":N,"ok":1,
//    "path":"/home/u/.config/prospero/prospero.ini",
//    "exists":1,
//    "rev":3,
//    "files":["/home/u/.config/prospero/prospero.ini", ...],
//    "settings":[{"kind":"endpoint","name":"local","key":"url",
//                 "value":"http://localhost/","file":"...","line":61,
//                 "default":0,"valid":1}, ...],
//    "schema":[{"kind":"endpoint","key":"url","type":"url","default":"",
//               "local":"","choices":[],"group":"endpoint",
//               "desc":"..."}, ...],
//    "kinds":[{"kind":"endpoint","named":1,"desc":"..."}, ...],
//    "headers":[{"kind":"endpoint","name":"local","file":"...",
//                "line":60,"own":1}, ...],
//    "includes":[{"url":"https://team.example/h.ini","pin":"",
//                 "sha256":"...","fetched":T,"fetching":0,
//                 "error":""}, ...],
//    "diags":[{"file":"...","line":7,"col":1,"severity":"warning",
//              "message":"..."}, ...]}
//
//   {"cmd":"config.get","id":N,"refresh":1}
//   (the same reply, once every URL include is fetched afresh)
//
//   {"cmd":"config.set","id":N,"kind":"endpoint","name":"local",
//    "key":"idle_timeout","value":"120"}
//   {"ts":T,"ev":"reply","id":N,"ok":1,"path":"...","line":63,"rev":4,
//    "diags":[...]}
//   {"ts":T,"ev":"reply","id":N,"ok":0,"err":"...","path":"...","line":0,
//    "rev":3,"diags":[...]}
//
//   {"cmd":"config.set","id":N,"kind":"endpoint","name":"local",
//    "delete":1}
//   (the same replies, line 0)
//
//   {"cmd":"config.set","id":N,"create":1}
//   (the same replies, line 0)
//
// In config.get, path is where edits go ("" if there is no location),
// exists says whether that file was read, rev counts loads, and files
// lists every file read, in load order. Settings list every schema key
// of the top level and of the unnamed kinds ([guard], [tools],
// [instructions], [skills], [ui] and [host]), and of each named [endpoint],
// [model], [role], [shell], [remote], [mcp] and [command] section that
// exists, in schema order, but for families of keys (env.NAME), which only a
// model's templates (template.NAME) show. A
// value is the one in effect as written, or its default ("default":1,
// with file "" and line 0, or where the key is set empty); "valid":0
// marks one ignored for its default. A file may be a URL, and then the
// setting also has "fetched", when its cached copy was fetched (Unix
// epoch ms). A model's setting that it takes from another by like has
// "like" naming that model, whose file and line it has, and a model
// with no id has the id it is sent as for its default. A built-in
// role's setting whose default is the role's own, not the schema's, has
// it as "builtin", set or not. After a model's
// schema keys come its template.NAME keys, its own then those it
// inherits, each value as written, quotes included, and "valid":0 for
// a NAME no template can read; the schema has the family as one key,
// "template.". Includes list the URL includes of the load: the pin
// written, the SHA-256 of the copy in use, when it was fetched (0 for no
// copy), whether a fetch is under way or due, and why the latest one
// failed ("" if it did not). An endpoint's timeouts default by whether
// its URL is local (the schema's "local" defaults). A plaintext secret
// is reported as "(hidden)", so no reply ever carries one. The schema's
// types are string, int, number, seconds, bool, enum, url, secret
// (env:NAME), list (words of choices), paths (separated by ;), times
// and template.
//
// In config.set, kind and name "" (or absent) are the top level, and a
// null value removes the key, or writes it empty, the default, over an
// include that alone sets it, the reply's over naming the include's
// FILE:LINE. The reply's line is where the key now is in the user's
// file (0 after a removal). A value invalid for its type,
// or a plaintext secret, is refused before anything is written, and an
// edit whose value is not the one in effect afterward fails, saying
// which file decides. Both replies carry the diagnostics of the
// configuration as now loaded. A template.NAME value in quotes, as
// "25", is written quoted, a string whatever it says; any other is
// written bare (unless it needs quotes).
//
// With delete (true, or a nonzero number), config.set deletes the whole
// section of kind and name from the user's file instead, and takes no
// key or value. It fails for the top level, and for a section the
// user's file does not define, saying which included file does if one
// does. Headers in config.get list every section header of a known
// kind, file by file as files lists them, with own:1 for those in the
// user's file: a section the user's file defines can be deleted, and is
// then gone unless an include also defines it.
//
// With create (true, or a nonzero number), config.set creates the
// user's file where it is missing, as the first edit would (the seed
// for the default file, else empty), and leaves one that exists alone:
// a frontend's way to a file to open in an editor. It takes no kind,
// name, key or value.
//
// This is free and unencumbered software released into the public domain.

#ifdef __clang__
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wc23-extensions"
#endif
static u8 const cfgseedbytes[] = {
    #embed "../assets/prospero.ini"
};
#ifdef __clang__
#  pragma clang diagnostic pop
#endif

// The embedded seed file, which starts the user's file at its first
// save.
static Str cfgseed()
{
    return {(u8 *)cfgseedbytes, countof(cfgseedbytes)};
}

enum : i32 {
    CFG_STRING,
    CFG_INT,      // a whole number
    CFG_NUMBER,
    CFG_SECONDS,  // above 0: a number, fractions allowed, or in units
                  // as parsesecs reads them, 15m or 1h30m
    CFG_BOOL,     // true/false, yes/no, on/off, 1/0
    CFG_ENUM,     // one of the choices
    CFG_URL,      // http:// or https://
    CFG_SECRET,   // env:NAME, or file:PATH
    CFG_LIST,     // words from the choices, separated by blanks or commas
    CFG_PATHS,    // absolute or ~ paths, separated by ;
    CFG_TIMES,    // seconds as CFG_SECONDS, each above 0, separated by
                  // blanks
    CFG_TEMPLATE, // a chat template argument: true, false, a number, else
                  // a string (always, when quoted)
    CFG_COLOR,    // #rgb or #rrggbb
    CFG_NTYPES,
};

static Str cfgtypenames[] = {
    "string", "int", "number", "seconds", "bool", "enum", "url", "secret",
    "list", "paths", "times", "template", "color",
};
static_assert(countof(cfgtypenames) == CFG_NTYPES);

// Section kinds. The top level is the kind "", without a name.
struct CfgKind {
    Str kind;
    b32 named;  // [kind NAME], else [kind]
    Str desc;
};

static CfgKind cfgkinds[] = {
    {"",         0, "Defaults for new sessions"},
    {"endpoint", 1, "A server of models: OpenAI-compatible, Anthropic's, OpenAI's Responses API, ChatGPT's, or GitHub Copilot"},
    {"model",    1, "Settings for one model, named as its endpoint lists it"},
    {"role",     1, "Instructions, a model and tools for one kind of work"},
    {"guard",    0, "Where the file tools may go without asking"},
    {"sandbox",  0, "The OS sandbox around the agent's commands"},
    {"tools",    0, "Background jobs, stopping commands, and search"},
    {"shell",    1, "A shell for the agent's commands: its program, environment and description"},
    {"instructions", 0, "Instruction files for the agent: AGENTS.md and the like"},
    {"plan",     0, "Plan mode: instructions of your own for the agent while it plans"},
    {"skills",   0, "Skills: SKILL.md instructions the agent uses as a task calls for them"},
    {"memory",   0, "Project memory: the agent's notes for later sessions in a project"},
    {"worktree", 0, "Worktree sessions: each in a git worktree and branch of its own"},
    {"sessions", 0, "Sessions deleted: how long the Trash keeps them"},
    {"ui",       0, "How the GUI looks, and when it tells you of a session"},
    {"theme",    1, "A color theme, which [ui] theme picks: colors laid over a built-in theme's"},
    {"terminal", 0, "The Terminal pane: the shell its tabs run, their history and copying"},
    {"desktop",  0, "The desktop tool: seeing the screen, and the mouse and keyboard"},
    {"web",      0, "Web search and reading web pages: the web_search and web_fetch tools"},
    {"host",     0, "The engine as a background host (prospero serve)"},
    {"mobile",   0, "Mobile devices, which see the sessions you share with them, and steer them"},
    {"remote",   1, "An engine on another machine, reached over ssh, by a command, or in a WSL distro"},
    {"container", 0, "Container sessions: Docker or Podman containers made for sessions"},
    {"mcp",      1, "An MCP server, whose tools the agent may use"},
    {"command",  1, "A program the agent runs as a tool of its own, with no shell: its usage and the paths it takes"},
    {"plugin",   1, "A plugin, a WebAssembly module that judges the agent's tool calls, offers it tools and skills, or adds a kind of web search"},
};

// A key ending in a dot names a family: any key with that prefix, as
// template.NAME, its own name after the dot.
struct CfgKey {
    Str kind;
    Str key;
    i32 type;
    Str dflt;     // as written in a file; empty: unset (not sent, learned)
    Str local;    // the default for a local endpoint, null if the same
    Str choices;  // CFG_ENUM and CFG_LIST: words separated by blanks
    Str group;    // for a settings window
    Str desc;
};

static CfgKey cfgschema[] = {
    {"", "endpoint", CFG_STRING, "", {}, {}, "general",
     "Endpoint for new sessions: an [endpoint] name or a URL"},
    {"", "model", CFG_STRING, "", {}, {}, "general",
     "Model for new sessions: ENDPOINT/MODEL, or MODEL as the endpoint "
     "names it, at the endpoint above, else at one that lists it"},
    {"", "effort", CFG_ENUM, "", {}, "none minimal low medium high xhigh max",
     "general", "Effort for models that set no [model] effort, where "
     "their wire takes the level; a model's own effort wins"},
    {"", "role", CFG_STRING, "", {}, {}, "general",
     "Role for new sessions you start, a [role] name or a built-in one "
     "(explore, general), picked at first in the new session dialog; by "
     "default none, the usual session"},
    {"", "compactor", CFG_STRING, "", {}, {}, "general",
     "Model that summarizes long conversations, ENDPOINT/MODEL or MODEL at "
     "the endpoint above, for a model whose endpoint and own section name "
     "none; by default the session's own model"},

    {"endpoint", "kind", CFG_ENUM, "openai", {},
     "openai anthropic responses chatgpt copilot builtin",
     "endpoint", "The API it speaks: openai (Chat Completions), anthropic "
     "(Messages), responses (OpenAI's Responses), chatgpt (Responses at "
     "ChatGPT, signed in with a ChatGPT account instead of a key), "
     "copilot (GitHub Copilot, signed in with a GitHub account, each model "
     "in the format it takes), or builtin (the built-in model, Gemma 4 "
     "E2B, which Prospero's window runs on this computer, with no url)"},
    {"endpoint", "url", CFG_URL, "", {}, {}, "endpoint",
     "Base URL: chat requests go to URL/v1/chat/completions, for kind "
     "anthropic to URL/v1/messages, for responses and chatgpt to "
     "URL/v1/responses, but to URL itself when it ends in "
     "/chat/completions, /messages or /responses, with no /v1 added; for "
     "copilot, under URL with no /v1 added"},
    {"endpoint", "key", CFG_SECRET, "", {}, {}, "endpoint",
     "API key sent as a bearer token, or as x-api-key for kind anthropic, "
     "as env:NAME, or file:PATH to read it from a file; kinds chatgpt and "
     "copilot sign in instead"},
    {"endpoint", "client_id", CFG_STRING, "", {}, {}, "endpoint",
     "Signing in, for kinds chatgpt and copilot: the OAuth client to sign "
     "in as, by default the Codex CLI's for chatgpt, and Prospero's own "
     "GitHub app for copilot, which GitHub gives only its older models. "
     "Another client's id is used at your own risk"},
    {"endpoint", "integration_id", CFG_STRING, "", {}, {}, "endpoint",
     "For kind copilot: the Copilot-Integration-Id to send, the product "
     "GitHub then takes the requests for and gives the models of. By "
     "default none, so GitHub goes by the client signed in as. Another "
     "product's is used at your own risk"},
    {"endpoint", "connect_timeout", CFG_SECONDS, "15", "5", {}, "timeouts",
     "Seconds to connect"},
    {"endpoint", "first_byte_timeout", CFG_SECONDS, "300", "1800", {},
     "timeouts", "Seconds until a response starts, model loading and "
     "prompt reading included"},
    {"endpoint", "idle_timeout", CFG_SECONDS, "90", {}, {}, "timeouts",
     "Seconds of silence once a response started, keep-alive pings "
     "counting as data"},
    {"endpoint", "progress_timeout", CFG_SECONDS, "600", {}, {}, "timeouts",
     "Seconds without new output or prompt progress"},
    {"endpoint", "slow_retry", CFG_TIMES, "60 120 300 600 900", {}, {},
     "retries", "Seconds between slow retries once quick ones fail, the "
     "last repeating"},
    {"endpoint", "slow_retry_budget", CFG_SECONDS, "7200", {}, {}, "retries",
     "Seconds of slow retries before a turn gives up"},
    {"endpoint", "compactor", CFG_STRING, "", {}, {}, "endpoint",
     "Model that summarizes the long conversations of this endpoint's "
     "models, MODEL or ENDPOINT/MODEL, for one whose section names none, "
     "or own for the session's own model; by default the general "
     "compactor, else the session's own model"},
    {"endpoint", "max_concurrent", CFG_INT, "", {}, {}, "capacity",
     "Most requests in flight at once, by default no limit"},
    {"endpoint", "max_models", CFG_INT, "", {}, {}, "capacity",
     "Most different models in flight at once, by default a llama.cpp "
     "router's max_instances"},

    {"model", "like", CFG_STRING, "", {}, {}, "model",
     "Another model whose settings this one takes where it sets none "
     "itself, as a variant of it, sent as its id"},
    {"model", "id", CFG_STRING, "", {}, {}, "model",
     "The model as requests name it, by default that of the model it is "
     "like, else the section's name"},
    {"model", "reasoning", CFG_ENUM, "reasoning_content", {},
     "reasoning_content reasoning reasoning_text none", "model",
     "Field that returns the model's reasoning to it in later requests, "
     "or none; by default reasoning_text on a copilot endpoint"},
    {"model", "context", CFG_INT, "", {}, {}, "model",
     "Context limit in tokens, for a server that does not report it, or "
     "less than one reports, to compact sooner"},
    {"model", "price", CFG_STRING, "", {}, {}, "model",
     "Dollars per million tokens, for the cost a session shows: INPUT "
     "OUTPUT [CACHE_READ [CACHE_WRITE]] (by default a tenth of input and a "
     "quarter more than input), 0 if free, or none for no price; by "
     "default Anthropic's list prices for its models"},
    {"model", "assisted_by", CFG_STRING, "", {}, {}, "model",
     "Name the agent credits the model by in commits' Assisted-by "
     "trailers and $PROSPERO_MODEL, for a server that names it wrong or "
     "not at all; by default the model its responses name, else its id"},
    {"model", "compactor", CFG_STRING, "", {}, {}, "model",
     "Model that summarizes long conversations, MODEL or ENDPOINT/MODEL, "
     "or own for this one; by default its endpoint's compactor, else the "
     "general one, else this one"},
    {"model", "titler", CFG_STRING, "", {}, {}, "model",
     "Model that titles a session after its first turn, MODEL or "
     "ENDPOINT/MODEL, by default this one on the conversation so far, or "
     "none to keep the first prompt as the title"},
    {"model", "fallback", CFG_STRING, "", {}, {}, "model",
     "Models to use in turn when this one fails or hits a usage limit, "
     "each MODEL or ENDPOINT/MODEL"},
    {"model", "fallback_cooldown", CFG_SECONDS, "600", {}, {}, "model",
     "Seconds on a fallback before this model is tried again"},
    {"model", "subagent_model", CFG_STRING, "", {}, {}, "model",
     "Model for the subagents of a session on this one, MODEL or "
     "ENDPOINT/MODEL, unless the task or its role names one; by default "
     "this one"},
    {"model", "reasoning_budget", CFG_INT, "", {}, {}, "model",
     "Most reasoning tokens in a response before the model is told to "
     "answer; with thinking = budget, Anthropic's budget_tokens"},
    {"model", "thinking", CFG_ENUM, "adaptive", {},
     "adaptive budget off between_tools default", "model",
     "Anthropic: adaptive (the model decides how much to think), budget "
     "(reasoning_budget tokens, default 8192, for older models), off "
     "(which Opus 5.5 and Sonnet 5.5 refuse: lower the effort instead), "
     "between_tools (Sonnet 5.5's off, at effort high or below), or "
     "default (not sent)"},
    {"model", "thinking_display", CFG_ENUM, "summarized", {},
     "summarized omitted", "model",
     "Anthropic: summarized reasoning to show, or omitted"},
    {"model", "inline_tools", CFG_ENUM, "auto", {}, "auto yes no", "model",
     "Anthropic: whether tools that join mid-session (an MCP server ready "
     "late, or opened, a tool turned on) are defined in the conversation "
     "where they join, by the inline-tools beta, which keeps the prompt "
     "cache, rather than added to the tools, which rewrites it: auto (at "
     "api.anthropic.com, for the models known to take it), yes, or no"},
    {"model", "effort", CFG_ENUM, "", {}, "none minimal low medium high xhigh max",
     "model", "How much the model thinks and writes, by default its own "
     "default: Anthropic's output_config.effort (low to max), the "
     "Responses API's reasoning.effort (none to xhigh), or on an "
     "OpenAI-compatible chat endpoint, where effort_as says"},
    {"model", "effort_as", CFG_STRING, "reasoning_effort", {}, {}, "model",
     "Where effort goes on an OpenAI-compatible chat endpoint: "
     "reasoning_effort (the request's own field, which llama.cpp and vLLM "
     "pass to the chat template), reasoning.effort (OpenRouter), "
     "template.NAME (chat_template_kwargs), or none; a template.NAME set "
     "for the same argument wins over effort"},
    {"model", "effort_map", CFG_STRING, "", {}, {}, "model",
     "Effort words rewritten for templates with words of their own, "
     "EFFORT:VALUE separated by blanks, such as high:xhigh none:off or "
     "low:25 high:100: numbers sent as numbers, true and false as booleans"},
    {"model", "vision", CFG_BOOL, "true", {}, {}, "model",
     "Whether the model takes images: the desktop tool's screenshots and "
     "image files read"},
    {"model", "pdf", CFG_BOOL, "true", {}, {}, "model",
     "Whether read sends a PDF to the model as a document, its text and "
     "its pages' images, on an endpoint of kind anthropic (not copilot, "
     "even on the anthropic wire); else, or when off, read shows its text, "
     "extracted, and the images on its pages"},
    {"model", "coordinates", CFG_ENUM, "pixels", {}, "pixels norm1000", "model",
     "How the model gives points in a screenshot: pixels of the image it "
     "was sent, or norm1000, thousandths of its width and height (Qwen-VL, "
     "Gemini)"},
    {"model", "image_edge", CFG_INT, "", {}, {}, "model",
     "Longest side of a screenshot sent to the model, in pixels (default "
     "1568 for kind anthropic, else 1280)"},
    {"model", "image_pixels", CFG_INT, "", {}, {}, "model",
     "Most pixels in a screenshot sent to the model (default 1150000 for "
     "kind anthropic, else 1048576)"},
    {"model", "edit_format", CFG_ENUM, "replace", {}, "replace patch hashline",
     "model", "How the model's edit tool changes files: replace (old and "
     "new text), patch (an apply_patch envelope) or hashline (line "
     "numbers checked against a tag that read shows)"},
    {"model", "empty_retries", CFG_INT, "2", {}, {}, "model",
     "Times the model is reminded to go on after an empty response, "
     "before the turn ends; 0 ends it at the first"},
    {"model", "max_concurrent", CFG_INT, "", {}, {}, "capacity",
     "Most requests for this model at once, by default the server's "
     "slots, else 4"},
    {"model", "temperature", CFG_NUMBER, "", {}, {}, "sampling",
     "Sampling temperature, sent only when set"},
    {"model", "top_p", CFG_NUMBER, "", {}, {}, "sampling",
     "Nucleus sampling threshold, sent only when set"},
    {"model", "top_k", CFG_INT, "", {}, {}, "sampling",
     "Top-k sampling, sent only when set"},
    {"model", "min_p", CFG_NUMBER, "", {}, {}, "sampling",
     "Min-p sampling threshold, sent only when set"},
    {"model", "presence_penalty", CFG_NUMBER, "", {}, {}, "sampling",
     "Presence penalty, sent only when set"},
    {"model", "frequency_penalty", CFG_NUMBER, "", {}, {}, "sampling",
     "Frequency penalty, sent only when set"},
    {"model", "repeat_penalty", CFG_NUMBER, "", {}, {}, "sampling",
     "Repetition penalty (llama.cpp), sent only when set"},
    {"model", "seed", CFG_INT, "", {}, {}, "sampling",
     "Sampling seed, sent only when set"},
    {"model", "max_tokens", CFG_INT, "", {}, {}, "sampling",
     "Most tokens in one response, sent only when set (always for kind "
     "anthropic: by default the model's limit as listed, else 32000)"},
    {"model", "template.", CFG_TEMPLATE, "", {}, {}, "template",
     "template.NAME = VALUE: an argument of the chat template, sent in "
     "chat_template_kwargs to an OpenAI-compatible server (never to kind "
     "anthropic): true and false as booleans, numbers as numbers, anything "
     "else, or anything quoted, as a string"},

    {"role", "description", CFG_STRING, "", {}, {}, "role",
     "What the role is for, for an agent choosing one for a subagent"},
    {"role", "name", CFG_STRING, "", {}, {}, "role",
     "The name shown over the agent's messages in the role's sessions, "
     "instead of Agent"},
    {"role", "kind", CFG_ENUM, "work", {}, "work chat", "role",
     "What the role's sessions are: work, done until it is finished, or a "
     "chat, as in a messaging app: each message shows once it is whole, "
     "dots show while one is written, and the work between messages is "
     "left out (Messages only, turned off, shows it). In a chat the agent "
     "is told that it chats rather than that it codes, is not reminded to "
     "go on working, and is never a subagent. A built-in role is always "
     "work"},
    {"role", "prompt", CFG_STRING, "", {}, {}, "role",
     "Instructions added to the system prompt"},
    {"role", "prompt_file", CFG_STRING, "", {}, {}, "role",
     "A file of instructions added to the system prompt after prompt, read "
     "when a session starts: absolute, under ~, or relative to the file "
     "that sets it, at most 256 KiB; not from an include by URL"},
    {"role", "skills", CFG_STRING, "", {}, {}, "role",
     "Skills always loaded in the role's sessions, after [skills] load's, "
     "read left to right: NAME adds one and -NAME takes one away, as in "
     "\"-notes review\"; each one's instructions go in the system "
     "prompt, so the agent need not call for them"},
    {"role", "endpoint", CFG_STRING, "", {}, {}, "role",
     "Endpoint for the role, by default the session's, or a subagent's parent's"},
    {"role", "model", CFG_STRING, "", {}, {}, "role",
     "Model for the role, MODEL or ENDPOINT/MODEL, by default the "
     "session's, or for a subagent its parent's [model] subagent_model, "
     "else the parent's own"},
    {"role", "tools", CFG_LIST, TOOLS_DEFAULT, {}, TOOLS_DEFAULT " desktop enter_plan_mode exit_plan_mode ask_user * default",
     "role", "Tools the role may use, read left to right: * is every tool, "
     "default the built-in ones but desktop, and -NAME takes one away, "
     "as in \"default desktop\" or \"* -shell\"; a list that begins "
     "with +NAME or -NAME changes the tools the role has without one, as "
     "\"+rg\" for explore's and rg; desktop also needs "
     "[desktop] offer. Plan mode's tools and ask_user come only by name: "
     "exit_plan_mode lets you plan in the role's sessions, "
     "enter_plan_mode lets its agent ask to, and ask_user lets it ask "
     "you questions where you attend it, never as a subagent. MCP tools "
     "and commands come with a role that names no tools; one that does "
     "names them, mcp__SERVER for a server's every tool or "
     "mcp__SERVER__TOOL for one, a [command] by its NAME, or * for all"},
    {"role", "sandbox", CFG_BOOL, "", {}, {}, "role",
     "Whether commands run in the system's sandbox in the role's sessions, "
     "in place of what [sandbox] mode and the shell say: yes, or no for "
     "without it (but not under mode = required). A session begins so, and "
     "you may change it in its Permissions pane. A subagent's role never "
     "lets it out of the sandbox"},
    {"role", "network", CFG_ENUM, "", {}, "full external localhost none", "role",
     "The network that commands may use in the role's sessions, as [sandbox] "
     "network has it, in place of that one and the shell's; all but full "
     "turn the sandbox on too. A session begins so, and you may change it "
     "in its Permissions pane. A subagent's role only takes away from what "
     "its parent has. Web tools, MCP servers and commands of your own "
     "([command]) keep the whole network: tools leaves those out"},

    {"guard", "roots", CFG_PATHS, "", {}, {}, "guard",
     "More directories the file tools may use, separated by ;"},
    {"guard", "ask_timeout", CFG_SECONDS, "60", {}, {}, "guard",
     "Seconds to wait for an answer when a tool asks to leave the roots, "
     "or asks for anything else, then deny; 0 waits until answered while "
     "a window has the session open (with none, asks are denied at once); "
     "longer while the session is shared with mobile devices ([mobile] "
     "ask_timeout)"},
    {"guard", "question_timeout", CFG_SECONDS, "300", {}, {}, "guard",
     "Seconds to wait for answers to the agent's questions (ask_user), "
     "counted again whenever the user works on them, then skip them; in "
     "plan mode they wait with no limit; 0 waits until answered while a window "
     "has the session open (with none, they are skipped at once); longer while "
     "the session is shared with mobile devices ([mobile] ask_timeout)"},
    {"guard", "temp", CFG_ENUM, "allow", {}, "allow ask", "guard",
     "The system's temporary directory: allow the file tools there without "
     "asking, or ask as for any directory outside the roots"},

    {"sandbox", "mode", CFG_ENUM, "auto", {}, "off auto required", "sandbox",
     "Run the agent's commands in the system's sandbox: off, auto "
     "(default) where this system has one, or required, refusing "
     "commands where there is none. A thin remote that sets none takes "
     "it from the computers relaying its models"},
    {"sandbox", "network", CFG_ENUM, "full", {}, "full external localhost none", "sandbox",
     "The network the agent's commands may use: full (default); external, "
     "all but this computer's own servers (localhost); localhost, those "
     "alone; or none. All but full take the sandbox (external on Linux "
     "the package passt too): where commands cannot be held to it (mode = "
     "off too), they are refused. A [shell] may say otherwise for its "
     "own. A thin remote with no network of its own takes it as it takes "
     "mode"},
    {"sandbox", "writable", CFG_PATHS, "", {}, {}, "sandbox",
     "More directories that sandboxed programs may write in Build and "
     "Plan mode, separated by ;, such as a tool's cache to share with "
     "your own runs, which then trust what is there"},
    {"sandbox", "services", CFG_LIST, "", {}, "docker tmux display editors tailscale dbus windows xpc",
     "sandbox",
     "Local services that sandboxed programs may reach, hidden otherwise: "
     "docker (and colima, lima, orbstack, podman), tmux (and screen, "
     "zellij), display (X11, Wayland), editors (their remote control), "
     "tailscale (its settings, hidden once there is a [mobile] url or listen, or "
     "a paired mobile device), dbus (Linux's session bus), windows (WSL's interop: "
     "Windows programs), xpc (macOS's XPC services and Xcode's simulators, where "
     "network = full: Metal, hardware video and WebKit need them, but through "
     "them a command can run a program outside the sandbox)"},
    {"sandbox", "bwrap", CFG_PATHS, "", {}, {}, "sandbox",
     "Linux: the bubblewrap program, if not /usr/bin/bwrap; it and its "
     "folders must be root's and writable by no one else"},

    {"tools", "job_timeout", CFG_SECONDS, "1800", {}, {}, "tools",
     "Seconds a background job may run, unless the agent asks for less "
     "or more"},
    {"tools", "job_timeout_max", CFG_SECONDS, "7200", {}, {}, "tools",
     "Most seconds the agent may ask for a background job to run"},
    {"tools", "auto_resume", CFG_INT, "30", {}, {}, "tools",
     "Turns a session may start by itself in an hour, to report background "
     "jobs, or terminal commands it waited for, that ended while it was "
     "idle, or for a plugin's notice; 0 for none, -1 for no limit"},
    {"tools", "stop_grace", CFG_SECONDS, "", {}, {}, "tools",
     "Seconds between asking a command to stop (SIGTERM, or CTRL_BREAK on "
     "Windows) and killing it (default: 2, or 3 on Windows)"},
    {"tools", "shell", CFG_STRING, "auto", {}, {}, "tools",
     "The agent's shell for new sessions: auto, sh, powershell, cmd, "
     "a [shell] section by its name, or an executable, by its "
     "path (~/ the home directory) or its name on PATH. auto is a POSIX "
     "sh, or on Windows sh.exe or busybox.exe next to Prospero or on PATH, "
     "then PowerShell, then cmd. builtin, bash (builtin), was removed in "
     "0.25.0: it warns, and auto's shell runs"},
    {"tools", "shells", CFG_STRING, "", {}, {}, "tools",
     "Shells the agent may run a command in, besides the session's: "
     "[shell] sections or sh, powershell and cmd, by name, "
     "separated by blanks"},
    {"tools", "path_prepend", CFG_PATHS, "", {}, {}, "tools",
     "Directories to find programs in before PATH, separated by ;: for the "
     "agent's commands, its shell, ripgrep, and what Prospero runs itself "
     "(the editor, ssh). A GUI started from a desktop menu or the Finder "
     "has a short PATH, without a shell's additions"},
    {"tools", "path_append", CFG_PATHS, "", {}, {}, "tools",
     "Directories to find programs in after PATH, separated by ;, as for "
     "path_prepend"},
    {"tools", "use_rg", CFG_BOOL, "true", {}, {}, "tools",
     "Search with ripgrep (rg on PATH) when found, where the agent's commands "
     "are not sandboxed; else with the built-in search"},
    {"tools", "git", CFG_STRING, "", {}, {}, "tools",
     "The git that shows a session's changes (the Changes pane), by its "
     "path or its name on PATH; empty for git on PATH. The branch is read "
     "without it"},
    {"tools", "turn_budget", CFG_INT, "0", {}, {}, "tools",
     "Model requests a turn may make before it ends; 0 for no limit"},
    {"tools", "nudge", CFG_BOOL, "true", {}, {}, "tools",
     "Whether an agent that ends its turn with todo items open, or work it "
     "announced not done, is told to go on; /nudge and /nudge off say so for "
     "one session. Subagents, and sessions nobody has open, are told whatever "
     "this says"},
    {"tools", "task_budget", CFG_INT, "200", {}, {}, "tools",
     "Model requests a subagent may make before it is told to wrap up and "
     "report; it is stopped at half as many again"},
    {"tools", "mcp_lazy", CFG_BOOL, "false", {}, {}, "tools",
     "Whether MCP servers are lazy, unless their section says: started only "
     "once the agent opens one (open_mcp_server)"},
    {"tools", "assisted_by", CFG_BOOL, "true", {}, {}, "tools",
     "Whether the agent ends its git commits with an Assisted-by trailer "
     "naming the model ([model] assisted_by)"},

    {"shell", "program", CFG_STRING, "", {}, {}, "shell",
     "Its executable, by its path (~/ the home directory) or its name on "
     "PATH, or sh, powershell or cmd "
     "as [tools] shell finds them; by default the section's name. "
     "wsl runs commands in WSL's sh"},
    {"shell", "distro", CFG_STRING, "", {}, {}, "shell",
     "For program = wsl: the WSL distribution to run in, by its name as "
     "wsl -l lists it; by default the default one"},
    {"shell", "login", CFG_BOOL, "false", {}, {}, "shell",
     "Start it as a login shell: a POSIX sh with -l, so /etc/profile and "
     "~/.profile set it up; PowerShell with your profile; cmd with its "
     "AutoRun"},
    {"shell", "env.", CFG_STRING, "", {}, {}, "shell",
     "env.NAME = VALUE: an environment variable for its commands, VALUE "
     "env:VAR to take it from this one's"},
    {"shell", "path_prepend", CFG_PATHS, "", {}, {}, "shell",
     "Directories to find programs in, its own too, before [tools] "
     "path_prepend's and PATH, separated by ;. For wsl, Linux directories "
     "before its PATH"},
    {"shell", "path_append", CFG_PATHS, "", {}, {}, "shell",
     "Directories to find programs in after PATH and [tools] path_append's, "
     "separated by ;. For wsl, Linux directories after its PATH"},
    {"shell", "sandbox", CFG_BOOL, "true", {}, {}, "shell",
     "Run its commands in the system's sandbox as [sandbox] mode says; "
     "no runs them unsandboxed, for a while when the session needs it: "
     "refused under mode = required, and never one the agent may pick "
     "through [tools] shells"},
    {"shell", "network", CFG_ENUM, "", {}, "full external localhost none", "shell",
     "The network its commands may use, as [sandbox] network has it, in "
     "place of that one. The agent may not pick a shell with more "
     "through [tools] shells than the session's has"},
    {"shell", "description", CFG_STRING, "", {}, {}, "shell",
     "What the agent is told of it, after what Prospero says of its kind: "
     "what it is for, and what it has"},

    {"instructions", "files", CFG_STRING, "AGENTS.md CLAUDE.md", {}, {},
     "instructions", "File names to load from each directory, the first "
     "found in each, separated by blanks"},

    {"plan", "prompt", CFG_STRING, "", {}, {}, "plan",
     "Instructions of your own for plan mode, added to what Prospero tells "
     "the agent each time plan mode turns on, and again after a "
     "compaction while it is on, never to the system prompt; for a "
     "session's agent, not for its subagents, which only report what "
     "they find"},
    {"plan", "prompt_file", CFG_STRING, "", {}, {}, "plan",
     "A file of plan mode instructions added after prompt, read each time "
     "plan mode turns on: absolute, under ~, or relative to the file that "
     "sets it, at most 256 KiB; not from an include by URL"},

    {"skills", "enabled", CFG_BOOL, "true", {}, {}, "skills",
     "Offer skills: SKILL.md files in .claude/skills, .agents/skills, "
     ".cursor/skills and .codex/skills of the project, and in the "
     "user's own skill directories, and those plugins offer"},
    {"skills", "paths", CFG_PATHS, "", {}, {}, "skills",
     "More directories of skills, each holding NAME/SKILL.md, separated "
     "by ;, after the project's and before the user's"},
    {"skills", "hidden", CFG_STRING, "", {}, {}, "skills",
     "Names of skills for /NAME alone, kept from the agent as "
     "disable-model-invocation would, separated by blanks"},
    {"skills", "disabled", CFG_STRING, "", {}, {}, "skills",
     "Names of skills left out altogether, from the agent and from "
     "/NAME, separated by blanks; prospero is Prospero's own"},
    {"skills", "load", CFG_STRING, "", {}, {}, "skills",
     "Names of skills always loaded in every session, separated by "
     "blanks: each one's instructions go in the system prompt, so the "
     "agent need not call for them; a role's skills may take one away "
     "with -NAME. Not a plugin's, which come only as they are used"},
    {"skills", "share", CFG_STRING, "yes", {}, {}, "skills",
     "Which of your own skills (never a project's) thin remotes may use, "
     "as they relay through this computer: yes, no, or their names, "
     "separated by blanks"},

    {"memory", "enabled", CFG_BOOL, "true", {}, {}, "memory",
     "Give new sessions in a project the memory tool and the project's "
     "memory: notes the agent saves for later sessions there"},
    {"memory", "path", CFG_PATHS, "", {}, {}, "memory",
     "Directory of every project's memory, by default memory in the state "
     "directory"},

    {"worktree", "branch_prefix", CFG_STRING, "prospero/", {}, {}, "worktree",
     "What a worktree session's branch name begins with, before its own "
     "name, as prospero/ in prospero/brisk-otter"},

    {"sessions", "trash_days", CFG_INT, "30", {}, {}, "sessions",
     "Days a session deleted stays in the Trash, where it can be restored, "
     "before it is removed for good; 0 for no Trash, deleting at once"},

    {"desktop", "offer", CFG_ENUM, "all", {}, "none roles all", "desktop",
     "Which sessions get the desktop tool, where it can work (a display "
     "and a helper): none, roles whose tools list desktop, or all, "
     "sessions without a role too"},
    {"desktop", "ask", CFG_BOOL, "true", {}, {}, "desktop",
     "Ask the user before every desktop action, denying it when nobody "
     "answers in time; false lets the agent act unattended"},
    {"desktop", "ask_timeout", CFG_SECONDS, "60", {}, {}, "desktop",
     "Seconds to wait for an answer to a desktop action, then deny; 0 "
     "waits until answered while a window has the session open (with none, "
     "actions are denied at once); longer while the session is shared with "
     "mobile devices ([mobile] ask_timeout)"},

    {"web", "search", CFG_ENUM, "none", {}, "none searxng exa keenable anthropic", "web",
     "The service web_search uses: none (no web_search), searxng (an "
     "instance at url), exa (Exa's MCP endpoint, which needs no key), "
     "keenable (Keenable's search API, which needs no key), "
     "anthropic (a model of an anthropic endpoint searches, as model says), "
     "or a search kind that one of your plugins offers"},
    {"web", "url", CFG_URL, "", {}, {}, "web",
     "For searxng: the instance's URL, with json among the formats in its "
     "settings.yml (search: formats); for a plugin's kind, where its "
     "requests go in place of the URL its manifest gives"},
    {"web", "key", CFG_SECRET, "", {}, {}, "web",
     "For exa or keenable: an API key, as env:NAME or file:PATH, for "
     "more searches than the service allows without one; for a plugin's "
     "kind, the key its requests name as {{key}}"},
    {"web", "model", CFG_STRING, "", {}, {}, "web",
     "For anthropic: the model that searches, ENDPOINT/MODEL at an "
     "endpoint of kind anthropic, by default claude-haiku-5-5 at the "
     "first such endpoint"},
    {"web", "fetch", CFG_BOOL, "true", {}, {}, "web",
     "Offer web_fetch, which reads a page whose URL appeared in the "
     "conversation"},
    {"web", "ask", CFG_BOOL, "true", {}, {}, "web",
     "Ask before each search and each page read, denying it when nobody "
     "answers in time; false lets the agent search and read unattended"},
    {"web", "results", CFG_INT, "8", {}, {}, "web",
     "Results a search returns, at most 20"},
    {"web", "searches", CFG_INT, "200", {}, {}, "web",
     "Searches a session and its subagents may make while it is open"},
    {"desktop", "images", CFG_INT, "3", {}, {}, "desktop",
     "Screenshots and image files read kept in the conversation, the "
     "latest; older ones are left out of requests"},
    {"desktop", "images_slack", CFG_INT, "4", {}, {}, "desktop",
     "Images kept beyond images before older ones are left out, all at "
     "once, back to images: the prompt cache then hits between those "
     "steps; 0 leaves one out at each new image"},

    {"ui", "theme", CFG_ENUM, "system", {}, "system dark light", "ui",
     "Colors: dark, light, system to follow the operating system, or "
     "the name of a [theme NAME]"},
    {"ui", "thinking", CFG_ENUM, "fold", {}, "fold tail open hide", "ui",
     "Reasoning in the transcript: fold to a line that counts it as it "
     "streams, tail to that line with its last lines under it while it "
     "streams, open, or hide"},
    {"ui", "count", CFG_ENUM, "words", {}, "words characters", "ui",
     "What folded reasoning's line counts as it streams: words or "
     "characters"},
    {"ui", "tools", CFG_ENUM, "auto", {}, "auto tail fold open", "ui",
     "Tool output in the transcript: auto folds reads, writes, searches, todo lists, "
     "background jobs and long shell output and opens failures; tail does "
     "too, but shows a running command's last lines; fold or open every "
     "row"},
    {"ui", "tail_lines", CFG_INT, "8", {}, {}, "ui",
     "Lines a tail shows, 2 to 40: reasoning's while it streams (thinking "
     "= tail), a command's while it runs (tools = tail), or a row "
     "Ctrl+clicked"},
    {"ui", "font_size", CFG_NUMBER, "17", {}, {}, "ui",
     "Text size in pixels at 100% display scale, 8 to 40; the View "
     "menu's zoom scales it until Prospero exits"},
    {"ui", "fonts", CFG_STRING, "auto", {}, {}, "ui",
     "Fonts for what the built-in ones lack, Chinese, Japanese and Korean, "
     "separated by ; and tried in order: auto for the system's, as "
     "fontconfig (Linux), CoreText (macOS) or the user's display language "
     "(Windows) picks them, or a file, a collection's face as FILE#N "
     "(NotoSansCJK.ttc#2); none for none. Read at startup"},
    {"ui", "editor", CFG_STRING, "", {}, {}, "ui",
     "The command that opens a draft in an editor (Ctrl+G, or the compose "
     "box's menu), a plan or the configuration file, given the file as one "
     "more word; for those it must wait until the editing is done, as code "
     "--wait, subl -w or gvim -f do, and for a draft or the configuration "
     "file run a window of its own, since there is no terminal. Empty: "
     "$VISUAL, else $EDITOR, else on macOS the default text editor (open -W "
     "-n -t), which must be quit; on macOS a terminal editor named only by "
     "$VISUAL or $EDITOR gives way to it for those two. Files' Open in "
     "editor and Edit plan run a terminal editor (vim, nvim, nano, hx, "
     "emacs -nw) in a Terminal tab of the session, Approve waiting for a "
     "plan's to exit, on Linux and "
     "macOS through the login shell, which can test PROSPERO_EDIT_FILE to "
     "skip an exec tmux (on Windows found on PATH, run by cmd.exe). "
     "Another host's file (ssh, WSL, a container) opens in a Terminal tab "
     "there, with this editor only if it runs in a terminal: as written on "
     "a host of the same OS family, else by its name alone (nvim); "
     "otherwise that host's own $VISUAL or $EDITOR runs, else vi, never "
     "this computer's. An editor with a window of its own still opens a "
     "container's mounted folder or a WSL distro's file here, and an ssh "
     "remote's file here too where it reaches it by ssh itself: gvim, mvim, "
     "and vim or nvim in a terminal window of its own, through scp://; emacs "
     "and emacsclient through /ssh: (not for a Windows host); else [ui] "
     "editor_remote. An ssh remote's plan opens the same way, read again "
     "there once the editor exits. "
     "A GUI started from the Finder or a desktop menu "
     "has no shell environment: no $VISUAL, no $EDITOR, and its PATH may "
     "lack the editor, so name it in full here, or add its directory to "
     "[tools] path_prepend. On Windows its program is looked for here, by "
     "its full path or on PATH, and cmd.exe runs it by the full path found: "
     "never from the file's folder, nor by a relative path"},
    {"ui", "editor_line", CFG_STRING, "", {}, {}, "ui",
     "The command that Files' Open in editor runs, for an editor whose "
     "arguments for a line are not known: {file} the file's path, quoted "
     "already: do not put it in quotes, "
     "{line} its line, {col} its column (1 if none), as in "
     "myedit --goto {file}:{line}; with no {file}, the path goes last. "
     "Empty: [ui] editor's command, with the arguments its editor takes "
     "(code -g, zed, subl, gvim +N, emacs, JetBrains --line and others). "
     "An editor with a window of its own is not waited for; one that runs "
     "in a terminal runs in a Terminal tab, as for [ui] editor. On Linux "
     "with no editor set at all, the tab runs the login shell's $VISUAL or "
     "$EDITOR, else vi. Another host's file gets it only on a host of the "
     "same OS family, and only when it runs in a terminal; else as [ui] "
     "editor says, except that an ssh remote's file opens here in a known "
     "editor that reaches it by ssh (gvim, emacs), {file} its address"},
    {"ui", "editor_remote", CFG_STRING, "", {}, {}, "ui",
     "The command that opens an ssh remote's file here, in an editor that "
     "reaches it by ssh itself: Files' Open in editor, and Edit plan for a "
     "plan there, for which it must wait, as [ui] editor must. As [ui] "
     "editor_line: {file} the path there and {host} the remote's ssh "
     "destination as written, each quoted already: do not put them in "
     "quotes; {line} the line, {col} the column (1 if none); with no "
     "{file}, the path goes last. For example fresh ssh://{host}{file}, or "
     "gvim --remote-silent +{line} scp://{host}/{file}. Empty: the address "
     "a known editor takes (gvim, mvim, vim or nvim in a window: scp://; "
     "emacs, emacsclient: /ssh:), else a Terminal tab there. It must open "
     "a window of its own; its ssh has no terminal to ask in"},
    {"ui", "terminal", CFG_STRING, "", {}, {}, "ui",
     "The terminal that a session's Open in external terminal opens in its folder: "
     "on macOS an application's name (Terminal, iTerm, Ghostty), elsewhere "
     "a program (wt.exe, konsole, kitty), ~/ the home directory. Empty: Terminal on macOS, Windows "
     "Terminal or else a console of its own on Windows, and elsewhere "
     "$TERMINAL or the first found of ptyxis, gnome-terminal, kgx, konsole, "
     "xfce4-terminal, x-terminal-emulator, alacritty, kitty, wezterm, foot, "
     "ghostty and xterm"},
    {"ui", "mentions", CFG_BOOL, "true", {}, {}, "ui",
     "Whether @ at a word's start in the compose box opens the picker of "
     "the session's files and folders and other sessions; false leaves @ "
     "as plain text, and a message carries no mentioned sessions' ids"},
    {"ui", "spellcheck", CFG_STRING, "auto", {}, {}, "ui",
     "Spell checking in the compose box, misspelled words underlined with "
     "suggestions in its context menu: auto for the system's checker in "
     "your languages (macOS's own, Windows', or Enchant's on Linux), off "
     "for none, or languages separated by ; (en_US; fr). A word any of "
     "them knows is right. Code, paths, mentions and identifiers are "
     "never checked"},
    {"ui", "accessibility", CFG_ENUM, "auto", {}, "auto on off", "ui",
     "What assistive tools see of the window, its panes, controls and the "
     "text being edited, for dictation, voice control and screen readers: "
     "auto from when one first asks, on from the start, off for nothing. "
     "Read at startup"},
    {"ui", "notify", CFG_LIST, "allow done", {}, "allow done none", "ui",
     "Desktop notifications while you look elsewhere: allow when an "
     "ask waits for you (a permission, a plan to approve, the agent's "
     "questions), done when a session stops by itself "
     "(finished, failed or out of budget); none for neither"},
    {"ui", "keep_awake", CFG_BOOL, "false", {}, {}, "ui",
     "Whether the system is kept from sleeping for want of input while a "
     "session open in the window works; not while it waits for your answer or "
     "is paused. The display still turns off as it would. While a session is "
     "shared with mobile devices, it is kept from that either way"},

    // [theme NAME]: theme.cpp maps each color to the palette (themekeys),
    // and theme_test checks that the two lists agree
    {"theme", "base", CFG_ENUM, "dark", {}, "dark light", "theme",
     "The built-in theme it starts from, dark or light, which also picks the window frame's and the stock controls' shading; every color not set here is that theme's"},
    {"theme", "gap", CFG_COLOR, "", {}, {}, "theme", "Between docked panes"},
    {"theme", "panel", CFG_COLOR, "", {}, {}, "theme", "Panes' background, and menus'"},
    {"theme", "panel_text", CFG_COLOR, "", {}, {}, "theme", "Text in panes, menus and dialogs"},
    {"theme", "panel_dim", CFG_COLOR, "", {}, {}, "theme", "Hints and disabled text, on panel and field"},
    {"theme", "field", CFG_COLOR, "", {}, {}, "theme", "Text fields' background; unset, field_hover and field_active follow it"},
    {"theme", "field_hover", CFG_COLOR, "", {}, {}, "theme", "A field under the pointer"},
    {"theme", "field_active", CFG_COLOR, "", {}, {}, "theme", "A field being edited or pressed"},
    {"theme", "row_selected", CFG_COLOR, "", {}, {}, "theme", "A selected row, as the session shown in the sidebar"},
    {"theme", "row_hover", CFG_COLOR, "", {}, {}, "theme", "A row under the pointer"},
    {"theme", "row_pressed", CFG_COLOR, "", {}, {}, "theme", "A row pressed"},
    {"theme", "button", CFG_COLOR, "", {}, {}, "theme", "Buttons; unset, button_hover and button_pressed follow it"},
    {"theme", "button_hover", CFG_COLOR, "", {}, {}, "theme", "A button under the pointer"},
    {"theme", "button_pressed", CFG_COLOR, "", {}, {}, "theme", "A button pressed"},
    {"theme", "toggle_on", CFG_COLOR, "", {}, {}, "theme", "A toggle that is on; unset, toggle_on_hover follows it"},
    {"theme", "toggle_on_hover", CFG_COLOR, "", {}, {}, "theme", "A toggle that is on, under the pointer"},
    {"theme", "progress", CFG_COLOR, "", {}, {}, "theme", "Progress bars, under panel_text"},
    {"theme", "tab_bar", CFG_COLOR, "", {}, {}, "theme", "Behind panes' tabs"},
    {"theme", "tab_bar_focused", CFG_COLOR, "", {}, {}, "theme", "Behind the tabs of the pane with focus"},
    {"theme", "tab", CFG_COLOR, "", {}, {}, "theme", "Panes' and terminals' tabs, under panel_text"},
    {"theme", "tab_selected", CFG_COLOR, "", {}, {}, "theme", "The selected tab, under panel_text"},
    {"theme", "accent", CFG_COLOR, "", {}, {}, "theme", "Check marks, sliders, the line on the focused tab, a divider under the pointer, where a dragged pane docks"},
    {"theme", "border", CFG_COLOR, "", {}, {}, "theme", "Borders and separators"},
    {"theme", "scrollbar", CFG_COLOR, "", {}, {}, "theme", "Scrollbars; unset, scrollbar_hover and scrollbar_pressed follow it"},
    {"theme", "scrollbar_hover", CFG_COLOR, "", {}, {}, "theme", "A scrollbar under the pointer"},
    {"theme", "scrollbar_pressed", CFG_COLOR, "", {}, {}, "theme", "A scrollbar dragged"},
    {"theme", "scrollbar_track", CFG_COLOR, "", {}, {}, "theme", "Behind a scrollbar"},
    {"theme", "menu_bar", CFG_COLOR, "", {}, {}, "theme", "The menu bar, under panel_text"},
    {"theme", "text", CFG_COLOR, "", {}, {}, "theme", "The transcript's text"},
    {"theme", "text_dim", CFG_COLOR, "", {}, {}, "theme", "Headers and secondary text in the transcript"},
    {"theme", "reasoning", CFG_COLOR, "", {}, {}, "theme", "Reasoning and notes"},
    {"theme", "link", CFG_COLOR, "", {}, {}, "theme", "Links"},
    {"theme", "code", CFG_COLOR, "", {}, {}, "theme", "Code spans in Markdown"},
    {"theme", "code_block", CFG_COLOR, "", {}, {}, "theme", "Code blocks' background"},
    {"theme", "code_block_text", CFG_COLOR, "", {}, {}, "theme", "Plain text in code blocks"},
    {"theme", "table_header", CFG_COLOR, "", {}, {}, "theme", "Table header rows' background"},
    {"theme", "quote", CFG_COLOR, "", {}, {}, "theme", "A quote's bar"},
    {"theme", "rule", CFG_COLOR, "", {}, {}, "theme", "Rules, table grids and borders"},
    {"theme", "list_marker", CFG_COLOR, "", {}, {}, "theme", "List bullets and numbers"},
    {"theme", "selection", CFG_COLOR, "", {}, {}, "theme", "Selected text's background"},
    {"theme", "selection_text", CFG_COLOR, "", {}, {}, "theme", "Selected text"},
    {"theme", "user_message", CFG_COLOR, "", {}, {}, "theme", "Your messages' background"},
    {"theme", "tool_row", CFG_COLOR, "", {}, {}, "theme", "Tool rows' background"},
    {"theme", "ask_card", CFG_COLOR, "", {}, {}, "theme", "Ask cards' background"},
    {"theme", "tool_summary", CFG_COLOR, "", {}, {}, "theme", "A tool row's arguments, an ask's path"},
    {"theme", "tool_output", CFG_COLOR, "", {}, {}, "theme", "A tool's output in its row; unset, it follows code"},
    {"theme", "syntax_comment", CFG_COLOR, "", {}, {}, "theme", "Comments in code blocks"},
    {"theme", "syntax_keyword", CFG_COLOR, "", {}, {}, "theme", "Keywords in code blocks"},
    {"theme", "syntax_type", CFG_COLOR, "", {}, {}, "theme", "Types in code blocks"},
    {"theme", "syntax_string", CFG_COLOR, "", {}, {}, "theme", "Strings in code blocks"},
    {"theme", "syntax_number", CFG_COLOR, "", {}, {}, "theme", "Numbers in code blocks"},
    {"theme", "syntax_preprocessor", CFG_COLOR, "", {}, {}, "theme", "Preprocessor lines in code blocks"},
    {"theme", "syntax_variable", CFG_COLOR, "", {}, {}, "theme", "Variables in code blocks"},
    {"theme", "syntax_function", CFG_COLOR, "", {}, {}, "theme", "Function names in code blocks"},
    {"theme", "diff_inserted", CFG_COLOR, "", {}, {}, "theme", "Lines a diff adds"},
    {"theme", "diff_deleted", CFG_COLOR, "", {}, {}, "theme", "Lines a diff removes"},
    {"theme", "diff_header", CFG_COLOR, "", {}, {}, "theme", "A diff's headers"},
    {"theme", "ok", CFG_COLOR, "", {}, {}, "theme", "Succeeded and done, as text"},
    {"theme", "error", CFG_COLOR, "", {}, {}, "theme", "Failed, as text"},
    {"theme", "waiting", CFG_COLOR, "", {}, {}, "theme", "Waiting, asking and stalled, as text"},
    {"theme", "running", CFG_COLOR, "", {}, {}, "theme", "Running and streaming, as text"},
    {"theme", "alarm", CFG_COLOR, "", {}, {}, "theme", "The metrics overlay's alarm"},
    {"theme", "term_black", CFG_COLOR, "", {}, {}, "theme", "Terminal color 0, black"},
    {"theme", "term_red", CFG_COLOR, "", {}, {}, "theme", "Terminal color 1, red"},
    {"theme", "term_green", CFG_COLOR, "", {}, {}, "theme", "Terminal color 2, green"},
    {"theme", "term_yellow", CFG_COLOR, "", {}, {}, "theme", "Terminal color 3, yellow"},
    {"theme", "term_blue", CFG_COLOR, "", {}, {}, "theme", "Terminal color 4, blue"},
    {"theme", "term_magenta", CFG_COLOR, "", {}, {}, "theme", "Terminal color 5, magenta"},
    {"theme", "term_cyan", CFG_COLOR, "", {}, {}, "theme", "Terminal color 6, cyan"},
    {"theme", "term_white", CFG_COLOR, "", {}, {}, "theme", "Terminal color 7, white"},
    {"theme", "term_bright_black", CFG_COLOR, "", {}, {}, "theme", "Terminal color 8, bright black"},
    {"theme", "term_bright_red", CFG_COLOR, "", {}, {}, "theme", "Terminal color 9, bright red"},
    {"theme", "term_bright_green", CFG_COLOR, "", {}, {}, "theme", "Terminal color 10, bright green"},
    {"theme", "term_bright_yellow", CFG_COLOR, "", {}, {}, "theme", "Terminal color 11, bright yellow"},
    {"theme", "term_bright_blue", CFG_COLOR, "", {}, {}, "theme", "Terminal color 12, bright blue"},
    {"theme", "term_bright_magenta", CFG_COLOR, "", {}, {}, "theme", "Terminal color 13, bright magenta"},
    {"theme", "term_bright_cyan", CFG_COLOR, "", {}, {}, "theme", "Terminal color 14, bright cyan"},
    {"theme", "term_bright_white", CFG_COLOR, "", {}, {}, "theme", "Terminal color 15, bright white"},
    {"theme", "term_text", CFG_COLOR, "", {}, {}, "theme", "The terminal's text"},
    {"theme", "term_background", CFG_COLOR, "", {}, {}, "theme", "The terminal's background"},
    {"theme", "term_cursor", CFG_COLOR, "", {}, {}, "theme", "The terminal's cursor"},
    {"theme", "chart_1", CFG_COLOR, "", {}, {}, "theme", "A chart's first series color"},
    {"theme", "chart_2", CFG_COLOR, "", {}, {}, "theme", "A chart's second series color"},
    {"theme", "chart_3", CFG_COLOR, "", {}, {}, "theme", "A chart's third series color"},
    {"theme", "chart_4", CFG_COLOR, "", {}, {}, "theme", "A chart's fourth series color"},
    {"theme", "chart_5", CFG_COLOR, "", {}, {}, "theme", "A chart's fifth series color"},
    {"theme", "chart_6", CFG_COLOR, "", {}, {}, "theme", "A chart's sixth series color"},
    {"theme", "chart_7", CFG_COLOR, "", {}, {}, "theme", "A chart's seventh series color"},
    {"theme", "chart_8", CFG_COLOR, "", {}, {}, "theme", "A chart's eighth series color"},
    {"theme", "chart_9", CFG_COLOR, "", {}, {}, "theme", "A chart's ninth series color"},
    {"theme", "chart_10", CFG_COLOR, "", {}, {}, "theme", "A chart's tenth series color"},
    {"theme", "chart_low", CFG_COLOR, "", {}, {}, "theme", "The low end of a chart's color ramp, for a quantity"},
    {"theme", "chart_high", CFG_COLOR, "", {}, {}, "theme", "The high end of a chart's color ramp, for a quantity"},

    {"terminal", "shell", CFG_STRING, "", {}, {}, "terminal",
     "The program a terminal tab runs, with its arguments, a \"quoted\" "
     "one holding blanks, ~/ for the home directory where unquoted. "
     "Empty: the session's shell, unless it is the "
     "system's sh, else $SHELL. A POSIX shell starts as a login shell, "
     "except on Linux for this computer's sessions, whose desktop login "
     "ran the profile already"},
    {"terminal", "scrollback", CFG_INT, "10000", {}, {}, "terminal",
     "Lines of history a new terminal tab keeps above its screen, 0 to "
     "100000"},
    {"terminal", "copy_on_select", CFG_BOOL, "false", {}, {}, "terminal",
     "Whether selecting text in a terminal copies it at once, without "
     "the copy key"},
    {"terminal", "agent", CFG_BOOL, "true", {}, {}, "terminal",
     "Whether the agent may read the session's terminal tabs "
     "(read_terminal), for which the engine keeps a copy of each "
     "screen. Text typed at password prompts is hidden from it"},
    {"terminal", "integration", CFG_BOOL, "true", {}, {}, "terminal",
     "Whether a tab's zsh, bash or PowerShell runs Prospero's hooks, "
     "which mark its prompts and commands and say its folder, so that "
     "Run in Terminal knows when a tab is at its prompt, the agent hears "
     "how a command it wrote ended, and a tab keeps a record of its "
     "commands. Off, Run goes by the last key typed"},

    {"host", "idle_exit", CFG_SECONDS, "600", {}, {}, "host",
     "Seconds a host waits with no client connected, nothing running and "
     "no session shared with mobile devices, then exits"},
    {"host", "grace", CFG_SECONDS, "10800", {}, {}, "host",
     "Seconds a host keeps the place of a client whose connection broke, "
     "its records kept for when it comes back"},

    {"mobile", "url", CFG_URL, "", {}, {}, "mobile",
     "The address your mobile devices open, if it isn't the one in listen: "
     "https:// and the name that tailscale serve prints, or that of a proxy "
     "of your own. With neither url nor listen, no mobile device can connect"},
    {"mobile", "listen", CFG_STRING, "", {}, {}, "mobile",
     "For your own network, without HTTPS: this computer's address there, such "
     "as 192.168.1.20, or * for all it has. Mobile devices on that network then "
     "open http://ADDRESS:PORT. Anyone who can watch the network's traffic can "
     "read what you share and act as your device, so use it only on a network "
     "you trust"},
    {"mobile", "pairing", CFG_BOOL, "true", {}, {}, "mobile",
     "Whether a mobile device has to be paired, by scanning a code once. If not, "
     "anyone who can reach the address in listen can read and steer the sessions "
     "you share, with no check at all. With * that includes everyone on a VPN "
     "that this computer is on. What comes by way of this computer itself, such as "
     "through Tailscale's serve or a proxy that runs here, has to be paired "
     "still. A proxy on another computer lets in everyone who can reach it"},
    {"mobile", "steer", CFG_ENUM, "sandboxed", {}, "sandboxed any", "mobile",
     "Which shared sessions a mobile device may steer. sandboxed: those whose "
     "commands the sandbox holds, and it may allow only what they could do "
     "without asking. any: all of them, in Bypass mode too, and it may allow "
     "whatever you may at the computer, so whoever has the device can do "
     "anything on this computer that you can. With pairing off, so can anyone "
     "who reaches the address in listen. Meant for a Prospero that runs in a "
     "sandbox of your own"},
    {"mobile", "port", CFG_INT, "8731", {}, {}, "mobile",
     "The port at which Prospero takes the devices' requests: on this computer "
     "itself (127.0.0.1 and ::1), and at the address in listen. Once mobile "
     "devices are set up, Prospero keeps the port for as long as it runs, so "
     "that no other program can get what they send"},
    {"mobile", "ask_timeout", CFG_SECONDS, "600", {}, {}, "mobile",
     "Seconds that what the agent asks in a shared session waits at least, as "
     "you may have to get to your mobile device first; then it is denied, or a "
     "question skipped, and the agent goes on. A longer timeout of the ask's own "
     "([guard], [desktop]) counts instead. 0 waits until answered, or until "
     "sharing ends"},

    {"remote", "ssh", CFG_STRING, "", {}, {}, "remote",
     "Where ssh reaches the machine: [user@]host, with :PORT for another port "
     "([ADDR]:PORT for IPv6), or a Host of ~/.ssh/config"},
    {"remote", "wsl", CFG_STRING, "", {}, {}, "remote",
     "Instead of ssh, a WSL distro on this Windows machine, by its name as "
     "wsl --list shows it, reached through wsl.exe"},
    {"remote", "exec", CFG_STRING, "", {}, {}, "remote",
     "Instead of ssh, a command that runs another on the machine, run here "
     "without a shell (quote a word with spaces): docker exec -i NAME, say, "
     "for a container that is already running, or podman, incus or kubectl "
     "the same way. The machine needs /bin/sh"},
    {"remote", "path", CFG_STRING, "prospero", {}, {}, "remote",
     "The prospero executable there, a path or a name on its PATH; unset, "
     "the engine prospero deploy put there, else prospero"},
    {"remote", "state", CFG_STRING, "", {}, {}, "remote",
     "The state directory there, by default its own"},
    {"remote", "config", CFG_STRING, "", {}, {}, "remote",
     "The configuration file there, by default its own"},
    {"remote", "deploy", CFG_ENUM, "auto", {}, "ask auto", "remote",
     "When the machine has no engine, or one of another protocol: deploy "
     "this version's engine there as connecting (auto), or ask, where the "
     "Hosts pane offers Deploy engine once connecting fails"},
    {"remote", "list", CFG_ENUM, "always", {}, "always connected", "remote",
     "When the session list shows the host: always, or connected, which "
     "keeps it out of the list while it is disconnected"},
    {"remote", "subagents", CFG_BOOL, "true", {}, {}, "remote",
     "Whether this machine's agents may start subagents there (the task "
     "tool's host), as their shell may run ssh, wsl.exe or the exec "
     "command; an installed WSL distro is such a host too, unless its "
     "section says no"},

    {"container", "runtime", CFG_STRING, "auto", {}, {}, "container",
     "The container runtime: auto (docker if found, else podman), docker, "
     "podman, or its program's path"},
    {"container", "network", CFG_BOOL, "false", {}, {}, "container",
     "Whether a new container session has network access, as New session's "
     "box starts; off, it has none (--network none), and its model calls "
     "still go through this computer"},
    {"container", "cpus", CFG_STRING, "", {}, {}, "container",
     "CPUs a container may use (--cpus), by default as many as the runtime "
     "gives it"},
    {"container", "memory", CFG_STRING, "", {}, {}, "container",
     "Memory a container may use (--memory), as 4g, by default as much as "
     "the runtime gives it"},
    {"container", "args", CFG_STRING, "", {}, {}, "container",
     "More arguments to the runtime's create, split at blanks with '...' or "
     "\"...\" quoting: --cap-add=SYS_PTRACE, say"},
    {"container", "images", CFG_STRING, "", {}, {}, "container",
     "Images New session offers first, by name, separated by blanks or "
     "commas: debian:12, ubuntu:24.04. An agent may start a subagent in a "
     "container of one of these without asking"},
    {"container", "list", CFG_ENUM, "always", {}, "always never", "container",
     "Whether the session list shows the container runtime when one is "
     "installed: always, or never"},
    {"container", "subagents", CFG_BOOL, "true", {}, {}, "container",
     "Whether agents may start subagents in containers of their own (the "
     "task tool's image), each removed when its subagent ends; an image "
     "not in images, or one with network access, is asked about"},

    {"mcp", "command", CFG_STRING, "", {}, {}, "mcp",
     "The server's program and its arguments, run without a shell (quote "
     "words with blanks in them; ~/ starts a program in the home "
     "directory), speaking MCP on its standard input and "
     "output"},
    {"mcp", "url", CFG_STRING, "", {}, {}, "mcp",
     "Instead of a command, the URL of a server that speaks MCP over HTTP "
     "(Streamable HTTP)"},
    {"mcp", "header.", CFG_STRING, "", {}, {}, "mcp",
     "header.NAME = VALUE: a header for a url's requests, VALUE env:VAR to "
     "take it from the environment"},
    {"mcp", "token", CFG_SECRET, "", {}, {}, "mcp",
     "A url's bearer token, as env:NAME or file:PATH, for servers that "
     "take one in place of signing in"},
    {"mcp", "client_id", CFG_STRING, "", {}, {}, "mcp",
     "Signing in to a url: the OAuth client to sign in as, for servers that "
     "do not register clients themselves"},
    {"mcp", "client_name", CFG_STRING, "", {}, {}, "mcp",
     "Signing in: the name Prospero registers as a client under, by "
     "default Prospero, for servers that admit clients by name"},
    {"mcp", "client_secret", CFG_SECRET, "", {}, {}, "mcp",
     "That client's secret, as env:NAME or file:PATH, if it has one"},
    {"mcp", "redirect_uri", CFG_STRING, "", {}, {}, "mcp",
     "Signing in: where the browser comes back, http://127.0.0.1:PORT/PATH "
     "or http://localhost:PORT/PATH, for a client_id registered with that "
     "one; by default a port the system picks, and /callback"},
    {"mcp", "scope", CFG_STRING, "", {}, {}, "mcp",
     "Signing in: the scopes to ask for, separated by blanks, by default "
     "those the server names"},
    {"mcp", "cwd", CFG_STRING, "", {}, {}, "mcp",
     "Where the command runs, by default the session's folder"},
    {"mcp", "env.", CFG_STRING, "", {}, {}, "mcp",
     "env.NAME = VALUE: an environment variable for the command, VALUE "
     "env:VAR to take it from this one's"},
    {"mcp", "trust", CFG_BOOL, "false", {}, {}, "mcp",
     "Let the agent use the server's tools without asking first"},
    {"mcp", "tools", CFG_STRING, "", {}, {}, "mcp",
     "The server's tools sessions get, by its names for them, read left "
     "to right: a name keeps a tool and -NAME leaves one out, and a list "
     "that begins with -NAME starts from all of them, as in \"-delete\"; "
     "by default all"},
    {"mcp", "enabled", CFG_BOOL, "true", {}, {}, "mcp",
     "Offer the server's tools to new sessions"},
    {"mcp", "startup_timeout", CFG_SECONDS, "30", {}, {}, "mcp",
     "Seconds a server may take to start and list its tools, which a "
     "session's first request waits for"},
    {"mcp", "timeout", CFG_SECONDS, "600", {}, {}, "mcp",
     "Seconds a tool call may take"},
    {"mcp", "lazy", CFG_BOOL, "", {}, {}, "mcp",
     "Start the server only once the agent opens it (open_mcp_server), "
     "from a list of such servers in its prompt, so that its tools cost "
     "nothing until then; empty for [tools] mcp_lazy"},
    {"mcp", "description", CFG_STRING, "", {}, {}, "mcp",
     "What the server is for, one line, which the agent reads in its list "
     "of servers to open (lazy)"},
    {"mcp", "remote", CFG_BOOL, "true", {}, {}, "mcp",
     "Whether the engines this computer serves that have no endpoint of "
     "their own (a container's, or a WSL or SSH host's) may use it too: "
     "their calls come here, and it runs here, as for this computer's "
     "own sessions"},

    {"command", "program", CFG_STRING, "", {}, {}, "command",
     "Its executable: a name found on PATH, or an absolute path (~/ the "
     "home directory); by default the section's name. A program in a "
     "directory the agent may write to is refused, and PATH directories "
     "there are skipped. On Windows a .exe or .com: a name without an "
     "extension takes .exe, else .com"},
    {"command", "description", CFG_STRING, "", {}, {}, "command",
     "What the agent is told the command is for, before its usage lines"},
    {"command", "usage", CFG_STRING, "", {}, {}, "command",
     "A usage line, as a man page's synopsis: NAME [-ab] [-m <n:int>] "
     "<file:read>...; <x:read> and <x:write> are paths the guard checks, "
     "<x:int> a whole number, and {words} are passed but not shown"},
    {"command", "usage.", CFG_STRING, "", {}, {}, "command",
     "usage.NAME = another form, tried in file order, and the first that "
     "matches runs; NAME only tells the forms apart"},
    {"command", "readonly", CFG_BOOL, "", {}, {}, "command",
     "Whether it changes nothing, so plan mode runs it: by default a "
     "command whose usage lines have no write placeholder and no any "
     "placeholder. yes lets plan mode run its any forms (your word for it, "
     "unchecked); no keeps it out of plan mode altogether"},
    {"command", "timeout", CFG_SECONDS, "120", {}, {}, "command",
     "Seconds a call may run: then it becomes a background job where the "
     "session has the job tools, and is killed where it has not"},
    {"command", "offer", CFG_ENUM, "all", {}, "roles all", "command",
     "Which sessions get it: all that their role allows it, or roles, "
     "those alone whose role names it in its tools (+NAME; * is not "
     "enough), which their subagents don't take from them"},

    {"plugin", "path", CFG_STRING, "", {}, {}, "plugin",
     "Its module, a .wasm file: an absolute path, ~/ the home directory, "
     "or relative to this file; by default plugins/NAME.wasm beside "
     "prospero.ini. Replacing the file reloads the plugin"},
    {"plugin", "enabled", CFG_BOOL, "true", {}, {}, "plugin",
     "Whether it runs. A plugin that fails to load asks about the calls "
     "it would judge, so turn it off here to run them unjudged"},
    {"plugin", "offer", CFG_ENUM, "all", {}, "roles all", "plugin",
     "Which sessions get the tools it offers the agent: all that their "
     "role allows them, or roles, those alone whose role names them in "
     "its tools (+NAME; * is not enough), which their subagents don't "
     "take from them. A skill that brings tools goes with them. It judges "
     "calls and takes records in every session"},
    {"plugin", "setting.", CFG_STRING, "", {}, {}, "plugin",
     "setting.NAME = a value the plugin reads (its config at init): "
     "what each means is the plugin's own"},
    {"plugin", "fuel", CFG_NUMBER, "10", {}, {}, "plugin",
     "Millions of fuel units for each call, a unit about one WebAssembly "
     "instruction: a call that spends them all fails, and a judgment that "
     "fails asks the user. Initializing gets ten times as much. A recent "
     "desktop computer runs about a billion a second (1000 M took 0.4 s "
     "on an Apple M4, 1.3 s under Linux there), so 10 is a few "
     "milliseconds. The Plugins pane shows what a plugin's calls spend. "
     "A plugin may come with a default of its own"},
    {"plugin", "timeout", CFG_SECONDS, "10", {}, {}, "plugin",
     "Seconds a call into it may take, ten times as long to initialize: "
     "then a call it judges is asked about, as when the plugin fails, and "
     "its call is cancelled. A plugin may come with a default of its own"},
    {"plugin", "read", CFG_PATHS, "", {}, {}, "plugin",
     "Folders it may read, besides its own, separated by ;"},
    {"plugin", "write", CFG_PATHS, "", {}, {}, "plugin",
     "Folders it may read and change, besides its own, separated by ;"},
    {"plugin", "memory", CFG_INT, sizeof(void *)==8 ? Str("256") : Str("64"),
     {}, {}, "plugin",
     "Megabytes of memory it may grow to, at most 4096. A 32-bit engine, "
     "as the Windows XP one, sets them all aside at once, out of 2 GB for "
     "everything it does, so there the default is 64 and the most 512. "
     "A plugin may come with a default of its own"},
    {"plugin", "tool_timeout", CFG_SECONDS, "120", {}, {}, "plugin",
     "Seconds a call of a tool it offers may run, or that of a skill's "
     "text take: then the call is cancelled, and the model told so. A "
     "plugin that works by itself does so in calls of as many at most, "
     "one after another. It may come with a default of its own"},
    {"plugin", "remote", CFG_BOOL, "true", {}, {}, "plugin",
     "Whether the engines this computer serves that have no endpoint of "
     "their own (a container's, or a WSL or SSH host's) run it too, on "
     "their sessions: its module goes to them, without its secrets, and "
     "its requests come back here to go out, to the hosts it declares alone"},
};

// Value judgments
enum : i32 {
    CFG_OK,
    CFG_ODD,  // used, with a warning
    CFG_BAD,  // ignored for the default, with an error
};

enum : i64 {
    CFG_POLL      = 1000000,      // os_ticks between checks for changed files
    CFG_FETCHTIME = 30*1000000,   // os_ticks a fetch may take, redirects too
    CFG_REFRESH   = 600*1000000,  // os_ticks between refreshes, by default
    CFG_GRACE     = 2*1000000,    // os_ticks for a cancelled fetch to end
    CFG_SECTIONSMAX = 4096,       // a module's sections looked through
    CFG_MANIFESTMAX = 1 << 16,    // a manifest's bytes
    CFG_PLUGHOSTLEN = 256,        // one of its hosts'
    CFG_PLUGHOSTS   = 64,         // the hosts it may declare, urls' too
    CFG_WASMMAX     = 16 << 20,   // a module's bytes, as plugins load them
    CFG_EXPORTSMAX  = 1 << 20,    // an export section's bytes looked through
};

enum {
    CFG_FETCHMAX  = 1 << 20,  // bytes of a fetched include
    CFG_CONNECTMS = 10000,
    CFG_REDIRECTS = 5,
    CFG_FETCHES   = 4,        // fetches at once
    CFG_PLUGTOOLS = 64,       // tools a plugin's manifest may offer
    CFG_TOOLDESC  = 2048,     // bytes of a tool's description, at most
    CFG_PLUGSKILLS = 64,      // skills a plugin's manifest may offer
};

// How a Config may use the network for URL includes.
enum : i32 {
    CFG_NETNONE,  // never: cached copies only
    CFG_NETWAIT,  // at startup: fetch what has no copy, and wait for it
    CFG_NETLIVE,  // in the engine: fetch in the background, and refresh
    CFG_NETLATER, // at startup: cached copies only, then as CFG_NETLIVE
};

struct CfgSlot;

// A URL included in some load, kept for the Config's lifetime.
struct CfgUrl {
    CfgUrl  *next;
    Str      url;        // canonical (iniurlclean)
    CfgSlot *slot;       // its fetch under way, or null
    i64      seen;       // the rev of the latest load that included it
    i64      attempted;  // os_ticks when its latest fetch started
    i64      failedat;   // os_time of its latest fetch, if that failed
    i64      fetched;    // os_time of the copy in use, 0 if none
    Str      want;       // the pin in the latest load, or null
    Str      pin;        // the pin its latest fetch checked, or null
    Str      sha;        // SHA-256 of its cached copy, or null
    b32      tried;      // a fetch started since the Config was made
    b32      due;        // to fetch when a slot is free
    b32      cached;     // the latest load used a cached copy
    b32      pinbad;     // its latest fetch failed its pin
    iz       errlen;
    u8       err[240];   // why its latest fetch failed, if it did
};

// A fetch under way, which may follow redirects.
struct CfgSlot {
    CfgUrl *u;           // null when free
    Http   *http;        // null if the request could not start
    u64     id;
    i64     began;       // os_ticks
    i64     deadline;    // os_ticks: cancelled then
    i64     cutoff;      // os_ticks it ran until cancelled, 0 if not
    i32     redirects;
    i32     status;
    Str     pin;         // to check, in pinbuf
    u8      pinbuf[64];
    Str     at;          // the URL requested, after redirects, in atbuf
    u8      atbuf[2048];
    Str     oldetag;     // validators of the cached copy, if usable
    u8      oldetagbuf[256];
    Str     oldmod;
    u8      oldmodbuf[64];
    Str     etag;        // the response's validators
    u8      etagbuf[256];
    Str     mod;
    u8      modbuf[64];
    Str     location;    // a redirect's, in locbuf; null if missing or long
    u8      locbuf[2048];
    Str     err;         // why the request could not start, in errbuf
    u8      errbuf[256];
    u8     *body;        // CFG_FETCHMAX bytes
    iz      len;
};

struct CfgLayer {
    Str name;  // as diagnostics name it
    Str text;
};

// A setting a plugin's manifest declares, written setting.KEY.
struct CfgPlugSet {
    Str        key;      // setting.KEY
    Str        type;     // string, bool, int, number, enum, paths, secret or url
    Str        dflt;
    Str        desc;
    Slice<Str> choices;  // an enum's
};

// A search kind a plugin's manifest offers ([web] search = KIND).
struct CfgSearch {
    Str  kind;
    Str  label;   // as the service is named, the kind's own without one
    Str  url;     // the default, which [web] url replaces; null for none
    b32  key;     // its requests may name {{key}}, [web] key
};

// A tool a plugin's manifest offers the agent.
struct CfgPlugTool {
    Str name;
    Str desc;    // cleaned, CFG_TOOLDESC bytes at most
    Str params;  // its parameters' JSON Schema, as JSON; null for none
    b32 ro;      // "readonly": plan mode may run it
};

// A skill a plugin's manifest offers the agent, whose text its module
// gives (prospero_skill).
struct CfgPlugSkill {
    Str        name;
    Str        desc;    // one line, cleaned, SKILL_DESC bytes at most
    Slice<Str> tools;   // the manifest's tools held back until it is loaded
    b32        hidden;  // the user's alone, as /NAME
    b32        off;     // a delivered plugin's, disabled on its computer
};

// The limits a plugin's manifest may give defaults for, in "limits", by
// their [plugin NAME] keys.
static Str const cfgpluglimits[] = {"fuel", "memory", "timeout", "tool_timeout"};

// A plugin a connected computer delivers to this thin engine, as its
// offer has it (relay.cpp): its section there, but for its secrets'
// values, and its module's hash, by which the engine fetches and keeps
// it, at path.
struct CfgGift {
    Str        name;
    Str        from;       // the computer's name
    i64        peer;       // and its number, for the fetch and HTTP
    Str        path;       // where the engine keeps the module
    Str        sha;        // the module's SHA-256, 64 hex digits
    i64        size;       // and its bytes
    Str        manifest;   // its text, null for none
    b32        judge;      // the module exports prospero_on_tool_call
    b32        observe;    // and prospero_on_record
    Str        problem;    // why the computer can't deliver it, if so
    Str        config;     // init's config, a JSON object of strings
    Slice<Str> secrets;    // its secret settings set there, by name
    i64        fuel;       // as plugread has them there
    i64        timeout;
    i64        tooltimeout;
    i64        memory;     // but 0 where it isn't set there
    Slice<Str> hosts;
    b32        net;        // its requests may go out there
    b32        named;      // its tools are for roles that name them
    Slice<Str> skoff;      // its skills [skills] turns off there, by name
    Slice<Str> skhidden;   // and those it makes the user's alone
    i64        since;      // the relay's seq of the offer first naming it
};

// A plugin's module: a [plugin NAME]'s of the user's file, one in the
// plugins folder that no section names (found), or one a computer
// delivers (gift), with what its manifest says of it, read without
// running it.
struct CfgPlug {
    Str               name;
    Str               path;
    b32               found;
    CfgGift          *gift;      // a delivered one's, in the load's arena
    Str               desc;      // the manifest's description
    Str               version;
    Slice<CfgPlugSet> settings;
    Slice<CfgSearch>  searches;
    Str               searchbad; // what of its searches is ignored, if any
    Slice<CfgPlugTool> tools;
    Str               toolbad;   // what of its tools is ignored, if any
    Slice<CfgPlugSkill> skills;
    Str               skillbad;  // what of its skills is ignored, if any
    Slice<Str>        hosts;     // the hosts its manifest names
    Str               hostbad;   // the first of those that is ignored, if any
    Str               limits[countof(cfgpluglimits)];  // its manifest's, as
                                 //   the keys take them, null for none
    Str               limitbad;  // the first of those that is ignored, if any
    Slice<Str>        reach;     // an own one's, all that its requests may
                                 //   reach from elsewhere (cfgplugreach)
    Str               problem;   // why its manifest is unread, if so
    Stat              read;      // its file as it was when read
    b32               judge;     // the handlers it exports: judging calls,
    b32               observe;   //   taking records, and its own work's
    b32               service;   //   (a delivered one's isn't known)

    // An own one that thin engines get too ([plugin] remote): its
    // module's hash, size and manifest, null sha if it can't be read
    Str               sha;
    i64               size;
    Str               manifest;
};

// Whether a plugin is a [plugin NAME] of the user's own file.
static b32 cfgplugown(CfgPlug *p)
{
    return !p->found && !p->gift;
}

struct Config {
    Os         *os;
    Str         path;        // the user's file, normalized; null if none
    b32         seed;        // the default location: none is empty, and
                             // the first save starts it from the seed
    Region     *regions[2];  // loads alternate between these
    i32         cur;
    Ini        *ini;         // the current load, never null
    IniFile    *user;        // the user's file in ini, null if unread
    Slice<Str>  watch;       // the files whose stamps make the fingerprint
    Slice<Str>  keys;        // file:PATH secrets' files, stamped too (#84)
    u64         stamp;       // fingerprint at the last load, 0 to reload
    i64         polled;      // os_ticks of the last check
    i64         rev;         // loads so far

    // URL includes
    Str         cache;       // <state>/includes, null for none
    i32         net;         // CFG_NETNONE, CFG_NETWAIT or CFG_NETLIVE
    Mailbox    *mbox;        // for the fetches' records
    Region     *keepregion;  // backs keep
    Arena       keep;        // URLs and slots, for the Config's lifetime
    CfgUrl     *urls;        // in order of first inclusion
    CfgUrl     *lasturl;
    CfgSlot    *slots;       // CFG_FETCHES, made with the first fetch
    u64         nextid;
    i64         every;       // os_ticks between refreshes while live
    i64         waitby;      // os_ticks: no fetch at startup goes past it
    i64         loading;     // the rev of the load under way

    // A thin engine's relay layer (relay.cpp): the offers of connected
    // computers, each INI text, oldest first, read before the user's
    // file while that, with its includes, defines no endpoint of its own
    Slice<CfgLayer> layers;  // set by the engine, which keeps the text
    b32         thin;        // the last load defined no endpoint but these

    // Plugins' modules: the [plugin NAME] sections' of the user's file,
    // those its computers deliver while it is thin, then those in the
    // plugins folder beside it that none names
    Str           plugdir;   // that folder, null without a file of one's own
    Slice<CfgPlug> plugs;
    Slice<Str>    stamped;   // the folder and its found modules: stamped too
    Slice<CfgGift> gifts;    // set by the engine, as layers, one per name
};


// Schema

static CfgKind *cfgkind(Str kind)
{
    for (iz i = 0; i < countof(cfgkinds); i++) {
        if (cfgkinds[i].kind == kind) {
            return &cfgkinds[i];
        }
    }
    return 0;
}

static b32 cfgfamily(CfgKey *k)
{
    return k->key.len && k->key[k->key.len-1]=='.';
}

// A kind of section as the settings window's page list names it: the top level is
// Defaults, [ui] Interface, and others their own, capitalized, and with
// plural for a group of named ones.
static Str cfgkindlabel(Arena *a, Str kind, b32 plural)
{
    if (!kind.len) {
        return "Defaults";
    } else if (kind=="ui" && !plural) {
        return "Interface";
    } else if (kind == "mcp") {
        return plural ? Str("MCP servers") : Str("MCP server");
    } else if (kind == "mobile") {
        return "Mobile";
    } else if (kind == "sessions") {
        return "Sessions";  // already plural
    }
    Buf b(a, kind.len + 2);
    putbyte(&b, kind[0]>='a' && kind[0]<='z' ? (u8)(kind[0] - 'a' + 'A') : kind[0]);
    print(&b, cuthead(kind, 1));
    print(&b, plural ? Str("s") : Str(""));
    return finish(&b);
}

// A key's schema entry, a family's for a key with its prefix.
static CfgKey *cfgkey(Str kind, Str key)
{
    for (iz i = 0; i < countof(cfgschema); i++) {
        CfgKey *k = &cfgschema[i];
        if (k->kind==kind &&
                (k->key==key || (cfgfamily(k) && startswith(key, k->key)))) {
            return k;
        }
    }
    return 0;
}

// The name of a template.NAME key, or null if it is not one or NAME is
// no identifier, which no template could read.
static Str cfgtemplatename(Str key)
{
    if (!startswith(key, "template.")) {
        return {};
    }
    Str name = cuthead(key, 9);
    if (!name.len || digit(name[0])) {
        return {};
    }
    for (iz i = 0; i < name.len; i++) {
        if (!alnum(name[i]) && name[i]!='_') {
            return {};
        }
    }
    return name;
}

// Whether s is a number as JSON writes it.
static b32 cfgjsonnumber(Str s)
{
    iz i = s.len && s[0]=='-';
    if (i==s.len || !digit(s[i])) {
        return 0;
    } else if (s[i++]=='0' && i<s.len && digit(s[i])) {
        return 0;  // leading zeros
    }
    for (; i<s.len && digit(s[i]); i++) {}
    if (i<s.len && s[i]=='.') {
        iz j = ++i;
        for (; i<s.len && digit(s[i]); i++) {}
        if (i == j) return 0;
    }
    if (i<s.len && (s[i]=='e' || s[i]=='E')) {
        i++;
        i += i<s.len && (s[i]=='+' || s[i]=='-');
        iz j = i;
        for (; i<s.len && digit(s[i]); i++) {}
        if (i == j) return 0;
    }
    return i == s.len;
}

// Whether a definition's value was written quoted.
static b32 cfgquoted(IniEntry *e)
{
    IniLine *l = e->line;
    return l->valbeg<l->valend && l->raw[l->valbeg]=='"';
}

// A template argument's value as JSON: true and false are booleans, a
// number is a number, and anything else, or anything quoted, a string.
static void putcfgtemplate(JsonOut *w, Str v, b32 quoted)
{
    if (quoted) {
        putstr(w, v);
    } else if (v=="true" || v=="false") {
        putbool(w, v=="true");
    } else if (cfgjsonnumber(v)) {
        putraw(w, v);
    } else {
        putstr(w, v);
    }
}

// The next word of a list, separated by blanks or commas. Advances *s.
static Str cfgnextword(Str *s)
{
    iz i = 0;
    for (; i<s->len && (whitespace((*s)[i]) || (*s)[i]==','); i++) {}
    iz j = i;
    for (; j<s->len && !whitespace((*s)[j]) && (*s)[j]!=','; j++) {}
    Str w = span(s->data+i, s->data+j);
    *s = cuthead(*s, j);
    return w;
}

// A list's word as its choices have it: "-NAME", which takes NAME away
// (as a role's tools may), and "+NAME", which adds it, are NAME.
static Str cfglistword(Str w)
{
    return w.len>1 && (w[0]=='-' || w[0]=='+') ? cuthead(w, 1) : w;
}

static b32 cfghasword(Str words, Str w)
{
    for (Str rest = words; rest.len;) {
        if (cfgnextword(&rest) == w) {
            return 1;
        }
    }
    return 0;
}

// 1 for true, 0 for false, -1 for neither.
// Seconds as configured: a number of them, fractions allowed, or a time
// in units, "90s", "15m", "1h30m", "1.5h" or "2d", each unit at most
// once and the larger first (#59). Settings keeps the text as typed.
static Float parsesecs(Str s)
{
    static u8  const units[] = {'d', 'h', 'm', 's'};
    static f64 const sizes[] = {86400, 3600, 60, 1};
    Float plain = parsefloat(s);
    if (plain.ok || !s.len) {
        return plain;
    }
    Float r    = {};
    i32   next = 0;
    for (iz i = 0; i < s.len;) {
        iz j = i;
        for (; j<s.len && (digit(s[j]) || s[j]=='.'); j++) {}
        Float f = parsefloat(cuthead(takehead(s, j), i));
        if (!f.ok || j==s.len) {
            return {};
        }
        i32 u = next;
        for (; u<countof(units) && units[u]!=s[j]; u++) {}
        if (u == countof(units)) {
            return {};
        }
        r.val += f.val * sizes[u];
        next   = u + 1;
        i      = j + 1;
    }
    r.ok = 1;
    return r;
}

// Seconds as parsesecs reads them, written as a plain number, for a
// reader that may know only numbers: another computer's engine, an
// older one perhaps (relayofferput). Unreadable is left as it is.
static Str secsplain(Arena *a, Str v)
{
    Float f = parsefloat(v);
    if (f.ok || !(f = parsesecs(v)).ok) {
        return v;
    }
    Buf b(a, 24);
    if (f.val == (f64)(i64)f.val) {
        print(&b, (i64)f.val);
    } else {
        printfloat(&b, f.val, 3);
    }
    return finish(&b);
}

static i32 cfgbool(Str v)
{
    static Str const yes[] = {"true", "yes", "on", "1"};
    static Str const no[]  = {"false", "no", "off", "0"};
    for (iz i = 0; i < countof(yes); i++) {
        if (equalfold(v, yes[i])) return 1;
        if (equalfold(v, no[i]))  return 0;
    }
    return -1;
}

static b32 cfgenvname(Str s)
{
    if (!s.len || digit(s[0])) {
        return 0;
    }
    for (iz i = 0; i < s.len; i++) {
        if (!alnum(s[i]) && s[i]!='_') {
            return 0;
        }
    }
    return 1;
}

// effort_as: reasoning_effort, reasoning.effort, none or template.NAME.
static b32 cfgeffortas(Str v)
{
    return v=="reasoning_effort" || v=="reasoning.effort" || v=="none" ||
           cfgtemplatename(v).len;
}

// effort_map: EFFORT:VALUE words, each EFFORT one of effort's choices.
static b32 cfgeffortmap(Str v)
{
    for (Cut c = {{}, v, 1}; c.ok;) {
        c = cut(c.tail, ' ');
        Str w = trim(c.head);
        if (!w.len) {
            continue;
        }
        Cut kv = cut(w, ':');
        if (!kv.ok || !kv.tail.len ||
                !cfghasword("none minimal low medium high xhigh max", kv.head)) {
            return 0;
        }
    }
    return 1;
}

// The asks' timeouts, which may be 0: no deadline, waiting until the
// user answers, while anyone attends the session to.
static b32 cfgwaitkey(CfgKey *k)
{
    return (k->kind=="guard" && (k->key=="ask_timeout" || k->key=="question_timeout")) ||
           ((k->kind=="desktop" || k->kind=="mobile") && k->key=="ask_timeout");
}

static b32 cfgtilde(Str p)
{
    return p=="~" || startswith(p, "~/") || startswith(p, "~\\");
}

// Whether a value, trimmed, chooses a program for this machine to run,
// which only the user's own file may: where programs are found ([tools]
// path_prepend and path_append), a shell by its path or name rather than
// a keyword, git, or the editor's or the terminal's command.
static b32 cfgruns(CfgKey *k, Str v)
{
    if (k->kind == "tools") {
        return k->key=="path_prepend" || k->key=="path_append" ||
               k->key=="shells" || k->key=="git" ||
               (k->key=="shell" && !cfghasword("auto sh powershell cmd builtin", v) &&
                trim(v)!="bash (builtin)" &&
                !builtinkw(trim(v)) && (HOST_WINDOWS || v!="bash"));
    }
    return (k->kind=="ui" && (k->key=="editor" || k->key=="editor_line" ||
                              k->key=="editor_remote" || k->key=="terminal")) ||
           (k->kind=="terminal" && k->key=="shell");
}

// Whether only the user's own file may give a key a value: what runs on
// the user's machines, and where, what may use the screen, and what the
// agent may do unasked. An included file may define an MCP server by its
// url, but not one that runs a command, nor trust its tools, and may set
// up [web], but not searches and reads without asking. A [command] is
// the user's alone, its usage too: an included usage.NAME would widen
// what the agent may run. So is [sandbox], which confines its commands,
// and an included role may only confine them more (rolepicks).
static b32 cfgownonly(CfgKey *k, Str v)
{
    v = trim(v);
    if (k->kind == "mcp") {
        return k->key=="command" || k->key=="cwd" || k->key=="env." ||
               (k->key=="trust" && cfgbool(v)==1);
    } else if (k->kind == "web") {
        return k->key=="ask" && cfgbool(v)==0;
    } else if (k->kind == "role") {
        return (k->key=="sandbox" && cfgbool(v)==0) || (k->key=="network" && v=="full");
    }
    return k->kind=="remote" || k->kind=="desktop" || k->kind=="shell" ||
           k->kind=="container" || k->kind=="command" || k->kind=="sandbox" ||
           k->kind=="plugin" || k->kind=="mobile" || cfgruns(k, v);
}

// Whether a [command]'s program is one the engine can look for: a name
// found on PATH, else a path that is absolute or under ~. A relative
// path would depend on the session's folder, which the agent may write.
// On Windows a .exe or .com, or a name with no extension (cfgexebad).
static b32 cfgexebad(Str v);

static b32 cfgprogram(Str v)
{
    b32 sep = 0;
    for (iz i = 0; i < v.len; i++) {
        sep |= issep(v[i], HOST_WINDOWS);
    }
    return (!sep || iniroot(v) || cfgtilde(v)) && !cfgexebad(v);
}

// Whether a program is one Windows runs as a command would not: one
// with an extension but .exe or .com, or a path with none (cmdexe).
static b32 cfgexebad(Str v)
{
    b32 sep = 0;
    for (iz i = 0; i < v.len; i++) {
        sep |= issep(v[i], HOST_WINDOWS);
    }
    i32 exe = HOST_WINDOWS ? cmdexe(v) : CMDEXE_OK;
    return exe==CMDEXE_BAD || (sep && exe==CMDEXE_NONE);
}

// A role's tools may name MCP tools: mcp__SERVER, or mcp__SERVER__TOOL.
static b32 cfgmcpword(CfgKey *k, Str w)
{
    return k->kind=="role" && k->key=="tools" && startswith(w, "mcp__") && w.len>5;
}

// Whether a branch name may begin with this, by git's rules for ref
// names (git check-ref-format), a little stricter: ASCII letters, digits
// and ._-/ only, no component beginning with a dot or ending in .lock,
// no "..", and neither beginning with '/' or '-' nor ending with '.'.
static b32 cfgrefprefix(Str v)
{
    if (!v.len || v.len>64 || v[0]=='/' || v[0]=='-' || v[v.len-1]=='.') {
        return 0;
    }
    for (iz i = 0; i < v.len; i++) {
        u8  c  = v[i];
        b32 ok = (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
                 c=='.' || c=='_' || c=='-' || c=='/';
        b32 begins = !i || v[i-1]=='/';
        if (!ok || (begins && c=='.') || (c=='/' && v[i-1]=='/') ||
                (c=='.' && i && v[i-1]=='.')) {
            return 0;
        }
    }
    for (Str rest = v; rest.len;) {
        Cut c = cut(rest, '/');
        rest = c.tail;
        if (endswith(c.head, ".lock")) {
            return 0;
        }
    }
    return 1;
}

// A sign-in's redirect_uri, as the loopback listener can take it: http,
// to 127.0.0.1 or localhost, at a port it names, with a path and no
// query or fragment. Not ok otherwise.
static Url loopbackuri(Str v)
{
    Url u    = parseurl(v);
    Str auth = u.ok ? cut(cuthead(v, find(v, "://")+3), '/').head : Str{};
    b32 ok   = u.ok && u.scheme=="http" && (u.host=="127.0.0.1" || u.host=="localhost") &&
               cut(auth, ':').ok && u.path.len<=200 &&
               !cut(u.path, '?').ok && !cut(u.path, '#').ok;
    u.ok = ok;
    return u;
}

// How a value fares as a setting of its key. A shared value comes from
// an included file. An empty value means the default, and is fine.
// A color as #rgb or #rrggbb, its channels 0 to 255.
struct CfgColor {
    u8  r, g, b;
    b32 ok;
};

static CfgColor cfgcolor(Str v)
{
    CfgColor c = {};
    v = trim(v);
    if ((v.len!=4 && v.len!=7) || v[0]!='#') {
        return c;
    }
    i32 d[6] = {};
    for (iz i = 1; i < v.len; i++) {
        u8 x = v[i] | 0x20;  // lower case, as for a letter
        if (v[i]>='0' && v[i]<='9') {
            d[i-1] = v[i] - '0';
        } else if (x>='a' && x<='f') {
            d[i-1] = x - 'a' + 10;
        } else {
            return c;
        }
    }
    if (v.len == 4) {
        c.r = (u8)(d[0]*17);
        c.g = (u8)(d[1]*17);
        c.b = (u8)(d[2]*17);
    } else {
        c.r = (u8)(d[0]<<4 | d[1]);
        c.g = (u8)(d[2]<<4 | d[3]);
        c.b = (u8)(d[4]<<4 | d[5]);
    }
    c.ok = 1;
    return c;
}

// Whether v can be a plugin's search kind: a word of lowercase letters,
// digits, '-' and '_', 32 bytes at most.
static b32 cfgsearchword(Str v)
{
    b32 ok = v.len>0 && v.len<=32;
    for (iz i = 0; ok && i<v.len; i++) {
        u8 c = v[i];
        ok = (c>='a' && c<='z') || digit(c) || c=='-' || c=='_';
    }
    return ok;
}

static i32 cfgjudge(CfgKey *k, Str v, b32 shared)
{
    v = trim(v);
    if (!v.len) {
        return CFG_OK;
    } else if (shared && cfgownonly(k, v)) {
        return CFG_BAD;
    }
    if (k->kind=="worktree" && k->key=="branch_prefix") {
        return cfgrefprefix(v) ? CFG_OK : CFG_BAD;
    } else if (k->kind=="mcp" && k->key=="redirect_uri") {
        return loopbackuri(v).ok ? CFG_OK : CFG_BAD;
    } else if (k->kind=="endpoint" && k->key=="integration_id") {
        return relayname(v) ? CFG_OK : CFG_BAD;
    } else if (k->kind=="mobile" && k->key=="url") {
        return phoneurl(v).ok ? CFG_OK : CFG_BAD;
    } else if (k->kind=="mobile" && k->key=="listen") {
        return listenaddr(v) ? CFG_OK : CFG_BAD;
    } else if (k->kind=="mobile" && k->key=="port") {
        Int n = parseint(v);
        return n.ok && n.val>0 && n.val<=65535 ? CFG_OK : CFG_BAD;
    } else if (k->kind=="sessions" && k->key=="trash_days") {
        Int n = parseint(v);
        return n.ok && n.val>=0 && n.val<=36500 ? CFG_OK : CFG_BAD;
    } else if (cfgwaitkey(k)) {
        Float f = parsesecs(v);
        return f.ok && f.val>=0 && f.val<1e7 ? CFG_OK : CFG_BAD;
    } else if (k->kind=="model" && k->key=="effort_as") {
        return cfgeffortas(v) ? CFG_OK : CFG_BAD;
    } else if (k->kind=="model" && k->key=="effort_map") {
        return cfgeffortmap(v) ? CFG_OK : CFG_BAD;
    } else if (k->kind=="model" && k->key=="price") {
        Price p = {};
        return priceparse(v, &p) ? CFG_OK : CFG_BAD;
    } else if (k->kind=="ui" && k->key=="theme") {
        return CFG_OK;  // or a [theme NAME], which cfgvalidate checks
    } else if (k->kind=="web" && k->key=="search" && cfgsearchword(v)) {
        return CFG_OK;  // or a plugin's kind, which cfgsearchcheck checks
    } else if (k->kind=="command" && k->key=="program") {
        return cfgprogram(v) ? CFG_OK : CFG_BAD;
    }
    switch (k->type) {
    case CFG_STRING:
    case CFG_TEMPLATE:
        return CFG_OK;
    case CFG_INT:
        return parseint(v).ok ? CFG_OK : CFG_BAD;
    case CFG_NUMBER:
        return parsefloat(v).ok ? CFG_OK : CFG_BAD;
    case CFG_SECONDS: {
        Float f = parsesecs(v);
        return f.ok && f.val>0 && f.val<1e7 ? CFG_OK : CFG_BAD;
    }
    case CFG_BOOL:
        return cfgbool(v)>=0 ? CFG_OK : CFG_BAD;
    case CFG_ENUM:
        return cfghasword(k->choices, v) ? CFG_OK : CFG_ODD;
    case CFG_URL:
        if (k->kind=="endpoint" && k->key=="url") {
            return endpointurl(v) ? CFG_OK : CFG_BAD;  // relayed too
        }
        return parseurl(v).ok ? CFG_OK : CFG_BAD;
    case CFG_SECRET:
        if (startswith(v, "env:")) {
            return cfgenvname(trim(cuthead(v, 4))) ? CFG_OK : CFG_BAD;
        } else if (startswith(v, "file:")) {
            Str p = trim(cuthead(v, 5));
            return !shared && (iniroot(p) || cfgtilde(p)) ? CFG_OK : CFG_BAD;
        }
        return shared ? CFG_BAD : CFG_ODD;
    case CFG_LIST:
        for (Str rest = v; rest.len;) {
            Str w = cfglistword(cfgnextword(&rest));
            if (w.len && !cfghasword(k->choices, w) && !cfgmcpword(k, w)) {
                return CFG_ODD;
            }
        }
        return CFG_OK;
    case CFG_PATHS:
        for (Str rest = v; rest.len;) {
            Cut c = cut(rest, ';');
            Str p = trim(c.head);
            rest = c.tail;
            if (p.len && !iniroot(p) && !cfgtilde(p)) {
                return CFG_ODD;
            }
        }
        return CFG_OK;
    case CFG_TIMES:
        for (Str rest = v; rest.len;) {
            Str   w = cfgnextword(&rest);
            Float f = parsesecs(w);
            if (w.len && (!f.ok || f.val<=0 || f.val>=1e7)) {
                return CFG_BAD;
            }
        }
        return CFG_OK;
    case CFG_COLOR:
        return cfgcolor(v).ok ? CFG_OK : CFG_BAD;
    }
    return CFG_OK;
}

// Why a value is odd or bad for its key, for a diagnostic.
static Str cfgproblem(Arena *a, CfgKey *k, Str v, b32 shared)
{
    v = trim(v);
    if (shared && k->kind=="remote") {
        return "a [remote] setting in an included file is ignored, since it "
               "chooses what runs where: set it in your own file";
    } else if (shared && k->kind=="mcp" && k->key=="trust") {
        return "[mcp] trust in an included file is ignored, since it lets "
               "the agent use the server's tools without asking: set it in "
               "your own file";
    } else if (shared && k->kind=="mcp") {
        Buf b(a, 128);
        print(&b, "[mcp] ");
        print(&b, k->key);
        print(&b, cfgfamily(k) ? Str("NAME") : Str(""));
        print(&b, " in an included file is ignored, since it chooses what "
                  "runs: set it in your own file (an included file may give "
                  "a server by its url)");
        return finish(&b);
    } else if (shared && k->kind=="shell") {
        return "a [shell] setting in an included file is ignored, since it "
               "chooses what runs: set it in your own file";
    } else if (shared && k->kind=="command") {
        return "a [command] setting in an included file is ignored, since it "
               "chooses what runs: set it in your own file";
    } else if (shared && k->kind=="container") {
        return "a [container] setting in an included file is ignored, since it "
               "chooses what runs: set it in your own file";
    } else if (shared && k->kind=="plugin") {
        return "a [plugin] setting in an included file is ignored, since it "
               "chooses what runs: set it in your own file";
    } else if (shared && k->kind=="sandbox") {
        return "a [sandbox] setting in an included file is ignored, since it "
               "says what the agent's commands may do: set it in your own file";
    } else if (shared && k->kind=="desktop") {
        return "a [desktop] setting in an included file is ignored, since it "
               "lets the agent use the screen: set it in your own file";
    } else if (shared && k->kind=="mobile") {
        return "a [mobile] setting in an included file is ignored, since it "
               "lets mobile devices in: set it in your own file";
    } else if (shared && k->kind=="web") {
        return "[web] ask = false in an included file is ignored, since it "
               "lets the agent search and read unasked: set it in your own "
               "file";
    } else if (shared && k->kind=="role" && cfgownonly(k, v)) {
        Buf b(a, 160);
        print(&b, "[role] ");
        print(&b, k->key);
        print(&b, k->key=="sandbox" ? Str(" = no") : Str(" = full"));
        print(&b, " in an included file is ignored, since a role there may only "
                  "take from what commands have: set it in your own file");
        return finish(&b);
    } else if (shared && cfgruns(k, v) && k->key=="shell") {
        return "a shell by its path or name in an included file is ignored, "
               "since it chooses what runs: set it in your own file, or "
               "here one of auto, sh, bash, powershell, cmd";
    } else if (shared && cfgruns(k, v)) {
        Buf b(a, 128);
        print(&b, "[");
        print(&b, k->kind);
        print(&b, "] ");
        print(&b, k->key);
        print(&b, " in an included file is ignored, since it chooses what "
                  "runs: set it in your own file");
        return finish(&b);
    }
    if (k->kind=="mcp" && k->key=="redirect_uri") {
        return "expected http://127.0.0.1:PORT/PATH or http://localhost:PORT/PATH";
    } else if (k->kind=="command" && k->key=="program") {
        b32 sep = 0;
        for (iz i = 0; i < v.len; i++) {
            sep |= issep(v[i], HOST_WINDOWS);
        }
        if ((!sep || iniroot(v) || cfgtilde(v)) && cfgexebad(v)) {
            return "on Windows a program is a .exe or .com, so this is ignored";
        }
        return "a program is a name found on PATH or an absolute path, so "
               "this is ignored";
    } else if (k->kind=="endpoint" && k->key=="integration_id") {
        return "expected a name of letters, digits, '.', '_' and '-', at most 64";
    } else if (k->kind=="mobile" && k->key=="url") {
        return "expected an address such as https://NAME or https://NAME:PORT, "
               "with nothing after it";
    } else if (k->kind=="mobile" && k->key=="listen") {
        return "expected this computer's IPv4 address on your network, such as "
               "192.168.1.20, or * for all of them";
    } else if (k->kind=="mobile" && k->key=="port") {
        return "expected a port, 1 to 65535";
    } else if (k->kind=="sessions" && k->key=="trash_days") {
        return "expected days, 0 or more (at most 36500): 0 turns the Trash off";
    } else if (cfgwaitkey(k)) {
        return "expected seconds, 0 or more, such as 90 or 15m: 0 waits until answered";
    } else if (k->kind=="model" && k->key=="effort_as") {
        return "expected reasoning_effort, reasoning.effort, template.NAME or none";
    } else if (k->kind=="model" && k->key=="effort_map") {
        return "expected EFFORT:VALUE words, such as high:xhigh none:off, "
               "each EFFORT one of none, minimal, low, medium, high, xhigh, max";
    } else if (k->kind=="model" && k->key=="price") {
        return "expected dollars per million tokens, INPUT OUTPUT and "
               "optionally CACHE_READ and CACHE_WRITE, such as 3 15 or "
               "3 15 0.3 3.75; or 0 if free, or none";
    }
    Buf b(a, 128);
    switch (k->type) {
    case CFG_INT:     print(&b, "expected a whole number");             break;
    case CFG_NUMBER:  print(&b, "expected a number");                   break;
    case CFG_SECONDS:
        print(&b, "expected seconds above 0, such as 90, 15m or 1h30m");
        break;
    case CFG_TIMES:
        print(&b, "expected seconds above 0, separated by blanks, such as 30 5m 1h");
        break;
    case CFG_BOOL:    print(&b, "expected true or false");              break;
    case CFG_COLOR:   print(&b, "expected a color, #rgb or #rrggbb");   break;
    case CFG_URL:
        print(&b, "expected a URL starting with http:// or https://");
        break;
    case CFG_ENUM:
    case CFG_LIST: {
        Str bad = v;
        for (Str rest = v; k->type==CFG_LIST && rest.len;) {
            Str w = cfgnextword(&rest);
            if (w.len && !cfghasword(k->choices, cfglistword(w)) &&
                    !cfgmcpword(k, cfglistword(w))) {
                bad = w;
                break;
            }
        }
        print(&b, "unknown value \"");
        print(&b, bad);
        print(&b, k->type==CFG_ENUM ? Str("\", expected one of: ")
                                    : Str("\", expected any of: "));
        iz n = 0;
        for (Str rest = k->choices; rest.len;) {
            Str w = cfgnextword(&rest);
            print(&b, n++ ? Str(", ") : Str(""));
            print(&b, w);
        }
    } break;
    case CFG_SECRET:
        if (startswith(v, "env:")) {
            print(&b, "expected env:NAME, with NAME an environment variable");
        } else if (startswith(v, "file:") && shared) {
            print(&b, "a secret from a file in an included file is ignored, "
                      "since it could send any of your files: set it in your "
                      "own file");
        } else if (startswith(v, "file:")) {
            print(&b, "expected file:PATH, with PATH absolute or under ~");
        } else if (shared) {
            print(&b, "a plaintext secret in an included file is ignored: "
                      "write env:NAME and set the variable");
        } else {
            print(&b, "a plaintext secret: write env:NAME and set the "
                      "variable, or file:PATH, so that this file can be shared");
        }
        return finish(&b);
    case CFG_PATHS:
        for (Str rest = v; rest.len;) {
            Cut c = cut(rest, ';');
            Str p = trim(c.head);
            rest = c.tail;
            if (p.len && !iniroot(p) && !cfgtilde(p)) {
                print(&b, "relative path \"");
                print(&b, p);
                print(&b, "\": use an absolute path or one starting with ~");
                break;
            }
        }
        return finish(&b);
    }
    if (cfgjudge(k, v, shared) == CFG_BAD) {
        print(&b, k->dflt.len ? Str(", so the default applies")
                              : Str(", so this is ignored"));
    }
    return finish(&b);
}

// Edit distance between short words, or a large number for long ones.
static iz cfgdistance(Str a, Str b)
{
    if (a.len>32 || b.len>32) {
        return 99;
    }
    iz row[33];
    for (iz j = 0; j <= b.len; j++) {
        row[j] = j;
    }
    for (iz i = 1; i <= a.len; i++) {
        iz diag = row[0];
        row[0] = i;
        for (iz j = 1; j <= b.len; j++) {
            iz up   = row[j];
            iz best = diag + (a[i-1]!=b[j-1]);
            best    = up+1<best ? up+1 : best;
            best    = row[j-1]+1<best ? row[j-1]+1 : best;
            diag    = up;
            row[j]  = best;
        }
    }
    return row[b.len];
}


// Values in effect
//
// A [model] section with "like = OTHER" is a variant of OTHER: each
// setting it does not make comes from OTHER's section, and so on along
// the chain, which stops at a model without like, at a cycle, or after
// CFG_LIKEMAX models. A setting made empty is the default, not
// inherited, and a bad one is skipped. Its id, the model's name in
// requests, is likewise inherited, and by default is the name of the
// model at the end of the chain, so that large-quick, like large, is
// the server's large with other settings.
//
// A section may name its endpoint, [model ENDPOINT/MODEL]: MODEL's
// settings on that endpoint only, each winning over [model MODEL]'s.
// A model on an endpoint is named the same way, and so is its chain:
// each model of it is its section for the endpoint, when there is one,
// then its own. A like of ENDPOINT/MODEL takes the chain onto that
// endpoint from there. A qualified section's like, when set, replaces
// its model's; one naming its own model is the same as none. The id is
// never qualified.

enum { CFG_LIKEMAX = 16 };

// Whether an [endpoint] section is of kind builtin, which has no url.
static b32 cfgbuiltin(IniSection *s)
{
    IniEntry *e = s && s->kind=="endpoint" ? inientry(s, "kind") : 0;
    return e && trim(e->value)=="builtin";
}

// Whether [endpoint name] is an endpoint to use: it has a url, or is of
// kind builtin.
static b32 cfgisendpoint(Ini *ini, Str name)
{
    IniSection *s = name.len ? inisection(ini, "endpoint", name) : 0;
    IniEntry   *u = s ? inientry(s, "url") : 0;
    return (u && trim(u->value).len) || cfgbuiltin(s);
}

// MODEL split from ENDPOINT/MODEL, where ENDPOINT is a configured
// endpoint's name, else null: a model's own name may hold a slash
// (Qwen/Qwen3-8B).
static Cut cfgsplitmodel(Ini *ini, Str spec)
{
    Cut m = cut(spec, '/');
    m.ok = m.ok && m.tail.len && cfgisendpoint(ini, m.head);
    return m;
}

// A model's name without its endpoint.
static Str cfgbaremodel(Ini *ini, Str name)
{
    Cut m = cfgsplitmodel(ini, name);
    return m.ok ? m.tail : name;
}

// The name of the [model EP/MODEL] section, or null if there is none.
static Str cfgqualsection(Ini *ini, Str ep, Str model)
{
    u8 buf[256];
    if (!ep.len || ep.len+1+model.len > countof(buf)) {
        return {};
    }
    copybytes(buf, ep.data, ep.len);
    buf[ep.len] = '/';
    copybytes(buf+ep.len+1, model.data, model.len);
    IniSection *s = inisection(ini, "model", Str{buf, ep.len+1+model.len});
    return s ? s->name : Str{};
}

// The chain of a model's like, into out (room for CFG_LIKEMAX): the
// model itself first, each section at most once, a model on an endpoint
// as two, its qualified section then its own. Returns the count of
// names. When given, *next gets the name that cut it short, at a cycle
// or past CFG_LIKEMAX, else null.
static i32 cfglikechain(Ini *ini, Str name, Str *out, Str *next = 0)
{
    i32 n  = 0;
    Str ep = {};
    while (name.len) {
        Cut q = cfgsplitmodel(ini, name);
        if (q.ok) {
            ep   = q.head;
            name = q.tail;
        }
        Str qual     = cfgqualsection(ini, ep, name);
        Str links[2] = {qual, name};
        for (i32 k = 0; k < 2; k++) {
            if (!links[k].len) {
                continue;
            }
            b32 seen = n == CFG_LIKEMAX;
            for (i32 i = 0; !seen && i < n; i++) {
                seen = out[i] == links[k];
            }
            if (seen) {
                if (next) *next = links[k];
                return n;
            }
            out[n++] = links[k];
        }
        IniEntry *l = qual.len ? inilookup(ini, "model", qual, "like") : 0;
        Str       v = l ? trim(l->value) : Str{};
        if (!l || v==name || v==qual) {
            l = inilookup(ini, "model", name, "like");
            v = l ? trim(l->value) : Str{};
        }
        name = v;
    }
    if (next) *next = {};
    return n;
}

// Where a setting in effect is defined, null if it is not, and for a
// model, which model of its chain defines it.
struct CfgFound {
    IniEntry *e;
    Str       from;
};

// Whether a file has a [KIND NAME] header.
static b32 cfgfilehas(IniFile *f, Str kind, Str name)
{
    for (iz i = 0; f && i < f->lines.len; i++) {
        IniSection *s = f->lines[i].type==INI_SECTION ? f->lines[i].section : 0;
        if (s && s->kind==kind && s->name==name) {
            return 1;
        }
    }
    return 0;
}

// Whether a file sets, in [KIND NAME], what the section points at: an
// MCP server's url or command, [web]'s search or url. Such a section is
// the file's own, where another's section of the same name, with no
// such setting, only adds to what defines it (such as a secret).
static b32 cfganchors(IniFile *f, Str kind, Str name)
{
    if (kind!="mcp" && kind!="web") {
        return 0;
    }
    Str a = kind=="mcp" ? Str("command") : Str("search");
    Str b = "url";
    for (iz i = 0; f && i < f->lines.len; i++) {
        IniLine    *l = &f->lines[i];
        IniSection *s = l->section;
        if (l->type==INI_KEY && s && s->kind==kind && s->name==name &&
                (l->key==a || l->key==b) && trim(l->value).len) {
            return 1;
        }
    }
    return 0;
}

// Whether an included file's setting in [KIND NAME] is shut out, as the
// user's own file sets what that section points at (cfganchors): an
// included file may define an MCP server or [web], but not change one
// the user's file defines, while the user's file may add to the
// included one's, such as its token or key from a file.
static b32 cfgsealed(IniFile *user, IniFile *f, Str kind, Str name)
{
    return f!=user && cfganchors(user, kind, name);
}

static CfgFound cfgfind(Config *c, Str kind, Str name, Str key)
{
    CfgFound r = {};
    CfgKey  *k = cfgkey(kind, key);
    CfgKind *n = cfgkind(kind);
    if (n && n->named && !name.len) {
        return r;
    }
    Str chain[CFG_LIKEMAX];
    i32 len = 1;
    chain[0] = name;
    if (kind=="model" && key!="like") {
        len = cfglikechain(c->ini, name, chain);
    }
    for (i32 i = 0; i < len; i++) {
        IniEntry *e = inilookup(c->ini, kind, chain[i], key);
        if (e && !cfgsealed(c->user, e->file, kind, chain[i]) &&
                (!k || !trim(e->value).len ||
                 cfgjudge(k, e->value, e->file!=c->user)!=CFG_BAD)) {
            r.e    = e;
            r.from = chain[i];
            return r;
        }
    }
    return r;
}

static CfgPlug *cfgplug(Config *, Str);

// What a plugin's manifest has for a limit its section leaves out, null
// where that is only the schema's default, as for any other setting.
static Str cfgpluglimit(Config *c, Str kind, Str name, Str key)
{
    CfgPlug *p = kind=="plugin" ? cfgplug(c, name) : 0;
    for (iz i = 0; p && i < countof(cfgpluglimits); i++) {
        if (key == cfgpluglimits[i]) {
            return p->limits[i];
        }
    }
    return {};
}

// The value of a setting as the harness uses it: as written, or its
// default when unset, empty, or bad for its type, or when a kind that
// takes names has none (as for an endpoint given by URL alone). For a
// key outside the schema, the raw value or null. With local, a local
// endpoint's default. A model's settings follow its like, and a plugin's
// limits default to its manifest's.
static Str cfgget(Config *c, Str kind, Str name, Str key, b32 local)
{
    CfgKey   *k = cfgkey(kind, key);
    IniEntry *e = cfgfind(c, kind, name, key).e;
    if (!k) {
        return e ? e->value : Str{};
    }
    Str own  = cfgpluglimit(c, kind, name, key);
    Str dflt = local && k->local.data ? k->local : own.data ? own : k->dflt;
    if (!e || !trim(e->value).len) {
        return dflt;
    }
    return e->value;
}

// The id of a model, as requests name it: its id setting, else the
// name of the model at the end of its chain of like.
static Str cfgmodelid(Config *c, Str name)
{
    Str id = trim(cfgget(c, "model", name, "id", 0));
    if (id.len) {
        return id;
    }
    Str chain[CFG_LIKEMAX];
    Str next = {};
    i32 len  = cfglikechain(c->ini, name, chain, &next);
    if (!len || next.len) {
        return cfgbaremodel(c->ini, name);  // a cycle, or too long to tell
    }
    return chain[len-1];  // a model's own name, last
}

// A model's template arguments ([model] template.NAME), merged along its
// chain of like, as a JSON object in perm, or null if there are none. A
// variant's arguments replace those it inherits, keeping their places,
// and one set empty removes it.
static Str cfgtemplate(Config *c, Arena *perm, Str name)
{
    Str chain[CFG_LIKEMAX];
    i32 len = cfglikechain(c->ini, name, chain);

    Slice<IniEntry *> args = {};
    for (i32 i = len-1; i >= 0; i--) {
        IniSection *s = inisection(c->ini, "model", chain[i]);
        for (IniEntry *e = s ? s->keys : 0; e; e = e->next) {
            if (!cfgtemplatename(e->key).len) {
                continue;
            }
            iz j = 0;
            for (; j<args.len && !(args[j]->key==e->key); j++) {}
            if (j == args.len) {
                args = push(perm, args, e);
            } else {
                args[j] = e;
            }
        }
    }

    b32 any = 0;
    for (iz i = 0; i < args.len; i++) {
        any |= trim(args[i]->value).len || cfgquoted(args[i]);
    }
    if (!any) {
        return {};
    }
    Buf     b(perm, 256);
    JsonOut w = {&b};
    putobject(&w);
    for (iz i = 0; i < args.len; i++) {
        IniEntry *e = args[i];
        if (trim(e->value).len || cfgquoted(e)) {
            putkey(&w, cfgtemplatename(e->key));
            putcfgtemplate(&w, cfgquoted(e) ? e->value : trim(e->value),
                           cfgquoted(e));
        }
    }
    putend(&w);
    return finish(&b);
}

// Where [model] effort goes on an OpenAI-compatible chat request: key
// and json, a top-level field and its value, or kwargs with it added, as
// effort_as says, its word first rewritten by effort_map. A template
// argument set for the same thing (reasoning_effort, or effort_as's
// NAME) wins, so nothing is added: kwargs already says it.
struct CfgEffort {
    Str key;     // reasoning_effort, reasoning, or null for none
    Str json;    // its value
    Str kwargs;  // chat_template_kwargs, as given or with effort added
};

static CfgEffort cfgeffort(Arena *perm, Str effort, Str as, Str map, Str kwargs)
{
    CfgEffort r = {};
    r.kwargs = kwargs;
    as = as.len ? as : Str("reasoning_effort");
    if (!effort.len || as=="none" || !cfgeffortas(as)) {
        return r;
    }
    Str v = effort;
    for (Cut c = {{}, map, 1}; c.ok;) {
        c = cut(c.tail, ' ');
        Cut kv = cut(trim(c.head), ':');
        if (kv.ok && kv.head==effort && kv.tail.len) {
            v = kv.tail;
            break;
        }
    }
    Str  name = cfgtemplatename(as);
    Str  set  = name.len ? name : Str("reasoning_effort");
    {
        Arena tmp = *perm;  // the parse, gone before perm is used again
        Json *kw  = kwargs.len ? jsonparse(&tmp, kwargs).root : 0;
        if (kw && jsonget(kw, set)->type!=JSON_MISSING) {
            return r;  // template.NAME says it
        }
    }

    // The value alone, then put in its place
    Buf     vb(perm, 16 + v.len);
    JsonOut vw = {&vb};
    putcfgtemplate(&vw, v, 0);
    Str     val = finish(&vb);
    Buf     b(perm, 64 + kwargs.len + name.len + val.len);
    if (name.len) {
        if (kwargs.len > 2) {
            print(&b, takehead(kwargs, kwargs.len-1));  // up to its "}"
            putbyte(&b, ',');
        } else {
            putbyte(&b, '{');
        }
        putbyte(&b, '"');
        print(&b, name);  // an identifier: no escapes
        print(&b, "\":");
        print(&b, val);
        putbyte(&b, '}');
        r.kwargs = finish(&b);
    } else if (as == "reasoning.effort") {
        r.key = "reasoning";
        print(&b, "{\"effort\":");
        print(&b, val);
        putbyte(&b, '}');
        r.json = finish(&b);
    } else {
        r.key  = "reasoning_effort";
        r.json = val;
    }
    return r;
}

// Whether the configuration names a model, by default or with a
// [model NAME] section, or a [remote NAME] host to run on: a GUI with
// none shows its settings and hosts on its first run.
static b32 cfgconfigured(Config *c)
{
    if (trim(cfgget(c, "", "", "model", 0)).len) {
        return 1;
    }
    for (IniSection *s = c->ini->sections; s; s = s->next) {
        if ((s->kind=="model" || s->kind=="remote") && s->name.len) {
            return 1;
        }
    }
    return 0;
}

// The defaults for a new session that names no endpoint or no model,
// trimmed, either empty if there is none. Defaults' model, else the
// first [model] section's, may name its endpoint, ENDPOINT/MODEL, where
// ENDPOINT is a configured endpoint's name, since a model's own name may
// hold a slash (Qwen/Qwen3-8B). Otherwise the endpoint is Defaults'
// endpoint, else the first [endpoint] section with a URL, a guess the
// engine may better with its listings.
struct CfgDefaults {
    Str endpoint;
    Str model;
    b32 qualified;  // the model named its endpoint
    b32 guessed;    // no endpoint named: the first configured
    Str also;       // the engine's guess by listings: another lists it
    i32 nalso;      // and how many others do
};

// MODEL split from ENDPOINT/MODEL, where ENDPOINT is a configured
// endpoint's name, else null.
static Cut cfgqualified(Config *c, Str spec)
{
    Cut m = cut(spec, '/');
    m.ok = m.ok && m.head.len && m.tail.len &&
           (trim(cfgget(c, "endpoint", m.head, "url", 0)).len ||
            trim(cfgget(c, "endpoint", m.head, "kind", 0))=="builtin");
    return m;
}

static CfgDefaults cfgdefaults(Config *c)
{
    CfgDefaults r = {};
    r.model = trim(cfgget(c, "", "", "model", 0));
    for (IniSection *s = inifirst(c->ini, "model"); !r.model.len && s; s = ininext(s)) {
        r.model = s->name;
    }
    Cut m = cfgqualified(c, r.model);
    if (m.ok) {
        r.endpoint  = m.head;
        r.model     = m.tail;
        r.qualified = 1;
        return r;
    }
    r.endpoint = trim(cfgget(c, "", "", "endpoint", 0));
    IniSection *s = inifirst(c->ini, "endpoint");
    for (; !r.endpoint.len && s; s = ininext(s)) {
        Str url = trim(cfgget(c, "endpoint", s->name, "url", 0));
        if (s->name.len && (endpointurl(url) || cfgbuiltin(s))) {
            r.endpoint = s->name;
            r.guessed  = 1;
        }
    }
    return r;
}

// A named section's setting only where a file sets it, and validly for
// a schema key: null when unset, empty or bad, for a caller with
// defaults of its own (a built-in role's).
static Str cfgown(Config *c, Str kind, Str name, Str key)
{
    CfgKey   *k = cfgkey(kind, key);
    IniEntry *e = name.len ? inilookup(c->ini, kind, name, key) : 0;
    if (!e || !trim(e->value).len ||
            (k && cfgjudge(k, e->value, e->file!=c->user)==CFG_BAD)) {
        return {};
    }
    return e->value;
}

// A seconds setting (CFG_SECONDS) in milliseconds, at least 1.
static i64 cfgms(Config *c, Str kind, Str name, Str key, b32 local)
{
    Float f  = parsesecs(trim(cfgget(c, kind, name, key, local)));
    i64   ms = f.ok ? (i64)(f.val * 1000) : 0;
    return ms>0 ? ms : 1;
}

// An ask's timeout (cfgwaitkey) in milliseconds, 0 for none: wait until
// answered.
static i64 cfgwaitms(Config *c, Str kind, Str key)
{
    Float f = parsesecs(trim(cfgget(c, kind, {}, key, 0)));
    if (f.ok && f.val==0) {
        return 0;
    }
    return cfgms(c, kind, {}, key, 0);
}

// A secret setting, resolved: env:NAME reads the environment, and
// file:PATH a file on this machine, for an engine whose environment
// nobody sets, as a remote's is. Null when unset, when the variable is
// unset or the file unreadable, or when ignored (cfgjudge).
static Str userhome(Os *, Arena *);

// The file a file:PATH secret names, ~ the home directory, or null if
// the value names none.
static Str cfgsecretfile(Os *os, Arena *perm, Str v)
{
    Str p = trim(cuthead(trim(v), 5));
    if (!startswith(trim(v), "file:") || !p.len) {
        return {};
    } else if (cfgtilde(p)) {
        Str home = userhome(os, perm);
        return home.len ? concat(perm, home, cuthead(p, 1)) : Str{};
    }
    return p;
}

// A secret file's contents, trimmed, as a key is written to one: null
// if it cannot be read.
static Str cfgreadsecret(Os *os, Arena *perm, Str path)
{
    Read r = os_read(os, perm, path, 64<<10);
    return r.err==READ_OK ? trim(r.data) : Str{};
}

static Str cfgsecret(Config *c, Arena *perm, Str kind, Str name, Str key)
{
    Str v = trim(cfgget(c, kind, name, key, 0));
    if (startswith(v, "env:")) {
        return os_getenv(c->os, perm, trim(cuthead(v, 4)));
    } else if (startswith(v, "file:")) {
        Str path = cfgsecretfile(c->os, perm, v);
        return path.len ? cfgreadsecret(c->os, perm, path) : Str{};
    }
    return v.len ? clone(perm, v) : Str{};
}

// The judge of a plugin's secret setting, as of every secret's.
static CfgKey cfgplugsecretjudge = {"plugin", "setting.", CFG_SECRET, "", {}, {}, "plugin", ""};

// Whether a plugin's setting.KEY is one its manifest types secret.
static b32 cfgplugsecretkey(Config *c, Str name, Str key)
{
    CfgPlug *p = 0;
    for (iz i = 0; !p && i<c->plugs.len; i++) {
        p = c->plugs[i].name==name && cfgplugown(&c->plugs[i]) ? &c->plugs[i] : 0;
    }
    for (iz i = 0; p && i<p->settings.len; i++) {
        if (p->settings[i].key==key && p->settings[i].type=="secret") {
            return 1;
        }
    }
    return 0;
}

// A plugin's secret setting, setting.KEY, resolved as cfgsecret
// resolves a secret, from the user's own file alone as every [plugin]
// key is. Null when unset, unreadable, or bad (cfgjudge).
static Str cfgplugsecret(Config *c, Arena *perm, Str name, Str key)
{
    IniEntry *e = inilookup(c->ini, "plugin", name, key);
    Str       v = e && e->file==c->user ? trim(e->value) : Str{};
    if (!v.len || cfgjudge(&cfgplugsecretjudge, v, 0)==CFG_BAD) {
        return {};
    } else if (startswith(v, "env:")) {
        return os_getenv(c->os, perm, trim(cuthead(v, 4)));
    } else if (startswith(v, "file:")) {
        Str path = cfgsecretfile(c->os, perm, v);
        return path.len ? cfgreadsecret(c->os, perm, path) : Str{};
    }
    return clone(perm, v);
}

// The environment variables that secret settings name (env:NAME), in
// any section of any file loaded, overridden definitions included, so
// that commands run for the agent can be kept from them (shellenv). The
// names are copies in perm, which outlive the load.
static b32 cfgplugsecretkey(Config *c, Str name, Str key);

static Slice<Str> cfgsecrets(Config *c, Arena *perm)
{
    Slice<Str> r = {};
    for (IniSection *s = c->ini->sections; s; s = s->next) {
        for (IniEntry *k = s->keys; k; k = k->next) {
            CfgKey *key = cfgkey(s->kind, k->key);
            b32     plugsecret = s->kind=="plugin" && cfgplugsecretkey(c, s->name, k->key);
            if (!plugsecret && (!key || key->type!=CFG_SECRET)) {
                continue;
            }
            for (IniEntry *e = k; e; e = e->older) {
                Str v = trim(e->value);
                if (startswith(v, "env:") && trim(cuthead(v, 4)).len) {
                    r = push(perm, r, clone(perm, trim(cuthead(v, 4))));
                }
            }
        }
    }
    return r;
}

// Whether the user's own file has a [KIND NAME] header: a section an
// included file alone defines chooses nothing that runs.
static b32 cfgownsection(Config *c, Str kind, Str name)
{
    return cfgfilehas(c->user, kind, name);
}

// Whether an MCP server's tools run without asking: its trust is true,
// as only the user's own file may say (cfgownonly). Over a url from a
// web include it holds only once the user approves it (cfgcreds).
static b32 cfgtrusts(Config *c, Str name)
{
    return cfgbool(trim(cfgget(c, "mcp", name, "trust", 0))) == 1;
}

// Whether a file came from the web: a URL include, or a file one of
// those includes.
static b32 cfgfromweb(IniFile *f)
{
    for (; f; f = f->parent) {
        if (iniurl(f->path)) {
            return 1;
        }
    }
    return 0;
}

#define CFG_PROMPTMAX (256<<10)

// The file a role's or [plan]'s prompt_file names, e: ~ the home directory, and a
// relative path against the directory of the file that sets it. Null
// when unset, or when it comes from the web, which could otherwise send
// any of the user's files to the model.
static Str cfgpromptpath(Config *c, Arena *perm, IniEntry *e)
{
    Str p = e ? trim(e->value) : Str{};
    if (!p.len || cfgfromweb(e->file)) {
        return {};
    } else if (cfgtilde(p)) {
        Str home = userhome(c->os, perm);
        return home.len ? concat(perm, home, cuthead(p, 1)) : Str{};
    }
    return inipath(perm, inidir(e->file->path), p);
}

// A prompt_file's contents, e, read and trimmed: null when unset,
// unreadable, or over CFG_PROMPTMAX.
static Str cfgpromptread(Config *c, Arena *perm, IniEntry *e)
{
    Str path = cfgpromptpath(c, perm, e);
    if (!path.len) {
        return {};
    }
    Read r = os_read(c->os, perm, path, CFG_PROMPTMAX);
    return r.err==READ_OK ? trim(r.data) : Str{};
}

// A role's prompt_file, read (cfgpromptread).
static Str cfgrolepromptfile(Config *c, Arena *perm, Str name)
{
    IniEntry *e = name.len ? inilookup(c->ini, "role", name, "prompt_file") : 0;
    return cfgpromptread(c, perm, e);
}

// Plan mode's instructions of the user's own: [plan] prompt, then its
// prompt_file's contents, read now, a blank line between; null if
// neither has any.
static Str cfgplanprompt(Config *c, Arena *perm)
{
    Str pr   = trim(cfgget(c, "plan", "", "prompt", 0));
    Str file = cfgpromptread(c, perm, cfgfind(c, "plan", "", "prompt_file").e);
    if (!pr.len || !file.len) {
        return pr.len ? pr : file;
    }
    return concat(perm, concat(perm, pr, "\n\n"), file);
}

// A credential's item, by its value: env:NAME, whoever wrote it, or
// the setting itself when the user's own file gives the secret (as
// file:PATH or written out), else null.
static Str cfgcreditem(Config *c, Arena *a, IniEntry *e, Str kind, Str name)
{
    Str v = trim(e->value);
    if (startswith(v, "env:") && trim(cuthead(v, 4)).len) {
        return concat(a, "env:", trim(cuthead(v, 4)));
    } else if (!v.len || e->file!=c->user) {
        return {};
    }
    Buf b(a, 16 + kind.len + name.len + e->key.len);
    putbyte(&b, '[');
    print(&b, kind);
    putbyte(&b, ' ');
    print(&b, name);
    print(&b, "] ");
    print(&b, e->key);
    return finish(&b);
}

// What [endpoint NAME] or [mcp NAME] would send to its url when a web
// include gives that url (cfgfromweb): each environment variable a
// value takes (env:NAME), each secret or header the user's own file
// adds ([KIND NAME] key), and for a server, trust = true ([mcp NAME]
// trust). Like a cookie for its origin, these hold only for a url the
// user approved them for, which the engine keeps by the url's SHA-256,
// so that an include moving the url needs approving again. Empty for a
// url of the user's own file or a local include. A file: secret is the
// user's alone: an include's is refused (cfgownonly).
static Slice<Str> cfgcreds(Config *c, Arena *a, Str kind, Str name)
{
    Slice<Str> r = {};
    IniEntry  *u = (kind=="endpoint" || kind=="mcp") ? cfgfind(c, kind, name, "url").e : 0;
    if (!u || !trim(u->value).len || !cfgfromweb(u->file)) {
        return r;
    }
    IniSection *sec = inisection(c->ini, kind, name);
    for (IniEntry *e = sec ? sec->keys : 0; e; e = e->next) {
        b32 cred = kind=="endpoint" ? e->key=="key" :
                   e->key=="token" || e->key=="client_secret" ||
                   (startswith(e->key, "header.") && e->key.len>7);
        if (!cred || cfgsealed(c->user, e->file, kind, name)) {
            continue;
        }
        IniEntry *got = startswith(e->key, "header.") ? e : cfgfind(c, kind, name, e->key).e;
        Str       it  = got ? cfgcreditem(c, a, got, kind, name) : Str{};
        b32       dup = 0;
        for (iz i = 0; it.len && i < r.len; i++) {
            dup |= r[i] == it;
        }
        if (it.len && !dup) {
            r = push(a, r, it);
        }
    }
    if (kind=="mcp" && cfgtrusts(c, name)) {
        r = push(a, r, concat(a, concat(a, "[mcp ", name), Str("] trust")));
    }
    return r;
}

// The names of the user's own file's [KIND NAME] sections, each once,
// in the order of the file.
static Slice<Str> cfgownnames(Config *c, Arena *a, Str kind)
{
    Slice<Str> r = {};
    IniFile   *f = c->user;
    for (iz i = 0; f && i < f->lines.len; i++) {
        IniSection *s = f->lines[i].type==INI_SECTION ? f->lines[i].section : 0;
        b32 dup = 0;
        for (iz k = 0; s && k < r.len; k++) {
            dup |= r[k] == s->name;
        }
        if (s && s->kind==kind && s->name.len && !dup) {
            r = push(a, r, s->name);
        }
    }
    return r;
}

// A section's family of keys, such as [mcp X]'s env.NAME, as NAME and
// value pairs. A key from an included file that only the user's own may
// set is left out, as validation says, empty or not, as is one of an
// included file in a section the user's own file has (cfgsealed). A value written
// env:VAR is VAR's, from the environment.
struct CfgPair {
    Str name;
    Str value;
};

static Slice<CfgPair> cfgpairs(Config *c, Arena *a, Str kind, Str name, Str prefix)
{
    Slice<CfgPair> r   = {};
    IniSection    *sec = inisection(c->ini, kind, name);
    for (IniEntry *e = sec ? sec->keys : 0; e; e = e->next) {
        CfgKey *k = cfgkey(kind, e->key);
        if (!startswith(e->key, prefix) || e->key.len==prefix.len ||
                cfgsealed(c->user, e->file, kind, name) ||
                (e->file!=c->user && k && cfgownonly(k, e->value))) {
            continue;
        }
        CfgPair p = {cuthead(e->key, prefix.len), trim(e->value)};
        if (startswith(p.value, "env:")) {
            p.value = os_getenv(c->os, a, trim(cuthead(p.value, 4)));
        }
        r = push(a, r, p);
    }
    return r;
}

// A [plugin]'s module file, from its path setting v: ~/ from home, or
// relative to the user's file at cfgpath, else plugins/NAME.wasm beside
// that file.
static Str cfgplugmodule(Arena *a, Str home, Str cfgpath, Str v, Str name)
{
    v = trim(v);
    if (!v.len) {
        Str rel = concat(a, concat(a, "plugins/", name), ".wasm");
        return inipath(a, inidir(cfgpath), rel);
    } else if (cfgtilde(v) && home.len) {
        return inipath(a, home, cuthead(v, 2));
    }
    return inipath(a, inidir(cfgpath), v);
}

// A Wasm module file's custom section "prospero", its manifest, read a
// section header at a time so that a large module is never read whole.
// Null text if it has none; err if it is no module, or it is too large.
struct CfgManifest {
    Str text;
    Str err;
};

static i64 cfgleb(Str b, iz *at)  // -1 if cut short or too long
{
    u64 v = 0;
    for (i32 shift = 0; shift < 35; shift += 7) {
        if (*at >= b.len) {
            return -1;
        }
        u8 c = b[(*at)++];
        v |= (u64)(c & 0x7f) << shift;
        if (!(c & 0x80)) {
            return (i64)v;
        }
    }
    return -1;
}

// Why a module that's a WebAssembly component (layer 1) isn't run, or
// empty for a core module, or anything else.
static Str cfgcomponent(Str head)
{
    b32 is = head.len>=8 && takehead(head, 4)==Str((u8 *)"\0asm", 4) &&
             head[6]==1 && head[7]==0;
    return is ? Str("its module is a WebAssembly component (WASI 0.2), which "
                    "Prospero doesn't run: build a core module, for wasm32-wasip1")
              : Str{};
}

static CfgManifest cfgmanifest(Os *os, Arena *a, Arena scratch, Str path)
{
    CfgManifest r    = {};
    Read        head = os_readat(os, &scratch, path, 0, 8);
    if (head.err == READ_NOTFOUND) {
        r.err = "its module is missing";
        return r;
    } else if (head.err) {
        r.err = "its module can't be read";
        return r;
    } else if (cfgcomponent(head.data).len) {
        r.err = cfgcomponent(head.data);
        return r;
    } else if (head.data != Str((u8 *)"\0asm\1\0\0\0", 8)) {
        r.err = "its module isn't a WebAssembly module";
        return r;
    }
    for (i64 off = 8, n = 0; off<head.size && n<CFG_SECTIONSMAX; n++) {
        Arena t  = scratch;
        Read  rd = os_readat(os, &t, path, off, 6 + 1 + 8);  // id, size, name length
        iz    at = 1;
        i64   size = rd.err ? -1 : cfgleb(rd.data, &at);
        if (size<0 || off+at+size>rd.size) {
            r.err = "its module is cut short";
            return r;
        }
        i64 body = off + at;
        if (rd.data[0] == 0) {  // custom: a name, then its bytes
            iz  nat  = at;
            i64 nlen = cfgleb(rd.data, &nat);
            if (nlen==8 && (nat-at)+nlen<=size) {  // a name within it
                Read nm = os_readat(os, &t, path, off+nat, 8);
                if (!nm.err && nm.data==Str("prospero")) {
                    i64 len = size - (nat - at) - 8;
                    if (len > CFG_MANIFESTMAX) {
                        r.err = "its manifest is too large";
                        return r;
                    }
                    Read m = os_readat(os, a, path, off+nat+8, (iz)len);
                    if (m.err || m.data.len!=len) {
                        r.err = "its module can't be read";
                        return r;
                    }
                    r.text = m.data;
                    return r;
                }
            }
        }
        off = body + size;
    }
    return r;
}

// The searches a manifest offers, into p: each kind a word that no
// built-in service has, with a label, an http or https url, and key
// alone of secrets. What is ignored is said in searchbad, the first.
static void cfgplugsearches(Arena *a, Json *root, CfgPlug *p)
{
    Str builtin = cfgkey("web", "search")->choices;
    for (Json *k = jsonget(root, "searches")->child; k; k = k->next) {
        CfgSearch cs   = {};
        Str       kind = jsonstr(jsonget(k, "kind"));
        Str       url  = trim(jsonstr(jsonget(k, "url")));
        Str       show = webline(a, kind, 64, 0);
        Str       bad  = {};
        b32       dup  = 0;
        for (iz i = 0; i < p->searches.len; i++) {
            dup |= p->searches[i].kind == kind;
        }
        b32 skip = !cfgsearchword(kind) || cfghasword(builtin, kind) || dup ||
                   (url.len && !weborigin(url).ok);
        if (!kind.len) {
            bad = "a search without a kind";
        } else if (!cfgsearchword(kind) || cfghasword(builtin, kind) || dup) {
            bad = concat(a, "a search kind that can't be used: ", show);
        } else if (url.len && !weborigin(url).ok) {
            bad = concat(a, concat(a, "the search kind ", show),
                         Str(" with a url that isn't http or https, so it is ignored"));
        }
        for (Json *n = jsonget(k, "secrets")->child; n; n = n->next) {
            Str name = jsonstr(n);
            cs.key |= name == "key";
            if (!(name == "key") && !bad.len) {
                bad = concat(a, concat(a, "the search kind ", show),
                             concat(a, " with a secret other than key, which no setting "
                                       "fills: ", webline(a, name, 64, 0)));
            }
        }
        p->searchbad = p->searchbad.len ? p->searchbad : bad;
        if (skip) {
            continue;
        }
        cs.kind  = clone(a, kind);
        cs.label = webline(a, jsonstr(jsonget(k, "label")), 64, 0);
        cs.label = cs.label.len ? cs.label : cs.kind;
        cs.url   = url.len ? clone(a, url) : Str{};
        p->searches = push(a, p->searches, cs);
    }
}

// The tools a manifest offers: each with a name a command could have
// (cmdnamebad), once, CFG_PLUGTOOLS at most. What is ignored is said in
// toolbad, the first.
static void cfgplugtools(Arena *a, Json *root, CfgPlug *p)
{
    for (Json *k = jsonget(root, "tools")->child; k; k = k->next) {
        Str name = jsonstr(jsonget(k, "name"));
        Str show = webline(a, name, 64, 0);
        Str why  = cmdnamebad(name);
        Str bad  = {};
        b32 dup  = 0;
        for (iz i = 0; i < p->tools.len; i++) {
            dup |= p->tools[i].name == name;
        }
        if (!name.len) {
            bad = "a tool without a name";
        } else if (why.data) {
            bad = concat(a, concat(a, "the tool ", show), concat(a, ", which is ignored: ", why));
        } else if (dup) {
            bad = concat(a, concat(a, "the tool ", show), Str(" twice: the first is used"));
        } else if (p->tools.len == CFG_PLUGTOOLS) {
            bad = "more than 64 tools: the rest are ignored";
        }
        p->toolbad = p->toolbad.len ? p->toolbad : bad;
        if (bad.len) {
            continue;
        }
        Json       *ps = jsonget(k, "parameters");
        CfgPlugTool pt = {};
        pt.name   = clone(a, name);
        pt.desc   = webclean(a, webcut(trim(jsonstr(jsonget(k, "description"))), CFG_TOOLDESC));
        pt.desc   = pt.desc.data==jsonget(k, "description")->str.data ? clone(a, pt.desc) : pt.desc;
        pt.params = ps->type==JSON_OBJECT ? clone(a, ps->raw) : Str{};
        pt.ro     = jsonbool(jsonget(k, "readonly"), 0);
        p->tools  = push(a, p->tools, pt);
    }
}

// The skills a manifest offers, once its tools are read: each with a
// name a skill may have (skillname) that isn't Prospero's own, once,
// CFG_PLUGSKILLS at most, and with those of the manifest's tools that
// it names. What is ignored is said in skillbad, the first, as is a
// skill the agent is told nothing of.
static void cfgplugskills(Arena *a, Json *root, CfgPlug *p)
{
    for (Json *k = jsonget(root, "skills")->child; k; k = k->next) {
        Str name = jsonstr(jsonget(k, "name"));
        Str the  = concat(a, "the skill ", webline(a, name, SKILL_NAME, 0));
        Str bad  = {};
        b32 dup  = 0;
        for (iz i = 0; i < p->skills.len; i++) {
            dup |= p->skills[i].name == name;
        }
        if (!name.len) {
            bad = "a skill without a name";
        } else if (!skillname(name)) {
            bad = concat(a, the, ", which is ignored: a skill's name is letters, digits, "
                                 "- _ and . (at most 64, not - or . first)");
        } else if (name == skillbuiltin) {
            bad = concat(a, the, ", which is ignored: that is Prospero's own");
        } else if (dup) {
            bad = concat(a, the, " twice: the first is used");
        } else if (p->skills.len == CFG_PLUGSKILLS) {
            bad = "more than 64 skills: the rest are ignored";
        }
        p->skillbad = p->skillbad.len ? p->skillbad : bad;
        if (bad.len) {
            continue;
        }

        CfgPlugSkill ps = {};
        ps.name   = clone(a, name);
        ps.desc   = skilloneline(a, webclean(a, jsonstr(jsonget(k, "description"))));
        ps.desc   = skillcut(a, ps.desc, SKILL_DESC);
        ps.hidden = jsonbool(jsonget(k, "hidden"), 0);
        if (!ps.desc.len && !ps.hidden) {
            bad = concat(a, the, " without a description, so the agent can't tell when "
                                 "to load it");
        }
        for (Json *t = jsonget(k, "tools")->child; t; t = t->next) {
            Str tool = jsonstr(t);
            b32 has  = 0;
            for (iz i = 0; i < p->tools.len; i++) {
                has |= p->tools[i].name == tool;
            }
            if (!has && !bad.len) {
                bad = concat(a, concat(a, the, ", whose tools name one it doesn't offer: "),
                             webline(a, tool, 64, 0));
            }
            for (iz i = 0; i < ps.tools.len; i++) {
                has &= !(ps.tools[i] == tool);
            }
            if (has) {
                ps.tools = push(a, ps.tools, clone(a, tool));
            }
        }
        p->skillbad = p->skillbad.len ? p->skillbad : bad;
        p->skills   = push(a, p->skills, ps);
    }
}

static void cfgplugparse(Arena *a, Arena scratch, Str text, CfgPlug *p);
static void cfgplugexports(Os *os, Arena scratch, CfgPlug *p);

// What a module's manifest says of its plugin, and which handlers it
// exports, into p, and with keep, the manifest's text too.
static void cfgplugread(Config *c, Arena *a, Arena scratch, CfgPlug *p, b32 keep = 0)
{
    Arena       t = carve(&scratch, 1<<16);  // the reader's, apart from the text
    p->read = os_stat(c->os, scratch, p->path);
    CfgManifest m = cfgmanifest(c->os, &scratch, t, p->path);
    if (m.err.len) {
        p->problem = m.err;
        return;
    }
    p->manifest = keep && m.text.data ? clone(a, m.text) : Str{};
    cfgplugparse(a, scratch, m.text, p);
    cfgplugexports(c->os, scratch, p);
}

// What a manifest's text says of its plugin, into p: null for none,
// which declares nothing.
static void cfgplugparse(Arena *a, Arena scratch, Str text, CfgPlug *p)
{
    if (!text.data) {
        return;
    } else if (text.len > CFG_MANIFESTMAX) {
        p->problem = "its manifest is too large";
        return;
    }
    Json *root = jsonparse(&scratch, text).root;
    if (root->type != JSON_OBJECT) {
        p->problem = "its manifest isn't a JSON object";
        return;
    }
    p->desc    = clone(a, jsonstr(jsonget(root, "description")));
    p->version = clone(a, jsonstr(jsonget(root, "version")));
    cfgplugsearches(a, root, p);
    cfgplugtools(a, root, p);
    cfgplugskills(a, root, p);
    for (Json *k = jsonget(root, "hosts")->child; k; k = k->next) {
        Str host = trim(jsonstr(k));
        if (host.len<=CFG_PLUGHOSTLEN && webgrant(host).ok) {
            p->hosts = push(a, p->hosts, clone(a, host));
        } else if (!p->hostbad.len) {
            p->hostbad = host.len ? webline(a, host, 80, 0) : Str("(not a name)");
        }
    }
    for (Json *k = jsonget(root, "limits")->child; k; k = k->next) {
        // Each as its key takes it in the file, or as a JSON number
        for (iz i = 0; i < countof(cfgpluglimits); i++) {
            if (k->key != cfgpluglimits[i]) {
                continue;
            }
            Str v = k->type==JSON_STRING ? trim(k->str) : k->type==JSON_NUMBER ? k->raw : Str{};
            b32 ok = v.len && cfgjudge(cfgkey("plugin", k->key), v, 0)==CFG_OK &&
                     parsesecs(v).val>0;  // a plain number too
            p->limits[i] = ok ? clone(a, v) : Str{};  // the last of one given twice
            if (!ok && !p->limitbad.len) {
                p->limitbad = cfgpluglimits[i];
            }
        }
    }
    static Str const types[] = {"string", "bool", "int", "number", "enum", "paths", "secret",
                                "url"};
    for (Json *k = jsonget(root, "settings")->child; k; k = k->next) {
        // A key an INI file can hold, as written there
        if (!iniword(k->key, 1) || trim(k->key)!=k->key || k->type!=JSON_OBJECT) {
            continue;
        }
        CfgPlugSet ps = {};
        ps.key  = concat(a, "setting.", k->key);
        ps.desc = clone(a, jsonstr(jsonget(k, "description")));
        Json *d = jsonget(k, "default");
        ps.dflt = d->type==JSON_STRING ? clone(a, d->str)
                : d->type==JSON_NUMBER || d->type==JSON_BOOL
                ? clone(a, d->raw) : Str("");
        Str t   = jsonstr(jsonget(k, "type"));
        ps.type = "string";
        for (iz i = 0; i < countof(types); i++) {
            ps.type = t==types[i] ? types[i] : ps.type;
        }
        for (Json *ch = jsonget(k, "choices")->child; ch; ch = ch->next) {
            ps.choices = push(a, ps.choices, clone(a, jsonstr(ch)));
        }
        if (ps.type=="enum" && !ps.choices.len) {
            ps.type = "string";
        }
        b32 dup = 0;  // the last of a key declared twice, as jsonget has it
        for (iz i = 0; i < p->settings.len; i++) {
            if (p->settings[i].key == ps.key) {
                p->settings[i] = ps;
                dup = 1;
            }
        }
        if (!dup) {
            p->settings = push(a, p->settings, ps);
        }
    }
}

// Whether a module's file name, less .wasm, can name a [plugin NAME].
static b32 cfgplugname(Str name)
{
    if (!name.len || name.len>64 || name[0]=='.') {
        return 0;
    }
    for (iz i = 0; i < name.len; i++) {
        u8 b = name[i];
        if (!alnum(b) && b!='-' && b!='_' && b!='.') {
            return 0;
        }
    }
    return 1;
}

// The plugin of a module, or of a [plugin NAME], by name, null if none.
static CfgPlug *cfgplug(Config *c, Str name)
{
    for (iz i = 0; i < c->plugs.len; i++) {
        if (c->plugs[i].name == name) {
            return &c->plugs[i];
        }
    }
    return 0;
}

// A search kind's plugin and its offer: the first [plugin NAME] of the
// user's own file whose manifest offers it, in plugs. Null plug if none.
struct CfgKindOf {
    CfgPlug   *plug;
    CfgSearch *search;
    CfgPlug   *also;    // a later one offering it too, ignored
};

static CfgKindOf cfgkindin(Slice<CfgPlug> plugs, Str kind)
{
    CfgKindOf r = {};
    for (iz i = 0; kind.len && i<plugs.len; i++) {
        CfgPlug *p = &plugs[i];
        for (iz j = 0; cfgplugown(p) && j<p->searches.len; j++) {
            if (!(p->searches[j].kind == kind)) {
                continue;
            } else if (r.plug) {
                r.also = r.also ? r.also : p;
            } else {
                r.plug   = p;
                r.search = &p->searches[j];
            }
        }
    }
    return r;
}

static CfgKindOf cfgsearchkind(Config *c, Str kind)
{
    return cfgkindin(c->plugs, kind);
}

// Whether the user's own file turns a plugin off, enabled = false: as
// for every [plugin] key, an included file's setting is not heeded.
static b32 cfgplugoff(Ini *ini, IniFile *user, Str name)
{
    IniEntry *e = inilookup(ini, "plugin", name, "enabled");
    return e && e->file==user && cfgbool(trim(e->value))==0;
}

// Whether the user's own plugin goes to thin engines too: on, and not
// remote = no.
static b32 cfgplugremote(Ini *ini, IniFile *user, Str name)
{
    IniEntry *e = inilookup(ini, "plugin", name, "remote");
    return !cfgplugoff(ini, user, name) && !(e && e->file==user && cfgbool(trim(e->value))==0);
}

// The plugin whose tool has a name, and the tool: the first plugin, by
// the user's own [plugin NAME] sections in order, then those delivered,
// that is not turned off and whose manifest offers it, unless one of
// the user's commands, in cmds, has the name. Null plug if none; also,
// a later plugin that offers it too, ignored.
struct CfgToolOf {
    CfgPlug     *plug;
    CfgPlugTool *tool;
    CfgPlug     *also;
};

static CfgToolOf cfgtoolin(Ini *ini, IniFile *user, Slice<CfgPlug> plugs,
                           Slice<Str> cmds, Str name)
{
    CfgToolOf r = {};
    for (iz i = 0; i < cmds.len; i++) {
        if (cmds[i] == name) {
            return r;
        }
    }
    for (iz i = 0; name.len && i<plugs.len; i++) {
        CfgPlug *p = &plugs[i];
        if (p->found || cfgplugoff(ini, user, p->name)) {
            continue;
        }
        for (iz j = 0; j < p->tools.len; j++) {
            if (!(p->tools[j].name == name)) {
                continue;
            } else if (r.plug) {
                r.also = r.also ? r.also : p;
            } else {
                r.plug = p;
                r.tool = &p->tools[j];
            }
        }
    }
    return r;
}

// The plugin whose skill has a name, and the skill: the first plugin to
// offer it, of those cfgtoolin goes through. Null plug if none.
struct CfgSkillOf {
    CfgPlug      *plug;
    CfgPlugSkill *skill;
};

static CfgSkillOf cfgskillin(Ini *ini, IniFile *user, Slice<CfgPlug> plugs, Str name)
{
    CfgSkillOf r = {};
    for (iz i = 0; name.len && i<plugs.len; i++) {
        CfgPlug *p = &plugs[i];
        for (iz j = 0; !p->found && j<p->skills.len; j++) {
            if (p->skills[j].name==name && !cfgplugoff(ini, user, p->name)) {
                r.plug  = p;
                r.skill = &p->skills[j];
                return r;
            }
        }
    }
    return r;
}

static CfgSkillOf cfgskillof(Config *c, Str name)
{
    return cfgskillin(c->ini, c->user, c->plugs, name);
}

// Whether a plugin's skill names a tool of its.
static b32 cfgskillhas(CfgPlugSkill *k, Str tool)
{
    for (iz i = 0; i < k->tools.len; i++) {
        if (k->tools[i] == tool) {
            return 1;
        }
    }
    return 0;
}

// Whether a plugin holds a tool of its back until one of its skills is
// loaded, one that names it.
static b32 cfgtoolheld(CfgPlug *p, Str tool)
{
    for (iz i = 0; i < p->skills.len; i++) {
        if (cfgskillhas(&p->skills[i], tool)) {
            return 1;
        }
    }
    return 0;
}

static Slice<Str> cfgcommands(Arena *, IniFile *);

// The plugin offering the tool name, as cfgtoolin finds it.
static CfgToolOf cfgtoolof(Config *c, Arena scratch, Str name)
{
    return cfgtoolin(c->ini, c->user, c->plugs, cfgcommands(&scratch, c->user), name);
}

// Whether a command or a plugin's tool is offered only to roles that
// name it, by the offer of the user's own [command] or [plugin].
static b32 cfgnamed(Config *c, Arena scratch, Str name)
{
    Slice<Str> cmds = cfgcommands(&scratch, c->user);
    for (iz i = 0; i < cmds.len; i++) {
        if (cmds[i] == name) {
            return trim(cfgown(c, "command", name, "offer")) == "roles";
        }
    }
    CfgPlug *p = cfgtoolin(c->ini, c->user, c->plugs, cmds, name).plug;
    return !p ? 0 : p->gift ? p->gift->named
                            : trim(cfgown(c, "plugin", p->name, "offer")) == "roles";
}

// The names of the tools the user's plugins' manifests offer, turned
// off or not, and those delivered, each once, for a role's tools list.
static Slice<Str> cfgplugtoolnames(Arena *perm, Slice<CfgPlug> plugs)
{
    Slice<Str> r = {};
    for (iz i = 0; i < plugs.len; i++) {
        for (iz j = 0; !plugs[i].found && j<plugs[i].tools.len; j++) {
            Str  name = plugs[i].tools[j].name;
            b32  seen = 0;
            for (iz k = 0; k<r.len && !seen; k++) {
                seen = r[k] == name;
            }
            if (!seen) {
                r = push(perm, r, name);
            }
        }
    }
    return r;
}


// The paths of a paths value (CFG_PATHS), with a leading ~ replaced by
// the home directory when one is known, in perm.
static Slice<Str> splitpaths(Arena *perm, Str v, Str home)
{
    Slice<Str> r = {};
    for (Str rest = v; rest.len;) {
        Cut cp = cut(rest, ';');
        Str p  = trim(cp.head);
        rest = cp.tail;
        if (!p.len) {
            continue;
        } else if (cfgtilde(p) && home.len) {
            p = concat(perm, home, cuthead(p, 1));
        } else {
            p = clone(perm, p);
        }
        r = push(perm, r, p);
    }
    return r;
}

// The paths of a paths setting, as splitpaths makes them.
static Slice<Str> cfgpaths(Config *c, Arena *perm, Str kind, Str name,
                           Str key, Str home)
{
    return splitpaths(perm, cfgget(c, kind, name, key, 0), home);
}

// The PATH that programs are found by, from path, the inherited one:
// the directories of pre ([tools] path_prepend) before it, and those of
// post (path_append) after, each as a file writes them, ~ the home
// directory. A relative one is left out, as is ~ with no home known,
// since what it found would depend on where a command runs, and on
// POSIX one with a colon, which PATH cannot hold. Just path when no
// directory is left.
static Str searchpath(Arena *perm, Str pre, Str path, Str post, Str home,
                      b32 windows)
{
    Slice<Str> dirs[2] = {splitpaths(perm, pre, home), splitpaths(perm, post, home)};
    for (i32 k = 0; k < 2; k++) {
        iz n = 0;
        for (iz i = 0; i < dirs[k].len; i++) {
            Str d = dirs[k][i];
            if (iniroot(d) && (windows || find(d, ":")<0)) {
                dirs[k][n++] = dirs[k][i];
            }
        }
        dirs[k].len = n;
    }
    return pathjoin(perm, dirs[0], path, dirs[1], windows);
}

// The PATH that programs are found by, from path, as the configuration
// now loaded says (searchpath).
static Str cfgsearchpath(Config *c, Arena *perm, Str path, Str home, b32 windows)
{
    Str pre  = cfgget(c, "tools", "", "path_prepend", 0);
    Str post = cfgget(c, "tools", "", "path_append", 0);
    return searchpath(perm, pre, path, post, home, windows);
}


// Validation

// Report at a byte offset of a line, counting against the file's limit
// as the reader does (inireport): the report after INI_MAXDIAGS becomes
// a warning that the rest were suppressed, and later ones are dropped,
// so msg may be null when the file is muted.
static void cfgreport(Ini *ini, Arena *perm, IniFile *f, IniLine *l,
                      i32 severity, iz off, Str msg)
{
    if (f->ndiags > INI_MAXDIAGS) {
        return;
    } else if (f->ndiags++ == INI_MAXDIAGS) {
        severity = INI_WARNING;
        off      = -1;
        msg      = "too many diagnostics, rest suppressed";
    }
    inidiag(ini, perm, f->path, l->num, off+1, severity, msg);
}

// Whether a file has used up its diagnostics, so that a caller can skip
// formatting a message cfgreport would not keep.
static b32 cfgmuted(IniFile *f)
{
    return f->ndiags >= INI_MAXDIAGS;
}

// A section's setting of a key, unless it is an included file's that
// is ignored there (cfgsealed, cfgownonly).
static IniEntry *cfgheeded(IniFile *user, IniSection *s, Str key)
{
    IniEntry *e = inientry(s, key);
    CfgKey   *k = cfgkey(s->kind, key);
    b32       x = e && e->file!=user &&
                  (cfgsealed(user, e->file, s->kind, s->name) ||
                   (k && cfgownonly(k, e->value)));
    return x ? 0 : e;
}

// Whether a key is one of a [command]'s forms: usage, or usage.NAME.
static b32 cfgusagekey(Str key)
{
    return key=="usage" || startswith(key, "usage.");
}

// A [command]'s forms, from a file's own lines in its order: each
// usage or usage.NAME key with a value, raw, a key set twice counting
// once, at its last line, so that an empty last line drops it.
static Slice<Str> cfgcmdforms(Arena *a, IniFile *f, Str name)
{
    Slice<Str> keys  = {};
    Slice<Str> forms = {};
    for (iz i = 0; f && i < f->lines.len; i++) {
        IniLine *l = &f->lines[i];
        if (l->type!=INI_KEY || !l->section || l->section->kind!="command" ||
                l->section->name!=name || !cfgusagekey(l->key) || l->key=="usage.") {
            continue;
        }
        iz n = 0;
        for (iz k = 0; k < keys.len; k++) {
            if (keys[k] != l->key) {
                keys[n]    = keys[k];
                forms[n++] = forms[k];
            }
        }
        keys.len = forms.len = n;
        if (trim(l->value).len) {
            keys  = push(a, keys, l->key);
            forms = push(a, forms, l->value);
        }
    }
    return forms;
}

// Whether a file's own lines give a [command] section a form, as the
// engine finds them (cfgcmdforms).
static b32 cfgcmdusage(Arena scratch, IniFile *f, IniSection *s)
{
    return cfgcmdforms(&scratch, f, s->name).len > 0;
}

// The names of the user's own [command] sections that may be tools,
// each once, in file order.
static Slice<Str> cfgcommands(Arena *a, IniFile *user)
{
    Slice<Str> r = {};
    for (iz i = 0; user && i < user->lines.len; i++) {
        IniLine    *l = &user->lines[i];
        IniSection *s = l->type==INI_SECTION ? l->section : 0;
        if (!s || s->kind!="command" || !s->name.len || cmdnamebad(s->name).data) {
            continue;
        }
        b32 seen = 0;
        for (iz j = 0; j<r.len && !seen; j++) {
            seen = r[j] == s->name;
        }
        if (!seen) {
            r = push(a, r, s->name);
        }
    }
    return r;
}

// The name a [command]'s usage lines may begin with besides its own:
// its program's base name, the user's own program setting only, or
// empty for none.
static Str cfgcmdbase(IniFile *user, IniSection *s)
{
    IniEntry *e = s ? cfgheeded(user, s, "program") : 0;
    Str       v = e ? trim(e->value) : Str{};
    return v.len && cfgprogram(v) ? basename(v) : Str{};
}

// The byte offset in a key line's raw text of a 1-based column of its
// decoded value: past the opening quote, and each \" or \\ before it
// counting two bytes.
static iz cfgrawcol(IniLine *l, i32 col)
{
    iz  i   = l->valbeg;
    b32 quo = i<l->valend && l->raw[i]=='"';
    i += quo;
    for (i32 n = 1; n<col && i<l->valend; n++) {
        b32 esc = quo && l->raw[i]=='\\' && i+1<l->valend &&
                  (l->raw[i+1]=='"' || l->raw[i+1]=='\\');
        i += 1 + esc;
    }
    return i;
}

static void cfgsectionline(Ini *ini, Arena *perm, IniFile *f, IniFile *user,
                           IniLine *l)
{
    CfgKind *k       = cfgkind(l->key);
    b32      unnamed = k && k->named && !l->value.len;
    b32      named   = k && !k->named && l->value.len;
    b32      nourl   = k && l->key=="endpoint" && l->value.len &&
                       !inientry(l->section, "url") && !cfgbuiltin(l->section);
    b32      mcpcmd  = k && l->key=="mcp" && cfgheeded(user, l->section, "command");
    b32      mcpurl  = k && l->key=="mcp" && cfgheeded(user, l->section, "url");
    // A section of neither only adjusts projects' servers of its name:
    // odd only when it adjusts nothing
    b32      mcpadj  = k && l->key=="mcp" &&
                       (inientry(l->section, "tools") || inientry(l->section, "enabled") ||
                        inientry(l->section, "timeout") ||
                        inientry(l->section, "startup_timeout") ||
                        inientry(l->section, "lazy") ||
                        inientry(l->section, "description"));
    b32      mcpbad  = k && l->key=="mcp" && l->value.len && mcpcmd==mcpurl &&
                       (mcpcmd || !mcpadj);
    IniEntry *search = k && l->key=="web" ? inientry(l->section, "search") : 0;
    b32      webbad  = search && trim(search->value)=="searxng" &&
                       !inientry(l->section, "url");
    b32      themebad = k && l->key=="theme" &&
                        cfghasword("system dark light", trim(l->value));
    // The user's own commands, as only theirs count: a name that cannot
    // be a tool's, and one with no form to offer
    b32      cmd     = k && l->key=="command" && f==user && l->value.len;
    Str      cmdbad  = cmd ? cmdnamebad(l->value) : Str{};
    b32      cmdnone = cmd && !cmdbad.data && !cfgcmdusage(*perm, f, l->section);
    if (cmdbad.data) {
        Str msg = {};
        if (!cfgmuted(f)) {
            msg = concat(perm, cmdbad, ", so the agent is not offered it");
        }
        cfgreport(ini, perm, f, l, INI_ERROR, l->valbeg, msg);
        return;
    } else if (cmdnone) {
        cfgreport(ini, perm, f, l, INI_WARNING, l->valbeg,
                  cfgmuted(f) ? Str{} :
                  Str("no usage, so the agent is not offered it"));
        return;
    }
    if (k && !unnamed && !named && !nourl && !mcpbad && !webbad && !themebad) {
        return;
    } else if (cfgmuted(f)) {
        cfgreport(ini, perm, f, l, INI_WARNING, 0, {});
        return;
    }

    Buf b(perm, 128);
    if (!k) {
        print(&b, "unknown section kind \"");
        print(&b, l->key);
        print(&b, "\", expected ");
        for (iz i = 1; i < countof(cfgkinds); i++) {
            print(&b, i==1 ? Str("") : i==countof(cfgkinds)-1 ? Str(" or ") : Str(", "));
            print(&b, cfgkinds[i].kind);
        }
    } else if (unnamed) {
        print(&b, "a section needs a name, as in [");
        print(&b, l->key);
        print(&b, " NAME], or its settings are unused");
    } else if (named) {
        print(&b, "[");
        print(&b, l->key);
        print(&b, "] takes no name, or its settings are unused");
    } else if (mcpbad) {
        print(&b, "mcp ");
        print(&b, l->value);
        print(&b, mcpcmd ? Str(" has both a command and a url: set one of them")
                         : Str(" has neither a command nor a url, so it only "
                               "adjusts projects' servers of that name, with tools, "
                               "enabled, timeout, startup_timeout, lazy or "
                               "description"));
    } else if (webbad) {
        print(&b, "[web] search is searxng but has no url: set it to the "
                  "instance's URL");
    } else if (themebad) {
        print(&b, "system, dark and light are the built-in themes, which [ui] "
                  "theme picks first, so this theme is never used: name it "
                  "otherwise");
    } else {
        print(&b, "endpoint ");
        print(&b, l->value);
        print(&b, " has no url");
    }
    iz off = named ? l->valbeg : l->keybeg;
    cfgreport(ini, perm, f, l, INI_WARNING, off, finish(&b));
}

// A role's tools that the schema finds odd, judged again without the
// words that name the user's own commands or the tools of the user's
// plugins, ptools (-NAME too), so that only a word naming nothing is
// reported, and then with those named among what it may be.
static void cfgrolecmds(Ini *ini, Arena *perm, IniFile *f, IniFile *user,
                        IniLine *l, CfgKey *key, Slice<Str> ptools)
{
    Slice<Str> cmds = cfgcommands(perm, user);
    iz         ncmd = cmds.len;
    for (iz i = 0; i < ptools.len; i++) {
        b32 seen = 0;
        for (iz j = 0; j<ncmd && !seen; j++) {
            seen = cmds[j] == ptools[i];
        }
        if (!seen) {
            cmds = push(perm, cmds, ptools[i]);
        }
    }
    Str v = l->value;
    if (cmds.len) {
        Buf b(perm, v.len);
        for (Str rest = v; rest.len;) {
            Str  w    = cfgnextword(&rest);
            b32  mine = 0;
            for (iz i = 0; w.len && i<cmds.len && !mine; i++) {
                mine = cfglistword(w) == cmds[i];
            }
            if (w.len && !mine) {
                print(&b, b.len ? Str(" ") : Str(""));
                print(&b, w);
            }
        }
        v = finish(&b);
        if (cfgjudge(key, v, f!=user) == CFG_OK) {
            return;
        }
    }
    Str msg = {};
    if (!cfgmuted(f)) {
        Str problem = cfgproblem(perm, key, v, f!=user);
        Str lead    = ncmd==cmds.len ? Str(", or one of your commands: ")
                    : ncmd ? Str(", or one of your commands or your plugins' tools: ")
                    : Str(", or one of your plugins' tools: ");
        Buf b(perm, problem.len + 64);
        print(&b, problem);
        for (iz i = 0; i < cmds.len; i++) {
            print(&b, i ? Str(", ") : lead);
            print(&b, cmds[i]);
        }
        msg = finish(&b);
    }
    cfgreport(ini, perm, f, l, INI_WARNING, l->valbeg, msg);
}

static void cfgkeyline(Ini *ini, Arena *perm, IniFile *f, IniFile *user,
                       IniLine *l, Slice<Str> ptools)
{
    IniSection *s = l->section;
    CfgKind    *k = cfgkind(s->kind);
    if (!k || k->named!=(s->name.len>0)) {
        return;  // reported at the header
    }

    CfgKey *key = cfgkey(s->kind, l->key);
    if (!key && cfgmuted(f)) {
        cfgreport(ini, perm, f, l, INI_WARNING, 0, {});
        return;
    } else if (!key && s->kind=="plugin" && l->key=="hosts") {
        cfgreport(ini, perm, f, l, INI_WARNING, l->keybeg,  // a key up to 0.27
                  "no longer used, so remove it: a plugin's requests may go to any host");
        return;
    } else if (!key) {
        Buf b(perm, 128);
        print(&b, "unknown key \"");
        print(&b, l->key);
        if (s->kind.len) {
            print(&b, "\" in [");
            print(&b, s->kind);
            print(&b, "]");
        } else {
            print(&b, "\" at the top level");
        }
        CfgKey *near = 0;
        iz      best = l->key.len<=4 ? 1 : 2;
        for (iz i = 0; i < countof(cfgschema); i++) {
            CfgKey *o = &cfgschema[i];
            iz      d = cfgdistance(l->key, o->key);
            if (o->kind==s->kind && d<=best) {
                near = o;
                best = d - 1;
            }
        }
        if (near) {
            print(&b, "; did you mean ");
            print(&b, near->key);
            putbyte(&b, '?');
        } else {
            for (iz i = 0; i < countof(cfgschema); i++) {
                CfgKey *o = &cfgschema[i];
                if (o->key==l->key && o->kind.len) {
                    print(&b, "; it belongs in [");
                    print(&b, o->kind);
                    print(&b, cfgkind(o->kind)->named ? Str(" NAME]")
                                                      : Str("]"));
                    break;
                }
            }
        }
        cfgreport(ini, perm, f, l, INI_WARNING, l->keybeg, finish(&b));
        return;
    } else if (key->type==CFG_TEMPLATE && !cfgtemplatename(l->key).len) {
        cfgreport(ini, perm, f, l, INI_ERROR, l->keybeg,
                  "expected template.NAME, NAME letters, digits and _ "
                  "but not a digit first, so this is ignored");
        return;
    } else if (s->kind=="command" && l->key=="usage.") {
        cfgreport(ini, perm, f, l, INI_ERROR, l->keybeg,
                  "expected usage.NAME, so this is ignored");
        return;
    }

    b32 shared = f != user;
    if (cfgsealed(user, f, s->kind, s->name)) {
        Str msg = {};
        if (!cfgmuted(f)) {
            Buf b(perm, 128);
            print(&b, "ignored, as your own file defines [");
            print(&b, s->kind);
            if (s->name.len) {
                putbyte(&b, ' ');
                print(&b, s->name);
            }
            print(&b, s->kind=="mcp" ? Str("] by its url or command")
                                     : Str("] by its search or url"));
            print(&b, ", which an included file cannot change");
            msg = finish(&b);
        }
        cfgreport(ini, perm, f, l, INI_ERROR, l->keybeg, msg);
        return;
    }
    if ((s->kind=="role" || s->kind=="plan") && l->key=="prompt_file" &&
            trim(l->value).len && cfgfromweb(f)) {
        cfgreport(ini, perm, f, l, INI_ERROR, l->valbeg,
                  cfgmuted(f) ? Str{} :
                  Str("a prompt file in an include by URL is ignored, since "
                      "it could send any of your files to the model: set it "
                      "in your own file or a local include"));
        return;
    }
    if (l->key=="url" && cfgbuiltin(s) && trim(l->value).len) {
        cfgreport(ini, perm, f, l, INI_WARNING, l->keybeg,
                  cfgmuted(f) ? Str{} :
                  Str("unused: Prospero's window runs the built-in model, "
                      "which has no url"));
        return;
    }
    i32 j = cfgjudge(key, l->value, shared);
    if (j==CFG_ODD && s->kind=="role" && l->key=="tools") {
        cfgrolecmds(ini, perm, f, user, l, key, ptools);
    } else if (j != CFG_OK) {
        Str msg = {};
        i32 sev = j==CFG_BAD ? INI_ERROR : INI_WARNING;
        if (!cfgmuted(f)) {
            msg = cfgproblem(perm, key, l->value, shared);
        }
        cfgreport(ini, perm, f, l, sev, l->valbeg, msg);
    } else if (!shared && s->kind=="command" && cfgusagekey(l->key) &&
               trim(l->value).len) {
        // A form that does not parse is reported where it fails, a
        // literal (inidiag keeps the pointer)
        Str       base = cfgcmdbase(user, s);
        i32       col  = 0;
        b32       wr   = 0;
        Str       why  = cmdlint(*perm, l->value, s->name, base.len ? base : s->name,
                                 HOST_WINDOWS, &col, &wr);
        IniEntry *ro   = cfgheeded(user, s, "readonly");
        if (why.data) {
            cfgreport(ini, perm, f, l, INI_ERROR, cfgrawcol(l, col), why);
        } else if (wr && ro && cfgbool(trim(ro->value))==1) {
            cfgreport(ini, perm, f, l, INI_ERROR, l->valbeg,
                      Str("a write placeholder, but readonly = yes says the "
                          "command changes nothing, so it is not offered"));
        }
    }
}

// Report a model's like, e, when its chain comes back to the model, or
// runs past CFG_LIKEMAX models. A chain that runs into a cycle of other
// models is theirs to report.
static void cfglikecheck(Ini *ini, Arena *perm, Str name, IniEntry *e)
{
    Str chain[CFG_LIKEMAX];
    Str next  = {};
    i32 len   = cfglikechain(ini, name, chain, &next);
    b32 cycle = next.len && next==name;
    b32 deep  = len==CFG_LIKEMAX && next.len;
    for (i32 i = 0; deep && i < len; i++) {
        deep = !(chain[i] == next);
    }
    if (!cycle && !deep) {
        return;
    }
    Str msg = {};
    if (!cfgmuted(e->file)) {
        Buf b(perm, 128);
        if (cycle) {
            print(&b, "like makes a cycle, ");
            for (i32 i = 0; i < len; i++) {
                print(&b, chain[i]);
                print(&b, " -> ");
            }
            print(&b, name);
            print(&b, ", so settings are taken once around it");
        } else {
            print(&b, "like makes a chain of more than ");
            print(&b, (i64)CFG_LIKEMAX);
            print(&b, " models, so settings are not taken past ");
            print(&b, chain[len-1]);
        }
        msg = finish(&b);
    }
    cfgreport(ini, perm, e->file, e->line, INI_WARNING, e->line->valbeg, msg);
}

// Check a load against the schema, adding diagnostics to it. The user's
// file may be null.
// Whether an [mcp] key is one a section with no command or url never
// gives a project's server of its name, which that name alone matches
// (any project may name a server after one of the user's).
static b32 cfgnotoverlay(Str key)
{
    return key=="trust" || key=="token" || key=="client_id" ||
           key=="client_secret" || key=="scope" || key=="client_name" ||
           key=="redirect_uri" || key=="cwd" || startswith(key, "header.") ||
           startswith(key, "env.");
}

// The built-in roles, what each is where a [role NAME] section over it
// leaves a key out (findrole, in engine.cpp).
static struct {
    Str name;
    Str desc;
    Str prompt;
    Str tools;     // null for every tool
} builtinroles[] = {
    {
        "explore",
        "Finds and reads code to answer a question, and reports what it "
        "found; it cannot change files or use the shell",
        "Explore the code to answer the question you were given: find what "
        "is relevant with grep and glob, read it, and report what you "
        "found, with file paths and line numbers. You can only read: you "
        "cannot change files or use the shell.",
        "read grep glob skill",
    },
    {
        "general",
        "Does any task, with every tool",
        "",
        {},
    },
};

// A built-in role by name, its index, else -1.
static i32 cfgbuiltinrole(Str name)
{
    for (i32 i = 0; i < countof(builtinroles); i++) {
        if (builtinroles[i].name == name) {
            return i;
        }
    }
    return -1;
}

// What a built-in role has for a setting its section leaves out, null
// where that is only the schema's default, as for any other role.
static Str cfgroledflt(Str kind, Str name, Str key)
{
    i32 b = kind=="role" ? cfgbuiltinrole(name) : -1;
    Str r = b<0                ? Str{}
          : key=="description" ? builtinroles[b].desc
          : key=="prompt"      ? builtinroles[b].prompt
          : key=="tools"       ? builtinroles[b].tools : Str{};
    return r.len ? r : Str{};
}

// Whether a role by this name exists: a [role NAME] section, or a
// built-in one.
static b32 cfgisrole(Ini *ini, Str name)
{
    return cfgbuiltinrole(name)>=0 || inisection(ini, "role", name);
}

// Whether a default role that an included file chose, by the entry of the
// top-level role, is one that the user's own file has let commands out of
// the sandbox, or have the whole network: that is not the include's to
// give every new session, as a shell of such a name is not (cfgruns).
static b32 cfgroleopens(Ini *ini, IniFile *user, IniEntry *e)
{
    IniSection *s   = e && e->file!=user ? inisection(ini, "role", trim(e->value)) : 0;
    IniEntry   *box = s ? inientry(s, "sandbox") : 0;
    IniEntry   *net = s ? inientry(s, "network") : 0;
    return (box && box->file==user && cfgbool(trim(box->value))==0) ||
           (net && net->file==user && trim(net->value)=="full");
}

// The default role for a new session you start, trimmed, else empty,
// as when it names no role, or one not for an included file to choose
// (cfgvalidate warns).
static Str cfgdefaultrole(Config *c)
{
    IniEntry *e = cfgfind(c, "", "", "role").e;
    Str       r = e ? trim(e->value) : Str{};
    return r.len && cfgisrole(c->ini, r) && !cfgroleopens(c->ini, c->user, e) ? r : Str{};
}

static void cfgvalidate(Config *c, Ini *ini, IniFile *user, Arena *perm,
                        Slice<CfgPlug> plugs)
{
    Slice<Str> ptools = cfgplugtoolnames(perm, plugs);
    for (IniFile *f = ini->files; f; f = f->next) {
        for (iz i = 0; i<f->lines.len && f->ndiags<=INI_MAXDIAGS; i++) {
            IniLine *l = &f->lines[i];
            if (l->type == INI_SECTION) {
                cfgsectionline(ini, perm, f, user, l);
            } else if (l->type==INI_KEY && l->section) {
                cfgkeyline(ini, perm, f, user, l, ptools);
            }
        }
    }

    // Settings in effect: endpoints that do not exist, unset variables,
    // and the user's settings that a later include overrides
    for (IniSection *s = ini->sections; s; s = s->next) {
        for (IniEntry *e = s->keys; e; e = e->next) {
            CfgKey *k = cfgkey(s->kind, e->key);
            Str     v = trim(e->value);
            if (k && k->key=="endpoint" && v.len && !parseurl(v).ok &&
                    !inientry(inisection(ini, "endpoint", v), "url") &&
                    !cfgbuiltin(inisection(ini, "endpoint", v))) {
                Str msg = {};
                if (!cfgmuted(e->file)) {
                    msg = concat(perm, "no [endpoint ", v);
                    msg = concat(perm, msg, "] with a url, and not a URL");
                }
                cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                          e->line->valbeg, msg);
            }
            b32 sshset = inientry(s, "ssh") && trim(inientry(s, "ssh")->value).len;
            b32 wslset = inientry(s, "wsl") && trim(inientry(s, "wsl")->value).len;
            if (s->kind=="remote" && v.len && ((e->key=="wsl" && sshset) ||
                                               (e->key=="exec" && (sshset || wslset)))) {
                Str msg = {};
                if (!cfgmuted(e->file)) {
                    msg = sshset ? Str("ssh is set too, which reaches the machine, so "
                                       "this is ignored")
                                 : Str("wsl is set too, which reaches the machine, so "
                                       "this is ignored");
                }
                cfgreport(ini, perm, e->file, e->line, INI_ERROR,
                          e->line->valbeg, msg);
            }
            if (s->kind=="model" && e->key=="like" && v.len) {
                cfglikecheck(ini, perm, s->name, e);
            }
            if (s->kind=="role" && e->key=="kind" && v=="chat" &&
                    cfgbuiltinrole(s->name)>=0) {
                Str msg = {};
                if (!cfgmuted(e->file)) {
                    msg = "a built-in role does work for other sessions, so "
                          "this is ignored: a chat needs a role of its own";
                }
                cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                          e->line->valbeg, msg);
            }
            if (!s->kind.len && e->key=="role" && v.len && !cfgisrole(ini, v)) {
                Str msg = {};
                if (!cfgmuted(e->file)) {
                    msg = concat(perm, "no [role ", v);
                    msg = concat(perm, msg, "], so new sessions have none");
                }
                cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                          e->line->valbeg, msg);
            }
            if (!s->kind.len && e->key=="role" && cfgroleopens(ini, user, e)) {
                Str msg = {};
                if (!cfgmuted(e->file)) {
                    msg = concat(perm, "ignored in an included file, since your [role ", v);
                    msg = concat(perm, msg, "] lets commands have more, by its sandbox or "
                                            "network: set it in your own file");
                }
                cfgreport(ini, perm, e->file, e->line, INI_ERROR,
                          e->line->valbeg, msg);
            }
            if (s->kind=="role" && e->key=="sandbox" && cfgbool(v)==0) {
                // As the Permissions pane would not have it (pickwhy)
                IniEntry *n   = cfgheeded(user, s, "network");
                Str       net = n ? trim(n->value) : Str{};
                if (cfgheeded(user, s, "sandbox") && net.len && net!="full") {
                    Str msg = {};
                    if (!cfgmuted(e->file)) {
                        msg = concat(perm, "only the sandbox holds commands to network = ", net);
                        msg = concat(perm, msg, ", so without it they are refused");
                    }
                    cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                              e->line->valbeg, msg);
                }
            }
            if (s->kind=="ui" && e->key=="theme" && v.len && !cfghasword(k->choices, v) &&
                    !inisection(ini, "theme", v)) {
                Str msg = {};
                if (!cfgmuted(e->file)) {
                    msg = concat(perm, "no [theme ", v);
                    msg = concat(perm, msg, "], so the system's theme is used");
                }
                cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                          e->line->valbeg, msg);
            }
            if (k && k->type==CFG_SECRET && startswith(v, "file:") &&
                    cfgjudge(k, v, e->file!=user)==CFG_OK) {
                Str   path = cfgsecretfile(c->os, perm, v);
                Arena tmp  = *perm;  // the key itself kept nowhere
                if (!path.len || !cfgreadsecret(c->os, &tmp, path).len) {
                    Str msg = {};
                    if (!cfgmuted(e->file)) {
                        msg = concat(perm, path.len ? path : trim(cuthead(v, 5)),
                                     path.len ? Str(" cannot be read, or is empty")
                                              : Str(": no home directory is known"));
                    }
                    cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                              e->line->valbeg, msg);
                }
            }
            b32 adjusts = inientry(s, "tools") || inientry(s, "enabled") ||
                          inientry(s, "timeout") || inientry(s, "startup_timeout") ||
                          inientry(s, "lazy") || inientry(s, "description");
            if (s->kind=="mcp" && s->name.len && v.len && cfgnotoverlay(e->key) && adjusts &&
                    !(inientry(s, "command") && trim(inientry(s, "command")->value).len) &&
                    !(inientry(s, "url") && trim(inientry(s, "url")->value).len)) {
                Str msg = {};
                if (!cfgmuted(e->file)) {
                    Buf b(perm, 256);
                    print(&b, "[mcp ");
                    print(&b, s->name);
                    print(&b, "] has no command or url, so it only adjusts "
                              "projects' servers of that name, which never get ");
                    print(&b, e->key);
                    print(&b, ": a project chooses where they run");
                    msg = finish(&b);
                }
                cfgreport(ini, perm, e->file, e->line, INI_WARNING, e->line->keybeg, msg);
            }
            if ((s->kind=="role" || s->kind=="plan") && e->key=="prompt_file" &&
                    v.len && !cfgfromweb(e->file)) {
                Str   path = cfgpromptpath(c, perm, e);
                Arena tmp  = *perm;
                Read  r    = {};
                r.err = READ_NOTFOUND;
                if (path.len) {
                    r = os_read(c->os, &tmp, path, CFG_PROMPTMAX);
                }
                if (r.err != READ_OK) {
                    Str msg = {};
                    if (!cfgmuted(e->file)) {
                        msg = !path.len ? Str("no home directory is known")
                            : r.err==READ_TOOBIG
                            ? concat(perm, path, " is over 256 KiB, so it is ignored")
                            : concat(perm, path, " cannot be read, so it is ignored");
                    }
                    cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                              e->line->valbeg, msg);
                }
            }
            if (k && k->type==CFG_SECRET && startswith(v, "env:") &&
                    cfgjudge(k, v, 0)==CFG_OK) {
                Str name = trim(cuthead(v, 4));
                if (!os_getenv(c->os, perm, name).data) {
                    Str msg = {};
                    if (!cfgmuted(e->file)) {
                        msg = concat(perm, "environment variable ", name);
                        msg = concat(perm, msg, " is not set");
                    }
                    cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                              e->line->valbeg, msg);
                }
            }
            if (!s->kind.len && e->key=="endpoint" && v.len) {
                // A default model that names another endpoint wins
                IniEntry *me = inilookup(ini, "", "", "model");
                Cut       m  = cut(me ? trim(me->value) : Str{}, '/');
                if (m.ok && m.head.len && m.tail.len && m.head!=v &&
                        (inientry(inisection(ini, "endpoint", m.head), "url") ||
                         cfgbuiltin(inisection(ini, "endpoint", m.head)))) {
                    Str msg = {};
                    if (!cfgmuted(e->file)) {
                        msg = concat(perm, "model names endpoint ", m.head);
                        msg = concat(perm, msg, ", so this is ignored");
                    }
                    cfgreport(ini, perm, e->file, e->line, INI_WARNING,
                              e->line->valbeg, msg);
                }
            }
            for (IniEntry *o = e->older; user && e->file!=user && o;
                 o = o->older) {
                if (o->file == user) {
                    Str msg = {};
                    if (!cfgmuted(user)) {
                        Buf b(perm, 128);
                        print(&b, "overridden by ");
                        print(&b, e->file->path);
                        putbyte(&b, ':');
                        print(&b, (i64)e->line->num);
                        print(&b, ", included after this line");
                        msg = finish(&b);
                    }
                    cfgreport(ini, perm, user, o->line, INI_WARNING,
                              o->line->keybeg, msg);
                    break;
                }
            }
        }
    }
}


// SHA-256, for pins and cache file names

static u32 cfgrotr(u32 x, i32 n)
{
    return x>>n | x<<(32 - n);
}

static void cfgshablock(u32 *h, u8 *p)
{
    static u32 const k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b,
        0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
        0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7,
        0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
        0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152,
        0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
        0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
        0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
        0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    };
    u32 w[64];
    for (i32 i = 0; i < 16; i++) {
        w[i] = (u32)p[4*i]<<24 | (u32)p[4*i+1]<<16 | (u32)p[4*i+2]<<8 |
               (u32)p[4*i+3];
    }
    for (i32 i = 16; i < 64; i++) {
        u32 s0 = cfgrotr(w[i-15], 7) ^ cfgrotr(w[i-15], 18) ^ w[i-15]>>3;
        u32 s1 = cfgrotr(w[i-2], 17) ^ cfgrotr(w[i-2], 19) ^ w[i-2]>>10;
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }

    u32 v[8];  // a through h
    for (i32 i = 0; i < 8; i++) {
        v[i] = h[i];
    }
    for (i32 i = 0; i < 64; i++) {
        u32 a  = v[0];
        u32 e  = v[4];
        u32 s1 = cfgrotr(e, 6) ^ cfgrotr(e, 11) ^ cfgrotr(e, 25);
        u32 ch = (e & v[5]) ^ (~e & v[6]);
        u32 t1 = v[7] + s1 + ch + k[i] + w[i];
        u32 s0 = cfgrotr(a, 2) ^ cfgrotr(a, 13) ^ cfgrotr(a, 22);
        u32 mj = (a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]);
        for (i32 j = 7; j > 0; j--) {
            v[j] = v[j-1];
        }
        v[4] += t1;
        v[0]  = t1 + s0 + mj;
    }
    for (i32 i = 0; i < 8; i++) {
        h[i] += v[i];
    }
}

// An incremental SHA-256: sha256put any number of times, then sha256hex.
struct Sha256 {
    u32 h[8];
    u8  buf[64];
    u64 len;  // bytes put
};

static Sha256 sha256init()
{
    Sha256 r = {};
    u32 const iv[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };
    for (i32 i = 0; i < 8; i++) {
        r.h[i] = iv[i];
    }
    return r;
}

static void sha256put(Sha256 *c, Str s)
{
    iz used = (iz)(c->len % 64);
    iz i    = 0;
    c->len += (u64)s.len;
    if (used) {
        iz n = 64-used < s.len ? 64-used : s.len;
        copybytes(c->buf+used, s.data, n);
        i = n;
        if (used+n < 64) {
            return;
        }
        cfgshablock(c->h, c->buf);
    }
    for (; s.len-i >= 64; i += 64) {
        cfgshablock(c->h, s.data+i);
    }
    if (i < s.len) {
        copybytes(c->buf, s.data+i, s.len-i);
    }
}

// The digest of everything put, as 64 lowercase hex digits.
static Str sha256hex(Arena *perm, Sha256 c)
{
    u64 bits = c.len * 8;
    iz  used = (iz)(c.len % 64);
    u8  tail[128] = {};
    iz  n    = used<56 ? 64 : 128;
    copybytes(tail, c.buf, used);
    tail[used] = 0x80;
    for (i32 i = 0; i < 8; i++) {
        tail[n-1-i] = (u8)(bits >> (8*i));
    }
    for (iz i = 0; i < n; i += 64) {
        cfgshablock(c.h, tail+i);
    }
    Buf b(perm, 64);
    for (i32 i = 0; i < 8; i++) {
        printhex(&b, c.h[i], 8);
    }
    return finish(&b);
}

// SHA-256 of s, as 64 lowercase hex digits.
static Str cfgsha256(Arena *perm, Str s)
{
    Sha256 c = sha256init();
    sha256put(&c, s);
    return sha256hex(perm, c);
}

// Whether a module's export section, sec, exports a function by name.
static b32 cfgexports(Str sec, Str name)
{
    iz  at = 0;
    i64 n  = cfgleb(sec, &at);
    for (i64 i = 0; i < n; i++) {
        i64 len = cfgleb(sec, &at);
        if (len<0 || len>sec.len-at) {
            return 0;
        }
        Str got = {sec.data+at, (iz)len};
        at += (iz)len;
        if (at >= sec.len) {
            return 0;
        }
        u8  kind = sec[at++];
        i64 idx  = cfgleb(sec, &at);
        if (idx < 0) {
            return 0;
        } else if (kind==0 && got==name) {
            return 1;
        }
    }
    return 0;
}

// Which handlers a plugin's module exports, into p.
static void cfgplugexports(Os *os, Arena scratch, CfgPlug *p)
{
    // Its sections: an id, a size, the bytes
    for (i64 at = 8, n = 0; at<p->read.size && n<CFG_SECTIONSMAX; n++) {
        Arena t    = scratch;
        Read  rd   = os_readat(os, &t, p->path, at, 6);
        iz    k    = 1;
        i64   size = rd.err ? -1 : cfgleb(rd.data, &k);
        if (size<0 || at+k+size>rd.size) {
            return;
        } else if (rd.data[0]==7 && size<=CFG_EXPORTSMAX) {
            Read sec = os_readat(os, &t, p->path, at+k, (iz)size);
            p->judge   = !sec.err && cfgexports(sec.data, "prospero_on_tool_call");
            p->observe = !sec.err && cfgexports(sec.data, "prospero_on_record");
            p->service = !sec.err && cfgexports(sec.data, "prospero_service");
            return;
        }
        at += k + size;
    }
}

// What a thin engine needs of an own plugin's module besides, into p:
// its SHA-256 and size, read in pieces.
static void cfgplughash(Os *os, Arena *a, Arena scratch, CfgPlug *p)
{
    Sha256 h   = sha256init();
    i64    off = 0;
    for (;;) {
        Arena t  = scratch;
        Read  rd = os_readat(os, &t, p->path, off, 1<<16);
        if (rd.err || rd.size>CFG_WASMMAX) {
            return;  // unread: offered with its problem
        }
        sha256put(&h, rd.data);
        off += rd.data.len;
        if (!rd.data.len || off>=rd.size) {
            p->size = off;
            break;
        }
    }
    p->sha = sha256hex(a, h);
}

// Whether names has name.
static b32 cfghasname(Slice<Str> names, Str name)
{
    for (iz i = 0; i < names.len; i++) {
        if (names[i] == name) {
            return 1;
        }
    }
    return 0;
}

// A copy of a delivered plugin, in a.
static CfgGift *cfggiftclone(Arena *a, CfgGift *g)
{
    CfgGift *r = alloc<CfgGift>(a);
    *r = *g;
    r->name     = clone(a, g->name);
    r->from     = clone(a, g->from);
    r->path     = clone(a, g->path);
    r->sha      = clone(a, g->sha);
    r->manifest = g->manifest.data ? clone(a, g->manifest) : Str{};
    r->problem  = clone(a, g->problem);
    r->config   = clone(a, g->config);
    r->secrets  = {};
    for (iz i = 0; i < g->secrets.len; i++) {
        r->secrets = push(a, r->secrets, clone(a, g->secrets[i]));
    }
    r->hosts = {};
    for (iz i = 0; i < g->hosts.len; i++) {
        r->hosts = push(a, r->hosts, clone(a, g->hosts[i]));
    }
    r->skoff = {};
    for (iz i = 0; i < g->skoff.len; i++) {
        r->skoff = push(a, r->skoff, clone(a, g->skoff[i]));
    }
    r->skhidden = {};
    for (iz i = 0; i < g->skhidden.len; i++) {
        r->skhidden = push(a, r->skhidden, clone(a, g->skhidden[i]));
    }
    return r;
}

// URL includes
//
// The reader asks for an include's text through cfgsource, which reads
// the cache only. Fetches run in slots, each request on a platform
// thread posting to the Config's mailbox: its own at startup, where
// newconfig waits on it (cfgwait), then the engine's (cfgattach), whose
// thread hands over the records (cfgrecord) and wakes for deadlines
// (cfgnext, cfgtimeout). A fetch that ends with something new for a
// load reloads, and every load marks what is due and starts it, so
// nested includes follow their parents.

static i32  get32(Str);
static void cfgload(Config *, Arena);

// An age in milliseconds as "5 seconds", "1 minute", "3 hours" or "2
// days": whole units, the largest that fits.
static void printcfgage(Buf *b, i64 ms)
{
    static Str const names[] = {"second", "minute", "hour", "day"};
    static i64 const sizes[] = {1000, 60*1000, 3600*1000, 86400*1000};
    i32 u = 3;
    for (; u>0 && ms<sizes[u]; u--) {}
    i64 n = (ms<0 ? 0 : ms) / sizes[u];
    print(b, n);
    putbyte(b, ' ');
    print(b, names[u]);
    if (n != 1) {
        putbyte(b, 's');
    }
}

// A cached copy, as stored: "prospero include 1", then "key value" lines
// for url, fetched (Unix epoch ms), and the etag and modified validators
// when the server gave them, a blank line, and the text.
struct CfgCache {
    Str url;
    Str etag;
    Str mod;
    Str body;
    i64 fetched;
    b32 ok;
};

static Str cfgcachepath(Config *c, Arena *a, Str url)
{
    return join(a, c->cache, cfgsha256(a, url));
}

// The cached copy of a URL, if the cache has a well-formed one.
static CfgCache cfgreadcache(Config *c, Arena *perm, Str url)
{
    CfgCache r = {};
    if (!c->cache.len) {
        return r;
    }
    Str  path = cfgcachepath(c, perm, url);
    Read rd   = os_read(c->os, perm, path, CFG_FETCHMAX + (1<<14));
    if (rd.err) {
        return r;
    }
    Cut line = cut(rd.data, '\n');
    if (!(line.head == "prospero include 1")) {
        return r;
    }
    for (;;) {
        line = cut(line.tail, '\n');
        if (!line.ok) {
            return r;  // no blank line: cut short
        } else if (!line.head.len) {
            break;
        }
        Cut kv = cut(line.head, ' ');
        if (kv.head == "url") {
            r.url = kv.tail;
        } else if (kv.head == "fetched") {
            r.fetched = parseint(kv.tail).val;
        } else if (kv.head == "etag") {
            r.etag = kv.tail;
        } else if (kv.head == "modified") {
            r.mod = kv.tail;
        }
    }
    r.body = line.tail.data ? line.tail : Str("");
    r.ok   = r.url==url && r.body.len<=CFG_FETCHMAX;
    return r;
}

// Replace a URL's cached copy atomically.
static b32 cfgwritecache(Config *c, Arena scratch, CfgCache *k)
{
    iz  cap = 256 + k->url.len + k->etag.len + k->mod.len + k->body.len;
    Buf b(&scratch, cap);
    print(&b, "prospero include 1\nurl ");
    print(&b, k->url);
    print(&b, "\nfetched ");
    print(&b, k->fetched);
    if (k->etag.len) {
        print(&b, "\netag ");
        print(&b, k->etag);
    }
    if (k->mod.len) {
        print(&b, "\nmodified ");
        print(&b, k->mod);
    }
    print(&b, "\n\n");
    print(&b, k->body);
    Str text = finish(&b);
    Str path = cfgcachepath(c, &scratch, k->url);
    return os_mkdirs(c->os, scratch, c->cache) &&
           os_write(c->os, scratch, path, text);
}

// A URL's record, or with add a new one at the end. Null if there is
// none, or no room.
static CfgUrl *cfgurl(Config *c, Str url, b32 add)
{
    for (CfgUrl *u = c->urls; u; u = u->next) {
        if (u->url == url) {
            return u;
        }
    }
    if (!add || !fits(&c->keep, (iz)sizeof(CfgUrl) + url.len + 64)) {
        return 0;
    }
    CfgUrl *u = alloc<CfgUrl>(&c->keep);
    u->url = clone(&c->keep, url);
    if (c->lasturl) {
        c->lasturl->next = u;
    } else {
        c->urls = u;
    }
    c->lasturl = u;
    return u;
}

// Keep a copy of s, a pin or a hash, in *dst unless it is there already.
static void cfgkeep(Config *c, Str *dst, Str s)
{
    if (*dst == s && !dst->data==!s.data) {
        return;
    } else if (!s.data) {
        *dst = {};
    } else if (fits(&c->keep, s.len)) {
        *dst = clone(&c->keep, s);
    }
}

// Copy s into a slot's buffer of cap bytes as *dst, or set *dst null
// and return 0 if it is empty or too long.
static b32 cfghold(Str *dst, u8 *buf, iz cap, Str s)
{
    *dst = {};
    if (!s.len || s.len>cap) {
        return 0;
    }
    copybytes(buf, s.data, s.len);
    *dst = {buf, s.len};
    return 1;
}

// The text of a URL include for the reader (Ini.fetch): its cached copy
// if there is one, and it matches the pin, with a diagnostic if the
// latest fetch failed; otherwise none, saying why.
static IniSource cfgsource(void *ctx, Arena *perm, Str url, Str pin)
{
    Config   *c = (Config *)ctx;
    IniSource r = {};
    r.severity  = INI_WARNING;
    CfgUrl   *u = c->cache.len ? cfgurl(c, url, 1) : 0;
    if (!u) {
        Buf b(perm, 64 + url.len);
        print(&b, "cannot include ");
        print(&b, url);
        print(&b, c->cache.len ? Str(" (too many URLs)")
                               : Str(" (no state directory for a cache)"));
        r.msg = finish(&b);
        return r;
    }
    u->seen = c->loading;
    cfgkeep(c, &u->want, pin);

    CfgCache k   = cfgreadcache(c, perm, url);
    Str      sha = k.ok ? cfgsha256(perm, k.body) : Str{};
    b32      use = k.ok && (!pin.data || sha==pin);
    u->cached  = use;
    u->fetched = use ? k.fetched : 0;
    cfgkeep(c, &u->sha, use ? sha : Str{});

    // A failure since the copy was fetched (by this process or another),
    // unless against another pin
    b32 failed = u->errlen && (!use || u->failedat>=k.fetched) &&
                 (!u->pinbad || u->pin==pin);
    Buf b(perm, 256 + url.len);
    if (failed && u->pinbad) {
        r.severity = INI_ERROR;
        print(&b, url);
        print(&b, " does not match its pin: ");
        print(&b, Str{u->err, u->errlen});
    } else if (failed) {
        print(&b, "cannot fetch ");
        print(&b, url);
        print(&b, " (");
        print(&b, Str{u->err, u->errlen});
        putbyte(&b, ')');
    } else if (!use && k.ok) {
        print(&b, "the cached copy of ");
        print(&b, url);
        print(&b, " does not match its pin");
    } else if (!use) {
        print(&b, url);
        print(&b, " is not fetched yet");
    }
    if (b.len && use) {
        print(&b, "; using the copy fetched ");
        printcfgage(&b, os_time(c->os) - k.fetched);
        print(&b, " ago");
    } else if (b.len) {
        print(&b, ", include skipped");
    }
    r.msg  = b.len ? finish(&b) : Str{};
    r.data = use ? k.body : Str{};
    return r;
}

// A free slot, made with the first fetch, or null.
static CfgSlot *cfgfreeslot(Config *c)
{
    if (!c->slots) {
        iz need = CFG_FETCHES*((iz)sizeof(CfgSlot) + CFG_FETCHMAX + 64);
        if (!fits(&c->keep, need)) {
            return 0;
        }
        c->slots = alloc<CfgSlot>(&c->keep, CFG_FETCHES);
        for (i32 i = 0; i < CFG_FETCHES; i++) {
            c->slots[i].body = allocbytes(&c->keep, CFG_FETCHMAX);
        }
    }
    for (i32 i = 0; i < CFG_FETCHES; i++) {
        if (!c->slots[i].u) {
            return &c->slots[i];
        }
    }
    return 0;
}

// Request a slot's URL (at), or should the request not start, arrange
// for it to fail at the next cfgtimeout.
static void cfgsend(Config *c, CfgSlot *s, Arena scratch)
{
    i64 now  = os_ticks(c->os);
    i64 left = (s->deadline - now) / 1000;
    i64 most = CFG_CONNECTMS;
    Buf h(&scratch, 1024);
    print(&h, "User-Agent: prospero/" PROSPERO_VERSION "\r\nAccept: */*\r\n");
    if (s->oldetag.len) {
        print(&h, "If-None-Match: ");
        print(&h, s->oldetag);
        print(&h, "\r\n");
    }
    if (s->oldmod.len) {
        print(&h, "If-Modified-Since: ");
        print(&h, s->oldmod);
        print(&h, "\r\n");
    }

    HttpReq r = {};
    r.method    = "GET";
    r.url       = s->at;
    r.headers   = finish(&h);
    r.connectms = (i32)(left<1 ? 1 : left<most ? left : most);
    r.readms    = 0;  // the deadline covers it
    r.maxbytes  = CFG_FETCHMAX;
    r.mbox      = c->mbox;
    r.id        = s->id = (u64)1<<63 | ++c->nextid;
    s->status   = 0;
    s->len      = 0;
    s->etag     = {};
    s->mod      = {};
    s->location = {};
    s->http     = os_http(c->os, &r, scratch);
    if (!s->http) {
        Str why = os_lasterr(c->os, &scratch);
        why = takehead(why, why.len<countof(s->errbuf) ? why.len : countof(s->errbuf));
        cfghold(&s->err, s->errbuf, countof(s->errbuf), why);
        s->deadline = now;
    }
}

// Start fetching a URL in a free slot. The validators of a cached copy
// make it conditional, if the copy would be used.
static void cfgstart(Config *c, CfgSlot *s, CfgUrl *u, Arena scratch)
{
    i64 now = os_ticks(c->os);
    s->u         = u;
    s->http      = 0;
    s->began     = now;
    s->deadline  = now + CFG_FETCHTIME;
    s->cutoff    = 0;
    s->redirects = 0;
    s->oldetag   = {};
    s->oldmod    = {};
    s->err       = {};
    if (c->net==CFG_NETWAIT && c->waitby<s->deadline) {
        s->deadline = c->waitby;
    }
    u->slot      = s;
    u->due       = 0;
    u->tried     = 1;
    u->attempted = now;
    cfgkeep(c, &u->pin, u->want);
    cfghold(&s->pin, s->pinbuf, countof(s->pinbuf), u->want);

    CfgCache k = cfgreadcache(c, &scratch, u->url);
    if (k.ok && (!s->pin.len || cfgsha256(&scratch, k.body)==s->pin)) {
        cfghold(&s->oldetag, s->oldetagbuf, countof(s->oldetagbuf), k.etag);
        cfghold(&s->oldmod, s->oldmodbuf, countof(s->oldmodbuf), k.mod);
    }
    if (!cfghold(&s->at, s->atbuf, countof(s->atbuf), u->url)) {
        cfghold(&s->err, s->errbuf, countof(s->errbuf), "URL too long");
        s->deadline = now;
        return;
    }
    cfgsend(c, s, scratch);
}

// Start due fetches while slots are free, and at startup only until
// the wait is over.
static void cfgpump(Config *c, Arena scratch)
{
    for (CfgUrl *u = c->urls; u; u = u->next) {
        if (!u->due || u->slot) {
            continue;
        } else if (u->seen != c->rev) {
            u->due = 0;  // no longer included
            continue;
        } else if (c->net==CFG_NETWAIT && os_ticks(c->os)>=c->waitby) {
            return;
        }
        CfgSlot *s = cfgfreeslot(c);
        if (!s && !c->slots) {
            u->due = 0;  // no memory for fetches
            continue;
        } else if (!s) {
            return;
        }
        cfgstart(c, s, u, scratch);
    }
}

// Mark the current load's URL includes due for a fetch, then start what
// slots allow. Due: one not fetched since the Config was made, or one
// without a usable copy whose pin changed since its last fetch; while
// live, also every one with force, and each once its interval is over;
// at startup, only those without a usable copy. Without the network or
// a cache, nothing is.
static void cfgrefresh(Config *c, Arena scratch, b32 force)
{
    if (c->net==CFG_NETNONE || c->net==CFG_NETLATER || !c->cache.len) {
        return;
    }
    i64 now = os_ticks(c->os);
    for (CfgUrl *u = c->urls; u; u = u->next) {
        if (u->seen!=c->rev || u->slot) {
            continue;
        }
        b32 due = !u->tried || (!u->cached && !(u->want==u->pin));
        if (c->net == CFG_NETLIVE) {
            due |= force || now-u->attempted>=c->every;
        } else {
            due &= !u->cached;
        }
        u->due |= due;
    }
    cfgpump(c, scratch);
}

// End a slot's request: follow a redirect, or record the outcome, free
// the slot, start what is due, and reload if a load would see anything
// new: other text, a failure that began or ended, or a pin newly met.
static void cfgdone(Config *c, CfgSlot *s, Arena scratch, i32 err, Str text)
{
    CfgUrl *u       = s->u;
    i64     now     = os_time(c->os);
    i32     st      = s->status;
    b32     moved   = st==301 || st==302 || st==303 || st==307 || st==308;
    Str     why     = {};  // null on success
    Str     sha     = {};  // of new text
    b32     pinbad  = 0;
    if (s->http) {
        os_httpfree(c->os, s->http);
        s->http = 0;
    }

    if (s->cutoff) {
        Buf b(&scratch, 64);
        print(&b, "timed out after ");
        printcfgage(&b, (s->cutoff + 500000)/1000000*1000);
        why = finish(&b);
    } else if (err == HTTP_ETOOBIG) {
        why = "larger than 1 MiB";
    } else if (err != HTTP_OK) {
        why = trim(text).len ? trim(text) : Str("the connection failed");
    } else if (moved) {
        Str next = {};
        if (s->location.len) {
            next = iniurlresolve(&scratch, s->at, s->location);
        }
        if (s->redirects == CFG_REDIRECTS) {
            why = "more than 5 redirects";
        } else if (!next.data) {
            why = "redirected without an http or https URL";
        } else if (startswith(s->at, "https:") && startswith(next, "http:")) {
            why = "redirected from https to http";
        } else if (!cfghold(&s->at, s->atbuf, countof(s->atbuf), next)) {
            why = "redirected to a URL too long";
        } else {
            s->redirects++;
            cfgsend(c, s, scratch);
            return;
        }
    } else if (st==304 && (s->oldetag.len || s->oldmod.len)) {
        CfgCache k = cfgreadcache(c, &scratch, u->url);
        k.fetched = now;
        k.etag    = s->etag.len ? s->etag : k.etag;
        k.mod     = s->mod.len ? s->mod : k.mod;
        if (!k.ok) {
            why = "not modified, but its cached copy is gone";
        } else if (!cfgwritecache(c, scratch, &k)) {
            why = "cannot write its cached copy";
        }
    } else if (st == 200) {
        Str body = {s->body, s->len};
        sha = cfgsha256(&scratch, body);
        if (s->pin.len && !(sha == s->pin)) {
            why    = concat(&scratch, "its sha256 is ", sha);
            pinbad = 1;
        } else {
            CfgCache k = {};
            k.url     = u->url;
            k.etag    = s->etag;
            k.mod     = s->mod;
            k.body    = body;
            k.fetched = now;
            if (!cfgwritecache(c, scratch, &k)) {
                why = "cannot write its cached copy";
            }
        }
    } else {
        Buf b(&scratch, 32);
        print(&b, "HTTP ");
        print(&b, (i64)st);
        why = finish(&b);
    }

    Str olderr = clone(&scratch, {u->err, u->errlen});
    b32 oldpin = u->pinbad;
    b32 reload = 0;
    if (why.data) {
        why = takehead(why, why.len<countof(u->err) ? why.len : countof(u->err));
        copybytes(u->err, why.data, why.len);
        u->errlen   = why.len;
        u->failedat = now;
        u->pinbad   = pinbad;
    } else {
        reload      = !u->cached || (sha.data && !(sha == u->sha));
        u->errlen   = 0;
        u->failedat = 0;
        u->pinbad   = 0;
        u->fetched  = now;
        if (sha.data) {
            cfgkeep(c, &u->sha, sha);
        }
    }
    reload |= !(olderr == Str{u->err, u->errlen}) || oldpin!=u->pinbad;
    s->u    = 0;
    u->slot = 0;
    cfgpump(c, scratch);
    if (reload) {
        cfgload(c, scratch);
    }
}

// Take a record of a fetch from the Config's mailbox. Returns 0 if it
// is not one, by its id. Ending a fetch may reload.
static b32 cfgrecord(Config *c, Arena scratch, Record r)
{
    if (!(r.id >> 63)) {
        return 0;
    }
    CfgSlot *s = 0;
    for (i32 i = 0; c->slots && i < CFG_FETCHES; i++) {
        CfgSlot *t = &c->slots[i];
        s = t->u && t->http && t->id==r.id ? t : s;
    }
    if (!s) {
        return 1;  // of a request given up on
    }

    switch (r.type) {
    case HTTP_HEAD: {
        Str head = cuthead(r.data, 4);
        s->status = get32(r.data);
        for (Str rest = head; rest.len;) {
            Cut line = cut(rest, '\n');
            Cut kv   = cut(line.head, ':');
            Str name = trim(kv.head);
            Str v    = trim(kv.tail);
            rest = line.tail;
            if (!kv.ok) {
                continue;  // WinHTTP's status line
            } else if (equalfold(name, "location")) {
                cfghold(&s->location, s->locbuf, countof(s->locbuf), v);
            } else if (equalfold(name, "etag")) {
                cfghold(&s->etag, s->etagbuf, countof(s->etagbuf), v);
            } else if (equalfold(name, "last-modified")) {
                cfghold(&s->mod, s->modbuf, countof(s->modbuf), v);
            }
        }
    } break;
    case HTTP_BODY:
        if (s->status==200 && r.data.len<=CFG_FETCHMAX-s->len) {
            copybytes(s->body+s->len, r.data.data, r.data.len);
            s->len += r.data.len;
        }
        break;
    case HTTP_DONE:
        cfgdone(c, s, scratch, get32(r.data), cuthead(r.data, 4));
        break;
    }
    return 1;
}

// The earliest deadline of the fetches under way in os_ticks, or I64MAX
// if none is.
static i64 cfgnext(Config *c)
{
    i64 r = I64MAX;
    for (i32 i = 0; c->slots && i < CFG_FETCHES; i++) {
        CfgSlot *s = &c->slots[i];
        r = s->u && s->deadline<r ? s->deadline : r;
    }
    return r;
}

// Cancel fetches at their deadlines, and end those that could not
// start, or whose cancel went unanswered.
static void cfgtimeout(Config *c, Arena scratch)
{
    for (i32 i = 0; c->slots && i < CFG_FETCHES; i++) {
        CfgSlot *s   = &c->slots[i];
        i64      now = os_ticks(c->os);
        if (!s->u || s->deadline>now) {
            continue;
        } else if (!s->http) {
            cfgdone(c, s, scratch, HTTP_ECONNECT, s->err);
        } else if (!s->cutoff) {
            s->cutoff   = now>s->began ? now-s->began : 1;
            s->deadline = now + CFG_GRACE;
            os_httpcancel(c->os, s->http);
        } else {
            cfgdone(c, s, scratch, HTTP_ECANCEL, {});
        }
    }
}

// Whether fetches are under way or due.
static b32 cfgbusy(Config *c)
{
    if (cfgnext(c) != I64MAX) {
        return 1;
    }
    for (CfgUrl *u = c->urls; u; u = u->next) {
        if (u->due && u->seen==c->rev) {
            return 1;
        }
    }
    return 0;
}

// At startup: wait for the fetches the first load started, and those
// the loads they cause start, none past waitby.
static void cfgwait(Config *c, Arena scratch)
{
    for (;;) {
        i64 next = cfgnext(c);
        if (next == I64MAX) {
            return;
        }
        i64 wait = (next - os_ticks(c->os) + 999) / 1000;
        if (wait > 0) {
            mailwait(c->mbox, (i32)(wait<60000 ? wait : 60000));
        }
        Mail m = mailtake(c->mbox);
        for (Record r; (r = mailnext(&m)).ok;) {
            cfgrecord(c, scratch, r);
        }
        cfgtimeout(c, scratch);
    }
}

// Hand fetching to the engine: records go to its mailbox, which it
// gives to cfgrecord, and refreshes run in the background, each URL's
// at most once every interval but on demand. A Config made without
// fetching stays without.
static void cfgattach(Config *c, Mailbox *mbox, i64 every)
{
    if (c->net != CFG_NETNONE) {
        c->net   = CFG_NETLIVE;
        c->mbox  = mbox;
        c->every = every>0 ? every : CFG_REFRESH;
    }
}


// Loading

// The user's home: $HOME, else on Windows %USERPROFILE%, which is what
// w64devkit and the like set HOME to, so that a program started from
// Explorer, with no HOME, finds the same files as one started there.
static Str userhome(Os *os, Arena *a)
{
    Str home = os_getenv(os, a, "HOME");
    if (!home.len && HOST_WINDOWS) {
        home = os_getenv(os, a, "USERPROFILE");
    }
    return home;
}

// The PATH for programs this process runs itself, as ssh: its own, as
// the configuration says (cfgsearchpath).
static Str cfgownpath(Config *c, Arena *perm)
{
    Str path = os_getenv(c->os, perm, "PATH");
    return cfgsearchpath(c, perm, path, userhome(c->os, perm), HOST_WINDOWS);
}

// Under the home directory, rel, unless only the older place under the
// known folder in env (Windows) has one, kind a file or a directory.
static Str homeorold(Os *os, Arena *a, Str home, Str rel, Str env,
                     Str oldrel, i32 kind)
{
    Str known = os_getenv(os, a, env);  // set on Windows alone
    Str old   = known.len ? join(a, known, oldrel) : Str{};
    if (!home.len) {
        return old;
    }
    Str want = join(a, home, rel);
    b32 kept = old.len && os_stat(os, *a, want).type==STAT_MISSING &&
               os_stat(os, *a, old).type==kind;
    return kept ? old : want;
}

// The default location of the user's file, or null if there is none:
// $XDG_CONFIG_HOME/prospero, else ~/.config/prospero (userhome), with
// prospero.ini in it. On Windows, %APPDATA%\prospero's is used while
// ~/.config has none, or with no home at all.
static Str cfgdefault(Os *os, Arena *a)
{
    Str base = os_getenv(os, a, "XDG_CONFIG_HOME");
    if (base.len) {
        return join(a, join(a, base, "prospero"), "prospero.ini");
    }
    return homeorold(os, a, userhome(os, a), ".config/prospero/prospero.ini",
                     "APPDATA", "prospero/prospero.ini", STAT_FILE);
}

// A hash over the type, size and mtime of each path, never 0, going on
// from h, another's.
static u64 cfgfingerprint(Os *os, Slice<Str> paths, Arena scratch, u64 h = 0x100)
{
    for (iz i = 0; i < paths.len; i++) {
        Stat s    = os_stat(os, scratch, paths[i]);
        u64  v[3] = {(u64)s.type, (u64)s.size, (u64)s.mtime};
        for (i32 k = 0; k < 3; k++) {
            h ^= v[k];
            h *= 1111111111111111111u;
        }
    }
    return h | 1;
}

// The fingerprint of every file a load depends on but those it read.
static u64 cfgstamp(Config *c, Arena scratch)
{
    u64 h = cfgfingerprint(c->os, c->watch, scratch);
    h = cfgfingerprint(c->os, c->keys, scratch, h);
    return cfgfingerprint(c->os, c->stamped, scratch, h);
}

// Whether ini defines no endpoint of its own: no [endpoint] url, nor a
// top-level endpoint, that is a real URL outside the relay layer, whose
// files are the first nlayer, and no builtin endpoint there.
static b32 cfgthin(Ini *ini, i32 nlayer)
{
    IniFile *own = ini->files;
    for (i32 i = 0; own && i < nlayer; i++) {
        own = own->next;
    }
    for (IniSection *s = ini->sections; s; s = s->next) {
        b32 ep = s->kind == "endpoint";
        if (!ep && !(s->kind=="" && s->name=="")) {
            continue;
        }
        for (i32 k = 0; k < 2; k++) {
            Str key = k ? Str("kind") : ep ? Str("url") : Str("endpoint");
            for (IniEntry *e = k && !ep ? 0 : inientry(s, key); e; e = e->older) {
                b32 layer = 1;
                for (IniFile *f = own; layer && f; f = f->next) {
                    layer = f != e->file;
                }
                Str v = trim(e->value);
                if (!layer && (k ? v=="builtin" : parseurl(v).ok)) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

static b32 cfgloadini(Config *, Arena scratch, Arena *, Ini *, i32 nlayer);

// Load afresh into the idle region and make it current. With a relay
// layer, the load goes again once, into the same region, if it guessed
// wrong whether the user's file is thin, which only an edit changes:
// the load before stays intact, as callers may still hold its strings.
static void cfgload(Config *c, Arena scratch)
{
    for (i32 pass = 0;; pass++) {
        i32  nlayer = c->thin ? (i32)c->layers.len : 0;
        Arena a     = newarena(c->regions[c->cur ^ 1]);
        Ini  *ini   = alloc<Ini>(&a);
        for (i32 i = 0; i < nlayer; i++) {
            Str name = clone(&a, c->layers[i].name);
            iniparse(ini, &a, name, clone(&a, c->layers[i].text));
        }
        ini->nbytes = 0;  // the file's budget is its own
        b32 thin = cfgloadini(c, scratch, &a, ini, nlayer);
        if (thin==c->thin || (!c->layers.len && !c->gifts.len) || pass) {
            c->thin = thin;
            break;
        }
        c->thin = thin;
        c->cur ^= 1;  // undone, to be made again
        c->rev--;
    }
}

// [web] search checked against the plugins' kinds, once their manifests
// are read, and what of a plugin's searches is ignored, at its header.
static void cfgsearchcheck(Ini *ini, Arena *perm, IniFile *user, Slice<CfgPlug> plugs)
{
    for (iz j = 0; user && j<plugs.len; j++) {
        CfgPlug *p = &plugs[j];
        IniLine *l = 0;
        for (iz i = 0; cfgplugown(p) && p->searchbad.len && !l && i<user->lines.len; i++) {
            IniSection *s = user->lines[i].type==INI_SECTION ? user->lines[i].section : 0;
            l = s && s->kind=="plugin" && s->name==p->name ? &user->lines[i] : 0;
        }
        if (l) {
            cfgreport(ini, perm, user, l, INI_WARNING, 0, cfgmuted(user) ? Str{} :
                      concat(perm, "its manifest offers ", p->searchbad));
        }
    }

    IniEntry *e = inilookup(ini, "web", "", "search");
    Str       v = e ? trim(e->value) : Str{};
    if (!v.len || cfghasword(cfgkey("web", "search")->choices, v) || !cfgsearchword(v)) {
        return;
    }
    IniEntry *u   = inilookup(ini, "web", "", "url");
    CfgKindOf k   = cfgkindin(plugs, v);
    Str       msg = {};
    if (!k.plug) {
        msg = concat(perm, concat(perm, "no plugin of yours offers the search kind ", v),
                     Str(", so web_search is off"));
    } else if (k.also) {
        msg = concat(perm, concat(perm, concat(perm, "the plugins ", k.plug->name),
                                  concat(perm, " and ", k.also->name)),
                     concat(perm, " both offer this search kind: ", k.plug->name));
        msg = concat(perm, msg, "'s is used");
    } else if (!k.search->url.len && !(u && trim(u->value).len)) {
        msg = concat(perm, concat(perm, "the search kind ", v),
                     Str(" has no url of its own: set [web] url"));
    }
    if (msg.len) {
        cfgreport(ini, perm, e->file, e->line, INI_WARNING, e->line->valbeg,
                  cfgmuted(e->file) ? Str{} : msg);
    }
}

// The line of a [plugin NAME] header in the user's file, null if none.
static IniLine *cfgplugline(IniFile *user, Str name)
{
    for (iz i = 0; user && i<user->lines.len; i++) {
        IniSection *s = user->lines[i].type==INI_SECTION ? user->lines[i].section : 0;
        if (s && s->kind=="plugin" && s->name==name) {
            return &user->lines[i];
        }
    }
    return 0;
}

// Whether two plugins' names make one file name (mcpident), as in.box
// and in_box do, or Inbox and inbox where case doesn't count.
static b32 cfgplugsame(Str a, Str b)
{
    if (a.len != b.len) {
        return 0;
    }
    for (iz i = 0; i < a.len; i++) {
        u8 x = alnum(a[i]) || a[i]=='-' ? lowercase(a[i]) : (u8)'_';
        u8 y = alnum(b[i]) || b[i]=='-' ? lowercase(b[i]) : (u8)'_';
        if (x != y) {
            return 0;
        }
    }
    return 1;
}

// The first of the user's plugins before plugs[i] whose name makes the
// same files as its own (cfgplugsame), null if none does, or either is off.
static CfgPlug *cfgplugtwin(Ini *ini, IniFile *user, Slice<CfgPlug> plugs, iz i)
{
    Str name = plugs[i].name;
    if (cfgplugoff(ini, user, name)) {
        return 0;
    }
    for (iz j = 0; j < i; j++) {
        CfgPlug *q = &plugs[j];
        if (cfgplugown(q) && cfgplugsame(name, q->name) && !cfgplugoff(ini, user, q->name)) {
            return q;
        }
    }
    return 0;
}

// A plugin's url setting as the plugin gets it (cfgpairs), from the user's
// own file alone, else the manifest's default.
static Str cfgplugurl(Os *os, Arena *perm, Ini *ini, IniFile *user, CfgPlug *p, CfgPlugSet *s)
{
    IniEntry *e = inilookup(ini, "plugin", p->name, s->key);
    Str       v = e && e->file==user ? trim(e->value) : Str{};
    v = startswith(v, "env:") ? trim(os_getenv(os, perm, trim(cuthead(v, 4)))) : v;
    return v.len ? v : trim(s->dflt);
}

// The host of a url setting's value as webgrant takes one, or null if it
// is no URL or has no host that may be one. Its port is given, unless
// https's own, as http:// with none would allow https's too.
static Str cfgplugurlhost(Arena *perm, Str url)
{
    WebOrigin o = weborigin(url);
    if (!o.ok) {
        return {};
    }
    Buf b(perm, 32 + o.host.len);
    print(&b, o.scheme);
    print(&b, "://");
    print(&b, o.host);
    if (!(o.scheme=="https" && o.port==443)) {
        putbyte(&b, ':');
        print(&b, (i64)o.port);
    }
    Str      r = finish(&b);
    WebGrant g = webgrant(r);
    return g.ok && !g.sub && r.len<=CFG_PLUGHOSTLEN ? r : Str{};
}

// The hosts that a plugin of the user's own declares, all that its
// requests may reach from another machine, which are made here with its
// secrets (plugreqcheck): those of its url settings, set or by default,
// and its manifest's hosts, as webgrant takes them, CFG_PLUGHOSTS at most.
static Slice<Str> cfgplugreach(Os *os, Arena *perm, Ini *ini, IniFile *user, CfgPlug *p)
{
    Slice<Str> r = {};
    for (iz i = 0; i<p->settings.len && r.len<CFG_PLUGHOSTS; i++) {
        CfgPlugSet *s    = &p->settings[i];
        Str         host = {};
        if (s->type == "url") {
            host = cfgplugurlhost(perm, cfgplugurl(os, perm, ini, user, p, s));
        }
        if (host.len) {
            r = push(perm, r, host);
        }
    }
    for (iz i = 0; i<p->hosts.len && r.len<CFG_PLUGHOSTS; i++) {
        r = push(perm, r, p->hosts[i]);
    }
    return r;
}

// Each of the user's plugins' names, tools, skills and secrets, once the
// manifests are read: whether its name makes an earlier one's files
// (cfgplugtwin); what of its tools is ignored, a tool that one of the
// user's commands or an earlier plugin has the name of (cfgtoolin); what
// of its skills is, one an earlier plugin offers (cfgskillin); and its
// secret settings judged as secrets are, a file:PATH one checked as
// cfgvalidate checks one; the hosts it declares (reach); and a limit of
// its manifest's that is ignored. Returns the files those secrets name,
// to be stamped as other secrets' are (#84).
static Slice<Str> cfgplugcheck(Os *os, Ini *ini, Arena *perm, IniFile *user,
                               Slice<CfgPlug> plugs)
{
    Slice<Str> files = {};
    Slice<Str> cmds  = cfgcommands(perm, user);
    for (iz i = 0; user && i<plugs.len; i++) {
        CfgPlug *p = &plugs[i];
        IniLine *l = cfgplugown(p) ? cfgplugline(user, p->name) : 0;
        if (!l) {
            continue;
        }
        CfgPlug *twin = cfgplugtwin(ini, user, plugs, i);
        if (twin) {
            Str why = concat(perm, "by its name, its folder and log may be those of the "
                                   "plugin ", twin->name);
            why = concat(perm, why, " too: give one of them another name");
            cfgreport(ini, perm, user, l, INI_WARNING, 0, cfgmuted(user) ? Str{} : why);
        }

        Str why = p->toolbad.len ? concat(perm, "its manifest offers ", p->toolbad) : Str{};
        for (iz j = 0; !why.len && j<p->tools.len && !cfgplugoff(ini, user, p->name); j++) {
            Str       name = p->tools[j].name;
            CfgToolOf k    = cfgtoolin(ini, user, plugs, cmds, name);
            if (!k.plug) {
                why = concat(perm, concat(perm, "its tool ", name),
                             concat(perm, " is ignored, as your [command ", name));
                why = concat(perm, why, "] has its name");
            } else if (k.plug != p) {
                why = concat(perm, concat(perm, "its tool ", name),
                             concat(perm, " is ignored, as the plugin ", k.plug->name));
                why = concat(perm, why, " before it offers one of that name");
            }
        }
        if (why.len) {
            cfgreport(ini, perm, user, l, INI_WARNING, 0, cfgmuted(user) ? Str{} : why);
        }

        why = p->skillbad.len ? concat(perm, "its manifest offers ", p->skillbad) : Str{};
        for (iz j = 0; !why.len && j<p->skills.len && !cfgplugoff(ini, user, p->name); j++) {
            Str      name = p->skills[j].name;
            CfgPlug *q    = cfgskillin(ini, user, plugs, name).plug;
            if (q != p) {
                why = concat(perm, concat(perm, "its skill ", name),
                             concat(perm, " is ignored, as the plugin ", q->name));
                why = concat(perm, why, " before it offers one of that name");
            }
        }
        if (why.len) {
            cfgreport(ini, perm, user, l, INI_WARNING, 0, cfgmuted(user) ? Str{} : why);
        }

        p->reach = cfgplugreach(os, perm, ini, user, p);
        if (p->hostbad.len) {
            why = concat(perm, concat(perm, "its manifest names the host ", p->hostbad),
                         Str(", which is ignored: expected a host name or IP address, or "
                             "*.DOMAIN, with :PORT after or http:// before it if needed"));
            cfgreport(ini, perm, user, l, INI_WARNING, 0, cfgmuted(user) ? Str{} : why);
        }

        if (p->limitbad.len) {
            why = concat(perm, concat(perm, "its manifest's limit ", p->limitbad),
                         p->limitbad=="fuel"   ? Str(" is ignored: expected a number above 0, "
                                                     "in millions") :
                         p->limitbad=="memory" ? Str(" is ignored: expected a whole number "
                                                     "above 0, in megabytes")
                                               : Str(" is ignored: expected seconds above 0, "
                                                     "or a time such as \"30m\""));
            cfgreport(ini, perm, user, l, INI_WARNING, 0, cfgmuted(user) ? Str{} : why);
        }

        for (iz j = 0; j < p->settings.len; j++) {
            IniEntry *e = inilookup(ini, "plugin", p->name, p->settings[j].key);
            Str       v = e && e->file==user ? trim(e->value) : Str{};
            if (p->settings[j].type=="url" && v.len &&
                    !cfgplugurlhost(perm, cfgplugurl(os, perm, ini, user, p,
                                                     &p->settings[j])).len) {
                // The plugin gets it all the same: its default might be
                // somebody else's server
                cfgreport(ini, perm, user, e->line, INI_WARNING, e->line->valbeg,
                          "expected a URL starting with http:// or https://");
            }
            if (!(p->settings[j].type=="secret") || !v.len) {
                continue;
            }
            CfgKey *k = &cfgplugsecretjudge;
            i32     r = cfgjudge(k, v, 0);
            if (r != CFG_OK) {
                cfgreport(ini, perm, user, e->line, r==CFG_BAD ? INI_ERROR : INI_WARNING,
                          e->line->valbeg, cfgmuted(user) ? Str{} : cfgproblem(perm, k, v, 0));
                continue;
            }
            Str path = cfgsecretfile(os, perm, v);
            if (!startswith(v, "file:")) {
                continue;
            } else if (path.len) {
                files = push(perm, files, path);
            }
            Arena tmp = *perm;  // the secret itself kept nowhere
            if (!path.len || !cfgreadsecret(os, &tmp, path).len) {
                Str msg = {};
                if (!cfgmuted(user)) {
                    msg = concat(perm, path.len ? path : trim(cuthead(v, 5)),
                                 path.len ? Str(" cannot be read, or is empty")
                                          : Str(": no home directory is known"));
                }
                cfgreport(ini, perm, user, e->line, INI_WARNING, e->line->valbeg, msg);
            }
        }
    }
    return files;
}

static b32 cfgloadini(Config *c, Arena scratch, Arena *a, Ini *ini, i32 nlayer)
{
    i32      next = c->cur ^ 1;
    IniFile *user = 0;
    Stat     pre  = {};
    ini->fetch    = cfgsource;
    ini->fetchctx = c;
    ini->home     = userhome(c->os, a);
    c->loading    = c->rev + 1;
    if (c->path.len) {
        // The default file need not exist: none is empty, quietly
        pre = os_stat(c->os, scratch, c->path);
        if (!c->seed || pre.type!=STAT_MISSING) {
            user = iniload(ini, c->os, a, c->path);
        }
    } else {
        Str msg = "no configuration file: none of XDG_CONFIG_HOME, HOME "
                  "or APPDATA is set";
        inidiag(ini, a, {}, 0, 0, INI_WARNING, msg);
    }

    // Plugins' modules, which load nothing here, but replacing one
    // reloads its plugin (its section's is watched, below), and whose
    // manifests say what settings and tools they take (only the user's
    // own file's, as cfgownnames finds them), read before the settings
    // are judged, as a role's tools may name a plugin's
    Slice<CfgPlug> plugs   = {};
    Slice<Str>     stamped = {};
    for (iz i = 0; user && i < user->lines.len; i++) {
        IniSection *s = user->lines[i].type==INI_SECTION ? user->lines[i].section : 0;
        b32         dup = 0;
        for (iz j = 0; s && j < plugs.len; j++) {
            dup |= plugs[j].name == s->name;
        }
        if (!s || s->kind!="plugin" || !s->name.len || dup) {
            continue;
        }
        IniEntry *e = inilookup(ini, "plugin", s->name, "path");
        Str       v = e && e->file==user ? e->value : Str{};
        CfgPlug   p = {};
        p.name = s->name;
        p.path = cfgplugmodule(a, ini->home, c->path, v, s->name);
        b32 remote = cfgplugremote(ini, user, s->name);
        cfgplugread(c, a, scratch, &p, remote);
        if (remote && !p.problem.len) {
            cfgplughash(c->os, a, scratch, &p);
        }
        plugs = push(a, plugs, p);
    }

    // Those its computers deliver, while it is thin, but a name a section
    // of its own has, in any case, as a module file's might be
    for (iz i = 0; c->thin && i < c->gifts.len; i++) {
        CfgGift *g   = &c->gifts[i];
        b32      dup = 0;
        for (iz j = 0; j < plugs.len; j++) {
            dup |= equalfold(plugs[j].name, g->name);
        }
        if (dup) {
            continue;
        }
        CfgPlug p = {};
        p.gift  = cfggiftclone(a, g);
        p.name  = p.gift->name;
        p.path  = p.gift->path;
        p.sha   = p.gift->sha;
        p.size  = p.gift->size;
        p.judge = p.gift->judge;
        p.observe = p.gift->observe;
        p.manifest = p.gift->manifest;
        cfgplugparse(a, scratch, p.manifest, &p);
        for (iz j = 0; j < p.skills.len; j++) {
            CfgPlugSkill *k = &p.skills[j];
            k->off    |= cfghasname(p.gift->skoff, k->name);
            k->hidden |= cfghasname(p.gift->skhidden, k->name);
        }
        p.problem = p.gift->problem.len ? p.gift->problem : p.problem;
        plugs = push(a, plugs, p);
    }
    Str plugdir = user && c->path.len ? inipath(a, inidir(c->path), "plugins") : Str{};
    if (plugdir.len) {
        stamped = push(a, stamped, plugdir);
        Arena t = scratch;
        for (Dirent *d = os_list(c->os, &t, plugdir); d; d = d->next) {
            Str name = d->name;
            if (d->isdir || !endswith(name, ".wasm")) {
                continue;
            }
            name = takehead(name, name.len-5);
            if (!cfgplugname(name)) {
                continue;
            }
            CfgPlug p = {};
            p.name  = clone(a, name);
            p.path  = inipath(a, plugdir, clone(a, d->name));
            p.found = 1;
            b32 named = 0;
            for (iz j = 0; j < plugs.len; j++) {
                // In any case: macOS and Windows find a module so
                named |= equalfold(plugs[j].name, p.name) || equalfold(plugs[j].path, p.path);
            }
            if (named) {
                continue;  // its section's, stamped as watched
            }
            cfgplugread(c, a, t, &p);  // past the listing, still in t
            stamped = push(a, stamped, p.path);
            plugs   = push(a, plugs, p);
        }
    }
    cfgvalidate(c, ini, user, a, plugs);

    // The files to watch: the user's, and every include target, read
    // or not, so that creating a missing one counts as a change. URLs
    // are watched by refreshing them.
    Slice<Str> watch = {};
    if (c->path.len) {
        watch = push(a, watch, c->path);
    }
    for (IniFile *f = ini->files; f; f = f->next) {
        for (iz i = 0; i<f->lines.len && !iniurl(f->path); i++) {
            IniLine *l = &f->lines[i];
            if (l->type==INI_INCLUDE && !iniurl(l->value) &&
                    !inidevice(l->value)) {
                // As the reader resolves it (ini.cpp): ~/ from home
                Str  name = l->value;
                b32  home = name.len>=2 && name[0]=='~' && inisep(name[1]);
                if (home && !ini->home.len) {
                    continue;
                }
                Str p = home ? inipath(a, ini->home, cuthead(name, 2))
                             : inipath(a, inidir(f->path), name);
                watch = push(a, watch, p);
            }
        }
    }

    // The files the user's own file:PATH secrets name, which load nothing
    // but are checked (cfgkeyline): one made, mended or emptied later is
    // a change too, or its warning would outlive the problem (#84)
    Slice<Str> keys = {};
    for (IniSection *s = user ? ini->sections : 0; s; s = s->next) {
        for (IniEntry *k = s->keys; k; k = k->next) {
            CfgKey *key = cfgkey(s->kind, k->key);
            for (IniEntry *e = k; key && key->type==CFG_SECRET && e; e = e->older) {
                Str v    = trim(e->value);
                Str path = {};
                if (e->file==user && startswith(v, "file:") &&
                        cfgjudge(key, v, 0)==CFG_OK) {
                    path = cfgsecretfile(c->os, a, v);
                }
                if (path.len) {
                    keys = push(a, keys, path);
                }
            }
        }
    }

    cfgsearchcheck(ini, a, user, plugs);
    Slice<Str> secretfiles = cfgplugcheck(c->os, ini, a, user, plugs);
    for (iz i = 0; i < secretfiles.len; i++) {
        keys = push(a, keys, secretfiles[i]);
    }
    for (iz i = 0; i < plugs.len; i++) {
        if (cfgplugown(&plugs[i])) {
            watch = push(a, watch, plugs[i].path);
        }
    }

    c->cur    = next;
    c->ini    = ini;
    c->user   = user;
    c->watch  = watch;
    c->keys   = keys;
    c->plugdir = plugdir;
    c->plugs   = plugs;
    c->stamped = stamped;
    c->rev++;
    c->polled = os_ticks(c->os);
    c->stamp  = cfgstamp(c, scratch);
    if (c->path.len) {
        // Changed while loading: load again at the next poll
        Stat post = os_stat(c->os, scratch, c->path);
        if (post.type!=pre.type || post.size!=pre.size ||
                post.mtime!=pre.mtime) {
            c->stamp = 0;
        }
    }
    for (iz i = 0; i < c->plugs.len; i++) {
        // A module changed while its manifest was read: again, as above
        if (c->plugs[i].gift) {
            continue;  // kept by its hash, its manifest the offer's
        }
        Stat now = os_stat(c->os, scratch, c->plugs[i].path);
        Stat was = c->plugs[i].read;
        if (now.type!=was.type || now.size!=was.size || now.mtime!=was.mtime) {
            c->stamp = 0;
        }
    }
    cfgrefresh(c, scratch, 0);
    return cfgthin(ini, nlayer);
}

// Where writes to the user's file go: through a symbolic link to its
// target (dotfiles managers link it), since replacing the file would
// replace the link instead.
static Str cfgdest(Config *c, Arena *a)
{
    Str real = os_realpath(c->os, a, c->path);
    return real.len ? real : c->path;
}

// Load the user's file at path (null for none) and its includes. With
// seed, path is the default location, where a missing file is the empty
// configuration, without a warning, until the first save starts it from
// the seed. Bad or missing files are diagnostics, never failures: null
// means only that memory could not be reserved. The Config belongs to
// one thread at a time.
//
// URL includes are cached under statedir, and without one are skipped.
// With net CFG_NETWAIT, those with no cached copy are fetched before
// this returns, which takes 30 s at most, and cfgattach later hands
// fetching over to the engine. With CFG_NETLATER only cached copies are
// used until then, and with CFG_NETNONE ever.
static Config *newconfig(Os *os, Arena *perm, Arena scratch, Str path,
                         b32 seed, Str statedir = {}, i32 net = CFG_NETNONE)
{
    b32     big = sizeof(void *) == 8;
    iz      cap = big ? (iz)1<<28 : (iz)1<<26;
    Config *c   = alloc<Config>(perm);
    c->os         = os;
    c->seed       = seed;
    c->regions[0] = os_reserve(os, cap);
    c->regions[1] = os_reserve(os, cap);
    c->keepregion = os_reserve(os, (iz)1<<24);
    if (!c->regions[0] || !c->regions[1] || !c->keepregion) {
        if (c->regions[0]) os_release(os, c->regions[0]);
        if (c->regions[1]) os_release(os, c->regions[1]);
        if (c->keepregion) os_release(os, c->keepregion);
        return 0;
    }
    c->keep = newarena(c->keepregion);
    if (path.len) {
        c->path = inipath(perm, {}, path);
    }
    if (statedir.len) {
        c->cache = join(perm, statedir, "includes");
    }
    if (net==CFG_NETWAIT && c->cache.len) {
        c->mbox   = newmailbox(perm, 1<<17, 0, 0);
        c->net    = c->mbox ? CFG_NETWAIT : CFG_NETNONE;
        c->waitby = os_ticks(os) + CFG_FETCHTIME;
    } else if (net==CFG_NETLATER && c->cache.len) {
        c->net = CFG_NETLATER;  // cfgattach makes it live
    }
    cfgload(c, scratch);
    if (c->net == CFG_NETWAIT) {
        cfgwait(c, scratch);
    }
    return c;
}

static void cfgfree(Config *c)
{
    for (i32 i = 0; c->slots && i < CFG_FETCHES; i++) {
        if (c->slots[i].http) {
            os_httpcancel(c->os, c->slots[i].http);
            os_httpfree(c->os, c->slots[i].http);
        }
    }
    os_release(c->os, c->regions[0]);
    os_release(c->os, c->regions[1]);
    os_release(c->os, c->keepregion);
}

// Reload if any watched file changed since the last load, checking at
// most once a second unless forced, and start any URL refreshes due.
// Returns 1 after a reload.
static b32 cfgpoll(Config *c, Arena scratch, b32 force)
{
    i64 now = os_ticks(c->os);
    if (!force && now-c->polled<CFG_POLL) {
        return 0;
    }
    c->polled = now;
    u64 stamp = cfgstamp(c, scratch);
    if (c->stamp && stamp==c->stamp) {
        cfgrefresh(c, scratch, 0);
        return 0;
    }
    cfgload(c, scratch);
    return 1;
}


// Editing

struct CfgSet {
    Str err;
    Str over;  // a removal written empty: the include's line it overrides
    iz  line;  // of the key in the user's file, 0 if removed
    b32 ok;
};

// Load again if the user's file is not as last loaded, to edit it as it
// is now. The fingerprint misses a change of the same size within one
// mtime tick, so compare the text itself.
static void cfgreread(Config *c, Arena scratch)
{
    cfgpoll(c, scratch, 1);
    if (c->user) {
        Arena t  = scratch;
        Read  rd = os_read(c->os, &t, c->path, INI_MAXBYTES);
        Buf   b(&t, rd.data.len + 1);
        printinifile(&b, c->user);
        if (rd.err || !(rd.data == finish(&b))) {
            cfgload(c, scratch);
        }
    }
}

// Replace the user's file with text, atomically. Returns 0 on failure.
static b32 cfgwrite(Config *c, Arena scratch, Str text)
{
    Str dst = cfgdest(c, &scratch);
    Str dir = inidir(dst);
    if ((dir.len && !os_mkdirs(c->os, scratch, dir)) ||
            !os_write(c->os, scratch, dst, text)) {
        return 0;
    }
    return 1;
}

// The first header of section s in file f, or in any file of the load
// when f is null, and in *in the file it is in. Null if none.
static IniLine *cfgheader(Ini *ini, IniSection *s, IniFile *f, IniFile **in)
{
    for (IniFile *g = f ? f : ini->files; g; g = f ? 0 : g->next) {
        for (iz i = 0; i < g->lines.len; i++) {
            IniLine *l = &g->lines[i];
            if (l->type==INI_SECTION && l->section==s) {
                *in = g;
                return l;
            }
        }
    }
    return 0;
}

// The kind of section's first key, which a new one is written with: a
// remote's ssh and a shell's or command's program are aliases of its name.
// A plugin starts off, since one whose module isn't there yet would ask
// about every call (it fails closed).
static void cfgfirstkey(Str kind, Str name, Str *key, Str *val)
{
    *key = kind=="endpoint" ? Str("url") :
           kind=="model"    ? Str("reasoning") :
           kind=="remote"   ? Str("ssh") :
           kind=="shell"    ? Str("program") :
           kind=="command"  ? Str("program") :
           kind=="mcp"      ? Str("url") :
           kind=="theme"    ? Str("base") :
           kind=="plugin"   ? Str("enabled") : Str("tools");
    *val = kind=="endpoint" ? Str("http://localhost/") :
           kind=="model"    ? Str("reasoning_content") :
           kind=="remote"   ? name :
           kind=="shell"    ? name :
           kind=="command"  ? name :
           kind=="mcp"      ? Str("https://mcp.example.com/mcp") :
           kind=="theme"    ? Str("dark") :
           kind=="plugin"   ? Str("no") :
                              Str("read write edit shell");
}

// Set a key in the user's file, or remove it given a null value, then
// replace the file atomically and reload. Kind and name "" are the top
// level. Unknown keys, values bad for their type, and plaintext secrets
// are refused. A top-level key that an include after it overrides is
// moved below the includes, so that it wins. A removal of a key only an
// include sets writes it empty in the user's file instead, which means
// the default and overrides the include's (#63): Settings edits only
// the user's own file, and this is how it unsets another's. It fails if
// the value in effect afterward is not the edit. Results and
// temporaries go in perm.
static CfgSet cfgset(Config *c, Arena *perm, Str kind, Str name, Str key,
                     Str value)
{
    CfgSet   r = {};
    CfgKind *k = cfgkind(kind);
    CfgKey  *s = k ? cfgkey(kind, key) : 0;
    if (!k) {
        r.err = "unknown section kind";
        return r;
    } else if (k->named != (name.len>0)) {
        r.err = k->named ? Str("this kind of section needs a name")
                         : Str("this kind of section has no name");
        return r;
    } else if (!s) {
        r.err = "unknown key";
        return r;
    } else if (s->type==CFG_TEMPLATE && !cfgtemplatename(key).len) {
        r.err = "expected template.NAME, NAME letters, digits and _ but not "
                "a digit first";
        return r;
    } else if (kind=="command" && cmdnamebad(name).data) {
        r.err = cmdnamebad(name);
        return r;
    } else if (kind=="command" && key=="usage.") {
        r.err = "expected usage.NAME";
        return r;
    } else if (value.data && cfgjudge(s, value, 0)==CFG_BAD) {
        r.err = cfgproblem(perm, s, value, 0);
        return r;
    } else if (value.data && kind=="command" && cfgusagekey(key) &&
               trim(value).len) {
        IniSection *sec  = c->user ? inisection(c->ini, "command", name) : 0;
        Str         base = cfgcmdbase(c->user, sec);
        i32         col  = 0;
        Str         why  = cmdlint(*perm, value, name, base.len ? base : name,
                                   HOST_WINDOWS, &col);
        if (why.data) {
            Buf b(perm, why.len + 32);
            print(&b, why);
            print(&b, ", at column ");
            print(&b, (i64)col);
            r.err = finish(&b);
            return r;
        }
    }
    if (value.data && s->type==CFG_SECRET && trim(value).len &&
               !startswith(trim(value), "env:") && !startswith(trim(value), "file:")) {
        r.err = "a secret must be a reference such as env:NAME or file:PATH";
        return r;
    } else if (!c->path.len) {
        r.err = "no configuration file location";
        return r;
    }

    cfgreread(c, *perm);
    IniFile *f = c->user;
    if (!f) {
        if (os_stat(c->os, *perm, c->path).type != STAT_MISSING) {
            r.err = concat(perm, "cannot read ", c->path);
            return r;
        }
        Ini *fresh = alloc<Ini>(perm);
        f = iniparse(fresh, perm, c->path, c->seed ? cfgseed() : Str(""));
    }
    // The user's own definition, overridden by an include
    IniEntry *was  = c->user ? inilookup(c->ini, kind, name, key) : 0;
    b32       move = 0;
    for (IniEntry *o = was ? was->older : 0; o && was->file!=f; o = o->older) {
        move |= o->file == f;
    }
    // Removing what only an include sets: written empty over it
    if (!value.data && was) {
        b32 own = 0;
        for (IniEntry *o = was; o; o = o->older) {
            own |= o->file == f;
        }
        if (!own && trim(was->value).len) {
            Buf b(perm, was->file->path.len + 24);
            print(&b, was->file->path);
            putbyte(&b, ':');
            print(&b, was->line->num);
            r.over = finish(&b);
            value  = Str("");
        }
    }
    // A template argument is written as given: quoted, as "...", to be a
    // string whatever it says, else bare
    i32 quote = -1;
    if (s->type==CFG_TEMPLATE && value.data) {
        Str v = trim(value);
        quote = v.len>=2 && v[0]=='"' && v[v.len-1]=='"';
        if (quote) {
            IniValue d = inivalue(perm, v, 0);
            if (!d.ok || d.end!=v.len) {
                r.err = "expected a value in quotes, with \\\" and \\\\ "
                        "for \" and \\";
                return r;
            }
            value = d.value;
        }
    }
    IniEdit e = iniedit(perm, f, kind, name, key, value, move, quote);
    if (!e.text.data) {
        r.err = e.err;
        return r;
    }
    if ((e.changed || !c->user) && !cfgwrite(c, *perm, e.text)) {
        r.err = concat(perm, "cannot write ", c->path);
        return r;
    }
    cfgload(c, *perm);
    r.line = e.line;

    // What is in effect now: the edit, unless another file decides. A
    // removal of the user's own setting may reveal an include's, as it
    // should, but one of a setting only an include makes did nothing.
    IniEntry *now = inilookup(c->ini, kind, name, key);
    b32       won = !now || e.changed;
    if (value.data) {
        won = now && now->file==c->user && now->line->num==e.line;
    }
    if (!won) {
        Buf b(perm, 128);
        if (!now) {
            print(&b, "saved, but the file did not read back");
        } else {
            print(&b, value.data ? Str("saved, but ") : Str("nothing to remove: "));
            print(&b, now->file->path);
            putbyte(&b, ':');
            print(&b, now->line->num);
            print(&b, value.data ? Str(" sets it too, and wins")
                                 : Str(" sets it, not this file"));
        }
        r.err = finish(&b);
        return r;
    }
    r.ok = 1;
    return r;
}

// Delete section (kind, name) from the user's file, then replace the
// file atomically and reload. Only the user's own definitions go: one
// that only an include makes is refused, saying where it is, and one
// an include also makes stays as the include has it. Results and
// temporaries go in perm.
static CfgSet cfgdelete(Config *c, Arena *perm, Str kind, Str name)
{
    CfgSet   r = {};
    CfgKind *k = kind.len ? cfgkind(kind) : 0;
    if (!kind.len) {
        r.err = "the top level is not a section to delete";
        return r;
    } else if (!k) {
        r.err = "unknown section kind";
        return r;
    } else if (k->named != (name.len>0)) {
        r.err = k->named ? Str("this kind of section needs a name")
                         : Str("this kind of section has no name");
        return r;
    } else if (!c->path.len) {
        r.err = "no configuration file location";
        return r;
    }

    cfgreread(c, *perm);
    IniSection *s   = inisection(c->ini, kind, name);
    IniFile    *in  = 0;
    IniLine    *own = s && c->user ? cfgheader(c->ini, s, c->user, &in) : 0;
    if (!own) {
        IniLine *l = s ? cfgheader(c->ini, s, 0, &in) : 0;
        Buf      b(perm, 128);
        putbyte(&b, '[');
        print(&b, kind);
        if (name.len) {
            putbyte(&b, ' ');
            print(&b, name);
        }
        putbyte(&b, ']');
        if (l) {
            print(&b, " is defined in ");
            print(&b, in->path);
            putbyte(&b, ':');
            print(&b, l->num);
            print(&b, ", an included file, not in ");
            print(&b, c->path);
        } else {
            print(&b, " is not in ");
            print(&b, c->path);
        }
        r.err = finish(&b);
        return r;
    }

    IniEdit e = inidelsection(perm, c->user, kind, name);
    if (!e.text.data) {
        r.err = e.err;
        return r;
    } else if (!cfgwrite(c, *perm, e.text)) {
        r.err = concat(perm, "cannot write ", c->path);
        return r;
    }
    cfgload(c, *perm);
    r.ok = 1;
    return r;
}

// Create the user's file where it is missing, as the first edit would:
// the seed when this Config seeds, else empty, so that it can be opened
// in an editor. One that exists is left alone. Results and temporaries
// go in perm.
static CfgSet cfgcreate(Config *c, Arena *perm)
{
    CfgSet r = {};
    if (!c->path.len) {
        r.err = "no configuration file location";
        return r;
    }
    cfgreread(c, *perm);
    if (!c->user) {
        if (os_stat(c->os, *perm, c->path).type != STAT_MISSING) {
            r.err = concat(perm, "cannot read ", c->path);
            return r;
        } else if (!cfgwrite(c, *perm, c->seed ? cfgseed() : Str(""))) {
            r.err = concat(perm, "cannot write ", c->path);
            return r;
        }
        cfgload(c, *perm);
    }
    r.ok = 1;
    return r;
}


// Protocol replies

static void putcfgdiags(JsonOut *w, Config *c)
{
    putkey(w, "diags");
    putarray(w);
    for (iz i = 0; i < c->ini->diags.len; i++) {
        IniDiag d = c->ini->diags[i];
        putobject(w);
        putstrkey(w, "file", d.file);
        putintkey(w, "line", (i64)d.line);
        putintkey(w, "col", (i64)d.col);
        putstrkey(w, "severity", d.severity==INI_ERROR ? Str("error")
                                                        : Str("warning"));
        putstrkey(w, "message", d.msg);
        putend(w);
    }
    putend(w);
}

// One setting's row: as defined by e, or by default when e is null or
// empty. A model's setting may come from another model, like, along its
// chain of like. A built-in role's default is its own, not the schema's,
// and so is that of a limit which a plugin's manifest gives.
static void putcfgrow(JsonOut *w, Config *c, CfgKey *k, Str kind, Str name,
                      Str key, IniEntry *e, Str like, b32 local,
                      CfgPlugSet *ps = 0, b32 undeclared = 0)
{
    Str rdflt  = cfgroledflt(kind, name, key);
    rdflt      = rdflt.data ? rdflt : cfgpluglimit(c, kind, name, key);
    Str value  = local && k->local.data ? k->local : ps ? ps->dflt :
                 rdflt.data ? rdflt : k->dflt;
    b32 valid  = 1;
    b32 isdflt = 1;  // unset, or set empty
    if (ps && ps->type=="secret") {
        k     = &cfgplugsecretjudge;  // judged and shown as a secret
        value = "";
    }
    if (k->type == CFG_TEMPLATE) {
        // As written, so that quotes show
        IniLine *l = e->line;
        value  = span(l->raw.data+l->valbeg, l->raw.data+l->valend);
        valid  = cfgtemplatename(key).len > 0;
        isdflt = !value.len;
    } else if (e && trim(e->value).len) {
        Str v = trim(e->value);
        value  = e->value;
        valid  = cfgjudge(k, v, e->file!=c->user) != CFG_BAD &&
                 !(!kind.len && key=="role" && cfgroleopens(c->ini, c->user, e));
        isdflt = 0;
        if (k->type==CFG_SECRET && !startswith(v, "env:") && !startswith(v, "file:")) {
            value = "(hidden)";
        }
    } else if (kind=="model" && key=="id") {
        value = cfgmodelid(c, name);
    }
    putobject(w);
    putstrkey(w, "kind", kind);
    putstrkey(w, "name", name);
    putstrkey(w, "key", key);
    putstrkey(w, "value", value);
    putstrkey(w, "file", e ? e->file->path : Str(""));
    putintkey(w, "line", e ? (i64)e->line->num : 0);
    putintkey(w, "default", (i64)isdflt);
    putintkey(w, "valid", (i64)valid);
    if (like.len) {
        putstrkey(w, "like", like);
    }
    if (rdflt.data) {
        putstrkey(w, "builtin", rdflt);
    }
    CfgUrl *u = e && iniurl(e->file->path) ? cfgurl(c, e->file->path, 0) : 0;
    if (u) {
        putintkey(w, "fetched", u->fetched);
    }
    if (ps) {
        // A plugin's setting as its manifest declares it, over the schema
        putkey(w, "declared");
        putobject(w);
        putstrkey(w, "type", ps->type);
        putstrkey(w, "default", ps->dflt);
        putstrkey(w, "desc", ps->desc.len ? ps->desc : Str("(not described)"));
        putkey(w, "choices");
        putarray(w);
        for (iz i = 0; i < ps->choices.len; i++) {
            putstr(w, ps->choices[i]);
        }
        putend(w);
        putend(w);
    } else if (undeclared) {
        putintkey(w, "undeclared", 1);
    }
    putend(w);
}

// Every schema key of one section, as in effect, for a model each
// template argument, its own and then those it inherits, and for a
// command each of its usage.NAME forms.
static void putcfgsection(JsonOut *w, Config *c, Str kind, Str name)
{
    b32 local = 0;
    if (kind == "endpoint") {
        Url u = parseurl(trim(cfgget(c, kind, name, "url", 0)));
        local = u.ok && localhost(u.host);
    }
    for (iz i = 0; i < countof(cfgschema); i++) {
        CfgKey *k = &cfgschema[i];
        if (!(k->kind == kind) || cfgfamily(k)) {
            continue;
        }
        IniEntry *e    = inilookup(c->ini, kind, name, k->key);
        Str       like = {};
        if (!e && kind=="model") {
            CfgFound f = cfgfind(c, kind, name, k->key);
            e    = f.e;
            like = f.from;
        }
        putcfgrow(w, c, k, kind, name, k->key, e, like, local);
    }

    if (kind == "plugin") {
        // Its manifest's settings, then any other setting.KEY it is given
        CfgKey     *k = cfgkey(kind, "setting.");
        CfgPlug    *p = cfgplug(c, name);
        IniSection *s = inisection(c->ini, kind, name);
        p = p && cfgplugown(p) ? p : 0;
        for (iz i = 0; p && i < p->settings.len; i++) {
            CfgPlugSet *ps = &p->settings[i];
            putcfgrow(w, c, k, kind, name, ps->key, inilookup(c->ini, kind, name, ps->key),
                      {}, 0, ps);
        }
        for (IniEntry *e = s ? s->keys : 0; e; e = e->next) {
            b32 known = 0;
            for (iz i = 0; p && i < p->settings.len; i++) {
                known |= p->settings[i].key == e->key;
            }
            if (k && startswith(e->key, "setting.") && e->key.len>8 && !known) {
                b32 manifest = p && !p->problem.len && p->settings.len;
                putcfgrow(w, c, k, kind, name, e->key, inilookup(c->ini, kind, name, e->key),
                          {}, 0, 0, manifest);
            }
        }
        return;
    } else if (kind == "command") {
        CfgKey     *k = cfgkey(kind, "usage.");
        IniSection *s = inisection(c->ini, kind, name);
        for (IniEntry *e = s ? s->keys : 0; e; e = e->next) {
            if (k && startswith(e->key, "usage.") && e->key.len>6) {
                putcfgrow(w, c, k, kind, name, e->key, e, {}, 0);
            }
        }
        return;
    } else if (kind != "model") {
        return;
    }
    Str chain[CFG_LIKEMAX];
    i32 len = cfglikechain(c->ini, name, chain);
    for (i32 i = 0; i < len; i++) {
        IniSection *s = inisection(c->ini, kind, chain[i]);
        for (IniEntry *e = s ? s->keys : 0; e; e = e->next) {
            CfgKey *k    = cfgkey(kind, e->key);
            b32     seen = !k || k->type!=CFG_TEMPLATE;
            for (i32 j = 0; !seen && j < i; j++) {
                seen = inilookup(c->ini, kind, chain[j], e->key) != 0;
            }
            if (!seen) {
                Str like = i ? chain[i] : Str{};
                putcfgrow(w, c, k, kind, name, e->key, e, like, 0);
            }
        }
    }
}

// The URL includes of the current load.
static void putcfgincludes(JsonOut *w, Config *c)
{
    putkey(w, "includes");
    putarray(w);
    for (CfgUrl *u = c->urls; u; u = u->next) {
        if (u->seen != c->rev) {
            continue;
        }
        putobject(w);
        putstrkey(w, "url", u->url);
        putstrkey(w, "pin", u->want.data ? u->want : Str(""));
        putstrkey(w, "sha256", u->sha.data ? u->sha : Str(""));
        putintkey(w, "fetched", u->fetched);
        putintkey(w, "fetching", (i64)(u->slot || u->due));
        putstrkey(w, "error", Str{u->err, u->errlen});
        putend(w);
    }
    putend(w);
}

// The payload of a config.get reply, after its id and ok.
static void putcfg(JsonOut *w, Config *c)
{
    putstrkey(w, "path", c->path.len ? c->path : Str(""));
    putintkey(w, "exists", (i64)(c->user != 0));
    putintkey(w, "rev", c->rev);

    putkey(w, "files");
    putarray(w);
    for (IniFile *f = c->ini->files; f; f = f->next) {
        putstr(w, f->path);
    }
    putend(w);

    putkey(w, "settings");
    putarray(w);
    for (iz i = 0; i < countof(cfgkinds); i++) {
        CfgKind *k = &cfgkinds[i];
        if (!k->named) {
            putcfgsection(w, c, k->kind, "");
            continue;
        }
        for (IniSection *s = inifirst(c->ini, k->kind); s; s = ininext(s)) {
            if (s->name.len) {
                putcfgsection(w, c, k->kind, s->name);
            }
        }
    }
    putend(w);

    putkey(w, "schema");
    putarray(w);
    for (iz i = 0; i < countof(cfgschema); i++) {
        CfgKey *k = &cfgschema[i];
        putobject(w);
        putstrkey(w, "kind", k->kind);
        putstrkey(w, "key", k->key);
        putstrkey(w, "type", cfgtypenames[k->type]);
        putstrkey(w, "default", k->dflt);
        putstrkey(w, "local", k->local.data ? k->local : k->dflt);
        putkey(w, "choices");
        putarray(w);
        for (Str rest = k->choices; rest.len;) {
            Str word = cfgnextword(&rest);
            if (word.len) {
                putstr(w, word);
            }
        }
        for (iz j = 0; k->kind=="web" && k->key=="search" && j<c->plugs.len; j++) {
            CfgPlug *p = &c->plugs[j];
            for (iz n = 0; cfgplugown(p) && n<p->searches.len; n++) {
                if (cfgsearchkind(c, p->searches[n].kind).search == &p->searches[n]) {
                    putstr(w, p->searches[n].kind);  // the first offer of each
                }
            }
        }
        putend(w);
        putstrkey(w, "group", k->group);
        putstrkey(w, "desc", k->desc);
        putend(w);
    }
    putend(w);

    // Plugins' modules, sections' and found in the plugins folder alike
    putstrkey(w, "plugdir", c->plugdir.len ? c->plugdir : Str(""));
    putkey(w, "plugins");
    putarray(w);
    for (iz i = 0; i < c->plugs.len; i++) {
        CfgPlug *p = &c->plugs[i];
        putobject(w);
        putstrkey(w, "name", p->name);
        putstrkey(w, "path", p->path);
        putintkey(w, "found", (i64)p->found);
        if (p->gift) {
            putstrkey(w, "from", p->gift->from);
        }
        putstrkey(w, "desc", p->desc);
        putstrkey(w, "version", p->version);
        putstrkey(w, "problem", p->problem);
        putintkey(w, "service", (i64)p->service);
        if (cfgplugown(p)) {
            // Where its requests may go from the other machines it goes to
            putintkey(w, "remote", (i64)cfgplugremote(c->ini, c->user, p->name));
            putkey(w, "hosts");
            putarray(w);
            for (iz j = 0; j < p->reach.len; j++) {
                putstr(w, p->reach[j]);
            }
            putend(w);
        }
        putkey(w, "searches");
        putarray(w);
        for (iz j = 0; j < p->searches.len; j++) {
            putobject(w);
            putstrkey(w, "kind", p->searches[j].kind);
            putstrkey(w, "label", p->searches[j].label);
            putend(w);
        }
        putend(w);
        putkey(w, "tools");
        putarray(w);
        for (iz j = 0; j < p->tools.len; j++) {
            putobject(w);
            putstrkey(w, "name", p->tools[j].name);
            putintkey(w, "readonly", (i64)p->tools[j].ro);
            putend(w);
        }
        putend(w);
        putkey(w, "skills");
        putarray(w);
        for (iz j = 0; j < p->skills.len; j++) {
            putobject(w);
            putstrkey(w, "name", p->skills[j].name);
            putintkey(w, "hidden", (i64)p->skills[j].hidden);
            putkey(w, "tools");
            putarray(w);
            for (iz n = 0; n < p->skills[j].tools.len; n++) {
                putstr(w, p->skills[j].tools[n]);
            }
            putend(w);
            putend(w);
        }
        putend(w);
        putend(w);
    }
    putend(w);

    putkey(w, "kinds");
    putarray(w);
    for (iz i = 0; i < countof(cfgkinds); i++) {
        putobject(w);
        putstrkey(w, "kind", cfgkinds[i].kind);
        putintkey(w, "named", (i64)cfgkinds[i].named);
        putstrkey(w, "desc", cfgkinds[i].desc);
        putend(w);
    }
    putend(w);

    // Every section header, for where a section is defined
    putkey(w, "headers");
    putarray(w);
    for (IniFile *f = c->ini->files; f; f = f->next) {
        for (iz i = 0; i < f->lines.len; i++) {
            IniLine    *l = &f->lines[i];
            IniSection *s = l->type==INI_SECTION ? l->section : 0;
            CfgKind    *k = s && s->kind.len ? cfgkind(s->kind) : 0;
            if (!k || k->named!=(s->name.len>0)) {
                continue;
            }
            putobject(w);
            putstrkey(w, "kind", s->kind);
            putstrkey(w, "name", s->name);
            putstrkey(w, "file", f->path);
            putintkey(w, "line", (i64)l->num);
            putintkey(w, "own", (i64)(f == c->user));
            putend(w);
        }
    }
    putend(w);

    putcfgincludes(w, c);
    putcfgdiags(w, c);
}

// The payload of a config.set reply, after its id, ok and err.
static void putcfgset(JsonOut *w, Config *c, CfgSet *r)
{
    putstrkey(w, "path", c->path.len ? c->path : Str(""));
    putintkey(w, "line", (i64)r->line);
    if (r->over.len) {
        putstrkey(w, "over", r->over);
    }
    putintkey(w, "rev", c->rev);
    putcfgdiags(w, c);
}
