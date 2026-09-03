#include "cb.h"
#include "chess_logic_rs.h"
#include <algorithm>
#include <gdkmm/pixbuf.h>
#include <gdkmm/texture.h>
#include <gtkmm/enums.h>
#include <gtkmm/stringlist.h>
#include <iostream>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>
#include <cmath> // For std::abs

ChessboardTab::ChessboardTab() 
    : Gtk::Paned(Gtk::Orientation::VERTICAL) // Inherit from Gtk::Paned instead of Gtk::Box
{
    
    set_margin(10);
    set_wide_handle(true); // Makes the divider line easier to grab and drag
	
    try {
        m_board_surface = Cairo::ImageSurface::create_from_png("static/board/wood4.png");
    } catch (const Glib::Error& ex) {
        std::cerr << "Failed to load image!" << std::endl;
    }
    
    m_drawing_area.set_draw_func(sigc::mem_fun(*this, &ChessboardTab::on_draw));

    load_pieces();

    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            m_board_state[r][c] = "";
        }
    }
    
    fen_begin = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    std::vector<uint8_t> board_buffer(128);

    int32_t result = get_board_array(
        fen_begin.c_str(),
        board_buffer.data(),
        board_buffer.size()
    );

    if (result == 0) { 
        for (int row_index = 0; row_index < 8; ++row_index) {
            for (int col_index = 0; col_index < 8; ++col_index) {
                size_t idx = (row_index*8+col_index)*2;
                char color_of_piece = static_cast<char>(board_buffer[idx]);
                char role_of_piece = static_cast<char>(board_buffer[idx + 1]);
                m_board_state[row_index][col_index] = std::string{color_of_piece, role_of_piece};
            }
        }
    } else {
        std::cerr << "failed with code:  " << result << std::endl;
    }

    m_flip_icon.set("static/button/swap_vert_24dp_000000_FILL0_wght400_GRAD0_opsz24.png"); 
    m_flip_icon.set_pixel_size(20); 

    m_flip_button.set_child(m_flip_icon);
    m_flip_button.set_tooltip_text("Flip the board");
    // m_flip_button.set_halign(Gtk::Align::CENTER); 
    m_flip_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_flip_button_clicked));

    // Build the vertical column: drawing area on top, flip button below
    // m_board_column.append(m_drawing_area);
    // m_board_column.append(m_flip_button);
    // m_board_column.set_vexpand(true);

    m_goback_icon.set("static/button/undo_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_goback_icon.set_pixel_size(20);
    m_goback_button.set_child(m_goback_icon);
    m_goback_button.set_tooltip_markup("back to last move");
    m_goback_button.set_halign(Gtk::Align::CENTER); 
    m_goback_button.set_valign(Gtk::Align::CENTER); 

    m_hint_icon.set("static/button/lightbulb_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_hint_icon.set_pixel_size(20);
    m_hint_button.set_child(m_hint_icon);
    m_hint_button.set_tooltip_markup("hint");
    m_hint_button.set_halign(Gtk::Align::CENTER); 
    m_hint_button.set_valign(Gtk::Align::CENTER); 


    m_inner_vertical_pane.set_start_child(m_drawing_area);
    m_inner_vertical_pane.set_end_child(functional_region);

    m_flip_button.set_halign(Gtk::Align::CENTER); 
    m_flip_button.set_valign(Gtk::Align::CENTER); 

    m_button_box.append(m_flip_button);
    m_button_box.append(m_goback_button);
    m_button_box.append(m_hint_button);

    // Optional: Center the box itself if you don't want it stretching
    m_button_box.set_halign(Gtk::Align::CENTER);
    m_button_box.set_valign(Gtk::Align::CENTER);

    m_button_box.set_size_request(-1, 20); // Set minimum height to 60px
    m_flip_button.set_margin(2);
    m_button_box.set_vexpand(false);
    functional_region.set_start_child(m_button_box);
    functional_region.set_end_child(setup_region);
    functional_region.set_vexpand(false);


    m_black_role.set_text("Black Player:");
    


    m_black_setup_grid.attach(m_black_role, 0, 0);
    m_black_setup_grid.attach(m_drop_down, 0, 1);

    // 3. Add the box to the setup region (pane)
    setup_region.set_start_child(m_black_setup_grid);

    m_string_list = Gtk::StringList::create({"engine", "human"});

    // m_string_list->append("Spectator");

    m_drop_down.set_model(m_string_list);

    m_drop_down.property_selected().signal_changed().connect([this]() {
        guint selected_index = m_drop_down.get_selected();
        
        Glib::ustring selected_text = m_string_list->get_string(selected_index);
        
        std::cout << "Selected color: " << selected_text << std::endl;
    });
    m_drop_down.set_selected(1);


    m_white_role.set_text("234234");
    m_white_setup_grid.attach(m_white_role, 0, 0);
    m_string_list_white = Gtk::StringList::create( { "engine", "human" });
    m_drop_down_white.set_model(m_string_list_white);

    m_drop_down_white.set_selected(1);


    m_drop_down_white.property_selected().signal_changed().connect([this]() {
    guint selected_index = m_drop_down.get_selected();
    
    Glib::ustring selected_text = m_string_list->get_string(selected_index);
    
    std::cout << "Selected color: " << selected_text << std::endl;
    });
    
    m_white_setup_grid.attach(m_drop_down_white, 1, 0);
    setup_region.set_end_child(m_white_setup_grid);


        // 1. Prepare Engine Box (Black)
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

    // 2. Prepare Human Box (Black)
    auto label_limit = Gtk::make_managed<Gtk::Label>("Time Limit (sec):");
    m_black_limit_spin.set_range(1, 3600);
    m_black_limit_spin.set_value(60);
    m_black_time_spin.set_increments(1, 5);
    
    m_black_human_box.append(*label_limit);
    m_black_human_box.append(m_black_limit_spin);

    // 3. Add to Stack
    // We name the pages to match the selection logic
    m_black_stack_engine_or_human.add(m_black_engine_box, "engine");
    m_black_stack_engine_or_human.add(m_black_human_box, "human");

    // 4. Update the Grid layout
    // m_black_setup_grid.attach(m_black_role, 0, 0);
    // m_black_setup_grid.attach(m_drop_down, 1, 0);
    m_black_setup_grid.attach(m_black_stack_engine_or_human, 0, 2, 2, 1); // Span 2 columns

    // 5. Connect Signal to Switch Stack
    m_drop_down.property_selected().signal_changed().connect([this]() {
        guint idx = m_drop_down.get_selected();
        if (idx == 0) m_black_stack_engine_or_human.set_visible_child("engine");
        else if (idx == 1) m_black_stack_engine_or_human.set_visible_child("human");
    });

    m_drop_down.property_selected().signal_changed().connect([this]() {
        guint idx = m_drop_down.get_selected();
        // Assuming: 0 = engine, 1 = human, 2 = spectator
        black_is_engine = (idx == 0); 
        // If it's a spectator, treat it as "engine" so the user can't move pieces
        std::cout << "black is engine:" << black_is_engine << std::endl;
    });

    m_drop_down_white.property_selected().signal_changed().connect([this]() {
        guint idx = m_drop_down_white.get_selected();
        white_is_engine = (idx == 0);
        std::cout << "white is engine:" << white_is_engine << std::endl;

    });




    // will reconstruct in future, but for now just set the text to "234234" and m_grid
    // Set the left (start) child of the pane
    set_start_child(m_inner_vertical_pane);
    m_inner_vertical_pane.set_resize_start_child(true);   // Expand/shrink when the window is resized
    m_inner_vertical_pane.set_shrink_start_child(false);  // Prevent shrinking below the minimum size request

    std::cout << m_board_state[0][3] << std::endl;
    
    m_grid.set_row_spacing(8);
    m_grid.set_column_spacing(12);
    for (int i = 1; i <= 50; ++i) {
        auto number_label = Gtk::make_managed<Gtk::Label>(std::to_string(i) + ".");
        auto white_label  = Gtk::make_managed<Gtk::Label>("e4");
        auto black_label  = Gtk::make_managed<Gtk::Label>("e5");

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
    
    m_drawing_area.set_hexpand(true);
    m_drawing_area.set_vexpand(true);
    m_drawing_area.set_size_request(300, 300);
    
    m_scrolled_window.set_size_request(120, 100);        
    m_scrolled_window.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    
    // Set the right (end) child of the pane
    set_end_child(m_scrolled_window);
    set_resize_end_child(true);     // Expand/shrink when the window is resized
    set_shrink_end_child(false);    // Prevent shrinking below its set minimum width (220px)

    auto click_gesture = Gtk::GestureClick::create();
    click_gesture->signal_pressed().connect(sigc::mem_fun(*this, &ChessboardTab::mouse_clicked));
    m_drawing_area.add_controller(click_gesture);




    m_drop_down.property_selected().signal_changed().connect([this]() {
        sync_player_types(); 
    });

    m_drop_down_white.property_selected().signal_changed().connect([this]() {
        sync_player_types(); 
    });

    m_engine_dispatcher.connect(sigc::mem_fun(*this, &ChessboardTab::on_engine_calculation_finished));

    start_engine();
    sync_player_types();








}

void ChessboardTab::on_flip_button_clicked() {
    m_is_flipped = !m_is_flipped;
    m_select_row = -1;
    m_select_col = -1;
    m_drawing_area.queue_draw(); 
    std::cout << "Board flipped: " << (m_is_flipped ? "Yes" : "No") << std::endl;
}

std::string ChessboardTab::logical_to_algebraic(int row, int col) const {
    char file_char = 'a' + col;       
    char rank_char = '8' - row;       
    return std::string{file_char, rank_char};
}

std::pair<int, int> ChessboardTab::visual_to_logical(int visual_row, int visual_col) const {
    if (m_is_flipped) {
        return { 7 - visual_row, 7 - visual_col };
    }
    return { visual_row, visual_col };
}

void ChessboardTab::mouse_clicked(int button, int x, int y) {

    bool white_to_move = is_white_turn();
    bool engine_is_thinking = (white_to_move && white_is_engine) || 
                               (!white_to_move && black_is_engine);

    if (engine_is_thinking) {
        std::cout << "Board is frozen: Engine is thinking..." << std::endl;
        return; // EXIT IMMEDIATELY - ignore the click
    }



    int width  = m_drawing_area.get_width();
    int height = m_drawing_area.get_height();

    double scale_x = static_cast<double>(width)  / m_board_surface->get_width();
    double scale_y = static_cast<double>(height) / m_board_surface->get_height();
    double scaled_result = std::min(scale_x, scale_y);

    double top_left_x = (width  - m_board_surface->get_width()  * scaled_result) / 2.0;
    double top_left_y = (height - m_board_surface->get_height() * scaled_result) / 2.0;

    int one_square_length = static_cast<int>(
        std::min(m_board_surface->get_width()  * scale_x,
                 m_board_surface->get_height() * scale_y)) / 8;

    int visual_x = static_cast<int>(std::floor((x - top_left_x) / one_square_length));
    int visual_y = static_cast<int>(std::floor((y - top_left_y) / one_square_length));

    // 1) Off-board click -> clear selection
    if (visual_x < 0 || visual_x > 7 || visual_y < 0 || visual_y > 7) {
        m_select_row = m_select_col = -1;
        m_valid_destinations.clear();
        m_drawing_area.queue_draw();
        return;
    }

    auto [logical_row, logical_col] = visual_to_logical(visual_y, visual_x);

    // 2) Clicked the same square again -> deselect
    if (m_select_row >= 0 && m_select_col >= 0 &&
        logical_row == m_select_row && logical_col == m_select_col) {
        m_select_row = m_select_col = -1;
        m_valid_destinations.clear();
        m_drawing_area.queue_draw();
        return;
    }

    // 3) A piece is selected and the user clicked a DIFFERENT square -> move attempt
    if (m_select_row >= 0 && m_select_col >= 0) {
        std::string from_sq = logical_to_algebraic(m_select_row, m_select_col);
        std::string to_sq   = logical_to_algebraic(logical_row,   logical_col);
        std::string from_piece = m_board_state[m_select_row][m_select_col];

        // Check if the clicked square is actually a legal destination
        bool is_legal = false;
        bool needs_promotion = false;

        for (const auto& move : m_valid_destinations) {
            // For normal moves, move == to_sq (e.g., "e4")
            // For promotions, move starts with to_sq (e.g., "e8q" starts with "e8")
            if (move.substr(0, 2) == to_sq) {
                is_legal = true;
                if (move.length() > 2) {
                    needs_promotion = true;
                }
                break;
            }
        }

        if (!is_legal) {
            // Not a legal move: deselect and stop
            m_select_row = m_select_col = -1;
            m_valid_destinations.clear();
            m_drawing_area.queue_draw();
            return;
        }

        // It is legal. Now check if we need to show the promotion dialog
        std::string uci_move = from_sq + to_sq;
        bool is_pawn = (from_piece.size() == 2 && (from_piece[1] == 'P' || from_piece[1] == 'p'));

        if (is_pawn && needs_promotion) {
            std::string prom = show_prom_alert(); // blocks until user picks
            if (prom.empty()) {
                // User cancelled or closed dialog
                m_select_row = m_select_col = -1;
                m_valid_destinations.clear();
                m_drawing_area.queue_draw();
                return;
            }
            uci_move += prom; // e.g. "e7e8q"
        }

        // Now execute the move
        std::vector<char> next_fen_buffer(256, 0);
        int32_t result = play_move_and_get_fen(
            fen_begin.c_str(),
            uci_move.c_str(),
            next_fen_buffer.data(),
            next_fen_buffer.size()
        );

        if (result == 0) {
            fen_begin = std::string(next_fen_buffer.data());
            update_board_from_fen();
            
            // Trigger the engine if it is now the engine's turn
            bool white_to_move = is_white_turn();
            if ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine)) {
                trigger_engine_move();
            }
            
            uci_move_list.push_back(uci_move);
        } else {
            std::cerr << "Engine rejected " << uci_move << ", code: " << result << std::endl;
        }

        // Clear selection and redraw
        m_select_row = m_select_col = -1;
        m_valid_destinations.clear();
        m_drawing_area.queue_draw();
        return;
    }                   

    // 4) Nothing selected -> select a piece (if square has one)
    if (m_board_state[logical_row][logical_col] != "  ") {
        m_select_row  = logical_row;
        m_select_col  = logical_col;
        m_valid_destinations =
            get_valid_moves(fen_begin, logical_to_algebraic(logical_row, logical_col));

        std::cout << "Selected " << logical_to_algebraic(logical_row, logical_col)
                  << " (" << m_board_state[logical_row][logical_col] << ") -> ";
        for (size_t i = 0; i < m_valid_destinations.size(); ++i) {
            std::cout << m_valid_destinations[i]
                      << (i + 1 < m_valid_destinations.size() ? " " : "\n");
        }
    } else {
        m_select_row = m_select_col = -1;
        m_valid_destinations.clear();
    }

    m_drawing_area.queue_draw();
}


bool ChessboardTab::is_white_turn() const {
    // FEN looks like: "rnbqkbnr/... w KQkq -"
    // The turn is the character after the first space.
    size_t first_space = fen_begin.find(' ');
    if (first_space != std::string::npos && first_space + 1 < fen_begin.length()) {
        return fen_begin[first_space + 1] == 'w';
    }
    return true; // Default
}



std::string ChessboardTab::extract_move_from_bestmove(const char* bestmove_line) {
    if (!bestmove_line) return "";

    std::istringstream iss(bestmove_line);
    std::string token, move;

    // First token should be "bestmove"
    if (!(iss >> token) || token != "bestmove") {
        return "";
    }

    // Second token is the actual move
    if (iss >> move) {
        return move;
    }

    return "";
}




void ChessboardTab::sync_player_types() {
        // 0 = engine, 1 = human
    guint black_idx = m_drop_down.get_selected();
    black_is_engine = (black_idx == 0);

    guint white_idx = m_drop_down_white.get_selected();
    white_is_engine = (white_idx == 0);

    // Update Stack visibility
    if (black_is_engine) 
        m_black_stack_engine_or_human.set_visible_child("engine");
    else 
        m_black_stack_engine_or_human.set_visible_child("human");

    // NEW logic: Kick off the engine if it's the current player's turn
    bool white_to_move = is_white_turn();
    
    if ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine)) {
        // Only trigger if a calculation isn't already running
        if (!m_engine_thread.joinable()) {
            std::cout << "Kicking off engine move..." << std::endl;
            trigger_engine_move();
        }
    }

    std::cout << "Sync: WhiteEng=" << white_is_engine << " BlackEng=" << black_is_engine << std::endl;
}

void ChessboardTab::load_pieces() {
    std::vector<std::string> names = {"wP", "wR", "wN", "wB", "wQ", "wK", "bP", "bR", "bN", "bB", "bQ", "bK"};
    
    for (const auto& name : names) {
        std::string path = "static/piece/fresca/" + name + ".svg";
        try {


            auto pixbuf = Gdk::Pixbuf::create_from_file(path, 512,512, true);
            auto texture = Gdk::Texture::create_for_pixbuf(pixbuf);
            int w = texture->get_width();
            int h = texture->get_height();

            // 2. Store the crisp 512x512 surface
            auto surface = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, w, h);
            texture->download(surface->get_data(), surface->get_stride());
            surface->mark_dirty();

            m_pieces[name] = surface;
        } catch (const std::exception& e) {
            std::cerr << "Failed to load piece asset: " << path << " -> " << e.what() << std::endl;
        }
    }
}

void ChessboardTab::update_board_from_fen() {
    std::vector<uint8_t> board_buffer(128);

    int32_t result = get_board_array(
        fen_begin.c_str(),
        board_buffer.data(),
        board_buffer.size()
    );

    if (result == 0) { 
        for (int row_index = 0; row_index < 8; ++row_index) {
            for (int col_index = 0; col_index < 8; ++col_index) {
                size_t idx = (row_index * 8 + col_index) * 2;
                char color_of_piece = static_cast<char>(board_buffer[idx]);
                char role_of_piece = static_cast<char>(board_buffer[idx + 1]);
                m_board_state[row_index][col_index] = std::string{color_of_piece, role_of_piece};
            }
        }
    } else {
        std::cerr << "Failed to update board from FEN, code: " << result << std::endl;
    }
}

bool ChessboardTab::a_valid_move_struct(const std::string& fen, const MoveEvent& move_pairs) {
    std::vector<std::string> destination_tmp = get_valid_moves(fen, move_pairs.from_square);
    if (std::find(destination_tmp.begin(), destination_tmp.end(), move_pairs.to_square) != destination_tmp.end()) {
        return true;
    } else {
        std::cout << "The element is NOT in the vector.\n";
        return false;
    }
}


std::string ChessboardTab::show_prom_alert() {
    std::string chosen;

    m_alert_window = std::make_shared<Gtk::Window>();
    m_alert_window->set_title("Pawn Promotion");
    m_alert_window->set_default_size(320, 100);
    m_alert_window->set_modal(true);

    if (auto parent = dynamic_cast<Gtk::Window*>(this->get_root())) {
        m_alert_window->set_transient_for(*parent);
    }

    auto main_box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 15);
    auto btn_box  = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
    auto label    = Gtk::make_managed<Gtk::Label>("Promote pawn to:");

    main_box->set_margin(15);
    btn_box->set_halign(Gtk::Align::CENTER);
    main_box->append(*label);
    main_box->append(*btn_box);

    const std::vector<std::pair<std::string, std::string>> options = {
        {"Queen", "q"}, {"Rook", "r"}, {"Bishop", "b"}, {"Knight", "n"}
    };

    auto loop = Glib::MainLoop::create();

    for (const auto& [name, code] : options) {
        auto btn = Gtk::make_managed<Gtk::Button>(name);
        btn->signal_clicked().connect([this, &chosen, code, loop]() {
            chosen = code;
            m_alert_window->hide();
            loop->quit();
        });
        btn_box->append(*btn);
    }

    m_alert_window->set_child(*main_box);
    m_alert_window->show();

    loop->run();
    m_alert_window->hide();

    std::cout << "chosen in alert is: "<< chosen << std::endl;
    return chosen;   // empty string == user closed without picking
}


bool ChessboardTab::is_a_promotion_pawn(std::vector<std::string> pawn_valid_moves) {
    for (const std::string& move : pawn_valid_moves) {
        // Since we chopped off the first 2 chars earlier, 
        // a promotion looks like "e8q" (length 3) instead of "e7e8q" (length 5)
        if (move.length() == 3) {
            std::cout << "Promotion detected: " << move << std::endl;
            return true; // We found a promotion, stop looking and return true!
        }
    }
    
    // If we checked every move and none were length 3, it's not a promotion
    return false;
}


std::vector<std::string> ChessboardTab::get_valid_moves(const std::string& fen, const std::string& from_square) {
    // 1. Check if the FEN is empty
    // std::cout << "[DEBUG] FEN passed to C++: '" << fen << "'" << std::endl;

    std::vector<char> buffer(4096, 0); 
    // generate_valid_move is rust function
    int32_t result = generate_valid_move(fen.c_str(), buffer.data(), buffer.size());
    
    // 2. Check the code returned by Rust
    // std::cout << "[DEBUG] Rust returned code: " << result << std::endl;
    
    std::vector<std::string> destinations;
    
    if (result == 0) {
        // 3. Check the exact string in the buffer
        // std::cout << "[DEBUG] Raw buffer content: '" << buffer.data() << "'" << std::endl;

        std::string moves_str(buffer.data());
        std::istringstream iss(moves_str);
        std::string mv;
        
        // std::cout << "Valid moves for " << from_square << ": ";
        bool has_moves = false;
        while (iss >> mv) {

            if (mv.size() >= 4 && mv.substr(0, 2) == from_square) {
                // std::cout << mv << " ";
                has_moves = true;
                // destinations.push_back(mv.substr(2, 2));
                // In C++, if you don't provide a length to .substr(), it automatically extracts everything until the end of the string. 
                destinations.push_back(mv.substr(2));
                
            }
        }
        
        if (!has_moves) {
            std::cout << "none";
        }
        std::cout << std::endl;
        
    } else {
        std::cerr << "Failed to generate valid moves, code: " << result << std::endl;
    }
    destinations.erase(std::unique(destinations.begin(), destinations.end()), destinations.end());
    return destinations;
}


std::pair<int, int> ChessboardTab::algebraic_to_logical(const std::string& sq) const {
    if (sq.size() < 2) return {-1, -1};
    int col = sq[0] - 'a';
    int row = '8' - sq[1];
    return {row, col};
}





void ChessboardTab::start_engine() {
    // Replace with your actual path!
    #ifdef _WIN32
    const char* path = "C:/Users/Lenovo/Documents/engine/Raphael-4.2.0-Windows-avx2.exe";
    #elif defined(__APPLE__)
        const char* path = "/Users/tao/Documents/Patricia-5/engine/patricia";
    #else
        // Default to Linux/Unix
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

// 2. The Background Worker (Rust calls happen here)
void ChessboardTab::run_engine_calculation() {
    if (!m_engine) return;

    // Send the current board state to Rust
    std::string pos_cmd = "position fen " + fen_begin;
    chess_engine_send(m_engine, pos_cmd.c_str());

    // Tell engine to think (get depth from your SpinButton)
    int depth = m_black_depth_spin.get_value_as_int();
    std::string go_cmd = "go depth " + std::to_string(depth);
    chess_engine_send(m_engine, go_cmd.c_str());

    // This blocks until Rust sees "bestmove"
    char* raw_move = chess_engine_read_until(m_engine, "bestmove");
    
    if (raw_move) {
        std::lock_guard<std::mutex> lock(m_engine_mutex);
        // We use your helper to strip "bestmove " prefix
        m_engine_best_move = extract_move_from_bestmove(raw_move);
        
        // IMPORTANT: Free the memory allocated by CString::into_raw in Rust
        chess_engine_free_string(raw_move);
    }

    // Ping the UI thread that we are done
    m_engine_dispatcher.emit();
}

// 3. The UI Callback (Updates the board)
void ChessboardTab::on_engine_calculation_finished() {
    if (m_engine_thread.joinable()) m_engine_thread.join();

    std::string move_to_play;
    {
        std::lock_guard<std::mutex> lock(m_engine_mutex);
        move_to_play = m_engine_best_move;
    }

    if (!move_to_play.empty()) {
        std::vector<char> buffer(256, 0);
        int32_t result = play_move_and_get_fen(fen_begin.c_str(), move_to_play.c_str(), buffer.data(), buffer.size());
        
        if (result == 0) {
            fen_begin = std::string(buffer.data());
            update_board_from_fen();
            uci_move_list.push_back(move_to_play);
            
            // Check if it's the engine's turn AGAIN (for Engine vs Engine)
            bool white_to_move = is_white_turn();
            if ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine)) {
                trigger_engine_move();
            }
        }
    }
    m_drawing_area.queue_draw();
}



void ChessboardTab::trigger_engine_move() {
    if (m_engine_thread.joinable()) m_engine_thread.join();
    m_engine_thread = std::thread(&ChessboardTab::run_engine_calculation, this);
}




void ChessboardTab::on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) {
    if (width <= 0 || height <= 0 || !m_board_surface) {
        return;
    }

    cr->save();

    double scale_x = static_cast<double>(width) / m_board_surface->get_width();
    double scale_y = static_cast<double>(height) / m_board_surface->get_height();
    double scaled_result = std::min(scale_x, scale_y);
    
    double offset_x = (width - m_board_surface->get_width() * scaled_result) / 2.0;
    double offset_y = (height - m_board_surface->get_height() * scaled_result) / 2.0;

    cr->translate(offset_x, offset_y);
    cr->scale(scaled_result, scaled_result);

    cr->set_source(m_board_surface, 0, 0);
    cr->paint();


    if (!uci_move_list.empty()) {

        std::cout << "green last two square" << uci_move_list.back() << std::endl;

        const std::string& last_move = uci_move_list.back();
        std::string from_sq = last_move.substr(0,2);
        std::string to_sq = last_move.substr(2,2);

        auto [from_r, from_c] = algebraic_to_logical(from_sq);
        auto [to_r, to_c] = algebraic_to_logical(to_sq);

        auto [v_from_r, v_from_c] = visual_to_logical(from_r, from_c);
        auto [v_to_r, v_to_c] = visual_to_logical(to_r, to_c);

        double sq_w = m_board_surface->get_width()/8.0;
        double sq_h = m_board_surface->get_height()/8.0;

        cr -> save();

        cr -> set_source_rgba(0, 0.8, 0.2, 0.3);

        cr-> rectangle(v_from_c*sq_w, v_from_r*sq_h, sq_w, sq_h);

        cr-> fill();

        cr->rectangle(v_to_c * sq_w, v_to_r * sq_h, sq_w, sq_h);
        cr->fill();

        cr->restore();

    }



    if (m_select_row >= 0 && m_select_col >= 0 && m_select_row < 8 && m_select_col < 8) {
        auto [highlight_visual_row, highlight_visual_col] = visual_to_logical(m_select_row, m_select_col);

        cr->save();
        if (m_board_state[m_select_row][m_select_col] != "  ") {
            cr->set_source_rgba(0.0, 1.0, 0.0, 0.2); 
        } else {
            cr->set_source_rgba(0.0, 0.0, 0.0, 0.08);    
        }
        cr->rectangle(highlight_visual_col * (m_board_surface->get_width() / 8.0), 
                    highlight_visual_row * (m_board_surface->get_height() / 8.0), 
                    m_board_surface->get_width() / 8.0, 
                    m_board_surface->get_height() / 8.0);
        cr->fill();
        cr->restore();
    }

    // create a circle in valid destinations
    if (!m_valid_destinations.empty()) {
        cr->save();
        for (const auto& dest : m_valid_destinations) {
            auto [dest_row, dest_col] = algebraic_to_logical(dest);

            if (dest_row >= 0 && dest_row < 8 && dest_col >= 0 && dest_col < 8) {
                auto [v_row, v_col] = visual_to_logical(dest_row, dest_col);
                
                // Determine if the destination square contains a piece (capture)
                std::string dest_piece = m_board_state[dest_row][dest_col];
                bool is_capture = !dest_piece.empty() && dest_piece != "  " && dest_piece != " ";

                if (is_capture) {
                    // 1. Hollow Red Box / Border
                    double sq_width = m_board_surface->get_width() / 8.0;
                    double sq_height = m_board_surface->get_height() / 8.0;
                    double x = v_col * sq_width;
                    double y = v_row * sq_height;

                    double line_width = sq_width * 0.08; // Thickness: 8% of the square width
                    cr->set_line_width(line_width);
                    cr->set_source_rgba(1.0, 0.0, 0.0, 0.35); // Semi-transparent red

                    // Inset the rectangle slightly so the line width is fully visible on-screen
                    cr->rectangle(x + line_width / 2.0, 
                                y + line_width / 2.0, 
                                sq_width - line_width, 
                                sq_height - line_width);
                    cr->stroke(); 

                } else {
                    // Normal move: Draw a semi-transparent green dot in the center of the square
                    cr->set_source_rgba(0.0, 1.0, 0.0, 0.25); 
                    cr->arc((v_col + 0.5) * (m_board_surface->get_width() / 8.0),
                            (v_row + 0.5) * (m_board_surface->get_height() / 8.0), 
                            (m_board_surface->get_width() / 8.0) * 0.15, 
                            0.0, 2.0 * 3.14159265);
                    cr->fill();
                }
            }
        }
        cr->restore();
    }


    double board_width = m_board_surface->get_width();
    double board_height = m_board_surface->get_height();
    double square_width = board_width / 8.0;
    double square_height = board_height / 8.0;

    if (scaled_result > 0.0) {
        for (int visual_row = 0; visual_row < 8; ++visual_row) {
            for (int visual_col = 0; visual_col < 8; ++visual_col) {
                auto [logical_row, logical_col] = visual_to_logical(visual_row, visual_col);
                std::string piece_code = m_board_state[logical_row][logical_col];

                if (piece_code.empty()) continue;

                auto it = m_pieces.find(piece_code);
                if (it != m_pieces.end() && it->second) {
                    auto surface = it->second; // It is already a Cairo::ImageSurface!

                    cr->save();

                    double pos_x = visual_col * square_width;
                    double pos_y = visual_row * square_height;
                    cr->translate(pos_x, pos_y);

                    double piece_scale_x = square_width / surface->get_width();
                    double piece_scale_y = square_height / surface->get_height();
                    cr->scale(piece_scale_x, piece_scale_y);

                    // Set source directly to the Cairo surface (no Pixbuf needed!)
                    cr->set_source(surface, 0, 0);
                    cr->paint();

                    cr->restore();

                }
            }
        }
    }

    cr->restore();
}


ChessboardTab::~ChessboardTab() {
    // 1. Stop the background thread
    if (m_engine_thread.joinable()) {
        m_engine_thread.join();
    }

    // 2. Shut down the Rust process and free memory
    if (m_engine) {
        chess_engine_terminate(m_engine);
        chess_engine_destroy(m_engine);
        m_engine = nullptr;
    }
}
