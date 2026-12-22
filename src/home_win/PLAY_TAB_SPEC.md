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
  control presets and clock spinners; Engine → engine selector + `UCI…` options button, search limit
  selector (`Depth`, `Nodes`, `Time (ms)`, or `Engine default`) + value spinner, and only the
  UCI-backed quick controls that the selected engine actually declares in its `uci` reply (`Limit
  Elo` toggle + Elo slider when both `UCI_LimitStrength` and `UCI_Elo` are declared; `Threads` and
  `Hash MB` spinners only when declared; `Random` dropdown `Off / Low / Medium / High` when
  `MultiPV > 1` is declared, sampling across the engine's top `MultiPV` lines by centipawn/rank
  softmax), each bound to the engine's probed min/max range. A stack keeps the card at the height of
  its tallest page, so switching type does not make the row jump.
- **Time control is preset-first**: 1|0, 3|2, 10|5, 30|0 fill the clock spinners and lock them, and
  Custom unlocks both. Presentation-wise this is the familiar choice; it also makes an inconsistent
  preset/clock pair impossible to display.
- **Chips are plain buttons tracked by index**, not radio widgets: GTK4's `GtkToggleButton` has no
  group API and `GtkCheckButton` grouping would force radio indicators to be styled away.
- **The setup row is a box, not a paned.** Two independently draggable halves cannot stay aligned, so
  the nesting paned that used to separate them is gone; the cards are homogeneous and equal-width.
- **The board keeps the space**: the setup row sizes to its content and sits at the bottom of the
  left column, so the board absorbs extra height as the window grows.
- **Captured pieces are the board's, not this tab's.** The rows just above and below the board come
  from `chessboard-widget`, counting from the standard starting position the tab begins at; the tab
  wires nothing. The same call to `flip_board()` that swaps the clocks swaps them, because the row
  above always belongs to the player whose pieces are at the top.
- **Clocks are opt-in per side, from the cards.** A human side runs on its own card's time control.
  An engine side has no time control of its own, so it runs on the Human card's. Engine against
  engine has no clock. The clocks start once both sides have moved, and then the side to move runs
  its clock. A time-out ends the game: the board stops accepting moves, and the engine's move is
  discarded if its side ran out first.
- **The player type and time control lock when the clocks start.** The cards' identity row and
  Human page are disabled once the clocks run, so the time control cannot change mid-game. An
  engine's search settings (engine choice, search limit mode/value, threads, hash, Elo, and UCI
  option overrides) stay editable: changing them cancels a search that is already running, discards
  its `bestmove`, and restarts with the new values, so a limit or UCI option change takes effect
  immediately instead of waiting for a slow search to end.
- **Each engine side has its own engine, chosen from Setup.** The engine page of each card has a
  dropdown of the engines in `config.json` (see `setup-tab`) and a `UCI…` button that opens
  `UciOptionsDialog` (`src/home_win/uci_options_dialog.{h,cpp}`). The dialog probes the selected
  engine's `uci` reply (cached per binary path), presents a filterable editor for every declared
  `check`, `spin`, `combo`, `string`, and `button` option, and syncs `Threads`, `Hash`,
  `UCI_LimitStrength`, and `UCI_Elo` bidirectionally with the card's quick controls. Each engine
  side launches its own process on its first move and keeps it; whenever UCI options change on a
  running engine, only the changed or reset options are re-sent (`setoption` + `isready`/`readyok`)
  before the next `position`/`go`. Switching engines resets that side's per-engine UCI overrides and
  initialises the limit control from the newly chosen engine's `go` template (e.g. `go nodes 1` →
  `Nodes: 1`, `go depth {depth}` → `Depth`). Only options declared in the engine's `uci` reply are
  ever sent, so Lc0 is never sent `UCI_Elo`.
  - *Rejected:* one dropdown for the whole tab. Two engines can play each other only when each side has
    its own choice.
- **Closing never waits for an engine to finish thinking.** Closing the tab first sends `stop` to
  every engine that is set up for a side; an engine answers with its `bestmove` at once, and the search
  thread then ends. An engine that has not answered within a second is killed, which also ends the
  thread's pending read, so the thread always finishes. Only after that are the engines released.
  Release is itself bounded: `quit`, one second to leave, then a kill.
  - *Rejected:* joining the search thread before sending `stop` (the old order: closing waited for the
    whole search, which at depth 25 is minutes); a timed join without a kill (the thread is blocked in
    a read, so the join could never complete).
  - Engine slots are guarded by one lock, and an engine is destroyed only after it has been cleared from
    its slot, so a shutdown never reaches an engine that has already been freed.
- **Play starts the game from the position on the board.** Selecting an engine does not start a search
  and human moves do not trigger an engine reply until Play is pressed; this also holds after Stop.
  Play never resets the board, so moves made before Play (or preserved by Stop) are kept and the engine
  receives their history in `position ... moves ...`. The clock strips stay hidden until Play; clocks
  and card locking begin only once the game is running, and Stop pauses the clocks without clearing
  the position or move history.
- **Stop kills every engine process without clearing the game.** It hard-kills engine processes
  immediately instead of waiting for them to honour `stop`/`quit`, so the first click always takes
  effect at once. The board, move list, clocks' remaining time and player setup stay as they are;
  Play resumes from that position and relaunches an engine on its next search.
- **Restart is a fresh Play tab.** It kills the engines and hint worker, returns the board to the
  standard start, clears the move list, resets the clocks/status, and unlocks the cards. Player and
  engine choices are kept so the same game can be started again with Play.
- **Undo rebuilds the board from its start FEN.** Against one human and one engine it removes the
  human's latest move and everything after it, so the same side can replay; in other modes it removes
  one ply. The scorebook follows the same removals and clocks reset for the replayed sequence.
- **Hint runs through the side-to-move engine without playing a move.** It uses the side's Play
  settings, draws the engine's best move as a blue arrow, and discards the result if the position
  changes, Stop/Restart is pressed, or the search is cancelled. Any move clears the hint arrow.
- **Move table context menu.** Right-clicking anywhere in `MoveTable` opens a popover with **Copy
  current FEN** (copies the current board FEN) and **Copy PGN till now** (copies the SAN movetext
  recorded so far; disabled when no moves have been played).
- **The engine receives the whole game, not a FEN snapshot.** Before each search the board builds
  `position fen <start FEN> moves <every UCI move>`, snapshots it on the GUI thread, and passes the
  copy to the engine worker. Replaying the moves is what lets the engine apply threefold repetition
  and the fifty-move rule; a bare current FEN carries neither. The move list is the board widget's
  own history, so human and engine moves are both included in order.



- **The game ends on checkmate, draw rules, or time-out.** After every move, the Play tab asks the
  logic library (`game_state_from_history`) to evaluate the full move history from the start FEN for:
  checkmate (`1-0` / `0-1`), stalemate, insufficient material, threefold repetition (FIDE position
  identity: board, side to move, castling rights, and legal en passant square), and the fifty-move
  rule (`1/2-1/2`). Checkmate takes precedence over draw rules (e.g. checkmate on the 50th move). On
  time-out, if the opponent has insufficient material to mate (`has_insufficient_material_from_fen`),
  the game is drawn (`1/2-1/2`); otherwise the opponent wins (`1-0` / `0-1`). When the game ends, the
  board locks, the clocks stop, the engine is not asked for a move again, and `MoveTable` displays the
  result (`1-0`, `0-1`, or `1/2-1/2`) and reason at the bottom of the move list (and appends the
  result marker when copying PGN). Undoing a move or restarting clears the result. An engine that
  answers with a move the board rejects (such as the null move `a1a1` that engines print when they
  have no move) is reported on the status line, not retried.

## Known limitations

- **A force-quit cannot run cleanup.** Patricia-5, Stockfish and Lc0 all exit when the app dies, because
  the OS closes their input and they stop on end-of-input even mid-search. An engine that does not read
  its input while it searches survives a force-quit and keeps thinking until its search ends. A normal
  close still stops it within about a second.
- **The clocks are not given to the engine.** The clocks run, but the engine's search stays
  depth-limited.
- **Maia 1100 (Lc0) ignores the strength controls.** Its strength comes from the weights file and its
  `go nodes 1` template, and Lc0 declares no `UCI_Elo`, so the Elo and Depth values do not change its
  moves.
- **CPU Lc0 is slow at high depth.** Lc0 does accept `go depth N`, but on a CPU backend depth 15 can
  take minutes while depth 2 finishes in a fraction of a second. The Depth control is passed through
  verbatim; lower it before starting an engine move if the search feels stuck.
- **A failed launch is reported on the Play tab's status line** ("Could not start …"), and the side
  waits until a choice is made or the engine is fixed in Setup.
- The move-history column is a fixed 50-row grid of blank labels; it fills as moves are played but
  cannot scroll back through a loaded game.
