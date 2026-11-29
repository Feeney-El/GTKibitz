#pragma once

#include <gtkmm.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

#include "pv_lines_view.h"

#include <string>
#include <vector>

// One card in the Analyze tab's engine pane. A card is permanently bound to one engine from
// Setup: it has its own Start/Stop button, its own Evaluation toggle, its own status line and its
// own arrow-colour picker. It reports presses and colour changes to AnalyzeTab, which owns the
// engine processes and the evaluation chart.
class EngineCard : public Gtk::Frame {
public:
    EngineCard(const std::string& engine_name, const std::string& color_hex);
    ~EngineCard() override;

    const std::string& engine_name() const { return m_engine_name; }
    std::string color_hex() const;

    void set_running(bool running);
    void set_status(const std::string& text);
    // Switches the Evaluation toggle without reporting it as a press: the tab uses it when a reset
    // clears the charts, and a report there would look like the user asking for a walk.
    void set_plot_active(bool active);
    // Reflect a colour that was saved elsewhere without emitting signal_color_changed().
    void set_color(const std::string& color_hex);
    void set_pv_lines(const std::vector<PvLine>& lines);
    void reset_pv_for_new_position();
    void clear_pv_lines();
    void set_board_flipped(bool flipped);
    void detach_popovers();

    // Both signals carry this card's engine name.
    sigc::signal<void(const std::string&)> signal_toggle_requested() { return m_toggle_requested; }
    sigc::signal<void(const std::string&, const std::string&)> signal_color_changed() { return m_color_changed; }
    // The Evaluation toggle: whether this engine's score is drawn in the chart below.
    sigc::signal<void(const std::string&, bool)> signal_plot_toggled() { return m_plot_toggled; }
    sigc::signal<void(const std::string&)> signal_settings_requested() { return m_settings_requested; }
    sigc::signal<void(const PvLine&, size_t)> signal_pv_move_clicked() { return m_pv_lines.signal_move_clicked(); }

private:
    void on_color_changed();
    void on_button_clicked();
    void on_plot_toggled();
    void on_settings_clicked();
    void start_activity_animation();
    void stop_activity_animation();
    bool advance_activity_animation();
    void show_activity_frame();

    std::string m_engine_name;
    Gtk::Box m_title_row{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Image m_activity_image;
    Gtk::Label m_title_label;
    Gtk::Box m_body{Gtk::Orientation::VERTICAL, 6};
    Gtk::Box m_color_row{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Label m_color_label{"Arrow colour"};
    Gtk::ColorDialogButton m_color_button{Gtk::ColorDialog::create()};
    Gtk::Label m_status;
    Gtk::Box m_buttons{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Button m_button{"Start engine"};
    Gtk::ToggleButton m_plot_button{"Evaluation"};
    Gtk::Button m_settings_button{"Settings"};
    PvLinesView m_pv_lines;

    sigc::connection m_color_connection;
    sigc::connection m_plot_connection;
    sigc::connection m_activity_connection;
    GdkPixbufAnimation* m_activity_animation = nullptr;
    GdkPixbufAnimationIter* m_activity_iter = nullptr;
    sigc::signal<void(const std::string&)> m_toggle_requested;
    sigc::signal<void(const std::string&, const std::string&)> m_color_changed;
    sigc::signal<void(const std::string&, bool)> m_plot_toggled;
    sigc::signal<void(const std::string&)> m_settings_requested;
};
