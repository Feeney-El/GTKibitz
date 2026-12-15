#pragma once

#include <gtkmm/box.h>
#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>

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
    ~MoveTable() override = default;

    // Append one ply. Odd plies open a new row, even plies fill the black cell of
    // the row that is open.
    void append_move(const std::string& san);
    // Removes the newest ply, restoring the current-move highlight to the ply before it.
    void remove_last_move();
    void clear();

private:
    static void install_css();

    Gtk::Label* make_cell(const std::string& text, int width_chars, bool right_aligned,
                          const Glib::ustring& css_class) const;

    Gtk::Box m_header{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::ScrolledWindow m_scrolled;
    Gtk::Box m_body{Gtk::Orientation::VERTICAL, 0};

    struct Row {
        Gtk::Box* box = nullptr;
        Gtk::Label* white = nullptr;
        Gtk::Label* black = nullptr;
    };
    std::vector<Row> m_rows;

    bool m_white_to_move = true;
    Gtk::Label* m_current = nullptr;
};
