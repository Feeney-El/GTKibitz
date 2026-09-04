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
    // 2. Black Player Settings (Engine vs Human)
    // -------------------------------------------------------------
    m_black_role.set_text("Black Player:");
    m_string_list = Gtk::StringList::create({"engine", "human"});
    m_drop_down.set_model(m_string_list);
    m_drop_down.set_selected(1); // Default to human
    
    m_black_setup_grid.attach(m_black_role, 0, 0);
    m_black_setup_grid.attach(m_drop_down, 0, 1);
    
    // Engine settings
    auto label_depth = Gtk::make_managed<Gtk::Label>("Depth:");
    m_black_depth_spin.set_range(1, 30);
    m_black_depth_spin.set_value(15);
    m_black_depth_spin.set_increments(1, 5);
    
    auto label_hash = Gtk::make_managed<Gtk::Label>("Hash (MB):");
    m_black_hash_spin.set_range(16, 2048);
    m_black_hash_spin.set_value(128);
    m_black_hash_spin.set_increments(1, 5);
    
    m_black_engine_box.append(*label_depth);
    m_black_engine_box.append(m_black_depth_spin);
    m_black_engine_box.append(*label_hash);
    m_black_engine_box.append(m_black_hash_spin);
    
    // Human settings
    auto label_limit = Gtk::make_managed<Gtk::Label>("Time Limit (sec):");
    m_black_limit_spin.set_range(1, 3600);
    m_black_limit_spin.set_value(60);
    m_black_time_spin.set_increments(1, 5);
    
    m_black_human_box.append(*label_limit);
    m_black_human_box.append(m_black_limit_spin);
    
    m_black_stack_engine_or_human.add(m_black_engine_box, "engine");
    m_black_stack_engine_or_human.add(m_black_human_box, "human");
    m_black_setup_grid.attach(m_black_stack_engine_or_human, 0, 2, 2, 1);
    
    m_drop_down.property_selected().signal_changed().connect(
        sigc::mem_fun(*this, &ChessboardTab::sync_player_types)
    );
    
    // -------------------------------------------------------------
    // 3. White Player Settings
    // -------------------------------------------------------------
    m_white_role.set_text("White Player:");
    m_string_list_white = Gtk::StringList::create({"engine", "human"});
    m_drop_down_white.set_model(m_string_list_white);
    m_drop_down_white.set_selected(1); // Default to human
    
    m_white_setup_grid.attach(m_white_role, 0, 0);
    m_white_setup_grid.attach(m_drop_down_white, 1, 0);
    
    m_drop_down_white.property_selected().signal_changed().connect(
        sigc::mem_fun(*this, &ChessboardTab::sync_player_types)
    );
    
    // -------------------------------------------------------------
    // 4. Assemble Functional and Setup Region
    // -------------------------------------------------------------
    setup_region.set_start_child(m_black_setup_grid);
    setup_region.set_end_child(m_white_setup_grid);
    
    functional_region.set_start_child(m_button_box);
    functional_region.set_end_child(setup_region);
    functional_region.set_vexpand(false);
    functional_region.set_size_request(-1, 100);
    
    // Assemble Left Column: Chessboard on top, controls below
    m_inner_vertical_pane.set_start_child(m_board);
    m_inner_vertical_pane.set_end_child(functional_region);
    m_inner_vertical_pane.set_resize_start_child(true);
    m_inner_vertical_pane.set_shrink_start_child(false);
    
    // -------------------------------------------------------------
    // 5. Right Column: Move History Grid
    // -------------------------------------------------------------
    m_grid.set_row_spacing(8);
    m_grid.set_column_spacing(12);
    
    for (int i = 1; i <= 50; ++i) {
        auto number_label = Gtk::make_managed<Gtk::Label>(std::to_string(i) + ".");
        auto white_label  = Gtk::make_managed<Gtk::Label>("");
        auto black_label  = Gtk::make_managed<Gtk::Label>("");
        
        number_label->set_halign(Gtk::Align::START);
        white_label->set_halign(Gtk::Align::START);
        black_label->set_halign(Gtk::Align::START);
        
        m_grid.attach(*number_label, 0, i - 1);
        m_grid.attach(*white_label,  1, i - 1);
        m_grid.attach(*black_label,  2, i - 1);
    }
    
    m_scrolled_window.set_child(m_grid);
    m_scrolled_window.set_vexpand(true);
    m_scrolled_window.set_hexpand(false);
    m_scrolled_window.set_size_request(140, 100);
    m_scrolled_window.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    
    // Set children for the main ChessboardTab Paned
    set_start_child(m_inner_vertical_pane);
    set_resize_start_child(true);
    set_shrink_start_child(false);
    
    set_end_child(m_scrolled_window);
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
    uci_move_list.push_back(uci_move);
    
    // Check if the engine should play next
    bool white_to_move = is_white_turn();
    if ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine)) {
        trigger_engine_move();
    }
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
    guint black_idx = m_drop_down.get_selected();
    black_is_engine = (black_idx == 0);
    
    guint white_idx = m_drop_down_white.get_selected();
    white_is_engine = (white_idx == 0);
    
    if (black_is_engine) {
        m_black_stack_engine_or_human.set_visible_child("engine");
    } else {
        m_black_stack_engine_or_human.set_visible_child("human");
    }
    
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
    const char* path = "C:/Users/Lenovo/Documents/engine/Raphael-4.2.0-Windows-avx2.exe";
    #elif defined(__APPLE__)
    const char* path = "/Users/tao/Documents/Patricia-5/engine/patricia";
    #else
    const char* path = "/home/wt/Documents/patricia-v3/patricia_v3";
    #endif
    
    m_engine = chess_engine_launch(path);
    if (m_engine) {
        chess_engine_send(m_engine, "uci");
        chess_engine_send(m_engine, "setoption name UCI_LimitStrength value true");
        chess_engine_send(m_engine, "setoption name UCI_Elo value 601");
        chess_engine_send(m_engine, "ucinewgame");
        chess_engine_send(m_engine, "isready");
    }
}

void ChessboardTab::run_engine_calculation() {
    if (!m_engine) return;
    
    std::string pos_cmd = "position fen " + m_board.get_fen();
    chess_engine_send(m_engine, pos_cmd.c_str());
    
    int depth = m_black_depth_spin.get_value_as_int();
    std::string go_cmd = "go depth " + std::to_string(depth);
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
            uci_move_list.push_back(move_to_play);
            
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
