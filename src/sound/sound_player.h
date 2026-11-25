#pragma once

#include <string>

// The board's move sounds: chess.com's move-self.mp3 and capture.mp3 under static/sound/chess.com.
// Playing is fire-and-forget through the platform's own player, because the GTK build this app runs
// on has no media backend and the app carries no audio dependency. A machine without a player stays
// silent: the board never waits for, or fails on, a sound.
class SoundPlayer {
public:
    static SoundPlayer& instance();

    // One move: a capture sounds different from a quiet move.
    void play_move(bool capture);

private:
    SoundPlayer() = default;
    void play(const std::string& file) const;
};
