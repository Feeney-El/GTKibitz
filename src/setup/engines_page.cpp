#include "engines_page.h"

#include "src/config/app_config.h"

#include <filesystem>

namespace {
std::string escape(const std::string& text) {
    return Glib::Markup::escape_text(text).raw();
}

std::string file_name_of(const std::string& path) {
    return std::filesystem::path(path).filename().string();
}
}

EnginesPage::EnginesPage() : Gtk::Box(Gtk::Orientation::VERTICAL, 12) {
    set_margin(16);

    m_title.set_markup("<span size=\"x-large\" weight=\"bold\">Engines</span>");
    m_title.set_xalign(0.0);

    m_config_error.set_xalign(0.0);
    m_config_error.set_wrap(true);
    m_config_error.set_markup("<span foreground=\"#c01c28\">" + escape(AppConfig::instance().error()) + "</span>");
    m_config_error.set_visible(!AppConfig::instance().error().empty());

    m_list.set_selection_mode(Gtk::SelectionMode::NONE);
    m_list.add_css_class("boxed-list");

    m_name_entry.set_placeholder_text("Name (optional: the engine's own name is used otherwise)");
    m_name_entry.set_hexpand(true);
    m_path_entry.set_placeholder_text("Path to the engine, e.g. /Applications/Stockfish/stockfish");
    m_path_entry.set_hexpand(true);
    m_browse_button.signal_clicked().connect(sigc::mem_fun(*this, &EnginesPage::on_browse_clicked));
    m_add_button.add_css_class("suggested-action");
    m_add_button.set_halign(Gtk::Align::START);
    m_add_button.signal_clicked().connect(sigc::mem_fun(*this, &EnginesPage::on_add_clicked));
    m_add_button.set_sensitive(AppConfig::instance().error().empty());

    auto path_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    path_row->append(m_path_entry);
    path_row->append(m_browse_button);

    m_status.set_xalign(0.0);
    m_status.set_wrap(true);

    m_add_box.set_margin(12);
    m_add_box.append(m_name_entry);
    m_add_box.append(*path_row);
    m_add_box.append(m_add_button);
    m_add_box.append(m_status);
    m_add_frame.set_label("Add an engine");
    m_add_frame.set_child(m_add_box);

    append(m_title);
    append(m_config_error);
    append(m_list);
    append(m_add_frame);

    m_probe_dispatcher.connect(sigc::mem_fun(*this, &EnginesPage::on_probe_finished));
    AppConfig::instance().signal_engines_changed().connect(sigc::mem_fun(*this, &EnginesPage::rebuild_list));
    rebuild_list();
}

void EnginesPage::rebuild_list() {
    while (auto child = m_list.get_first_child()) m_list.remove(*child);

    const auto& engines = AppConfig::instance().engines();
    if (engines.empty()) {
        auto empty = Gtk::make_managed<Gtk::Label>("No engines yet. Add one below.");
        empty->set_xalign(0.0);
        empty->set_margin(12);
        empty->add_css_class("dim-label");
        m_list.append(*empty);
        return;
    }

    for (const auto& engine : engines) {
        auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
        row->set_margin(10);

        auto texts = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
        texts->set_hexpand(true);
        auto name = Gtk::make_managed<Gtk::Label>(engine.name);
        name->set_xalign(0.0);
        name->add_css_class("heading");
        auto path = Gtk::make_managed<Gtk::Label>(engine.path);
        path->set_xalign(0.0);
        path->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
        path->add_css_class("dim-label");
        texts->append(*name);
        texts->append(*path);

        auto remove = Gtk::make_managed<Gtk::Button>("Remove");
        remove->set_valign(Gtk::Align::CENTER);
        const std::string name_value = engine.name;
        remove->signal_clicked().connect([this, name_value]() { on_remove_clicked(name_value); });

        row->append(*texts);
        row->append(*remove);
        m_list.append(*row);
    }
}

void EnginesPage::set_status(const std::string& markup, bool ok) {
    const char* colour = ok ? "#1a7f37" : "#c01c28";
    m_status.set_markup("<span foreground=\"" + std::string(colour) + "\">" + markup + "</span>");
}

void EnginesPage::on_browse_clicked() {
    m_file_dialog = Gtk::FileDialog::create();
    m_file_dialog->set_title("Choose an engine");
    auto window = dynamic_cast<Gtk::Window*>(get_root());
    auto slot = sigc::mem_fun(*this, &EnginesPage::on_browse_finished);
    if (window) {
        m_file_dialog->open(*window, slot);
    } else {
        m_file_dialog->open(slot);
    }
}

void EnginesPage::on_browse_finished(const Glib::RefPtr<Gio::AsyncResult>& result) {
    try {
        auto file = m_file_dialog->open_finish(result);
        if (file) m_path_entry.set_text(file->get_path());
    } catch (const Glib::Error&) {
        // Cancelled: keep the path already typed.
    }
}

void EnginesPage::on_add_clicked() {
    const std::string path = m_path_entry.get_text();
    if (path.empty()) {
        set_status("Enter the path to an engine first.", false);
        return;
    }
    if (!std::filesystem::is_regular_file(path)) {
        set_status(escape("No file at " + path + "."), false);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_probe_mutex);
        m_pending_path = path;
        m_pending_name = m_name_entry.get_text();
    }
    m_add_button.set_sensitive(false);
    set_status("Checking the engine…", true);

    probe_engine_async(path, [this](EngineProbe probe) {
        {
            std::lock_guard<std::mutex> lock(m_probe_mutex);
            m_probe_result = probe;
        }
        m_probe_dispatcher.emit();
    });
}

void EnginesPage::on_probe_finished() {
    EngineProbe probe;
    std::string path;
    std::string typed_name;
    {
        std::lock_guard<std::mutex> lock(m_probe_mutex);
        probe = m_probe_result;
        path = m_pending_path;
        typed_name = m_pending_name;
    }
    m_add_button.set_sensitive(true);

    if (!probe.ok) {
        set_status(escape(probe.error), false);
        return;
    }

    EngineEntry entry;
    entry.path = path;
    entry.name = !typed_name.empty() ? typed_name
               : !probe.name.empty() ? probe.name
               : file_name_of(path);

    if (!AppConfig::instance().add_engine(entry)) {
        set_status(escape("An engine named \"" + entry.name + "\" is already added."), false);
        return;
    }
    if (!AppConfig::instance().save()) {
        AppConfig::instance().remove_engine(entry.name);
        set_status(escape(AppConfig::instance().error()), false);
        return;
    }

    m_name_entry.set_text("");
    m_path_entry.set_text("");
    set_status(escape("Added " + entry.name + "."), true);
}

void EnginesPage::on_remove_clicked(const std::string& name) {
    if (AppConfig::instance().remove_engine(name) && AppConfig::instance().save()) {
        set_status(escape("Removed " + name + "."), true);
    } else {
        set_status(escape(AppConfig::instance().error()), false);
    }
}
