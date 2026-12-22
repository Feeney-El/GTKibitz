#include <gtkmm.h>
#include <gdk/gdkkeysyms.h>
#include <glib.h>
#include <csignal>
#include <memory>
#if defined(_WIN32)
#include <chrono>
#include <filesystem>
#include <string>
#include <windows.h>
#endif
// Include your custom tab headers
#include "src/home_win/cb.h"
#include "src/analyze/anal.h"
#include "src/config/app_config.h"
#include "src/setup/setup_tab.h"

class MyWindow : public Gtk::Window {
public:
    MyWindow() {
        set_title("Modular GTK 4 App");
        set_default_size(800, 800);

        // Close the window with Cmd+W on macOS (Meta+W).
        auto key_ctrl = Gtk::EventControllerKey::create();
        key_ctrl->signal_key_pressed().connect(
            sigc::mem_fun(*this, &MyWindow::on_key_pressed), false);
        add_controller(key_ctrl);

        // Append the Play tab immediately; Analyze and Setup are built lazily when first opened
        // so startup does not construct hidden tabs before the window appears.
        m_notebook.append_page(m_home_page, "Play");
        m_notebook.append_page(m_analyze_placeholder, "Analyze");
        m_notebook.append_page(m_setup_placeholder, "Setup");
        m_notebook.signal_switch_page().connect(
            sigc::mem_fun(*this, &MyWindow::on_switch_page));
        set_child(m_notebook);
    }

private:
    void on_switch_page(Gtk::Widget* /*page*/, guint page_num) {
        if (page_num == 1 && !m_analyze_page) {
            m_analyze_page = std::make_unique<AnalyzeTab>();
            m_analyze_page->set_hexpand(true);
            m_analyze_page->set_vexpand(true);
            m_analyze_placeholder.append(*m_analyze_page);
        } else if (page_num == 2 && !m_setup_page) {
            m_setup_page = std::make_unique<SetupTab>();
            m_setup_page->set_hexpand(true);
            m_setup_page->set_vexpand(true);
            m_setup_placeholder.append(*m_setup_page);
        }
    }

    bool on_key_pressed(guint keyval, guint /*keycode*/, Gdk::ModifierType state) {
        if ((keyval == GDK_KEY_w || keyval == GDK_KEY_W) &&
            (state & Gdk::ModifierType::META_MASK) != Gdk::ModifierType::NO_MODIFIER_MASK) {
            close();
            return true;
        }
        return false;
    }

protected:
    Gtk::Notebook m_notebook;
    Gtk::Box m_analyze_placeholder{Gtk::Orientation::VERTICAL};
    Gtk::Box m_setup_placeholder{Gtk::Orientation::VERTICAL};

    // Instantiating custom components (declared after placeholders so they detach cleanly on exit).
    ChessboardTab m_home_page;
    std::unique_ptr<AnalyzeTab> m_analyze_page;
    std::unique_ptr<SetupTab> m_setup_page;
};

#if defined(_WIN32)
// Inno Setup preserves build-time timestamps on icon-theme.cache while creating the parent icon
// directories at install time. When the directory mtime is newer than the cache, GTK4 marks the
// cache outdated and scans every icon subdirectory on every launch (~1-1.5 s penalty).
static void ensure_bundled_icon_caches_fresh() {
    std::wstring buf(MAX_PATH, L'\0');
    DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    while (len == buf.size() && buf.size() < 32768) {
        buf.resize(buf.size() * 2);
        len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    }
    if (len == 0) return;
    buf.resize(len);

    namespace fs = std::filesystem;
    const fs::path icons_root = fs::path(buf).parent_path() / L"share" / L"icons";
    for (const wchar_t* theme : {L"Adwaita", L"hicolor"}) {
        std::error_code ec;
        const fs::path dir = icons_root / theme;
        const fs::path cache = dir / L"icon-theme.cache";
        if (!fs::is_regular_file(cache, ec)) continue;
        const auto dir_time = fs::last_write_time(dir, ec);
        if (ec) continue;
        const auto cache_time = fs::last_write_time(cache, ec);
        if (ec) continue;
        if (cache_time < dir_time) {
            fs::last_write_time(cache, dir_time + std::chrono::seconds(1), ec);
        }
    }
}
#endif

int main(int argc, char* argv[]) {
    // Writing to an engine that has exited must fail with an error, not end the app.
    #ifdef SIGPIPE
        std::signal(SIGPIPE, SIG_IGN);
    #endif
    #if defined(_WIN32)
        // Skip GTK4's slow WGL/Vulkan probing on Windows when DirectComposition is unavailable
        // (which otherwise takes ~1.2-1.8 s before falling back to Cairo anyway). Users can still
        // override this via the GSK_RENDERER environment variable.
        g_setenv("GSK_RENDERER", "cairo", FALSE);
        ensure_bundled_icon_caches_fresh();
    #endif
    // Read config.json before any tab is built: the tabs list the engines it holds.
    AppConfig::instance().load();

    auto app = Gtk::Application::create("org.gtkmm.modular");
    return app->make_window_and_run<MyWindow>(argc, argv);
}
