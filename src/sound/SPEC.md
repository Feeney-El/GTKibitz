---
id: sound-player
type: module-design
status: draft
title: Sound player — the board's move clips
references: [chessboard-widget]
---

## Responsibility

`SoundPlayer` (`src/sound/sound_player.{h,cpp}`) is the app's only sound: it plays the four clips
under `static/sound/chess.com/` — `move-self.mp3` for a quiet move, `capture.mp3` for one that took a
piece, `move-check.mp3` for one that gave check and `game-end.mp3` for checkmate.
`SoundPlayer::instance().play_move(capture, check, mate)` is the whole interface. Its callers are the
chessboard widget, for every move played on a board, and the Analyze tab, for stepping one ply
through a game.

## Boundary

- **It knows no chess.** It is told "capture or not, check or not, mate or not" and picks a file; what
  counts as a capture, a check or a mate is decided where the move is known.
- **It owns no audio stack.** GTK here has no media backend, so playback is handed to the platform's
  own player as a detached child process. The module never decodes, mixes or waits.
- Failures stay inside it: a missing player or an undecodable file is silence, never something the
  board has to handle.

## Decisions

- **Fire-and-forget through the platform player.** `Glib::spawn_async` double-forks with stdout and
  stderr redirected to `/dev/null`, so the player is not a child this process reaps and the GUI
  thread never blocks — a move must never wait for a sound.
- **Two platform seams.** On Windows, a dedicated background worker decodes all four short MP3s
  once at startup into raw 44.1 kHz 16-bit stereo PCM via Windows Media Foundation (trimming the
  ~36 ms MP3 encoder delay) and plays them directly from RAM through a pre-opened `waveOut` device
  (`WAVE_MAPPER`), giving ~1 ms latency without blocking the UI thread and with zero third-party
  dependencies. Elsewhere `player_argv()` names the detached player: `/usr/bin/afplay <file>` on
  macOS, and on Linux the first usable installed MP3 player discovered once at startup (`pw-play`,
  `paplay` when its `libsndfile` supports MP3, `mpg123`, `ffplay`, `mpv`, or `gst-play-1.0`).
- **One clip per move, chosen by what the move did.** Mate wins over check, check over capture,
  capture over a quiet move: `move-check.mp3` and `game-end.mp3` each open with the move click, so
  they replace it rather than stacking on it. A castle and a promotion use the move clip;
  `static/sound/lichess_standard/` is unused.
- *Rejected:* `Gtk::MediaFile`. This GTK was built without a media backend, so it would play nothing.
  *Rejected:* GStreamer. A decoder plugin set is a heavy dependency for two clips, and the build
  would fail wherever it is not installed.
- *Rejected:* a mute toggle for now. It needs a toolbar button and a saved setting; the clips play on
  every move until that is asked for.

## Known limitations

- On Linux, playback requires one of the supported system players (`pw-play`, `paplay` with MP3
  support, `mpg123`, `ffplay`, `mpv`, or `gst-play-1.0`); a machine with none of them stays silent.
- A capture that gives check or mate sounds only as that check or mate; the capture cue is not
  layered under it.
- Checkmate is the only game end with a cue. A stalemate or any draw is silent, and the app has no
  resign, so `game-end.mp3` is never heard for those.
- No volume control and no overlap handling: two fast moves start two players, which simply mix.
- The clips are looked up relative to the working directory, like every other asset
  (`static/board/wood4.png`). Launched from elsewhere the board is silent rather than broken.
