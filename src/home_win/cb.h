#pragma once
#include <gtkmm.h>

class ChessboardTab : public Gtk::DrawingArea  {

public:
    ChessboardTab();

protected:
    Gtk::Picture m_picture;    



};





