#pragma once

#include <gdkmm/rgba.h>

#include <cstdio>
#include <string>

// Arrow colours are kept in config.json as "#RRGGBB" — the same string the user sees in the
// colour picker and the form that is written back to disk. These two helpers are the only place
// that translates between that string and what GTK/Cairo draw with.

inline Gdk::RGBA rgba_from_hex(const std::string& hex, const Gdk::RGBA& fallback) {
    Gdk::RGBA colour;
    if (!hex.empty() && hex[0] == '#' && colour.set(hex)) {
        colour.set_alpha(1.0);
        return colour;
    }
    return fallback;
}

inline std::string hex_from_rgba(const Gdk::RGBA& colour) {
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "#%02X%02X%02X",
                  static_cast<unsigned>(colour.get_red_u() >> 8),
                  static_cast<unsigned>(colour.get_green_u() >> 8),
                  static_cast<unsigned>(colour.get_blue_u() >> 8));
    return buffer;
}
