#pragma once
#include "src/home_win/chessboardWidget.h"
#include "src/home_win/engine_card.h"
#include "src/home_win/eval_plot_widget.h"
#include "src/config/app_config.h"
#include "move_tree.h"
#include "move_list_view.h"
#include <gtkmm.h>
#include <gtkmm/paned.h>

#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>


struct ChessEngine;

// The last score an engine reported for one ply of the game, from the viewpoint of White.
struct PlyScore {
    int white_centipawns = 0;
    bool mate = false;
    int mate_moves = 0;
    std::string best_move;
    bool has_second = false;
    int second_white_centipawns = 0;
    bool second_mate = false;
    int second_mate_moves = 0;
};

struct EvalResult {
    std::string fen;
    int ply = 0;
    bool ok = false;
    int white_centipawns = 0;
    int depth = 0;
    bool mate = false;
    int mate_moves = 0;
    int multipv = 1;
    bool is_bound = false;
    std::string best_move;
    bool has_second = false;
    int second_white_centipawns = 0;
    bool second_mate = false;
    int second_mate_moves = 0;
    std::vector<std::string> pv_uci;
    std::vector<PvMove> pv_moves;
    bool pv_truncated = false;
    // One ply of a whole-game walk, not the live search of the position on the board.
    bool walk = false;
    int walk_id = 0;
};

// One search for the worker to run: the position and the `go` line selected by that engine's
// live-analysis or whole-game Evaluation settings.
struct EvalRequest {
    std::string fen;
    int ply = 0;
    // Full UCI position command (start FEN + UCI moves), snapshotted on the UI thread.
    std::string position_cmd;
    std::string go_cmd;
    int multipv = 1;
    bool walk = false;
    int walk_id = 0;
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
    bool searching = false;
    // Set when `stop` is sent to cut a search short, so its bestmove posts no score: the search it
    // was replaced by is already queued.
    bool cut_short = false;
    // What this engine still owes, in order: the live position, or one entry per ply of a walk.
    // Only the worker pops it; the GUI thread replaces it under `mutex`.
    std::deque<EvalRequest> queue;
    // Scored answers the worker has posted and the GUI has not drained yet, oldest first. A queue,
    // not a slot: a walk counts every ply, and a fast engine can post the next one before the GUI runs.
    std::deque<EvalResult> results;

    // The whole-game walk in progress. `walk_total` is 0 when there is none, which is also what
    // tells a position change to leave a walking engine alone. The id separates walks, so a result
    // from the walk a restart replaced is not counted into the new one.
    int walk_total = 0;
    int walk_done = 0;
    int walk_id = 0;

    // Latest scored line, kept for the card, the arrow and the summary line.
    bool has_score = false;
    int depth = 0;
    int white_centipawns = 0;
    bool mate = false;
    int mate_moves = 0;
    std::string best_move;
    // Live MultiPV lines for the current board position, keyed by 1-based multipv index.
    std::map<int, PvLine> pv_lines;

    // The card's Evaluation toggle. The history it plots is the last score per ply, kept so a walk
    // can show its curve while it runs and so untoggling does not lose what was already scored.
    bool plotted = false;
    std::map<int, PlyScore> eval_by_ply;
    // Only a fully completed walk can be reused. The key binds the curve to the game, engine,
    // and Evaluation search command that produced it.
    bool evaluation_cache_complete = false;
    std::string evaluation_cache_key;
};

class AnalyzeTab : public Gtk::Box  {

public:
    AnalyzeTab();
    virtual ~AnalyzeTab();


protected:
    void on_load_fen();
    void show_fen_status(const std::string& message, bool ok);
    void on_load_pgn();
    void on_board_move_played(const std::string& uci_move);

    void request_evaluation_all();
    void refresh_arrows();
    void on_evaluation_finished();
    void on_engine_toggled(const std::string& name);
    void on_engine_settings_requested(const std::string& name);
    void on_settings_limit_changed();
    void on_settings_cancelled();
    void on_settings_saved();
    void on_flip_clicked();
    // Back to a fresh tab: the start position, no moves, no pasted text, no engines and no curves.
    void on_reset_clicked();
    void sync_right_split();
    // Inputs of the last sync_right_split(): pane height and cards' natural height.
    int m_split_height = -1;
    int m_split_cards_natural = -1;
    void on_engine_color_changed(const std::string& name, const std::string& color);
    void on_engine_colors_changed();
    void refresh_engine_cards();
    void update_move_list();
    void update_board_clocks();
    void update_board_annotation();
    void recompute_move_annotations();
    bool is_main_line_position(int ply, const std::string& fen) const;
    void on_move_selected(MoveNode* node);
    void on_pv_move_clicked(const PvLine& line, size_t move_index);
    // The move list's right-click menu: make `node`'s branch the main line and rewrite the PGN box
    // from the tree, copy the moves up to `node`, copy the position after it, or drop `node` and
    // every continuation below it. Each one reports on the PGN status line, which is where the tab
    // already says what an input did.
    void on_make_main_line(MoveNode* node);
    void on_copy_pgn(MoveNode* node);
    void on_copy_fen(MoveNode* node);
    void on_remove_from(MoveNode* node);
    // One step back (-1) or forward (+1) through the move tree; shared by the move list, the
    // evaluation plot, the board wheel and the tab's own key controller, so every input means the
    // same thing wherever the keyboard focus is.
    void step_move(int delta);
    // Wheel up/down over the analysis board is Left/Right. Discrete events keep one notch to one ply.
    bool on_board_scroll(double dx, double dy);
    // Left/Right for the whole window, gated on this tab being the visible page: with no focused
    // widget GTK delivers a key to the window, not to a descendant, so a controller on the tab alone
    // would miss the common "clicked the board" case. Installed once, on the first map.
    void install_window_keys();
    bool m_window_keys_installed = false;
    // The key handler itself; false means "not mine", so the focused widget still sees the key.
    bool on_tab_key_pressed(guint keyval, guint keycode, Gdk::ModifierType state);
    // True while the focused widget is the FEN entry or the PGN view, where arrows move the caret.
    bool focus_is_text_input();
    // A click on the curve: the board goes to the main-line position at that ply.
    void on_plot_ply_clicked(int ply);
    void on_engine_plot_toggled(const std::string& name, bool plotted);
    // Pushes the plotted engines' histories into the chart, and names them once there is more
    // than one curve.
    void rebuild_plot();
    // Sets the bar from the curve when the board sits on a main-line ply that was already scored, so the
    // bar follows the plot even with no engine running. Clears the bar when nothing is known.
    void show_plotted_score();
    void reset_plot_history();
    void update_eval_status();

    EngineRun* find_run(const std::string& name);
    // The search of the position on the board, as a request the worker can run.
    EvalRequest live_request(const EngineRun& run) const;
    // Starts the engine if needed, then queues the whole main line for it to score.
    void start_walk(EngineRun& run);
    void start_run(EngineRun& run, bool queue_live = true);
    void stop_run(EngineRun& run);
    void eval_worker(EngineRun& run);
    void stream_search(EngineRun& run, const EvalRequest& request);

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

    // One reusable compact dialog, populated from the selected engine's persisted limits.
    Gtk::Window m_settings_window;
    Gtk::Box m_settings_body{Gtk::Orientation::VERTICAL, 10};
    Gtk::Label m_settings_engine_label;
    Gtk::Box m_live_limit_row{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Label m_live_limit_label{"Live analysis"};
    Gtk::ComboBoxText m_live_limit_mode;
    Gtk::SpinButton m_live_limit_value;
    Gtk::Box m_multipv_row{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Label m_multipv_label{"Multiple lines"};
    Gtk::SpinButton m_multipv_value;
    Gtk::Box m_evaluation_limit_row{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Label m_evaluation_limit_label{"Whole-game Evaluation"};
    Gtk::ComboBoxText m_evaluation_limit_mode;
    Gtk::SpinButton m_evaluation_limit_value;
    Gtk::Label m_settings_error;
    Gtk::Box m_settings_buttons{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Button m_settings_cancel{"Cancel"};
    Gtk::Button m_settings_save{"Save"};
    EngineRun* m_settings_run = nullptr;

    // Move list under the PGN box: SAN for each move since the loaded position.
    Gtk::Label m_moves_title;
    MoveListView m_moves_view;
    Gtk::ScrolledWindow m_moves_scrolled;
    MoveTree m_tree;
    MoveNode* m_current = nullptr;

    // Button pane above the inputs: board controls. New buttons are appended to m_button_pane.
    Gtk::Box m_button_pane{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Button m_flip_button;
    Gtk::Image m_flip_icon;
    Gtk::Button m_reset_button;
    Gtk::Image m_reset_icon;

    // FEN input
    Gtk::Box m_fen_box{Gtk::Orientation::HORIZONTAL, 6};
    Gtk::Label m_fen_label;
    Gtk::Entry m_fen_entry;
    Gtk::Button m_fen_button{"Load"};
    Gtk::Label m_fen_status;

    // PGN input: pasted text, loaded by the Load button.
    Gtk::Label m_pgn_label;
    Gtk::ScrolledWindow m_pgn_scrolled;
    Gtk::TextView m_pgn_view;
    Gtk::Button m_pgn_button{"Load"};
    Gtk::Label m_pgn_status;

    Gtk::Label m_eval_status;
    // Names the curves when more than one engine is plotted; hidden otherwise.
    Gtk::Label m_plot_legend;
    // Its markup as last set, so the frequent score-driven rebuilds do not re-lay it out.
    std::string m_plot_legend_text;
    EvalPlotWidget m_eval_plot;

    // One dispatcher for all workers; each result is read from its run's own mutex.
    Glib::Dispatcher m_eval_dispatcher;

    // Plies since the position was loaded: the plot's x axis.
    int m_ply = 0;
};
