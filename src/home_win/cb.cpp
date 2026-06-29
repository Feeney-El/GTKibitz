#include "cb.h"
#include "chess_logic_rs.h"
#include <algorithm>
#include <iostream>




ChessboardTab::ChessboardTab() 
    : Gtk::Box(Gtk::Orientation::HORIZONTAL, 10)
{
    set_margin(10);
    // set_size_request(500, 500);
    try {
        m_board_surface = Cairo::ImageSurface::create_from_png("static/board/wood4.png");

    } catch (const Glib::Error& ex) {
    
        std::cerr << "Failed to load image!" << std::endl;

    }
    m_drawing_area.set_draw_func(sigc::mem_fun(*this, &ChessboardTab::on_draw));
    // append(m_drawing_area);


    load_pieces();

    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            m_board_state[r][c] = "";
        }
    }

    // m_board_state[0][0] = "bR"; m_board_state[0][1] = "bN"; m_board_state[0][4] = "bK"; m_board_state[0][3] = "bQ"; m_board_state[0][2] = "bB"; m_board_state[0][5] = "bB"; m_board_state[0][6] = "bN"; m_board_state[0][7] = "bR";
    // std::string m_board_state[8][8];
    
    std::string fen_begin = "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2";
    std::vector<uint8_t> board_buffer(128);

    int32_t result = get_board_array(
        fen_begin.c_str(),
        board_buffer.data(),
        board_buffer.size()
    );


    if (result == 0) { // the function in rust return 0 or -1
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


    m_flip_icon.set("static/button/flipping.png"); // your SVG path
    m_flip_icon.set_pixel_size(24); // resize the icon to 24x24

    m_flip_button.set_child(m_flip_icon);
    m_flip_button.set_tooltip_text("Flip the board");
    m_flip_button.set_halign(Gtk::Align::CENTER); // center it under the board
    m_flip_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_flip_button_clicked));

    // Build the vertical column: drawing area on top, button below
    m_board_column.append(m_drawing_area);
    m_board_column.append(m_flip_button);
    m_board_column.set_vexpand(true);


    // Add the whole column (instead of appending m_drawing_area directly to `this`)
    append(m_board_column);

    std::cout<< m_board_state[0][3]  << std::endl;
    m_scrolled_window.set_child(m_grid);
    m_scrolled_window.set_vexpand(true);
    m_scrolled_window.set_hexpand(false);
    // m_scrolled_window.set_valign(Gtk::Align::START);

    
    m_drawing_area.set_hexpand(true);
    m_drawing_area.set_vexpand(true);
    m_drawing_area.set_size_request(300, 300);
    
    m_scrolled_window.set_size_request(220, 400);        
    m_scrolled_window.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    append(m_scrolled_window);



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

    auto click_gesture = Gtk::GestureClick::create();
    click_gesture->signal_pressed().connect(sigc::mem_fun(*this, &ChessboardTab::mouse_clicked));
    m_drawing_area.add_controller(click_gesture);

}



void ChessboardTab::on_flip_button_clicked() {
    m_is_flipped = !m_is_flipped;
    m_select_row = -1;
    m_select_col = -1;
    m_drawing_area.queue_draw(); // Request a redraw after flipping
    std::cout << "Board flipped: " << (m_is_flipped ? "Yes" : "No") << std::endl;
}

std::string ChessboardTab::logical_to_algebraic(int row, int col) const {
    char file_char = 'a' + col;       // col 0 -> 'a', col 7 -> 'h'
    char rank_char = '8' - row;       // row 0 -> '8', row 7 -> '1'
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
    // 1024(board pixel) * scale_x = m_drawing_area length

    double scaled_result = std::min(scale_x, scale_y);

    double top_left_x = (width  - m_board_surface->get_width()  * scaled_result) / 2.0;
    double top_left_y = (height - m_board_surface->get_height() * scaled_result) / 2.0;

    int one_square_length = static_cast<int>(std::min(m_board_surface->get_width()*scale_x, m_board_surface->get_height()*scale_y)) /8 ;



    int real_location_x = static_cast<int>(std::floor((x - top_left_x) / one_square_length));
    int real_location_y = static_cast<int>(std::floor((y - top_left_y) / one_square_length));   
    // std::cout << "click location " << x << ", " << y << ") with button " << button << std::endl;
    // std::cout << " top_left " << top_left_x << ", " << top_left_y << ") with button " << button << std::endl;

    // std::cout << real_location_x;
    // std::cout << real_location_y <<std::endl;
    // TOP LEFT AS 0,0
    if ( real_location_x < 0 || real_location_x > 7 || real_location_y < 0 || real_location_y > 7) {
        m_select_row = -1;
        m_select_col = -1;   // these are logic selection, not visual selection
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
        // Clicked the same square again — deselect
        m_select_row = -1;
        m_select_col = -1;
    } else if (m_board_state[logical_row][logical_col] != "  ") {
        std::cout << "Selected square: " << logical_to_algebraic(logical_row, logical_col) 
                   << " with piece" << std::endl;
        m_select_row = logical_row;
        m_select_col = logical_col;
    } else {
        std::cout << "Selected square: " << logical_to_algebraic(logical_row, logical_col) 
                   << " without piece" << std::endl;
        m_select_row = logical_row;
        m_select_col = logical_col;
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



void ChessboardTab::on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) {

    if (width <= 0 || height <= 0) {
        return;
    }

    if (!m_board_surface) {
        return; 
    }

    cr->save();

    // Scale perfectly
    double scale_x = static_cast<double>(width) / m_board_surface->get_width();
    double scale_y = static_cast<double>(height) / m_board_surface->get_height();

    double scaled_result = std::min(scale_x, scale_y);


    
    // center the board
    double offset_x = (width - m_board_surface->get_width() * scaled_result) / 2.0;
    double offset_y = (height - m_board_surface->get_height() * scaled_result) / 2.0;

    cr->translate(offset_x, offset_y);
    cr->scale(scaled_result, scaled_result);

    cr -> set_source(m_board_surface, 0, 0);
    cr -> paint();


    if (m_select_row >= 0 && m_select_col >= 0 && m_select_row < 8 && m_select_col < 8) {

        auto [highlight_visual_row, highlight_visual_col] = visual_to_logical(m_select_row, m_select_col);


        if ( m_board_state[m_select_row][m_select_col] != "  " ) {
            cr->save();
            cr->set_source_rgba(0.0, 1.0, 0.0, 0.2); // Green with some transparency
            cr->rectangle(highlight_visual_col * (m_board_surface->get_width() / 8.0), 
                        highlight_visual_row * (m_board_surface->get_height() / 8.0), 
                        m_board_surface->get_width() / 8.0, 
                        m_board_surface->get_height() / 8.0);
            cr->fill();
            cr->restore();

        } else {

            cr -> save();
            cr->set_source_rgba(0.0, 0.0, 0.0, 0.08);    //show a gray square
            cr->rectangle(highlight_visual_col * (m_board_surface->get_width() / 8.0), 
                        highlight_visual_row * (m_board_surface->get_height() / 8.0), 
                        m_board_surface->get_width() / 8.0, 
                        m_board_surface->get_height() / 8.0);
            cr->fill();
            cr->restore();

        }
    }


    double board_width = m_board_surface->get_width();
    double board_height = m_board_surface->get_height();
    double square_width = board_width / 8.0;
    double square_height = board_height / 8.0;
    // test main branch
    //test main branch again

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

                    double pos_x = visual_col * square_width;   // drawing position stays VISUAL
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






