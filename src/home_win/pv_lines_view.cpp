#include "pv_lines_view.h"

#include <gdkmm/cursor.h>
#include <gdkmm/display.h>
#include <glibmm/main.h>
#include <glibmm/markup.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/gesture.h>
#include <gtkmm/shortcutcontroller.h>
#include <gtkmm/stylecontext.h>

#include <algorithm>
#include <string>

namespace {

void install_pv_css_once() {
    static bool installed = false;
    if (installed) return;
    if (auto display = Gdk::Display::get_default()) {
        auto css = Gtk::CssProvider::create();
        css->load_from_data(
            ".pv-lines-text { font-size: 12px; background-color: rgba(0, 0, 0, 0.03); border-radius: 6px; }"
            ".pv-lines-text text { background-color: transparent; }"
            ".pv-preview-popover > contents { padding: 6px; }"
        );
        Gtk::StyleContext::add_provider_for_display(
            display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        installed = true;
    }
}

std::string format_move_token(const PvMove& mv, bool first_in_line) {
    // Non-breaking space keeps the move number attached to its SAN when lines wrap.
    if (mv.white) return std::to_string(mv.move_number) + ".\xC2\xA0" + mv.san;
    if (first_in_line) return std::to_string(mv.move_number) + "...\xC2\xA0" + mv.san;
    return mv.san;
}

std::string format_caption_move(const PvMove& mv) {
    return std::to_string(mv.move_number) + (mv.white ? ". " : "... ") + mv.san;
}

} // namespace

PvLinesView::PvLinesView() : Gtk::Box(Gtk::Orientation::VERTICAL, 0) {
    install_pv_css_once();

    m_text.set_editable(false);
    m_text.set_cursor_visible(false);
    m_text.set_wrap_mode(Gtk::WrapMode::WORD_CHAR);
    m_text.set_can_focus(false);
    m_text.set_hexpand(true);
    m_text.set_vexpand(true);
    m_text.set_left_margin(6);
    m_text.set_right_margin(6);
    m_text.set_top_margin(4);
    m_text.set_bottom_margin(4);
    m_text.set_pixels_below_lines(4);
    m_text.add_css_class("pv-lines-text");

    append(m_text);

    // Floating mini-board preview parented to the text view, never stealing focus or pointer input.
    m_preview_caption.set_xalign(0.5);
    m_preview_box.append(m_preview_caption);
    m_preview_box.append(m_preview_board);

    m_preview_popover.add_css_class("pv-preview-popover");
    m_preview_popover.set_autohide(false);
    m_preview_popover.set_has_arrow(true);
    m_preview_popover.set_position(Gtk::PositionType::TOP);
    m_preview_popover.set_can_focus(false);
    m_preview_popover.set_can_target(false);
    m_preview_popover.set_child(m_preview_box);
    m_preview_popover.set_parent(m_text);

    m_click = Gtk::GestureClick::create();
    m_click->set_button(GDK_BUTTON_PRIMARY);
    m_click->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    m_click->signal_pressed().connect([this](int, double x, double y) {
        m_click->set_state(Gtk::EventSequenceState::CLAIMED);
        if (auto hit = hit_at(x, y)) {
            if (hit->line_index < m_lines.size() && hit->move_index < m_lines[hit->line_index].moves.size()) {
                const PvLine line_copy = m_lines[hit->line_index];
                const size_t move_idx = hit->move_index;
                hide_preview();
                m_hovered.reset();
                m_has_pending_lines = false;
                m_pending_lines.clear();
                Glib::signal_idle().connect_once([this, line_copy, move_idx]() {
                    m_signal_move_clicked.emit(line_copy, move_idx);
                });
            }
        }
    });
    m_text.add_controller(m_click);

    auto motion = Gtk::EventControllerMotion::create();
    motion->signal_motion().connect([this](double x, double y) {
        auto hit = hit_at(x, y);
        set_hovered(hit);
        if (!hit && m_has_pending_lines) {
            flush_pending_lines();
        }
    });
    motion->signal_leave().connect([this]() {
        set_hovered(std::nullopt);
        if (m_has_pending_lines) {
            flush_pending_lines();
        }
    });
    m_text.add_controller(motion);

    drop_text_view_controllers();
    set_visible(false);
}

PvLinesView::~PvLinesView() {
    detach_preview();
}

void PvLinesView::detach_preview() {
    hide_preview();
    if (m_preview_popover.get_parent()) m_preview_popover.unparent();
}

void PvLinesView::drop_text_view_controllers() {
    auto controllers = m_text.observe_controllers();
    for (guint i = 0; i < controllers->get_n_items(); ++i) {
        auto object = controllers->get_object(i);
        if (auto gesture = std::dynamic_pointer_cast<Gtk::Gesture>(object)) {
            if (gesture.get() != m_click.get()) {
                // Disable rather than remove: GtkTextView keeps internal pointers to its own
                // gestures and accesses them during gtk_text_view_dispose().
                gesture->set_propagation_phase(Gtk::PropagationPhase::NONE);
            }
        } else if (auto shortcuts = std::dynamic_pointer_cast<Gtk::ShortcutController>(object)) {
            shortcuts->set_propagation_phase(Gtk::PropagationPhase::NONE);
        }
    }
}

void PvLinesView::set_board_flipped(bool flipped) {
    m_board_flipped = flipped;
    m_preview_board.set_flipped(flipped);
}

void PvLinesView::lock_current_height() {
    if (!get_visible()) return;
    const int width = get_width();
    const int height = get_height();
    if (width > 0 && m_last_width > 0 && width > m_last_width + 24) {
        // The pane was widened enough that wrapped lines may need less vertical space.
        m_min_height = 0;
        set_size_request(-1, -1);
    }
    if (width > 0) m_last_width = width;
    if (height > m_min_height) {
        m_min_height = height;
        set_size_request(-1, m_min_height);
    }
}

void PvLinesView::set_lines(const std::vector<PvLine>& lines) {
    if (lines.empty()) {
        clear();
        return;
    }

    // While the user is actively hovering a move on the same position, defer redrawing the PV text
    // so the move under their pointer does not jump away right before they click it.
    if (m_hovered.has_value() && !m_lines.empty() && m_lines.front().base_fen == lines.front().base_fen) {
        m_pending_lines = lines;
        m_has_pending_lines = true;
        return;
    }

    m_has_pending_lines = false;
    m_pending_lines.clear();

    lock_current_height();

    if (lines == m_lines && get_visible()) return;

    m_lines = lines;
    rebuild_buffer();
    set_visible(true);
}

void PvLinesView::reset_for_new_position() {
    hide_preview();
    m_hovered.reset();
    m_has_pending_lines = false;
    m_pending_lines.clear();
    m_lines.clear();
    m_tag_hits.clear();
    m_hover_tag.reset();
    m_text.set_cursor(Glib::RefPtr<Gdk::Cursor>());

    if (!get_visible()) {
        if (auto buffer = m_text.get_buffer()) buffer->set_text("");
        return;
    }

    // Keep the card's current height while waiting for the new position's lines so the scrolled
    // engine pane does not shrink, clamp its scrollbar upward, and push the last card off-screen.
    lock_current_height();
    auto buffer = Gtk::TextBuffer::create();
    m_text.set_buffer(buffer);
    auto dim_tag = buffer->create_tag();
    dim_tag->property_foreground().set_value("#777777");
    buffer->insert_with_tag(buffer->end(), "Evaluating…", dim_tag);
}

void PvLinesView::clear() {
    hide_preview();
    m_hovered.reset();
    m_has_pending_lines = false;
    m_pending_lines.clear();
    m_lines.clear();
    m_tag_hits.clear();
    m_hover_tag.reset();
    m_min_height = 0;
    m_last_width = 0;
    set_size_request(-1, -1);
    m_text.set_cursor(Glib::RefPtr<Gdk::Cursor>());
    if (auto buffer = m_text.get_buffer()) buffer->set_text("");
    set_visible(false);
}

void PvLinesView::flush_pending_lines() {
    if (!m_has_pending_lines) return;
    std::vector<PvLine> next = std::move(m_pending_lines);
    m_pending_lines.clear();
    m_has_pending_lines = false;
    if (next.empty()) {
        clear();
        return;
    }
    if (next == m_lines && get_visible()) return;
    m_lines = std::move(next);
    rebuild_buffer();
    set_visible(true);
}

void PvLinesView::rebuild_buffer() {
    hide_preview();
    m_hovered.reset();
    m_tag_hits.clear();

    auto buffer = Gtk::TextBuffer::create();
    m_text.set_buffer(buffer);

    m_hover_tag = buffer->create_tag();
    m_hover_tag->property_background().set_value("#dbeafe");
    m_hover_tag->property_foreground().set_value("#1d4ed8");
    m_hover_tag->property_underline().set_value(Pango::Underline::SINGLE);

    auto score_pos_tag = buffer->create_tag();
    score_pos_tag->property_weight().set_value(static_cast<int>(Pango::Weight::BOLD));
    score_pos_tag->property_family().set_value("monospace");
    score_pos_tag->property_foreground().set_value("#14532d");
    score_pos_tag->property_background().set_value("#e6f4ea");

    auto score_neg_tag = buffer->create_tag();
    score_neg_tag->property_weight().set_value(static_cast<int>(Pango::Weight::BOLD));
    score_neg_tag->property_family().set_value("monospace");
    score_neg_tag->property_foreground().set_value("#7f1d1d");
    score_neg_tag->property_background().set_value("#fce8e6");

    auto score_eq_tag = buffer->create_tag();
    score_eq_tag->property_weight().set_value(static_cast<int>(Pango::Weight::BOLD));
    score_eq_tag->property_family().set_value("monospace");
    score_eq_tag->property_foreground().set_value("#333333");
    score_eq_tag->property_background().set_value("#e8eaed");

    auto dim_tag = buffer->create_tag();
    dim_tag->property_foreground().set_value("#666666");

    for (size_t li = 0; li < m_lines.size(); ++li) {
        const PvLine& line = m_lines[li];
        if (li > 0) buffer->insert(buffer->end(), "\n");

        const std::string score = " " + pv_score_text(line.mate, line.mate_moves, line.white_centipawns) + " ";
        auto score_tag = (line.mate ? (line.white_centipawns >= 0 ? score_pos_tag : score_neg_tag)
                          : line.white_centipawns >= 50 ? score_pos_tag
                          : line.white_centipawns <= -50 ? score_neg_tag
                          : score_eq_tag);
        buffer->insert_with_tag(buffer->end(), score, score_tag);

        for (size_t mi = 0; mi < line.moves.size(); ++mi) {
            buffer->insert(buffer->end(), " ");
            const int start_offset = buffer->get_char_count();
            auto move_tag = buffer->create_tag();
            const std::string token = format_move_token(line.moves[mi], mi == 0);
            buffer->insert_with_tag(buffer->end(), token, move_tag);
            const int end_offset = buffer->get_char_count();
            m_tag_hits[move_tag->gobj()] = Hit{li, mi, start_offset, end_offset};
        }

        if (line.truncated) {
            buffer->insert_with_tag(buffer->end(), " ...", dim_tag);
        }
    }
}

std::optional<PvLinesView::Hit> PvLinesView::hit_at(double x, double y) const {
    auto buffer = m_text.get_buffer();
    if (!buffer) return std::nullopt;

    int bx = 0;
    int by = 0;
    m_text.window_to_buffer_coords(Gtk::TextWindowType::WIDGET,
                                   static_cast<int>(x), static_cast<int>(y), bx, by);

    Gtk::TextBuffer::const_iterator iter;
    int trailing = 0;
    if (!m_text.get_iter_at_position(iter, trailing, bx, by)) {
        return std::nullopt;
    }

    for (const auto& tag : iter.get_tags()) {
        auto found = m_tag_hits.find(tag->gobj());
        if (found != m_tag_hits.end()) return found->second;
    }
    return std::nullopt;
}

void PvLinesView::set_hovered(const std::optional<Hit>& hit) {
    if (hit == m_hovered) return;

    auto buffer = m_text.get_buffer();
    if (buffer && m_hover_tag && m_hovered.has_value()) {
        buffer->remove_tag(m_hover_tag,
                           buffer->get_iter_at_offset(m_hovered->start_offset),
                           buffer->get_iter_at_offset(m_hovered->end_offset));
    }

    m_hovered = hit;

    if (!m_hovered.has_value()) {
        m_text.set_cursor(Glib::RefPtr<Gdk::Cursor>());
        hide_preview();
        return;
    }

    if (buffer && m_hover_tag) {
        buffer->apply_tag(m_hover_tag,
                          buffer->get_iter_at_offset(m_hovered->start_offset),
                          buffer->get_iter_at_offset(m_hovered->end_offset));
    }
    m_text.set_cursor(Gdk::Cursor::create("pointer"));
    show_preview_for(*m_hovered);
}

void PvLinesView::show_preview_for(const Hit& hit) {
    if (hit.line_index >= m_lines.size()) return;
    const PvLine& line = m_lines[hit.line_index];
    if (hit.move_index >= line.moves.size()) return;

    const PvMove& mv = line.moves[hit.move_index];
    m_preview_board.set_position(mv.fen_after, mv.uci, m_board_flipped);

    const std::string score = pv_score_text(line.mate, line.mate_moves, line.white_centipawns);
    m_preview_caption.set_markup("<b>" + Glib::Markup::escape_text(format_caption_move(mv)).raw() +
                                 "</b>  <span foreground=\"#555555\">(" +
                                 Glib::Markup::escape_text(score).raw() + ")</span>");

    auto buffer = m_text.get_buffer();
    if (!buffer) return;
    Gdk::Rectangle start_rect, end_rect;
    m_text.get_iter_location(buffer->get_iter_at_offset(hit.start_offset), start_rect);
    const int last_offset = std::max(hit.start_offset, hit.end_offset - 1);
    m_text.get_iter_location(buffer->get_iter_at_offset(last_offset), end_rect);

    int wx0 = 0, wy0 = 0, wx1 = 0, wy1 = 0;
    m_text.buffer_to_window_coords(Gtk::TextWindowType::WIDGET,
                                   start_rect.get_x(), start_rect.get_y(), wx0, wy0);
    m_text.buffer_to_window_coords(Gtk::TextWindowType::WIDGET,
                                   end_rect.get_x() + end_rect.get_width(),
                                   end_rect.get_y() + end_rect.get_height(), wx1, wy1);

    const int rect_w = std::max(1, wx1 - wx0);
    const int rect_h = std::max(1, wy1 - wy0);
    m_preview_popover.set_pointing_to(Gdk::Rectangle(wx0, wy0, rect_w, rect_h));
    if (!m_preview_popover.get_visible()) {
        m_preview_popover.popup();
    }
}

void PvLinesView::hide_preview() {
    if (m_preview_popover.get_visible()) {
        m_preview_popover.popdown();
    }
}
