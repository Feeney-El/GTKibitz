#pragma once
#include <gtkmm.h>

#include <string>

// A framed card that shows an engine's state and the Start/Stop button that changes it.
// It only reports the button press; the owner decides whether to start or stop anything.
class EngineCard : public Gtk::Frame {
public:
    EngineCard();

    void set_running(bool running);
    void set_status(const std::string& text);

    sigc::signal<void()> signal_toggle_requested() { return m_toggle_requested; }

private:
    void on_button_clicked();

    Gtk::Box m_body{Gtk::Orientation::VERTICAL, 6};
    Gtk::Label m_status;
    Gtk::Button m_button{"Start engine"};
    sigc::signal<void()> m_toggle_requested;
};
