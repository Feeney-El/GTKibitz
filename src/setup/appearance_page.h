#pragma once

#include <gtkmm.h>

#include <string>
#include <vector>

// Setup > Appearance: how the boards look. One setting so far — the piece set, one radio button per
// directory under static/piece. The choice is saved in config.json and every open board reloads.
class AppearancePage : public Gtk::Box {
public:
    AppearancePage();

private:
    struct PieceSet {
        std::string id;    // directory name under static/piece
        std::string label; // what the radio button says
    };

    // The sets that are actually on disk: a directory holding at least a white king.
    std::vector<PieceSet> discover_piece_sets() const;
    // Writes the choice through AppConfig, which saves it and tells the boards.
    void on_set_toggled(const std::string& id, bool active);
    void on_arrow_order_toggled();
    void set_status(const std::string& markup, bool ok);

    Gtk::Label m_title;
    Gtk::Frame m_pieces_frame;
    Gtk::Box m_pieces_body{Gtk::Orientation::VERTICAL, 8};
    Gtk::Label m_pieces_hint;
    Gtk::Box m_choices{Gtk::Orientation::VERTICAL, 4};
    Gtk::CheckButton m_arrow_order_check;
    Gtk::Label m_arrow_order_hint;
    Gtk::Label m_status;
};
