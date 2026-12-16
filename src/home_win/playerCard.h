#pragma once

#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/entry.h>
#include <gtkmm/frame.h>
#include <gtkmm/label.h>
#include <gtkmm/scale.h>
#include <gtkmm/spinbutton.h>
#include <gtkmm/stack.h>
#include <gtkmm/stringlist.h>
#include <sigc++/sigc++.h>

#include <map>
#include <string>
#include <vector>

#include "src/config/app_config.h"

// Capabilities discovered from an engine's `uci` reply so PlayerCard only displays quick
// controls the selected engine actually supports, bound to the engine's declared ranges.
struct EngineCardCapabilities {
    bool elo_supported = false;
    int elo_min = 600;
    int elo_max = 3200;
    int elo_default = 1500;
    bool elo_active_default = false;

    bool threads_supported = false;
    int threads_min = 1;
    int threads_max = 128;
    int threads_default = 1;

    bool hash_supported = false;
    int hash_min = 1;
    int hash_max = 32768;
    int hash_default = 128;

    bool multipv_supported = false;
    int multipv_max = 1;
};

// One player's setup panel. Both colours use this same widget, so the two sides of
// the Play tab are identical by construction rather than by copying layout code.
//
// The type dropdown switches between two pages of a Gtk::Stack:
//   Human  — name, time-control presets and their clock spinners
//   Engine — engine choice + UCI options button, strength (UCI_LimitStrength / Elo),
//            search limit (Depth / Nodes / Time / Engine default), threads and hash
//
// The Human page's time control is read by ChessboardTab, which runs the clocks. The
// Engine page's values are held here only (see src/home_win/PLAY_TAB_SPEC.md).
class PlayerCard : public Gtk::Frame {
public:
    PlayerCard(const Glib::ustring& title, bool plays_white);
    ~PlayerCard() override = default;

    bool is_engine() const;

    // Disables the card's setup (name, type, time control) once a game's clocks have started.
    void set_locked(bool locked);

    std::string player_name() const;

    // Engine page
    // The engines the card can choose from, by name. The selection is kept by name when the
    // list changes, and falls back to the first engine when the chosen one is gone.
    void set_engine_names(const std::vector<std::string>& names);
    std::string selected_engine_name() const;
    sigc::signal<void()> signal_engine_changed();

    // Sets the limit mode/value to match an engine's configured `go` template (e.g. `go nodes 1`
    // for Maia -> Nodes 1; `go depth {depth}` -> Depth) without triggering a search restart.
    void apply_engine_default_limit(const std::string& go_template);

    // Shows/hides UCI-backed quick controls (Limit Elo, Threads, Hash MB) based on what the
    // selected engine declared in its `uci` reply, and binds each control's min/max range.
    void set_engine_capabilities(const EngineCardCapabilities& caps);
    bool elo_supported() const;
    bool threads_supported() const;
    bool hash_supported() const;
    bool multipv_supported() const;
    int multipv_max() const;

    // Commits any typed-but-unconfirmed text in the card's SpinButtons before reading values.
    void commit_inputs();

    bool limit_strength() const;
    int elo() const;
    // 0 = Off, 1 = Low, 2 = Medium, 3 = High (only active when the engine supports MultiPV > 1).
    int randomness() const;
    int depth() const;
    SearchLimit search_limit() const;
    int threads() const;
    int hash_mb() const;

    // Per-side UCI option overrides configured via the UCI Options dialog.
    const std::map<std::string, std::string>& uci_overrides() const { return m_uci_overrides; }
    void set_uci_overrides(const std::map<std::string, std::string>& overrides);
    void clear_uci_overrides();
    sigc::signal<void()> signal_uci_options_requested();

    // Emitted when a value that affects the engine's search changes: limit mode/value,
    // threads, hash, Elo, or UCI option overrides.
    sigc::signal<void()> signal_search_settings_changed();

    // Human page
    int initial_minutes() const;
    int increment_seconds() const;

    // Emitted when the Human/Engine choice changes.
    sigc::signal<void()> signal_type_changed();

private:
    void build_header();
    void build_identity_row();
    void build_engine_page();
    void build_human_page();
    void on_type_selected();
    void on_limit_mode_changed();
    void on_limit_value_changed();
    void on_preset_selected(int index);
    void erase_uci_override_ci(const std::string& name);
    void update_uci_button();
    void update_chip_styles();
    void update_summary();

    static void install_css();

    Glib::ustring m_title;
    bool m_plays_white;
    bool m_updating_controls = false;

    Gtk::Box m_root{Gtk::Orientation::VERTICAL, 0};
    Gtk::Box m_header{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Label m_colour_badge;
    Gtk::Label m_title_label;
    Gtk::Label m_summary;

    Gtk::Box m_body{Gtk::Orientation::VERTICAL, 10};
    Gtk::Box m_identity_row{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Entry m_name;
    Gtk::DropDown m_type;
    Glib::RefPtr<Gtk::StringList> m_types;

    Gtk::Stack m_stack;

    // Engine page
    Gtk::Box m_engine_page{Gtk::Orientation::VERTICAL, 6};
    Gtk::Box m_engine_choice_row{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::DropDown m_engine_choice;
    Glib::RefPtr<Gtk::StringList> m_engine_names;
    Gtk::Button m_uci_button{"UCI…"};
    sigc::signal<void()> m_signal_engine_changed;
    sigc::signal<void()> m_signal_uci_options_requested;
    Gtk::Box m_elo_row{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::CheckButton m_limit_strength{"Limit Elo"};
    Gtk::Scale m_elo{Gtk::Orientation::HORIZONTAL};
    Gtk::Label m_elo_label;
    bool m_elo_supported = false;
    int m_elo_min = 600;
    int m_elo_max = 3200;
    Gtk::Box m_limit_row{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::DropDown m_limit_mode;
    Glib::RefPtr<Gtk::StringList> m_limit_modes;
    Gtk::SpinButton m_limit_value;
    int m_depth_value = 15;
    int m_nodes_value = 10000;
    int m_time_ms_value = 1000;
    Gtk::Box m_search_row{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Label* m_threads_label = nullptr;
    Gtk::SpinButton m_threads;
    Gtk::Label* m_hash_label = nullptr;
    Gtk::SpinButton m_hash;
    bool m_threads_supported = false;
    int m_threads_min = 1;
    int m_threads_max = 128;
    bool m_hash_supported = false;
    int m_hash_min = 1;
    int m_hash_max = 32768;
    Gtk::Box m_random_row{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::DropDown m_random_mode;
    Glib::RefPtr<Gtk::StringList> m_random_modes;
    bool m_multipv_supported = false;
    int m_multipv_max = 1;
    std::map<std::string, std::string> m_uci_overrides;

    // Human page
    Gtk::Box m_human_page{Gtk::Orientation::VERTICAL, 6};
    Gtk::Box m_preset_row{Gtk::Orientation::HORIZONTAL, 4};
    std::vector<Gtk::Button*> m_chips;
    int m_active_preset = 1; // 3|2, matching the default clock below
    Gtk::Box m_clock_row{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::SpinButton m_initial;
    Gtk::SpinButton m_increment;

    sigc::signal<void()> m_signal_type_changed;
    sigc::signal<void()> m_signal_search_settings_changed;
};
