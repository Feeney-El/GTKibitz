#include "playerCard.h"

#include <gdkmm/display.h>
#include <gtkmm/adjustment.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/stylecontext.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <sstream>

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

constexpr guint kLimitDepth = 0;
constexpr guint kLimitNodes = 1;
constexpr guint kLimitTime = 2;
constexpr guint kLimitEngineDefault = 3;

Gtk::Label* make_field_label(const Glib::ustring& text) {
    auto* label = Gtk::make_managed<Gtk::Label>(text);
    label->add_css_class("field-label");
    label->set_xalign(0.0f);
    return label;
}

bool iequals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool is_card_synced_option(const std::string& name) {
    return iequals(name, "Threads") || iequals(name, "Hash") ||
           iequals(name, "UCI_LimitStrength") || iequals(name, "UCI_Elo");
}

bool parse_positive_int(const std::string& text, int& out) {
    try {
        size_t pos = 0;
        const long long v = std::stoll(text, &pos);
        if (pos != text.size() || v <= 0 || v > 1000000000LL) return false;
        out = static_cast<int>(v);
        return true;
    } catch (...) {
        return false;
    }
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
        "  border: 1px solid @borders;"
        "  border-radius: 10px;"
        "  background: @theme_base_color;"
        "}"
        ".player-card-header {"
        "  background: @theme_bg_color;"
        "  border-bottom: 1px solid @borders;"
        "  border-top-left-radius: 10px;"
        "  border-top-right-radius: 10px;"
        "  padding: 6px 10px;"
        "}"
        ".player-title { font-weight: bold; }"
        ".player-summary { color: @theme_fg_color; font-size: 11px; }"
        ".colour-badge {"
        "  border-radius: 4px;"
        "  padding: 0 6px;"
        "  font-size: 11px;"
        "  font-weight: bold;"
        "}"
        ".colour-badge-white { background: @theme_base_color; color: @theme_text_color; border: 1px solid @borders; }"
        ".colour-badge-black { background: @theme_selected_bg_color; color: @theme_selected_fg_color; }"
        ".field-label { font-size: 11px; color: @theme_fg_color; }"
        ".preset-chip {"
        "  border-radius: 999px;"
        "  border: 1px solid @borders;"
        "  background: @theme_base_color;"
        "  color: @theme_text_color;"
        "  padding: 0 10px;"
        "  font-size: 11px;"
        "  min-height: 22px;"
        "}"
        ".preset-chip-active {"
        "  background: @theme_selected_bg_color;"
        "  border-color: @theme_selected_bg_color;"
        "  color: @theme_selected_fg_color;"
        "}"
        // Breeze's negative margins on scrollbar sliders produce -2px minimum
        // sizes in GTK 4.18. Keep the theme's colours without the invalid size.
        "scrollbar slider { margin: 0; }");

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

    m_uci_button.set_tooltip_text("Configure all UCI options declared by the selected engine");
    m_uci_button.set_valign(Gtk::Align::CENTER);
    m_uci_button.signal_clicked().connect(
        [this]() { m_signal_uci_options_requested.emit(); });

    m_engine_choice_row.append(*make_field_label("Engine"));
    m_engine_choice_row.append(m_engine_choice);
    m_engine_choice_row.append(m_uci_button);
    m_engine_page.append(m_engine_choice_row);

    // Strength (optional UCI_LimitStrength + UCI_Elo)
    m_limit_strength.set_active(false);
    m_limit_strength.set_valign(Gtk::Align::CENTER);
    m_limit_strength.set_tooltip_text("Enable UCI_LimitStrength and cap the engine to the chosen Elo");
    m_limit_strength.signal_toggled().connect([this]() {
        m_elo.set_sensitive(m_limit_strength.get_active());
        if (m_updating_controls) return;
        erase_uci_override_ci("UCI_LimitStrength");
        update_uci_button();
        update_summary();
        m_signal_search_settings_changed.emit();
    });

    m_elo.set_adjustment(Gtk::Adjustment::create(1500, 600, 3200, 50, 200, 0));
    m_elo.set_digits(0);
    m_elo.set_round_digits(0);
    m_elo.set_draw_value(false);
    m_elo.set_hexpand(true);
    m_elo.set_valign(Gtk::Align::CENTER);
    m_elo.set_sensitive(false);
    m_elo.signal_value_changed().connect([this]() {
        if (m_updating_controls) return;
        erase_uci_override_ci("UCI_Elo");
        update_uci_button();
        update_summary();
        m_signal_search_settings_changed.emit();
    });

    m_elo_label.set_text("Full");
    m_elo_label.set_width_chars(8);
    m_elo_label.set_xalign(1.0f);

    m_elo_row.append(m_limit_strength);
    m_elo_row.append(m_elo);
    m_elo_row.append(m_elo_label);
    m_elo_row.set_visible(false);

    // Search limit (Depth / Nodes / Time (ms) / Engine default)
    m_limit_modes = Gtk::StringList::create({"Depth", "Nodes", "Time (ms)", "Engine default"});
    m_limit_mode.set_model(m_limit_modes);
    m_limit_mode.set_selected(kLimitDepth);
    m_limit_mode.set_tooltip_text("How each engine move is bounded: depth, node count, move time, or Setup's go command");
    m_limit_mode.property_selected().signal_changed().connect([this]() { on_limit_mode_changed(); });

    m_limit_value.set_range(1, 99);
    m_limit_value.set_value(m_depth_value);
    m_limit_value.set_increments(1, 5);
    m_limit_value.set_numeric(true);
    m_limit_value.set_hexpand(true);
    m_limit_value.set_tooltip_text("Limit value for the selected search limit mode");
    m_limit_value.signal_value_changed().connect([this]() { on_limit_value_changed(); });

    m_limit_row.set_valign(Gtk::Align::CENTER);
    m_limit_row.append(*make_field_label("Limit"));
    m_limit_row.append(m_limit_mode);
    m_limit_row.append(m_limit_value);

    // Resources (Threads & Hash)
    m_threads.set_range(1, 128);
    m_threads.set_value(1);
    m_threads.set_increments(1, 4);
    m_threads.set_numeric(true);
    m_threads.set_tooltip_text("Search threads (UCI Threads option)");

    m_hash.set_range(1, 32768);
    m_hash.set_value(128);
    m_hash.set_increments(16, 128);
    m_hash.set_numeric(true);
    m_hash.set_tooltip_text("Transposition table size in MB (UCI Hash option)");

    m_threads_label = make_field_label("Threads");
    m_hash_label = make_field_label("Hash MB");
    m_search_row.append(*m_threads_label);
    m_search_row.append(m_threads);
    m_search_row.append(*m_hash_label);
    m_search_row.append(m_hash);
    m_search_row.set_valign(Gtk::Align::CENTER);
    m_threads_label->set_visible(false);
    m_threads.set_visible(false);
    m_hash_label->set_visible(false);
    m_hash.set_visible(false);
    m_search_row.set_visible(false);

    m_threads.signal_value_changed().connect([this]() {
        if (m_updating_controls) return;
        erase_uci_override_ci("Threads");
        update_uci_button();
        update_summary();
        m_signal_search_settings_changed.emit();
    });
    m_hash.signal_value_changed().connect([this]() {
        if (m_updating_controls) return;
        erase_uci_override_ci("Hash");
        update_uci_button();
        update_summary();
        m_signal_search_settings_changed.emit();
    });

    m_random_modes = Gtk::StringList::create({"Off", "Low", "Medium", "High"});
    m_random_mode.set_model(m_random_modes);
    m_random_mode.set_selected(0);
    m_random_mode.set_hexpand(true);
    m_random_mode.set_tooltip_text(
        "Sample moves randomly from the engine's top MultiPV lines "
        "(Off = deterministic; Low = slight variety; Medium/High = more variety and softer play)");
    m_random_mode.property_selected().signal_changed().connect([this]() {
        if (m_updating_controls) return;
        update_summary();
        m_signal_search_settings_changed.emit();
    });

    m_random_row.set_valign(Gtk::Align::CENTER);
    m_random_row.append(*make_field_label("Random"));
    m_random_row.append(m_random_mode);
    m_random_row.set_visible(false);

    m_engine_page.append(m_elo_row);
    m_engine_page.append(m_limit_row);
    m_engine_page.append(m_search_row);
    m_engine_page.append(m_random_row);
    update_uci_button();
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

void PlayerCard::on_limit_mode_changed() {
    const guint selected = m_limit_mode.get_selected();
    const bool prev = m_updating_controls;
    m_updating_controls = true;

    if (selected == kLimitDepth) {
        m_limit_value.set_sensitive(true);
        m_limit_value.set_range(1, 99);
        m_limit_value.set_increments(1, 5);
        m_limit_value.set_value(m_depth_value);
        m_limit_value.set_tooltip_text("Search depth in plies (go depth N)");
    } else if (selected == kLimitNodes) {
        m_limit_value.set_sensitive(true);
        m_limit_value.set_range(1, 1000000000);
        m_limit_value.set_increments(1000, 10000);
        m_limit_value.set_value(m_nodes_value);
        m_limit_value.set_tooltip_text("Maximum nodes to search per move (go nodes N)");
    } else if (selected == kLimitTime) {
        m_limit_value.set_sensitive(true);
        m_limit_value.set_range(10, 3600000);
        m_limit_value.set_increments(100, 1000);
        m_limit_value.set_value(m_time_ms_value);
        m_limit_value.set_tooltip_text("Move time in milliseconds (go movetime N)");
    } else {
        m_limit_value.set_sensitive(false);
        m_limit_value.set_tooltip_text("Uses the engine's configured go command from Setup");
    }

    m_updating_controls = prev;
    if (m_updating_controls) return;
    update_summary();
    m_signal_search_settings_changed.emit();
}

void PlayerCard::on_limit_value_changed() {
    if (m_updating_controls) return;
    const int val = m_limit_value.get_value_as_int();
    const guint selected = m_limit_mode.get_selected();
    if (selected == kLimitDepth) m_depth_value = val;
    else if (selected == kLimitNodes) m_nodes_value = val;
    else if (selected == kLimitTime) m_time_ms_value = val;
    update_summary();
    m_signal_search_settings_changed.emit();
}

void PlayerCard::apply_engine_default_limit(const std::string& go_template) {
    const bool prev = m_updating_controls;
    m_updating_controls = true;

    std::istringstream iss(go_template);
    std::string kw_go, kind, arg, extra;
    int parsed = 0;
    if (go_template.empty()) {
        m_limit_mode.set_selected(kLimitDepth);
    } else if ((iss >> kw_go >> kind >> arg) && kw_go == "go" && !(iss >> extra)) {
        if (kind == "depth" && arg == "{depth}") {
            m_limit_mode.set_selected(kLimitDepth);
        } else if (kind == "depth" && parse_positive_int(arg, parsed)) {
            m_depth_value = std::clamp(parsed, 1, 99);
            m_limit_mode.set_selected(kLimitDepth);
        } else if (kind == "nodes" && parse_positive_int(arg, parsed)) {
            m_nodes_value = std::clamp(parsed, 1, 1000000000);
            m_limit_mode.set_selected(kLimitNodes);
        } else if (kind == "movetime" && parse_positive_int(arg, parsed)) {
            m_time_ms_value = std::clamp(parsed, 10, 3600000);
            m_limit_mode.set_selected(kLimitTime);
        } else {
            m_limit_mode.set_selected(kLimitEngineDefault);
        }
    } else {
        m_limit_mode.set_selected(kLimitEngineDefault);
    }

    on_limit_mode_changed();
    m_updating_controls = prev;
    update_summary();
}

void PlayerCard::erase_uci_override_ci(const std::string& name) {
    for (auto it = m_uci_overrides.begin(); it != m_uci_overrides.end();) {
        if (iequals(it->first, name)) it = m_uci_overrides.erase(it);
        else ++it;
    }
}

void PlayerCard::update_uci_button() {
    int extra_count = 0;
    std::string tooltip = "Configure all UCI options declared by the selected engine";
    for (const auto& [name, value] : m_uci_overrides) {
        if (!is_card_synced_option(name)) ++extra_count;
    }
    if (extra_count > 0) {
        m_uci_button.set_label("UCI (" + std::to_string(extra_count) + ")");
        tooltip += "\nCustom overrides:";
        for (const auto& [name, value] : m_uci_overrides) {
            if (!is_card_synced_option(name)) {
                tooltip += "\n  " + name + " = " + (value.empty() ? "<empty>" : value);
            }
        }
    } else {
        m_uci_button.set_label("UCI…");
    }
    m_uci_button.set_tooltip_text(tooltip);
}

void PlayerCard::set_uci_overrides(const std::map<std::string, std::string>& overrides) {
    const bool prev = m_updating_controls;
    m_updating_controls = true;

    m_uci_overrides = overrides;
    for (const auto& [name, value] : m_uci_overrides) {
        if (iequals(name, "Threads")) {
            int v = 0;
            if (m_threads_supported && parse_positive_int(value, v)) {
                m_threads.set_value(std::clamp(v, m_threads_min, m_threads_max));
            }
        } else if (iequals(name, "Hash")) {
            int v = 0;
            if (m_hash_supported && parse_positive_int(value, v)) {
                m_hash.set_value(std::clamp(v, m_hash_min, m_hash_max));
            }
        } else if (iequals(name, "UCI_LimitStrength")) {
            if (m_elo_supported) {
                const bool active = (value == "true");
                m_limit_strength.set_active(active);
                m_elo.set_sensitive(active);
            }
        } else if (iequals(name, "UCI_Elo")) {
            int v = 0;
            if (m_elo_supported && parse_positive_int(value, v)) {
                m_elo.set_value(std::clamp(v, m_elo_min, m_elo_max));
            }
        }
    }

    m_updating_controls = prev;
    update_uci_button();
    update_summary();
    m_signal_search_settings_changed.emit();
}

void PlayerCard::clear_uci_overrides() {
    if (m_uci_overrides.empty()) return;
    m_uci_overrides.clear();
    update_uci_button();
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
        m_elo_label.set_text(limit_strength() ? ("Elo " + std::to_string(elo())) : "Full");
        std::string limit_text;
        const SearchLimit limit = search_limit();
        switch (limit.mode) {
        case SearchLimitMode::Depth:
            limit_text = "depth " + std::to_string(limit.value);
            break;
        case SearchLimitMode::Nodes:
            limit_text = std::to_string(limit.value) + " nodes";
            break;
        case SearchLimitMode::Time:
            limit_text = std::to_string(limit.value) + " ms";
            break;
        case SearchLimitMode::EngineDefault:
        case SearchLimitMode::Unlimited:
        default:
            limit_text = "default";
            break;
        }
        const char* const rand_tag[] = {"", " · Low rand", " · Med rand", " · High rand"};
        const int rand_idx = std::clamp(randomness(), 0, 3);
        const std::string detail = limit_text + rand_tag[rand_idx];
        m_summary.set_text(plain_name.empty() ? "Engine · " + detail
                                              : plain_name + " · " + detail);
    } else {
        // The header stays informative: for a human the clock reads like a scoreboard.
        m_summary.set_text(plain_name.empty() ? clock : plain_name + " · " + clock);
    }
}

void PlayerCard::set_locked(bool locked) {
    // The player type and time control are fixed once the clocks run. An engine's
    // search settings stay editable: changing depth/nodes/time/threads/hash/UCI options
    // mid-game is useful, and ChessboardTab restarts a search that is already running.
    m_identity_row.set_sensitive(!locked);
    m_human_page.set_sensitive(!locked);
}

bool PlayerCard::is_engine() const {
    return m_type.get_selected() == 1;
}

std::string PlayerCard::player_name() const {
    return m_name.get_text().raw();
}

void PlayerCard::set_engine_capabilities(const EngineCardCapabilities& caps) {
    const bool prev = m_updating_controls;
    m_updating_controls = true;

    if (!caps.elo_supported || caps.elo_max <= caps.elo_min) {
        m_elo_supported = false;
        m_limit_strength.set_active(false);
        m_elo.set_sensitive(false);
        m_elo_row.set_visible(false);
    } else {
        m_elo_supported = true;
        m_elo_min = caps.elo_min;
        m_elo_max = caps.elo_max;

        const int span = caps.elo_max - caps.elo_min;
        const double step = span >= 500 ? 50.0 : (span >= 100 ? 10.0 : 1.0);
        const double page = span >= 500 ? 200.0 : (span >= 100 ? 50.0 : 10.0);
        const int initial = std::clamp(caps.elo_default, caps.elo_min, caps.elo_max);
        m_elo.set_adjustment(
            Gtk::Adjustment::create(initial, caps.elo_min, caps.elo_max, step, page, 0));
        m_limit_strength.set_active(caps.elo_active_default);
        m_elo.set_sensitive(caps.elo_active_default);

        const std::string tip = "Enable UCI_LimitStrength and cap the engine to the chosen Elo (" +
                                std::to_string(caps.elo_min) + "–" +
                                std::to_string(caps.elo_max) + ")";
        m_limit_strength.set_tooltip_text(tip);
        m_elo.set_tooltip_text("UCI_Elo (" + std::to_string(caps.elo_min) + "–" +
                               std::to_string(caps.elo_max) + ")");
        m_elo_row.set_visible(true);
    }

    if (!caps.threads_supported || caps.threads_max <= caps.threads_min) {
        m_threads_supported = false;
        if (m_threads_label) m_threads_label->set_visible(false);
        m_threads.set_visible(false);
    } else {
        m_threads_supported = true;
        m_threads_min = caps.threads_min;
        m_threads_max = caps.threads_max;
        m_threads.set_range(caps.threads_min, caps.threads_max);
        m_threads.set_increments(1, (caps.threads_max - caps.threads_min) >= 4 ? 4 : 1);
        m_threads.set_value(std::clamp(caps.threads_default, caps.threads_min, caps.threads_max));
        m_threads.set_tooltip_text("Search threads (UCI Threads: " +
                                   std::to_string(caps.threads_min) + "–" +
                                   std::to_string(caps.threads_max) + ")");
        if (m_threads_label) m_threads_label->set_visible(true);
        m_threads.set_visible(true);
    }

    if (!caps.hash_supported || caps.hash_max <= caps.hash_min) {
        m_hash_supported = false;
        if (m_hash_label) m_hash_label->set_visible(false);
        m_hash.set_visible(false);
    } else {
        m_hash_supported = true;
        m_hash_min = caps.hash_min;
        m_hash_max = caps.hash_max;
        const int span = caps.hash_max - caps.hash_min;
        m_hash.set_range(caps.hash_min, caps.hash_max);
        m_hash.set_increments(span >= 16 ? 16 : 1, span >= 128 ? 128 : std::max(1, span / 4));
        m_hash.set_value(std::clamp(caps.hash_default, caps.hash_min, caps.hash_max));
        m_hash.set_tooltip_text("Transposition table size in MB (UCI Hash: " +
                                std::to_string(caps.hash_min) + "–" +
                                std::to_string(caps.hash_max) + ")");
        if (m_hash_label) m_hash_label->set_visible(true);
        m_hash.set_visible(true);
    }

    m_search_row.set_visible(m_threads_supported || m_hash_supported);

    if (!caps.multipv_supported || caps.multipv_max <= 1) {
        m_multipv_supported = false;
        m_multipv_max = 1;
        m_random_mode.set_selected(0);
        m_random_row.set_visible(false);
    } else {
        m_multipv_supported = true;
        m_multipv_max = caps.multipv_max;
        m_random_row.set_visible(true);
    }

    m_updating_controls = prev;
    update_summary();
}

bool PlayerCard::elo_supported() const {
    return m_elo_supported;
}

bool PlayerCard::threads_supported() const {
    return m_threads_supported;
}

bool PlayerCard::hash_supported() const {
    return m_hash_supported;
}

bool PlayerCard::multipv_supported() const {
    return m_multipv_supported;
}

int PlayerCard::multipv_max() const {
    return m_multipv_max;
}

int PlayerCard::randomness() const {
    if (!m_multipv_supported) return 0;
    const guint selected = m_random_mode.get_selected();
    if (selected == GTK_INVALID_LIST_POSITION || selected > 3) return 0;
    return static_cast<int>(selected);
}

void PlayerCard::commit_inputs() {
    if (m_limit_value.get_sensitive()) m_limit_value.update();
    if (m_threads_supported) m_threads.update();
    if (m_hash_supported) m_hash.update();
}

bool PlayerCard::limit_strength() const {
    return m_elo_supported && m_limit_strength.get_active();
}

int PlayerCard::elo() const {
    return static_cast<int>(std::lround(m_elo.get_value()));
}

int PlayerCard::depth() const {
    return m_depth_value;
}

SearchLimit PlayerCard::search_limit() const {
    const guint selected = m_limit_mode.get_selected();
    if (selected == kLimitDepth) {
        return SearchLimit{SearchLimitMode::Depth, m_limit_value.get_value_as_int()};
    }
    if (selected == kLimitNodes) {
        return SearchLimit{SearchLimitMode::Nodes, m_limit_value.get_value_as_int()};
    }
    if (selected == kLimitTime) {
        return SearchLimit{SearchLimitMode::Time, m_limit_value.get_value_as_int()};
    }
    return SearchLimit{SearchLimitMode::EngineDefault, m_depth_value};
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
    m_uci_button.set_sensitive(!names.empty());
}

std::string PlayerCard::selected_engine_name() const {
    const guint index = m_engine_choice.get_selected();
    if (index == GTK_INVALID_LIST_POSITION || index >= m_engine_names->get_n_items()) return "";
    return m_engine_names->get_string(index);
}

sigc::signal<void()> PlayerCard::signal_engine_changed() {
    return m_signal_engine_changed;
}

sigc::signal<void()> PlayerCard::signal_uci_options_requested() {
    return m_signal_uci_options_requested;
}

sigc::signal<void()> PlayerCard::signal_search_settings_changed() {
    return m_signal_search_settings_changed;
}

sigc::signal<void()> PlayerCard::signal_type_changed() {
    return m_signal_type_changed;
}
