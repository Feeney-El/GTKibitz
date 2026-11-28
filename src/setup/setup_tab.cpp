#include "setup_tab.h"

SetupTab::SetupTab() : Gtk::Paned(Gtk::Orientation::HORIZONTAL) {
    m_section_list.set_selection_mode(Gtk::SelectionMode::SINGLE);
    m_section_list.add_css_class("navigation-sidebar");

    auto engines_row = Gtk::make_managed<Gtk::Label>("Engines");
    engines_row->set_xalign(0.0);
    engines_row->set_margin(10);
    m_section_list.append(*engines_row);

    auto appearance_row = Gtk::make_managed<Gtk::Label>("Appearance");
    appearance_row->set_xalign(0.0);
    appearance_row->set_margin(10);
    m_section_list.append(*appearance_row);

    m_section_list.signal_row_selected().connect(sigc::mem_fun(*this, &SetupTab::on_section_selected));

    m_stack.add(m_engines_page, "engines", "Engines");
    m_stack.add(m_appearance_page, "appearance", "Appearance");
    m_stack.set_visible_child("engines");

    m_sidebar.set_size_request(180, -1);
    m_sidebar.set_margin(6);
    m_sidebar.append(m_section_list);

    set_start_child(m_sidebar);
    set_resize_start_child(false);
    set_shrink_start_child(false);
    set_end_child(m_stack);
    set_resize_end_child(true);
    set_shrink_end_child(false);
    set_wide_handle(true);
    set_position(200);

    m_section_list.select_row(*m_section_list.get_row_at_index(0));
}

void SetupTab::on_section_selected(Gtk::ListBoxRow* row) {
    if (!row) return;
    // The sidebar order is the stack's section list: one row per page, in the order added above.
    switch (row->get_index()) {
    case 1: m_stack.set_visible_child("appearance"); break;
    case 0:
    default: m_stack.set_visible_child("engines"); break;
    }
}
