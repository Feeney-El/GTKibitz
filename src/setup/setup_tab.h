#pragma once

#include <gtkmm.h>

#include "src/setup/appearance_page.h"
#include "src/setup/engines_page.h"

// The Setup tab: a vertical list of sections on the left and the chosen section on the right,
// like the vertical tab strip in Chrome. Engines is the first section, Appearance the second.
class SetupTab : public Gtk::Paned {
public:
    SetupTab();

private:
    void on_section_selected(Gtk::ListBoxRow* row);

    Gtk::Box m_sidebar{Gtk::Orientation::VERTICAL, 0};
    Gtk::ListBox m_section_list;
    Gtk::Stack m_stack;
    EnginesPage m_engines_page;
    AppearancePage m_appearance_page;
};
