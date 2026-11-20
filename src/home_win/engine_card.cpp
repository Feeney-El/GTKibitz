#include "engine_card.h"

EngineCard::EngineCard() {
    set_label("Engine");
    set_child(m_body);
    m_body.set_margin(8);

    m_status.set_xalign(0.0);
    m_status.set_wrap(true);
    m_status.set_text("Engine off");

    m_button.set_halign(Gtk::Align::START);
    m_button.signal_clicked().connect(sigc::mem_fun(*this, &EngineCard::on_button_clicked));

    m_body.append(m_status);
    m_body.append(m_button);
}

void EngineCard::set_running(bool running) {
    m_button.set_label(running ? "Stop engine" : "Start engine");
}

void EngineCard::set_status(const std::string& text) {
    m_status.set_text(text);
}

void EngineCard::on_button_clicked() {
    m_toggle_requested();
}
