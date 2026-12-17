#include "app_config.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace {
constexpr int kConfigVersion = 1;
constexpr int kMinMultiPv = 1;
constexpr int kMaxMultiPv = 10;
namespace fs = std::filesystem;
using json = nlohmann::json;

const char* limit_mode_name(SearchLimitMode mode) {
    switch (mode) {
    case SearchLimitMode::Unlimited: return "unlimited";
    case SearchLimitMode::EngineDefault: return "engine-default";
    case SearchLimitMode::Depth: return "depth";
    case SearchLimitMode::Nodes: return "nodes";
    case SearchLimitMode::Time: return "time";
    }
    return "";
}

json limit_to_json(const SearchLimit& limit) {
    return {{"mode", limit_mode_name(limit.mode)}, {"value", limit.value}};
}

SearchLimit limit_from_json(const json& value, SearchLimit fallback, bool live) {
    if (!value.is_object() || !value.contains("mode") || !value["mode"].is_string()) return fallback;
    const std::string mode = value["mode"].get<std::string>();
    SearchLimit parsed = fallback;
    if (mode == "unlimited" && live) parsed = {SearchLimitMode::Unlimited, 0};
    else if (mode == "engine-default" && !live) parsed = {SearchLimitMode::EngineDefault, 0};
    else if (mode == "depth") parsed.mode = SearchLimitMode::Depth;
    else if (mode == "nodes") parsed.mode = SearchLimitMode::Nodes;
    else if (mode == "time") parsed.mode = SearchLimitMode::Time;
    else return fallback;

    if (parsed.mode == SearchLimitMode::Depth || parsed.mode == SearchLimitMode::Nodes ||
        parsed.mode == SearchLimitMode::Time) {
        if (!value.contains("value") || !value["value"].is_number_integer()) return fallback;
        const auto number = value["value"].get<long long>();
        if (number < 1 || number > std::numeric_limits<int>::max()) return fallback;
        parsed.value = static_cast<int>(number);
    }
    return parsed;
}

bool valid_limit(const SearchLimit& limit, bool live) {
    if (limit.mode == SearchLimitMode::Unlimited) return live;
    if (limit.mode == SearchLimitMode::EngineDefault) return !live;
    return limit.mode == SearchLimitMode::Depth || limit.mode == SearchLimitMode::Nodes ||
           limit.mode == SearchLimitMode::Time ? limit.value > 0 : false;
}

// Distinct, readable arrow colours for engines that have never had a colour picked. The list is
// cycled for installs with more engines than colours.
const char* const kPalette[] = {
    "#1A73E8", // blue
    "#E8710A", // orange
    "#2E9E5B", // green
    "#D93025", // red
    "#9334E6", // purple
    "#00897B", // teal
    "#C2185B", // pink
    "#5D4037", // brown
};
constexpr size_t kPaletteSize = sizeof(kPalette) / sizeof(kPalette[0]);

// The board's pieces until the user picks another set in Setup > Appearance.
constexpr const char* kDefaultPieceSet = "fresca";

// A piece set is a directory name under static/piece, nothing more: no separators, no "..", so a
// value from a hand-edited config.json can never point the loader outside that folder.
bool is_plain_directory_name(const std::string& name) {
    if (name.empty() || name == "." || name == "..") return false;
    return name.find('/') == std::string::npos && name.find('\\') == std::string::npos;
}

// config.json belongs beside the running executable, not in whatever directory happened to be
// current at launch. Resolve the executable path once at startup; the fallback only applies on a
// platform where that is not possible.
fs::path executable_dir() {
    std::error_code ec;

#if defined(__linux__)
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size);
    fs::path exe;
    if (size > 0 && _NSGetExecutablePath(buffer.data(), &size) == 0) {
        exe = fs::path(buffer.data());
    }
#elif defined(_WIN32)
    std::vector<char> buffer(MAX_PATH);
    const DWORD length = GetModuleFileNameA(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    const fs::path exe = length > 0 && length < buffer.size()
        ? fs::path(std::string(buffer.data(), length)) : fs::path();
#else
    fs::path exe;
#endif

    if (!exe.empty()) {
        const fs::path canonical = fs::canonical(exe, ec);
        if (!ec && !canonical.empty() && !canonical.parent_path().empty()) {
            return canonical.parent_path();
        }
    }
    return fs::current_path();
}
}

AppConfig& AppConfig::instance() {
    static AppConfig config;
    return config;
}

AppConfig::AppConfig() : m_path((executable_dir() / "config.json").string()) {}

bool AppConfig::is_hex_color(const std::string& color) const {
    if (color.size() != 7 || color[0] != '#') return false;
    return std::all_of(color.begin() + 1, color.end(), [](unsigned char c) {
        return std::isxdigit(c) != 0;
    });
}

bool AppConfig::fill_missing_colors() {
    bool changed = false;
    for (size_t i = 0; i < m_engines.size(); ++i) {
        if (!is_hex_color(m_engines[i].color)) {
            m_engines[i].color = kPalette[i % kPaletteSize];
            changed = true;
        }
    }
    return changed;
}

bool AppConfig::load() {
    m_engines.clear();
    m_error.clear();
    m_writable = true;
    m_piece_set = kDefaultPieceSet;
    m_arrow_order = false;

    if (!fs::exists(m_path)) {
        return save();
    }

    std::ifstream in(m_path);
    std::stringstream buffer;
    buffer << in.rdbuf();
    // Windows will not let us replace a file that is still open for reading.
    in.close();

    try {
        const json root = json::parse(buffer.str());
        if (!root.is_object() || !root.contains("engines") || !root["engines"].is_array()) {
            throw std::runtime_error("expected an \"engines\" array");
        }
        for (const auto& item : root["engines"]) {
            EngineEntry entry;
            entry.name = item.at("name").get<std::string>();
            entry.path = item.at("path").get<std::string>();
            if (item.contains("options")) {
                for (const auto& [key, value] : item["options"].items()) {
                    entry.options[key] = value.get<std::string>();
                }
            }
            if (item.contains("go")) entry.go = item["go"].get<std::string>();
            if (item.contains("color")) entry.color = item["color"].get<std::string>();
            if (item.contains("analyze_live")) {
                entry.live_limit = limit_from_json(item["analyze_live"], entry.live_limit, true);
            }
            if (item.contains("analyze_evaluation")) {
                entry.evaluation_limit = limit_from_json(item["analyze_evaluation"], entry.evaluation_limit, false);
            }
            if (item.contains("analyze_multipv") && item["analyze_multipv"].is_number_integer()) {
                const auto mpv = item["analyze_multipv"].get<long long>();
                if (mpv >= kMinMultiPv && mpv <= kMaxMultiPv) {
                    entry.multipv = static_cast<int>(mpv);
                }
            }
            m_engines.push_back(entry);
        }

        // Optional: an older config has no piece set, and `fresca` stays.
        if (root.contains("piece_set") && root["piece_set"].is_string()) {
            const std::string set = root["piece_set"].get<std::string>();
            if (is_plain_directory_name(set)) m_piece_set = set;
        }
        if (root.contains("arrow_order")) {
            const bool enabled = root["arrow_order"].is_boolean() ? root["arrow_order"].get<bool>() : false;
            m_arrow_order = enabled;
        }
    } catch (const std::exception& e) {
        m_error = std::string("config.json could not be read (") + e.what() + "). It will not be overwritten.";
        m_engines.clear();
        m_writable = false;
        return false;
    }

    // Older config files have no colours. Fill them in and write them back once, so every engine
    // has a persisted arrow colour without the user having to pick one first.
    if (fill_missing_colors()) save();
    return true;
}

bool AppConfig::save() {
    if (!m_writable) return false;

    json engines = json::array();
    for (const auto& entry : m_engines) {
        json item = {{"name", entry.name}, {"path", entry.path}, {"go", entry.go}, {"color", entry.color},
                     {"analyze_live", limit_to_json(entry.live_limit)},
                     {"analyze_evaluation", limit_to_json(entry.evaluation_limit)},
                     {"analyze_multipv", entry.multipv}};
        item["options"] = json::object();
        for (const auto& [key, value] : entry.options) item["options"][key] = value;
        engines.push_back(item);
    }
    const json root = {{"version", kConfigVersion}, {"piece_set", m_piece_set},
                       {"arrow_order", m_arrow_order}, {"engines", engines}};

    // Written to a temporary file and renamed, so a crash cannot leave a half-written config.
    // On Windows rename() refuses to replace an existing file, so remove the old one first.
    const std::string temp = m_path + ".tmp";
    {
        std::ofstream out(temp);
        if (!out) {
            m_error = "Could not write " + m_path;
            return false;
        }
        out << root.dump(2) << '\n';
    }
    std::error_code ec;
    if (fs::exists(m_path)) {
        fs::remove(m_path, ec);
        if (ec) {
            m_error = "Could not replace " + m_path + ": " + ec.message();
            return false;
        }
    }
    ec.clear();
    fs::rename(temp, m_path, ec);
    if (ec) {
        m_error = "Could not save " + m_path + ": " + ec.message();
        return false;
    }
    return true;
}

bool AppConfig::add_engine(const EngineEntry& entry) {
    for (const auto& existing : m_engines) {
        if (existing.name == entry.name) return false;
    }
    EngineEntry stored = entry;
    if (!is_hex_color(stored.color)) {
        stored.color = kPalette[m_engines.size() % kPaletteSize];
    }
    m_engines.push_back(stored);
    m_engines_changed();
    return true;
}

bool AppConfig::remove_engine(const std::string& name) {
    for (auto it = m_engines.begin(); it != m_engines.end(); ++it) {
        if (it->name == name) {
            m_engines.erase(it);
            m_engines_changed();
            return true;
        }
    }
    return false;
}

bool AppConfig::set_engine_color(const std::string& name, const std::string& color) {
    if (!is_hex_color(color)) return false;
    for (auto& engine : m_engines) {
        if (engine.name == name) {
            engine.color = color;
            const bool saved = save();
            m_engine_colors_changed();
            return saved;
        }
    }
    return false;
}

bool AppConfig::set_engine_analysis_limits(const std::string& name, const SearchLimit& live,
                                          const SearchLimit& evaluation, int multipv) {
    if (!valid_limit(live, true) || !valid_limit(evaluation, false) ||
        multipv < kMinMultiPv || multipv > kMaxMultiPv) {
        return false;
    }
    for (auto& engine : m_engines) {
        if (engine.name != name) continue;
        const SearchLimit old_live = engine.live_limit;
        const SearchLimit old_evaluation = engine.evaluation_limit;
        const int old_multipv = engine.multipv;
        engine.live_limit = live;
        engine.evaluation_limit = evaluation;
        engine.multipv = multipv;
        if (save()) return true;
        engine.live_limit = old_live;
        engine.evaluation_limit = old_evaluation;
        engine.multipv = old_multipv;
        return false;
    }
    return false;
}

bool AppConfig::set_piece_set(const std::string& name) {
    if (!is_plain_directory_name(name)) return false;
    if (name == m_piece_set) return true;

    const std::string previous = m_piece_set;
    m_piece_set = name;
    // The boards follow the file, not the other way round: a set that could not be written is not
    // applied either.
    if (!save()) {
        m_piece_set = previous;
        return false;
    }
    m_piece_set_changed();
    return true;
}

bool AppConfig::set_arrow_order(bool enabled) {
    if (enabled == m_arrow_order) return true;
    const bool previous = m_arrow_order;
    m_arrow_order = enabled;
    if (!save()) {
        m_arrow_order = previous;
        return false;
    }
    m_arrow_order_changed();
    return true;
}
