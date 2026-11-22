#include "engine_card.h"

#include "color_utils.h"

EngineCard::EngineCard(const std::string& engine_name, const std::string& color_hex)
    : m_engine_name(engine_name) {
    set_label(engine_name);
    set_child(m_body);
    m_body.set_margin(8);

    m_color_label.set_xalign(0.0);
    m_color_label.set_tooltip_text("Colour of this engine's best-move arrow on the board");
    m_color_button.set_tooltip_text("Pick the arrow colour for " + engine_name);
    m_color_connection = m_color_button.property_rgba().signal_changed().connect(
        sigc::mem_fun(*this, &EngineCard::on_color_changed));
    set_color(color_hex);

    m_color_row.append(m_color_label);
    m_color_row.append(m_color_button);

    m_status.set_xalign(0.0);
    m_status.set_wrap(true);
    m_status.set_text("Engine off");

    m_button.set_halign(Gtk::Align::START);
    m_button.signal_clicked().connect(sigc::mem_fun(*this, &EngineCard::on_button_clicked));

    m_body.append(m_color_row);
    m_body.append(m_status);
    m_body.append(m_button);
}

std::string EngineCard::color_hex() const {
    return hex_from_rgba(m_color_button.get_rgba());
}

void EngineCard::set_color(const std::string& color_hex) {
    m_color_connection.block();
    m_color_button.set_rgba(rgba_from_hex(color_hex, Gdk::RGBA("#1A73E8")));
    m_color_connection.unblock();
}

void EngineCard::set_running(bool running) {
    m_button.set_label(running ? "Stop engine" : "Start engine");
}

void EngineCard::set_status(const std::string& text) {
    m_status.set_text(text);
}

void EngineCard::on_color_changed() {
    m_color_changed(m_engine_name, color_hex());
}

void EngineCard::on_button_clicked() {
    m_toggle_requested(m_engine_name);
}
