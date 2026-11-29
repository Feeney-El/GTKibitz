#pragma once

#include <cairomm/cairomm.h>
#include <gtkmm/drawingarea.h>
#include <sigc++/sigc++.h>

#include <string>

// Compact non-interactive board preview rendered inside a floating popover when the user hovers
// over a move in an engine's PV line. Shares the board and piece surfaces across instances and
// follows AppConfig's selected piece set.
class MiniBoardWidget : public Gtk::DrawingArea {
public:
    MiniBoardWidget();
    ~MiniBoardWidget() override;

    void set_position(const std::string& fen, const std::string& last_uci = "", bool flipped = false);
    void set_flipped(bool flipped);

private:
    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);
    void on_piece_set_changed();

    std::string m_board_state[8][8];
    std::string m_last_uci;
    bool m_flipped = false;
    bool m_valid = false;
    sigc::connection m_piece_set_connection;
};
