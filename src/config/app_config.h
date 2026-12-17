#pragma once

#include <sigc++/sigc++.h>

#include <map>
#include <string>
#include <vector>

enum class SearchLimitMode { Unlimited, EngineDefault, Depth, Nodes, Time };

struct SearchLimit {
    SearchLimitMode mode = SearchLimitMode::Depth;
    int value = 0;
};

// One engine the user has imported. The options are sent at launch, but only the ones the
// engine declares in its `uci` reply. `go` is the search command; `{depth}` becomes the
// search depth the caller fills in. Analyze-specific limits are persisted independently of `go`.
// `color` is the hex colour of this engine's best-move arrow in Analyze.
struct EngineEntry {
    std::string name;
    std::string path;
    std::map<std::string, std::string> options;
    std::string go = "go depth {depth}";
    std::string color;
    SearchLimit live_limit{SearchLimitMode::Unlimited, 0};
    SearchLimit evaluation_limit{SearchLimitMode::EngineDefault, 0};
    int multipv = 1;

    // The engine's search command, with `{depth}` filled in. One rule for the `go` template, used
    // by the Play tab (the side's Depth) and by the Analyze tab's whole-game walk.
    std::string search_command(int depth) const {
        std::string cmd = go.empty() ? "go depth {depth}" : go;
        if (auto at = cmd.find("{depth}"); at != std::string::npos) {
            cmd.replace(at, std::string("{depth}").size(), std::to_string(depth));
        }
        return cmd;
    }
};

// config.json beside the running executable. Every setting the app keeps lives here; the file is
// versioned so new sections can be added later.
class AppConfig {
public:
    static AppConfig& instance();

    // Reads the file, or creates an empty config when it is missing. Returns false when the file
    // exists but cannot be read; the engines are then empty and save() refuses to overwrite it.
    bool load();
    bool save();

    const std::vector<EngineEntry>& engines() const { return m_engines; }
    // Returns false when an engine with the same name already exists.
    bool add_engine(const EngineEntry& entry);
    bool remove_engine(const std::string& name);

    // Changes one engine's arrow colour, writes config.json and notifies the tabs. The colour
    // is stored as a "#RRGGBB" string; invalid values are rejected.
    bool set_engine_color(const std::string& name, const std::string& color);
    // Saves Analyze-specific limits and MultiPV line count without changing the existing Play `go` command.
    bool set_engine_analysis_limits(const std::string& name, const SearchLimit& live,
                                    const SearchLimit& evaluation, int multipv = 1);

    const std::string& path() const { return m_path; }
    const std::string& error() const { return m_error; }

    // The board's piece set: the name of a directory under static/piece. `fresca` until the user
    // picks another one in Setup > Appearance.
    const std::string& piece_set() const { return m_piece_set; }
    // Saves the chosen set and notifies the open boards, which reload their piece surfaces. The
    // name has to be a plain directory name; the caller offers only sets that exist.
    bool set_piece_set(const std::string& name);
    // Emitted after a different piece set is saved.
    sigc::signal<void()> signal_piece_set_changed() { return m_piece_set_changed; }

    // Number right-click arrows 1, 2, 3… beside the arrow in Play. Off until the user turns it
    // on in Setup > Appearance.
    bool arrow_order() const { return m_arrow_order; }
    bool set_arrow_order(bool enabled);
    sigc::signal<void()> signal_arrow_order_changed() { return m_arrow_order_changed; }

    // Emitted after the engine list changes.
    sigc::signal<void()> signal_engines_changed() { return m_engines_changed; }
    // Emitted after an engine's arrow colour is saved, so open cards can update their swatch.
    sigc::signal<void()> signal_engine_colors_changed() { return m_engine_colors_changed; }

private:
    AppConfig();
    // Fills in a palette colour for entries imported from an older config.json.
    // Returns true when at least one entry was given a default colour.
    bool fill_missing_colors();
    bool is_hex_color(const std::string& color) const;

    std::string m_path;
    std::vector<EngineEntry> m_engines;
    std::string m_error;
    bool m_writable = true;
    std::string m_piece_set = "fresca";
    bool m_arrow_order = false;
    sigc::signal<void()> m_engines_changed;
    sigc::signal<void()> m_engine_colors_changed;
    sigc::signal<void()> m_piece_set_changed;
    sigc::signal<void()> m_arrow_order_changed;
};
