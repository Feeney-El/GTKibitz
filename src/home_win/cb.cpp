#include "cb.h"

ChessboardTab::ChessboardTab() {
    set_margin(10);
    m_picture.set_filename("static/wood4.jpg");
    m_picture.set_expand(true);
    m_picture.set_halign(Gtk::Align::FILL);
    m_picture.set_valign(Gtk::Align::FILL);
    m_picture.set_size_request(500, 500);
    set_child(m_picture);
    




}



