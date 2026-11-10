#include <gtkmm.h>
#include <gdk/gdkkeysyms.h>
// Include your custom tab headers
#include "src/home_win/cb.h"
#include "src/analyze/anal.h"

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

        // Append the custom class components directly as tabs!
        m_notebook.append_page(m_home_page, "Play");
        m_notebook.append_page(m_analyze_page, "Analyze");
        set_child(m_notebook);
    }

private:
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
    
    // Instantiating your custom components
    ChessboardTab m_home_page;
    AnalyzeTab m_analyze_page;
};

int main(int argc, char* argv[]) {
    auto app = Gtk::Application::create("org.gtkmm.modular");
    return app->make_window_and_run<MyWindow>(argc, argv);
}
