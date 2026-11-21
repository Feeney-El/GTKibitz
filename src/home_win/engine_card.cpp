#include "engine_card.h"

EngineCard::EngineCard() {
    set_label("Engine");
    set_child(m_body);
    m_body.set_margin(8);

    m_engine_names = Gtk::StringList::create({});
    m_engine_choice.set_model(m_engine_names);
    m_engine_choice.set_tooltip_text("Engine that analyses the position, from Setup");
    m_engine_choice.property_selected().signal_changed().connect([this]() { m_engine_changed(); });

    m_status.set_xalign(0.0);
    m_status.set_wrap(true);
    m_status.set_text("Engine off");

    m_button.set_halign(Gtk::Align::START);
    m_button.signal_clicked().connect(sigc::mem_fun(*this, &EngineCard::on_button_clicked));

    m_body.append(m_engine_choice);
    m_body.append(m_status);
    m_body.append(m_button);
}

void EngineCard::set_engine_names(const std::vector<std::string>& names) {
    const std::string keep = selected_engine_name();
    m_engine_names->splice(0, m_engine_names->get_n_items(), {});
    for (const auto& name : names) m_engine_names->append(name);

    guint index = 0;
    for (guint i = 0; i < names.size(); ++i) {
        if (names[i] == keep) index = i;
    }
    if (!names.empty()) m_engine_choice.set_selected(index);
}

std::string EngineCard::selected_engine_name() const {
    const guint index = m_engine_choice.get_selected();
    if (index == GTK_INVALID_LIST_POSITION || index >= m_engine_names->get_n_items()) return "";
    return m_engine_names->get_string(index);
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
