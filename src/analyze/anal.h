#pragma once
#include <gtkmm.h>


class AnalyzeTab : public Gtk::Box  {

public:
    AnalyzeTab();
    virtual ~AnalyzeTab() = default;


protected:

    Gtk::Label m_label;


};