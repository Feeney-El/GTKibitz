#include "appearance_page.h"

#include "src/config/app_config.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>

namespace {

namespace fs = std::filesystem;

constexpr const char* kPieceRoot = "static/piece";

// A piece set is a directory under static/piece. The white king is the marker: the board needs all
// twelve files, so a folder that cannot even draw the king is not offered.
bool is_piece_set(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    return fs::exists(dir / "wK.svg", ec) || fs::exists(dir / "wK.png", ec);
}

// The white king of a set, so the buttons show what they choose. Empty when there is no file.
std::string preview_file(const std::string& id) {
    for (const char* extension : {".svg", ".png"}) {
        const std::string path = std::string(kPieceRoot) + "/" + id + "/wK" + extension;
        std::error_code ec;
        if (fs::exists(path, ec)) return path;
    }
    return {};
}

// "companion" is a directory name; "Companion" is a label.
std::string display_name(const std::string& id) {
    std::string label = id;
    if (!label.empty()) {
        label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
    }
    std::replace(label.begin(), label.end(), '_', ' ');
    return label;
}

} // namespace

AppearancePage::AppearancePage() : Gtk::Box(Gtk::Orientation::VERTICAL, 10) {
    set_margin(12);

    m_title.set_markup("<b>Appearance</b>");
    m_title.set_xalign(0.0);
    append(m_title);

    m_pieces_frame.set_label("Pieces");
    m_pieces_frame.set_child(m_pieces_body);

    m_pieces_hint.set_text("The pieces drawn on the board, in Play and Analyze.");
    m_pieces_hint.set_xalign(0.0);
    m_pieces_hint.add_css_class("dim-label");
    m_pieces_body.append(m_pieces_hint);

    const std::vector<PieceSet> sets = discover_piece_sets();
    const std::string current = AppConfig::instance().piece_set();

    if (sets.empty()) {
        auto* empty = Gtk::make_managed<Gtk::Label>(
            "No piece sets found. Add a folder with the twelve pieces under static/piece.");
        empty->set_xalign(0.0);
        empty->set_wrap(true);
        m_pieces_body.append(*empty);
    }

    // One radio button per set. The current one is marked before any handler is connected, so
    // opening the page does not report a change the user did not make.
    std::vector<std::pair<std::string, Gtk::CheckButton*>> buttons;
    Gtk::CheckButton* group = nullptr;
    for (const PieceSet& set : sets) {
        auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
        const std::string preview_path = preview_file(set.id);
        if (!preview_path.empty()) {
            auto* preview = Gtk::make_managed<Gtk::Image>();
            preview->set(preview_path);
            preview->set_pixel_size(28);
            row->append(*preview);
        }
        auto* label = Gtk::make_managed<Gtk::Label>(set.label);
        label->set_xalign(0.0);
        row->append(*label);

        auto* button = Gtk::make_managed<Gtk::CheckButton>();
        button->set_child(*row);
        if (group) {
            button->set_group(*group);
        } else {
            group = button;
        }
        if (set.id == current) button->set_active(true);
        buttons.emplace_back(set.id, button);
        m_choices.append(*button);
    }

    for (auto& [id, button] : buttons) {
        button->signal_toggled().connect([this, id = id, button]() {
            on_set_toggled(id, button->get_active());
        });
    }

    m_pieces_body.append(m_choices);
    append(m_pieces_frame);

    m_arrow_order_check.set_label("Arrow order");
    m_arrow_order_check.set_tooltip_text(
        "Number right-click thinking arrows 1, 2, 3… beside each arrow in the Play tab");
    m_arrow_order_check.set_active(AppConfig::instance().arrow_order());
    m_arrow_order_check.signal_toggled().connect(
        sigc::mem_fun(*this, &AppearancePage::on_arrow_order_toggled));
    append(m_arrow_order_check);

    m_arrow_order_hint.set_text("Shows 1, 2, 3… beside right-click arrows in Play, in the order drawn.");
    m_arrow_order_hint.set_xalign(0.0);
    m_arrow_order_hint.add_css_class("dim-label");
    append(m_arrow_order_hint);

    m_status.set_xalign(0.0);
    m_status.set_wrap(true);
    append(m_status);
}

std::vector<AppearancePage::PieceSet> AppearancePage::discover_piece_sets() const {
    std::vector<PieceSet> sets;

    std::error_code ec;
    for (fs::directory_iterator it(kPieceRoot, ec), end; !ec && it != end; it.increment(ec)) {
        if (!is_piece_set(it->path())) continue;
        PieceSet set;
        set.id = it->path().filename().string();
        set.label = display_name(set.id);
        sets.push_back(std::move(set));
    }

    std::sort(sets.begin(), sets.end(), [](const PieceSet& a, const PieceSet& b) {
        return a.label < b.label;
    });
    return sets;
}

void AppearancePage::on_set_toggled(const std::string& id, bool active) {
    if (!active) return; // the other buttons in the group turning off is not a choice

    if (!AppConfig::instance().set_piece_set(id)) {
        set_status("Could not save the piece set — check that " +
                       AppConfig::instance().path() + " is writable.",
                   false);
        return;
    }
    set_status("Pieces: " + display_name(id) + ".", true);
}

void AppearancePage::on_arrow_order_toggled() {
    const bool enabled = m_arrow_order_check.get_active();
    if (!AppConfig::instance().set_arrow_order(enabled)) {
        m_arrow_order_check.set_active(AppConfig::instance().arrow_order());
        set_status("Could not save the arrow order setting — check that " +
                       AppConfig::instance().path() + " is writable.",
                   false);
        return;
    }
    set_status(enabled ? "Arrow order: on." : "Arrow order: off.", true);
}

void AppearancePage::set_status(const std::string& message, bool ok) {
    const char* colour = ok ? "#1a7f37" : "#c01c28";
    m_status.set_markup("<span foreground=\"" + std::string(colour) + "\">" +
                        Glib::Markup::escape_text(message).raw() + "</span>");
}
