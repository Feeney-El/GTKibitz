---
id: chessboard-widget
type: module-design
status: draft
title: Chessboard widget — position rendering, click-to-move, move animation
references: [sound-player]
---

## Responsibility

`ChessboardWidget` (`src/home_win/chessboardWidget.{h,cpp}`) is the single place a chess position
becomes pixels: it renders a board and its pieces from a FEN, takes click-to-move input, shows the
selection / legal-destination / last-move overlays, animates each move, and shows how much material
each side has captured. Both the Play and the Analyze tab embed it, and every move — a human click or
an engine reply — reaches the board through `play_move(uci_move)`, so behaviour added there applies to
both paths at once.

## Boundary

- **Rules are not this module's.** Legality, move generation, FEN handling and the resulting position
  come from the Rust logic library over C FFI (`chess_logic_rs.h`: `play_move_and_get_fen`,
  `get_board_array`, `generate_valid_move`). The widget never re-derives whether a move is legal.
- **Engine lifecycle is not this module's.** Launching the engine, UCI options, search limits and the
  move it returns belong to `ChessboardTab` (`cb.cpp`), which then calls `play_move()`.
- The widget emits `signal_move_played` for moves the *user* made; it does not know whose turn it is
  beyond what the FEN says.
- **Validation of a loaded FEN is the widget's**, not the caller's: `set_fen()` decides whether a
  position is loadable, and callers only branch on its result. Callers own the user-facing message
  and the decision to offer input in the first place.
- **Which pieces are drawn is configuration, not code.** The board's twelve piece images come from
  `static/piece/<set>/`, where `<set>` is `AppConfig::piece_set()` — the choice made in Setup >
  Appearance. Each file may be `.svg` or `.png`; a set that does not supply all twelve falls back to
  `fresca` (with a warning on stderr) rather than drawing an empty board. The captured-piece rows
  keep the `companion` set, which is small, icon-sized and deliberately shadowed.

## Decisions

- **State updates immediately, only rendering interpolates.** `play_move()` writes the post-move FEN
  into the board state at once; the animation is purely a draw-position effect. Anything reading the
  position (highlight, next move, engine input) therefore always sees the final state, even mid-slide.
- **GPU scene-graph rendering with device-pixel texture caches.** `ChessboardWidget` subclasses
  `Gtk::Widget` directly and overrides `snapshot_vfunc()` rather than redrawing a full-widget
  `Gtk::DrawingArea` Cairo surface on every frame. The board photograph (`static/board/wood4.png`),
  all twelve piece SVGs (loaded once at 256×256 and downscaled to exact integer device-pixel square
  size), the sixteen coordinate labels, legal-move markers, top/bottom strips, suggestion arrows,
  move annotation badge, and evaluation score label are cached as `Gdk::Texture`s and rebuilt only
  when geometry, DPI, flip state, piece set, or that specific layer's content changes. Square
  highlights and the evaluation bar are emitted directly as `Gtk::Snapshot` colour nodes. During
  pointer drags and piece glides, each frame performs zero Cairo rasterization and zero texture
  uploads — emitting only GPU textured/coloured quads (and hitting 1:1 unscaled blits if GTK falls
  back to `GskCairoRenderer`).
- **A move clicks as it is played.** `play_move()` sounds it through `sound-player` right after the
  position is applied, before the glide starts, so the click lands with the piece. A capture is
  detected by counting the pieces in the placement field of the two FENs — fewer after the move —
  because the destination square alone would miss en passant, whose captured pawn never stands there.
  A check or mate is asked of the logic library: `check_state_from_fen()` on the post-move FEN returns
  0 (nothing), 1 (check) or 2 (mate), which is exact because that FEN has the opponent to move — the
  state it reports is what the move just did. A stalemate is 0: no cue.
  Both tabs embed this widget and every move reaches this one call, so the Play tab's engine reply and
  a move played on the Analyze board click without any wiring of their own; Analyze's *stepping* is
  the exception (a `set_fen` glide with no move known) and sounds from the tab instead.
- **One move, one clock, 200 ms.** `add_tick_callback()` drives progress from the compositor's
  `Gdk::FrameClock` (`get_frame_time()`) with smoothstep easing, staying locked to display vsync on
  both 60 Hz and high-refresh-rate screens. Because progress is shared, a move that relocates two
  pieces still takes 200 ms — the tempo never depends on how many pieces moved.
- **A position can also glide in from an arbitrary previous position.** `set_fen(fen, keep_evaluation,
  animate)` is used by Analyze when the move list or the plot selects another ply. No move is known
  there (the user may jump many plies), so the widget plans the transition with chessground's
  `computePlan` (`src/anim.ts`): a piece that appeared takes the nearest vanished piece of the same
  code as its origin, and the vanished pieces left unpaired fade out where they stood. This animates
  several pieces at once for a jump, handles a capture by sliding the capturer onto the square while
  the captured piece fades under it, and reproduces lichess's promotion behaviour — the pawn fades on
  its origin square and the new piece appears on the last rank. `play_move()` still animates the known
  move explicitly, so a promotion played on the board shows the pawn arriving first.
- **Every piece a move relocates animates.** Castling is the only such move, and its UCI string names
  just the king, so the rook's squares are derived rather than parsed: `castling.h`'s
  `castling_rook_squares()` recognises a king travelling exactly two files and returns the rook's
  h→f (king-side) or a→d (queen-side) squares on the king's rank. This is exact because the logic
  library uses shakmaty with `CastlingMode::Standard`, so castling is always `e1g1`/`e1c1`/`e8g8`/`e8c8`.
  The rook animates only when the pre-move square really holds a rook.
  - *Rejected for `play_move`:* deriving the animated pieces by diffing the pre- and post-move board
    states. Promotion would then fade the pawn instead of sliding it, and the known move is at hand
    anyway. The position-to-position path above does use a diff, but only because it has no move to
    use; its promotion fade is the same thing lichess shows when jumping plies.
  - King and rook slide in parallel and their paths cross near the f/d file, which is unavoidable; the
    king is drawn last so it passes on top. The diff planner applies the same ordering.
  A move made by dragging is the exception: the piece is already under the pointer, so it is placed at once
  (`play_move(uci, false)`).
- **A piece is never drawn twice mid-animation.** The static pass skips every animated destination
  square and the overlay pass draws those pieces at their interpolated positions; at progress 1.0 the
  overlay is dropped and the final state renders cleanly (so a promoted piece appears without flicker).
  Vanished pieces that are fading are drawn before the current pieces, so a capturing piece covers them
  as it arrives.
- **The last-move highlight covers the whole move.** The moving piece's from/to squares, plus the
  rook's two squares when the move was a castle. Castling is re-detected here with the same helper,
  passing the piece now on the destination square: a finished castle leaves the king there, and no
  other move can (promotion never yields a king), so no extra per-move state is needed.
- **A caller can highlight a move without adding it to the history.** `set_last_move(uci)` lights the
  same squares as `play_move()` would, but leaves `m_uci_move_list` and `position_command()` alone;
  an empty string clears it. Analyze needs this because it sets every position with `set_fen()`, which
  clears the history, and then names the selected tree node's move so the board keeps the last-move
  green while stepping through a game. `play_move()`, `undo_move()` and `set_fen()` clear that
  explicit highlight so history-driven highlighting always wins.
- **Animation is cancellable and never outlives its position.** `set_fen()` and a `play_move()` that
  interrupts an in-flight animation both disconnect the timer, clear the animated and fading piece
  lists, and snap to the final state; the destructor disconnects as well.
- **`set_fen()` validates before it mutates, and reports it.** It returns `bool` and, when the FEN
  cannot be parsed into a legal position (`get_board_array` probe), returns `false` having changed
  nothing — not the FEN, the board state, the selection or the highlight. A successful load clears the
  move list too, so the last-move highlight cannot leak into an unrelated position. The validation is
  not defensive hygiene: the logic library's `generate_valid_move` does
  `.expect("Failed to parse FEN")`, and the release profile sets `panic = "abort"`, so a bad FEN
  reaching it kills the process rather than returning an error.

- **A press selects, and lifts the piece, immediately.** Pressing the left button on a piece selects
  it and shows its legal destination markers at once (without waiting for mouse release or drag
  travel), while lifting the piece under the pointer so it can be dragged seamlessly. Releasing
  without drag keeps a freshly pressed piece selected; pressing an already-selected piece and
  releasing without drag toggles selection off. With a piece selected, pressing and releasing on a
  legal destination plays the move (without lifting an enemy piece on a capture square). Dragging
  past 4 px shows a grey drop preview on hovered squares; releasing on a legal destination plays the
  move immediately (`animate = false`), releasing on the origin keeps the piece selected, and
  releasing elsewhere cancels.
- **Right-click drag draws thinking arrows.** A secondary-button drag from one square to another
  shows a live preview arrow and toggles a user thinking arrow on release (orange by default;
  Shift = red, Ctrl = green, Alt = blue). Right-clicking a single square without dragging toggles a
  ring highlight on that square. User arrows live on their own cached layer above engine suggestion
  arrows, survive engine `set_arrows()` updates and `flip_board()`, and clear on any left-click or
  position change (`play_move`, `undo_move`, `set_fen`).

## Coordinates

Small grey `a`–`h` and `1`–`8` labels mark the board's edges: a file letter in the bottom-right corner
of every square on the bottom rank, a rank number in the top-left corner of every square on the left
file. Both describe the board *as displayed*, so `flip_board()` moves them with the squares they name
and reverses their order.

- **Two greys, one quiet pair.** A dark grey on the light squares and a light one on the dark squares,
  both partly transparent: a single mid grey would wash out against one of the two wood tones. They
  are labels you find when you look for them, not pieces.
- **Drawn after the highlights, before the pieces.** A selected or last-moved square cannot wash them
  out, while a piece still sits on top of them.
- **Sized from the square.** 0.19 of a square's height, 6% in from the corner, so they scale with the
  board and never crowd the piece.

## Evaluation bar

The widget can draw a vertical evaluation bar to the right of the board, off by default. The Analyze
tab turns it on with `set_evaluation_bar_visible(true)`. When it is shown, `board_layout()` reserves a
14 px bar and an 8 px gap, and drawing and click mapping both use that layout. The 18 px strip above
and below the board is reserved with or without the bar: the bar's score label sits in it, and so do
the captured pieces (below).

- `set_evaluation(white_centipawns)` takes White's point of view. The caller converts the side to move.
- The bar fills from the bottom for White and from the top for Black. The share is a logistic curve of
  the score (the lichess winning-chances curve), so a normal score always leaves both colours showing. Only
  a forced mate, passed with `mate = true`, fills the bar completely. With no evaluation it is grey.
- The drawn value eases toward the latest score (about 160 ms), so a stream of refinements glides rather
  than jumping.
- `set_fen()` clears the evaluation, so a new position starts from grey. `set_fen(fen, true)` keeps it: the
  Analyze tab uses that when the user selects a move in the list, so the bar glides from the last score. `play_move()` keeps the last score
  and the bar's drawn position: until the next score arrives the bar shows the previous position's value,
  then glides to the new one from where it is, not from zero.
- The score label is drawn above the bar when White is ahead and below it otherwise. It reads the
  pawn score with a sign, or `M<n>` when `set_evaluation(cp, mate, n)` was given a forced mate. Its
  pill uses a white background with a black number normally, and a black background with a white
  number when Black is ahead (`cp < 0`), so the number stays legible on a dark window background.

## Captured pieces

Two read-only rows of the pieces each side has taken: one right above the board, one right below it,
right-aligned one character short of the board's own right edge. The row above belongs to the
player whose pieces are at the top, so `flip_board()` swaps both the rows and the player each one
describes. Each row is the opponent's pieces, one small icon per captured piece (the `companion` set,
14 px, highest value first), followed by the net material lead as `+7` on the side that is ahead; a
level material shows no number. On the Play tab this is the familiar lichess player-bar readout, and
the Analyze board gets it without the tab doing anything.

- **The sets are derived from a material baseline, not recorded per move.** `set_material_baseline(fen)`
  sets the position the rows count from; it starts as the standard starting position and only the
  Analyze tab changes it, whenever it loads a position or a game. Every position change (`play_move()`,
  `set_fen()` incl. a jumped-to ply) re-derives both rows from that baseline, so no move history has to
  survive a jump between plies.
- **A missing piece is a capture unless it was promoted.** For each colour, pieces on the board are
counted against the baseline; an extra queen, rook, bishop or knight of that colour consumes one
missing pawn, because that is a promotion. What is left missing is what the opponent captured.
- **Values are P 1, N 3, B 3, R 5, Q 9.** Kings are never counted. The badge is the *net* lead, so it
subtracts the other side's captures.
- **A piece each cancels.** A role both sides have captured is taken off both rows before they are
  drawn: a bishop for a bishop, a pawn for a pawn. Two rooks against one rook leave one rook, so a row
  shows only the material its side is actually ahead by instead of both sides' whole tally. A cancelled
  pair carries equal value, so it never changes the `+N` it is read against.
- **The row stops one character short of the board's right edge.** A bold badge's ink reaches past its
  advance width, so drawn flush to the edge the last digit of `+12` was cut in half.
- **A shadow under each icon keeps the white pieces legible.** The companion set's white pieces are
  white-filled; at icon size their own outline is too thin to read against the board or the window, so
  a black silhouette is drawn under each one.
- A row longer than the board is clipped at the board's left edge, so it never draws over the margin.
- The strip is reserved even with nothing to show, so the board does not change size when the first
piece is captured.

## Best-move arrow

`set_arrow(uci_move)` draws an arrow over the pieces from the origin square's centre to the destination,
and `clear_arrow()` removes it. For a promotion (a five-character UCI move) the promoted piece is drawn
at 45% opacity on the promotion square, in the colour of the side to move, under the arrow. Only the Analyze tab draws one; the Play tab's hint is not wired to it.
The arrow is in board space, so it follows a flipped board. `set_fen()` and `play_move()` do not clear it:
the caller that owns the position clears it, as the Analyze tab does when the position changes.

## Input lock

`set_input_enabled(false)` makes clicks do nothing and clears any selection. The widget has no
concept of a game ending: the Play tab turns the input off when a clock runs out. Engine moves
still play through `play_move()`, so the caller must discard them itself.

## Known limitations

- The FEN probe is deliberately permissive about what shakmaty accepts: a position whose castling
  rights name a rook that is not on its square is rejected as unreadable, while missing clock fields
  are tolerated. Callers cannot tell those cases apart — `set_fen()` reports only success or failure.
- **A captured promoted piece shows as its pawn.** The captured rows are a diff against the baseline,
  and a jump between plies carries no move history, so a queen that was promoted earlier and then
  captured leaves a missing pawn behind rather than a missing queen. Recording captures per move would
  be exact for played moves but could not follow a jump, and one rule for both paths is simpler than
  two that disagree.
- `castling_rook_squares()` assumes standard (non-960) castling rights and rook placement; switching
  the logic library to `CastlingMode::Chess960` would need the rook's origin square to come from the
  position instead of the file constants.
