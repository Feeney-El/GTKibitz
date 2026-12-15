#pragma once

#include <cstdint>
#include <string>

enum class Side { White, Black };

struct ClockSetting {
    bool enabled = false;
    int64_t initial_ms = 0;
    int64_t increment_ms = 0;
};

// Two-sided chess clock. It takes milliseconds from the caller, so it knows nothing
// about GTK or the real time. A move starts the clocks once both sides have moved;
// after that, the side to move runs its clock.
class GameClock {
public:
    void reset(bool enabled, ClockSetting white, ClockSetting black);

    // `mover` has just made a move at `now_ms`.
    void on_move(Side mover, int64_t now_ms);

    // Charges the running side up to `now_ms`. Returns true once a side has run out.
    bool tick(int64_t now_ms);

    // Stop the running clock without losing the remaining time (Stop button), and start it
    // again from `now_ms` (Play button).
    void pause(int64_t now_ms);
    void resume(int64_t now_ms);
    bool paused() const { return m_paused; }

    int64_t remaining_ms(Side side, int64_t now_ms) const;
    bool started() const { return m_started; }
    bool over() const { return m_over; }
    Side loser() const { return m_loser; }
    Side running() const { return m_running; }

private:
    static int index(Side side) { return side == Side::White ? 0 : 1; }

    bool m_enabled = false;
    ClockSetting m_setting[2];
    int64_t m_remaining[2] = {0, 0};
    bool m_moved[2] = {false, false};
    bool m_started = false;
    bool m_paused = false;
    bool m_over = false;
    Side m_loser = Side::White;
    Side m_running = Side::White;
    int64_t m_running_since_ms = 0;
};

// "m:ss" from ten seconds up, "s.t" (for example "9.8") below that.
std::string format_clock_time(int64_t ms);
