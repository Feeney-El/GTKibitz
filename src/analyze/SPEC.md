---
id: analyze-tab
type: module-design
status: draft
title: Analyze tab — position workspace with FEN, PGN input and evaluation
references: [chessboard-widget, sound-player]
---

## Responsibility

The Analyze tab (`src/analyze/anal.{h,cpp}`) is the workspace for examining a position rather than
playing a game. It shows a board you can move pieces on, beside a pane where a position can be loaded
by pasting a **FEN**, or a game pasted as **PGN** into a text area. It also shows the board's
evaluation: a bar beside the board, a best-move arrow on the board, and a centipawn curve for each
engine you ask to analyse the whole game. The engine
is chosen from one card per imported engine; any number of cards can run at once so their suggested
moves can be compared. Each card carries a colour picker for its arrow, saved per engine in
`config.json`, and an **Evaluation** toggle that puts that engine's score on the curve below. The moves of the
game on the board are shown under the PGN box as clickable moves, with alternatives indented below
the move they replace; the arrow keys step back and forth through them once the list has focus, and a
move's right-click menu makes its branch the main line, rewrites the PGN box from the tree, copies
the game up to that move or cuts it off there. A
pasted PGN is read into the same move tree.

## Boundary

- **The board is not this module's.** Rendering, click-to-move, move animation, the last-move
  highlight, the evaluation bar and FEN validation belong to `chessboard-widget`; this tab owns layout,
  input, the evaluation engine and the messages the user sees.
- **The tab owns its own evaluation engine.** It launches one engine process for evaluation only,
  separate from the Play tab's engine (`src/home_win/cb.cpp`), so engine moves and evaluation never
  queue behind one another.
- **The tab listens to the board for played moves only.** `signal_move_played` adds the move to the
  move tree below the current move, advances the plot's ply and requests a new evaluation. Nothing else
  reads the board.
- **PGN is read by the tab, moves are resolved by the logic library.** `parse_pgn`
  (`src/analyze/pgn.{h,cpp}`) reads headers, move numbers, comments, NAGs, annotations and nested
  variations. Each SAN move is resolved with `uci_from_fen_and_san`, the reverse of
  `san_from_fen_and_uci`, so the logic library only answers single moves. Only the first game of the text is read.

## Evaluation

- **Engine.** Every engine in `config.json` gets its own card in a scrollable list (set up in
  Setup). There is no selector: a card's button starts and stops only that engine, and several can
  run at once. Its arrow colour is picked on the card and written back to config.json as `#RRGGBB`;
  the colour is restored on the next run. A missing binary is reported on that card's status line.
  Each card also opens a settings window for its live-analysis and whole-game Evaluation search limits;
  they are saved per engine. Searching a new position restarts every running engine that is not walking the game.
- **Position history.** Each request carries a replayable `position fen <root FEN> moves <UCI moves>`
  command built from the path in the move tree to the selected move on the GUI thread. Replaying the
  moves from the FEN the analysis started at lets the engine apply threefold repetition and the
  fifty-move rule; the bare current FEN that used to be sent hid both.

- **Arrow colours.** Each running engine that has reported a best move draws its own arrow on the
  board, in that engine's saved colour, so the suggestions can be compared. The bar is single-valued
  and follows the first engine with a score.
- **Live search.** Each engine's saved limit selects `go infinite` (the default), `go depth N`,
  `go nodes N`, or `go movetime N` (milliseconds). An unlimited search refines the bar, status line,
  and plotted point as `info` lines arrive; a bounded search ends at its selected limit. A new position
  replaces the current search, and saving changed settings restarts an active engine on the current position.
- **Whole-game walk.** A card's **Evaluation** toggle is one shot: it launches that engine if it is
  stopped, scores the game as played — the loaded position first, then one position per main-line
  move, variations excluded — and once the last ply is answered, the engine stays running as a live search of the board's position, so later clicks are scored. Each search is
  bounded by the selected Evaluation limit. The default uses the engine's configured `go` command from
  `config.json` with `{depth}` filled in at 15, so `go depth 15` and Maia's `go nodes 1` remain as configured;
  explicit limits use `go depth`, `go nodes`, or `go movetime`. Until it ends, a walk owns that engine:
  a position change does not pre-empt it, and untoggling cancels it, which stops the engine as well.
  The card and status line count the plies as they are scored, and a finished walk leaves the card
  reading "Analysed N positions". A completed curve is cached for the current session against its ordered
  game positions, Evaluation limit, engine path, and UCI options. Untoggling only hides a completed curve;
  re-toggling with the same cache key restores it without launching the engine. A changed game or
  evaluation configuration starts a fresh walk. An incomplete/canceled walk is never treated as complete.
- **Sign.** UCI reports the score from the side to move. The tab converts it to White's point of view
  before it reaches the bar and plot, so the bar and plot never need to know whose turn it is.
- **Mate.** A forced mate is reported to the bar as a mate, which fills it completely for the winner;
  the plot caps its y range at ±1000 cp. Ordinary centipawn scores are not clamped, so the bar label
  shows the real value. A checkmated side to move (`mate 0`) is
  a win for the other side. The status line reads a mate the way the bar does — `M7`, or `checkmate`
  once it is delivered — not the placeholder `±10.00 pawns` the UCI conversion stores for it.
- **Bar scale.** The bar uses the logistic curve lichess uses for winning chances, so a normal score
  never fills it: -1 pawn shows about 40% white, -6 pawns about 9%, and only a forced mate fills it.
- **Score label.** The bar carries its score as text: pawns with a sign, or `M<n>` for a forced mate
  in `n` moves. The label sits above the bar when White is ahead and below it when Black is ahead; a
  level score (0.0) sits below. Patricia reports a mate as `score mate n` in full moves, so the number
  is the engine's own count, and it can only appear when the engine has found the mate. A score is
  not shown for a checkmated position, because the engine sends no score for one.
- **Threading.** One worker thread per engine drains a FIFO of searches that the GUI thread fills:
  the selected live limit or one finite search per ply of a walk. To redirect an engine the GUI
  thread replaces its queue and sends `stop` to the search that is running; a search cut that way
  posts no score, because the search that replaces it is already queued. The live search posts every
  scored line through a `Glib::Dispatcher`, so the bar and the curve follow it as it deepens; a walk
  posts one result per position, when that position's search ends. That unit matters: a depth-bounded
  search prints one scored line per depth, and counting those as finished positions ends the walk
  about a tenth of the way into the game — which is what it did before the walk was fixed to answer
  once per ply. A live result is dropped when the board's FEN or ply has moved on
  or the engine has been stopped, while a walk's result is always kept: it belongs to a ply the board
  may have left, and it is the curve's data. A checkmated position reports no score. Stopping an
  engine (the card's button, the destructor) clears its queue, sends `stop`, joins
  the worker, and then quits the engine.
- **Bar from the curve.** When the board sits on a main-line ply that a plotted (or any) engine has scored,
  the bar shows that score at once, mate included, even with no engine running. Variations have no curve
  point and show no stored score. With no stored score and no engine running, the bar is cleared; while an
  engine runs, its live search sets the bar.
- **Bar motion.** `ChessboardWidget` eases the bar toward each new score (about 160 ms), so refinements
  glide instead of jumping.
- **Best-move and MultiPV arrows.** The first move of each `pv` in the latest scored lines is drawn on the
  board as an arrow in the engine's saved colour. The best move (`multipv 1`) keeps the full thickness and
  opacity, while alternative lines (`multipv >= 2`) are drawn thinner and more transparent underneath it.
  Arrows follow the same refinements as the bar, are cleared as soon as the position changes, and are
  cleared when the engine stops. A result with no `pv` (checkmate) shows no arrow. A promotion also
  shows the promoted piece, semi-transparent, on the promotion square, so the engine's choice of queen,
  rook, bishop or knight is visible.
- **Multiple lines (MultiPV) in engine cards.** Each engine's Settings dialog includes a **Multiple lines**
  spin control (1–10, persisted as `analyze_multipv` in `config.json`). When the engine declares UCI
  `MultiPV`, live analysis sets it to the configured count while whole-game Evaluation walks use `2`
  so the move classifier can detect positions where the opponent has only one holding reply (`!?`).
  While an engine is running live, its card extends below the action buttons (`PvLinesView`,
  `src/home_win/pv_lines_view.{h,cpp}`) to show each line's score and numbered SAN continuation (e.g.
  `+2.00 1. Ne4 b5 2. Bc3 a3 ...`). Stopping the engine clears and hides those lines, collapsing the card.
  Hovering a move highlights it and shows a floating mini-board preview (`MiniBoardWidget`,
  `src/home_win/mini_board_widget.{h,cpp}`) of the board position after that move (respecting board flip
  and piece set). Clicking a move appends the PV prefix up to that move into the move tree as a new
  branch in the Moves list and navigates the board to that position.
- **Plot x axis.** Plies since the position was loaded: the loaded position is 0, and each board move
  adds 1. Loading a FEN or a PGN clears every engine's history, because the ply axis restarts. A ply
  without a score gets no point, and the line joins the plies that have one. The y range follows the
  largest swing of the plotted curves, capped at ±10 pawns.
- **The curve is per plotted engine.** Each curve belongs to an engine whose **Evaluation** toggle is
  on, is drawn in that engine's arrow colour (`EvalPlotWidget`,
  `src/home_win/eval_plot_widget.{h,cpp}`), and shares one set of axes with the others, so engines can
  be compared ply by ply. Under it is the engine's last score per ply; it survives untoggling and the
  engine stopping, because untoggling only hides the curve. Re-toggling reuses a completed matching
  walk; otherwise it walks the game and overwrites each ply as answers arrive. The cache lasts only for
  the current session. Before any toggle is pressed the chart says so instead of
  drawing, and the toggle state is not saved in `config.json` — every session starts empty.
- **Chart style.** One coloured line per engine, on the theme's view background; the zero line is the
  only reference line and there are no grid lines. There is no area fill: the
  white/black band was dropped with the single-curve chart, once the chart became a comparison of
  engines. A one-line legend above the chart names the colours when more than one curve is shown.
- **Point picking.** Moving the pointer near a scored ply (within 12 px of its x) draws a thin vertical
  guide across the plot; the pointer becomes a hand. Clicking
  moves the board to that ply on the main line, as the move tree's main line numbers its plies, and
  the curve is unchanged. Ply 0 is the loaded position. A click anywhere in the chart also gives it
  keyboard focus, and **Left/Right** then step to the previous/next move exactly as they do in the
  move list, which scrolls to follow. A focus outline shows while the chart holds the keyboard.
- **Selected ply.** A solid dark vertical line marks the ply of the move selected in the move list, and
  moves with every selection change. The axis extends to that ply, so the line shows even past the last
  score.

## Decisions

- **Three panes: board | inputs | plot.** The outer horizontal `Gtk::Paned` holds the board (resize
  yes, shrink no) and an inner horizontal `Gtk::Paned` (resize no, shrink no). The inner split holds the
  FEN and PGN inputs on the left, starting at 380 px and at least 300 px wide, so a 56-character FEN stays
  readable. The right side is a vertical split with two panes only: the engine cards on top and the
  evaluation status and plot below. The top pane is as tall as its cards, but at most 70% of the right
  side; past that the cards scroll. The plot takes the rest (about 30% or more), so no empty space sits
  under the cards. The outer splitter starts at 460 so the board
  keeps the larger share.
- **The captured-piece rows count from the loaded position, not from a standard start.** The board
  draws them (`chessboard-widget`), but this tab decides what they count from: `set_material_baseline()`
  is called with the loaded FEN, with the PGN's root position (its `[FEN]` header when it has one), and
  with the start position on Reset. Stepping through the move list or the plot leaves the baseline
  alone, so a jumped-to ply shows what the game lost up to it, and a pasted mid-game FEN starts with
  empty rows instead of a board's worth of missing pieces.
- **Move tree.** Every move is a node: its UCI and SAN, the FEN after it, and its children. The first
  child is the main line; the others are variations. A move played on the board from an earlier
  position becomes a variation of that position, and a move already in the tree is reused. The tree is
  reset by a FEN load and replaced by a PGN load. **Make main line** only reorders the children at
  each fork above the chosen move, so no node changes address and pointers into the tree — the
  selection, an engine's request — stay valid.
- **Move list.** A read-only text box. Each line of moves is a paragraph ("1. e4 e5"), and each
  alternative to a move is a paragraph indented two characters, with a grey rule at its left; the main
  line continues in a new paragraph below it. A click on a move selects its position: the board shows it,
  gliding from the position that was selected before (chessground's position diff), and the engines
  analyse it. A jump of several plies therefore animates every piece that changed, as lichess does;
  loading a FEN or a PGN still snaps directly to its position. The selected move is bold on the board's last-move green. The text box
  takes all the height below the PGN paste box, so it is only scrolled once it holds more lines than that
  space.
  - **Keyboard.** **Left** selects the move before the current one and **Right** the next move of the
    main line, with exactly the effect of a click. The keys belong to the tab, not to the widget under
    the pointer: an `EventControllerKey` in the capture phase is installed on the *window* the first
    time this tab is mapped (a tab-level controller would miss the case where nothing at all has the
    focus, which is what a click on the board leaves behind), and `get_mapped()` keeps it to this page.
    So the arrows step with the focus on a button, an engine card, the move list, the plot or the
    board — the whole tab, in practice. The FEN entry and the PGN box are the exception and keep the
    arrow keys for their caret; that check walks the focus widget's parents, because a `Gtk::Entry`
    hands the focus to an inner `GtkText` and `has_focus()` on the entry is then false. Modified
    arrows (Ctrl/Shift/Alt) are never consumed, so word-wise caret movement still works everywhere.
    Left stops at the loaded/start position (the tree's root, ply 0, where no move is highlighted in
    the list), and Right stops at the end of the line. A
    keyboard-selected move is scrolled into view; a clicked one already is. The keys only emit a step
    request; `AnalyzeTab::step_move()` owns the tree navigation, and the move list's and plot's own
    controllers call the same place, so every surface moves the position identically.
  - **Mouse wheel.** With the pointer over the analysis board, wheel up selects the previous move and
    wheel down the next, exactly like Left/Right. A vertical `EventControllerScroll` with `DISCRETE`
    turns each mouse notch or trackpad gesture into whole units; one event moves one ply and is
    consumed, so the board never scrolls its container. The wheel deliberately belongs to the board,
    not the whole tab, leaving the engine list and PGN/move-list scrolling alone.
  - **Stepping clicks.** Selecting a move exactly one ply from the current one plays its sound through
    `sound-player` — `check_state_from_fen(node->fen)` picks the mate clip on 2, the check clip on 1,
    else the capture clip from `x` in the node's SAN, else the move clip. A jump of several plies is
    silent: the plot's click and a list click further along move the board without a move to hear,
    which is the same distinction the widget makes with its `set_fen` glide. A move played on this
    tab's board is not sounded here at all; it already clicks from `ChessboardWidget::play_move()`.
  - **The text is not selectable with the mouse, and the text box's own menu is not there.** The
    widget brings its own capture-phase click gestures and removes every gesture and keybinding
    controller `GtkTextView` arrives with: claiming a press does not deny a gesture that is not in
    our group, which is how the list used to smear a text selection and how GTK's Cut/Copy/Paste
    popover kept appearing beside it. Focus, hit testing, the keys and the menu are the widget's own.
    The wheel is not a gesture sequence and still scrolls.
  - **Right click opens the move menu.** It selects the move first, exactly as a click does, then
    opens a small popover of four items at the pointer; off a move there is no menu. A rebuild of
    the list closes it, and every item reports on the PGN status line — the place the tab already
    says what an input did.
    - **Make main line** — reorders every fork above that move so its branch comes first: the move
      and everything after it become the game, and the line that was main becomes an indented
      variation below it. The item is greyed out on a move that is already on the main line. The
      PGN paste box is rewritten from the tree (`pgn_from_tree`, `src/analyze/pgn.{h,cpp}`): the
      main line first, the old main line and every other alternative in parentheses after the move
      they replace, annotations as move suffixes, a `[FEN]` header when the game does not start at
      the standard position, and `*` as the result. Comments, clocks and the game's other headers
      are not kept by the tree, so the generated text has none; loading it rebuilds the same moves
      and variations. The scored curves are cleared as for a removal, because a curve is keyed by
      ply on the main line and those plies now name different positions; a running live search is
      on the position on the board and carries on.
    - **Copy PGN until here** — the movetext of that move's branch, from the game's first move to that
      one: `1. e4 e5 2. Nf3 Nc6`. No headers, no result and no variations, and a branch that starts
      from a FEN keeps its real numbering (`27... Rb8`) instead of pretending to open the game.
      Each move's number and side come from the move node, so no notation rule is re-derived.
    - **Copy FEN now** — the FEN stored on that move: the position the board shows once the move is
      selected.
    - **Remove move from here** — deletes that move and every continuation below it; alternatives to
      earlier moves survive. The position before it becomes the selected one, so board, list and
      engines follow as they do for any other selection, and the curves are cleared with a running
      walk cancelled, exactly as for a newly loaded game. The PGN paste box keeps its text, so Load
      puts the game back. It is a cut, not an undo: the removed moves are gone from the tree.
  - *Rejected:* a `Gio::Menu` with `Gtk::PopoverMenu` for the three items. It buys platform-standard
    item styling at the cost of a menu model and an action group, against an app that builds its
    controls by hand. *Rejected:* adding the items to GTK's menu with `set_extra_menu()`, which
    leaves the Cut/Copy/Paste items in place — those are what should go.
  - *Rejected:* a grid of buttons (a FlowBox of chips). Its padding made every turn about 30 px apart,
    against roughly 18 px for text, and its rows could not wrap with the indent.
  - *Rejected:* putting the engine card under the board or above the inputs. The card's score and the
    curve it draws belong together, and the inputs pane stays input-only.
- **The engine card is a `Gtk::Frame` with a status line, Start/Stop, Evaluation and Settings controls**
  (`EngineCard`, `src/home_win/engine_card.{h,cpp}`). It reports user actions; `AnalyzeTab` owns engine
  lifecycle and chart behavior. Settings use separate limits for live analysis and whole-game Evaluation
  because the modes have different defaults: unlimited live search versus the configured finite Evaluation
  command. The compact dialog persists per-engine choices; saving while active quits and relaunches that
  engine, restarting live analysis on the current position or restarting an Evaluation walk from the
  beginning and replacing its partial curve. The card title shows the scaled dual-ball GIF while the
  process is active; its animation stops and hides when the process stops. The existing status line
  continues to report startup and launch failures. Evaluation is a one-shot walk: its toggle can start an
  engine, and untoggling during a walk stops it. After a walk completes the engine keeps running live.
  - *Rejected:* saving the Evaluation toggle in `config.json` beside the arrow colour. A plot button
    that comes back pressed after a restart would be surprising, and the curve depends on the game
    that was loaded anyway.
  - *Rejected:* a second engine process for walking, so the live analysis of the visible position
    keeps running. It doubles the CPU and the memory (neural engines load their weights per process)
    for a job that lasts seconds.
- **Board controls sit in their own button pane** at the top of the input column, above the FEN row. The
  pane is a box, so later board buttons are appended to it: Flip first, reusing the Play tab's flip
  icon and tooltip, then Reset.
- **Reset returns the tab to a fresh game.** It is not a move-tree edit: the board goes to the
  standard starting position (the flip is a view setting and stays), the tree is reset there so the
  move list reads "No moves yet.", the PGN paste box and the FEN field are emptied with both status
  lines, and the evaluation is cleared. Every engine is stopped and its process quit — killing a
  search is the point, an engine must not keep searching a game that no longer exists — the curves and
  their walk caches go, the cards' **Evaluation** toggles switch off without reporting a press, and the
  cards read "Engine off". Nothing is re-analysed afterwards: on a fresh tab the user starts an
  engine when they want one, and Reset is the same state.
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
- **Load shows the end of the main line.** The Load button reads the pasted text into a new tree. On
  success the board shows the last move of the main line and the move list shows the whole game; on
  failure the board is unchanged and the status line names the illegal move.
- **The engine bridge reads on a background thread.** The info lines that carry the score must arrive
  while the GUI thread sends `stop`. Output is queued by a reader thread, and stdin and the process sit
  behind their own locks, so every bridge call takes `&self`. `chess_engine_read_line` returns one line;
  `chess_engine_read_all_until` remains for the Play tab's `bestmove` reads.

## Known limitations

- **Only the first game of a PGN is read**, and a PGN with an illegal move is rejected as a whole.
- A position can only be reached by pasting a FEN or by playing moves from the start — there is no
  import from the Play tab's game and no move input, so a misclick or a bad paste can only be
  corrected by loading another FEN. The move menu can cut the game at a move, but it cannot take a
  single wrong move back out of the middle.
- Unlimited live analysis uses one CPU core until the position changes or the engine is stopped. A
  per-engine depth, node, or move-time limit bounds each live search instead.
- Depth gains slow down quickly, so the bar settles in the first few seconds and moves only a little
  after that. A new position waits for the engine to acknowledge `stop`, which is near-instant under
  `go infinite`.
- The Windows and Linux seeded engines in `config.json` are not verified for this tab.
- A walk holds its engine for the whole game, so the bar and arrow of the position on the board wait
  for it to finish. Engine-specific support for UCI depth, nodes, or move-time limits is not probed; an
  engine that does not support a selected limit may ignore it. A walk cannot be resumed after it is stopped.
