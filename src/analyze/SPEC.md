---
id: analyze-tab
type: module-design
status: draft
title: Analyze tab — position workspace with FEN and PGN input
references: [chessboard-widget]
---

## Responsibility

The Analyze tab (`src/analyze/anal.{h,cpp}`) is the workspace for examining a position rather than
playing a game. It shows a board you can move pieces on, beside a pane where a position can be loaded
by pasting a **FEN**, or a game pasted as **PGN** into a text area. Everything beyond that — reading
that PGN, evaluation, variations — is not built yet.

## Boundary

- **The board is not this module's.** Rendering, click-to-move, move animation, the last-move
  highlight and FEN validation belong to `chessboard-widget`; this tab owns layout, input and the
  messages the user sees.
- **Nothing listens to the board.** `signal_move_played` stays unconnected: a click-move has no
  consumer beyond the widget's own highlight and animation. There is no engine in this tab — engine
  lifecycle belongs to the Play tab (`src/home_win/cb.cpp`) — and no move list or evaluation display.
- **The PGN box is inert by decision.** It holds pasted text and nothing reads it; its Load button is
  created insensitive. No PGN parsing exists anywhere in the app: neither the logic library nor the
  UI parses PGN, and no dependency was added for it.

## Decisions

- **Layout mirrors the Play tab**: horizontal `Gtk::Paned`, wide handle, margin 10, board as start
  child (resize yes, shrink no) and the input pane as end child (resize no, shrink no). The pane's
  minimum width is 320 — a standard start FEN is 56 characters, so it has to be readable — and the
  splitter starts at 460 so the board keeps the larger share. A deliberately empty, expanding box
  occupies the pane's remaining height: that space is reserved for the analysis panel, which is why
  the inputs are packed at the top instead of being stretched.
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
- **No Rust, no FFI, no new dependency.** With parsing deferred there is nothing to add to the logic
  library; the FEN path reuses the widget's validation instead of probing the library a second time.

## Known limitations

- **PGN does nothing yet**: pasted text is stored and displayed only.
- A position can only be reached by pasting a FEN or by playing moves from the start — there is no
  import from the Play tab's game, no move history and no undo, so a misclick or a bad paste can only
  be corrected by loading another FEN.
- The pane reserved for the evaluation panel has a minimum width but no content, so the tab looks
  unfinished on the right by design.
