# GTK Board

A fast, lightweight chess analysis tool built with **GTK 4** and **Rust**.

<img src="docs/images/Gukesh_Javo.png" alt="The Analyze tab: board with evaluation bar and best-move arrow, PGN and move list, engine cards, and the evaluation plot">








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


## Notes

- macOS and Linux are the primary development targets; Windows is supported through the packaged
  MSYS2 build, with sounds played by MCI.
- No license has been chosen yet; until one is added, the code is not licensed for reuse.


## Acknowledgments

This also serves as a personal project for learning C++ and Rust. Special thanks to the following open-source projects:
* **[shakmaty](https://github.com/niklasf/shakmaty)** — Rust chess library powering rules, move generation, and board state validation over FFI.
* **[lila](https://github.com/lichess-org/lila)** — Move annotation symbols (`?!`, `?`, `??`, etc.) used in game analysis.