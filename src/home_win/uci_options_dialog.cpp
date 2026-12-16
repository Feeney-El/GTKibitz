#include "uci_options_dialog.h"

#include <glibmm/markup.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace {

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

bool icontains(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                          [](char a, char b) {
                              return std::tolower(static_cast<unsigned char>(a)) ==
                                     std::tolower(static_cast<unsigned char>(b));
                          });
    return it != haystack.end();
}

const std::string* find_ci(const std::map<std::string, std::string>& map, const std::string& key) {
    if (auto it = map.find(key); it != map.end()) return &it->second;
    for (const auto& [k, v] : map) {
        if (iequals(k, key)) return &v;
    }
    return nullptr;
}

bool is_card_synced_option(const std::string& name) {
    return iequals(name, "Threads") || iequals(name, "Hash") ||
           iequals(name, "UCI_LimitStrength") || iequals(name, "UCI_Elo");
}

std::string option_meta_text(const UciOption& opt) {
    switch (opt.type) {
    case UciOptionType::Check:
        return "check · default: " + opt.default_value;
    case UciOptionType::Spin:
        return "spin · default: " + opt.default_value +
               " · range: " + std::to_string(opt.min_value) + ".." + std::to_string(opt.max_value);
    case UciOptionType::Combo:
        return "combo · default: " + (opt.default_value.empty() ? "<empty>" : opt.default_value);
    case UciOptionType::String:
        return "string · default: " + (opt.default_value.empty() ? "<empty>" : opt.default_value);
    case UciOptionType::Button:
        return "button · one-shot command";
    }
    return "";
}

double clamp_spin_bound(long long v) {
    constexpr long long kMinSafe = -1000000000000LL;
    constexpr long long kMaxSafe = 1000000000000LL;
    return static_cast<double>(std::clamp(v, kMinSafe, kMaxSafe));
}

} // namespace

UciOptionsDialog::UciOptionsDialog() {
    m_bridge = std::make_shared<ProbeBridge>();
    m_bridge->dispatcher = &m_probe_dispatcher;
    m_probe_dispatcher.connect(sigc::mem_fun(*this, &UciOptionsDialog::on_probe_finished));

    m_window.set_title("UCI Options");
    m_window.set_default_size(560, 480);
    m_window.set_modal(true);
    m_window.set_hide_on_close(true);

    m_root.set_margin(14);
    m_window.set_child(m_root);

    m_header_label.set_xalign(0.0f);
    m_header_label.add_css_class("heading");

    m_filter_entry.set_placeholder_text("Filter UCI options…");
    m_filter_entry.set_hexpand(true);
    m_filter_entry.signal_search_changed().connect(
        sigc::mem_fun(*this, &UciOptionsDialog::apply_filter));

    m_refresh_button.set_tooltip_text("Re-query the engine binary for its UCI options");
    m_refresh_button.signal_clicked().connect([this]() { start_probe(true); });

    m_filter_row.append(m_filter_entry);
    m_filter_row.append(m_refresh_button);

    m_status_label.set_xalign(0.0f);
    m_status_label.set_wrap(true);
    m_status_label.add_css_class("dim-label");

    m_rows_box.set_margin(6);
    m_scrolled.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scrolled.set_vexpand(true);
    m_scrolled.set_min_content_height(320);
    m_scrolled.set_child(m_rows_box);

    m_reset_button.set_tooltip_text("Reset all options to their defaults");
    m_reset_button.signal_clicked().connect(sigc::mem_fun(*this, &UciOptionsDialog::on_reset_clicked));

    auto* spacer = Gtk::make_managed<Gtk::Box>();
    spacer->set_hexpand(true);

    m_cancel_button.signal_clicked().connect(sigc::mem_fun(*this, &UciOptionsDialog::on_cancel_clicked));
    m_apply_button.add_css_class("suggested-action");
    m_apply_button.signal_clicked().connect(sigc::mem_fun(*this, &UciOptionsDialog::on_apply_clicked));

    m_footer.append(m_reset_button);
    m_footer.append(*spacer);
    m_footer.append(m_cancel_button);
    m_footer.append(m_apply_button);

    m_root.append(m_header_label);
    m_root.append(m_filter_row);
    m_root.append(m_status_label);
    m_root.append(m_scrolled);
    m_root.append(m_footer);
}

UciOptionsDialog::~UciOptionsDialog() {
    {
        std::lock_guard<std::mutex> lock(m_bridge->mutex);
        m_bridge->alive = false;
        m_bridge->dispatcher = nullptr;
    }
    m_window.hide();
}

void UciOptionsDialog::open(Gtk::Window* parent,
                            const std::string& side_label,
                            const EngineEntry& entry,
                            const std::map<std::string, std::string>& current_values,
                            ApplyCallback on_apply,
                            ButtonCallback on_button) {
    m_entry = entry;
    m_side_label = side_label;
    m_current_values = current_values;
    m_on_apply = std::move(on_apply);
    m_on_button = std::move(on_button);

    m_window.set_title("UCI Options — " + entry.name);
    m_header_label.set_text(entry.name + " (" + side_label + ")");
    m_filter_entry.set_text("");

    if (parent) m_window.set_transient_for(*parent);
    start_probe(false);
    m_window.present();
}

void UciOptionsDialog::cache_probe(const std::string& path, const EngineProbe& probe) {
    if (probe.ok) m_probe_cache[path] = probe;
}

void UciOptionsDialog::set_probe_updated_callback(ProbeUpdatedCallback callback) {
    m_on_probe_updated = std::move(callback);
}

void UciOptionsDialog::close() {
    m_window.hide();
}

void UciOptionsDialog::start_probe(bool force_refresh) {
    if (!force_refresh) {
        if (auto it = m_probe_cache.find(m_entry.path); it != m_probe_cache.end() && it->second.ok) {
            populate_rows(it->second);
            return;
        }
    }

    clear_rows();
    m_status_label.set_text("Probing UCI options for " + m_entry.name + "…");
    m_status_label.set_visible(true);
    m_apply_button.set_sensitive(false);
    m_reset_button.set_sensitive(false);
    m_refresh_button.set_sensitive(false);

    const unsigned long req_id = ++m_request_id;
    const std::string path = m_entry.path;
    auto bridge = m_bridge;

    probe_engine_async(path, [bridge, req_id, path](EngineProbe probe) {
        std::lock_guard<std::mutex> lock(bridge->mutex);
        if (!bridge->alive) return;
        bridge->completed_id = req_id;
        bridge->path = path;
        bridge->result = std::move(probe);
        if (bridge->dispatcher) bridge->dispatcher->emit();
    });
}

void UciOptionsDialog::on_probe_finished() {
    unsigned long completed_id = 0;
    std::string path;
    EngineProbe probe;
    {
        std::lock_guard<std::mutex> lock(m_bridge->mutex);
        completed_id = m_bridge->completed_id;
        path = m_bridge->path;
        probe = m_bridge->result;
    }

    if (completed_id != m_request_id) return;

    m_refresh_button.set_sensitive(true);
    if (!probe.ok) {
        clear_rows();
        m_status_label.set_text(probe.error.empty() ? "Could not query UCI options." : probe.error);
        m_status_label.set_visible(true);
        m_apply_button.set_sensitive(false);
        m_reset_button.set_sensitive(false);
        return;
    }

    m_probe_cache[path] = probe;
    if (m_on_probe_updated) m_on_probe_updated(path, probe);
    populate_rows(probe);
}

void UciOptionsDialog::clear_rows() {
    m_rows.clear();
    while (auto* child = m_rows_box.get_first_child()) {
        m_rows_box.remove(*child);
    }
}

void UciOptionsDialog::populate_rows(const EngineProbe& probe) {
    clear_rows();
    m_refresh_button.set_sensitive(true);

    if (probe.option_defs.empty()) {
        m_status_label.set_text("This engine declared no UCI options.");
        m_status_label.set_visible(true);
        m_apply_button.set_sensitive(false);
        m_reset_button.set_sensitive(false);
        return;
    }

    m_status_label.set_text(std::to_string(probe.option_defs.size()) + " UCI option" +
                            (probe.option_defs.size() == 1 ? "" : "s") + " declared.");
    m_status_label.set_visible(true);
    m_apply_button.set_sensitive(true);
    m_reset_button.set_sensitive(true);

    for (const auto& opt : probe.option_defs) {
        RowBinding binding;
        binding.option = opt;
        if (const std::string* cfg = find_ci(m_entry.options, opt.name)) {
            binding.baseline_value = *cfg;
        } else {
            binding.baseline_value = opt.default_value;
        }

        const std::string initial_value = [&]() -> std::string {
            if (const std::string* cur = find_ci(m_current_values, opt.name)) return *cur;
            return binding.baseline_value;
        }();

        auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
        row->set_valign(Gtk::Align::CENTER);
        binding.row_box = row;

        auto* info_box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 1);
        info_box->set_hexpand(true);
        auto* name_label = Gtk::make_managed<Gtk::Label>(opt.name);
        name_label->set_xalign(0.0f);
        auto* meta_label = Gtk::make_managed<Gtk::Label>(option_meta_text(opt));
        meta_label->set_xalign(0.0f);
        meta_label->add_css_class("dim-label");
        meta_label->set_ellipsize(Pango::EllipsizeMode::END);
        info_box->append(*name_label);
        info_box->append(*meta_label);
        row->append(*info_box);

        switch (opt.type) {
        case UciOptionType::Check: {
            auto* sw = Gtk::make_managed<Gtk::Switch>();
            sw->set_valign(Gtk::Align::CENTER);
            binding.check_widget = sw;
            row->append(*sw);
            set_widget_value(binding, initial_value);
            break;
        }
        case UciOptionType::Spin: {
            auto* spin = Gtk::make_managed<Gtk::SpinButton>();
            spin->set_valign(Gtk::Align::CENTER);
            spin->set_numeric(true);
            spin->set_digits(0);
            spin->set_width_chars(10);
            const double lo = clamp_spin_bound(opt.min_value);
            const double hi = std::max(lo, clamp_spin_bound(opt.max_value));
            const double span = hi - lo;
            const double page = span >= 1000.0 ? 100.0 : (span >= 50.0 ? 10.0 : 1.0);
            spin->set_range(lo, hi);
            spin->set_increments(1.0, page);
            binding.spin_widget = spin;
            row->append(*spin);
            set_widget_value(binding, initial_value);
            break;
        }
        case UciOptionType::Combo: {
            auto model = Gtk::StringList::create({});
            for (const auto& v : opt.vars) model->append(v);
            auto* drop = Gtk::make_managed<Gtk::DropDown>();
            drop->set_model(model);
            drop->set_valign(Gtk::Align::CENTER);
            binding.combo_model = model;
            binding.combo_widget = drop;
            row->append(*drop);
            set_widget_value(binding, initial_value);
            break;
        }
        case UciOptionType::String: {
            auto* entry = Gtk::make_managed<Gtk::Entry>();
            entry->set_valign(Gtk::Align::CENTER);
            entry->set_placeholder_text("<empty>");
            entry->set_width_chars(22);
            binding.string_widget = entry;
            row->append(*entry);
            set_widget_value(binding, initial_value);
            break;
        }
        case UciOptionType::Button: {
            auto* btn = Gtk::make_managed<Gtk::Button>("Trigger");
            btn->set_valign(Gtk::Align::CENTER);
            const std::string opt_name = opt.name;
            btn->signal_clicked().connect([this, opt_name]() {
                if (m_on_button) m_on_button(opt_name);
                m_status_label.set_text("Queued command: setoption name " + opt_name);
                m_status_label.set_visible(true);
            });
            row->append(*btn);
            break;
        }
        }

        m_rows_box.append(*row);
        m_rows.push_back(std::move(binding));
    }

    apply_filter();
}

void UciOptionsDialog::set_widget_value(RowBinding& binding, const std::string& value) {
    switch (binding.option.type) {
    case UciOptionType::Check:
        if (binding.check_widget) {
            binding.check_widget->set_active(iequals(value, "true"));
        }
        break;
    case UciOptionType::Spin:
        if (binding.spin_widget) {
            long long parsed = binding.option.min_value;
            try {
                parsed = std::stoll(value);
            } catch (...) {
                try {
                    parsed = std::stoll(binding.option.default_value);
                } catch (...) {}
            }
            const double clamped = std::clamp(
                clamp_spin_bound(parsed),
                clamp_spin_bound(binding.option.min_value),
                clamp_spin_bound(binding.option.max_value));
            binding.spin_widget->set_value(clamped);
        }
        break;
    case UciOptionType::Combo:
        if (binding.combo_widget && binding.combo_model) {
            guint idx = 0;
            for (guint i = 0; i < binding.option.vars.size(); ++i) {
                if (iequals(binding.option.vars[i], value)) {
                    idx = i;
                    break;
                }
            }
            if (binding.combo_model->get_n_items() > 0) {
                binding.combo_widget->set_selected(idx);
            }
        }
        break;
    case UciOptionType::String:
        if (binding.string_widget) {
            binding.string_widget->set_text(value == "<empty>" ? "" : value);
        }
        break;
    case UciOptionType::Button:
        break;
    }
}

std::string UciOptionsDialog::read_widget_value(const RowBinding& binding) const {
    switch (binding.option.type) {
    case UciOptionType::Check:
        return (binding.check_widget && binding.check_widget->get_active()) ? "true" : "false";
    case UciOptionType::Spin:
        if (!binding.spin_widget) return binding.option.default_value;
        return std::to_string(static_cast<long long>(std::llround(binding.spin_widget->get_value())));
    case UciOptionType::Combo:
        if (binding.combo_widget && binding.combo_model) {
            const guint idx = binding.combo_widget->get_selected();
            if (idx != GTK_INVALID_LIST_POSITION && idx < binding.combo_model->get_n_items()) {
                return binding.combo_model->get_string(idx);
            }
        }
        return binding.option.default_value;
    case UciOptionType::String:
        return binding.string_widget ? binding.string_widget->get_text().raw() : "";
    case UciOptionType::Button:
        return "";
    }
    return "";
}

void UciOptionsDialog::apply_filter() {
    const std::string query = m_filter_entry.get_text().raw();
    for (const auto& binding : m_rows) {
        if (binding.row_box) {
            binding.row_box->set_visible(icontains(binding.option.name, query));
        }
    }
}

void UciOptionsDialog::on_reset_clicked() {
    for (auto& binding : m_rows) {
        set_widget_value(binding, binding.baseline_value);
    }
}

void UciOptionsDialog::on_apply_clicked() {
    for (auto& binding : m_rows) {
        if (binding.spin_widget) binding.spin_widget->update();
    }

    std::map<std::string, std::string> overrides;
    for (const auto& binding : m_rows) {
        if (binding.option.type == UciOptionType::Button) continue;
        const std::string val = read_widget_value(binding);
        if (val != binding.baseline_value || is_card_synced_option(binding.option.name)) {
            overrides[binding.option.name] = val;
        }
    }

    m_window.hide();
    if (m_on_apply) m_on_apply(overrides);
}

void UciOptionsDialog::on_cancel_clicked() {
    m_window.hide();
}
