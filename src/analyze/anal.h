#pragma once
#include "src/home_win/chessboardWidget.h"
#include "src/home_win/engine_card.h"
#include "src/home_win/eval_plot_widget.h"
#include "src/config/app_config.h"
#include <gtkmm.h>
#include <gtkmm/paned.h>

#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>


struct ChessEngine;

struct EvalResult {
    std::string fen;
    int ply = 0;
    bool ok = false;
    int white_centipawns = 0;
    int depth = 0;
    bool mate = false;
    int mate_moves = 0;
    std::string best_move;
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
    void on_engine_toggled();
    void on_flip_clicked();
    void on_engine_choice_changed();
    void refresh_engine_choices();
    void update_move_list();
    void start_engine();
    void stop_engine();

    struct EvalRequest {
        std::string fen;
        int ply = 0;
    };

    ChessboardWidget m_board_analyze;
    Gtk::Paned m_analyze_pane{Gtk::Orientation::HORIZONTAL};
    // Right of the board: an inner split with the position inputs on the left, and on the right a
    // vertical split: the engine selection pane above, the evaluation status and plot below.
    Gtk::Paned m_inner_pane{Gtk::Orientation::HORIZONTAL};
    Gtk::Box m_input_region{Gtk::Orientation::VERTICAL, 6};
    Gtk::Paned m_right_split{Gtk::Orientation::VERTICAL};
    Gtk::Box m_engine_region{Gtk::Orientation::VERTICAL, 6};
    Gtk::Box m_plot_region{Gtk::Orientation::VERTICAL, 6};
    EngineCard m_engine_card;

    // Move list under the PGN box: SAN for each move since the loaded position.
    Gtk::Label m_moves_title;
    Gtk::Label m_moves_label;
    Gtk::ScrolledWindow m_moves_scrolled;
    std::string m_moves_start_fen;
    std::string m_moves_last_fen;
    std::vector<std::string> m_moves_san;

    // The engine that is running, and the flag that ignores selection changes made by a refresh.
    EngineEntry m_eval_entry;
    bool m_refreshing_engines = false;

    // Button pane above the inputs: board controls. New buttons are appended to m_button_pane.
    Gtk::Box m_button_pane{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Button m_flip_button;
    Gtk::Image m_flip_icon;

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
