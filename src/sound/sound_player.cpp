#include "sound_player.h"

#include <vector>

#include <glib.h>
#include <glibmm/spawn.h>

#if defined(_WIN32)
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>

#include <windows.h>
#include <mmsystem.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#elif !defined(__APPLE__)
#include <sys/wait.h>
#endif

namespace {

constexpr const char* kMoveSound = "static/sound/chess.com/move-self.mp3";
constexpr const char* kCaptureSound = "static/sound/chess.com/capture.mp3";
constexpr const char* kCheckSound = "static/sound/chess.com/move-check.mp3";
constexpr const char* kMateSound = "static/sound/chess.com/game-end.mp3";

#if defined(_WIN32)
constexpr DWORD kSampleRate = 44100;
constexpr WORD kChannels = 2;
constexpr WORD kBitsPerSample = 16;
// Keep a tiny 2 ms pre-roll when trimming MP3 encoder delay so the attack transient is never cut.
constexpr size_t kPreRollFrames = kSampleRate / 500;
constexpr int16_t kSilenceThreshold = 64;

enum class SoundClip : int { None = -1, Move = 0, Capture = 1, Check = 2, Mate = 3 };

constexpr std::array<const char*, 4> kClipFiles = {
    kMoveSound,
    kCaptureSound,
    kCheckSound,
    kMateSound,
};

std::wstring widen(const char* utf8) {
    if (!utf8) return {};
    gunichar2* buffer = g_utf8_to_utf16(utf8, -1, nullptr, nullptr, nullptr);
    if (!buffer) return {};
    std::wstring text(reinterpret_cast<const wchar_t*>(buffer));
    g_free(buffer);
    return text;
}

// Decodes an MP3 clip once into raw 44.1 kHz 16-bit stereo PCM via Windows Media Foundation
// (built into Windows 7+), trimming the ~36 ms LAME encoder leading silence so the click starts
// immediately when triggered.
bool decode_clip_to_pcm(const char* utf8_path, std::vector<int16_t>& out_pcm) {
    gchar* absolute = g_canonicalize_filename(utf8_path, nullptr);
    const std::wstring path = widen(absolute);
    g_free(absolute);
    if (path.empty()) return false;

    IMFSourceReader* reader = nullptr;
    HRESULT hr = MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader);
    if (FAILED(hr) || !reader) return false;

    IMFMediaType* partial = nullptr;
    hr = MFCreateMediaType(&partial);
    if (SUCCEEDED(hr) && partial) {
        partial->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        partial->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        partial->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, kChannels);
        partial->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kSampleRate);
        partial->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, kBitsPerSample);
        hr = reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, partial);
        partial->Release();
    }
    if (FAILED(hr)) {
        reader->Release();
        return false;
    }

    std::vector<int16_t> raw;
    for (;;) {
        DWORD flags = 0;
        IMFSample* sample = nullptr;
        hr = reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, &sample);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
            if (sample) sample->Release();
            break;
        }
        if (sample) {
            IMFMediaBuffer* buf = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
                BYTE* data = nullptr;
                DWORD len = 0;
                if (SUCCEEDED(buf->Lock(&data, nullptr, &len)) && data && len > 0) {
                    const size_t n = len / sizeof(int16_t);
                    const size_t old = raw.size();
                    raw.resize(old + n);
                    std::memcpy(raw.data() + old, data, n * sizeof(int16_t));
                    buf->Unlock();
                }
                buf->Release();
            }
            sample->Release();
        }
    }
    reader->Release();
    if (raw.empty()) return false;

    const size_t total_frames = raw.size() / kChannels;
    size_t first_audible_frame = 0;
    for (size_t f = 0; f < total_frames; ++f) {
        const int16_t left = raw[f * kChannels];
        const int16_t right = raw[f * kChannels + 1];
        if (std::abs(left) > kSilenceThreshold || std::abs(right) > kSilenceThreshold) {
            first_audible_frame = f;
            break;
        }
    }
    const size_t start_frame = first_audible_frame > kPreRollFrames
                                   ? (first_audible_frame - kPreRollFrames)
                                   : 0;
    out_pcm.assign(raw.begin() + static_cast<std::ptrdiff_t>(start_frame * kChannels), raw.end());
    return !out_pcm.empty();
}

// Persistent low-latency Windows audio worker. Decodes all four short clips into RAM once at
// startup via Media Foundation, keeps a WAVE_MAPPER output device open with pre-prepared WAVEHDRs,
// and submits buffers directly via waveOutWrite (~0.5-2 ms latency vs ~400 ms for MCI mpegvideo).
class Win32AudioWorker {
public:
    static Win32AudioWorker& instance() {
        static Win32AudioWorker worker;
        return worker;
    }

    void trigger(SoundClip clip) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_pending = clip;
        }
        m_cv.notify_one();
    }

private:
    Win32AudioWorker() : m_thread(&Win32AudioWorker::run, this) {}

    ~Win32AudioWorker() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stop = true;
        }
        m_cv.notify_one();
        if (m_thread.joinable()) m_thread.join();
    }

    bool open_wave_device() {
        close_wave_device();
        WAVEFORMATEX wfx{};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = kChannels;
        wfx.nSamplesPerSec = kSampleRate;
        wfx.wBitsPerSample = kBitsPerSample;
        wfx.nBlockAlign = kChannels * (kBitsPerSample / 8);
        wfx.nAvgBytesPerSec = kSampleRate * wfx.nBlockAlign;

        if (waveOutOpen(&m_hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            m_hwo = nullptr;
            return false;
        }

        for (size_t i = 0; i < m_pcms.size(); ++i) {
            m_headers[i] = WAVEHDR{};
            if (m_pcms[i].empty()) continue;
            m_headers[i].lpData = reinterpret_cast<LPSTR>(m_pcms[i].data());
            m_headers[i].dwBufferLength = static_cast<DWORD>(m_pcms[i].size() * sizeof(int16_t));
            if (waveOutPrepareHeader(m_hwo, &m_headers[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
                m_prepared[i] = true;
            }
        }
        m_active_hdr = nullptr;
        return true;
    }

    void close_wave_device() {
        if (!m_hwo) return;
        waveOutReset(m_hwo);
        for (size_t i = 0; i < m_headers.size(); ++i) {
            if (m_prepared[i]) {
                waveOutUnprepareHeader(m_hwo, &m_headers[i], sizeof(WAVEHDR));
                m_prepared[i] = false;
            }
        }
        waveOutClose(m_hwo);
        m_hwo = nullptr;
        m_active_hdr = nullptr;
    }

    void play_index(size_t idx) {
        if (idx >= m_pcms.size() || m_pcms[idx].empty()) return;
        if (!m_hwo && !open_wave_device()) return;
        if (!m_prepared[idx]) return;

        // Only interrupt the device when a previous clip is still playing; for normal moves
        // (>0.2 s apart) skipping waveOutReset keeps playback latency under 1 ms.
        if (m_active_hdr != nullptr && (m_active_hdr->dwFlags & WHDR_DONE) == 0) {
            waveOutReset(m_hwo);
        }

        WAVEHDR& hdr = m_headers[idx];
        MMRESULT res = waveOutWrite(m_hwo, &hdr, sizeof(WAVEHDR));
        if (res != MMSYSERR_NOERROR) {
            // Audio endpoint may have changed (e.g. headphones plugged/unplugged); reopen once.
            if (open_wave_device() && m_prepared[idx]) {
                res = waveOutWrite(m_hwo, &m_headers[idx], sizeof(WAVEHDR));
            }
        }
        m_active_hdr = (res == MMSYSERR_NOERROR) ? &m_headers[idx] : nullptr;
    }

    void run() {
        const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool mf_ok = SUCCEEDED(MFStartup(MF_VERSION));
        if (mf_ok) {
            for (size_t i = 0; i < kClipFiles.size(); ++i) {
                decode_clip_to_pcm(kClipFiles[i], m_pcms[i]);
            }
            MFShutdown();
        }
        if (SUCCEEDED(co_hr)) CoUninitialize();

        open_wave_device();

        for (;;) {
            SoundClip clip = SoundClip::None;
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_cv.wait(lock, [this]() { return m_stop || m_pending != SoundClip::None; });
                if (m_stop) break;
                clip = m_pending;
                m_pending = SoundClip::None;
            }

            if (clip != SoundClip::None) {
                play_index(static_cast<size_t>(clip));
            }
        }
    }

    std::array<std::vector<int16_t>, 4> m_pcms;
    std::array<WAVEHDR, 4> m_headers{};
    std::array<bool, 4> m_prepared{};
    HWAVEOUT m_hwo = nullptr;
    WAVEHDR* m_active_hdr = nullptr;

    std::mutex m_mutex;
    std::condition_variable m_cv;
    SoundClip m_pending = SoundClip::None;
    bool m_stop = false;
    std::thread m_thread;
};
#endif

#if !defined(_WIN32) && !defined(__APPLE__)
std::string find_program(const char* name) {
    gchar* path = g_find_program_in_path(name);
    if (!path) return {};
    std::string result(path);
    g_free(path);
    return result;
}

bool paplay_supports_mp3(const std::string& paplay_path) {
    try {
        std::string stdout_str;
        int wait_status = 0;
        Glib::spawn_sync("",
                         std::vector<std::string>{paplay_path, "--list-file-formats"},
                         Glib::SpawnFlags::STDERR_TO_DEV_NULL,
                         {},
                         &stdout_str,
                         nullptr,
                         &wait_status);
        return WIFEXITED(wait_status) && WEXITSTATUS(wait_status) == 0 &&
               (stdout_str.find("MPEG") != std::string::npos ||
                stdout_str.find("m1a") != std::string::npos);
    } catch (const Glib::Error&) {
        return false;
    }
}

bool has_pipewire_socket() {
    const char* remote = g_getenv("PIPEWIRE_REMOTE");
    if (remote && *remote != '\0') return true;
    const char* runtime_dir = g_get_user_runtime_dir();
    if (!runtime_dir) return false;
    const std::string sock = std::string(runtime_dir) + "/pipewire-0";
    return g_file_test(sock.c_str(), G_FILE_TEST_EXISTS);
}

bool has_pulse_socket() {
    const char* server = g_getenv("PULSE_SERVER");
    if (server && *server != '\0') return true;
    const char* runtime_dir = g_get_user_runtime_dir();
    if (!runtime_dir) return false;
    const std::string sock = std::string(runtime_dir) + "/pulse/native";
    return g_file_test(sock.c_str(), G_FILE_TEST_EXISTS);
}

// Resolves once to the argv prefix of the first usable Linux MP3 player, or empty if none exists.
const std::vector<std::string>& linux_player_prefix() {
    static const std::vector<std::string> prefix = []() -> std::vector<std::string> {
        const std::string paplay = find_program("paplay");
        const bool paplay_checked_no_mp3 = !paplay.empty() && !paplay_supports_mp3(paplay);
        const bool libsndfile_has_mp3 = !paplay.empty() && !paplay_checked_no_mp3;

        // Prefer PipeWire's native pw-play when PipeWire is running and libsndfile supports MP3.
        if (!paplay_checked_no_mp3 && has_pipewire_socket()) {
            if (const std::string pw_play = find_program("pw-play"); !pw_play.empty()) {
                return {pw_play};
            }
        }

        // PulseAudio (and pipewire-pulse) player when libsndfile >= 1.1 supports MP3.
        if (libsndfile_has_mp3 && has_pulse_socket()) {
            return {paplay};
        }

        // Standalone decoders that do not rely on libsndfile MP3 support.
        if (const std::string mpg123 = find_program("mpg123"); !mpg123.empty()) {
            return {mpg123, "-q"};
        }
        if (const std::string ffplay = find_program("ffplay"); !ffplay.empty()) {
            return {ffplay, "-nodisp", "-autoexit", "-loglevel", "quiet"};
        }
        if (const std::string mpv = find_program("mpv"); !mpv.empty()) {
            return {mpv, "--no-video", "--really-quiet"};
        }
        if (const std::string gst_play = find_program("gst-play-1.0"); !gst_play.empty()) {
            return {gst_play, "--quiet"};
        }

        // Fallback if audio sockets live in a non-standard location.
        if (libsndfile_has_mp3) {
            return {paplay};
        }
        if (!paplay_checked_no_mp3) {
            if (const std::string pw_play = find_program("pw-play"); !pw_play.empty()) {
                return {pw_play};
            }
        }
        return {};
    }();
    return prefix;
}
#endif

// The platform seam for the non-Windows path: the argv that plays `file`, or empty where no
// player is available.
std::vector<std::string> player_argv(const std::string& file) {
#if defined(__APPLE__)
    return {"/usr/bin/afplay", file};
#elif defined(_WIN32)
    (void)file;
    return {};
#else
    const auto& prefix = linux_player_prefix();
    if (prefix.empty()) return {};
    std::vector<std::string> argv = prefix;
    argv.push_back(file);
    return argv;
#endif
}

} // namespace

SoundPlayer& SoundPlayer::instance() {
    static SoundPlayer player;
    return player;
}

void SoundPlayer::warmup() {
#if defined(_WIN32)
    (void)Win32AudioWorker::instance();
#elif !defined(__APPLE__)
    (void)linux_player_prefix();
#endif
}

void SoundPlayer::play_move(bool capture, bool check, bool mate) {
    // Precedence rather than layering: move-check and game-end are each a click plus their own tone,
    // so stacking one on the move or capture clip would only put two clicks in the same instant.
    play(mate ? kMateSound : check ? kCheckSound : capture ? kCaptureSound : kMoveSound);
}

void SoundPlayer::play(const std::string& file) const {
#if defined(_WIN32)
    SoundClip clip = SoundClip::None;
    if (file == kMoveSound) clip = SoundClip::Move;
    else if (file == kCaptureSound) clip = SoundClip::Capture;
    else if (file == kCheckSound) clip = SoundClip::Check;
    else if (file == kMateSound) clip = SoundClip::Mate;
    if (clip != SoundClip::None) Win32AudioWorker::instance().trigger(clip);
#else
    if (!g_file_test(file.c_str(), G_FILE_TEST_IS_REGULAR)) return;
    const std::vector<std::string> argv = player_argv(file);
    if (argv.empty()) return;
    try {
        // GLib double-forks, so the player is not a child of this process and nothing waits on it.
        Glib::spawn_async("",
                          argv,
                          Glib::SpawnFlags::STDOUT_TO_DEV_NULL |
                              Glib::SpawnFlags::STDERR_TO_DEV_NULL);
    } catch (const Glib::Error&) {
        // A missing or broken player is not the board's problem.
    }
#endif
}
