#pragma once

#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/entry.h>
#include <gtkmm/frame.h>
#include <gtkmm/label.h>
#include <gtkmm/scale.h>
#include <gtkmm/spinbutton.h>
#include <gtkmm/stack.h>
#include <gtkmm/stringlist.h>
#include <sigc++/sigc++.h>

#include <string>
#include <vector>

// One player's setup panel. Both colours use this same widget, so the two sides of
// the Play tab are identical by construction rather than by copying layout code.
//
// The type dropdown switches between two pages of a Gtk::Stack:
//   Human  — name, time-control presets and their clock spinners
//   Engine — strength (Elo), search depth, threads and hash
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

    int elo() const;
    int depth() const;
    int threads() const;
    int hash_mb() const;

    // Emitted when a value that affects the engine's search changes: depth, threads,
    // hash or Elo. ChessboardTab uses it to restart a search that is already running.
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
    void on_preset_selected(int index);
    void update_chip_styles();
    void update_summary();

    static void install_css();

    Glib::ustring m_title;
    bool m_plays_white;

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
    sigc::signal<void()> m_signal_engine_changed;
    Gtk::Box m_elo_row{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Label m_elo_label;
    Gtk::Scale m_elo{Gtk::Orientation::HORIZONTAL};
    Gtk::Box m_search_row{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::SpinButton m_depth;
    Gtk::SpinButton m_threads;
    Gtk::SpinButton m_hash;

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
