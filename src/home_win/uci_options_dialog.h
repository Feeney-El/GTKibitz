#pragma once

#include <glibmm/dispatcher.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/searchentry.h>
#include <gtkmm/spinbutton.h>
#include <gtkmm/stringlist.h>
#include <gtkmm/switch.h>
#include <gtkmm/window.h>

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "src/config/app_config.h"
#include "src/engines/engine_probe.h"

// Modal dialog that probes a UCI engine's declared options (spin, check, combo, string, button)
// and lets the user view, filter, reset, and override them for one Play side.
class UciOptionsDialog {
public:
    using ApplyCallback = std::function<void(const std::map<std::string, std::string>& overrides)>;
    using ButtonCallback = std::function<void(const std::string& option_name)>;
    using ProbeUpdatedCallback = std::function<void(const std::string& path, const EngineProbe& probe)>;

    UciOptionsDialog();
    ~UciOptionsDialog();

    // Seeds the dialog's per-path cache with an already-completed probe, and registers a callback
    // notified whenever the dialog completes a fresh probe (e.g. via Re-probe).
    void cache_probe(const std::string& path, const EngineProbe& probe);
    void set_probe_updated_callback(ProbeUpdatedCallback callback);

    // Opens the dialog for `entry`. `current_values` supplies the currently active option values
    // (including card-synced values like Threads/Hash/UCI_Elo/UCI_LimitStrength and any prior
    // overrides). Probed option definitions are cached per engine binary path.
    void open(Gtk::Window* parent,
              const std::string& side_label,
              const EngineEntry& entry,
              const std::map<std::string, std::string>& current_values,
              ApplyCallback on_apply,
              ButtonCallback on_button = {});

    void close();

private:
    struct ProbeBridge {
        std::mutex mutex;
        bool alive = true;
        Glib::Dispatcher* dispatcher = nullptr;
        unsigned long completed_id = 0;
        std::string path;
        EngineProbe result;
    };

    struct RowBinding {
        UciOption option;
        std::string baseline_value;
        Gtk::Box* row_box = nullptr;
        Gtk::Switch* check_widget = nullptr;
        Gtk::SpinButton* spin_widget = nullptr;
        Gtk::DropDown* combo_widget = nullptr;
        Glib::RefPtr<Gtk::StringList> combo_model;
        Gtk::Entry* string_widget = nullptr;
    };

    void start_probe(bool force_refresh);
    void on_probe_finished();
    void clear_rows();
    void populate_rows(const EngineProbe& probe);
    void apply_filter();
    void on_reset_clicked();
    void on_apply_clicked();
    void on_cancel_clicked();
    void set_widget_value(RowBinding& binding, const std::string& value);
    std::string read_widget_value(const RowBinding& binding) const;

    Gtk::Window m_window;
    Gtk::Box m_root{Gtk::Orientation::VERTICAL, 10};
    Gtk::Label m_header_label;
    Gtk::Box m_filter_row{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::SearchEntry m_filter_entry;
    Gtk::Button m_refresh_button{"Re-probe"};
    Gtk::Label m_status_label;
    Gtk::ScrolledWindow m_scrolled;
    Gtk::Box m_rows_box{Gtk::Orientation::VERTICAL, 8};
    Gtk::Box m_footer{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Button m_reset_button{"Reset to defaults"};
    Gtk::Button m_cancel_button{"Cancel"};
    Gtk::Button m_apply_button{"Apply"};

    std::vector<RowBinding> m_rows;
    std::map<std::string, EngineProbe> m_probe_cache;

    EngineEntry m_entry;
    std::string m_side_label;
    std::map<std::string, std::string> m_current_values;
    ApplyCallback m_on_apply;
    ButtonCallback m_on_button;
    ProbeUpdatedCallback m_on_probe_updated;

    unsigned long m_request_id = 0;
    Glib::Dispatcher m_probe_dispatcher;
    std::shared_ptr<ProbeBridge> m_bridge;
};
