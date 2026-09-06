#pragma once
#include "src/home_win/chessboardWidget.h"
#include <gtkmm.h>
#include <gtkmm/paned.h>


class AnalyzeTab : public Gtk::Box  {

public:
    AnalyzeTab();
    virtual ~AnalyzeTab() = default;


protected:
    ChessboardWidget m_board_analyze;
    Gtk::Label m_label;
    Gtk::Paned m_analyze_pane;

};