#include "anal.h"
#include <gtk/gtk.h>

namespace {

std::string trimmed(const Glib::ustring& text) {
    std::string s = text.raw();
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

} // namespace

AnalyzeTab::AnalyzeTab() {
    set_margin(10);

    // -------------------------------------------------------------
    // FEN input: entry + Load (Enter works too), with an inline status line.
    // -------------------------------------------------------------
    m_fen_label.set_text("FEN");
    m_fen_entry.set_hexpand(true);
    m_fen_entry.set_placeholder_text("Paste a FEN, e.g. rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    m_fen_entry.signal_activate().connect(sigc::mem_fun(*this, &AnalyzeTab::on_load_fen));
    m_fen_button.signal_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_load_fen));

    m_fen_box.append(m_fen_label);
    m_fen_box.append(m_fen_entry);
    m_fen_box.append(m_fen_button);

    m_fen_status.set_xalign(0.0);
    m_fen_status.set_wrap(true);
    m_fen_status.set_use_markup(true);

    // -------------------------------------------------------------
    // PGN input: text area only. Loading a game is not implemented yet, so the
    // button is disabled rather than silently doing nothing.
    // -------------------------------------------------------------
    m_pgn_label.set_text("PGN");
    m_pgn_label.set_xalign(0.0);

    m_pgn_view.set_monospace(true);
    m_pgn_view.set_wrap_mode(Gtk::WrapMode::WORD_CHAR);
    m_pgn_view.set_margin(6);

    // Light border around the PGN text area.
    m_pgn_scrolled.add_css_class("pgn-frame");
    if (auto display = Gdk::Display::get_default()) {
        auto css = Gtk::CssProvider::create();
        css->load_from_data(
            ".pgn-frame { border: 1px solid #d0d0d0; border-radius: 6px; }"
            ".pgn-frame text { border-radius: 6px; }"
        );
        Gtk::StyleContext::add_provider_for_display(
            display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }

    m_pgn_scrolled.set_child(m_pgn_view);
    m_pgn_scrolled.set_policy(Gtk::PolicyType::AUTOMATIC, Gtk::PolicyType::AUTOMATIC);
    m_pgn_scrolled.set_size_request(-1, 120);
    m_pgn_scrolled.set_hexpand(true);

    m_pgn_button.set_halign(Gtk::Align::START);
    m_pgn_button.set_sensitive(false);
    m_pgn_button.set_tooltip_text("Loading a game from PGN is not implemented yet");

    // -------------------------------------------------------------
    // Right pane: the two inputs at the top, everything below left free for the
    // analysis panel that is still being designed.
    // -------------------------------------------------------------
    m_eval_region.set_size_request(320, 100);
    m_eval_region.append(m_fen_box);
    m_eval_region.append(m_fen_status);
    m_eval_region.append(m_pgn_label);
    m_eval_region.append(m_pgn_scrolled);
    m_eval_region.append(m_pgn_button);
    m_eval_region.append(m_reserved_space);
    m_reserved_space.set_vexpand(true);

    // Board on the left, the inputs on the right — the same shape as the Play tab.
    // The board keeps its own click-to-move behaviour; nothing listens for its moves.
    m_analyze_pane.set_start_child(m_board_analyze);
    m_analyze_pane.set_resize_start_child(true);
    m_analyze_pane.set_shrink_start_child(false);

    m_analyze_pane.set_end_child(m_eval_region);
    m_analyze_pane.set_resize_end_child(false);
    m_analyze_pane.set_shrink_end_child(false);

    m_analyze_pane.set_wide_handle(true);
    m_analyze_pane.set_hexpand(true);
    m_analyze_pane.set_vexpand(true);

    append(m_analyze_pane);

    // Give the board the larger share of the initial width.
    m_analyze_pane.set_position(460);
}

void AnalyzeTab::on_load_fen() {
    const std::string fen = trimmed(m_fen_entry.get_text());

    if (fen.empty()) {
        show_fen_status("Paste a FEN first.", false);
        return;
    }

    // The widget validates and keeps its position untouched on failure, so there is
    // no second probe of the logic library here.
    if (m_board_analyze.set_fen(fen)) {
        show_fen_status("Position loaded.", true);
    } else {
        show_fen_status("Not a legal FEN — the board is unchanged.", false);
    }
}

void AnalyzeTab::show_fen_status(const std::string& message, bool ok) {
    const char* colour = ok ? "#1a7f37" : "#c01c28";
    m_fen_status.set_markup("<span foreground=\"" + std::string(colour) + "\">" +
                            Glib::Markup::escape_text(message).raw() + "</span>");
}
