#pragma once

#include <gtkmm.h>
#include <giomm/filemonitor.h>

#include <string>
#include <vector>

// Setup > Appearance: how the boards look. One setting so far — the piece set, one radio button per
// directory under static/piece. The list watches static/piece so added or removed piece folders
// appear and disappear automatically. The choice is saved in config.json and every open board reloads.
class AppearancePage : public Gtk::Box {
public:
    AppearancePage();
    ~AppearancePage() override;

    // Re-scans static/piece and updates the radio buttons whenever sets were added or removed.
    void refresh_piece_sets(bool force = false);

private:
    struct PieceSet {
        std::string id;           // directory name under static/piece
        std::string label;        // what the radio button says
        std::string preview_path; // wK.svg / wK.png path for the preview icon

        bool operator==(const PieceSet& other) const {
            return id == other.id && label == other.label && preview_path == other.preview_path;
        }
        bool operator!=(const PieceSet& other) const { return !(*this == other); }
    };

    // The sets that are actually on disk: a directory holding at least a white king.
    std::vector<PieceSet> discover_piece_sets() const;
    void schedule_refresh();
    void start_watching();
    void stop_polling();
    // Writes the choice through AppConfig, which saves it and tells the boards.
    void on_set_toggled(const std::string& id, bool active);
    void on_arrow_order_toggled();
    void set_status(const std::string& markup, bool ok);

    Gtk::Label m_title;
    Gtk::Frame m_pieces_frame;
    Gtk::Box m_pieces_body{Gtk::Orientation::VERTICAL, 8};
    Gtk::Label m_pieces_hint;
    Gtk::ScrolledWindow m_choices_scrolled;
    Gtk::Box m_choices{Gtk::Orientation::VERTICAL, 4};
    Gtk::CheckButton m_arrow_order_check;
    Gtk::Label m_arrow_order_hint;
    Gtk::Label m_status;

    std::vector<PieceSet> m_loaded_sets;
    std::string m_loaded_current;
    Glib::RefPtr<Gio::FileMonitor> m_piece_monitor;
    sigc::connection m_debounce_timer;
    sigc::connection m_poll_timer;
};
