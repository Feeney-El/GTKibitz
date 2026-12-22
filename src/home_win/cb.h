#pragma once

#include <gtkmm/paned.h>
#include <gtkmm/box.h>
#include <gtkmm/frame.h>
#include <gtkmm/button.h>
#include <gtkmm/image.h>
#include <gtkmm/label.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/stringlist.h>
#include <gtkmm/stack.h>
#include <gtkmm/spinbutton.h>
#include <glibmm/dispatcher.h>

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <thread>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "chessboardWidget.h"
#include "src/config/app_config.h"
#include "src/engines/engine_probe.h"
#include "uci_options_dialog.h"

#include <optional>

struct ChessEngine;

// Everything one engine move needs: the engine from Setup, and the side's card settings.
struct PlaySettings {
    EngineEntry entry;
    bool elo_supported = false;
    bool limit_strength = false;
    int elo = 1500;
    bool threads_supported = false;
    int threads = 1;
    bool hash_supported = false;
    int hash_mb = 128;
    bool multipv_supported = false;
    int multipv_max = 1;
    int randomness = 0; // 0 = Off, 1 = Low, 2 = Medium, 3 = High
    int depth = 15;
    SearchLimit limit{SearchLimitMode::Depth, 15};
    std::map<std::string, std::string> uci_options;
    std::vector<std::string> pending_buttons;
};
#include "chess_logic_rs.h"
#include "moveTable.h"
#include "playerCard.h"
#include "game_clock.h"

class ChessboardTab : public Gtk::Paned {
public:
    ChessboardTab();
    virtual ~ChessboardTab();
    
private:
    // UI Callbacks
    void on_flip_button_clicked();
    void on_undo_button_clicked();
    void on_hint_button_clicked();
    void on_play_button_clicked();
    void on_stop_button_clicked();
    void on_restart_button_clicked();
    void update_control_states();
    void on_player_move_played(const std::string& uci_move);
    void record_move(const std::string& uci_move);
    void sync_player_types();
    bool is_white_turn() const;

    // Player clocks
    ClockSetting clock_setting_for(Side side) const;
    void sync_clock_settings();
    bool tick_clocks();
    void update_clock_labels();
    void update_clock_visibility();
    void update_clock_layout();
    void end_game_if_over();
    void check_game_end();
    
    // Engine Callbacks & Worker
    void refresh_engine_choices();
    void on_engine_choice_changed(bool white);
    void on_engine_settings_changed(bool white);
    void on_uci_options_requested(bool white);
    void update_card_engine_capabilities(bool white);
    void apply_engine_capabilities(bool white, const EngineEntry& entry, const EngineProbe& probe,
                                   bool preserve_existing = false);
    void on_option_probe_finished();
    std::optional<EngineEntry> selected_engine(bool white) const;
    PlaySettings play_settings_for(bool white, const EngineEntry& entry);
    ChessEngine* ensure_side_engine(int side, const PlaySettings& setup);
    void release_side_engine(int side);
    bool send_to_side_engine(int side, const char* command);
    void stop_engine_thread(bool force_kill = false);
    void trigger_engine_move();
    void run_engine_calculation(bool white, PlaySettings setup, unsigned long generation,
                                std::string position_cmd);
    void on_engine_calculation_finished();
    void run_hint_calculation(bool white, PlaySettings setup, unsigned long generation,
                              std::string position_cmd);
    void on_hint_calculation_finished();
    void cancel_hint_search(bool force_kill = false);
    std::string extract_move_from_bestmove(const char* bestmove_line);
    
    // --- Embedded Reusable Chessboard ---
    ChessboardWidget m_board;
    
    // Layout Panes & Containers
    Gtk::Paned m_inner_vertical_pane{Gtk::Orientation::VERTICAL};
    Gtk::Box functional_region{Gtk::Orientation::VERTICAL, 8};
    Gtk::Box setup_region{Gtk::Orientation::HORIZONTAL, 12};
    Gtk::Box m_button_box{Gtk::Orientation::HORIZONTAL, 5};

    // Clocks: a strip above and below the board, and a status line for a time-out.
    GameClock m_clock;
    bool m_clock_enabled = false;
    // The clock strips stay out of the layout until Play starts the game (and stay visible after
    // Stop so the remaining time can be read). Restart clears this again.
    bool m_clocks_shown = false;
    bool m_game_over_shown = false;
    // Checkmate or draw (stalemate, threefold repetition, fifty-move rule, insufficient material).
    // Nothing is played after it.
    bool m_game_finished = false;
    Gtk::Box m_board_column{Gtk::Orientation::VERTICAL, 4};
    Gtk::Label m_black_clock;
    Gtk::Label m_white_clock;
    Gtk::Label m_game_status;
    sigc::connection m_clock_timer;
    
    // Action Buttons
    Gtk::Button m_flip_button;
    Gtk::Image  m_flip_icon;
    Gtk::Button m_goback_button;
    Gtk::Image  m_goback_icon;
    Gtk::Button m_hint_button;
    Gtk::Image  m_hint_icon;
    Gtk::Button m_play_button;
    Gtk::Image  m_play_icon;
    Gtk::Button m_stop_button;
    Gtk::Image  m_stop_icon;
    Gtk::Button m_restart_button;
    Gtk::Image  m_restart_icon;
    
    // Player Setup — two instances of the same card, so both sides are identical.
    // White sits on the left to match the usual reading order of a scoreboard.
    PlayerCard m_white_card{"White", true};
    PlayerCard m_black_card{"Black", false};
    
    // Move history: the record of played UCI moves, and the table that renders them.
    MoveTable m_moves;
    std::vector<std::string> uci_move_list;
    // The position before the move that is being recorded next — SAN depends on it,
    // and the board has already advanced by the time a move is announced.
    std::string m_history_fen;
    
    // Game & Engine State
    bool black_is_engine = false;
    bool white_is_engine = false;
    // False until Play is pressed (and again after Stop/Restart). No engine search or clock runs
    // while this is false, so the game always begins from the position currently on the board.
    bool m_game_started = false;
    
    std::thread m_engine_thread;
    
    // One engine process per engine side (0 = White, 1 = Black), started on its first move.
    // A slot is read and cleared by the UI thread as well as the engine thread, so every
    // access to a slot holds m_side_engine_mutex. An engine is destroyed only after it has
    // been cleared from its slot, so a slot never refers to a destroyed engine.
    std::atomic<ChessEngine*> m_side_engine[2] = {nullptr, nullptr};
    std::mutex m_side_engine_mutex;
    std::string m_side_engine_name[2];
    std::string m_card_engine_name[2];
    std::vector<UciOption> m_side_option_defs[2];
    std::map<std::string, std::string> m_side_applied_options[2];
    std::vector<std::string> m_side_pending_buttons[2];
    UciOptionsDialog m_uci_dialog;

    // Async UCI option probing used to show/hide each card's UCI-backed controls (Limit Elo,
    // Threads, Hash MB) and bind their min/max ranges to the selected engine's declared bounds.
    struct OptionProbeBridge {
        std::mutex mutex;
        bool alive = true;
        Glib::Dispatcher* dispatcher = nullptr;
        std::vector<std::pair<std::string, EngineProbe>> completed;
    };
    std::shared_ptr<OptionProbeBridge> m_probe_bridge;
    Glib::Dispatcher m_probe_dispatcher;
    std::map<std::string, EngineProbe> m_option_probe_cache;
    std::set<std::string> m_probes_in_flight;
    std::string m_card_probed_path[2];

    // Set while the search thread exists, cleared by the thread as it returns. Lets the
    // destructor wait for the thread without joining a thread that is blocked on an engine.
    std::atomic<bool> m_engine_busy{false};
    // Set when the tab is being destroyed: no new search may start.
    std::atomic<bool> m_shutting_down{false};

    std::mutex m_engine_mutex;
    std::string m_engine_best_move;
    std::string m_engine_error;

    // A search that is superseded (depth/threads/hash changed, engine changed, or the
    // side stopped being an engine) is cancelled with "stop" and its bestmove is
    // discarded. The generation counter identifies which search produced a result.
    unsigned long m_engine_generation = 0;
    unsigned long m_engine_result_generation = 0;
    bool m_engine_search_white = true;
    bool m_engine_cancel_sent = false;

    Glib::Dispatcher m_engine_dispatcher;

    // Hint search. It reuses the side engine slot but has its own worker and generation so a
    // hint result can never be played as a game move, and a position change discards it.
    std::thread m_hint_thread;
    std::atomic<bool> m_hint_busy{false};
    std::mutex m_hint_mutex;
    std::string m_hint_best_move;
    std::string m_hint_error;
    unsigned long m_hint_generation = 0;
    unsigned long m_hint_result_generation = 0;
    bool m_hint_search_white = true;
    Glib::Dispatcher m_hint_dispatcher;
};
