#pragma once

#include "move_tree.h"

#include <gdkmm/paintable.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/overlay.h>
#include <gtkmm/popover.h>
#include <gtkmm/textbuffer.h>
#include <gtkmm/textview.h>

#include <cairomm/context.h>
#include <map>
#include <sigc++/sigc++.h>
#include <vector>

// The move tree as a text box. Each line of moves is a paragraph; alternatives are paragraphs
// indented two characters with a grey rule at their left. A click on a move selects its position,
// and so do the Left and Right keys once the click has given the box keyboard focus. A right click
// on a move opens the move menu — make it the main line, copy the moves so far, remove them from
// there, copy the FEN — in place of the text box's own Cut/Copy/Paste popover, which says nothing
// about a chess move.
class MoveListView : public Gtk::Overlay {
public:
    MoveListView();
    ~MoveListView() override;

    void show(MoveNode* root, const MoveNode* current);

    sigc::signal<void(MoveNode*)> signal_node_selected() { return m_signal_node_selected; }
    // Left/Right while the list has focus: -1 steps back, +1 steps forward. The owner of the move
    // tree applies it, so the plot's keys can take exactly the same path.
    sigc::signal<void(int)>& signal_step_requested() { return m_step_requested; }

    // The move menu reports the move it was opened on. Writing the clipboard and changing the tree
    // belong to the owner, which also owns the status line the user sees the result on.
    sigc::signal<void(MoveNode*)>& signal_make_main_line() { return m_signal_make_main_line; }
    sigc::signal<void(MoveNode*)>& signal_copy_pgn() { return m_signal_copy_pgn; }
    sigc::signal<void(MoveNode*)>& signal_copy_fen() { return m_signal_copy_fen; }
    sigc::signal<void(MoveNode*)>& signal_remove_from() { return m_signal_remove_from; }

    // Scrolls the selected move into view after the list has been rebuilt.
    void scroll_to_current();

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
    // Left asks for the previous move, Right for the next one. Both are consumed even where they
    // select nothing, so the read-only text view keeps its cursor still.
    bool on_key_pressed(guint keyval);
    // Opens the menu on `node` at the pointer, in the text view's coordinates.
    void open_move_menu(MoveNode* node, double x, double y);
    Gtk::Button* add_menu_item(const Glib::ustring& label, sigc::signal<void(MoveNode*)>& signal);
    // GtkTextView's own text-interaction controllers go — its Cut/Copy/Paste popover, caret
    // placement, drag selection and text keybindings. See the Analyze tab's spec, "The move list".
    void drop_text_view_controllers();
    void load_annotation_icons();

    Gtk::TextView m_text;
    Gtk::DrawingArea m_rules;
    // Parented to the text view, so a pointer position from the gesture is also the position the
    // menu is placed at.
    Gtk::Popover m_menu;
    Gtk::Box m_menu_box{Gtk::Orientation::VERTICAL, 0};
    // Greyed out when the move the menu was opened on is already on the main line.
    Gtk::Button* m_make_main_item = nullptr;
    // The move the open menu acts on. Cleared when the menu closes and whenever the buffer is
    // rebuilt, so it never outlives the move tree it points into.
    MoveNode* m_menu_node = nullptr;
    const MoveNode* m_current = nullptr;
    int m_indent_px = 0;
    Glib::RefPtr<Gtk::GestureClick> m_click;
    Glib::RefPtr<Gtk::GestureClick> m_right_click;
    std::map<GtkTextTag*, MoveNode*> m_tag_nodes;
    // Where each move starts in the buffer, so a keyboard-selected move can be scrolled into view.
    std::map<const MoveNode*, int> m_node_offsets;
    std::map<MoveAnnotation, Glib::RefPtr<Gdk::Paintable>> m_annotation_icons;
    std::vector<Block> m_blocks;
    sigc::signal<void(MoveNode*)> m_signal_node_selected;
    sigc::signal<void(int)> m_step_requested;
    sigc::signal<void(MoveNode*)> m_signal_make_main_line;
    sigc::signal<void(MoveNode*)> m_signal_copy_pgn;
    sigc::signal<void(MoveNode*)> m_signal_copy_fen;
    sigc::signal<void(MoveNode*)> m_signal_remove_from;
};
