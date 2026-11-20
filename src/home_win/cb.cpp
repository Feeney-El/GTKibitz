#include "cb.h"
#include <iostream>
#include <sstream>
#include <chrono>
#include <gtk/gtk.h>
#include <gtkmm.h>
#include "chess_logic_rs.h"

namespace {
constexpr unsigned int kClockTickMs = 100;
constexpr int64_t kLowTimeMs = 10000;

int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

Side side_to_move_in(const std::string& fen) {
    const size_t space = fen.find(' ');
    return (space != std::string::npos && space + 1 < fen.size() && fen[space + 1] == 'b')
               ? Side::Black : Side::White;
}

void paint_clock(Gtk::Label& label, const std::string& name, int64_t ms, bool active, bool low) {
    label.set_text(name + "  " + format_clock_time(ms));
    label.remove_css_class("play-clock-active");
    label.remove_css_class("play-clock-low");
    if (active) label.add_css_class("play-clock-active");
    if (low) label.add_css_class("play-clock-low");
}
} // namespace

ChessboardTab::ChessboardTab() 
: Gtk::Paned(Gtk::Orientation::HORIZONTAL) // Main split: Board on Left, History on Right
{
    set_margin(10);
    set_wide_handle(true);
    
    // -------------------------------------------------------------
    // 1. Action Buttons Setup (Flip, Undo, Hint)
    // -------------------------------------------------------------
    m_flip_icon.set("static/button/swap_vert_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_flip_icon.set_pixel_size(20);
    m_flip_button.set_child(m_flip_icon);
    m_flip_button.set_tooltip_text("Flip the board");
    m_flip_button.set_margin(2);
    m_flip_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_flip_button_clicked));
    
    m_goback_icon.set("static/button/undo_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_goback_icon.set_pixel_size(20);
    m_goback_button.set_child(m_goback_icon);
    m_goback_button.set_tooltip_markup("Back to last move");
    m_goback_button.set_halign(Gtk::Align::CENTER);
    m_goback_button.set_valign(Gtk::Align::CENTER);
    
    m_hint_icon.set("static/button/lightbulb_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_hint_icon.set_pixel_size(20);
    m_hint_button.set_child(m_hint_icon);
    m_hint_button.set_tooltip_markup("Hint");
    m_hint_button.set_halign(Gtk::Align::CENTER);
    m_hint_button.set_valign(Gtk::Align::CENTER);
    
    m_button_box.append(m_flip_button);
    m_button_box.append(m_goback_button);
    m_button_box.append(m_hint_button);
    m_button_box.set_halign(Gtk::Align::CENTER);
    m_button_box.set_valign(Gtk::Align::CENTER);
    m_button_box.set_size_request(-1, 25);
    m_button_box.set_vexpand(false);
    
    // -------------------------------------------------------------
    // 2. Player Setup — both colours use the same card widget, so the two
    //    panels cannot drift apart in layout or in the fields they offer.
    // -------------------------------------------------------------
    m_white_card.signal_type_changed().connect(
        sigc::mem_fun(*this, &ChessboardTab::sync_player_types));
    m_black_card.signal_type_changed().connect(
        sigc::mem_fun(*this, &ChessboardTab::sync_player_types));

    // -------------------------------------------------------------
    // 3. Assemble Functional and Setup Region
    // -------------------------------------------------------------
    m_white_card.set_hexpand(true);
    m_black_card.set_hexpand(true);
    setup_region.append(m_white_card);
    setup_region.append(m_black_card);
    setup_region.set_homogeneous(true);

    functional_region.append(m_game_status);
    m_game_status.set_visible(false);
    functional_region.append(m_button_box);
    functional_region.append(setup_region);
    functional_region.set_vexpand(false);
    
    // Assemble Left Column: Chessboard on top, controls below
    m_board_column.append(m_black_clock);
    m_board_column.append(m_board);
    m_board_column.append(m_white_clock);
    m_black_clock.set_halign(Gtk::Align::CENTER);
    m_white_clock.set_halign(Gtk::Align::CENTER);
    m_inner_vertical_pane.set_start_child(m_board_column);
    m_inner_vertical_pane.set_end_child(functional_region);
    m_inner_vertical_pane.set_resize_start_child(true);
    m_inner_vertical_pane.set_shrink_start_child(false);
    
    // -------------------------------------------------------------
    // 5. Right Column: the scorebook
    // -------------------------------------------------------------
    m_moves.set_vexpand(true);
    m_moves.set_size_request(190, 100);

    // The first move's SAN is rendered against the starting position.
    m_history_fen = m_board.get_fen();

    // Set children for the main ChessboardTab Paned
    set_start_child(m_inner_vertical_pane);
    set_resize_start_child(true);
    set_shrink_start_child(false);
    
    set_end_child(m_moves);
    set_resize_end_child(false);
    set_shrink_end_child(false);
    
    // -------------------------------------------------------------
    // 6. Connect Board Signals & Engine
    // -------------------------------------------------------------
    // Listen to moves played on the board widget
    m_board.signal_move_played().connect(
        sigc::mem_fun(*this, &ChessboardTab::on_player_move_played)
    );
    
    m_engine_dispatcher.connect(
        sigc::mem_fun(*this, &ChessboardTab::on_engine_calculation_finished)
    );
    
    if (auto display = Gdk::Display::get_default()) {
        auto css = Gtk::CssProvider::create();
        css->load_from_data(
            ".play-clock { font-size: 18px; font-weight: 600; padding: 4px 12px; border-radius: 6px; background: #e6e6e6; color: #333333; }"
            ".play-clock-active { background: #1a7f37; color: #ffffff; }"
            ".play-clock-low { background: #c01c28; color: #ffffff; }"
        );
        Gtk::StyleContext::add_provider_for_display(
            display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    m_black_clock.add_css_class("play-clock");
    m_white_clock.add_css_class("play-clock");
    m_game_status.add_css_class("play-clock-low");
    m_game_status.set_margin(4);

    sync_clock_settings();
    m_clock_timer = Glib::signal_timeout().connect(
        sigc::mem_fun(*this, &ChessboardTab::tick_clocks), kClockTickMs);

    start_engine();
    sync_player_types();
}

void ChessboardTab::on_flip_button_clicked() {
    m_board.flip_board();
    update_clock_layout();
}

void ChessboardTab::on_player_move_played(const std::string& uci_move) {
    record_move(uci_move);
    
    // Check if the engine should play next
    bool white_to_move = is_white_turn();
    if ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine)) {
        trigger_engine_move();
    }
}

// The single path every move takes, whoever played it: record the UCI move, put its
// SAN in the table, and carry the position forward for the next one.
void ChessboardTab::record_move(const std::string& uci_move) {
    const Side mover = side_to_move_in(m_history_fen);
    if (uci_move_list.empty()) sync_clock_settings();
    uci_move_list.push_back(uci_move);

    m_clock.on_move(mover, now_ms());
    if (m_clock.started()) {
        m_white_card.set_locked(true);
        m_black_card.set_locked(true);
    }
    end_game_if_over();

    char san[64] = {0};
    const int32_t rc = san_from_fen_and_uci(m_history_fen.c_str(), uci_move.c_str(),
                                            san, sizeof(san));
    // A move that cannot be rendered still gets a row, as UCI: a silently missing
    // row would corrupt the scorebook.
    m_moves.append_move(rc == 0 ? std::string(san) : uci_move);

    m_history_fen = m_board.get_fen();
}

bool ChessboardTab::is_white_turn() const {
    std::string fen = m_board.get_fen();
    size_t first_space = fen.find(' ');
    if (first_space != std::string::npos && first_space + 1 < fen.length()) {
        return fen[first_space + 1] == 'w';
    }
    return true;
}

// A side's clock comes from its own card when it is human, and from the other card when it is
// the engine (an engine card has no time control of its own). Engine against engine has none.
ClockSetting ChessboardTab::clock_setting_for(Side side) const {
    const PlayerCard& own = side == Side::White ? m_white_card : m_black_card;
    const PlayerCard& other = side == Side::White ? m_black_card : m_white_card;
    const PlayerCard& source = own.is_engine() ? other : own;
    if (source.is_engine()) return {};
    return ClockSetting{true, source.initial_minutes() * 60000LL, source.increment_seconds() * 1000LL};
}

// Before the first move the cards may still change, so the clocks follow them. Once a move is
// made the settings are fixed, and the cards are locked when the clocks start.
void ChessboardTab::sync_clock_settings() {
    const ClockSetting white = clock_setting_for(Side::White);
    const ClockSetting black = clock_setting_for(Side::Black);
    m_clock_enabled = white.enabled && black.enabled;
    m_clock.reset(m_clock_enabled, white, black);
    m_white_clock.set_visible(m_clock_enabled);
    m_black_clock.set_visible(m_clock_enabled);
}

bool ChessboardTab::tick_clocks() {
    if (uci_move_list.empty()) sync_clock_settings();
    m_clock.tick(now_ms());
    end_game_if_over();
    update_clock_labels();
    return true;
}

void ChessboardTab::update_clock_labels() {
    if (!m_clock_enabled) return;
    const int64_t now = now_ms();
    const bool live = m_clock.started() && !m_clock.over();
    const bool white_running = live && m_clock.running() == Side::White;
    const bool black_running = live && m_clock.running() == Side::Black;
    const int64_t white_ms = m_clock.remaining_ms(Side::White, now);
    const int64_t black_ms = m_clock.remaining_ms(Side::Black, now);
    const bool started = m_clock.started();
    paint_clock(m_white_clock, "White", white_ms, white_running, started && white_ms < kLowTimeMs);
    paint_clock(m_black_clock, "Black", black_ms, black_running, started && black_ms < kLowTimeMs);
}

// The strip above the board is always the opponent's: the board is flipped, the strips swap.
void ChessboardTab::update_clock_layout() {
    m_board_column.remove(m_black_clock);
    m_board_column.remove(m_board);
    m_board_column.remove(m_white_clock);
    if (m_board.is_flipped()) {
        m_board_column.append(m_white_clock);
        m_board_column.append(m_board);
        m_board_column.append(m_black_clock);
    } else {
        m_board_column.append(m_black_clock);
        m_board_column.append(m_board);
        m_board_column.append(m_white_clock);
    }
}

void ChessboardTab::end_game_if_over() {
    if (!m_clock.over() || m_game_over_shown) return;
    m_game_over_shown = true;
    m_board.set_input_enabled(false);
    m_game_status.set_text(std::string(m_clock.loser() == Side::White ? "White" : "Black") +
                           " loses on time");
    m_game_status.set_visible(true);
}

void ChessboardTab::sync_player_types() {
    white_is_engine = m_white_card.is_engine();
    black_is_engine = m_black_card.is_engine();
    
    bool white_to_move = is_white_turn();
    if ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine)) {
        if (!m_engine_thread.joinable()) {
            std::cout << "Kicking off engine move..." << std::endl;
            trigger_engine_move();
        }
    }
    
    std::cout << "Sync: WhiteEng=" << white_is_engine << " BlackEng=" << black_is_engine << std::endl;
}

void ChessboardTab::start_engine() {
    #ifdef _WIN32
    const char* path = "C:/Users/wangt/Documents/engine/Raphael-4.2.0-Windows-avx2.exe";
    #elif defined(__APPLE__)
    // Maia 1100 is not a standalone binary: it is Lc0 running the Maia 1100
    // weights (maia-1100.pb.gz, next to the lc0 binary in the same folder).
    const char* path = "/Users/tao/Documents/lc0/build/release/lc0";
    #else
    const char* path = "/home/wt/Documents/patricia-v3/patricia_v3";
    #endif
    
    m_engine = chess_engine_launch(path);
    if (m_engine) {
        chess_engine_send(m_engine, "uci");
        #if defined(__APPLE__)
        // Lc0 has no UCI_LimitStrength/UCI_Elo (it errors "Unknown option" on
        // them): Maia 1100's strength is baked into the weights file itself.
        chess_engine_send(m_engine, "setoption name WeightsFile value /Users/tao/Documents/lc0/build/release/maia-1100.pb.gz");
        #else
        chess_engine_send(m_engine, "setoption name UCI_LimitStrength value true");
        chess_engine_send(m_engine, "setoption name UCI_Elo value 601");
        #endif
        chess_engine_send(m_engine, "ucinewgame");
        chess_engine_send(m_engine, "isready");
    } else {
        std::cerr << "Failed to launch chess engine at: " << path << std::endl;
    }
}

void ChessboardTab::run_engine_calculation() {
    if (!m_engine) return;
    
    std::string pos_cmd = "position fen " + m_board.get_fen();
    chess_engine_send(m_engine, pos_cmd.c_str());
    
    #if defined(__APPLE__)
    // Maia predicts human moves from its policy network: searching deeper
    // makes Lc0 stronger than 1100 (and slow: "go depth 15" takes 25s+).
    // A single node returns the raw policy move, i.e. the 1100-level move.
    // The Depth spin box therefore has no effect on macOS for now.
    std::string go_cmd = "go nodes 1";
    #else
    // Deferred wiring: the engine still reads the black card's search depth,
    // exactly as it read the old black spin box. Per-side engine options are the
    // follow-up described in src/home_win/PLAY_TAB_SPEC.md.
    int depth = m_black_card.depth();
    std::string go_cmd = "go depth " + std::to_string(depth);
    #endif
    chess_engine_send(m_engine, go_cmd.c_str());
    
    char* raw_move = chess_engine_read_until(m_engine, "bestmove");
    if (raw_move) {
        std::lock_guard<std::mutex> lock(m_engine_mutex);
        m_engine_best_move = extract_move_from_bestmove(raw_move);
        chess_engine_free_string(raw_move);
    }
    
    m_engine_dispatcher.emit();
}

void ChessboardTab::on_engine_calculation_finished() {
    if (m_engine_thread.joinable()) {
        m_engine_thread.join();
    }
    
    std::string move_to_play;
    {
        std::lock_guard<std::mutex> lock(m_engine_mutex);
        move_to_play = m_engine_best_move;
    }
    
    // The engine's move is discarded if its side ran out of time while it was thinking.
    if (!move_to_play.empty() && !m_clock.over()) {
        // Execute the engine move on the board widget
        if (m_board.play_move(move_to_play)) {
            record_move(move_to_play);
            
            // If it is STILL the engine's turn (e.g. Engine vs Engine), trigger again
            bool white_to_move = is_white_turn();
            if ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine)) {
                trigger_engine_move();
            }
        }
    }
}

void ChessboardTab::trigger_engine_move() {
    if (m_clock.over()) return;
    if (m_engine_thread.joinable()) {
        m_engine_thread.join();
    }
    m_engine_thread = std::thread(&ChessboardTab::run_engine_calculation, this);
}

std::string ChessboardTab::extract_move_from_bestmove(const char* bestmove_line) {
    if (!bestmove_line) return "";
    std::istringstream iss(bestmove_line);
    std::string token, move;
    
    if (!(iss >> token) || token != "bestmove") return "";
    if (iss >> move) return move;
    
    return "";
}

ChessboardTab::~ChessboardTab() {
    m_clock_timer.disconnect();
    if (m_engine_thread.joinable()) {
        m_engine_thread.join();
    }
    if (m_engine) {
        chess_engine_terminate(m_engine);
        chess_engine_destroy(m_engine);
        m_engine = nullptr;
    }
}
