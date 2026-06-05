#include <gtkmm.h>
// Include your custom tab headers
#include "src/home_win/cb.h"

class MyWindow : public Gtk::Window {
public:
    MyWindow() {
        set_title("Modular GTK 4 App");
        set_default_size(1200, 800);

        // Append the custom class components directly as tabs!
        m_notebook.append_page(m_home_page, "Home");

        set_child(m_notebook);
    }

protected:
    Gtk::Notebook m_notebook;
    
    // Instantiating your custom components
    ChessboardTab m_home_page;
};

int main(int argc, char* argv[]) {
    auto app = Gtk::Application::create("org.gtkmm.modular");
    return app->make_window_and_run<MyWindow>(argc, argv);
}
