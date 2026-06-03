#pragma once
#include <gtkmm.h>
#include <gtkmm/scrolledwindow.h>

class ChessboardTab : public Gtk::ScrolledWindow {

public:
    ChessboardTab();

protected:
    Gtk::Picture m_picture;    



};





