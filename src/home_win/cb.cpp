#include "cb.h"
#include <iostream>
#include <sstream>
#include "chess_logic_rs.h"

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

    functional_region.append(m_button_box);
    functional_region.append(setup_region);
    functional_region.set_vexpand(false);
    
    // Assemble Left Column: Chessboard on top, controls below
    m_inner_vertical_pane.set_start_child(m_board);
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
    
    start_engine();
    sync_player_types();
}

void ChessboardTab::on_flip_button_clicked() {
    m_board.flip_board();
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
    uci_move_list.push_back(uci_move);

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
    
    if (!move_to_play.empty()) {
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
    if (m_engine_thread.joinable()) {
        m_engine_thread.join();
    }
    if (m_engine) {
        chess_engine_terminate(m_engine);
        chess_engine_destroy(m_engine);
        m_engine = nullptr;
    }
}
