#pragma once

#include "mini_board_widget.h"
#include "pv_line.h"

#include <gtkmm/box.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/label.h>
#include <gtkmm/popover.h>
#include <gtkmm/textbuffer.h>
#include <gtkmm/textview.h>
#include <sigc++/sigc++.h>

#include <map>
#include <optional>
#include <vector>

// Displays an engine's MultiPV lines inside an EngineCard.
// - Each line shows its evaluation score followed by numbered SAN moves ("+2.00 1. Ne4 b5 2. Bc3 a3 ...").
// - Hovering any move highlights it and shows a floating mini-board preview of the position after that move.
// - Clicking any move emits signal_move_clicked(line, move_index) so AnalyzeTab can jump there and
//   record those moves as a branch in the move tree.
class PvLinesView : public Gtk::Box {
public:
    PvLinesView();
    ~PvLinesView() override;

    void set_lines(const std::vector<PvLine>& lines);
    // Clears stale moves when the board position changes while the engine keeps running, keeping
    // the widget's current height so the cards pane does not collapse and jump its scroll position.
    void reset_for_new_position();
    void clear();
    void set_board_flipped(bool flipped);
    void detach_preview();

    sigc::signal<void(const PvLine&, size_t)> signal_move_clicked() { return m_signal_move_clicked; }

private:
    struct Hit {
        size_t line_index = 0;
        size_t move_index = 0;
        int start_offset = 0;
        int end_offset = 0;

        bool operator==(const Hit& other) const {
            return line_index == other.line_index && move_index == other.move_index;
        }
    };

    void rebuild_buffer();
    void drop_text_view_controllers();
    std::optional<Hit> hit_at(double x, double y) const;
    void set_hovered(const std::optional<Hit>& hit);
    void show_preview_for(const Hit& hit);
    void hide_preview();
    void flush_pending_lines();
    void lock_current_height();

    Gtk::TextView m_text;
    Gtk::Popover m_preview_popover;
    Gtk::Box m_preview_box{Gtk::Orientation::VERTICAL, 4};
    Gtk::Label m_preview_caption;
    MiniBoardWidget m_preview_board;

    Glib::RefPtr<Gtk::GestureClick> m_click;
    Glib::RefPtr<Gtk::TextTag> m_hover_tag;

    std::vector<PvLine> m_lines;
    std::vector<PvLine> m_pending_lines;
    bool m_has_pending_lines = false;
    bool m_board_flipped = false;
    int m_min_height = 0;
    int m_last_width = 0;

    std::map<const GtkTextTag*, Hit> m_tag_hits;
    std::optional<Hit> m_hovered;
    sigc::signal<void(const PvLine&, size_t)> m_signal_move_clicked;
};
