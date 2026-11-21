#pragma once
#include <gtkmm.h>

#include <string>
#include <vector>

// A framed card that shows an engine's state and the Start/Stop button that changes it.
// It only reports the button press; the owner decides whether to start or stop anything.
class EngineCard : public Gtk::Frame {
public:
    EngineCard();

    void set_running(bool running);
    void set_status(const std::string& text);

    // The imported engines to choose from. The selection is kept by name when the list changes.
    void set_engine_names(const std::vector<std::string>& names);
    std::string selected_engine_name() const;
    sigc::signal<void()> signal_engine_changed() { return m_engine_changed; }

    sigc::signal<void()> signal_toggle_requested() { return m_toggle_requested; }

private:
    void on_button_clicked();

    Gtk::Box m_body{Gtk::Orientation::VERTICAL, 6};
    Gtk::DropDown m_engine_choice;
    Glib::RefPtr<Gtk::StringList> m_engine_names;
    sigc::signal<void()> m_engine_changed;
    Gtk::Label m_status;
    Gtk::Button m_button{"Start engine"};
    sigc::signal<void()> m_toggle_requested;
};
