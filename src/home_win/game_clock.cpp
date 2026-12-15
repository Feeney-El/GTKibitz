#include "game_clock.h"

#include <algorithm>
#include <cstdio>

namespace {
Side other(Side side) { return side == Side::White ? Side::Black : Side::White; }
}

void GameClock::reset(bool enabled, ClockSetting white, ClockSetting black) {
    m_enabled = enabled;
    m_setting[0] = white;
    m_setting[1] = black;
    m_remaining[0] = white.initial_ms;
    m_remaining[1] = black.initial_ms;
    m_moved[0] = m_moved[1] = false;
    m_started = false;
    m_paused = false;
    m_over = false;
    m_running_since_ms = 0;
}

void GameClock::on_move(Side mover, int64_t now_ms) {
    if (!m_enabled || m_over || m_paused) return;

    if (!m_started) {
        m_moved[index(mover)] = true;
        if (m_moved[0] && m_moved[1]) {
            m_started = true;
            m_running = other(mover);
            m_running_since_ms = now_ms;
        }
        return;
    }

    if (mover != m_running) return;
    tick(now_ms);
    if (m_over) return;

    const int i = index(mover);
    m_remaining[i] += m_setting[i].increment_ms;
    m_running = other(mover);
    m_running_since_ms = now_ms;
}

bool GameClock::tick(int64_t now_ms) {
    if (!m_enabled || !m_started || m_paused || m_over) return m_over;

    const int i = index(m_running);
    const int64_t left = m_remaining[i] - (now_ms - m_running_since_ms);
    if (left <= 0) {
        m_remaining[i] = 0;
        m_over = true;
        m_loser = m_running;
        return true;
    }
    m_remaining[i] = left;
    m_running_since_ms = now_ms;
    return false;
}

void GameClock::pause(int64_t now_ms) {
    if (!m_enabled || !m_started || m_over || m_paused) return;
    tick(now_ms);
    if (m_over) return;
    m_paused = true;
}

void GameClock::resume(int64_t now_ms) {
    if (!m_paused || m_over) return;
    m_paused = false;
    m_running_since_ms = now_ms;
}

int64_t GameClock::remaining_ms(Side side, int64_t now_ms) const {
    const int i = index(side);
    if (!m_started || m_over || m_paused || side != m_running) return m_remaining[i];
    return std::max<int64_t>(0, m_remaining[i] - (now_ms - m_running_since_ms));
}

std::string format_clock_time(int64_t ms) {
    char buf[16];
    if (ms <= 0) {
        std::snprintf(buf, sizeof(buf), "0.0");
    } else if (ms < 10000) {
        std::snprintf(buf, sizeof(buf), "%lld.%lld",
                      static_cast<long long>(ms / 1000),
                      static_cast<long long>((ms % 1000) / 100));
    } else {
        const long long total_s = ms / 1000;
        std::snprintf(buf, sizeof(buf), "%lld:%02lld",
                      total_s / 60, total_s % 60);
    }
    return buf;
}
