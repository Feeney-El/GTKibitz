#include "sound_player.h"

#include <glib.h>
#include <glibmm/spawn.h>

namespace {

constexpr const char* kMoveSound = "static/sound/chess.com/move-self.mp3";
constexpr const char* kCaptureSound = "static/sound/chess.com/capture.mp3";

// The platform seam: the command that plays `file` here, or empty where there is no player yet.
// macOS has afplay on every machine and it decodes the shipped mp3 clips.
std::string player_command(const std::string& file) {
#if defined(__APPLE__)
    gchar* quoted = g_shell_quote(file.c_str());
    const std::string command = "/usr/bin/afplay " + std::string(quoted);
    g_free(quoted);
    return command;
#elif defined(_WIN32)
    // Windows: its player goes here (PlaySound, or a bundled one). Silent until then.
    (void)file;
    return {};
#else
    // Linux: its player goes here (mpg123, ffplay, paplay). Silent until then.
    (void)file;
    return {};
#endif
}

} // namespace

SoundPlayer& SoundPlayer::instance() {
    static SoundPlayer player;
    return player;
}

void SoundPlayer::play_move(bool capture) {
    play(capture ? kCaptureSound : kMoveSound);
}

void SoundPlayer::play(const std::string& file) const {
    const std::string command = player_command(file);
    if (command.empty()) return;
    try {
        // GLib double-forks, so the player is not a child of this process and nothing waits on it.
        Glib::spawn_command_line_async(command);
    } catch (const Glib::Error&) {
        // A missing or broken player is not the board's problem.
    }
}
