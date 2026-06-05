#pragma once
#include <gtkmm.h>
#include <gdkmm/texture.h>
#include <gtkmm/drawingarea.h>

class ChessboardTab : public Gtk::DrawingArea  {

public:
    ChessboardTab();

protected:
    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);
    Cairo::RefPtr<Cairo::ImageSurface> m_board_surface;


};





