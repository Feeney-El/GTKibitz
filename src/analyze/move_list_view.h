#pragma once

#include "move_tree.h"

#include <gtkmm/drawingarea.h>
#include <gtkmm/overlay.h>
#include <gtkmm/textbuffer.h>
#include <gtkmm/textview.h>

#include <cairomm/context.h>
#include <map>
#include <sigc++/sigc++.h>
#include <vector>

// The move tree as a text box. Each line of moves is a paragraph; alternatives are paragraphs
// indented two characters with a grey rule at their left. A click on a move selects its position,
// and so do the Left and Right keys once the click has given the box keyboard focus.
class MoveListView : public Gtk::Overlay {
public:
    MoveListView();

    void show(MoveNode* root, const MoveNode* current);

    sigc::signal<void(MoveNode*)> signal_node_selected() { return m_signal_node_selected; }

private:
    struct Block {
        int begin;
        int end;
    };

    void build_line(const Glib::RefPtr<Gtk::TextBuffer>& buffer, MoveNode* node, bool show_alternatives, int depth);
    void insert_move(const Glib::RefPtr<Gtk::TextBuffer>& buffer, MoveNode* node, bool starts_line);
    void end_paragraph(const Glib::RefPtr<Gtk::TextBuffer>& buffer, int begin, int depth);
    MoveNode* node_at(double x, double y);
    void draw_rules(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);
    // Left selects the move before the current one, Right the next move of the main line. Both are
    // consumed even where they select nothing, so the read-only text view keeps its cursor still.
    bool on_key_pressed(guint keyval);
    void scroll_to_current();

    Gtk::TextView m_text;
    Gtk::DrawingArea m_rules;
    const MoveNode* m_current = nullptr;
    int m_indent_px = 0;
    std::map<GtkTextTag*, MoveNode*> m_tag_nodes;
    // Where each move starts in the buffer, so a keyboard-selected move can be scrolled into view.
    std::map<const MoveNode*, int> m_node_offsets;
    std::vector<Block> m_blocks;
    sigc::signal<void(MoveNode*)> m_signal_node_selected;
};
