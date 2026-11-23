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
    // Input pane: FEN and PGN. Plot pane: the engine cards, then the evaluation status and curve.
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

    // One card per engine in the top pane. The pane is as tall as its cards, but never more than
    // 70% of the right side; past that the list scrolls. The plot gets the rest (see sync_right_split).
    m_engine_list.set_margin(6);
    m_engine_scrolled.set_child(m_engine_list);
    m_engine_scrolled.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_engine_scrolled.set_propagate_natural_height(true);
    m_engine_region.append(m_engine_scrolled);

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
    // GtkPaned has no size-policy setting, so the split is re-synced every frame; it only moves
    // the handle when the window height or the cards' natural height changes, so a drag holds.
    m_right_split.add_tick_callback([this](const Glib::RefPtr<Gdk::FrameClock>&) {
        sync_right_split();
        return true;
    });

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

    m_eval_status.set_text("Start an engine to evaluate this position.");

    refresh_engine_cards();
    AppConfig::instance().signal_engines_changed().connect(sigc::mem_fun(*this, &AnalyzeTab::refresh_engine_cards));
    AppConfig::instance().signal_engine_colors_changed().connect(sigc::mem_fun(*this, &AnalyzeTab::on_engine_colors_changed));
    m_moves_start_fen = m_board_analyze.get_fen();
    m_moves_last_fen = m_moves_start_fen;
    update_move_list();
}

AnalyzeTab::~AnalyzeTab() {
    for (auto& run : m_runs) stop_run(*run);
}

EngineRun* AnalyzeTab::find_run(const std::string& name) {
    for (auto& run : m_runs) {
        if (run->name == name) return run.get();
    }
    return nullptr;
}

// Right side: the engine cards take their natural height up to 70% of the pane, and the plot takes
// the rest. Recomputed only when the pane height or the cards' natural height changes.
void AnalyzeTab::sync_right_split() {
    const int height = m_right_split.get_height();
    if (height <= 0) return;
    const int cards_natural = m_engine_region.measure(Gtk::Orientation::VERTICAL).sizes.natural;
    if (height == m_split_height && cards_natural == m_split_cards_natural) return;
    m_split_height = height;
    m_split_cards_natural = cards_natural;
    m_right_split.set_position(std::min(cards_natural, height * 7 / 10));
}

// ---------------------------------------------------------------------------
// Cards: one per engine imported in Setup, added/removed as the registry changes.
// ---------------------------------------------------------------------------
void AnalyzeTab::refresh_engine_cards() {
    const auto& engines = AppConfig::instance().engines();

    // Remove cards whose engine was deleted in Setup, stopping its analysis first.
    for (int i = static_cast<int>(m_runs.size()) - 1; i >= 0; --i) {
        EngineRun& run = *m_runs[i];
        const bool still_imported = std::any_of(engines.begin(), engines.end(),
            [&run](const EngineEntry& e) { return e.name == run.name; });
        if (still_imported) continue;
        stop_run(run);
        m_engine_list.remove(*run.card);
        m_runs.erase(m_runs.begin() + i);
    }

    for (const auto& engine : engines) {
        EngineRun* run = find_run(engine.name);
        if (!run) {
            auto fresh = std::make_unique<EngineRun>();
            fresh->name = engine.name;
            fresh->entry = engine;
            fresh->color = engine.color;
            fresh->card = Gtk::make_managed<EngineCard>(engine.name, engine.color);
            fresh->card->signal_toggle_requested().connect(
                sigc::mem_fun(*this, &AnalyzeTab::on_engine_toggled));
            fresh->card->signal_color_changed().connect(
                sigc::mem_fun(*this, &AnalyzeTab::on_engine_color_changed));
            m_engine_list.append(*fresh->card);
            m_runs.push_back(std::move(fresh));
        } else {
            run->entry = engine;
            run->color = engine.color;
            run->card->set_color(engine.color);
        }
    }
    refresh_arrows();
    update_eval_status();
}

void AnalyzeTab::on_engine_toggled(const std::string& name) {
    EngineRun* run = find_run(name);
    if (!run) return;
    if (run->engine) stop_run(*run);
    else start_run(*run);
}

// A colour picked in one card is saved by AppConfig (which emits the signal handled below), and
// applied here immediately so the arrow on the board changes even before that round trip.
void AnalyzeTab::on_engine_color_changed(const std::string& name, const std::string& color) {
    if (EngineRun* run = find_run(name)) {
        run->color = color;
        refresh_arrows();
    }
    AppConfig::instance().set_engine_color(name, color);
}

void AnalyzeTab::on_engine_colors_changed() {
    const auto& engines = AppConfig::instance().engines();
    for (auto& run : m_runs) {
        const auto it = std::find_if(engines.begin(), engines.end(),
            [&run](const EngineEntry& e) { return e.name == run->name; });
        if (it == engines.end()) continue;
        run->color = it->color;
        run->card->set_color(it->color); // blocked: does not re-emit signal_color_changed
    }
    refresh_arrows();
}

void AnalyzeTab::refresh_arrows() {
    std::vector<BoardArrow> arrows;
    for (const auto& run : m_runs) {
        if (run->engine && !run->best_move.empty()) {
            arrows.push_back({run->best_move, run->color});
        }
    }
    m_board_analyze.set_arrows(arrows);
}

// ---------------------------------------------------------------------------
// Engine processes. Each card starts and stops only its own engine.
// ---------------------------------------------------------------------------
void AnalyzeTab::start_run(EngineRun& run) {
    if (run.engine) return;

    run.engine = chess_engine_launch(run.entry.path.c_str());
    if (!run.engine) {
        m_eval_status.set_text("No engine found at " + run.entry.path);
        run.card->set_status("Engine not found");
        return;
    }
    {
        std::lock_guard<std::mutex> lock(run.mutex);
        run.stop = false;
        run.has_request = false;
        run.has_result = false;
    }
    run.has_score = false;
    run.depth = 0;
    run.best_move.clear();
    run.thread = std::thread(&AnalyzeTab::eval_worker, this, std::ref(run));
    run.card->set_running(true);
    run.card->set_status("Starting…");
    {
        std::lock_guard<std::mutex> lock(run.mutex);
        run.request = EvalRequest{m_board_analyze.get_fen(), m_ply,
                                  m_board_analyze.position_command()};
        run.has_request = true;
    }
    run.cv.notify_one();
    update_eval_status();
}

// Stops the search, joins the worker, and quits this engine. Its arrow goes with it; the plot
// keeps its history so the curve survives a pause.
void AnalyzeTab::stop_run(EngineRun& run) {
    if (!run.engine) return;
    {
        std::lock_guard<std::mutex> lock(run.mutex);
        run.stop = true;
        if (run.searching) {
            chess_engine_send(run.engine, "stop");
        }
    }
    run.cv.notify_all();
    if (run.thread.joinable()) {
        run.thread.join();
    }
    chess_engine_terminate(run.engine);
    chess_engine_destroy(run.engine);
    run.engine = nullptr;
    {
        std::lock_guard<std::mutex> lock(run.mutex);
        run.has_request = false;
        run.has_result = false;
        run.searching = false;
    }
    run.has_score = false;
    run.depth = 0;
    run.best_move.clear();

    run.card->set_running(false);
    run.card->set_status("Engine off");
    refresh_arrows();
    update_eval_status();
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
        request_evaluation_all();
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
    request_evaluation_all();
}

void AnalyzeTab::update_move_list() {
    const std::string text = format_movetext(m_moves_start_fen, m_moves_san);
    m_moves_label.set_text(text.empty() ? "No moves yet." : text);
}

// Replaces the position being analysed for every running engine. A search already running is
// stopped, and the worker starts the new position once that search reports its bestmove.
void AnalyzeTab::request_evaluation_all() {
    std::vector<EngineRun*> running;
    for (auto& run : m_runs) {
        if (run->engine) running.push_back(run.get());
    }
    if (running.empty()) return;

    for (EngineRun* run : running) {
        run->best_move.clear();
        {
            std::lock_guard<std::mutex> lock(run->mutex);
            run->request = EvalRequest{m_board_analyze.get_fen(), m_ply,
                                       m_board_analyze.position_command()};
            run->has_request = true;
            if (run->searching) {
                chess_engine_send(run->engine, "stop");
            }
        }
        run->cv.notify_one();
    }
    // Old arrows point to moves from the previous position; hide them until the engines answer.
    m_board_analyze.clear_arrow();
    update_eval_status();
}

// Analysis runs until the position changes, like an analysis board on a web site: the engine
// searches deeper and deeper, and every info line refines the score shown.
void AnalyzeTab::eval_worker(EngineRun& run) {
    chess_engine_send(run.engine, "uci");
    char* uci_reply = chess_engine_read_all_until(run.engine, "uciok");
    const EngineProbe probe = parse_uci_reply(uci_reply ? uci_reply : "");
    if (uci_reply) chess_engine_free_string(uci_reply);
    auto declared = [&probe](const std::string& option) {
        return std::find(probe.options.begin(), probe.options.end(), option) != probe.options.end();
    };
    for (const auto& [name, value] : run.entry.options) {
        if (declared(name)) {
            chess_engine_send(run.engine, ("setoption name " + name + " value " + value).c_str());
        }
    }

    chess_engine_send(run.engine, "isready");
    chess_engine_free_string(chess_engine_read_until(run.engine, "readyok"));

    for (;;) {
        EvalRequest request;
        {
            std::unique_lock<std::mutex> lock(run.mutex);
            run.cv.wait(lock, [&run] { return run.stop || run.has_request; });
            if (run.stop) return;
            request = run.request;
            run.has_request = false;
            run.searching = true;
            chess_engine_send(run.engine, request.position_cmd.c_str());
            chess_engine_send(run.engine, "go infinite");
        }

        stream_search(run, request.fen, request.ply);

        std::lock_guard<std::mutex> lock(run.mutex);
        run.searching = false;
    }
}

// Reads the search's output until its bestmove, posting every scored info line to the GUI thread.
void AnalyzeTab::stream_search(EngineRun& run, const std::string& fen, int ply) {
    bool posted = false;
    for (;;) {
        char* raw = chess_engine_read_line(run.engine);
        if (!raw) return;
        const std::string line = raw;
        chess_engine_free_string(raw);

        if (line.rfind("bestmove", 0) == 0) {
            // A terminal position (checkmate) gets a bestmove with no score. A search stopped for a
            // newer position reports nothing, because that position is already queued.
            std::lock_guard<std::mutex> lock(run.mutex);
            if (!posted && !run.has_request) {
                run.result = EvalResult{fen, ply, false, 0, 0};
                run.has_result = true;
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
            std::lock_guard<std::mutex> lock(run.mutex);
            run.result = result;
            run.has_result = true;
        }
        m_eval_dispatcher.emit();
    }
}

void AnalyzeTab::on_evaluation_finished() {
    EvalResult primary;
    bool have_primary = false;

    for (auto& entry : m_runs) {
        EngineRun& run = *entry;
        EvalResult result;
        {
            std::lock_guard<std::mutex> lock(run.mutex);
            if (!run.has_result) continue;
            result = run.result;
            run.has_result = false;
        }

        // The engine was stopped while a result was queued, or the board moved on.
        if (!run.engine) continue;
        if (result.fen != m_board_analyze.get_fen() || result.ply != m_ply) continue;

        if (!result.best_move.empty()) run.best_move = result.best_move;

        if (!result.ok) {
            run.card->set_status("Running · no score yet");
        } else {
            run.has_score = true;
            run.depth = result.depth;
            run.white_centipawns = result.white_centipawns;
            run.mate = result.mate;
            run.mate_moves = result.mate_moves;
            run.card->set_status("Running · depth " + std::to_string(result.depth) +
                                 (result.best_move.empty() ? "" : " · " + result.best_move));
            if (!have_primary) {
                primary = result;
                have_primary = true;
            }
        }
    }

    // One coloured arrow per engine that has suggested a move.
    refresh_arrows();

    // The bar and the curve stay single-valued, so the first engine with a score drives them.
    if (have_primary) {
        m_board_analyze.set_evaluation(primary.white_centipawns, primary.mate, primary.mate_moves);
        m_eval_plot.add_point(primary.ply, primary.white_centipawns);

        const std::string winner = primary.white_centipawns > 0 ? "White" : "Black";
        if (primary.mate && primary.mate_moves == 0) {
            m_eval_status.set_text("Checkmate: " + winner + " wins");
        } else if (primary.mate) {
            m_eval_status.set_text("Mate in " + std::to_string(primary.mate_moves) + " for " + winner +
                                   ", depth " + std::to_string(primary.depth));
        } else {
            m_eval_status.set_text("Evaluation (White): " + pawns_text(primary.white_centipawns) +
                                   " pawns, depth " + std::to_string(primary.depth));
        }
    }
    update_eval_status();
}

void AnalyzeTab::update_eval_status() {
    int running = 0;
    for (const auto& run : m_runs) {
        if (run->engine) ++running;
    }
    if (running == 0) {
        m_eval_status.set_text(m_runs.empty()
            ? "Add an engine in Setup to analyse this position."
            : "Engine off. Start one to evaluate this position.");
        return;
    }

    // Name the first engine that has reported a score, and how many are running beside it.
    for (const auto& run : m_runs) {
        if (!run->engine || !run->has_score) continue;
        m_eval_status.set_text(std::to_string(running) + " engine" + (running == 1 ? "" : "s") +
                               " · " + run->name + ": " + pawns_text(run->white_centipawns) +
                               " pawns, depth " + std::to_string(run->depth) +
                               (run->best_move.empty() ? "" : " · best " + run->best_move));
        return;
    }
    m_eval_status.set_text(std::to_string(running) + " engine" + (running == 1 ? "" : "s") +
                           " evaluating…");
}
