#pragma once
#include <gtkmm.h>
#include <gdkmm/texture.h>
#include <gtkmm/drawingarea.h>

class ChessboardTab : public Gtk::Box  {

public:
    ChessboardTab();
    virtual ~ChessboardTab() = default;


protected:

    Gtk::DrawingArea m_drawing_area;
    Gtk::ScrolledWindow m_scrolled_window;
    Gtk::ListBox m_list_box;

    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);
    Cairo::RefPtr<Cairo::ImageSurface> m_board_surface;


};





