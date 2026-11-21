#pragma once

#include <gtkmm.h>

#include <mutex>
#include <string>

#include "src/engines/engine_probe.h"

// Setup > Engines: the imported engines, and the form that adds one. Adding runs the uci
// handshake first, so a file that is not an engine never reaches the config.
class EnginesPage : public Gtk::Box {
public:
    EnginesPage();

private:
    void rebuild_list();
    void set_status(const std::string& markup, bool ok);
    void on_browse_clicked();
    void on_browse_finished(const Glib::RefPtr<Gio::AsyncResult>& result);
    void on_add_clicked();
    void on_probe_finished();
    void on_remove_clicked(const std::string& name);

    Gtk::Label m_title;
    Gtk::Label m_config_error;
    Gtk::ListBox m_list;

    Gtk::Frame m_add_frame;
    Gtk::Box m_add_box{Gtk::Orientation::VERTICAL, 6};
    Gtk::Entry m_name_entry;
    Gtk::Entry m_path_entry;
    Gtk::Button m_browse_button{"Browse…"};
    Glib::RefPtr<Gtk::FileDialog> m_file_dialog;
    Gtk::Button m_add_button{"Add engine"};
    Gtk::Label m_status;

    // The probe finishes on its own thread; the result is handed to the GUI thread through the
    // dispatcher.
    Glib::Dispatcher m_probe_dispatcher;
    std::mutex m_probe_mutex;
    EngineProbe m_probe_result;
    std::string m_pending_path;
    std::string m_pending_name;
};
