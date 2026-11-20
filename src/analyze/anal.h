#pragma once
#include "src/home_win/chessboardWidget.h"
#include "src/home_win/eval_plot_widget.h"
#include <gtkmm.h>
#include <gtkmm/paned.h>

#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>


struct ChessEngine;

struct EvalResult {
    std::string fen;
    int ply = 0;
    bool ok = false;
    int white_centipawns = 0;
    int depth = 0;
    bool mate = false;
    int mate_moves = 0;
};

class AnalyzeTab : public Gtk::Box  {

public:
    AnalyzeTab();
    virtual ~AnalyzeTab();


protected:
    void on_load_fen();
    void show_fen_status(const std::string& message, bool ok);
    void on_board_move_played(const std::string& uci_move);

    void request_evaluation();
    void eval_worker();
    void stream_search(const std::string& fen, int ply);
    void on_evaluation_finished();

    struct EvalRequest {
        std::string fen;
        int ply = 0;
    };

    ChessboardWidget m_board_analyze;
    Gtk::Paned m_analyze_pane{Gtk::Orientation::HORIZONTAL};
    // Right pane: the position inputs, then the evaluation status and plot.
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

    Gtk::Label m_eval_status;
    EvalPlotWidget m_eval_plot;

    // Evaluation engine: owned here. The worker reads its output; the GUI thread may send "stop".
    ChessEngine* m_eval_engine = nullptr;
    std::thread m_eval_thread;
    std::mutex m_eval_mutex;
    std::condition_variable m_eval_cv;
    bool m_eval_stop = false;
    bool m_eval_has_request = false;
    bool m_eval_searching = false;
    EvalRequest m_eval_request;
    bool m_eval_has_result = false;
    EvalResult m_eval_result;
    Glib::Dispatcher m_eval_dispatcher;

    // Plies since the position was loaded: the plot's x axis.
    int m_ply = 0;
};
