---
id: analyze-tab
type: module-design
status: draft
title: Analyze tab — position workspace with FEN, PGN input and evaluation
references: [chessboard-widget]
---

## Responsibility

The Analyze tab (`src/analyze/anal.{h,cpp}`) is the workspace for examining a position rather than
playing a game. It shows a board you can move pieces on, beside a pane where a position can be loaded
by pasting a **FEN**, or a game pasted as **PGN** into a text area. It also shows the board's
evaluation: a bar beside the board, a best-move arrow on the board, and a centipawn curve. The engine
is chosen from one card per imported engine; any number of cards can run at once so their suggested
moves can be compared. Each card carries a colour picker for its arrow, saved per engine in
`config.json`. The move
list of the game on the board is shown under the PGN box. Reading a pasted PGN and variations are not
built yet.

## Boundary

- **The board is not this module's.** Rendering, click-to-move, move animation, the last-move
  highlight, the evaluation bar and FEN validation belong to `chessboard-widget`; this tab owns layout,
  input, the evaluation engine and the messages the user sees.
- **The tab owns its own evaluation engine.** It launches one engine process for evaluation only,
  separate from the Play tab's engine (`src/home_win/cb.cpp`), so engine moves and evaluation never
  queue behind one another.
- **The tab listens to the board for played moves only.** `signal_move_played` advances the plot's
  ply and requests a new evaluation. Nothing else reads the board.
- **The PGN box is inert by decision.** It holds pasted text and nothing reads it; its Load button is
  created insensitive. No PGN parsing exists anywhere in the app: neither the logic library nor the
  UI parses PGN, and no dependency was added for it.

## Evaluation

- **Engine.** Every engine in `config.json` gets its own card in a scrollable list (set up in
  Setup). There is no selector: a card's button starts and stops only that engine, and several can
  run at once. Its arrow colour is picked on the card and written back to config.json as `#RRGGBB`;
  the colour is restored on the next run. A missing binary is reported on that card's status line.
  Searching a new position restarts every running engine.- **Position history.** Each request carries a replayable `position fen <root FEN> moves <UCI moves>`
  command built from the board's own move list on the GUI thread. Replaying the moves from the FEN
  the analysis started at lets the engine apply threefold repetition and the fifty-move rule; the
  bare current FEN that used to be sent hid both.

- **Arrow colours.** Each running engine that has reported a best move draws its own arrow on the
  board, in that engine's saved colour, so the suggestions can be compared. The bar and curve are
  single-valued and follow the first engine with a score.
- **Search.** `go infinite`: analysis runs until the position changes, like the analysis boards on
  lichess and chess.com. The engine searches deeper and deeper, and each `info` line with a depth and a
  score refines the bar, the status line and the plot's current point. Stopping and starting are the
  only events that end a search, and they are driven by the board.
- **Sign.** UCI reports the score from the side to move. The tab converts it to White's point of view
  before it reaches the bar and plot, so the bar and plot never need to know whose turn it is.
- **Mate.** A forced mate is reported to the bar as a mate, which fills it completely for the winner;
  the plot caps its y range at ±1000 cp. Ordinary centipawn scores are not clamped, so the bar label
  shows the real value. A checkmated side to move (`mate 0`) is
  a win for the other side. The status line names the winner and the mate length.
- **Bar scale.** The bar uses the logistic curve lichess uses for winning chances, so a normal score
  never fills it: -1 pawn shows about 40% white, -6 pawns about 9%, and only a forced mate fills it.
- **Score label.** The bar carries its score as text: pawns with a sign, or `M<n>` for a forced mate
  in `n` moves. The label sits above the bar when White is ahead and below it when Black is ahead; a
  level score (0.0) sits below. Patricia reports a mate as `score mate n` in full moves, so the number
  is the engine's own count, and it can only appear when the engine has found the mate. A score is
  not shown for a checkmated position, because the engine sends no score for one.
- **Threading.** One worker thread reads the engine's output line by line. The GUI thread sends `stop`
  when the position changes, and the worker starts the new position once the old search reports its
  `bestmove`. Each scored line is posted through a `Glib::Dispatcher`, and a result is dropped if the
  board's FEN or the ply has moved on since it was requested, or if the engine has been stopped. A
  checkmated position reports no score. Stopping the engine (the card's button, or the destructor)
  sends `stop`, joins the worker, and then quits the engine.
- **Bar motion.** `ChessboardWidget` eases the bar toward each new score (about 160 ms), so refinements
  glide instead of jumping.
- **Best-move arrow.** The first move of the `pv` in the latest scored line is drawn on the board as an
  arrow. It follows the same refinements as the bar, is cleared as soon as the position changes, and is
  cleared when the engine stops. A result with no `pv` (checkmate) shows no arrow. A promotion also
  shows the promoted piece, semi-transparent, on the promotion square, so the engine's choice of queen,
  rook, bishop or knight is visible.
- **Plot x axis.** Plies since the position was loaded: the loaded position is 0, and each board move
  adds 1. Loading a new FEN clears the plot. Moves made while the engine is stopped advance the ply but
  add no point, so the curve bridges the gap. `EvalPlotWidget` (`src/home_win/eval_plot_widget.{h,cpp}`)
  draws the curve on a plain white background. The area between the curve and the zero line is filled
  white where White is ahead and black where Black is, switching at each zero crossing. The zero line is
  the only reference line; there are no grid lines.

## Decisions

- **Three panes: board | inputs | plot.** The outer horizontal `Gtk::Paned` holds the board (resize
  yes, shrink no) and an inner horizontal `Gtk::Paned` (resize no, shrink no). The inner split holds the
  FEN and PGN inputs on the left, starting at 380 px and at least 300 px wide, so a 56-character FEN stays
  readable. The right side is a vertical split with two panes only: the engine cards on top and the
  evaluation status and plot below. The top pane is as tall as its cards, but at most 70% of the right
  side; past that the cards scroll. The plot takes the rest (about 30% or more), so no empty space sits
  under the cards. The outer splitter starts at 460 so the board
  keeps the larger share.
- **Move list.** The moves played on the board, in SAN, numbered from the loaded FEN ("1. e4 e5 2. Nf3",
  or "1... e5" when Black moves first). The SAN comes from the logic library (`san_from_fen_and_uci`), with
  the FEN from before each move. It sits under the PGN paste box, is read-only, and is reset when a FEN
  loads.
  - *Rejected:* putting the engine card under the board or above the inputs. The card's score and the
    curve it draws belong together, and the inputs pane stays input-only.
- **The engine card is a `Gtk::Frame` with a status line and a Start/Stop button** (`EngineCard`,
  `src/home_win/engine_card.{h,cpp}`). It only reports the press; `AnalyzeTab` decides what starts or
  stops.
- **Board controls sit in their own button pane** at the top of the input column, above the FEN row. The
  pane is a box, so later board buttons are appended to it. The first is Flip, which reuses the Play tab's
  flip icon and tooltip.
- **FEN applies on button *or* Enter, with an inline status line** (green success / red failure) rather
  than a modal dialog or live application while typing. Inline keeps the user in the field, and there
  is an obvious moment to report an error; live application has no such moment and silently ignores
  half-typed input.
- **A rejected FEN leaves the board exactly as it was.** The tab never applies a position itself — it
  asks `ChessboardWidget::set_fen()`, which validates, and branches on the result: "Not a legal FEN —
  the board is unchanged." A blank field says "Paste a FEN first." instead, since that is a different
  mistake. Validation is mandatory here, not politeness: an unreadable FEN reaching the logic library
  aborts the process (see `chessboard-widget`).
- **Input is trimmed before use** — a pasted FEN usually carries a trailing newline — and the status
  text is escaped before going through Pango markup.
- **The PGN element is a text area with a disabled Load button**, not a working control and not a bare
  text area: the button marks where the action will land without inviting a click that does nothing.
  The alternative of a loadable game — final position, or navigation through the moves — was
  considered and deferred with the PGN design itself.
- **The engine bridge reads on a background thread.** The info lines that carry the score must arrive
  while the GUI thread sends `stop`. Output is queued by a reader thread, and stdin and the process sit
  behind their own locks, so every bridge call takes `&self`. `chess_engine_read_line` returns one line;
  `chess_engine_read_all_until` remains for the Play tab's `bestmove` reads.

## Known limitations

- **Pasted PGN does nothing yet**: pasted text is stored and displayed only. The move list shows the
  moves played on the board, not the pasted text.
- A position can only be reached by pasting a FEN or by playing moves from the start — there is no
  import from the Play tab's game, no move list and no undo, so a misclick or a bad paste can only be
  corrected by loading another FEN.
- An analysis runs until the position changes, so the engine uses one CPU core for as long as it is
  running. The card's Stop button is the only pause; there is no depth cap.
- Depth gains slow down quickly, so the bar settles in the first few seconds and moves only a little
  after that. A new position waits for the engine to acknowledge `stop`, which is near-instant under
  `go infinite`.
- The Windows and Linux seeded engines in `config.json` are not verified for this tab.
