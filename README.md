# GTK Board

A desktop chess app for playing and analysing games, built with **GTK 4 / gtkmm** and a **Rust**
chess-rules library over FFI, driving any **UCI engine** as an opponent or as an analyst.

<img src="docs/images/analyze-tab.png" alt="The Analyze tab: board with evaluation bar and best-move arrow, PGN and move list, engine cards, and the evaluation plot">

*The Analyze tab: board and evaluation bar, a loaded PGN with its moves, one card per engine, and the
whole-game evaluation plot.*

## What it does

Three tabs, one window:

- **Play** — a game against a human or an engine.
- **Analyze** — a position workspace with FEN/PGN input, a move tree and engine analysis.
- **Setup** — import and manage the engines the other two tabs use.

### Play

- Human vs human, human vs engine, or engine vs engine — each side picks its own engine, strength,
  depth, threads and hash from its setup card.
- Full game state from a Rust rules library: legal moves, checks, checkmate, stalemate, castling,
  en passant, promotion with a piece chooser.
- Optional per-side clocks (1|0, 3|2, 10|5, 30|0 or custom) with increments and a timeout loss.
- Move history with SAN and a board flip button.
- Captured material above and below the board, lichess style: one icon per captured piece, an eye for
  an eye cancels out, and the net material lead (`+3`) on the side that is ahead.
- Move, capture, check and mate sounds.

<img src="docs/images/play-board.png" width="420" alt="The Play board, with the captured material shown above and below it">

*The Play board. Captured material sits right above and below it — here White is a piece up, `+2`.*

### Analyze

- Paste a **FEN** to set the board, or a **PGN** to load a whole game (headers, comments, annotations
  and variations included). Moves played on the board extend the same tree.
- A move tree rendered as a clickable move list: alternatives are indented under the move they
  replace; the arrow keys step through the game.
- Any number of engines can analyse at once, each as a card with its own **Start/Stop**, arrow
  colour, and per-engine search limits for live analysis and for the whole-game evaluation walk.
- Evaluation bar beside the board with a score label, and a best-move arrow per running engine in
  that engine's colour (a promotion also shows the piece it promotes to).
- **Whole-game evaluation plot**: an engine's Evaluation toggle scores the loaded game ply by ply and
  draws its curve on a shared chart, so several engines can be compared at a glance. Clicking a ply —
  or arrow-keying through the list — moves the board to it.

![The evaluation plot, one curve per engine](docs/images/eval-plot.png)

- Right-click a move to copy the game up to it, copy its FEN, or cut the game off there.

### Setup

- Import an engine by path (typed or with a file dialog). The app runs a UCI handshake first and
  refuses a binary that does not answer; the name defaults to the engine's own `id name`.

## Requirements

- A C++17 compiler, CMake ≥ 3.15 and pkg-config
- GTK 4 with gtkmm 4 development files
- A Rust toolchain (`cargo`) — the rules library and the UCI engine bridge are built by CMake
- At least one UCI engine for the engine features (Stockfish, Lc0, Patricia, …)

macOS:

```bash
brew install cmake pkg-config gtkmm4 rustup
```

Debian/Ubuntu:

```bash
sudo apt install build-essential cmake pkg-config libgtkmm-4.0-dev cargo
```

## Build and run

```bash
cmake -S . -B build
cmake --build build -j
cd build && ./GtkmmApp
```

The app resolves `static/` and `config.json` relative to the working directory (the build copies
`static/` into `build/`), so **run it from `build/`** — or from the install folder on Windows.

The Windows installer is built from the same tree; see [`packaging/windows/README.md`](packaging/windows/README.md).

## Configuring engines

Engines live in `config.json` beside the project (the path is compiled in as `GTK_BOARD_CONFIG_PATH`,
and the file is git-ignored because it holds machine-specific paths). The Setup tab writes it; it can
also be edited by hand:

```json
{
  "version": 1,
  "engines": [
    {
      "name": "Stockfish",
      "path": "/usr/local/bin/stockfish",
      "options": {},
      "go": "go depth {depth}",
      "color": "#1A73E8",
      "analyze_live": { "mode": "unlimited", "value": 0 },
      "analyze_evaluation": { "mode": "depth", "value": 17 }
    }
  ]
}
```

- `options` are sent as `setoption` only when the engine declares them in its `uci` reply, so one
  file can hold engines with different option sets (e.g. Lc0's `WeightsFile`).
- `go` is the search command a Play side sends; `{depth}` is replaced with that side's Depth value.
- `color` is the engine's arrow colour in Analyze; `analyze_live` and `analyze_evaluation` are its
  saved search limits (`unlimited`, `depth`, `nodes`, `time`).

## How it is put together

| Path | What lives there |
| --- | --- |
| `src/home_win/` | Play tab, the chessboard widget (board, animation, eval bar, captured pieces), clocks, player cards, move table, evaluation plot |
| `src/analyze/` | Analyze tab, move tree, PGN reader, move list view |
| `src/setup/` | Setup tab and engine import |
| `src/config/` | `config.json` model and engine registration |
| `src/sound/` | move sounds, played through the platform's own player |
| `src/logic/` | Rust crates: the rules library (`shakmaty`) and the UCI engine bridge, linked over a small C FFI (`chess_logic_rs.h`) |
| `static/` | board, piece sets (`fresca` and `companion`), icons, sounds |
| `docs/images/` | the screenshots above |
| `packaging/` | Windows installer scripts |

Rules are never re-implemented in the UI: the Rust library answers "what is legal here", "what FEN
does this move produce", "what is the SAN", "is this check or mate". Engines are child processes
driven over UCI on worker threads, one per side or per analysis card, so the UI never blocks on a
search.

Each module carries its own design notes in `SPEC.md` files (`src/home_win/SPEC.md`,
`src/analyze/SPEC.md`, …) recording the decisions, boundaries and known limitations.

## Notes

- macOS and Linux are the primary development targets; Windows is supported through the packaged
  MSYS2 build, with sounds played by MCI.
- No license has been chosen yet; until one is added, the code is not licensed for reuse.
