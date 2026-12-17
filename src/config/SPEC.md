---
id: app-config
type: module-design
status: active
title: Application configuration — config.json and the engine registry
---

## Responsibility

`AppConfig` (`src/config/app_config.{h,cpp}`) owns `config.json`, the one file where the app keeps its
settings. It is versioned, so new sections can be added beside `engines` without a new file. The engine
registry lives here too: the list of engines the user has imported, and the handshake that checks an
engine before it is saved (`src/engines/engine_probe.{h,cpp}`).

## Boundary

- **Only `AppConfig` reads or writes the file.** Tabs read the engine list and listen for changes; they do
  not keep their own copy of it.
- **The engine probe is not config.** It launches an engine and reads its `uci` reply, and it knows nothing
  about where the result is stored.
- **The file lives beside the running executable**, so launching the app from another working
  directory still uses the same config. `AppConfig` resolves the executable path at startup and
  appends `config.json`; the file is git-ignored because it holds machine-specific paths.

## Schema

```json
{ "version": 1, "piece_set": "fresca", "engines": [ { "name": "...", "path": "...", "options": { "Name": "value" }, "go": "go depth {depth}", "color": "#1A73E8", "analyze_live": { "mode": "unlimited", "value": 0 }, "analyze_evaluation": { "mode": "engine-default", "value": 0 }, "analyze_multipv": 1 } ] }
```

- `name` is the identity an engine is known by in the app; it is unique.
- `options` are `setoption` values. They are sent only when the engine declares the option in its `uci`
  reply, so a value that one engine understands and another does not is harmless.
- `go` is the search command a Play side sends; `{depth}` takes that side's Depth value. Analyze's
  Evaluation mode uses it when that engine's Evaluation limit is set to Configured command.
- `analyze_live` and `analyze_evaluation` are optional, per-engine Analyze search limits. Modes are
  `unlimited`, `depth`, `nodes`, or `time` (milliseconds); live analysis defaults to `unlimited`, and
  Evaluation defaults to `engine-default` (the existing configured `go` command), preserving behavior for older configs.
  Explicit limits build standard UCI `go depth`, `go nodes`, or `go movetime` commands without changing
  the Play `go` command.
- `analyze_multipv` is an optional integer (1–10, default 1) selecting how many principal variation lines (`MultiPV`) Analyze requests during live analysis for that engine.
- `color` is the `#RRGGBB` colour of that engine's best-move arrow in Analyze. It is filled from a
  palette when missing and written back when the user picks a new one.
- `piece_set` is the folder under `static/piece` the boards draw their pieces from — `fresca` when the
  key is absent, which is also what an incomplete set falls back to. Only a plain directory name is
  accepted, so a hand-edited file cannot point the loader outside that folder. `set_piece_set()` saves
  it and emits `signal_piece_set_changed()`, which every open board listens to.
- `arrow_order` is an optional boolean (default `false`) that numbers right-click thinking arrows
  1, 2, 3… beside each arrow in the Play tab. `set_arrow_order()` saves it and emits
  `signal_arrow_order_changed()`, which the Play board follows.

## Decisions

- **Empty engine list on first run.** When `config.json` is missing, it is created with an empty
  `engines` array and the default `fresca` piece set; users add engines through Setup.
- **A broken file is never overwritten.** If `config.json` does not parse, the registry is empty, `error()`
  says so, and `save()` refuses. The Setup tab shows the message and disables Add. The user keeps their
  data and can repair it by hand.
- **Saves are atomic.** The file is written to `config.json.tmp` and renamed over the old one.
- **An engine is added only after its handshake.** `probe_engine_async` launches the file, sends `uci`, and
  reads up to `uciok`. Its `id name` and `option name` lines are returned. A file that does not answer is
  refused. A program that never answers is killed after five seconds by a watchdog, so a bad file cannot
  freeze the window.
- **A process is killed with `chess_engine_kill`, not `terminate`.** `terminate` sends `quit` and waits for
  the process to exit, which never returns for a program that ignores `quit`.
- **SIGPIPE is ignored.** Writing to an engine that has already exited must fail with an error, not end the
  app. `main` sets it once at start.
- **JSON library:** nlohmann/json 3.11.3, vendored as a single header under `third_party/nlohmann/`.

## Known limitations

- The config is per executable directory. Copying the binary without its `config.json` starts with an
  empty config rather than the original one.
- Editing an engine's path or options is done by removing it and adding it again.
- Per-engine settings include UCI `options`, the Play `go` command, the Analyze live/Evaluation limits,
  and the Analyze arrow colour.
