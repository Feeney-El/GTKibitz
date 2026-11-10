#pragma once
#include "src/home_win/chessboardWidget.h"
#include <gtkmm.h>
#include <gtkmm/paned.h>


class AnalyzeTab : public Gtk::Box  {

public:
    AnalyzeTab();
    virtual ~AnalyzeTab() = default;


protected:
    void on_load_fen();
    void show_fen_status(const std::string& message, bool ok);

    ChessboardWidget m_board_analyze;
    Gtk::Paned m_analyze_pane{Gtk::Orientation::HORIZONTAL};
    // Right pane: the position inputs, and below them space reserved for the
    // analysis panel (evaluation, variations) — still empty, see SPEC.md.
    Gtk::Box m_eval_region{Gtk::Orientation::VERTICAL, 6};

    // FEN input
    Gtk::Box m_fen_box{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Label m_fen_label;
    Gtk::Entry m_fen_entry;
    Gtk::Button m_fen_button{"Load"};
    Gtk::Label m_fen_status;

    // PGN input — text only for now: loading a game is not implemented yet.
    Gtk::Label m_pgn_label;
    Gtk::ScrolledWindow m_pgn_scrolled;
    Gtk::TextView m_pgn_view;
    Gtk::Button m_pgn_button{"Load"};

    // Below the inputs: deliberately empty, kept for the analysis panel.
    Gtk::Box m_reserved_space{Gtk::Orientation::VERTICAL};

};
