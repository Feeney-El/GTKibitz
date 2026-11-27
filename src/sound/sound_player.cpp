#include "sound_player.h"

#include <glib.h>
#include <glibmm/spawn.h>

#if defined(_WIN32)
#include <windows.h>
#include <mmsystem.h>
#endif

namespace {

constexpr const char* kMoveSound = "static/sound/chess.com/move-self.mp3";
constexpr const char* kCaptureSound = "static/sound/chess.com/capture.mp3";
constexpr const char* kCheckSound = "static/sound/chess.com/move-check.mp3";
constexpr const char* kMateSound = "static/sound/chess.com/game-end.mp3";

#if defined(_WIN32)
// MCI aliases stay open for the life of the process, so only the first move pays for opening.
constexpr wchar_t kMoveAlias[] = L"gtkboard_move";
constexpr wchar_t kCaptureAlias[] = L"gtkboard_capture";
constexpr wchar_t kCheckAlias[] = L"gtkboard_check";
constexpr wchar_t kMateAlias[] = L"gtkboard_mate";

std::wstring widen(const char* utf8) {
    gunichar2* buffer = g_utf8_to_utf16(utf8, -1, nullptr, nullptr, nullptr);
    if (!buffer) return {};
    std::wstring text(reinterpret_cast<const wchar_t*>(buffer));
    g_free(buffer);
    return text;
}

// Windows' own MCI MP3 decoder, so the app needs no bundled player and no audio library.
bool open_clip(const wchar_t* alias, const char* utf8_path) {
    gchar* absolute = g_canonicalize_filename(utf8_path, nullptr);
    const std::wstring path = widen(absolute);
    g_free(absolute);
    if (path.empty()) return false;

    const std::wstring command = L"open \"" + path + L"\" type mpegvideo alias " + alias;
    return mciSendStringW(command.c_str(), nullptr, 0, nullptr) == 0;
}

void play_clip(const wchar_t* alias) {
    // A second move while the clip is still playing restarts it instead of queueing: the sound is
    // feedback for the latest move, not a soundtrack.
    std::wstring command = L"stop ";
    command += alias;
    mciSendStringW(command.c_str(), nullptr, 0, nullptr);

    command = L"seek ";
    command += alias;
    command += L" to start";
    mciSendStringW(command.c_str(), nullptr, 0, nullptr);

    command = L"play ";
    command += alias;
    mciSendStringW(command.c_str(), nullptr, 0, nullptr);
}
#endif

// The platform seam for the non-Windows path: the command that plays `file`, or empty where there
// is no player yet. macOS has afplay on every machine and it decodes the shipped mp3 clips.
std::string player_command(const std::string& file) {
#if defined(__APPLE__)
    gchar* quoted = g_shell_quote(file.c_str());
    const std::string command = "/usr/bin/afplay " + std::string(quoted);
    g_free(quoted);
    return command;
#elif defined(_WIN32)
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

void SoundPlayer::play_move(bool capture, bool check, bool mate) {
    // Precedence rather than layering: move-check and game-end are each a click plus their own tone,
    // so stacking one on the move or capture clip would only put two clicks in the same instant.
    play(mate ? kMateSound : check ? kCheckSound : capture ? kCaptureSound : kMoveSound);
}

void SoundPlayer::play(const std::string& file) const {
#if defined(_WIN32)
    // Windows plays the shipped mp3s through MCI. Both clips are opened on the first call; if the
    // machine has no MPEG decoder the flag stays false and the board simply stays silent.
    static const bool move_ready = open_clip(kMoveAlias, kMoveSound);
    static const bool capture_ready = open_clip(kCaptureAlias, kCaptureSound);
    static const bool check_ready = open_clip(kCheckAlias, kCheckSound);
    static const bool mate_ready = open_clip(kMateAlias, kMateSound);

    if (file == kMoveSound) {
        if (move_ready) play_clip(kMoveAlias);
    } else if (file == kCaptureSound) {
        if (capture_ready) play_clip(kCaptureAlias);
    } else if (file == kCheckSound) {
        if (check_ready) play_clip(kCheckAlias);
    } else if (file == kMateSound) {
        if (mate_ready) play_clip(kMateAlias);
    }
#else
    const std::string command = player_command(file);
    if (command.empty()) return;
    try {
        // GLib double-forks, so the player is not a child of this process and nothing waits on it.
        Glib::spawn_command_line_async(command);
    } catch (const Glib::Error&) {
        // A missing or broken player is not the board's problem.
    }
#endif
}
