#pragma once

#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/label.h>
#include <gtkmm/popover.h>
#include <gtkmm/scrolledwindow.h>
#include <sigc++/sigc++.h>

#include <string>
#include <vector>

// The scorebook: a numbered gutter and one column per colour, filled move by move.
//
// The widget knows nothing about chess — it is handed the notation string for each
// ply in order (White's move first) and renders it, keeping the newest move
// highlighted and in view.
class MoveTable : public Gtk::Box {
public:
    MoveTable();
    ~MoveTable() override;

    // Append one ply. Odd plies open a new row, even plies fill the black cell of
    // the row that is open.
    void append_move(const std::string& san);
    // Removes the newest ply, restoring the current-move highlight to the ply before it.
    void remove_last_move();
    // Shows the game result ("1-0", "0-1", "1/2-1/2") at the bottom of the move table,
    // with an optional short description (e.g. "White wins · Checkmate", "Draw · Threefold repetition").
    void set_result(const std::string& result, const std::string& detail = "");
    void clear_result();
    void clear();

    // Standard PGN movetext of all moves recorded so far (e.g. "1. e4 e5 2. Nf3"),
    // including the game termination marker ("1-0", "0-1", "1/2-1/2") once the game ends.
    std::string pgn_movetext() const;

    // Emitted from the table's right-click menu.
    sigc::signal<void()> signal_copy_fen_requested() { return m_signal_copy_fen; }
    sigc::signal<void()> signal_copy_pgn_requested() { return m_signal_copy_pgn; }

private:
    static void install_css();

    Gtk::Button* add_menu_item(const Glib::ustring& label, sigc::signal<void()>& signal);
    Gtk::Label* make_cell(const std::string& text, int width_chars, bool right_aligned,
                          const Glib::ustring& css_class) const;

    Gtk::Box m_header{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::ScrolledWindow m_scrolled;
    Gtk::Box m_body{Gtk::Orientation::VERTICAL, 0};

    Gtk::Popover m_menu;
    Gtk::Box m_menu_box{Gtk::Orientation::VERTICAL, 2};
    Gtk::Button* m_copy_fen_item = nullptr;
    Gtk::Button* m_copy_pgn_item = nullptr;
    Glib::RefPtr<Gtk::GestureClick> m_right_click;
    sigc::signal<void()> m_signal_copy_fen;
    sigc::signal<void()> m_signal_copy_pgn;

    struct Row {
        Gtk::Box* box = nullptr;
        Gtk::Label* white = nullptr;
        Gtk::Label* black = nullptr;
        std::string white_san;
        std::string black_san;
    };
    std::vector<Row> m_rows;

    bool m_white_to_move = true;
    Gtk::Label* m_current = nullptr;
    Gtk::Box* m_result_box = nullptr;
    std::string m_result;
};
