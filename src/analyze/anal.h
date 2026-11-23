#pragma once
#include "src/home_win/chessboardWidget.h"
#include "src/home_win/engine_card.h"
#include "src/home_win/eval_plot_widget.h"
#include "src/config/app_config.h"
#include <gtkmm.h>
#include <gtkmm/paned.h>

#include <condition_variable>
#include <memory>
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

struct EvalRequest {
    std::string fen;
    int ply = 0;
    // Full UCI position command (start FEN + UCI moves), snapshotted on the UI thread.
    std::string position_cmd;
};

// One running analysis, paired one-to-one with a card in the engine pane. Each run owns its own
// engine process and worker thread, so several engines can search the same position in parallel.
// The address of a run is stable for its lifetime (the vector holds unique_ptrs), which is what
// lets its worker thread keep a pointer to it.
struct EngineRun {
    std::string name;
    EngineEntry entry;
    std::string color;
    EngineCard* card = nullptr; // owned by the GTK container

    ChessEngine* engine = nullptr;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    bool stop = false;
    bool has_request = false;
    bool searching = false;
    bool has_result = false;
    EvalRequest request;
    EvalResult result;

    // Latest scored line, kept for the card, the arrow and the summary line.
    bool has_score = false;
    int depth = 0;
    int white_centipawns = 0;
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

    void request_evaluation_all();
    void refresh_arrows();
    void on_evaluation_finished();
    void on_engine_toggled(const std::string& name);
    void on_flip_clicked();
    void sync_right_split();
    // Inputs of the last sync_right_split(): pane height and cards' natural height.
    int m_split_height = -1;
    int m_split_cards_natural = -1;
    void on_engine_color_changed(const std::string& name, const std::string& color);
    void on_engine_colors_changed();
    void refresh_engine_cards();
    void update_move_list();
    void update_eval_status();

    EngineRun* find_run(const std::string& name);
    void start_run(EngineRun& run);
    void stop_run(EngineRun& run);
    void eval_worker(EngineRun& run);
    void stream_search(EngineRun& run, const std::string& fen, int ply);

    ChessboardWidget m_board_analyze;
    Gtk::Paned m_analyze_pane{Gtk::Orientation::HORIZONTAL};
    // Right of the board: an inner split with the position inputs on the left, and on the right a
    // vertical split: one card per engine above, the evaluation status and plot below.
    Gtk::Paned m_inner_pane{Gtk::Orientation::HORIZONTAL};
    Gtk::Box m_input_region{Gtk::Orientation::VERTICAL, 6};
    Gtk::Paned m_right_split{Gtk::Orientation::VERTICAL};
    Gtk::Box m_engine_region{Gtk::Orientation::VERTICAL, 6};
    Gtk::Box m_plot_region{Gtk::Orientation::VERTICAL, 6};

    // A card per imported engine, each with its own Start/Stop button and arrow-colour picker.
    Gtk::ScrolledWindow m_engine_scrolled;
    Gtk::Box m_engine_list{Gtk::Orientation::VERTICAL, 6};
    std::vector<std::unique_ptr<EngineRun>> m_runs;

    // Move list under the PGN box: SAN for each move since the loaded position.
    Gtk::Label m_moves_title;
    Gtk::Label m_moves_label;
    Gtk::ScrolledWindow m_moves_scrolled;
    std::string m_moves_start_fen;
    std::string m_moves_last_fen;
    std::vector<std::string> m_moves_san;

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

    // One dispatcher for all workers; each result is read from its run's own mutex.
    Glib::Dispatcher m_eval_dispatcher;

    // Plies since the position was loaded: the plot's x axis.
    int m_ply = 0;
};
