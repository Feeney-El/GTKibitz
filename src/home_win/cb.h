#pragma once
#include <gtkmm.h>
#include <gdkmm/texture.h>
#include <map>
#include <gtkmm/drawingarea.h>
#include <string>


class ChessboardTab : public Gtk::Box  {

public:
    ChessboardTab();
    virtual ~ChessboardTab() = default;


protected:

    Gtk::DrawingArea m_drawing_area;
    Gtk::ScrolledWindow m_scrolled_window;
    Gtk::ListBox m_list_box;

    std::map<std::string, Glib::RefPtr<Gdk::Texture>> m_pieces;


    Gtk::Grid m_grid;

    std::string m_board_state[8][8];
    void load_pieces();

    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);
    Cairo::RefPtr<Cairo::ImageSurface> m_board_surface;
    
    void mouse_clicked(int button, int x, int y);
    int m_select_row = -1;
    int m_select_col = -1;

};





