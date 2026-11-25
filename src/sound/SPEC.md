---
id: sound-player
type: module-design
status: draft
title: Sound player — the board's move clips
references: [chessboard-widget]
---

## Responsibility

`SoundPlayer` (`src/sound/sound_player.{h,cpp}`) is the app's only sound: it plays the two clips under
`static/sound/chess.com/` — `move-self.mp3` for a quiet move and `capture.mp3` for one that took a
piece. `SoundPlayer::instance().play_move(capture)` is the whole interface. Its callers are the
chessboard widget, for every move played on a board, and the Analyze tab, for stepping one ply
through a game.

## Boundary

- **It knows no chess.** It is told "capture or not" and picks a file; what counts as a capture is
  decided where the move is known.
- **It owns no audio stack.** GTK here has no media backend, so playback is handed to the platform's
  own player as a detached child process. The module never decodes, mixes or waits.
- Failures stay inside it: a missing player or an undecodable file is silence, never something the
  board has to handle.

## Decisions

- **Fire-and-forget through the platform player.** `Glib::spawn_command_line_async` double-forks, so
  the player is not a child this process reaps and the GUI thread never blocks — a move must never
  wait for a sound. The file path is quoted with `g_shell_quote`.
- **One platform seam, `player_command()`.** macOS is implemented: `/usr/bin/afplay <file>`, which
  every Mac has and which decodes these mp3s. Windows and Linux return an empty command and stay
  silent until their own player is written into that switch — one branch each, not a guess at their
  command lines.
- **One clip per move, chosen by capture.** A check, a castle, a promotion and the end of a game all
  use the move clip: the two files are all the app ships, and `static/sound/lichess_standard/`
  is unused.
- *Rejected:* `Gtk::MediaFile`. This GTK was built without a media backend, so it would play nothing.
  *Rejected:* GStreamer. A decoder plugin set is a heavy dependency for two clips, and the build
  would fail wherever it is not installed.
- *Rejected:* a mute toggle for now. It needs a toolbar button and a saved setting; the clips play on
  every move until that is asked for.

## Known limitations

- Windows and Linux are silent: their player is not written yet.
- No volume control and no overlap handling: two fast moves start two players, which simply mix.
- The clips are looked up relative to the working directory, like every other asset
  (`static/board/wood4.png`). Launched from elsewhere the board is silent rather than broken.
