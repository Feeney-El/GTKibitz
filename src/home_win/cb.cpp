#include "cb.h"
#include "chess_logic_rs.h"
#include <algorithm>
#include <gtkmm/enums.h>
#include <gtkmm/stringlist.h>
#include <iostream>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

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
    
    fen_begin = "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 2";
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
    m_black_setup_grid.attach(m_drop_down, 1, 0);

    // 3. Add the box to the setup region (pane)
    setup_region.set_start_child(m_black_setup_grid);

    m_string_list = Gtk::StringList::create({"engine", "human"});

    m_string_list->append("Spectator");

    m_drop_down.set_model(m_string_list);

    m_drop_down.property_selected().signal_changed().connect([this]() {
        guint selected_index = m_drop_down.get_selected();
        
        Glib::ustring selected_text = m_string_list->get_string(selected_index);
        
        std::cout << "Selected color: " << selected_text << std::endl;
    });


    m_white_role.set_text("234234");
    m_white_setup_grid.attach(m_white_role, 0, 0);
    m_string_list_white = Gtk::StringList::create( { "engine", "human" });
    m_drop_down_white.set_model(m_string_list_white);
    m_drop_down_white.property_selected().signal_changed().connect([this]() {
    guint selected_index = m_drop_down.get_selected();
    
    Glib::ustring selected_text = m_string_list->get_string(selected_index);
    
    std::cout << "Selected color: " << selected_text << std::endl;
    });
    
    m_white_setup_grid.attach(m_drop_down_white, 1, 0);
    setup_region.set_end_child(m_white_setup_grid);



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
    int width  = m_drawing_area.get_width();
    int height = m_drawing_area.get_height();

    double scale_x = static_cast<double>(width) / m_board_surface->get_width();
    double scale_y = static_cast<double>(height) / m_board_surface->get_height();

    double scaled_result = std::min(scale_x, scale_y);

    double top_left_x = (width  - m_board_surface->get_width()  * scaled_result) / 2.0;
    double top_left_y = (height - m_board_surface->get_height() * scaled_result) / 2.0;

    int one_square_length = static_cast<int>(std::min(m_board_surface->get_width()*scale_x, m_board_surface->get_height()*scale_y)) / 8;

    int real_location_x = static_cast<int>(std::floor((x - top_left_x) / one_square_length));
    int real_location_y = static_cast<int>(std::floor((y - top_left_y) / one_square_length));   

    if (real_location_x < 0 || real_location_x > 7 || real_location_y < 0 || real_location_y > 7) {
        m_select_row = -1;
        m_select_col = -1;   
        return;
    } 

    int visual_x = static_cast<int>(std::floor((x - top_left_x) / one_square_length));
    int visual_y = static_cast<int>(std::floor((y - top_left_y) / one_square_length));

    if (visual_x < 0 || visual_x > 7 || visual_y < 0 || visual_y > 7) {
        m_select_row = -1;
        m_select_col = -1;
        m_drawing_area.queue_draw();
        return;
    }

    auto [logical_row, logical_col] = visual_to_logical(visual_y, visual_x);

    if (logical_row == m_select_row && logical_col == m_select_col) {
        m_select_row = -1;
        m_select_col = -1;
        m_valid_destinations.clear();
    } else if (m_board_state[logical_row][logical_col] != "  ") {
        std::cout << "Selected square: " << logical_to_algebraic(logical_row, logical_col) 
                   << " with piece" << std::endl;
        m_select_row = logical_row;
        m_select_col = logical_col;
        
        m_valid_destinations = get_valid_moves(fen_begin, logical_to_algebraic(logical_row, logical_col));
        const std::vector<std::string>& moves = get_valid_moves(fen_begin, logical_to_algebraic(logical_row, logical_col));
        for (size_t i = 0; i < moves.size(); ++i) {
            std::cout << moves[i];
            if (i < moves.size() - 1) {
                std::cout << " ";
            } else {
                std::cout << std::endl;
            }    
        }

        for (size_t i = 0; i < moves.size(); ++i) {
            std::pair<int, int> locate = algebraic_to_logical(moves[i]);
            std::cout << "(" << locate.first << ", " << locate.second << ")\n";
            if (i < moves.size() - 1) {
                std::cout << " ";
            }  
        }     

        move_event.from_square = move_event.to_square;
        move_event.to_square = logical_to_algebraic(logical_row, logical_col);

    } else {
        std::cout << "Selected square: " << logical_to_algebraic(logical_row, logical_col) 
                   << " without piece" << std::endl;
        m_select_row = logical_row;
        m_select_col = logical_col;
        m_valid_destinations.clear();

        move_event.from_square = move_event.to_square;
        move_event.to_square = logical_to_algebraic(logical_row, logical_col);


    }
    std::cout << "Move event: from " << move_event.from_square << " to " << move_event.to_square << std::endl;
    // Trigger a redraw if click one of the legal moves, otherwise just update the selection

    if (a_valid_move_struct(fen_begin, move_event)) {
        std::cout << "go into if valid judge" << std::endl;
        std::string clicked_square = logical_to_algebraic(logical_row, logical_col);
        std::cout << "Clicked square: " << clicked_square << std::endl; 
        if (std::find(m_valid_destinations.begin(), m_valid_destinations.end(), clicked_square) != m_valid_destinations.end()) {
            std::cout << "Clicked on a valid move: " << clicked_square << std::endl;

        } else {
            std::cout << "Clicked on an invalid move: " << clicked_square << std::endl;
        }
    }
    std::string uci_move = move_event.from_square + move_event.to_square;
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
        std::cout << "Successfully played move: " << uci_move << std::endl;
    } else {
        std::cerr << "Engine rejected the move! Code: " << result << std::endl;
    }
    
    if (is_a_promotion_pawn(m_valid_destinations)) {
        show_prom_alert();
        
        // Optional: return immediately if you don't want standard 
        // selection/move logic to run when the alert is triggered.
        // return; 
    }

    m_drawing_area.queue_draw();
}

void ChessboardTab::load_pieces() {
    std::vector<std::string> names = {"wP", "wR", "wN", "wB", "wQ", "wK", "bP", "bR", "bN", "bB", "bQ", "bK"};
    
    for (const auto& name : names) {
        std::string path = "static/piece/fresca/" + name + ".svg";
        try {
            auto file = Gio::File::create_for_path(path);
            m_pieces[name] = Gdk::Texture::create_from_file(file);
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


void ChessboardTab::show_prom_alert() {
    // 1. Initialize a new window
    m_alert_window = std::make_shared<Gtk::Window>();
    m_alert_window->set_title("Action Required");
    m_alert_window->set_default_size(300, 100);
    m_alert_window->set_modal(true); // Blocks interaction with the main window
    
    // Attach the alert to the main application window
    auto parent_window = dynamic_cast<Gtk::Window*>(this->get_root());
    if (parent_window) {
        m_alert_window->set_transient_for(*parent_window);
    }

    // 2. Create layout boxes
    auto main_box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 15);
    main_box->set_margin(15);

    auto label = Gtk::make_managed<Gtk::Label>("Choose an option for promotion:");
    main_box->append(*label);

    auto button_box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
    button_box->set_halign(Gtk::Align::CENTER);

    // 3. Create the 4 buttons
    std::vector<std::string> options = {"Queen", "Rook", "Bishop", "Knight"};
    
    for (const auto& opt : options) {
        auto btn = Gtk::make_managed<Gtk::Button>(opt);
        
        // Connect the click signal for each button
        btn->signal_clicked().connect([this, opt]() {
            std::cout << "User clicked: " << opt << std::endl;
            
            // TODO: Put your promotion or move-handling logic here.
            
            // Close the window after a selection is made
            m_alert_window->close(); 
        });
        
        button_box->append(*btn);
    }

    // 4. Assemble and display
    main_box->append(*button_box);
    m_alert_window->set_child(*main_box);
    m_alert_window->show();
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
                    auto texture = it->second;

                    cr->save();

                    double pos_x = visual_col * square_width;   
                    double pos_y = visual_row * square_height;
                    cr->translate(pos_x, pos_y);

                    double piece_scale_x = square_width / texture->get_width();
                    double piece_scale_y = square_height / texture->get_height();
                    cr->scale(piece_scale_x, piece_scale_y);

                    GdkPixbuf* raw = gdk_pixbuf_get_from_texture(texture->gobj());
                    if (raw) {
                        auto pixbuf = Glib::wrap(raw);
                        Gdk::Cairo::set_source_pixbuf(cr, pixbuf, 0, 0);
                    }

                    cr->paint();
                    cr->restore();
                }
            }
        }
    }

    cr->restore();
}