#include "cb.h"
#include "src/engines/engine_probe.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <random>
#include <sstream>
#include <chrono>
#include <gtk/gtk.h>
#include <gtkmm.h>
#include "chess_logic_rs.h"

namespace {
constexpr unsigned int kClockTickMs = 100;
constexpr int64_t kLowTimeMs = 10000;
constexpr const char* kStartFen =
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
constexpr const char* kHintArrowColor = "#1A73E8";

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

const UciOption* find_declared_option(const std::vector<UciOption>& defs, const std::string& name) {
    for (const auto& opt : defs) {
        if (iequals(opt.name, name)) return &opt;
    }
    return nullptr;
}

std::string normalize_option_value(const UciOption& opt, const std::string& value) {
    if (opt.type == UciOptionType::Check) {
        return iequals(value, "true") ? "true" : "false";
    }
    if (opt.type == UciOptionType::Spin) {
        try {
            const long long v = std::stoll(value);
            return std::to_string(std::clamp(v, opt.min_value, opt.max_value));
        } catch (...) {
            return opt.default_value;
        }
    }
    return value;
}

struct RandomnessProfile {
    int multipv = 1;
    double cp_temp = 0.0;
    double rank_step = 0.0;
    int max_drop_cp = 0;
};

RandomnessProfile randomness_profile(int level) {
    switch (level) {
    case 1: return {3, 25.0, 15.0, 80};   // Low: subtle variety among top lines
    case 2: return {5, 80.0, 15.0, 250};  // Medium: varied play and occasional inaccuracies
    case 3: return {8, 220.0, 10.0, 600}; // High: wide variety and noticeably softer play
    default: return {1, 0.0, 0.0, 0};     // Off: deterministic bestmove
    }
}

struct CandidateMove {
    int multipv = 1;
    int depth = 0;
    int score_cp = 0;
    bool is_bound = false;
    std::string uci_move;
};

bool parse_play_info_line(const std::string& line, CandidateMove& out) {
    std::istringstream in(line);
    std::string token;
    if (!(in >> token) || token != "info") return false;

    out = CandidateMove{};
    bool has_score = false;
    while (in >> token) {
        if (token == "depth") {
            int d = 0;
            if (in >> d) out.depth = d;
        } else if (token == "multipv") {
            int m = 1;
            if (in >> m && m >= 1) out.multipv = m;
        } else if (token == "score") {
            std::string kind;
            int val = 0;
            if (in >> kind >> val) {
                if (kind == "cp") {
                    out.score_cp = val;
                    has_score = true;
                } else if (kind == "mate") {
                    out.score_cp = (val >= 0) ? (10000 - val) : (-10000 - val);
                    has_score = true;
                }
            }
        } else if (token == "lowerbound" || token == "upperbound") {
            out.is_bound = true;
        } else if (token == "pv") {
            if (in >> out.uci_move) break;
        }
    }
    return has_score && !out.uci_move.empty();
}

std::string pick_randomized_move(const std::map<int, CandidateMove>& by_multipv,
                                 int level,
                                 const std::string& fallback_best) {
    const RandomnessProfile profile = randomness_profile(level);
    if (profile.multipv <= 1 || by_multipv.empty()) return fallback_best;

    std::vector<CandidateMove> ordered;
    std::set<std::string> seen_moves;
    for (const auto& [slot, cand] : by_multipv) {
        if (cand.uci_move.empty() || !seen_moves.insert(cand.uci_move).second) continue;
        ordered.push_back(cand);
    }
    if (ordered.size() < 2) {
        return !fallback_best.empty() ? fallback_best : ordered.front().uci_move;
    }

    int best_score = ordered.front().score_cp;
    for (const auto& c : ordered) best_score = std::max(best_score, c.score_cp);

    std::vector<size_t> eligible_indices;
    std::vector<double> weights;
    for (size_t i = 0; i < ordered.size(); ++i) {
        const int drop = best_score - ordered[i].score_cp;
        if (drop > profile.max_drop_cp) continue;
        const double effective_loss = static_cast<double>(drop) +
                                      static_cast<double>(i) * profile.rank_step;
        eligible_indices.push_back(i);
        weights.push_back(std::exp(-effective_loss / profile.cp_temp));
    }
    if (eligible_indices.empty()) {
        return !fallback_best.empty() ? fallback_best : ordered.front().uci_move;
    }

    thread_local std::mt19937 rng{std::random_device{}()};
    std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
    const size_t chosen_idx = eligible_indices[dist(rng)];
    return ordered[chosen_idx].uci_move;
}

std::map<std::string, std::string> build_desired_uci_options(const std::vector<UciOption>& defs,
                                                             const PlaySettings& setup) {
    std::map<std::string, std::string> desired;
    auto apply = [&](const std::string& name, const std::string& value) {
        const UciOption* opt = find_declared_option(defs, name);
        if (!opt || opt->type == UciOptionType::Button) return;
        desired[opt->name] = normalize_option_value(*opt, value);
    };

    for (const auto& [name, value] : setup.entry.options) apply(name, value);
    if (setup.threads_supported) apply("Threads", std::to_string(setup.threads));
    if (setup.hash_supported) apply("Hash", std::to_string(setup.hash_mb));
    if (setup.elo_supported) {
        apply("UCI_LimitStrength", setup.limit_strength ? "true" : "false");
        if (setup.limit_strength) {
            apply("UCI_Elo", std::to_string(setup.elo));
        }
    }
    if (setup.randomness > 0 && setup.multipv_supported) {
        const int wanted = std::min(randomness_profile(setup.randomness).multipv,
                                    std::max(1, setup.multipv_max));
        if (wanted > 1) apply("MultiPV", std::to_string(wanted));
    }
    for (const auto& [name, value] : setup.uci_options) apply(name, value);
    return desired;
}

std::string build_play_go_command(const PlaySettings& setup) {
    switch (setup.limit.mode) {
    case SearchLimitMode::Depth:
        return "go depth " + std::to_string(std::max(1, setup.limit.value));
    case SearchLimitMode::Nodes:
        return "go nodes " + std::to_string(std::max(1, setup.limit.value));
    case SearchLimitMode::Time:
        return "go movetime " + std::to_string(std::max(1, setup.limit.value));
    case SearchLimitMode::EngineDefault:
    case SearchLimitMode::Unlimited:
    default:
        return setup.entry.search_command(std::max(1, setup.depth));
    }
}

// Clears the tab's busy flag however the search thread leaves, including early returns.
struct BusyFlag {
    std::atomic<bool>& flag;
    ~BusyFlag() { flag = false; }
};

int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

Side side_to_move_in(const std::string& fen) {
    const size_t space = fen.find(' ');
    return (space != std::string::npos && space + 1 < fen.size() && fen[space + 1] == 'b')
               ? Side::Black : Side::White;
}

std::string join_uci_moves(const std::vector<std::string>& moves) {
    std::string out;
    for (size_t i = 0; i < moves.size(); ++i) {
        if (i > 0) out += ' ';
        out += moves[i];
    }
    return out;
}

void paint_clock(Gtk::Label& label, const std::string& name, int64_t ms, bool active, bool low) {
    const std::string next_text = name + "  " + format_clock_time(ms);
    if (label.get_text() != next_text) {
        label.set_text(next_text);
    }
    const bool has_active = label.has_css_class("play-clock-active");
    if (active && !has_active) label.add_css_class("play-clock-active");
    else if (!active && has_active) label.remove_css_class("play-clock-active");

    const bool has_low = label.has_css_class("play-clock-low");
    if (low && !has_low) label.add_css_class("play-clock-low");
    else if (!low && has_low) label.remove_css_class("play-clock-low");
}
} // namespace

ChessboardTab::ChessboardTab() 
: Gtk::Paned(Gtk::Orientation::HORIZONTAL) // Main split: Board on Left, History on Right
{
    set_margin(10);
    set_wide_handle(true);
    
    // -------------------------------------------------------------
    // 1. Action Buttons Setup (Flip, Undo, Hint)
    // -------------------------------------------------------------
    m_flip_icon.set("static/button/swap_vert_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_flip_icon.set_pixel_size(20);
    m_flip_button.set_child(m_flip_icon);
    m_flip_button.set_tooltip_text("Flip the board");
    m_flip_button.set_margin(2);
    m_flip_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_flip_button_clicked));
    
    m_goback_icon.set("static/button/undo_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_goback_icon.set_pixel_size(20);
    m_goback_button.set_child(m_goback_icon);
    m_goback_button.set_tooltip_markup("Undo the last move");
    m_goback_button.set_halign(Gtk::Align::CENTER);
    m_goback_button.set_valign(Gtk::Align::CENTER);
    m_goback_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_undo_button_clicked));
    
    m_hint_icon.set("static/button/lightbulb_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_hint_icon.set_pixel_size(20);
    m_hint_button.set_child(m_hint_icon);
    m_hint_button.set_tooltip_markup("Show the best move");
    m_hint_button.set_halign(Gtk::Align::CENTER);
    m_hint_button.set_valign(Gtk::Align::CENTER);
    m_hint_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_hint_button_clicked));

    m_play_icon.set("static/button/play_arrow_24dp_1F1F1F_FILL0_wght400_GRAD0_opsz24.svg");
    m_play_icon.set_pixel_size(20);
    m_play_button.set_child(m_play_icon);
    m_play_button.set_tooltip_markup("Start the game from the current position");
    m_play_button.set_halign(Gtk::Align::CENTER);
    m_play_button.set_valign(Gtk::Align::CENTER);
    m_play_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_play_button_clicked));

    m_stop_icon.set("static/button/close_24dp_1F1F1F_FILL0_wght400_GRAD0_opsz24.svg");
    m_stop_icon.set_pixel_size(20);
    m_stop_button.set_child(m_stop_icon);
    m_stop_button.set_tooltip_markup("Stop the engines and keep the current position and moves");
    m_stop_button.set_halign(Gtk::Align::CENTER);
    m_stop_button.set_valign(Gtk::Align::CENTER);
    m_stop_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_stop_button_clicked));

    m_restart_icon.set("static/button/restart_alt_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_restart_icon.set_pixel_size(20);
    m_restart_button.set_child(m_restart_icon);
    m_restart_button.set_tooltip_markup("Restart: clear moves and clocks, kill the engines, and return to the starting position");
    m_restart_button.set_halign(Gtk::Align::CENTER);
    m_restart_button.set_valign(Gtk::Align::CENTER);
    m_restart_button.signal_clicked().connect(sigc::mem_fun(*this, &ChessboardTab::on_restart_button_clicked));
    
    m_button_box.append(m_flip_button);
    m_button_box.append(m_goback_button);
    m_button_box.append(m_hint_button);
    m_button_box.append(m_play_button);
    m_button_box.append(m_stop_button);
    m_button_box.append(m_restart_button);
    m_button_box.set_halign(Gtk::Align::CENTER);
    m_button_box.set_valign(Gtk::Align::CENTER);
    m_button_box.set_size_request(-1, 25);
    m_button_box.set_vexpand(false);
    
    // -------------------------------------------------------------
    // 2. Player Setup — both colours use the same card widget, so the two
    //    panels cannot drift apart in layout or in the fields they offer.
    // -------------------------------------------------------------
    m_white_card.signal_type_changed().connect(
        sigc::mem_fun(*this, &ChessboardTab::sync_player_types));
    m_black_card.signal_type_changed().connect(
        sigc::mem_fun(*this, &ChessboardTab::sync_player_types));

    // -------------------------------------------------------------
    // 3. Assemble Functional and Setup Region
    // -------------------------------------------------------------
    m_white_card.set_hexpand(true);
    m_black_card.set_hexpand(true);
    setup_region.append(m_white_card);
    setup_region.append(m_black_card);
    setup_region.set_homogeneous(true);

    functional_region.append(m_game_status);
    m_game_status.set_visible(false);
    functional_region.append(m_button_box);
    functional_region.append(setup_region);
    functional_region.set_vexpand(false);
    
    // Assemble Left Column: Chessboard on top, controls below
    m_board_column.append(m_black_clock);
    m_board_column.append(m_board);
    m_board_column.append(m_white_clock);
    m_black_clock.set_halign(Gtk::Align::CENTER);
    m_white_clock.set_halign(Gtk::Align::CENTER);
    m_inner_vertical_pane.set_start_child(m_board_column);
    m_inner_vertical_pane.set_end_child(functional_region);
    m_inner_vertical_pane.set_resize_start_child(true);
    m_inner_vertical_pane.set_shrink_start_child(false);
    
    // -------------------------------------------------------------
    // 5. Right Column: the scorebook
    // -------------------------------------------------------------
    m_moves.set_vexpand(true);
    m_moves.set_size_request(190, 100);

    // The first move's SAN is rendered against the starting position.
    m_history_fen = m_board.get_fen();

    // Set children for the main ChessboardTab Paned
    set_start_child(m_inner_vertical_pane);
    set_resize_start_child(true);
    set_shrink_start_child(false);
    
    set_end_child(m_moves);
    set_resize_end_child(false);
    set_shrink_end_child(false);
    
    // -------------------------------------------------------------
    // 6. Connect Board Signals & Engine
    // -------------------------------------------------------------
    // Listen to moves played on the board widget
    m_board.signal_move_played().connect(
        sigc::mem_fun(*this, &ChessboardTab::on_player_move_played)
    );
    
    m_engine_dispatcher.connect(
        sigc::mem_fun(*this, &ChessboardTab::on_engine_calculation_finished)
    );
    m_hint_dispatcher.connect(
        sigc::mem_fun(*this, &ChessboardTab::on_hint_calculation_finished)
    );
    m_probe_bridge = std::make_shared<OptionProbeBridge>();
    m_probe_bridge->dispatcher = &m_probe_dispatcher;
    m_probe_dispatcher.connect(
        sigc::mem_fun(*this, &ChessboardTab::on_option_probe_finished)
    );
    m_uci_dialog.set_probe_updated_callback([this](const std::string& path, const EngineProbe& probe) {
        if (!probe.ok) return;
        m_option_probe_cache[path] = probe;
        for (bool white : {true, false}) {
            const auto entry = selected_engine(white);
            if (entry && entry->path == path) {
                apply_engine_capabilities(white, *entry, probe, true);
            }
        }
    });
    
    if (auto display = Gdk::Display::get_default()) {
        auto css = Gtk::CssProvider::create();
        css->load_from_data(
            ".play-clock { font-size: 18px; font-weight: 600; padding: 4px 12px; border-radius: 6px; background: #e6e6e6; color: #333333; }"
            ".play-clock-active { background: #1a7f37; color: #ffffff; }"
            ".play-clock-low { background: #c01c28; color: #ffffff; }"
        );
        Gtk::StyleContext::add_provider_for_display(
            display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    m_black_clock.add_css_class("play-clock");
    m_white_clock.add_css_class("play-clock");
    m_game_status.add_css_class("play-clock-low");
    m_game_status.set_margin(4);

    sync_clock_settings();
    m_clock_timer = Glib::signal_timeout().connect(
        sigc::mem_fun(*this, &ChessboardTab::tick_clocks), kClockTickMs);

    m_white_card.signal_engine_changed().connect([this]() { on_engine_choice_changed(true); });
    m_black_card.signal_engine_changed().connect([this]() { on_engine_choice_changed(false); });
    m_white_card.signal_search_settings_changed().connect([this]() { on_engine_settings_changed(true); });
    m_black_card.signal_search_settings_changed().connect([this]() { on_engine_settings_changed(false); });
    m_white_card.signal_uci_options_requested().connect([this]() { on_uci_options_requested(true); });
    m_black_card.signal_uci_options_requested().connect([this]() { on_uci_options_requested(false); });
    m_moves.signal_copy_fen_requested().connect([this]() {
        if (auto display = Gdk::Display::get_default()) {
            display->get_clipboard()->set_text(m_board.get_fen());
        }
    });
    m_moves.signal_copy_pgn_requested().connect([this]() {
        const std::string pgn = m_moves.pgn_movetext();
        if (pgn.empty()) return;
        if (auto display = Gdk::Display::get_default()) {
            display->get_clipboard()->set_text(pgn);
        }
    });
    AppConfig::instance().signal_engines_changed().connect(sigc::mem_fun(*this, &ChessboardTab::refresh_engine_choices));
    m_board.set_arrow_order(AppConfig::instance().arrow_order());
    AppConfig::instance().signal_arrow_order_changed().connect([this]() {
        m_board.set_arrow_order(AppConfig::instance().arrow_order());
    });
    refresh_engine_choices();
    sync_player_types();
    update_control_states();
}

void ChessboardTab::on_flip_button_clicked() {
    m_board.flip_board();
    update_clock_layout();
}

void ChessboardTab::update_control_states() {
    const bool engine_active = m_engine_thread.joinable() || m_hint_thread.joinable() ||
                               m_side_engine[0].load() != nullptr || m_side_engine[1].load() != nullptr;
    m_play_button.set_sensitive(!m_game_started && !m_game_finished && !m_clock.over());
    m_stop_button.set_sensitive(m_game_started || engine_active);
    m_goback_button.set_sensitive(!uci_move_list.empty());
    m_hint_button.set_sensitive(!m_game_finished && !m_clock.over());
}

void ChessboardTab::on_play_button_clicked() {
    if (m_game_started) return;
    if (m_game_finished || m_clock.over()) {
        m_game_status.set_text("The game is over. Undo a move or Restart to play again.");
        m_game_status.set_visible(true);
        return;
    }

    m_game_status.set_visible(false);
    m_game_started = true;
    m_clocks_shown = true;
    m_board.set_input_enabled(true);
    if (m_clock.paused()) {
        m_clock.resume(now_ms());
    } else if (!m_clock.started()) {
        // Pre-Play moves are only used to reach a position; the clocks start fresh from Play.
        sync_clock_settings();
    }
    update_clock_visibility();
    update_clock_labels();
    update_control_states();

    const bool white = is_white_turn();
    if ((white && white_is_engine) || (!white && black_is_engine)) {
        trigger_engine_move();
    }
}

void ChessboardTab::on_stop_button_clicked() {
    m_game_started = false;
    ++m_engine_generation;
    m_engine_cancel_sent = false;
    cancel_hint_search(true);
    m_board.clear_arrow();
    stop_engine_thread(true);
    release_side_engine(0);
    release_side_engine(1);
    if (m_clock_enabled && m_clock.started() && !m_clock.over()) {
        m_clock.pause(now_ms());
    }
    update_clock_labels();
    update_control_states();
}

void ChessboardTab::on_restart_button_clicked() {
    m_game_started = false;
    ++m_engine_generation;
    m_engine_cancel_sent = false;
    cancel_hint_search(true);
    m_board.clear_arrow();
    stop_engine_thread(true);
    release_side_engine(0);
    release_side_engine(1);

    m_board.set_fen(kStartFen);
    m_board.set_input_enabled(true);
    uci_move_list.clear();
    m_moves.clear();
    m_history_fen = m_board.get_fen();
    m_game_finished = false;
    m_game_over_shown = false;
    m_game_status.set_visible(false);
    m_white_card.set_locked(false);
    m_black_card.set_locked(false);
    m_clocks_shown = false;
    sync_clock_settings();
    update_clock_labels();
    update_control_states();
}

void ChessboardTab::on_undo_button_clicked() {
    if (uci_move_list.empty()) return;

    // Against an engine, undo the human's last move and everything after it, so the same side
    // is to move again. In human-vs-human or engine-vs-engine, take back one ply.
    size_t undo_count = 1;
    if (white_is_engine != black_is_engine) {
        const bool human_white = !white_is_engine;
        size_t last_human_index = uci_move_list.size();
        for (size_t i = 0; i < uci_move_list.size(); ++i) {
            if (((i % 2 == 0) == human_white)) last_human_index = i;
        }
        if (last_human_index == uci_move_list.size()) return; // No human move to take back yet.
        undo_count = uci_move_list.size() - last_human_index;
    }

    const bool was_started = m_game_started;
    m_game_started = false;
    ++m_engine_generation;
    m_engine_cancel_sent = false;
    cancel_hint_search();
    m_board.clear_arrow();
    stop_engine_thread();

    for (size_t i = 0; i < undo_count && !uci_move_list.empty(); ++i) {
        if (!m_board.undo_move()) break;
        uci_move_list.pop_back();
        m_moves.remove_last_move();
    }
    m_moves.clear_result();
    m_history_fen = m_board.get_fen();
    m_game_finished = false;
    m_game_over_shown = false;
    m_game_status.set_visible(false);
    m_board.set_input_enabled(true);
    m_white_card.set_locked(false);
    m_black_card.set_locked(false);
    sync_clock_settings();
    update_clock_labels();

    m_game_started = was_started;
    update_control_states();
    if (m_game_started) {
        const bool white = is_white_turn();
        if ((white && white_is_engine) || (!white && black_is_engine)) {
            trigger_engine_move();
        }
    }
}

void ChessboardTab::on_hint_button_clicked() {
    if (m_engine_thread.joinable()) {
        m_game_status.set_text("Wait for the engine to finish its move before asking for a hint.");
        m_game_status.set_visible(true);
        return;
    }
    const bool white = is_white_turn();
    const auto entry = selected_engine(white);
    if (!entry) {
        m_game_status.set_text("Add an engine in Setup to use Hint.");
        m_game_status.set_visible(true);
        return;
    }

    cancel_hint_search();
    m_board.clear_arrow();
    m_game_status.set_visible(false);

    PlaySettings setup = play_settings_for(white, *entry);
    m_hint_search_white = white;
    const unsigned long generation = ++m_hint_generation;
    {
        std::lock_guard<std::mutex> lock(m_hint_mutex);
        m_hint_best_move.clear();
        m_hint_error.clear();
        m_hint_result_generation = 0;
    }

    const std::string position_cmd = m_board.position_command();
    m_hint_busy = true;
    m_hint_thread = std::thread(&ChessboardTab::run_hint_calculation, this, white, setup,
                                generation, position_cmd);
    update_control_states();
}

void ChessboardTab::on_player_move_played(const std::string& uci_move) {
    record_move(uci_move);
    
    // The engine only answers once Play has started the game.
    bool white_to_move = is_white_turn();
    if (m_game_started && ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine))) {
        trigger_engine_move();
    }
    update_control_states();
}

// The single path every move takes, whoever played it: record the UCI move, put its
// SAN in the table, and carry the position forward for the next one.
void ChessboardTab::record_move(const std::string& uci_move) {
    cancel_hint_search();
    m_board.clear_arrow();

    const Side mover = side_to_move_in(m_history_fen);
    if (uci_move_list.empty()) sync_clock_settings();
    uci_move_list.push_back(uci_move);

    if (m_game_started) {
        m_clock.on_move(mover, now_ms());
        if (m_clock.started()) {
            m_white_card.set_locked(true);
            m_black_card.set_locked(true);
        }
    }

    char san[64] = {0};
    const int32_t rc = san_from_fen_and_uci(m_history_fen.c_str(), uci_move.c_str(),
                                            san, sizeof(san));
    // A move that cannot be rendered still gets a row, as UCI: a silently missing
    // row would corrupt the scorebook.
    const std::string san_text = rc == 0 ? std::string(san) : uci_move;
    m_moves.append_move(san_text);

    m_history_fen = m_board.get_fen();
    if (m_game_started) {
        end_game_if_over();
    }
    check_game_end();
}

// Evaluates checkmate and draw rules (stalemate, insufficient material, threefold repetition,
// fifty-move rule) over the full move history and ends the game when any condition holds.
void ChessboardTab::check_game_end() {
    if (m_game_finished || m_game_over_shown) return;

    const std::string moves_str = join_uci_moves(uci_move_list);
    const int32_t state =
        game_state_from_history(m_board.start_fen().c_str(), moves_str.c_str());
    if (state <= GAME_STATE_ONGOING) return;

    std::string status_text;
    std::string score_text;
    std::string detail_text;
    switch (state) {
    case GAME_STATE_CHECKMATE_WHITE_WINS:
        status_text = "Checkmate. White wins (1-0).";
        score_text = "1-0";
        detail_text = "White wins · Checkmate";
        break;
    case GAME_STATE_CHECKMATE_BLACK_WINS:
        status_text = "Checkmate. Black wins (0-1).";
        score_text = "0-1";
        detail_text = "Black wins · Checkmate";
        break;
    case GAME_STATE_DRAW_STALEMATE:
        status_text = "Stalemate. Draw (1/2-1/2).";
        score_text = "1/2-1/2";
        detail_text = "Draw · Stalemate";
        break;
    case GAME_STATE_DRAW_THREEFOLD:
        status_text = "Threefold repetition. Draw (1/2-1/2).";
        score_text = "1/2-1/2";
        detail_text = "Draw · Threefold repetition";
        break;
    case GAME_STATE_DRAW_FIFTY_MOVE:
        status_text = "Fifty-move rule. Draw (1/2-1/2).";
        score_text = "1/2-1/2";
        detail_text = "Draw · Fifty-move rule";
        break;
    case GAME_STATE_DRAW_INSUFFICIENT_MATERIAL:
        status_text = "Insufficient material. Draw (1/2-1/2).";
        score_text = "1/2-1/2";
        detail_text = "Draw · Insufficient material";
        break;
    default:
        return;
    }

    m_game_finished = true;
    if (m_clock_enabled && m_clock.started() && !m_clock.over()) {
        m_clock.pause(now_ms());
    }
    m_board.set_input_enabled(false);
    m_game_status.set_text(status_text);
    m_game_status.set_visible(true);
    m_moves.set_result(score_text, detail_text);
    update_clock_labels();
    update_control_states();
}

bool ChessboardTab::is_white_turn() const {
    std::string fen = m_board.get_fen();
    size_t first_space = fen.find(' ');
    if (first_space != std::string::npos && first_space + 1 < fen.length()) {
        return fen[first_space + 1] == 'w';
    }
    return true;
}

// A side's clock comes from its own card when it is human, and from the other card when it is
// the engine (an engine card has no time control of its own). Engine against engine has none.
ClockSetting ChessboardTab::clock_setting_for(Side side) const {
    const PlayerCard& own = side == Side::White ? m_white_card : m_black_card;
    const PlayerCard& other = side == Side::White ? m_black_card : m_white_card;
    const PlayerCard& source = own.is_engine() ? other : own;
    if (source.is_engine()) return {};
    return ClockSetting{true, source.initial_minutes() * 60000LL, source.increment_seconds() * 1000LL};
}

// Before the first move the cards may still change, so the clocks follow them. Once a move is
// made the settings are fixed, and the cards are locked when the clocks start.
void ChessboardTab::sync_clock_settings() {
    const ClockSetting white = clock_setting_for(Side::White);
    const ClockSetting black = clock_setting_for(Side::Black);
    m_clock_enabled = white.enabled && black.enabled;
    m_clock.reset(m_clock_enabled, white, black);
    update_clock_visibility();
}

void ChessboardTab::update_clock_visibility() {
    const bool show = m_clocks_shown && m_clock_enabled;
    if (m_white_clock.get_visible() != show) m_white_clock.set_visible(show);
    if (m_black_clock.get_visible() != show) m_black_clock.set_visible(show);
}

bool ChessboardTab::tick_clocks() {
    if (uci_move_list.empty()) sync_clock_settings();
    if (!m_game_started || m_game_finished) return true;
    m_clock.tick(now_ms());
    end_game_if_over();
    update_clock_labels();
    return true;
}

void ChessboardTab::update_clock_labels() {
    if (!m_clock_enabled) return;
    const int64_t now = now_ms();
    const bool live = m_clock.started() && !m_clock.over() && !m_clock.paused() && !m_game_finished;
    const bool white_running = live && m_clock.running() == Side::White;
    const bool black_running = live && m_clock.running() == Side::Black;
    const int64_t white_ms = m_clock.remaining_ms(Side::White, now);
    const int64_t black_ms = m_clock.remaining_ms(Side::Black, now);
    const bool started = m_clock.started();
    paint_clock(m_white_clock, "White", white_ms, white_running, started && white_ms < kLowTimeMs);
    paint_clock(m_black_clock, "Black", black_ms, black_running, started && black_ms < kLowTimeMs);
}

// The strip above the board is always the opponent's: the board is flipped, the strips swap.
void ChessboardTab::update_clock_layout() {
    m_board_column.remove(m_black_clock);
    m_board_column.remove(m_board);
    m_board_column.remove(m_white_clock);
    if (m_board.is_flipped()) {
        m_board_column.append(m_white_clock);
        m_board_column.append(m_board);
        m_board_column.append(m_black_clock);
    } else {
        m_board_column.append(m_black_clock);
        m_board_column.append(m_board);
        m_board_column.append(m_white_clock);
    }
}

void ChessboardTab::end_game_if_over() {
    if (!m_clock.over() || m_game_over_shown || m_game_finished) return;
    m_game_over_shown = true;
    m_board.set_input_enabled(false);

    if (m_engine_thread.joinable()) {
        ++m_engine_generation;
        if (!m_engine_cancel_sent && send_to_side_engine(m_engine_search_white ? 0 : 1, "stop")) {
            m_engine_cancel_sent = true;
        }
    }

    const Side loser = m_clock.loser();
    const int winner_side = (loser == Side::White) ? 1 : 0; // 0 = White, 1 = Black
    const bool draw_by_material =
        has_insufficient_material_from_fen(m_history_fen.c_str(), winner_side) == 1;
    if (draw_by_material) {
        m_game_status.set_text(
            std::string(loser == Side::White ? "White" : "Black") +
            " timed out vs insufficient material. Draw (1/2-1/2).");
        m_moves.set_result("1/2-1/2", "Draw · Insufficient material");
    } else if (loser == Side::White) {
        m_game_status.set_text("White loses on time. Black wins (0-1).");
        m_moves.set_result("0-1", "Black wins · Time out");
    } else {
        m_game_status.set_text("Black loses on time. White wins (1-0).");
        m_moves.set_result("1-0", "White wins · Time out");
    }
    m_game_status.set_visible(true);
    update_clock_labels();
    update_control_states();
}

void ChessboardTab::sync_player_types() {
    white_is_engine = m_white_card.is_engine();
    black_is_engine = m_black_card.is_engine();
    update_card_engine_capabilities(true);
    update_card_engine_capabilities(false);

    // If the side that is thinking just stopped being an engine, stop its search and
    // throw away the result; otherwise an engine move would land on a human's turn.
    if (m_engine_thread.joinable()) {
        const bool search_side_is_engine = m_engine_search_white ? white_is_engine : black_is_engine;
        if (!search_side_is_engine) {
            ++m_engine_generation;
            if (!m_engine_cancel_sent && send_to_side_engine(m_engine_search_white ? 0 : 1, "stop")) {
                m_engine_cancel_sent = true;
            }
        }
    }

    if (!m_game_started) {
        update_control_states();
        return;
    }

    bool white_to_move = is_white_turn();
    if ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine)) {
        if (!m_engine_thread.joinable()) {
            trigger_engine_move();
        }
    }
    
    update_control_states();
}

void ChessboardTab::refresh_engine_choices() {
    std::vector<std::string> names;
    for (const auto& engine : AppConfig::instance().engines()) names.push_back(engine.name);
    m_white_card.set_engine_names(names);
    m_black_card.set_engine_names(names);
    for (bool white : {true, false}) {
        const int side = white ? 0 : 1;
        const auto engine = selected_engine(white);
        const std::string chosen = engine ? engine->name : "";
        if (chosen != m_card_engine_name[side]) {
            m_card_engine_name[side] = chosen;
            m_card_probed_path[side].clear();
            PlayerCard& card = white ? m_white_card : m_black_card;
            card.clear_uci_overrides();
            m_side_pending_buttons[side].clear();
            if (engine) card.apply_engine_default_limit(engine->go);
        }
        update_card_engine_capabilities(white);
    }
}

void ChessboardTab::on_engine_choice_changed(bool white) {
    const int side = white ? 0 : 1;
    const auto engine = selected_engine(white);
    const std::string chosen = engine ? engine->name : "";
    if (chosen != m_card_engine_name[side]) {
        m_card_engine_name[side] = chosen;
        m_card_probed_path[side].clear();
        PlayerCard& card = white ? m_white_card : m_black_card;
        card.clear_uci_overrides();
        m_side_pending_buttons[side].clear();
        if (engine) card.apply_engine_default_limit(engine->go);
    }
    update_card_engine_capabilities(white);

    // If this side is already thinking, stop the search. Its bestmove is discarded by
    // the generation check, and the completion handler starts a fresh search with the
    // newly chosen engine.
    if (m_engine_thread.joinable()) {
        if (is_white_turn() == white && m_engine_search_white == white) {
            ++m_engine_generation;
            if (!m_engine_cancel_sent && send_to_side_engine(side, "stop")) {
                m_engine_cancel_sent = true;
            }
        }
        return;
    }

    if (m_hint_thread.joinable()) cancel_hint_search();
    if (!engine || engine->name != m_side_engine_name[side]) release_side_engine(side);
    if (m_game_started && is_white_turn() == white && engine) trigger_engine_move();
    update_control_states();
}

void ChessboardTab::apply_engine_capabilities(bool white, const EngineEntry& entry,
                                              const EngineProbe& probe, bool preserve_existing) {
    const int side = white ? 0 : 1;
    PlayerCard& card = white ? m_white_card : m_black_card;
    m_card_probed_path[side] = entry.path;

    EngineCardCapabilities caps;
    if (!probe.ok) {
        card.set_engine_capabilities(caps);
        return;
    }

    auto find_ci = [](const std::map<std::string, std::string>& opts,
                      const std::string& key) -> const std::string* {
        for (const auto& [k, v] : opts) {
            if (iequals(k, key)) return &v;
        }
        return nullptr;
    };
    auto clamp_to_int = [](long long v) -> int {
        return static_cast<int>(std::clamp<long long>(
            v, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
    };
    auto parse_int_value = [&](const std::string& text, int& out) -> bool {
        try {
            size_t pos = 0;
            const long long v = std::stoll(text, &pos);
            if (pos != text.size()) return false;
            out = clamp_to_int(v);
            return true;
        } catch (...) {
            return false;
        }
    };

    // UCI_LimitStrength + UCI_Elo
    const UciOption* limit_opt = find_declared_option(probe.option_defs, "UCI_LimitStrength");
    const UciOption* elo_opt = find_declared_option(probe.option_defs, "UCI_Elo");
    if (limit_opt && limit_opt->type == UciOptionType::Check &&
        elo_opt && elo_opt->type == UciOptionType::Spin &&
        elo_opt->max_value > elo_opt->min_value) {
        caps.elo_supported = true;
        caps.elo_min = clamp_to_int(elo_opt->min_value);
        caps.elo_max = clamp_to_int(elo_opt->max_value);
        caps.elo_active_default = iequals(limit_opt->default_value, "true");
        caps.elo_default = std::clamp(1500, caps.elo_min, caps.elo_max);
        parse_int_value(elo_opt->default_value, caps.elo_default);

        if (const std::string* cfg_limit = find_ci(entry.options, "UCI_LimitStrength")) {
            caps.elo_active_default = iequals(*cfg_limit, "true");
        }
        if (const std::string* cfg_elo = find_ci(entry.options, "UCI_Elo")) {
            parse_int_value(*cfg_elo, caps.elo_default);
        }
        if (preserve_existing && card.elo_supported()) {
            caps.elo_active_default = card.limit_strength();
            caps.elo_default = card.elo();
        }
        if (const std::string* ov_limit = find_ci(card.uci_overrides(), "UCI_LimitStrength")) {
            caps.elo_active_default = iequals(*ov_limit, "true");
        }
        if (const std::string* ov_elo = find_ci(card.uci_overrides(), "UCI_Elo")) {
            parse_int_value(*ov_elo, caps.elo_default);
        }
        caps.elo_default = std::clamp(caps.elo_default, caps.elo_min, caps.elo_max);
    }

    // Threads
    const UciOption* threads_opt = find_declared_option(probe.option_defs, "Threads");
    if (threads_opt && threads_opt->type == UciOptionType::Spin &&
        threads_opt->max_value > threads_opt->min_value) {
        caps.threads_supported = true;
        caps.threads_min = clamp_to_int(threads_opt->min_value);
        caps.threads_max = clamp_to_int(threads_opt->max_value);
        caps.threads_default = std::clamp(1, caps.threads_min, caps.threads_max);
        parse_int_value(threads_opt->default_value, caps.threads_default);

        if (const std::string* cfg_threads = find_ci(entry.options, "Threads")) {
            parse_int_value(*cfg_threads, caps.threads_default);
        }
        if (preserve_existing && card.threads_supported()) {
            caps.threads_default = card.threads();
        }
        if (const std::string* ov_threads = find_ci(card.uci_overrides(), "Threads")) {
            parse_int_value(*ov_threads, caps.threads_default);
        }
        caps.threads_default = std::clamp(caps.threads_default, caps.threads_min, caps.threads_max);
    }

    // Hash
    const UciOption* hash_opt = find_declared_option(probe.option_defs, "Hash");
    if (hash_opt && hash_opt->type == UciOptionType::Spin &&
        hash_opt->max_value > hash_opt->min_value) {
        caps.hash_supported = true;
        caps.hash_min = clamp_to_int(hash_opt->min_value);
        caps.hash_max = clamp_to_int(hash_opt->max_value);
        caps.hash_default = std::clamp(128, caps.hash_min, caps.hash_max);
        parse_int_value(hash_opt->default_value, caps.hash_default);

        if (const std::string* cfg_hash = find_ci(entry.options, "Hash")) {
            parse_int_value(*cfg_hash, caps.hash_default);
        }
        if (preserve_existing && card.hash_supported()) {
            caps.hash_default = card.hash_mb();
        }
        if (const std::string* ov_hash = find_ci(card.uci_overrides(), "Hash")) {
            parse_int_value(*ov_hash, caps.hash_default);
        }
        caps.hash_default = std::clamp(caps.hash_default, caps.hash_min, caps.hash_max);
    }

    // MultiPV (used for randomized move sampling)
    const UciOption* multipv_opt = find_declared_option(probe.option_defs, "MultiPV");
    if (multipv_opt && multipv_opt->type == UciOptionType::Spin && multipv_opt->max_value > 1) {
        caps.multipv_supported = true;
        caps.multipv_max = clamp_to_int(multipv_opt->max_value);
    }

    card.set_engine_capabilities(caps);
}

void ChessboardTab::update_card_engine_capabilities(bool white) {
    const int side = white ? 0 : 1;
    PlayerCard& card = white ? m_white_card : m_black_card;
    if (!card.is_engine()) return;

    const auto entry = selected_engine(white);
    if (!entry) {
        m_card_probed_path[side].clear();
        card.set_engine_capabilities(EngineCardCapabilities{});
        return;
    }

    if (m_card_probed_path[side] == entry->path) return;

    if (auto it = m_option_probe_cache.find(entry->path);
        it != m_option_probe_cache.end() && it->second.ok) {
        apply_engine_capabilities(white, *entry, it->second);
        return;
    }

    card.set_engine_capabilities(EngineCardCapabilities{});
    if (!m_probes_in_flight.insert(entry->path).second) return;

    const std::string path = entry->path;
    auto bridge = m_probe_bridge;
    probe_engine_async(path, [bridge, path](EngineProbe probe) {
        std::lock_guard<std::mutex> lock(bridge->mutex);
        if (!bridge->alive) return;
        bridge->completed.emplace_back(path, std::move(probe));
        if (bridge->dispatcher) bridge->dispatcher->emit();
    });
}

void ChessboardTab::on_option_probe_finished() {
    std::vector<std::pair<std::string, EngineProbe>> completed;
    {
        std::lock_guard<std::mutex> lock(m_probe_bridge->mutex);
        completed.swap(m_probe_bridge->completed);
    }

    for (auto& [path, probe] : completed) {
        m_probes_in_flight.erase(path);
        if (probe.ok) {
            m_option_probe_cache[path] = probe;
            m_uci_dialog.cache_probe(path, probe);
        }
        for (bool white : {true, false}) {
            const auto entry = selected_engine(white);
            if (entry && entry->path == path) {
                apply_engine_capabilities(white, *entry, probe);
            }
        }
    }
}

void ChessboardTab::on_uci_options_requested(bool white) {
    const auto entry = selected_engine(white);
    if (!entry) return;

    PlayerCard& card = white ? m_white_card : m_black_card;
    card.commit_inputs();
    std::map<std::string, std::string> current_values = entry->options;
    if (card.threads_supported()) {
        current_values["Threads"] = std::to_string(card.threads());
    }
    if (card.hash_supported()) {
        current_values["Hash"] = std::to_string(card.hash_mb());
    }
    if (card.elo_supported()) {
        current_values["UCI_LimitStrength"] = card.limit_strength() ? "true" : "false";
        current_values["UCI_Elo"] = std::to_string(card.elo());
    }
    for (const auto& [name, value] : card.uci_overrides()) {
        current_values[name] = value;
    }

    const int side = white ? 0 : 1;
    auto* parent = dynamic_cast<Gtk::Window*>(get_root());
    m_uci_dialog.open(
        parent,
        white ? "White" : "Black",
        *entry,
        current_values,
        [this, white](const std::map<std::string, std::string>& overrides) {
            PlayerCard& target = white ? m_white_card : m_black_card;
            target.set_uci_overrides(overrides);
        },
        [this, side, white](const std::string& option_name) {
            m_side_pending_buttons[side].push_back(option_name);
            on_engine_settings_changed(white);
        });
}

void ChessboardTab::on_engine_settings_changed(bool white) {
    const bool side_is_engine = white ? white_is_engine : black_is_engine;
    if (!side_is_engine || !m_game_started) return;
    if (m_hint_thread.joinable() && m_hint_search_white == white) cancel_hint_search();

    // The new depth/threads/hash applies when that side next moves. If it is already
    // thinking, cancel the old search so the settings take effect now instead of after
    // a potentially very long Lc0 search.
    if (is_white_turn() != white) return;

    const int side = white ? 0 : 1;
    if (m_engine_thread.joinable()) {
        ++m_engine_generation;
        if (!m_engine_cancel_sent && send_to_side_engine(side, "stop")) {
            m_engine_cancel_sent = true;
        }
        return;
    }

    trigger_engine_move();
}

std::optional<EngineEntry> ChessboardTab::selected_engine(bool white) const {
    const std::string name = (white ? m_white_card : m_black_card).selected_engine_name();
    for (const auto& engine : AppConfig::instance().engines()) {
        if (engine.name == name) return engine;
    }
    return std::nullopt;
}

PlaySettings ChessboardTab::play_settings_for(bool white, const EngineEntry& entry) {
    const int side = white ? 0 : 1;
    PlayerCard& card = white ? m_white_card : m_black_card;
    card.commit_inputs();
    PlaySettings setup;
    setup.entry = entry;
    setup.elo_supported = card.elo_supported();
    setup.limit_strength = card.limit_strength();
    setup.elo = card.elo();
    setup.threads_supported = card.threads_supported();
    setup.threads = card.threads();
    setup.hash_supported = card.hash_supported();
    setup.hash_mb = card.hash_mb();
    setup.multipv_supported = card.multipv_supported();
    setup.multipv_max = card.multipv_max();
    setup.randomness = card.randomness();
    setup.depth = card.depth();
    setup.limit = card.search_limit();
    setup.uci_options = card.uci_overrides();
    setup.pending_buttons.swap(m_side_pending_buttons[side]);
    return setup;
}

// Writes one UCI command to a side's engine, if it has one. The slot lock keeps the engine
// from being released while the command is written. Returns whether a command was sent.
bool ChessboardTab::send_to_side_engine(int side, const char* command) {
    std::lock_guard<std::mutex> lock(m_side_engine_mutex);
    ChessEngine* engine = m_side_engine[side].load();
    if (!engine) return false;
    chess_engine_send(engine, command);
    return true;
}

void ChessboardTab::release_side_engine(int side) {
    // Clear the slot first, under the lock: from here on nothing can reach the engine.
    ChessEngine* engine = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_side_engine_mutex);
        engine = m_side_engine[side].exchange(nullptr);
    }
    m_side_engine_name[side].clear();
    m_side_option_defs[side].clear();
    m_side_applied_options[side].clear();
    if (!engine) return;
    // Bounded: quits the engine, and kills it if it does not leave promptly.
    chess_engine_terminate(engine);
    chess_engine_destroy(engine);
}

// Returns the side's engine, launching it on first use. The uci reply says which options
// this engine accepts, so undeclared options are never sent. When reusing an already-running
// engine, any option whose value changed (or was reset to default) is sent live before `go`.
ChessEngine* ChessboardTab::ensure_side_engine(int side, const PlaySettings& setup) {
    if (ChessEngine* current = m_side_engine[side].load();
        current && m_side_engine_name[side] == setup.entry.name) {
        const auto desired = build_desired_uci_options(m_side_option_defs[side], setup);
        bool sent_any = false;

        for (const auto& [name, value] : desired) {
            const auto it = m_side_applied_options[side].find(name);
            if (it == m_side_applied_options[side].end() || it->second != value) {
                chess_engine_send(current, ("setoption name " + name + " value " + value).c_str());
                sent_any = true;
            }
        }
        for (const auto& [name, prev_value] : m_side_applied_options[side]) {
            if (desired.find(name) != desired.end()) continue;
            if (const UciOption* opt = find_declared_option(m_side_option_defs[side], name);
                opt && prev_value != opt->default_value) {
                chess_engine_send(
                    current, ("setoption name " + opt->name + " value " + opt->default_value).c_str());
                sent_any = true;
            }
        }
        for (const auto& btn : setup.pending_buttons) {
            if (const UciOption* opt = find_declared_option(m_side_option_defs[side], btn);
                opt && opt->type == UciOptionType::Button) {
                chess_engine_send(current, ("setoption name " + opt->name).c_str());
                sent_any = true;
            }
        }
        if (sent_any) {
            chess_engine_send(current, "isready");
            char* ready = chess_engine_read_until(current, "readyok");
            if (!ready) {
                release_side_engine(side);
                return nullptr;
            }
            chess_engine_free_string(ready);
        }
        m_side_applied_options[side] = desired;
        return current;
    }
    release_side_engine(side);

    ChessEngine* engine = chess_engine_launch(setup.entry.path.c_str());
    if (!engine) return nullptr;

    // Published before the handshake, so a shutdown that starts now can reach this engine.
    {
        std::lock_guard<std::mutex> lock(m_side_engine_mutex);
        m_side_engine[side] = engine;
    }
    m_side_engine_name[side] = setup.entry.name;

    chess_engine_send(engine, "uci");
    char* raw = chess_engine_read_all_until(engine, "uciok");
    const EngineProbe probe = parse_uci_reply(raw ? raw : "");
    if (raw) chess_engine_free_string(raw);
    if (!probe.ok) {
        release_side_engine(side);
        return nullptr;
    }

    m_side_option_defs[side] = probe.option_defs;
    const auto desired = build_desired_uci_options(m_side_option_defs[side], setup);
    for (const auto& [name, value] : desired) {
        chess_engine_send(engine, ("setoption name " + name + " value " + value).c_str());
    }
    for (const auto& btn : setup.pending_buttons) {
        if (const UciOption* opt = find_declared_option(m_side_option_defs[side], btn);
            opt && opt->type == UciOptionType::Button) {
            chess_engine_send(engine, ("setoption name " + opt->name).c_str());
        }
    }
    m_side_applied_options[side] = desired;

    chess_engine_send(engine, "ucinewgame");
    chess_engine_send(engine, "isready");
    char* ready = chess_engine_read_until(engine, "readyok");
    if (!ready) {
        release_side_engine(side);
        return nullptr;
    }
    chess_engine_free_string(ready);

    return engine;
}

void ChessboardTab::run_engine_calculation(bool white, PlaySettings setup, unsigned long generation,
                                           std::string position_cmd) {
    // Marks this thread as running for the destructor. Shutdown means no new engine work.
    BusyFlag busy{m_engine_busy};
    if (m_shutting_down) return;

    ChessEngine* engine = ensure_side_engine(white ? 0 : 1, setup);
    if (!engine) {
        {
            std::lock_guard<std::mutex> lock(m_engine_mutex);
            m_engine_error = "Could not start " + setup.entry.name + ". Check its path in Setup.";
            m_engine_result_generation = generation;
        }
        m_engine_dispatcher.emit();
        return;
    }

    // The UI thread snapshotted the full history (start FEN + every UCI move) before
    // starting this worker. Replaying the moves lets the engine detect threefold
    // repetition and the fifty-move rule instead of judging an isolated position.
    chess_engine_send(engine, position_cmd.c_str());

    const std::string go_cmd = build_play_go_command(setup);
    chess_engine_send(engine, go_cmd.c_str());

    std::string chosen_move;
    if (setup.randomness > 0 && setup.multipv_supported) {
        std::map<int, CandidateMove> by_multipv;
        std::string bestmove;
        for (;;) {
            char* raw = chess_engine_read_line(engine);
            if (!raw) break;
            const std::string line(raw);
            chess_engine_free_string(raw);

            if (line.rfind("bestmove", 0) == 0) {
                bestmove = extract_move_from_bestmove(line.c_str());
                break;
            }
            CandidateMove cand;
            if (parse_play_info_line(line, cand)) {
                auto it = by_multipv.find(cand.multipv);
                if (it == by_multipv.end() ||
                    (!cand.is_bound && (it->second.is_bound || cand.depth >= it->second.depth))) {
                    by_multipv[cand.multipv] = std::move(cand);
                }
            }
        }
        chosen_move = pick_randomized_move(by_multipv, setup.randomness, bestmove);
    } else {
        char* raw_move = chess_engine_read_until(engine, "bestmove");
        if (raw_move) {
            chosen_move = extract_move_from_bestmove(raw_move);
            chess_engine_free_string(raw_move);
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_engine_mutex);
        if (!chosen_move.empty()) {
            m_engine_best_move = std::move(chosen_move);
        }
        m_engine_result_generation = generation;
    }

    m_engine_dispatcher.emit();
}

void ChessboardTab::run_hint_calculation(bool white, PlaySettings setup, unsigned long generation,
                                        std::string position_cmd) {
    BusyFlag busy{m_hint_busy};
    if (m_shutting_down) return;

    // Hints should always show the engine's deterministic best move, not a randomized sample.
    setup.randomness = 0;

    ChessEngine* engine = ensure_side_engine(white ? 0 : 1, setup);
    if (!engine) {
        {
            std::lock_guard<std::mutex> lock(m_hint_mutex);
            m_hint_error = "Could not start " + setup.entry.name + ". Check its path in Setup.";
            m_hint_result_generation = generation;
        }
        m_hint_dispatcher.emit();
        return;
    }

    chess_engine_send(engine, position_cmd.c_str());
    chess_engine_send(engine, build_play_go_command(setup).c_str());

    char* raw_move = chess_engine_read_until(engine, "bestmove");
    {
        std::lock_guard<std::mutex> lock(m_hint_mutex);
        if (raw_move) {
            m_hint_best_move = extract_move_from_bestmove(raw_move);
            chess_engine_free_string(raw_move);
        } else {
            m_hint_error = "The engine returned no hint move.";
        }
        m_hint_result_generation = generation;
    }
    m_hint_dispatcher.emit();
}

void ChessboardTab::on_hint_calculation_finished() {
    if (m_hint_thread.joinable()) m_hint_thread.join();

    std::string move;
    std::string error;
    unsigned long result_generation = 0;
    {
        std::lock_guard<std::mutex> lock(m_hint_mutex);
        move = m_hint_best_move;
        error = m_hint_error;
        result_generation = m_hint_result_generation;
        m_hint_best_move.clear();
        m_hint_error.clear();
    }

    if (result_generation != m_hint_generation || m_shutting_down) {
        update_control_states();
        return;
    }
    if (!error.empty()) {
        m_game_status.set_text(error);
        m_game_status.set_visible(true);
        update_control_states();
        return;
    }
    if (move.empty() || move == "(none)") {
        m_game_status.set_text("The engine returned no hint move.");
        m_game_status.set_visible(true);
        update_control_states();
        return;
    }

    const std::string fen = m_board.get_fen();
    char san[64] = {0};
    if (san_from_fen_and_uci(fen.c_str(), move.c_str(), san, sizeof(san)) != 0) {
        m_game_status.set_text("The engine returned a hint that is not legal here: " + move);
        m_game_status.set_visible(true);
        update_control_states();
        return;
    }

    m_game_status.set_visible(false);
    m_board.set_arrow(move, kHintArrowColor);
    update_control_states();
}

void ChessboardTab::cancel_hint_search(bool force_kill) {
    // Invalidate any result already in flight, even when the worker has already finished.
    ++m_hint_generation;
    if (!m_hint_thread.joinable()) return;

    const int side = m_hint_search_white ? 0 : 1;
    if (!force_kill) {
        send_to_side_engine(side, "stop");

        const auto grace_end = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        while (m_hint_busy && std::chrono::steady_clock::now() < grace_end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    while (m_hint_busy) {
        {
            std::lock_guard<std::mutex> lock(m_side_engine_mutex);
            if (ChessEngine* engine = m_side_engine[side].load()) chess_engine_kill(engine);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    m_hint_thread.join();
}

void ChessboardTab::on_engine_calculation_finished() {
    if (m_engine_thread.joinable()) {
        m_engine_thread.join();
    }

    std::string move_to_play;
    std::string error;
    unsigned long result_generation = 0;
    const bool search_white = m_engine_search_white;
    {
        std::lock_guard<std::mutex> lock(m_engine_mutex);
        move_to_play = m_engine_best_move;
        error = m_engine_error;
        result_generation = m_engine_result_generation;
        m_engine_best_move.clear();
        m_engine_error.clear();
    }

    // A stopped search, an engine/type change, or a result that arrived after the
    // position changed is not allowed to play. If the side still wants to move,
    // restart with the settings the cards hold now.
    const bool superseded = (result_generation != m_engine_generation);
    const bool side_is_engine = search_white ? white_is_engine : black_is_engine;
    const bool still_its_turn = (is_white_turn() == search_white);
    if (!m_game_started || superseded || !side_is_engine || !still_its_turn) {
        if (m_game_started && side_is_engine && still_its_turn) trigger_engine_move();
        update_control_states();
        return;
    }

    if (!error.empty()) {
        m_game_status.set_text(error);
        m_game_status.set_visible(true);
        update_control_states();
        return;
    }

    // The engine's move is discarded if its side ran out of time while it was thinking.
    if (!move_to_play.empty() && !m_clock.over() && !m_game_finished) {
        // Execute the engine move on the board widget
        if (m_board.play_move(move_to_play)) {
            record_move(move_to_play);
            
            // If it is STILL the engine's turn (e.g. Engine vs Engine), trigger again
            bool white_to_move = is_white_turn();
            if (m_game_started &&
                ((white_to_move && white_is_engine) || (!white_to_move && black_is_engine))) {
                trigger_engine_move();
            }
        } else {
            m_game_status.set_text("The engine returned a move that is not legal here: " + move_to_play);
            m_game_status.set_visible(true);
        }
    }
    update_control_states();
}

void ChessboardTab::trigger_engine_move() {
    if (!m_game_started || m_clock.over() || m_clock.paused() || m_game_finished || m_shutting_down) return;
    if (m_engine_thread.joinable()) {
        m_engine_thread.join();
    }
    if (m_hint_thread.joinable()) cancel_hint_search();

    const bool white = is_white_turn();
    const auto entry = selected_engine(white);
    if (!entry) {
        m_game_status.set_text("Choose an engine for this side. Engines are added in Setup.");
        m_game_status.set_visible(true);
        update_control_states();
        return;
    }

    PlaySettings setup = play_settings_for(white, *entry);

    // A new search starts a new generation. Any bestmove still in flight from an older
    // search has a different generation and is discarded in on_engine_calculation_finished.
    m_engine_search_white = white;
    m_engine_cancel_sent = false;
    const unsigned long generation = ++m_engine_generation;
    {
        std::lock_guard<std::mutex> lock(m_engine_mutex);
        m_engine_best_move.clear();
        m_engine_error.clear();
        m_engine_result_generation = 0;
    }

    // Snapshot on the UI thread: the board widget must not be read from the worker, and
    // more moves may be played while this search is running.
    const std::string position_cmd = m_board.position_command();
    m_engine_busy = true;
    m_engine_thread = std::thread(&ChessboardTab::run_engine_calculation, this, white, setup,
                                  generation, position_cmd);
    update_control_states();
}

std::string ChessboardTab::extract_move_from_bestmove(const char* bestmove_line) {
    if (!bestmove_line) return "";
    std::istringstream iss(bestmove_line);
    std::string token, move;
    
    if (!(iss >> token) || token != "bestmove") return "";
    if (iss >> move) return move;
    
    return "";
}

// Ends the search thread on close/Stop. Normally every engine is told to stop and gets a short
// grace period; Stop/Restart use force_kill so the click takes effect immediately even with an
// engine that ignores `stop` while thinking. Killing an engine ends its output, so the thread's
// pending read returns and the thread finishes.
void ChessboardTab::stop_engine_thread(bool force_kill) {
    // Stop/Restart must not wait even when no game search is running: kill idle engines too,
    // so release_side_engine() below only has to reap a process that is already exiting.
    if (force_kill) {
        std::lock_guard<std::mutex> lock(m_side_engine_mutex);
        for (auto& slot : m_side_engine) {
            if (ChessEngine* engine = slot.load()) chess_engine_kill(engine);
        }
    }
    if (!m_engine_thread.joinable()) return;

    if (!force_kill) {
        send_to_side_engine(0, "stop");
        send_to_side_engine(1, "stop");

        const auto grace_end = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        while (m_engine_busy && std::chrono::steady_clock::now() < grace_end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    // Still busy (or force-killing): kill whatever engine is in the slots on each pass, so an
    // engine the thread starts meanwhile is caught as well.
    while (m_engine_busy) {
        {
            std::lock_guard<std::mutex> lock(m_side_engine_mutex);
            for (auto& slot : m_side_engine) {
                if (ChessEngine* engine = slot.load()) chess_engine_kill(engine);
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    m_engine_thread.join();
}

ChessboardTab::~ChessboardTab() {
    if (m_probe_bridge) {
        std::lock_guard<std::mutex> lock(m_probe_bridge->mutex);
        m_probe_bridge->alive = false;
        m_probe_bridge->dispatcher = nullptr;
    }
    m_uci_dialog.close();
    m_clock_timer.disconnect();
    m_shutting_down = true;
    cancel_hint_search();
    stop_engine_thread();
    release_side_engine(0);
    release_side_engine(1);
}
