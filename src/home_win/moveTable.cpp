#include "moveTable.h"

#include <gdkmm/display.h>
#include <gtkmm/adjustment.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/stylecontext.h>
#include <glibmm/main.h>

namespace {
// Column widths in characters, shared by the header and the rows so the columns
// line up, and fixed before the first move so the table never reflows mid-game.
constexpr int k_number_width = 3;
constexpr int k_move_width = 6;
} // namespace

MoveTable::MoveTable() {
    install_css();

    add_css_class("move-table");
    set_orientation(Gtk::Orientation::VERTICAL);
    set_spacing(0);

    m_header.append(*make_cell("#", k_number_width, true, "move-table-head"));
    m_header.append(*make_cell("White", k_move_width, false, "move-table-head"));
    m_header.append(*make_cell("Black", k_move_width, false, "move-table-head"));
    m_header.add_css_class("move-table-header");
    m_header.set_halign(Gtk::Align::FILL);

    m_body.add_css_class("move-table-body");
    m_body.set_vexpand(true);
    m_body.set_halign(Gtk::Align::FILL);

    m_scrolled.set_child(m_body);
    m_scrolled.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scrolled.set_vexpand(true);

    append(m_header);
    append(m_scrolled);
}

void MoveTable::install_css() {
    static bool installed = false;
    if (installed) return;
    installed = true;

    auto display = Gdk::Display::get_default();
    if (!display) return;

    auto css = Gtk::CssProvider::create();
    css->load_from_data(
        ".move-table {"
        "  border: 1px solid @borders;"
        "  border-radius: 8px;"
        "  background: @theme_base_color;"
        "}"
        ".move-table-header {"
        "  background: @theme_bg_color;"
        "  border-bottom: 1px solid @borders;"
        "  border-top-left-radius: 8px;"
        "  border-top-right-radius: 8px;"
        "  padding: 5px 8px;"
        "}"
        ".move-table-head { font-size: 11px; font-weight: 600; color: @theme_fg_color; }"
        ".move-table-body { padding: 3px 0; }"
        ".move-table-row { padding: 0 8px; min-height: 22px; }"
        ".move-table-row-zebra { background: @theme_bg_color; }"
        ".move-table-num { color: @theme_fg_color; font-size: 11px; }"
        // Every move cell carries the same padding, so highlighting one does not
        // change its width and the columns cannot shift.
        ".move-table-san { padding: 0 4px; border-radius: 4px; color: @theme_text_color; }"
        // Current-move styling follows the theme's selected-state colors.
        ".move-table-current { background: @theme_selected_bg_color; color: @theme_selected_fg_color; font-weight: bold; }"
    );

    Gtk::StyleContext::add_provider_for_display(
        display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

Gtk::Label* MoveTable::make_cell(const std::string& text, int width_chars, bool right_aligned,
                                const Glib::ustring& css_class) const {
    auto* label = Gtk::make_managed<Gtk::Label>(text);
    label->set_width_chars(width_chars);
    label->set_max_width_chars(width_chars);
    label->set_xalign(right_aligned ? 1.0f : 0.0f);
    label->set_hexpand(false);
    label->set_ellipsize(Pango::EllipsizeMode::END);
    label->add_css_class(css_class);
    return label;
}

void MoveTable::append_move(const std::string& san) {
    Gtk::Label* cell = nullptr;

    if (m_white_to_move) {
        const int move_number = static_cast<int>(m_rows.size()) + 1;

        auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
        row->add_css_class("move-table-row");
        if (move_number % 2 == 0) {
            row->add_css_class("move-table-row-zebra");
        }

        row->append(*make_cell(std::to_string(move_number) + ".", k_number_width, true,
                               "move-table-num"));
        auto* white = make_cell(san, k_move_width, false, "move-table-san");
        auto* black = make_cell("", k_move_width, false, "move-table-san");
        row->append(*white);
        row->append(*black);

        m_body.append(*row);
        m_rows.push_back({row, white, black});
        cell = white;
    } else {
        if (m_rows.empty()) return; // No row open: nothing to fill.
        Row& row = m_rows.back();
        row.black->set_text(san);
        cell = row.black;
    }

    if (m_current) {
        m_current->remove_css_class("move-table-current");
    }
    cell->add_css_class("move-table-current");
    m_current = cell;

    m_white_to_move = !m_white_to_move;

    // Scroll to the newest move once GTK has sized the rows. The adjustment is held
    // by reference for the length of the idle callback, so it cannot die mid-flight.
    auto adjustment = m_scrolled.get_vadjustment();
    Glib::signal_idle().connect_once([adjustment]() {
        adjustment->set_value(adjustment->get_upper());
    });
}

void MoveTable::remove_last_move() {
    if (m_rows.empty()) return;

    if (m_white_to_move) {
        // The newest ply is Black's move in the open row.
        Row& row = m_rows.back();
        row.black->set_text("");
        m_white_to_move = false;
        if (m_current) m_current->remove_css_class("move-table-current");
        m_current = row.white;
        m_current->add_css_class("move-table-current");
        return;
    }

    // The newest ply is White's move: drop the whole row and highlight the prior row's Black move.
    if (m_current) m_current->remove_css_class("move-table-current");
    m_current = nullptr;
    Row row = m_rows.back();
    m_body.remove(*row.box);
    m_rows.pop_back();
    m_white_to_move = true;
    if (!m_rows.empty()) {
        m_current = m_rows.back().black;
        m_current->add_css_class("move-table-current");
    }
}

void MoveTable::clear() {
    if (m_current) m_current->remove_css_class("move-table-current");
    m_current = nullptr;
    for (const Row& row : m_rows) m_body.remove(*row.box);
    m_rows.clear();
    m_white_to_move = true;
}
