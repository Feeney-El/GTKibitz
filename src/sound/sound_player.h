#pragma once

#include <string>

// The board's move sounds: chess.com's move-self, capture, move-check and game-end mp3s under
// static/sound/chess.com. Playing is fire-and-forget through the platform's own player, because the
// GTK build this app runs on has no media backend and the app carries no audio dependency. A machine
// without a player stays silent: the board never waits for, or fails on, a sound.
class SoundPlayer {
public:
    static SoundPlayer& instance();

    // Starts pre-decoding the clips on a background thread so the very first move has zero delay.
    void warmup();

    // One move: a checkmate outranks a check, which outranks a capture, which outranks a quiet move.
    // Only one clip plays per move — move-check and game-end already open with the move click, so
    // layering them on the move or capture clip would just put two clicks in the same instant.
    void play_move(bool capture, bool check = false, bool mate = false);

private:
    SoundPlayer() = default;
    void play(const std::string& file) const;
};
