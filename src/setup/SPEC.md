---
id: setup-tab
type: module-design
status: active
title: Setup tab — configuration sections, starting with engines
references: [app-config, play-tab, analyze-tab]
---

## Responsibility

The Setup tab (`src/setup/setup_tab.{h,cpp}`) is where the user configures the app. It sits beside Play
and Analyze. Its body is two panes split vertically, like Chrome's vertical tabs: a sidebar of sections on
the left and the chosen section on the right. Engines is the first section, Appearance the second.

## Boundary

- **The Setup tab edits configuration; it does not play or analyse.** Play and Analyze read the engine list
  from `AppConfig` (see `app-config`) and show it in their own dropdowns.
- **Each section is a page of `Gtk::Stack`**, selected from the sidebar. A section owns its widgets and its
  calls into `AppConfig`; the sidebar knows only section names.

## Engines section

- **List.** One row per imported engine, with its name, its path and a Remove button. Remove writes the
  config at once.
- **Add.** Name (optional), path (typed, or chosen with Browse), and Add. Add checks that the path is a
  file, then runs the uci handshake on a worker thread. The button is disabled while the check runs.
  - The name is the typed name, else the engine's own `id name`, else the file name.
  - A name that is already in the list is refused.
  - On success the entry is saved and the list refreshes; Play's and Analyze's dropdowns refresh from the
    same signal.
- **Feedback** is one status line under the form: green for success, red for a refusal, with the reason.
- **A broken config** (see `app-config`) shows its message above the list, and Add is disabled.

## Appearance section

- **One setting so far: the pieces.** `src/setup/appearance_page.{h,cpp}` offers one radio button per
  piece set — every directory under `static/piece` that holds at least a white king, so a set dropped
  in later appears without a code change. Each button previews its own white king, and the label is
  the directory name capitalised.
- **Choosing one is the whole save.** The page never keeps state of its own: it calls
  `AppConfig::set_piece_set()`, which writes `config.json`, and the status line under the frame says
  what was applied or that the file could not be written. The open boards reload their pieces from
  `signal_piece_set_changed()`.
- **The current set is marked before the buttons are connected**, so merely opening the page reports
  nothing and writes nothing.
- **Arrow order** is a check button directly under the Pieces frame (off by default). It saves
  `arrow_order` through `AppConfig::set_arrow_order()` and tells the Play board to number its
  right-click arrows 1, 2, 3… beside each arrow.

## Decisions

- **Browse uses `Gtk::FileDialog`** with its parent window, so the dialog is modal to the app. The dialog
  object is kept on the page until the user answers.
- **The handshake runs before anything is saved.** The engine is never launched from the list itself; the
  Play and Analyze tabs launch it when it is chosen.

## Known limitations

- No way to edit an existing engine; remove and add again.
- No option editing in the UI. Engine options (such as Lc0's `WeightsFile`) are edited in `config.json`.
