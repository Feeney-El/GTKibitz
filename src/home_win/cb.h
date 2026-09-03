#pragma once
#include <glibmm/main.h>
#include <gtkmm.h>
#include <gdkmm/texture.h>
#include <gtkmm/button.h>
#include <gtkmm/combobox.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/enums.h>
#include <gtkmm/grid.h>
#include <gtkmm/image.h>
#include <gtkmm/label.h>
#include <gtkmm/paned.h>
#include <gtkmm/stack.h>
#include <map>
#include <gtkmm/drawingarea.h>
#include <string>
#include <glibmm/dispatcher.h> // Necessary for thread-to-UI communication
#include <thread>
#include <mutex>


extern "C" {
    #include "chess_logic_rs.h" 
}




class ChessboardTab : public Gtk::Paned  {

public:
    ChessboardTab();
    virtual ~ChessboardTab();


protected:

    struct MoveEvent {
    std::string from_square; // e.g., "g4"
    std::string to_square;   // e.g., "g5"
    };
    MoveEvent move_event;
    bool a_valid_move_struct(const std::string& fen, const MoveEvent& move_pair);

    Gtk::PopoverMenuBar m_menubar;
    
    Gtk::Paned m_inner_vertical_pane{Gtk::Orientation::HORIZONTAL};
    Gtk::DrawingArea m_drawing_area;
    Gtk::ScrolledWindow m_scrolled_window;
    Gtk::ListBox m_list_box;
    Gtk::Image m_flip_icon;
    Gtk::Paned functional_region{Gtk::Orientation::VERTICAL};
    Gtk::Paned setup_region{Gtk::Orientation::HORIZONTAL};


    Gtk::Box m_button_box{Gtk::Orientation::HORIZONTAL, 5};
    Gtk::Button m_flip_button;
    Gtk::Image m_goback_icon;
    Gtk::Button m_goback_button;
    Gtk::Image m_hint_icon;
    Gtk::Button m_hint_button;

    Gtk::Grid m_black_setup_grid;
    Gtk::Label m_black_role;

    Gtk::DropDown m_drop_down;
    Glib::RefPtr<Gtk::StringList> m_string_list;    

    Gtk::Grid m_white_setup_grid;
    Gtk::Label m_white_role;
    Gtk::DropDown m_drop_down_white;
    Glib::RefPtr<Gtk::StringList> m_string_list_white;    





    std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> m_pieces;


    Gtk::Grid m_grid;

    std::string m_board_state[8][8];
    void load_pieces();

    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);
    Cairo::RefPtr<Cairo::ImageSurface> m_board_surface;
    
    void mouse_clicked(int button, int x, int y);
    int m_select_row = -1;
    int m_select_col = -1;

    void on_flip_button_clicked();
    std::pair<int, int> visual_to_logical(int visual_row, int visual_col) const;
    std::string logical_to_algebraic(int row, int col) const;
    std::vector<std::string> get_valid_moves(const std::string& fen, const std::string& from_square);
    std::pair<int,int> algebraic_to_logical(const std::string& sq) const;

    bool m_is_flipped = false;    // white as bottom by default
    void update_board_from_fen();

    // #####################
    // used for valid moves
    std::string fen_begin;                      // Keep track of the current FEN
    std::vector<std::string> m_valid_destinations;  // Target squares for the selected piece
    // #####################

    // promotion alert
    std::shared_ptr<Gtk::Window> m_alert_window;
    
    // Declare the function that builds and shows the alert
    std::string show_prom_alert();   // was: void show_prom_alert();
    bool is_a_promotion_pawn(const std::vector<std::string> pawn_valid_moves);

    bool is_white_turn() const;


    Gtk::Stack m_black_stack_engine_or_human;
    Gtk::Stack m_black_stack_engine_choose;
    Gtk::Stack m_white_stack_engine_or_human;
    Gtk::Stack m_white_stack_engine_choose;

    // Engine Settings Widgets (Black)
    Gtk::Box m_black_engine_box{Gtk::Orientation::VERTICAL, 5};
    Gtk::SpinButton m_black_depth_spin;
    Gtk::SpinButton m_black_hash_spin;
    Gtk::SpinButton m_black_time_spin;

    // Human Settings Widgets (Black)
    Gtk::Box m_black_human_box{Gtk::Orientation::VERTICAL, 5};
    Gtk::SpinButton m_black_limit_spin;

    bool black_is_engine = false;
    bool white_is_engine = false;


    std::vector<std::string> uci_move_list = {};
    std::string extract_move_from_bestmove(const char* bestmove_line);




    ChessEngine* m_engine = nullptr;      // Pointer to the Rust engine struct
    std::thread m_engine_thread;          // Background thread for thinking
    Glib::Dispatcher m_engine_dispatcher; // Communicates from background thread to UI
    std::mutex m_engine_mutex;            // Protects shared data
    std::string m_engine_best_move;       // Result found by engine

    void start_engine();
    void trigger_engine_move();
    void run_engine_calculation();         // Logic that runs in background
    void on_engine_calculation_finished(); // Logic that runs on UI thread
    void sync_player_types();       

};





