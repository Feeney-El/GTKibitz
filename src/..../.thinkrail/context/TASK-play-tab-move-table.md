---
id: play-tab-move-table
type: task-spec
status: draft
title: Move-history table in the Play tab's right pane
references: [play-tab, chessboard-widget]
---

## Request
Make the Play tab's right pane a beautiful two-column table that records the moves of each step.

## Findings
- The right pane today: `m_scrolled_window` (140x100 request, h-expansion off, horizontal policy
  NEVER) holding `m_grid` — 50 rows pre-built as (number, white, black) blank `Gtk::Label`s in a
  `Gtk::Grid` with 8/12 spacing. **Nothing ever writes to it**: the 50 rows are permanent dead space.
- Moves *are* collected: `ChessboardTab::uci_move_list` (a `std::vector<std::string>` of UCI strings)
  is appended in `on_player_move_played()` (human click) and in `on_engine_calculation_finished()`
  (engine reply). So the data for a table already exists; only the rendering is missing.
- `ChessboardWidget` separately keeps its own `m_uci_move_list` purely for the last-move highlight,
  cleared by `set_fen()`.
- **SAN is not available to C++.** shakmaty has `San::from_move(pos, m)` in the Rust logic library,
  but `chess_logic_rs.h` exports only `get_board_array`, `generate_valid_move` and
  `play_move_and_get_fen`. Showing `Nf3`/`O-O`/`exd5` instead of `g1f3` needs one new FFI function
  (the CMake custom target rebuilds the static lib automatically when `lib.rs` changes).
- The Undo (`m_goback_button`) and Hint (`m_hint_button`) buttons are built but have **no handlers**,
  so today a game can only ever grow — there is no way to remove a row.

## Product — pending answers

## Design — pending
