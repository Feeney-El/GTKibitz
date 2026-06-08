#include "cb.h"
#include <algorithm>
#include <iostream>

ChessboardTab::ChessboardTab() {
    set_margin(10);
    set_size_request(500, 500);
    try {
        m_board_surface = Cairo::ImageSurface::create_from_png("static/board/wood4.png");

    } catch (const Glib::Error& ex) {
    
        std::cerr << "Failed to load image!" << std::endl;
    
    
    }
    set_draw_func(sigc::mem_fun(*this, &ChessboardTab::on_draw));
}

void ChessboardTab::on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) {

if (!m_board_surface) {
        return; 
    }

    cr->save();

    // Scale perfectly
    double scale_x = static_cast<double>(width) / m_board_surface->get_width();
    double scale_y = static_cast<double>(height) / m_board_surface->get_height();

    double scaled_result = std::min(scale_x, scale_y);
    cr->scale(scaled_result, scaled_result);

    // Paint directly with zero conversions!
    cr->set_source(m_board_surface, 0, 0);
    cr->paint();

    cr->restore();
}

