---
id: play-tab
type: module-design
status: draft
title: Play tab — game board, player setup and engine orchestration
references: [chessboard-widget]
---

## Responsibility

The Play tab (`src/home_win/cb.{h,cpp}`) is where a game is played: the board, a move-history column,
the flip/undo/hint bar, one setup card per player, the engine orchestration that answers a human
move, and the two player clocks. It owns *who* is playing (human or engine, per colour), *when* the
engine must move, the engine process itself, and the clocks' running and time-out.

It also owns `PlayerCard` (`src/home_win/playerCard.{h,cpp}`) — the widget that presents one player.
Both colours use it, so their panels are identical by construction.

## Boundary

- **The board is not this module's.** Rendering, click-to-move and animation belong to
  `chessboard-widget`; this tab only calls `play_move()`, `get_fen()` and `flip_board()`.
- **Rules are not this module's** — move legality and the resulting FEN come from the Rust logic
  library over FFI (`chess_logic_rs.h`), as everywhere else in the app.
- **The clocks are game state, not board state.** `GameClock` (`src/home_win/game_clock.{h,cpp}`) is
  pure logic that works in milliseconds, so this tab owns the clocks, but the widget draws nothing
  about time. The board only gets an input lock when the game ends.
- **The engine is a process this tab manages, not logic it implements.** It launches the binary via
  `chess_engine_launch`, sends UCI commands, and reads back `bestmove` on a worker thread
  (`m_engine_thread` + `Glib::Dispatcher`), so the UI never blocks on a search.
- **`PlayerCard` does not talk to the engine.** It holds the player's choices and reports when the
  human/engine choice changes; deciding what to do with those choices is this tab's job.

## Decisions

- **One setup card, two instances.** The two sides of the setup row are the same widget, appended to a
  homogeneous box, with White first. Copying a layout block per colour is what produced the original
  defect — Black stacked its controls vertically while White laid them side by side and offered no
  engine fields at all — and a shared widget makes that class of drift impossible.
- **A card shows one type's fields at a time**, in a `Gtk::Stack` (crossfade): Human → name, time
  control presets and clock spinners; Engine → strength, depth, threads, hash. A stack keeps the card
  at the height of its tallest page, so switching type does not make the row jump.
- **Time control is preset-first**: 1|0, 3|2, 10|5, 30|0 fill the clock spinners and lock them, and
  Custom unlocks both. Presentation-wise this is the familiar choice; it also makes an inconsistent
  preset/clock pair impossible to display.
- **Chips are plain buttons tracked by index**, not radio widgets: GTK4's `GtkToggleButton` has no
  group API and `GtkCheckButton` grouping would force radio indicators to be styled away.
- **The setup row is a box, not a paned.** Two independently draggable halves cannot stay aligned, so
  the nesting paned that used to separate them is gone; the cards are homogeneous and equal-width.
- **The board keeps the space**: the setup row sizes to its content and sits at the bottom of the
  left column, so the board absorbs extra height as the window grows.
- **Clocks are opt-in per side, from the cards.** A human side runs on its own card's time control.
  An engine side has no time control of its own, so it runs on the Human card's. Engine against
  engine has no clock. The clocks start once both sides have moved, and then the side to move runs
  its clock. A time-out ends the game: the board stops accepting moves, and the engine's move is
  discarded if its side ran out first.
- **Setup locks at the start of the clocks.** Once they run, the cards' setup is disabled, so the
  time control cannot change mid-game. The Play tab has no new-game control, so the lock lasts
  for the session.
- **The engine still reads one depth and one engine.** A single engine handle serves both colours, and
  the search depth comes from the Black card regardless of which colour the engine plays.

## Known limitations

- **Some setup values are not wired to anything yet.** Elo, threads and hash are held in the cards and
  displayed. Only depth is sent to the engine, from the Black card. Nothing sends setoption for
  Elo/threads/hash. The clocks do run, but the engine is not given the clock values, so its search
  stays depth-limited.
- **On macOS the strength controls are display-only**: the engine is Lc0 running the Maia 1100
  weights, whose strength is baked into the weights file, and the tab sends `go nodes 1` there, so
  depth is ignored too.
- Engine launch paths are hard-coded per platform, and a failed launch is only reported on stderr —
  the cards cannot show that no engine is available.
- The move-history column is a fixed 50-row grid of blank labels; it fills as moves are played but
  cannot scroll back through a loaded game.
