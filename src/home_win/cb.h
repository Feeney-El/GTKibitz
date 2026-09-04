#pragma once

#include <gtkmm/paned.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/image.h>
#include <gtkmm/label.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/stringlist.h>
#include <gtkmm/grid.h>
#include <gtkmm/stack.h>
#include <gtkmm/spinbutton.h>
#include <gtkmm/scrolledwindow.h>
#include <glibmm/dispatcher.h>

#include <thread>
#include <mutex>
#include <string>
#include <vector>

#include "chessboardWidget.h"
#include "chess_logic_rs.h"

class ChessboardTab : public Gtk::Paned {
public:
    ChessboardTab();
    virtual ~ChessboardTab();
    
private:
    // UI Callbacks
    void on_flip_button_clicked();
    void on_player_move_played(const std::string& uci_move);
    void sync_player_types();
    bool is_white_turn() const;
    
    // Engine Callbacks & Worker
    void start_engine();
    void trigger_engine_move();
    void run_engine_calculation();
    void on_engine_calculation_finished();
    std::string extract_move_from_bestmove(const char* bestmove_line);
    
    // --- Embedded Reusable Chessboard ---
    ChessboardWidget m_board;
    
    // Layout Panes & Containers
    Gtk::Paned m_inner_vertical_pane{Gtk::Orientation::VERTICAL};
    Gtk::Paned functional_region{Gtk::Orientation::VERTICAL};
    Gtk::Paned setup_region{Gtk::Orientation::HORIZONTAL};
    Gtk::Box m_button_box{Gtk::Orientation::HORIZONTAL, 5};
    
    // Action Buttons
    Gtk::Button m_flip_button;
    Gtk::Image  m_flip_icon;
    Gtk::Button m_goback_button;
    Gtk::Image  m_goback_icon;
    Gtk::Button m_hint_button;
    Gtk::Image  m_hint_icon;
    
    // Black Player Setup
    Gtk::Grid m_black_setup_grid;
    Gtk::Label m_black_role;
    Gtk::DropDown m_drop_down;
    Glib::RefPtr<Gtk::StringList> m_string_list;
    Gtk::Stack m_black_stack_engine_or_human;
    Gtk::Box m_black_engine_box{Gtk::Orientation::HORIZONTAL, 5};
    Gtk::SpinButton m_black_depth_spin;
    Gtk::SpinButton m_black_hash_spin;
    Gtk::Box m_black_human_box{Gtk::Orientation::HORIZONTAL, 5};
    Gtk::SpinButton m_black_limit_spin;
    Gtk::SpinButton m_black_time_spin;
    
    // White Player Setup
    Gtk::Grid m_white_setup_grid;
    Gtk::Label m_white_role;
    Gtk::DropDown m_drop_down_white;
    Glib::RefPtr<Gtk::StringList> m_string_list_white;
    
    // Move History Scrolled Window (Right Pane)
    Gtk::ScrolledWindow m_scrolled_window;
    Gtk::Grid m_grid;
    std::vector<std::string> uci_move_list;
    
    // Game & Engine State
    bool black_is_engine = false;
    bool white_is_engine = false;
    
    std::thread m_engine_thread;
    
    decltype(chess_engine_launch(nullptr)) m_engine = nullptr; 
    std::mutex m_engine_mutex;
    std::string m_engine_best_move;
    Glib::Dispatcher m_engine_dispatcher;
};
