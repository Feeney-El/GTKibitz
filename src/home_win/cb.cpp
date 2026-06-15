#include "cb.h"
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
    append(m_drawing_area);


    m_scrolled_window.set_child(m_list_box);
    m_scrolled_window.set_vexpand(false);   
    m_scrolled_window.set_valign(Gtk::Align::START);

    
    m_drawing_area.set_hexpand(true);
    m_drawing_area.set_vexpand(true);
    m_drawing_area.set_size_request(400, 400);
    
    m_scrolled_window.set_size_request(220, 400);        
    m_scrolled_window.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    append(m_scrolled_window);

    for (int i = 1; i <= 100; ++i) {
        // Create a managed label for each move line
        std::string move_text = std::to_string(i) + ". e4 e5";
        auto row_label = Gtk::make_managed<Gtk::Label>(move_text);
        
        // Left-align text and add minor padding for aesthetics
        row_label->set_halign(Gtk::Align::START);
        row_label->set_margin_start(8);
        row_label->set_margin_top(4);
        row_label->set_margin_bottom(4);

        m_list_box.append(*row_label);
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
    // cr->scale(scaled_result, scaled_result);


    if (scaled_result > 0.0) {
        cr->scale(scaled_result, scaled_result);

        // Paint directly with zero conversions!
        cr->set_source(m_board_surface, 0, 0);
        cr->paint();
    }

    cr->restore();
}

