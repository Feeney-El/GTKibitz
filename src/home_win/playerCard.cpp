#include "playerCard.h"

#include <gdkmm/display.h>
#include <gtkmm/adjustment.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/stylecontext.h>

#include <array>

namespace {

// name, initial minutes, increment seconds
struct Preset {
    const char* label;
    int minutes;
    int seconds;
};

constexpr std::array<Preset, 4> k_presets{{
    {"1|0", 1, 0},
    {"3|2", 3, 2},
    {"10|5", 10, 5},
    {"30|0", 30, 0},
}};

constexpr int k_custom_preset = static_cast<int>(k_presets.size());

Gtk::Label* make_field_label(const Glib::ustring& text) {
    auto* label = Gtk::make_managed<Gtk::Label>(text);
    label->add_css_class("field-label");
    label->set_xalign(0.0f);
    return label;
}

} // namespace

PlayerCard::PlayerCard(const Glib::ustring& title, bool plays_white)
    : m_title(title), m_plays_white(plays_white) {
    install_css();

    add_css_class("player-card");
    set_child(m_root);

    build_header();
    build_identity_row();
    build_engine_page();
    build_human_page();

    m_stack.set_transition_type(Gtk::StackTransitionType::CROSSFADE);
    m_stack.add(m_engine_page, "engine");
    m_stack.add(m_human_page, "human");

    m_body.append(m_identity_row);
    m_body.append(m_stack);

    m_root.append(m_header);
    m_root.append(m_body);

    // Connected only now that the stack has its pages: the initial set_selected()
    // above must not switch pages on an empty stack.
    m_type.property_selected().signal_changed().connect([this]() { on_type_selected(); });
    on_type_selected();
}

void PlayerCard::install_css() {
    static bool installed = false;
    if (installed) return;
    installed = true;

    auto display = Gdk::Display::get_default();
    if (!display) return;

    auto css = Gtk::CssProvider::create();
    css->load_from_data(
        ".player-card {"
        "  border: 1px solid #d0d0d0;"
        "  border-radius: 10px;"
        "  background: #ffffff;"
        "}"
        ".player-card-header {"
        "  background: #f6f6f6;"
        "  border-bottom: 1px solid #e6e6e6;"
        "  border-top-left-radius: 10px;"
        "  border-top-right-radius: 10px;"
        "  padding: 6px 10px;"
        "}"
        ".player-title { font-weight: bold; }"
        ".player-summary { color: #6b6b6b; font-size: 11px; }"
        ".colour-badge {"
        "  border-radius: 4px;"
        "  padding: 0 6px;"
        "  font-size: 11px;"
        "  font-weight: bold;"
        "}"
        ".colour-badge-white { background: #ffffff; color: #222222; border: 1px solid #bbbbbb; }"
        ".colour-badge-black { background: #222222; color: #ffffff; }"
        ".field-label { font-size: 11px; color: #6b6b6b; }"
        ".preset-chip {"
        "  border-radius: 999px;"
        "  border: 1px solid #cccccc;"
        "  background: #ffffff;"
        "  padding: 0 10px;"
        "  font-size: 11px;"
        "  min-height: 22px;"
        "}"
        ".preset-chip-active {"
        "  background: #1f1f1f;"
        "  border-color: #1f1f1f;"
        "  color: #ffffff;"
        "}"
    );

    Gtk::StyleContext::add_provider_for_display(
        display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

void PlayerCard::build_header() {
    m_header.add_css_class("player-card-header");

    m_colour_badge.set_text(m_plays_white ? "W" : "B");
    m_colour_badge.add_css_class("colour-badge");
    m_colour_badge.add_css_class(m_plays_white ? "colour-badge-white" : "colour-badge-black");
    m_colour_badge.set_valign(Gtk::Align::CENTER);

    m_title_label.set_text(m_title);
    m_title_label.add_css_class("player-title");
    m_title_label.set_xalign(0.0f);
    m_title_label.set_hexpand(true);

    m_summary.add_css_class("player-summary");

    m_header.append(m_colour_badge);
    m_header.append(m_title_label);
    m_header.append(m_summary);
}

void PlayerCard::build_identity_row() {
    m_identity_row.set_halign(Gtk::Align::FILL);

    m_name.set_placeholder_text(m_plays_white ? "White player" : "Black player");
    m_name.set_hexpand(true);
    m_name.signal_changed().connect([this]() { update_summary(); });

    m_types = Gtk::StringList::create({"Human", "Engine"});
    m_type.set_model(m_types);
    m_type.set_selected(0); // Human, same default as before

    m_identity_row.append(m_name);
    m_identity_row.append(m_type);
}

void PlayerCard::build_engine_page() {
    m_engine_names = Gtk::StringList::create({});
    m_engine_choice.set_model(m_engine_names);
    m_engine_choice.set_hexpand(true);
    m_engine_choice.set_tooltip_text("Engine that plays this side, from Setup");
    m_engine_choice.property_selected().signal_changed().connect(
        [this]() { m_signal_engine_changed.emit(); });
    m_engine_choice_row.append(*make_field_label("Engine"));
    m_engine_choice_row.append(m_engine_choice);
    m_engine_page.append(m_engine_choice_row);

    // Strength
    m_elo_row.append(*make_field_label("Strength"));

    m_elo.set_adjustment(Gtk::Adjustment::create(1100, 600, 3000, 50, 200, 0));
    m_elo.set_draw_value(false);
    m_elo.set_hexpand(true);
    m_elo.set_valign(Gtk::Align::CENTER);
    m_elo.signal_value_changed().connect([this]() {
        update_summary();
        m_signal_search_settings_changed.emit();
    });

    m_elo_label.set_text("Elo 1100");
    m_elo_label.set_width_chars(9);
    m_elo_label.set_xalign(1.0f);

    m_elo_row.append(m_elo);
    m_elo_row.append(m_elo_label);

    // Search
    m_depth.set_range(1, 30);
    m_depth.set_value(15);
    m_depth.set_increments(1, 5);
    m_depth.set_numeric(true);
    m_depth.set_tooltip_text("Search depth for engines that support it");

    m_threads.set_range(1, 8);
    m_threads.set_value(1);
    m_threads.set_numeric(true);
    m_threads.set_tooltip_text("Search threads");

    m_hash.set_range(16, 2048);
    m_hash.set_value(128);
    m_hash.set_increments(16, 128);
    m_hash.set_numeric(true);
    m_hash.set_tooltip_text("Transposition table size in MB");

    m_search_row.append(*make_field_label("Depth"));
    m_search_row.append(m_depth);
    m_search_row.append(*make_field_label("Threads"));
    m_search_row.append(m_threads);
    m_search_row.append(*make_field_label("Hash MB"));
    m_search_row.append(m_hash);
    m_search_row.set_valign(Gtk::Align::CENTER);

    m_depth.signal_value_changed().connect([this]() {
        update_summary();
        m_signal_search_settings_changed.emit();
    });
    m_threads.signal_value_changed().connect([this]() {
        update_summary();
        m_signal_search_settings_changed.emit();
    });
    m_hash.signal_value_changed().connect([this]() {
        update_summary();
        m_signal_search_settings_changed.emit();
    });

    m_engine_page.append(m_elo_row);
    m_engine_page.append(m_search_row);
}

void PlayerCard::build_human_page() {
    m_preset_row.set_halign(Gtk::Align::START);

    for (int i = 0; i < static_cast<int>(k_presets.size()); ++i) {
        auto* chip = Gtk::make_managed<Gtk::Button>(k_presets[static_cast<size_t>(i)].label);
        chip->add_css_class("preset-chip");
        chip->set_halign(Gtk::Align::CENTER);
        chip->set_valign(Gtk::Align::CENTER);
        chip->set_tooltip_text("Minutes|increment seconds");
        chip->signal_clicked().connect([this, i]() { on_preset_selected(i); });
        m_preset_row.append(*chip);
        m_chips.push_back(chip);
    }

    auto* custom = Gtk::make_managed<Gtk::Button>("Custom");
    custom->add_css_class("preset-chip");
    custom->set_valign(Gtk::Align::CENTER);
    custom->signal_clicked().connect([this]() { on_preset_selected(k_custom_preset); });
    m_preset_row.append(*custom);
    m_chips.push_back(custom);

    // Clock
    m_initial.set_range(1, 180);
    m_initial.set_value(k_presets[1].minutes);
    m_initial.set_increments(1, 5);
    m_initial.set_numeric(true);

    m_increment.set_range(0, 60);
    m_increment.set_value(k_presets[1].seconds);
    m_increment.set_increments(1, 5);
    m_increment.set_numeric(true);

    m_initial.signal_value_changed().connect([this]() { update_summary(); });
    m_increment.signal_value_changed().connect([this]() { update_summary(); });

    m_clock_row.set_valign(Gtk::Align::CENTER);
    m_clock_row.append(*make_field_label("Minutes"));
    m_clock_row.append(m_initial);
    m_clock_row.append(*make_field_label("Increment (s)"));
    m_clock_row.append(m_increment);

    m_human_page.append(m_preset_row);
    m_human_page.append(m_clock_row);

    update_chip_styles();
}

void PlayerCard::on_type_selected() {
    const bool engine = is_engine();

    m_stack.set_visible_child(engine ? "engine" : "human");
    if (!engine) {
        // Custom clocks are only editable without a preset; presets stay locked
        // until the user picks Custom.
        const bool custom = (m_active_preset == k_custom_preset);
        m_initial.set_sensitive(custom);
        m_increment.set_sensitive(custom);
    }

    update_summary();
    m_signal_type_changed.emit();
}

void PlayerCard::on_preset_selected(int index) {
    m_active_preset = index;

    const bool custom = (index == k_custom_preset);
    if (!custom) {
        const auto& preset = k_presets[static_cast<size_t>(index)];
        m_initial.set_value(preset.minutes);
        m_increment.set_value(preset.seconds);
    }
    m_initial.set_sensitive(custom);
    m_increment.set_sensitive(custom);

    update_chip_styles();
    update_summary();
}

void PlayerCard::update_chip_styles() {
    for (int i = 0; i < static_cast<int>(m_chips.size()); ++i) {
        if (i == m_active_preset) {
            m_chips[static_cast<size_t>(i)]->add_css_class("preset-chip-active");
        } else {
            m_chips[static_cast<size_t>(i)]->remove_css_class("preset-chip-active");
        }
    }
}

void PlayerCard::update_summary() {
    const Glib::ustring name = m_name.get_text();

    const std::string plain_name = name.raw();
    const std::string clock = std::to_string(initial_minutes()) + "+" +
                              std::to_string(increment_seconds());

    if (is_engine()) {
        const std::string depth_text = "depth " + std::to_string(depth());
        m_elo_label.set_text("Elo " + std::to_string(elo()));
        m_summary.set_text(plain_name.empty() ? "Engine · " + depth_text
                                              : plain_name + " · " + depth_text);
    } else {
        // The header stays informative: for a human the clock reads like a scoreboard.
        m_summary.set_text(plain_name.empty() ? clock : plain_name + " · " + clock);
    }
}

void PlayerCard::set_locked(bool locked) {
    // The player type and time control are fixed once the clocks run. An engine's
    // search settings stay editable: changing depth/threads/hash mid-game is useful,
    // and ChessboardTab restarts a search that is already running when they change.
    m_identity_row.set_sensitive(!locked);
    m_human_page.set_sensitive(!locked);
}

bool PlayerCard::is_engine() const {
    return m_type.get_selected() == 1;
}

std::string PlayerCard::player_name() const {
    return m_name.get_text().raw();
}

int PlayerCard::elo() const {
    return static_cast<int>(m_elo.get_value());
}

int PlayerCard::depth() const {
    return m_depth.get_value_as_int();
}

int PlayerCard::threads() const {
    return m_threads.get_value_as_int();
}

int PlayerCard::hash_mb() const {
    return m_hash.get_value_as_int();
}

int PlayerCard::initial_minutes() const {
    return m_initial.get_value_as_int();
}

int PlayerCard::increment_seconds() const {
    return m_increment.get_value_as_int();
}

void PlayerCard::set_engine_names(const std::vector<std::string>& names) {
    const std::string keep = selected_engine_name();
    m_engine_names->splice(0, m_engine_names->get_n_items(), {});
    for (const auto& name : names) m_engine_names->append(name);

    guint index = 0;
    for (guint i = 0; i < names.size(); ++i) {
        if (names[i] == keep) index = i;
    }
    if (!names.empty()) m_engine_choice.set_selected(index);
}

std::string PlayerCard::selected_engine_name() const {
    const guint index = m_engine_choice.get_selected();
    if (index == GTK_INVALID_LIST_POSITION || index >= m_engine_names->get_n_items()) return "";
    return m_engine_names->get_string(index);
}

sigc::signal<void()> PlayerCard::signal_engine_changed() {
    return m_signal_engine_changed;
}

sigc::signal<void()> PlayerCard::signal_search_settings_changed() {
    return m_signal_search_settings_changed;
}

sigc::signal<void()> PlayerCard::signal_type_changed() {
    return m_signal_type_changed;
}
