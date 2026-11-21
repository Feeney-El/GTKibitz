#include "anal.h"
#include "chess_logic_rs.h"
#include "src/engines/engine_probe.h"
#include <gtk/gtk.h>

#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <sstream>

namespace {

constexpr int kMateCp = 1000;

// Numbered SAN for the moves from `start_fen`: "1. e4 e5 2. Nf3", or "1... e5" when Black moves
// first from the loaded position.
std::string format_movetext(const std::string& start_fen, const std::vector<std::string>& sans) {
    std::istringstream in(start_fen);
    std::string board, side, castling, en_passant, halfmove;
    int number = 1;
    in >> board >> side >> castling >> en_passant >> halfmove >> number;
    bool white_moves = side != "b";

    std::string text;
    for (size_t i = 0; i < sans.size(); ++i) {
        if (!text.empty()) text += ' ';
        if (white_moves) {
            text += std::to_string(number) + ". " + sans[i];
        } else if (i == 0) {
            text += std::to_string(number) + "... " + sans[i];
        } else {
            text += sans[i];
        }
        if (!white_moves) ++number;
        white_moves = !white_moves;
    }
    return text;
}

std::string trimmed(const Glib::ustring& text) {
    std::string s = text.raw();
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

// Reads one UCI "info" line. The score is from the side to move, so it is converted to White's
// point of view. Returns false for lines without a depth and a score, such as currmove lines.
// A forced mate is reported as mate with the winner's sign; mate_moves 0 means the side to move
// is checkmated already.
bool parse_info_line(const std::string& line, const std::string& fen, EvalResult& result) {
    std::istringstream in(line);
    std::string token;
    if (!(in >> token) || token != "info") return false;

    bool has_depth = false;
    bool has_score = false;
    int stm_cp = 0;
    result.ok = false;
    result.mate = false;
    result.mate_moves = 0;
    result.best_move.clear();
    while (in >> token) {
        if (token == "depth") {
            has_depth = static_cast<bool>(in >> result.depth);
        } else if (token == "pv") {
            in >> result.best_move;
        } else if (token == "score") {
            std::string kind;
            int value = 0;
            if (!(in >> kind >> value)) return false;
            if (kind == "cp") {
                stm_cp = value;
                result.ok = true;
            } else if (kind == "mate") {
                stm_cp = value > 0 ? kMateCp : -kMateCp;
                result.mate = true;
                result.mate_moves = std::abs(value);
                result.ok = true;
            }
            has_score = true;
        }
    }
    if (!has_depth || !has_score) return false;

    std::istringstream fen_in(fen);
    std::string board, side;
    fen_in >> board >> side;
    result.white_centipawns = side == "b" ? -stm_cp : stm_cp;
    return true;
}

std::string pawns_text(int white_cp) {
    std::ostringstream out;
    out << std::showpos << std::fixed << std::setprecision(2) << white_cp / 100.0;
    return out.str();
}

} // namespace

AnalyzeTab::AnalyzeTab() {
    set_margin(10);

    // -------------------------------------------------------------
    // FEN input: entry + Load (Enter works too), with an inline status line.
    // -------------------------------------------------------------
    m_fen_label.set_text("FEN");
    m_fen_entry.set_hexpand(true);
    m_fen_entry.set_placeholder_text("Paste a FEN, e.g. rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    m_fen_entry.signal_activate().connect(sigc::mem_fun(*this, &AnalyzeTab::on_load_fen));
    m_fen_button.signal_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_load_fen));

    m_fen_box.append(m_fen_label);
    m_fen_box.append(m_fen_entry);
    m_fen_box.append(m_fen_button);

    m_fen_status.set_xalign(0.0);
    m_fen_status.set_wrap(true);
    m_fen_status.set_use_markup(true);

    // -------------------------------------------------------------
    // PGN input: text area only. Loading a game is not implemented yet, so the
    // button is disabled rather than silently doing nothing.
    // -------------------------------------------------------------
    m_pgn_label.set_text("PGN");
    m_pgn_label.set_xalign(0.0);

    m_pgn_view.set_monospace(true);
    m_pgn_view.set_wrap_mode(Gtk::WrapMode::WORD_CHAR);
    m_pgn_view.set_margin(6);

    // Light border around the PGN text area.
    m_pgn_scrolled.add_css_class("pgn-frame");
    if (auto display = Gdk::Display::get_default()) {
        auto css = Gtk::CssProvider::create();
        css->load_from_data(
            ".pgn-frame { border: 1px solid #d0d0d0; border-radius: 6px; }"
            ".pgn-frame text { border-radius: 6px; }"
        );
        Gtk::StyleContext::add_provider_for_display(
            display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }

    m_pgn_scrolled.set_child(m_pgn_view);
    m_pgn_scrolled.set_policy(Gtk::PolicyType::AUTOMATIC, Gtk::PolicyType::AUTOMATIC);
    m_pgn_scrolled.set_size_request(-1, 120);
    m_pgn_scrolled.set_hexpand(true);

    m_pgn_button.set_halign(Gtk::Align::START);
    m_pgn_button.set_sensitive(false);
    m_pgn_button.set_tooltip_text("Loading a game from PGN is not implemented yet");

    // -------------------------------------------------------------
    // Evaluation status and plot, below the inputs.
    // -------------------------------------------------------------
    m_eval_status.set_xalign(0.0);
    m_eval_status.set_wrap(true);
    m_eval_plot.set_vexpand(true);

    // -------------------------------------------------------------
    // Input pane: FEN and PGN. Plot pane: the engine card, then the evaluation status and curve.
    // -------------------------------------------------------------
    m_flip_icon.set("static/button/swap_vert_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_flip_icon.set_pixel_size(20);
    m_flip_button.set_child(m_flip_icon);
    m_flip_button.set_tooltip_text("Flip the board");
    m_flip_button.signal_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_flip_clicked));
    m_button_pane.set_halign(Gtk::Align::START);
    m_button_pane.append(m_flip_button);

    m_input_region.set_size_request(300, 100);
    m_input_region.append(m_button_pane);
    m_input_region.append(m_fen_box);
    m_input_region.append(m_fen_status);
    m_input_region.append(m_pgn_label);
    m_input_region.append(m_pgn_scrolled);
    m_input_region.append(m_pgn_button);

    m_moves_title.set_markup("<b>Moves</b>");
    m_moves_title.set_xalign(0.0);
    m_moves_label.set_xalign(0.0);
    m_moves_label.set_yalign(0.0);
    m_moves_label.set_wrap(true);
    m_moves_label.set_wrap_mode(Pango::WrapMode::WORD_CHAR);
    m_moves_label.set_selectable(true);
    m_moves_label.set_margin(6);
    m_moves_scrolled.set_child(m_moves_label);
    m_moves_scrolled.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_moves_scrolled.set_size_request(-1, 120);
    m_input_region.append(m_moves_title);
    m_input_region.append(m_moves_scrolled);

    // Engine selection pane on top; the evaluation status and curve in their own pane below.
    m_engine_card.signal_toggle_requested().connect(sigc::mem_fun(*this, &AnalyzeTab::on_engine_toggled));
    m_engine_card.signal_engine_changed().connect(sigc::mem_fun(*this, &AnalyzeTab::on_engine_choice_changed));
    m_engine_card.set_status("Engine off");
    m_engine_region.append(m_engine_card);

    m_plot_region.set_size_request(260, 100);
    m_plot_region.append(m_eval_status);
    m_plot_region.append(m_eval_plot);

    m_right_split.set_start_child(m_engine_region);
    m_right_split.set_resize_start_child(false);
    m_right_split.set_shrink_start_child(false);
    m_right_split.set_end_child(m_plot_region);
    m_right_split.set_resize_end_child(true);
    m_right_split.set_shrink_end_child(false);
    m_right_split.set_wide_handle(true);
    m_right_split.set_position(170);

    m_inner_pane.set_start_child(m_input_region);
    m_inner_pane.set_resize_start_child(false);
    m_inner_pane.set_shrink_start_child(false);
    m_inner_pane.set_end_child(m_right_split);
    m_inner_pane.set_resize_end_child(true);
    m_inner_pane.set_shrink_end_child(false);
    m_inner_pane.set_wide_handle(true);
    m_inner_pane.set_position(380);

    // Board on the left, the inputs and plot on the right — the same shape as the Play tab.
    m_board_analyze.set_evaluation_bar_visible(true);

    m_analyze_pane.set_start_child(m_board_analyze);
    m_analyze_pane.set_resize_start_child(true);
    m_analyze_pane.set_shrink_start_child(false);

    m_analyze_pane.set_end_child(m_inner_pane);
    m_analyze_pane.set_resize_end_child(false);
    m_analyze_pane.set_shrink_end_child(false);

    m_analyze_pane.set_wide_handle(true);
    m_analyze_pane.set_hexpand(true);
    m_analyze_pane.set_vexpand(true);

    append(m_analyze_pane);

    // Give the board the larger share of the initial width.
    m_analyze_pane.set_position(460);

    m_board_analyze.signal_move_played().connect(
        sigc::mem_fun(*this, &AnalyzeTab::on_board_move_played));
    m_eval_dispatcher.connect(sigc::mem_fun(*this, &AnalyzeTab::on_evaluation_finished));

    m_eval_status.set_text("Start the engine to evaluate this position.");

    refresh_engine_choices();
    AppConfig::instance().signal_engines_changed().connect(sigc::mem_fun(*this, &AnalyzeTab::refresh_engine_choices));
    m_moves_start_fen = m_board_analyze.get_fen();
    m_moves_last_fen = m_moves_start_fen;
    update_move_list();
}

AnalyzeTab::~AnalyzeTab() {
    stop_engine();
}

// The engine card's button: starts the engine when it is off, stops it when it is running.
void AnalyzeTab::on_engine_toggled() {
    if (m_eval_engine) {
        stop_engine();
    } else {
        start_engine();
    }
}

void AnalyzeTab::start_engine() {
    const std::string name = m_engine_card.selected_engine_name();
    const auto& engines = AppConfig::instance().engines();
    const auto chosen = std::find_if(engines.begin(), engines.end(),
                                     [&name](const EngineEntry& e) { return e.name == name; });
    if (chosen == engines.end()) {
        m_eval_status.set_text("Add an engine in Setup first.");
        m_engine_card.set_status("No engine");
        return;
    }

    m_eval_entry = *chosen;
    m_eval_engine = chess_engine_launch(m_eval_entry.path.c_str());
    if (!m_eval_engine) {
        m_eval_status.set_text("No engine found at " + m_eval_entry.path);
        m_engine_card.set_status("Engine not found");
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_eval_mutex);
        m_eval_stop = false;
        m_eval_has_request = false;
        m_eval_has_result = false;
    }
    m_eval_thread = std::thread(&AnalyzeTab::eval_worker, this);
    m_engine_card.set_running(true);
    m_engine_card.set_status("Starting…");
    request_evaluation();
}

// Stops the search, joins the worker, and quits the engine. The bar and arrow go with it; the plot
// keeps its history so the curve survives a pause.
void AnalyzeTab::stop_engine() {
    if (!m_eval_engine) return;
    {
        std::lock_guard<std::mutex> lock(m_eval_mutex);
        m_eval_stop = true;
        if (m_eval_searching) {
            chess_engine_send(m_eval_engine, "stop");
        }
    }
    m_eval_cv.notify_all();
    if (m_eval_thread.joinable()) {
        m_eval_thread.join();
    }
    chess_engine_terminate(m_eval_engine);
    chess_engine_destroy(m_eval_engine);
    m_eval_engine = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_eval_mutex);
        m_eval_has_request = false;
        m_eval_has_result = false;
    }

    m_board_analyze.clear_evaluation();
    m_board_analyze.clear_arrow();
    m_engine_card.set_running(false);
    m_engine_card.set_status("Engine off");
    m_eval_status.set_text("Engine off. Start it to evaluate this position.");
}

void AnalyzeTab::on_flip_clicked() {
    m_board_analyze.flip_board();
}

void AnalyzeTab::on_load_fen() {
    const std::string fen = trimmed(m_fen_entry.get_text());

    if (fen.empty()) {
        show_fen_status("Paste a FEN first.", false);
        return;
    }

    // The widget validates and keeps its position untouched on failure, so there is
    // no second probe of the logic library here.
    if (m_board_analyze.set_fen(fen)) {
        show_fen_status("Position loaded.", true);
        m_ply = 0;
        m_eval_plot.clear();
        m_moves_start_fen = fen;
        m_moves_last_fen = fen;
        m_moves_san.clear();
        update_move_list();
        request_evaluation();
    } else {
        show_fen_status("Not a legal FEN — the board is unchanged.", false);
    }
}

void AnalyzeTab::show_fen_status(const std::string& message, bool ok) {
    const char* colour = ok ? "#1a7f37" : "#c01c28";
    m_fen_status.set_markup("<span foreground=\"" + std::string(colour) + "\">" +
                            Glib::Markup::escape_text(message).raw() + "</span>");
}

void AnalyzeTab::on_board_move_played(const std::string& uci_move) {
    char san[64];
    const bool rendered = san_from_fen_and_uci(m_moves_last_fen.c_str(), uci_move.c_str(), san, sizeof san) == 0;
    m_moves_san.push_back(rendered ? std::string(san) : uci_move);
    m_moves_last_fen = m_board_analyze.get_fen();
    update_move_list();

    ++m_ply;
    request_evaluation();
}

void AnalyzeTab::update_move_list() {
    const std::string text = format_movetext(m_moves_start_fen, m_moves_san);
    m_moves_label.set_text(text.empty() ? "No moves yet." : text);
}

// Refills the selector from Setup. A refresh changes the selection without the user, so its signal
// is ignored, and a running engine that was removed from Setup is stopped.
void AnalyzeTab::refresh_engine_choices() {
    std::vector<std::string> names;
    for (const auto& engine : AppConfig::instance().engines()) names.push_back(engine.name);

    m_refreshing_engines = true;
    m_engine_card.set_engine_names(names);
    m_refreshing_engines = false;

    if (m_eval_engine && std::find(names.begin(), names.end(), m_eval_entry.name) == names.end()) {
        stop_engine();
    }
}

// The user picked another engine: a running analysis restarts on it, and a stopped one starts on
// it the next time Start is pressed.
void AnalyzeTab::on_engine_choice_changed() {
    if (m_refreshing_engines || !m_eval_engine) return;
    if (m_engine_card.selected_engine_name() == m_eval_entry.name) return;
    stop_engine();
    start_engine();
}

// Replaces the position being analysed. A search already running is stopped, and the worker
// starts the new position once that search reports its bestmove.
void AnalyzeTab::request_evaluation() {
    if (!m_eval_engine) return;
    m_board_analyze.clear_arrow();
    {
        std::lock_guard<std::mutex> lock(m_eval_mutex);
        m_eval_request = EvalRequest{m_board_analyze.get_fen(), m_ply};
        m_eval_has_request = true;
        if (m_eval_searching) {
            chess_engine_send(m_eval_engine, "stop");
        }
    }
    m_eval_cv.notify_one();
    m_eval_status.set_text("Evaluating…");
}

// Analysis runs until the position changes, like an analysis board on a web site: the engine
// searches deeper and deeper, and every info line refines the score shown.
void AnalyzeTab::eval_worker() {
    chess_engine_send(m_eval_engine, "uci");
    char* uci_reply = chess_engine_read_all_until(m_eval_engine, "uciok");
    const EngineProbe probe = parse_uci_reply(uci_reply ? uci_reply : "");
    if (uci_reply) chess_engine_free_string(uci_reply);
    auto declared = [&probe](const std::string& option) {
        return std::find(probe.options.begin(), probe.options.end(), option) != probe.options.end();
    };
    for (const auto& [name, value] : m_eval_entry.options) {
        if (declared(name)) {
            chess_engine_send(m_eval_engine, ("setoption name " + name + " value " + value).c_str());
        }
    }

    chess_engine_send(m_eval_engine, "isready");
    chess_engine_free_string(chess_engine_read_until(m_eval_engine, "readyok"));

    for (;;) {
        EvalRequest request;
        {
            std::unique_lock<std::mutex> lock(m_eval_mutex);
            m_eval_cv.wait(lock, [this] { return m_eval_stop || m_eval_has_request; });
            if (m_eval_stop) return;
            request = m_eval_request;
            m_eval_has_request = false;
            m_eval_searching = true;
            chess_engine_send(m_eval_engine, ("position fen " + request.fen).c_str());
            chess_engine_send(m_eval_engine, "go infinite");
        }

        stream_search(request.fen, request.ply);

        std::lock_guard<std::mutex> lock(m_eval_mutex);
        m_eval_searching = false;
    }
}

// Reads the search's output until its bestmove, posting every scored info line to the GUI thread.
void AnalyzeTab::stream_search(const std::string& fen, int ply) {
    bool posted = false;
    for (;;) {
        char* raw = chess_engine_read_line(m_eval_engine);
        if (!raw) return;
        const std::string line = raw;
        chess_engine_free_string(raw);

        if (line.rfind("bestmove", 0) == 0) {
            // A terminal position (checkmate) gets a bestmove with no score. A search stopped for a
            // newer position reports nothing, because that position is already queued.
            std::lock_guard<std::mutex> lock(m_eval_mutex);
            if (!posted && !m_eval_has_request) {
                m_eval_result = EvalResult{fen, ply, false, 0, 0};
                m_eval_has_result = true;
                m_eval_dispatcher.emit();
            }
            return;
        }

        EvalResult result;
        result.fen = fen;
        result.ply = ply;
        if (!parse_info_line(line, fen, result)) continue;

        posted = true;
        {
            std::lock_guard<std::mutex> lock(m_eval_mutex);
            m_eval_result = result;
            m_eval_has_result = true;
        }
        m_eval_dispatcher.emit();
    }
}

void AnalyzeTab::on_evaluation_finished() {
    EvalResult result;
    {
        std::lock_guard<std::mutex> lock(m_eval_mutex);
        if (!m_eval_has_result) return;
        result = m_eval_result;
        m_eval_has_result = false;
    }

    // The engine was stopped while a result was queued.
    if (!m_eval_engine) return;

    // The board or the ply moved on while the engine was thinking: a newer request is queued.
    if (result.fen != m_board_analyze.get_fen() || result.ply != m_ply) return;

    if (result.best_move.empty()) {
        m_board_analyze.clear_arrow();
    } else {
        m_board_analyze.set_arrow(result.best_move);
    }

    if (!result.ok) {
        m_eval_status.set_text("The engine returned no score for this position.");
        return;
    }

    m_engine_card.set_status("Running · depth " + std::to_string(result.depth));
    m_board_analyze.set_evaluation(result.white_centipawns, result.mate, result.mate_moves);
    m_eval_plot.add_point(result.ply, result.white_centipawns);

    const std::string winner = result.white_centipawns > 0 ? "White" : "Black";
    if (result.mate && result.mate_moves == 0) {
        m_eval_status.set_text("Checkmate: " + winner + " wins");
    } else if (result.mate) {
        m_eval_status.set_text("Mate in " + std::to_string(result.mate_moves) + " for " + winner +
                               ", depth " + std::to_string(result.depth));
    } else {
        m_eval_status.set_text("Evaluation (White): " + pawns_text(result.white_centipawns) +
                               " pawns, depth " + std::to_string(result.depth));
    }
}
