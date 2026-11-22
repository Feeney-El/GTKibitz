#pragma once

#include <sigc++/sigc++.h>

#include <map>
#include <string>
#include <vector>

// One engine the user has imported. The options are sent at launch, but only the ones the
// engine declares in its `uci` reply. `go` is the search command; `{depth}` becomes the
// Play card's search depth. `color` is the hex colour of this engine's best-move arrow in
// the Analyze tab, persisted so it survives a restart.
struct EngineEntry {
    std::string name;
    std::string path;
    std::map<std::string, std::string> options;
    std::string go = "go depth {depth}";
    std::string color;
};

// config.json in the project folder. Every setting the app keeps lives here; the file is
// versioned so new sections can be added later.
class AppConfig {
public:
    static AppConfig& instance();

    // Reads the file, or creates it with the seeded engines when it is missing. Returns false
    // when the file exists but cannot be read; the engines are then empty and save() refuses to
    // overwrite the file.
    bool load();
    bool save();

    const std::vector<EngineEntry>& engines() const { return m_engines; }
    // Returns false when an engine with the same name already exists.
    bool add_engine(const EngineEntry& entry);
    bool remove_engine(const std::string& name);

    // Changes one engine's arrow colour, writes config.json and notifies the tabs. The colour
    // is stored as a "#RRGGBB" string; invalid values are rejected.
    bool set_engine_color(const std::string& name, const std::string& color);

    const std::string& path() const { return m_path; }
    const std::string& error() const { return m_error; }

    // Emitted after the engine list changes.
    sigc::signal<void()> signal_engines_changed() { return m_engines_changed; }
    // Emitted after an engine's arrow colour is saved, so open cards can update their swatch.
    sigc::signal<void()> signal_engine_colors_changed() { return m_engine_colors_changed; }

private:
    AppConfig();
    void seed_defaults();
    // Fills in a palette colour for entries imported from an older config.json.
    // Returns true when at least one entry was given a default colour.
    bool fill_missing_colors();
    bool is_hex_color(const std::string& color) const;

    std::string m_path;
    std::vector<EngineEntry> m_engines;
    std::string m_error;
    bool m_writable = true;
    sigc::signal<void()> m_engines_changed;
    sigc::signal<void()> m_engine_colors_changed;
};
