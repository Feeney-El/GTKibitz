#pragma once

#include <gtkmm/drawingarea.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/window.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/label.h>
#include <cairomm/cairomm.h>
#include <sigc++/sigc++.h>
#include <glibmm/timer.h>
#include <string>
#include <vector>
#include <map>
#include <utility>

class ChessboardWidget : public Gtk::DrawingArea {
public:
    ChessboardWidget();
    virtual ~ChessboardWidget();

    // Public API to control the board from outside
    void set_fen(const std::string& fen);
    std::string get_fen() const { return m_fen; }

    bool play_move(const std::string& uci_move); // Call this when the engine plays
    void flip_board();
    bool is_flipped() const { return m_is_flipped; }
    void clear_selection();

    // Signal emitted when the user makes a valid move with the mouse
    sigc::signal<void(const std::string& /* uci_move */)> signal_move_played() {
        return m_signal_move_played;
    }

protected:
    // Drawing & interaction overrides
    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);
    void on_mouse_clicked(int n_press, double x, double y);

private:
    void load_pieces();
    void update_board_from_fen();
    std::string show_prom_alert();
    bool on_animate();

    // Coordinate helpers
    std::string logical_to_algebraic(int row, int col) const;
    std::pair<int, int> algebraic_to_logical(const std::string& sq) const;
    std::pair<int, int> visual_to_logical(int visual_row, int visual_col) const;
    std::vector<std::string> get_valid_moves(const std::string& fen, const std::string& from_sq);

    // State
    std::string m_fen;
    std::string m_board_state[8][8];
    bool m_is_flipped = false;
    int m_select_row = -1;
    int m_select_col = -1;
    std::vector<std::string> m_valid_destinations;
    std::vector<std::string> m_uci_move_list;

    // Cairo Assets
    Cairo::RefPtr<Cairo::ImageSurface> m_board_surface;
    std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> m_pieces;

    // Signal
    sigc::signal<void(const std::string&)> m_signal_move_played;

    // Animation state
    bool m_animating = false;
    double m_anim_progress = 0.0;
    int m_anim_from_vrow = -1;
    int m_anim_from_vcol = -1;
    int m_anim_to_vrow = -1;
    int m_anim_to_vcol = -1;
    std::string m_anim_piece;
    Glib::RefPtr<Glib::Timer> m_anim_timer;
    sigc::connection m_anim_connection;
};
