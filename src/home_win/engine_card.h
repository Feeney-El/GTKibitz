#pragma once

#include <gtkmm.h>

#include <string>

// One card in the Analyze tab's engine pane. A card is permanently bound to one engine from
// Setup: it has its own Start/Stop button, its own status line and its own arrow-colour picker.
// It reports presses and colour changes to AnalyzeTab, which owns the engine processes.
class EngineCard : public Gtk::Frame {
public:
    EngineCard(const std::string& engine_name, const std::string& color_hex);

    const std::string& engine_name() const { return m_engine_name; }
    std::string color_hex() const;

    void set_running(bool running);
    void set_status(const std::string& text);
    // Reflect a colour that was saved elsewhere without emitting signal_color_changed().
    void set_color(const std::string& color_hex);

    // Both signals carry this card's engine name.
    sigc::signal<void(const std::string&)> signal_toggle_requested() { return m_toggle_requested; }
    sigc::signal<void(const std::string&, const std::string&)> signal_color_changed() { return m_color_changed; }

private:
    void on_color_changed();
    void on_button_clicked();

    std::string m_engine_name;
    Gtk::Box m_body{Gtk::Orientation::VERTICAL, 6};
    Gtk::Box m_color_row{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Label m_color_label{"Arrow colour"};
    Gtk::ColorDialogButton m_color_button{Gtk::ColorDialog::create()};
    Gtk::Label m_status;
    Gtk::Button m_button{"Start engine"};

    sigc::connection m_color_connection;
    sigc::signal<void(const std::string&)> m_toggle_requested;
    sigc::signal<void(const std::string&, const std::string&)> m_color_changed;
};
