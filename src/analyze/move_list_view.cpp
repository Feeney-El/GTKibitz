#include "move_list_view.h"

#include <gdk/gdkkeysyms.h>
#include <gdkmm/cursor.h>
#include <gdkmm/pixbuf.h>
#include <gdkmm/texture.h>
#include <glibmm/main.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/gesture.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/shortcutcontroller.h>

#include <array>

namespace {
constexpr int kRuleGap = 6;
constexpr double kRuleGrey = 0.81;
constexpr int kInlineBadgePx = 15;
}

MoveListView::MoveListView() {
    m_text.set_editable(false);
    m_text.set_cursor_visible(false);
    m_text.set_wrap_mode(Gtk::WrapMode::WORD_CHAR);
    m_text.set_left_margin(4);
    m_text.set_right_margin(4);
    m_text.set_top_margin(2);
    m_text.set_bottom_margin(2);
    // Non-editable, but still the thing that holds the keys: a click on a move focuses it.
    m_text.set_can_focus(true);

    // The move menu: four items built by hand, so it needs no action group (see the spec).
    m_menu.add_css_class("menu");
    m_menu.set_has_arrow(false);
    m_menu.set_parent(m_text);
    m_menu.set_child(m_menu_box);
    m_make_main_item = add_menu_item("Make main line", m_signal_make_main_line);
    add_menu_item("Copy PGN until here", m_signal_copy_pgn);
    add_menu_item("Remove move from here", m_signal_remove_from);
    add_menu_item("Copy FEN now", m_signal_copy_fen);
    m_menu.signal_closed().connect([this]() { m_menu_node = nullptr; });

    m_rules.set_can_target(false);
    m_rules.set_draw_func(sigc::mem_fun(*this, &MoveListView::draw_rules));
    m_rules.signal_resize().connect([this](int, int) { m_rules.queue_draw(); });

    set_child(m_text);
    add_overlay(m_rules);

    m_click = Gtk::GestureClick::create();
    m_click->set_button(GDK_BUTTON_PRIMARY);
    // Capture phase, and claim the sequence on press: the text view's own selection
    // gestures must never see it, or a click that drifts a few pixels starts dragging a
    // text selection across the move list. Claiming does not affect the keys (the view
    // still takes focus) and the wheel is not a gesture sequence.
    m_click->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    m_click->signal_pressed().connect([this](int, double x, double y) {
        m_click->set_state(Gtk::EventSequenceState::CLAIMED);
        if (MoveNode* node = node_at(x, y)) {
            m_text.grab_focus();
            Glib::signal_idle().connect_once([this, node]() { m_signal_node_selected.emit(node); });
        }
    });
    m_text.add_controller(m_click);

    // A right click on a move selects it exactly as a left click does — the menu acts on what the
    // board shows — and then opens the move menu there. Off a move there is no menu at all.
    m_right_click = Gtk::GestureClick::create();
    m_right_click->set_button(GDK_BUTTON_SECONDARY);
    m_right_click->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    m_right_click->signal_pressed().connect([this](int, double x, double y) {
        m_right_click->set_state(Gtk::EventSequenceState::CLAIMED);
        MoveNode* node = node_at(x, y);
        if (!node) return;
        m_text.grab_focus();
        // Select the move first, exactly as a left click does, and open the menu once that has
        // rebuilt the list: a rebuild closes an open menu, so the menu has to come after it.
        Glib::signal_idle().connect_once([this, node, x, y]() {
            m_signal_node_selected.emit(node);
            open_move_menu(node, x, y);
        });
    });
    m_text.add_controller(m_right_click);

    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        [this](guint keyval, guint, Gdk::ModifierType) { return on_key_pressed(keyval); }, false);
    m_text.add_controller(keys);

    auto motion = Gtk::EventControllerMotion::create();
    motion->signal_motion().connect([this](double x, double y) {
        m_text.set_cursor(node_at(x, y) ? Gdk::Cursor::create("pointer") : Glib::RefPtr<Gdk::Cursor>());
    });
    m_text.add_controller(motion);

    // Last: it walks the controllers, so everything this widget installs itself has to be in place.
    drop_text_view_controllers();
    load_annotation_icons();
}

void MoveListView::load_annotation_icons() {
    constexpr std::array<MoveAnnotation, 6> kTypes = {
        MoveAnnotation::Brilliant,
        MoveAnnotation::Great,
        MoveAnnotation::Interesting,
        MoveAnnotation::Inaccuracy,
        MoveAnnotation::Mistake,
        MoveAnnotation::Blunder,
    };
    for (MoveAnnotation ann : kTypes) {
        const char* path = move_annotation_icon_path(ann);
        if (!path) continue;
        try {
            auto pixbuf = Gdk::Pixbuf::create_from_file(path, kInlineBadgePx, kInlineBadgePx, true);
            if (pixbuf) {
                m_annotation_icons[ann] = Gdk::Texture::create_for_pixbuf(pixbuf);
            }
        } catch (const Glib::Error&) {
            // Missing or unreadable icon falls back to text symbol in insert_move().
        }
    }
}

MoveListView::~MoveListView() {
    // Parented to the text view, so it goes before the members it lives beside.
    if (m_menu.get_parent()) m_menu.unparent();
}

Gtk::Button* MoveListView::add_menu_item(const Glib::ustring& label, sigc::signal<void(MoveNode*)>& signal) {
    auto* item = Gtk::make_managed<Gtk::Button>(label);
    item->add_css_class("flat");
    item->set_halign(Gtk::Align::FILL);
    item->signal_clicked().connect([this, &signal]() {
        MoveNode* node = m_menu_node;
        if (!node) return;
        // Close first: a removal rebuilds the buffer, and that forgets the move the menu was on.
        m_menu.popdown();
        signal.emit(node);
    });
    m_menu_box.append(*item);
    return item;
}

void MoveListView::open_move_menu(MoveNode* node, double x, double y) {
    m_menu_node = node;
    // A branch's own move needs no promotion; only an alternative does.
    m_make_main_item->set_sensitive(!MoveTree::is_main_line(node));
    m_menu.set_pointing_to(Gdk::Rectangle(static_cast<int>(x), static_cast<int>(y), 1, 1));
    m_menu.popup();
}

void MoveListView::drop_text_view_controllers() {
    auto controllers = m_text.observe_controllers();
    for (guint i = 0; i < controllers->get_n_items(); ++i) {
        auto object = controllers->get_object(i);
        if (auto gesture = std::dynamic_pointer_cast<Gtk::Gesture>(object)) {
            const bool ours = gesture.get() == m_click.get() || gesture.get() == m_right_click.get();
            // Disable rather than remove: GtkTextView keeps internal pointers to its own
            // gestures (e.g. drag_gesture) and checks them during gtk_text_view_dispose().
            if (!ours) gesture->set_propagation_phase(Gtk::PropagationPhase::NONE);
        } else if (auto shortcuts = std::dynamic_pointer_cast<Gtk::ShortcutController>(object)) {
            shortcuts->set_propagation_phase(Gtk::PropagationPhase::NONE);
        }
    }
}

void MoveListView::show(MoveNode* root, const MoveNode* current) {
    // The buffer is about to be rebuilt from a tree that may have changed under the menu.
    if (m_menu.get_visible()) m_menu.popdown();
    m_menu_node = nullptr;

    m_current = current;
    m_tag_nodes.clear();
    m_node_offsets.clear();
    m_blocks.clear();

    // A fresh buffer each time: the tags of the old one go with it.
    auto buffer = Gtk::TextBuffer::create();
    m_text.set_buffer(buffer);

    auto layout = m_text.create_pango_layout("00");
    int width = 0, height = 0;
    layout->get_pixel_size(width, height);
    m_indent_px = width;

    if (root->children.empty()) {
        buffer->set_text("No moves yet.");
    } else {
        build_line(buffer, root->children.front().get(), true, 0);
    }
    m_rules.queue_draw();
}

// One line of moves starting at `node`, following the main line. When `show_alternatives` is set,
// the other children of `node`'s parent are written as indented paragraphs after `node`, and the
// main line goes on in a new paragraph below them.
void MoveListView::build_line(const Glib::RefPtr<Gtk::TextBuffer>& buffer, MoveNode* node,
                              bool show_alternatives, int depth) {
    int begin = buffer->get_char_count();
    bool starts_line = true;

    while (node) {
        if (buffer->get_char_count() > begin) buffer->insert(buffer->end(), " ");
        insert_move(buffer, node, starts_line);
        starts_line = false;

        if (show_alternatives && node->parent && node->parent->children.size() > 1) {
            end_paragraph(buffer, begin, depth);
            for (auto& sibling : node->parent->children) {
                if (sibling.get() != node) build_line(buffer, sibling.get(), false, depth + 1);
            }
            begin = buffer->get_char_count();
            starts_line = true;
        }

        node = node->children.empty() ? nullptr : node->children.front().get();
        show_alternatives = true;
    }

    if (buffer->get_char_count() > begin) end_paragraph(buffer, begin, depth);
}

void MoveListView::insert_move(const Glib::RefPtr<Gtk::TextBuffer>& buffer, MoveNode* node, bool starts_line) {
    std::string text = node->san;
    const std::string number = std::to_string(node->move_number);
    if (node->white) {
        text = number + ". " + text;
    } else if (starts_line) {
        text = number + "... " + text;
    }

    auto tag = buffer->create_tag();
    if (node == m_current) {
        tag->property_background().set_value("#e3f3e7");
        tag->property_foreground().set_value("#14532d");
        tag->property_weight().set_value(static_cast<int>(Pango::Weight::BOLD));
    }
    m_tag_nodes[tag->gobj()] = node;
    m_node_offsets[node] = buffer->get_char_count();
    buffer->insert_with_tag(buffer->end(), text, tag);

    const MoveAnnotation ann = node->effective_annotation();
    if (ann != MoveAnnotation::None) {
        const auto icon_it = m_annotation_icons.find(ann);
        if (icon_it != m_annotation_icons.end() && icon_it->second) {
            const int gap_start = buffer->get_char_count();
            buffer->insert(buffer->end(), "\xE2\x80\xAF");
            const int icon_start = buffer->get_char_count();
            buffer->insert_paintable(buffer->end(), icon_it->second);
            const int icon_end = buffer->get_char_count();

            buffer->apply_tag(tag, buffer->get_iter_at_offset(gap_start),
                              buffer->get_iter_at_offset(icon_end));
            auto rise_tag = buffer->create_tag();
            rise_tag->property_rise().set_value(-2 * PANGO_SCALE);
            buffer->apply_tag(rise_tag, buffer->get_iter_at_offset(icon_start),
                              buffer->get_iter_at_offset(icon_end));
        } else {
            buffer->insert_with_tag(buffer->end(), move_annotation_symbol(ann), tag);
        }
    }
}

void MoveListView::end_paragraph(const Glib::RefPtr<Gtk::TextBuffer>& buffer, int begin, int depth) {
    buffer->insert(buffer->end(), "\n");
    const int end = buffer->get_char_count();
    if (depth == 0) return;

    auto indent = buffer->create_tag();
    indent->property_left_margin().set_value(m_text.get_left_margin() + depth * m_indent_px);
    buffer->apply_tag(indent, buffer->get_iter_at_offset(begin), buffer->get_iter_at_offset(end));
    m_blocks.push_back({begin, end});
}

MoveNode* MoveListView::node_at(double x, double y) {
    int buffer_x = 0, buffer_y = 0;
    m_text.window_to_buffer_coords(Gtk::TextWindowType::WIDGET, static_cast<int>(x), static_cast<int>(y),
                                   buffer_x, buffer_y);
    Gtk::TextBuffer::iterator iter;
    m_text.get_iter_at_location(iter, buffer_x, buffer_y);
    for (const auto& tag : iter.get_tags()) {
        auto found = m_tag_nodes.find(tag->gobj());
        if (found != m_tag_nodes.end()) return found->second;
    }
    return nullptr;
}

// The owner of the move tree applies the step, so the plot's Left/Right can take exactly the same
// path. Left from the first move reaches the loaded/start position (the tree's root, which has no
// entry in the move list), and stops there. The keys are consumed either way, so the read-only
// text view's cursor never moves.
bool MoveListView::on_key_pressed(guint keyval) {
    if (keyval != GDK_KEY_Left && keyval != GDK_KEY_Right) return false;
    if (m_current) m_step_requested.emit(keyval == GDK_KEY_Left ? -1 : 1);
    return true;
}

void MoveListView::scroll_to_current() {
    auto buffer = m_text.get_buffer();
    if (!buffer) return;
    const auto found = m_node_offsets.find(m_current);
    if (found == m_node_offsets.end()) {
        if (m_current && !m_current->parent) {
            auto iter = buffer->begin();
            m_text.scroll_to(iter, 0.15);
        }
        return;
    }
    auto iter = buffer->get_iter_at_offset(found->second);
    m_text.scroll_to(iter, 0.15);
}

void MoveListView::draw_rules(const Cairo::RefPtr<Cairo::Context>& cr, int, int) {
    auto buffer = m_text.get_buffer();
    cr->set_source_rgb(kRuleGrey, kRuleGrey, kRuleGrey);
    for (const auto& block : m_blocks) {
        Gdk::Rectangle first, last;
        m_text.get_iter_location(buffer->get_iter_at_offset(block.begin), first);
        m_text.get_iter_location(buffer->get_iter_at_offset(block.end - 1), last);

        int x = 0, top = 0, unused = 0, bottom = 0;
        m_text.buffer_to_window_coords(Gtk::TextWindowType::WIDGET, first.get_x(), first.get_y(), x, top);
        m_text.buffer_to_window_coords(Gtk::TextWindowType::WIDGET, first.get_x(),
                                       last.get_y() + last.get_height(), unused, bottom);

        cr->rectangle(x - kRuleGap, top, 2, bottom - top);
        cr->fill();
    }
}
