#include "anal.h"
#include "chess_logic_rs.h"
#include "color_utils.h"
#include "src/engines/engine_probe.h"
#include "src/home_win/position_command.h"
#include "move_list_view.h"
#include "pgn.h"
#include "src/sound/sound_player.h"
#include <gdk/gdkkeysyms.h>
#include <gdkmm/display.h>
#include <gtk/gtk.h>
#include <gtkmm/eventcontrollerscroll.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <set>
#include <sstream>

namespace {

constexpr int kMateCp = 1000;
constexpr size_t kMaxPvMoves = 12;

// Evaluation's Configured command fallback fills `{depth}` with the same depth used by Play.
constexpr int kWalkDepth = 15;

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

bool looks_like_uci_move(const std::string& token) {
    if (token.size() != 4 && token.size() != 5) return false;
    if (token[0] < 'a' || token[0] > 'h' || token[1] < '1' || token[1] > '8') return false;
    if (token[2] < 'a' || token[2] > 'h' || token[3] < '1' || token[3] > '8') return false;
    if (token.size() == 5) {
        const char p = static_cast<char>(std::tolower(static_cast<unsigned char>(token[4])));
        if (p != 'q' && p != 'r' && p != 'b' && p != 'n') return false;
    }
    return true;
}

void resolve_pv_moves(const std::string& base_fen, const std::vector<std::string>& pv_uci,
                      std::vector<PvMove>& out_moves, bool& truncated) {
    out_moves.clear();
    truncated = pv_uci.size() > kMaxPvMoves;
    if (pv_uci.empty()) return;

    std::string cur_fen = base_fen;
    std::istringstream fen_in(cur_fen);
    std::string board, side, castling, ep;
    int halfmove = 0, fullmove = 1;
    fen_in >> board >> side >> castling >> ep >> halfmove >> fullmove;
    bool white = (side != "b");

    const size_t limit = std::min(pv_uci.size(), kMaxPvMoves);
    out_moves.reserve(limit);
    for (size_t i = 0; i < limit; ++i) {
        const std::string& uci = pv_uci[i];
        char san_buf[64] = {0};
        if (san_from_fen_and_uci(cur_fen.c_str(), uci.c_str(), san_buf, sizeof san_buf) != 0) break;
        char next_fen_buf[256] = {0};
        if (play_move_and_get_fen(cur_fen.c_str(), uci.c_str(), next_fen_buf, sizeof next_fen_buf) != 0) break;
        out_moves.push_back(PvMove{uci, san_buf, next_fen_buf, fullmove, white});
        cur_fen = next_fen_buf;
        if (!white) ++fullmove;
        white = !white;
    }
}

bool is_terminal_position(const std::string& fen, bool& is_checkmate) {
    char buf[4096] = {0};
    if (generate_valid_move(fen.c_str(), buf, sizeof buf) != 0) return false;
    if (buf[0] != '\0') return false;
    is_checkmate = (check_state_from_fen(fen.c_str()) == 2);
    return true;
}

double win_prob_for_side(int white_centipawns, bool mate, bool side_is_white) {
    double white_win = 0.5;
    if (mate) {
        white_win = (white_centipawns > 0) ? 1.0 : 0.0;
    } else {
        white_win = 1.0 / (1.0 + std::exp(-0.00368208 * white_centipawns));
    }
    return side_is_white ? white_win : (1.0 - white_win);
}

double mover_win_prob(const PlyScore& score, bool mover_is_white) {
    return win_prob_for_side(score.white_centipawns, score.mate, mover_is_white);
}

int piece_value_at_square(const std::string& fen, const std::string& sq) {
    if (sq.size() < 2 || sq[0] < 'a' || sq[0] > 'h' || sq[1] < '1' || sq[1] > '8') return 0;
    const int target_col = sq[0] - 'a';
    const int target_row = 7 - (sq[1] - '1');
    const size_t placement_end = std::min(fen.find(' '), fen.size());
    int row = 0;
    int col = 0;
    for (size_t i = 0; i < placement_end && row < 8; ++i) {
        const char c = fen[i];
        if (c == '/') {
            ++row;
            col = 0;
        } else if (c >= '1' && c <= '8') {
            col += c - '0';
        } else {
            if (row == target_row && col == target_col) {
                switch (std::toupper(static_cast<unsigned char>(c))) {
                case 'P': return 1;
                case 'N':
                case 'B': return 3;
                case 'R': return 5;
                case 'Q': return 9;
                default: return 0;
                }
            }
            ++col;
        }
    }
    return 0;
}

bool opponent_can_capture_square(const std::string& fen_after, const std::string& dest_sq) {
    if (dest_sq.size() < 2) return false;
    char buf[4096] = {0};
    if (generate_valid_move(fen_after.c_str(), buf, sizeof buf) != 0) return false;
    std::istringstream iss(buf);
    std::string mv;
    while (iss >> mv) {
        if (mv.size() >= 4 && mv.compare(2, 2, dest_sq) == 0) return true;
    }
    return false;
}

int count_legal_moves(const std::string& fen) {
    char buf[4096] = {0};
    if (generate_valid_move(fen.c_str(), buf, sizeof buf) != 0) return 0;
    std::istringstream iss(buf);
    std::string mv;
    int count = 0;
    while (iss >> mv) ++count;
    return count;
}

MoveAnnotation classify_move(const MoveNode& node, const PlyScore& before, const PlyScore& after,
                             const PlyScore* prev_before) {
    const double before_win = mover_win_prob(before, node.white);
    const double after_win = mover_win_prob(after, node.white);
    const double win_loss = std::max(0.0, before_win - after_win);

    if (win_loss >= 0.20) return MoveAnnotation::Blunder;
    if (win_loss >= 0.10) return MoveAnnotation::Mistake;
    if (win_loss >= 0.05) return MoveAnnotation::Inaccuracy;

    if (node.ply > 6 && node.parent && node.uci.size() >= 4 && win_loss <= 0.015 &&
        after_win >= 0.45 && count_legal_moves(node.parent->fen) > 1) {
        const bool is_best = !before.best_move.empty() && node.uci == before.best_move;
        if (is_best && after_win >= 0.55) {
            const int moved_val = piece_value_at_square(node.parent->fen, node.uci.substr(0, 2));
            const int captured_val = piece_value_at_square(node.parent->fen, node.uci.substr(2, 2));
            if (moved_val >= 3 && (moved_val - captured_val) >= 2 &&
                opponent_can_capture_square(node.fen, node.uci.substr(2, 2))) {
                return MoveAnnotation::Brilliant;
            }
        }
        if (after.mate && after_win == 1.0 && !before.mate) {
            return MoveAnnotation::Great;
        }
        if (is_best && prev_before != nullptr &&
            (before_win - mover_win_prob(*prev_before, node.white)) >= 0.15) {
            return MoveAnnotation::Great;
        }
    }

    // Interesting (!?): the move does not hurt the mover's evaluation too much (win_loss < 0.05),
    // and leaves the opponent with only one reply that holds the evaluation while every other reply
    // hurts the opponent significantly (MultiPV #1 vs #2 win-probability gap >= 0.10). Routine equal
    // or winning captures where the opponent's only move is simply recapturing on the same square
    // are excluded so normal piece trades are not flagged.
    if (node.ply > 6 && node.parent && node.uci.size() >= 4 && win_loss < 0.05 &&
        after.has_second && count_legal_moves(node.fen) > 1) {
        const std::string dest_sq = node.uci.substr(2, 2);
        const int moved_val = piece_value_at_square(node.parent->fen, node.uci.substr(0, 2));
        const int captured_val = piece_value_at_square(node.parent->fen, dest_sq);
        const bool routine_trade_recapture =
            captured_val > 0 && captured_val >= moved_val &&
            after.best_move.size() >= 4 && after.best_move.compare(2, 2, dest_sq) == 0;
        if (!routine_trade_recapture) {
            const bool opp_is_white = !node.white;
            const double opp_best_win =
                win_prob_for_side(after.white_centipawns, after.mate, opp_is_white);
            const double opp_second_win =
                win_prob_for_side(after.second_white_centipawns, after.second_mate, opp_is_white);
            if ((opp_best_win - opp_second_win) >= 0.10) {
                return MoveAnnotation::Interesting;
            }
        }
    }

    return MoveAnnotation::None;
}

void clear_eval_annotations_recursive(MoveNode* node) {
    if (!node) return;
    node->eval_annotation = MoveAnnotation::None;
    for (auto& child : node->children) {
        clear_eval_annotations_recursive(child.get());
    }
}

std::string trimmed(const Glib::ustring& text) {
    std::string s = text.raw();
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

// The whole effect of the two copy items. Nothing on screen changes, so the status line is how the
// user learns it happened.
void copy_to_clipboard(const std::string& text) {
    if (auto display = Gdk::Display::get_default()) display->get_clipboard()->set_text(text);
}

int subtree_size(const MoveNode* node) {
    int size = 1;
    for (const auto& child : node->children) size += subtree_size(child.get());
    return size;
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
    result.multipv = 1;
    result.is_bound = false;
    result.best_move.clear();
    result.pv_uci.clear();
    while (in >> token) {
        if (token == "depth") {
            has_depth = static_cast<bool>(in >> result.depth);
        } else if (token == "multipv") {
            int idx = 1;
            if (in >> idx && idx >= 1) result.multipv = idx;
        } else if (token == "pv") {
            std::string mv;
            while (in >> mv) {
                if (looks_like_uci_move(mv)) {
                    result.pv_uci.push_back(mv);
                } else {
                    break;
                }
            }
            if (!result.pv_uci.empty()) result.best_move = result.pv_uci.front();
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
        } else if (token == "lowerbound" || token == "upperbound") {
            result.is_bound = true;
        } else if (token == "string") {
            break;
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

std::string format_pgn_clock(int ms) {
    if (ms < 0) return {};
    const int total_tenths = (ms + 50) / 100;
    const int tenths = total_tenths % 10;
    const int total_seconds = total_tenths / 10;
    const int seconds = total_seconds % 60;
    const int total_minutes = total_seconds / 60;
    const int minutes = total_minutes % 60;
    const int hours = total_minutes / 60;

    std::ostringstream out;
    if (hours > 0) {
        out << hours << ':' << std::setw(2) << std::setfill('0') << minutes << ':'
            << std::setw(2) << std::setfill('0') << seconds;
    } else {
        out << std::setw(2) << std::setfill('0') << minutes << ':'
            << std::setw(2) << std::setfill('0') << seconds;
        if (tenths != 0 || total_seconds < 20) out << '.' << tenths;
    }
    return out.str();
}

std::string format_spent_time(int ms) {
    if (ms < 0) return {};
    const int total_tenths = (ms + 50) / 100;
    const int tenths = total_tenths % 10;
    const int total_seconds = total_tenths / 10;
    std::ostringstream out;
    if (total_seconds >= 60) {
        out << (total_seconds / 60) << "m " << (total_seconds % 60) << '.' << tenths << 's';
    } else {
        out << total_seconds << '.' << tenths << 's';
    }
    return out.str();
}

// One score as the status line reads it. A forced mate is its distance, the way the evaluation bar
// labels it: the ±1000 cp the UCI mate was converted to is a placeholder for the bar, not a score a
// player can read as "+10.00 pawns".
std::string score_text(bool mate, int mate_moves, int white_centipawns) {
    if (!mate) return pawns_text(white_centipawns) + " pawns";
    return mate_moves == 0 ? "checkmate" : "M" + std::to_string(mate_moves);
}

int live_limit_index(SearchLimitMode mode) {
    switch (mode) {
    case SearchLimitMode::Unlimited: return 0;
    case SearchLimitMode::Depth: return 1;
    case SearchLimitMode::Nodes: return 2;
    case SearchLimitMode::Time: return 3;
    default: return 0;
    }
}

SearchLimitMode live_limit_mode(int index) {
    switch (index) {
    case 1: return SearchLimitMode::Depth;
    case 2: return SearchLimitMode::Nodes;
    case 3: return SearchLimitMode::Time;
    default: return SearchLimitMode::Unlimited;
    }
}

int evaluation_limit_index(SearchLimitMode mode) {
    switch (mode) {
    case SearchLimitMode::Depth: return 1;
    case SearchLimitMode::Nodes: return 2;
    case SearchLimitMode::Time: return 3;
    default: return 0;
    }
}

SearchLimitMode evaluation_limit_mode(int index) {
    switch (index) {
    case 1: return SearchLimitMode::Depth;
    case 2: return SearchLimitMode::Nodes;
    case 3: return SearchLimitMode::Time;
    default: return SearchLimitMode::EngineDefault;
    }
}

std::string go_command(const SearchLimit& limit) {
    switch (limit.mode) {
    case SearchLimitMode::Depth: return "go depth " + std::to_string(limit.value);
    case SearchLimitMode::Nodes: return "go nodes " + std::to_string(limit.value);
    case SearchLimitMode::Time: return "go movetime " + std::to_string(limit.value);
    case SearchLimitMode::Unlimited: return "go infinite";
    case SearchLimitMode::EngineDefault: break;
    }
    return "go infinite";
}

std::string build_evaluation_cache_key(const EngineEntry& engine, const std::string& go_cmd,
                                      const std::vector<EvalRequest>& requests) {
    std::ostringstream key;
    key << std::quoted(engine.name) << '\n' << std::quoted(engine.path) << '\n'
        << std::quoted(engine.go) << '\n' << static_cast<int>(engine.evaluation_limit.mode) << ':'
        << engine.evaluation_limit.value << '\n' << std::quoted(go_cmd) << '\n';
    for (const auto& [name, value] : engine.options) {
        key << std::quoted(name) << '=' << std::quoted(value) << '\n';
    }
    for (const auto& request : requests) {
        key << request.ply << ':' << std::quoted(request.fen) << ':'
            << std::quoted(request.position_cmd) << '\n';
    }
    return key.str();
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
    // PGN input: a text area, and the Load button builds the move tree from it.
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
    m_pgn_button.signal_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_load_pgn));

    m_pgn_status.set_xalign(0.0);
    m_pgn_status.set_wrap(true);
    m_pgn_status.set_use_markup(true);

    // -------------------------------------------------------------
    // Evaluation status and plot, below the inputs.
    // -------------------------------------------------------------
    m_eval_status.set_xalign(0.0);
    m_eval_status.set_wrap(true);
    m_plot_legend.set_xalign(0.0);
    m_plot_legend.set_visible(false);
    m_eval_plot.set_vexpand(true);

    // -------------------------------------------------------------
    // Input pane: FEN and PGN. Plot pane: the engine cards, then the evaluation status and curve.
    // -------------------------------------------------------------
    m_flip_icon.set("static/button/swap_vert_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_flip_icon.set_pixel_size(20);
    m_flip_button.set_child(m_flip_icon);
    m_flip_button.set_tooltip_text("Flip the board");
    m_flip_button.signal_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_flip_clicked));
    m_reset_icon.set("static/button/restart_alt_24dp_000000_FILL0_wght400_GRAD0_opsz24.png");
    m_reset_icon.set_pixel_size(20);
    m_reset_button.set_child(m_reset_icon);
    m_reset_button.set_tooltip_text("Reset the board and clear the game");
    m_reset_button.signal_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_reset_clicked));
    m_button_pane.set_halign(Gtk::Align::START);
    m_button_pane.append(m_flip_button);
    m_button_pane.append(m_reset_button);

    m_input_region.set_size_request(300, 100);
    m_input_region.append(m_button_pane);
    m_input_region.append(m_fen_box);
    m_input_region.append(m_fen_status);
    m_input_region.append(m_pgn_label);
    m_input_region.append(m_pgn_scrolled);
    m_input_region.append(m_pgn_button);
    m_input_region.append(m_pgn_status);

    m_moves_title.set_markup("<b>Moves</b>");
    m_moves_title.set_xalign(0.0);
    m_moves_view.set_margin(6);
    m_moves_view.signal_node_selected().connect(sigc::mem_fun(*this, &AnalyzeTab::on_move_selected));
    m_moves_view.signal_make_main_line().connect(sigc::mem_fun(*this, &AnalyzeTab::on_make_main_line));
    m_moves_view.signal_copy_pgn().connect(sigc::mem_fun(*this, &AnalyzeTab::on_copy_pgn));
    m_moves_view.signal_copy_fen().connect(sigc::mem_fun(*this, &AnalyzeTab::on_copy_fen));
    m_moves_view.signal_remove_from().connect(sigc::mem_fun(*this, &AnalyzeTab::on_remove_from));
    m_moves_scrolled.set_child(m_moves_view);
    m_moves_scrolled.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    // Takes all the height below the PGN input. The floor only keeps it visible in a very short
    // window; it no longer caps the list at a fixed number of rows.
    m_moves_scrolled.set_vexpand(true);
    m_moves_scrolled.set_size_request(-1, 60);
    m_input_region.append(m_moves_title);
    m_input_region.append(m_moves_scrolled);

    // One card per engine in the top pane. The pane is as tall as its cards, but never more than
    // 70% of the right side; past that the list scrolls. The plot gets the rest (see sync_right_split).
    m_engine_list.set_margin(6);
    m_engine_scrolled.set_child(m_engine_list);
    m_engine_scrolled.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_engine_scrolled.set_propagate_natural_height(true);
    m_engine_region.append(m_engine_scrolled);

    // -------------------------------------------------------------
    // Per-engine search settings dialog.
    // -------------------------------------------------------------
    m_settings_window.set_title("Engine analysis settings");
    m_settings_window.set_default_size(460, 210);
    m_settings_window.set_resizable(false);
    m_settings_window.set_modal(true);
    m_settings_window.set_hide_on_close(true);
    m_settings_body.set_margin(12);
    m_settings_engine_label.set_xalign(0.0);
    m_live_limit_label.set_xalign(0.0);
    m_live_limit_label.set_hexpand(true);
    m_live_limit_mode.append("Unlimited");
    m_live_limit_mode.append("Depth");
    m_live_limit_mode.append("Nodes");
    m_live_limit_mode.append("Time (ms)");
    m_live_limit_value.set_range(1, 1000000000);
    m_live_limit_value.set_increments(1, 100);
    m_live_limit_value.set_digits(0);
    m_live_limit_value.set_numeric(true);
    m_live_limit_row.append(m_live_limit_label);
    m_live_limit_row.append(m_live_limit_mode);
    m_live_limit_row.append(m_live_limit_value);

    m_multipv_label.set_xalign(0.0);
    m_multipv_label.set_hexpand(true);
    m_multipv_value.set_range(1, 10);
    m_multipv_value.set_increments(1, 1);
    m_multipv_value.set_digits(0);
    m_multipv_value.set_numeric(true);
    m_multipv_value.set_tooltip_text("Number of analysis lines (MultiPV) shown while this engine runs");
    m_multipv_row.append(m_multipv_label);
    m_multipv_row.append(m_multipv_value);

    m_evaluation_limit_label.set_xalign(0.0);
    m_evaluation_limit_label.set_hexpand(true);
    m_evaluation_limit_mode.append("Configured command");
    m_evaluation_limit_mode.append("Depth");
    m_evaluation_limit_mode.append("Nodes");
    m_evaluation_limit_mode.append("Time (ms)");
    m_evaluation_limit_value.set_range(1, 1000000000);
    m_evaluation_limit_value.set_increments(1, 100);
    m_evaluation_limit_value.set_digits(0);
    m_evaluation_limit_value.set_numeric(true);
    m_evaluation_limit_row.append(m_evaluation_limit_label);
    m_evaluation_limit_row.append(m_evaluation_limit_mode);
    m_evaluation_limit_row.append(m_evaluation_limit_value);

    m_settings_error.set_xalign(0.0);
    m_settings_error.set_wrap(true);
    m_settings_buttons.set_halign(Gtk::Align::END);
    m_settings_buttons.append(m_settings_cancel);
    m_settings_buttons.append(m_settings_save);
    m_settings_body.append(m_settings_engine_label);
    m_settings_body.append(m_live_limit_row);
    m_settings_body.append(m_multipv_row);
    m_settings_body.append(m_evaluation_limit_row);
    m_settings_body.append(m_settings_error);
    m_settings_body.append(m_settings_buttons);
    m_settings_window.set_child(m_settings_body);
    m_live_limit_mode.signal_changed().connect(sigc::mem_fun(*this, &AnalyzeTab::on_settings_limit_changed));
    m_evaluation_limit_mode.signal_changed().connect(sigc::mem_fun(*this, &AnalyzeTab::on_settings_limit_changed));
    m_settings_cancel.signal_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_settings_cancelled));
    m_settings_save.signal_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_settings_saved));

    m_plot_region.set_size_request(260, 100);
    m_plot_region.append(m_eval_status);
    m_plot_region.append(m_plot_legend);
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

    // Wheel over the board steps through the same tree as Left/Right. DISCRETE makes a mouse
    // notch or a completed trackpad gesture emit one unit instead of a flood of fractional deltas.
    auto board_scroll = Gtk::EventControllerScroll::create();
    board_scroll->set_flags(Gtk::EventControllerScroll::Flags::VERTICAL |
                            Gtk::EventControllerScroll::Flags::DISCRETE);
    board_scroll->signal_scroll().connect(
        sigc::mem_fun(*this, &AnalyzeTab::on_board_scroll), false);
    m_board_analyze.add_controller(board_scroll);

    m_eval_dispatcher.connect(sigc::mem_fun(*this, &AnalyzeTab::on_evaluation_finished));
    m_eval_plot.signal_ply_clicked().connect(sigc::mem_fun(*this, &AnalyzeTab::on_plot_ply_clicked));
    // Both surfaces ask the tab to move; the tab owns the tree and the list's scroll position.
    m_moves_view.signal_step_requested().connect(sigc::mem_fun(*this, &AnalyzeTab::step_move));
    m_eval_plot.signal_step_requested().connect(sigc::mem_fun(*this, &AnalyzeTab::step_move));

    // The tab's own Left/Right lives on the window, installed on the first map: see
    // install_window_keys().
    signal_map().connect(sigc::mem_fun(*this, &AnalyzeTab::install_window_keys));

    m_eval_status.set_text("Start an engine to evaluate this position.");

    refresh_engine_cards();
    AppConfig::instance().signal_engines_changed().connect(sigc::mem_fun(*this, &AnalyzeTab::refresh_engine_cards));
    AppConfig::instance().signal_engine_colors_changed().connect(sigc::mem_fun(*this, &AnalyzeTab::on_engine_colors_changed));
    m_tree.reset(m_board_analyze.get_fen());
    m_current = m_tree.root();
    update_move_list();
}

AnalyzeTab::~AnalyzeTab() {
    for (auto& run : m_runs) {
        stop_run(*run);
        if (run->card) run->card->detach_popovers();
    }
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
        if (m_settings_run == &run) {
            m_settings_window.hide();
            m_settings_run = nullptr;
        }
        stop_run(run);
        if (run.card) run.card->detach_popovers();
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
            fresh->card->set_board_flipped(m_board_analyze.is_flipped());
            fresh->card->signal_toggle_requested().connect(
                sigc::mem_fun(*this, &AnalyzeTab::on_engine_toggled));
            fresh->card->signal_color_changed().connect(
                sigc::mem_fun(*this, &AnalyzeTab::on_engine_color_changed));
            fresh->card->signal_plot_toggled().connect(
                sigc::mem_fun(*this, &AnalyzeTab::on_engine_plot_toggled));
            fresh->card->signal_settings_requested().connect(
                sigc::mem_fun(*this, &AnalyzeTab::on_engine_settings_requested));
            fresh->card->signal_pv_move_clicked().connect(
                sigc::mem_fun(*this, &AnalyzeTab::on_pv_move_clicked));
            m_engine_list.append(*fresh->card);
            m_runs.push_back(std::move(fresh));
        } else {
            run->entry = engine;
            run->color = engine.color;
            run->card->set_color(engine.color);
        }
    }
    refresh_arrows();
    rebuild_plot(); // drops the curve of an engine that was deleted in Setup
    update_eval_status();
}

void AnalyzeTab::on_engine_toggled(const std::string& name) {
    EngineRun* run = find_run(name);
    if (!run) return;
    if (run->engine) stop_run(*run);
    else start_run(*run);
}

void AnalyzeTab::on_engine_settings_requested(const std::string& name) {
    EngineRun* run = find_run(name);
    if (!run) return;
    m_settings_run = run;
    m_settings_engine_label.set_text("Settings for " + run->name);
    m_live_limit_mode.set_active(live_limit_index(run->entry.live_limit.mode));
    m_live_limit_value.set_value(std::max(1, run->entry.live_limit.value));
    m_multipv_value.set_value(std::clamp(run->entry.multipv, 1, 10));
    m_evaluation_limit_mode.set_active(evaluation_limit_index(run->entry.evaluation_limit.mode));
    m_evaluation_limit_value.set_value(std::max(1, run->entry.evaluation_limit.value));
    m_settings_error.set_text("");
    on_settings_limit_changed();
    if (auto* parent = dynamic_cast<Gtk::Window*>(get_root())) {
        m_settings_window.set_transient_for(*parent);
    }
    m_settings_window.present();
}

void AnalyzeTab::on_settings_limit_changed() {
    m_live_limit_value.set_sensitive(m_live_limit_mode.get_active_row_number() != 0);
    m_evaluation_limit_value.set_sensitive(m_evaluation_limit_mode.get_active_row_number() != 0);
}

void AnalyzeTab::on_settings_cancelled() {
    m_settings_run = nullptr;
    m_settings_window.hide();
}

void AnalyzeTab::on_settings_saved() {
    if (!m_settings_run) {
        m_settings_window.hide();
        return;
    }
    m_live_limit_value.update();
    m_multipv_value.update();
    m_evaluation_limit_value.update();

    const SearchLimit live{live_limit_mode(m_live_limit_mode.get_active_row_number()),
                           m_live_limit_value.get_value_as_int()};
    const SearchLimit evaluation{evaluation_limit_mode(m_evaluation_limit_mode.get_active_row_number()),
                                 m_evaluation_limit_value.get_value_as_int()};
    const int multipv = m_multipv_value.get_value_as_int();
    if (!AppConfig::instance().set_engine_analysis_limits(m_settings_run->name, live, evaluation, multipv)) {
        const std::string detail = AppConfig::instance().error();
        m_settings_error.set_text(detail.empty() ? "Could not save these settings." : detail);
        return;
    }
    EngineRun* run = m_settings_run;
    const bool was_running = run->engine != nullptr;
    const bool was_walking = run->walk_total > 0;
    run->entry.live_limit = live;
    run->entry.evaluation_limit = evaluation;
    run->entry.multipv = multipv;
    m_settings_run = nullptr;
    m_settings_window.hide();

    if (was_running) {
        stop_run(*run);
        if (was_walking) {
            run->eval_by_ply.clear();
            rebuild_plot();
            start_walk(*run);
        } else {
            start_run(*run);
        }
    }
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
        if (!run->engine) continue;
        if (!run->pv_lines.empty()) {
            for (const auto& [mpv, line] : run->pv_lines) {
                if (!line.moves.empty()) {
                    arrows.push_back({line.moves.front().uci, run->color, mpv});
                }
            }
        } else if (!run->best_move.empty()) {
            arrows.push_back({run->best_move, run->color, 1});
        }
    }
    m_board_analyze.set_arrows(arrows);
}

// The chart draws one curve per engine whose Evaluation button is on, in that engine's arrow
// colour, and names them once there is more than one to tell apart.
void AnalyzeTab::rebuild_plot() {
    std::vector<EvalPlotWidget::Curve> curves;
    std::string legend;

    for (const auto& run : m_runs) {
        if (!run->plotted) continue;

        EvalPlotWidget::Curve curve;
        curve.color = rgba_from_hex(run->color, Gdk::RGBA("#1A73E8"));
        for (const auto& [ply, score] : run->eval_by_ply) {
            curve.points.emplace_back(ply, score.white_centipawns);
        }

        if (!legend.empty()) legend += " · ";
        legend += "<span foreground=\"" + hex_from_rgba(curve.color) + "\">●</span> " +
                  Glib::Markup::escape_text(run->name).raw();
        curves.push_back(std::move(curve));
    }

    const bool several = curves.size() > 1;
    m_plot_legend.set_visible(several);
    if (several && legend != m_plot_legend_text) {
        m_plot_legend_text = legend;
        m_plot_legend.set_markup(legend);
    }
    m_eval_plot.show(std::move(curves));
}

// A new tree restarts the ply axis, so every engine's curve starts over with it. A walk in flight
// belongs to the tree that was just replaced, so it goes with the engine that was running it.
void AnalyzeTab::reset_plot_history() {
    for (auto& run : m_runs) {
        if (run->walk_total > 0) stop_run(*run);
        run->eval_by_ply.clear();
        run->evaluation_cache_complete = false;
        run->evaluation_cache_key.clear();
    }
    clear_eval_annotations_recursive(m_tree.root());
    rebuild_plot();
}

// Evaluation controls curve visibility. A matching completed walk is reused; otherwise start_walk
// evaluates the current main line. Untoggling an in-progress walk cancels it and stops its engine.
void AnalyzeTab::on_engine_plot_toggled(const std::string& name, bool plotted) {
    EngineRun* run = find_run(name);
    if (!run) return;
    run->plotted = plotted;
    if (plotted) start_walk(*run);
    else if (run->walk_total > 0) stop_run(*run);
    rebuild_plot();
    recompute_move_annotations();
}

EvalRequest AnalyzeTab::live_request(const EngineRun& run) const {
    EvalRequest request;
    request.fen = m_board_analyze.get_fen();
    request.ply = m_ply;
    request.position_cmd = build_position_command(m_tree.root_fen(), m_tree.path_uci(m_current));
    request.go_cmd = go_command(run.entry.live_limit);
    request.multipv = std::max(1, run.entry.multipv);
    return request;
}

// The game as played: the loaded position first, then one position per main-line move. Each search
// uses the selected Evaluation limit, or Setup's configured command when that mode is selected.
void AnalyzeTab::start_walk(EngineRun& run) {
    std::vector<EvalRequest> requests;
    const std::string root_fen = m_tree.root_fen();
    const SearchLimit& limit = run.entry.evaluation_limit;
    const std::string go_cmd = limit.mode == SearchLimitMode::EngineDefault
        ? run.entry.search_command(kWalkDepth)
        : go_command(limit);
    for (MoveNode* node = m_tree.root(); node;
         node = node->children.empty() ? nullptr : node->children.front().get()) {
        EvalRequest request;
        request.fen = node->fen;
        request.ply = node->ply;
        request.position_cmd = build_position_command(root_fen, m_tree.path_uci(node));
        request.go_cmd = go_cmd;
        request.multipv = 2;
        request.walk = true;
        requests.push_back(std::move(request));
    }
    const std::string cache_key = build_evaluation_cache_key(run.entry, go_cmd, requests);
    const int total = static_cast<int>(requests.size());

    if (run.evaluation_cache_complete && run.evaluation_cache_key == cache_key) {
        run.card->set_status("Analysed " + std::to_string(total) + " positions");
        rebuild_plot();
        return;
    }

    if (run.evaluation_cache_key != cache_key) {
        run.eval_by_ply.clear();
        rebuild_plot();
    }
    run.evaluation_cache_key = cache_key;
    run.evaluation_cache_complete = false;

    if (!run.engine) start_run(run, false);
    if (!run.engine) return; // no binary: the card already says so

    {
        std::lock_guard<std::mutex> lock(run.mutex);
        run.queue.clear();
        const int walk_id = ++run.walk_id;
        for (auto& request : requests) {
            request.walk_id = walk_id;
            run.queue.push_back(std::move(request));
        }
        run.walk_total = total;
        run.walk_done = 0;
        // The walk takes the engine over: a live arrow and PV lines from an earlier search no longer apply.
        run.best_move.clear();
        run.pv_lines.clear();
        // Whatever the engine was searching is dead work now.
        if (run.searching) {
            run.cut_short = true;
            chess_engine_send(run.engine, "stop");
        }
    }
    run.cv.notify_all();
    run.card->clear_pv_lines();
    run.card->set_status("Analysing 0/" + std::to_string(total) + " positions");
    refresh_arrows();
    rebuild_plot();
    update_eval_status();
}

// ---------------------------------------------------------------------------
// Engine processes. Each card starts and stops only its own engine.
// ---------------------------------------------------------------------------
void AnalyzeTab::start_run(EngineRun& run, bool queue_live) {
    if (run.engine) return;

    run.engine = chess_engine_launch(run.entry.path.c_str());
    if (!run.engine) {
        m_eval_status.set_text("No engine found at " + run.entry.path);
        run.card->set_status("Engine not found");
        return;
    }
    run.has_score = false;
    run.depth = 0;
    run.best_move.clear();
    run.pv_lines.clear();
    run.card->clear_pv_lines();
    {
        std::lock_guard<std::mutex> lock(run.mutex);
        run.stop = false;
        run.cut_short = false;
        run.results.clear();
        run.queue.clear();
        run.walk_total = 0;
        run.walk_done = 0;
        if (queue_live) run.queue.push_back(live_request(run));
    }
    run.thread = std::thread(&AnalyzeTab::eval_worker, this, std::ref(run));
    run.card->set_running(true);
    run.card->set_status("Starting…");
    run.cv.notify_all();
    update_eval_status();
}

// Stops the search, joins the worker, and quits this engine. Its arrow goes with it; the plot
// keeps its history so the curve survives a pause.
void AnalyzeTab::stop_run(EngineRun& run) {
    if (!run.engine) return;
    {
        std::lock_guard<std::mutex> lock(run.mutex);
        run.stop = true;
        run.cut_short = true;
        run.queue.clear();
        run.walk_total = 0;
        run.walk_done = 0;
    }
    run.cv.notify_all();
    // Terminate before joining: if the engine ignores `stop` (or is still starting up),
    // `chess_engine_terminate` sends stop+quit and kills it after the grace period, closing its
    // stdout pipe so the worker's blocking read always returns instead of deadlocking join().
    chess_engine_terminate(run.engine);
    if (run.thread.joinable()) {
        run.thread.join();
    }
    chess_engine_destroy(run.engine);
    run.engine = nullptr;
    {
        std::lock_guard<std::mutex> lock(run.mutex);
        run.results.clear();
        run.searching = false;
    }
    run.has_score = false;
    run.depth = 0;
    run.best_move.clear();
    run.pv_lines.clear();
    run.card->clear_pv_lines();

    run.card->set_running(false);
    run.card->set_status("Engine off");
    refresh_arrows();
    update_eval_status();
}

void AnalyzeTab::on_flip_clicked() {
    m_board_analyze.flip_board();
    const bool flipped = m_board_analyze.is_flipped();
    for (auto& run : m_runs) {
        if (run->card) run->card->set_board_flipped(flipped);
    }
}

// Every engine is stopped and its process quit, so the reset does not leave a search running on a
// game that is gone; the curves go with them. Nothing is re-analysed here: the user starts a card's
// engine again when they want one, exactly as on a fresh tab. The flip is a view setting and stays.
void AnalyzeTab::on_reset_clicked() {
    for (auto& run : m_runs) {
        stop_run(*run);
        run->plotted = false;
        run->card->set_plot_active(false);
        run->card->set_status("Engine off");
    }
    reset_plot_history();

    m_pgn_view.get_buffer()->set_text({});
    m_fen_entry.set_text({});
    m_fen_status.set_text({});
    m_pgn_status.set_text({});

    m_board_analyze.set_fen(kStartFen);
    m_board_analyze.set_last_move({});
    m_board_analyze.set_material_baseline(kStartFen);
    m_ply = 0;
    m_tree.reset(m_board_analyze.get_fen());
    m_current = m_tree.root();
    update_move_list();
    update_eval_status();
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
        // The captured rows count from here, not from a standard game: a pasted mid-game position
        // starts with empty rows and fills them as the line below it is played or stepped through.
        m_board_analyze.set_last_move({});
        m_board_analyze.set_material_baseline(fen);
        show_fen_status("Position loaded.", true);
        m_ply = 0;
        reset_plot_history();
        m_tree.reset(fen);
        m_current = m_tree.root();
        update_move_list();
        request_evaluation_all();
    } else {
        show_fen_status("Not a legal FEN — the board is unchanged.", false);
    }
}

static void show_status(Gtk::Label& label, const std::string& message, bool ok) {
    const char* colour = ok ? "#1a7f37" : "#c01c28";
    label.set_markup("<span foreground=\"" + std::string(colour) + "\">" +
                     Glib::Markup::escape_text(message).raw() + "</span>");
}

void AnalyzeTab::show_fen_status(const std::string& message, bool ok) {
    show_status(m_fen_status, message, ok);
}

void AnalyzeTab::on_load_pgn() {
    MoveTree loaded;
    std::string error;
    if (!parse_pgn(m_pgn_view.get_buffer()->get_text().raw(), loaded, error)) {
        show_status(m_pgn_status, error, false);
        return;
    }

    m_tree = std::move(loaded);
    m_current = MoveTree::main_line_end(m_tree.root());
    m_ply = m_current->ply;
    m_board_analyze.set_fen(m_current->fen);
    // A loaded game starts at its last move rather than the root position, so that move stays lit.
    m_board_analyze.set_last_move(m_current->parent ? m_current->uci : std::string{});
    // A game with a [FEN] header starts somewhere other than the standard position, so the baseline
    // is the tree's root, not the start position the last game used.
    m_board_analyze.set_material_baseline(m_tree.root_fen());
    reset_plot_history();
    show_status(m_pgn_status, "Loaded " + std::to_string(m_ply) + " plies.", true);
    update_move_list();
    request_evaluation_all();
}

void AnalyzeTab::on_board_move_played(const std::string& uci_move) {
    char san[64];
    const bool rendered = san_from_fen_and_uci(m_current->fen.c_str(), uci_move.c_str(), san, sizeof san) == 0;
    m_current = m_tree.add(m_current, uci_move, rendered ? std::string(san) : uci_move, m_board_analyze.get_fen());
    m_ply = m_current->ply;
    update_move_list();
    request_evaluation_all();
}

// The curve's plies are the main line (walk order), so the ply names one main-line node.
void AnalyzeTab::on_plot_ply_clicked(int ply) {
    MoveNode* node = m_tree.root();
    for (int i = 0; i < ply && node && !node->children.empty(); ++i) {
        node = node->children.front().get();
    }
    if (node) on_move_selected(node);
}

void AnalyzeTab::update_move_list() {
    m_moves_view.show(m_tree.root(), m_current);
    // Every selection change goes through here, so the chart's solid line, clocks, and board badge follow it.
    m_eval_plot.set_current_ply(m_current ? m_current->ply : -1);
    update_board_clocks();
    update_board_annotation();
}

void AnalyzeTab::update_board_annotation() {
    if (m_current && m_current->parent && m_current->uci.size() >= 4) {
        const MoveAnnotation ann = m_current->effective_annotation();
        if (ann != MoveAnnotation::None) {
            m_board_analyze.set_move_annotation(m_current->uci.substr(2, 2), ann);
            return;
        }
    }
    m_board_analyze.clear_move_annotation();
}

void AnalyzeTab::recompute_move_annotations() {
    clear_eval_annotations_recursive(m_tree.root());

    const EngineRun* source = nullptr;
    for (const auto& run : m_runs) {
        if (run->plotted && !run->eval_by_ply.empty()) {
            source = run.get();
            break;
        }
    }
    if (source && m_tree.root()) {
        MoveNode* node = m_tree.root()->children.empty() ? nullptr : m_tree.root()->children.front().get();
        while (node) {
            const auto before_it = source->eval_by_ply.find(node->ply - 1);
            const auto after_it = source->eval_by_ply.find(node->ply);
            if (before_it != source->eval_by_ply.end() && after_it != source->eval_by_ply.end()) {
                const auto prev_it = source->eval_by_ply.find(node->ply - 2);
                const PlyScore* prev_before =
                    (prev_it != source->eval_by_ply.end()) ? &prev_it->second : nullptr;
                node->eval_annotation = classify_move(*node, before_it->second, after_it->second,
                                                      prev_before);
            }
            node = node->children.empty() ? nullptr : node->children.front().get();
        }
    }

    update_move_list();
}

bool AnalyzeTab::is_main_line_position(int ply, const std::string& fen) const {
    const MoveNode* node = m_tree.root();
    for (int i = 0; i < ply && node && !node->children.empty(); ++i) {
        node = node->children.front().get();
    }
    return node && node->ply == ply && node->fen == fen;
}

void AnalyzeTab::update_board_clocks() {
    if (!m_tree.has_clocks() || !m_current) {
        m_board_analyze.clear_clock_display();
        return;
    }

    int white_ms = -1;
    int black_ms = -1;
    for (const MoveNode* node = m_current; node && node->parent; node = node->parent) {
        if (node->white && white_ms < 0 && node->clock_ms >= 0) white_ms = node->clock_ms;
        if (!node->white && black_ms < 0 && node->clock_ms >= 0) black_ms = node->clock_ms;
        if (white_ms >= 0 && black_ms >= 0) break;
    }
    if (white_ms < 0) white_ms = m_tree.initial_clock_ms();
    if (black_ms < 0) black_ms = m_tree.initial_clock_ms();

    std::string white_spent;
    std::string black_spent;
    if (m_current->parent && m_current->spent_ms >= 0) {
        const std::string spent = format_spent_time(m_current->spent_ms);
        if (m_current->white) white_spent = spent;
        else black_spent = spent;
    }

    std::istringstream fen_in(m_current->fen);
    std::string board, side;
    fen_in >> board >> side;
    const bool white_to_move = side != "b";

    m_board_analyze.set_clock_display(format_pgn_clock(white_ms), white_spent,
                                      format_pgn_clock(black_ms), black_spent,
                                      white_to_move);
}

void AnalyzeTab::on_move_selected(MoveNode* node) {
    // One ply from the selected move is a move the user is walking through, and it clicks. A jump
    // of several plies — the plot, or a list click further along — is not a move, so it is silent.
    const int previous_ply = m_current ? m_current->ply : 0;
    if (std::abs(node->ply - previous_ply) == 1) {
        // node->fen is the position after the move, so its check state is what this move did.
        const int check_state = check_state_from_fen(node->fen.c_str()); // 0 none, 1 check, 2 mate
        SoundPlayer::instance().play_move(node->san.find('x') != std::string::npos,
                                         check_state == 1, check_state == 2);
    }
    m_current = node;
    m_ply = node->ply;
    // Moving through the line keeps the bar where it was; the next score glides it to the new value.
    // The board glides too: it pairs the pieces of the two positions, so stepping through the list
    // (or jumping to a plotted ply) slides the piece that moved instead of snapping the position.
    m_board_analyze.set_fen(node->fen, true, true);
    // set_fen() clears the move history, so name the move that reached this position for the
    // widget's last-move green; the root has no move and keeps the board unmarked.
    m_board_analyze.set_last_move(node->parent ? node->uci : std::string{});
    update_move_list();
    request_evaluation_all();
}

void AnalyzeTab::on_pv_move_clicked(const PvLine& line, size_t move_index) {
    if (!m_current) return;
    if (line.base_fen != m_current->fen || line.base_ply != m_ply) return;
    if (move_index >= line.moves.size()) return;

    MoveNode* node = m_current;
    for (size_t i = 0; i <= move_index; ++i) {
        const PvMove& mv = line.moves[i];
        node = m_tree.add(node, mv.uci, mv.san, mv.fen_after);
    }
    if (node != m_current) {
        on_move_selected(node);
        Glib::signal_idle().connect_once(sigc::mem_fun(m_moves_view, &MoveListView::scroll_to_current));
    }
}

// The move list's right-click menu reports a move; the clipboard, the tree, the engines and the
// status line are all this tab's.
void AnalyzeTab::on_make_main_line(MoveNode* node) {
    if (!node || MoveTree::is_main_line(node)) {
        show_status(m_pgn_status, "This move is already on the main line.", true);
        return;
    }

    // Every fork above the move puts its branch first, so the move and its continuation read as the
    // game and the line that was main becomes an indented variation. Nodes keep their addresses, so
    // the selection and the board stay exactly where they were.
    MoveTree::make_main_line(node);

    // The curves scored the old main line, ply by ply; the axis now names different positions, so
    // they go exactly as they do for a removal. A running live search is on the same position and
    // carries on.
    reset_plot_history();

    // The paste box described the game before the promotion; rewrite it from the tree so it holds
    // the new main line, with the old one as a variation. Load would rebuild this same tree.
    m_pgn_view.get_buffer()->set_text(pgn_from_tree(m_tree));
    show_status(m_pgn_status,
                "Main line now runs through " + std::to_string(node->move_number) +
                    (node->white ? ". " : "... ") + node->san + " — PGN updated.",
                true);

    update_move_list();
    show_plotted_score();
    Glib::signal_idle().connect_once(sigc::mem_fun(m_moves_view, &MoveListView::scroll_to_current));
}

void AnalyzeTab::on_copy_pgn(MoveNode* node) {
    copy_to_clipboard(movetext_until(node));
    show_status(m_pgn_status, "PGN copied — " + std::to_string(node->ply) + " plies.", true);
}

void AnalyzeTab::on_copy_fen(MoveNode* node) {
    copy_to_clipboard(node->fen);
    show_status(m_pgn_status, "FEN copied.", true);
}

void AnalyzeTab::on_remove_from(MoveNode* node) {
    // The menu never opens on the loaded position — that is the tree's root, the one node without a
    // parent — so there is always a position to fall back to.
    MoveNode* parent = node->parent;
    if (!parent) return;

    const int removed = subtree_size(node);
    // Point at the parent before the erase: the selection may be inside the subtree being freed.
    m_current = parent;
    auto& children = parent->children;
    children.erase(std::remove_if(children.begin(), children.end(),
                                  [node](const std::unique_ptr<MoveNode>& child) {
                                      return child.get() == node;
                                  }),
                   children.end());

    // The curves start over with the game, as for a load; a running walk walked a game that is gone.
    reset_plot_history();
    show_status(m_pgn_status, "Removed " + std::to_string(removed) + " plies.", true);
    on_move_selected(parent);
}

// Wheel up/down over the analysis board is the same navigation as Left/Right. The controller is
// discrete, so dy is a whole number of notches; one event still moves only one ply, like one key press.
bool AnalyzeTab::on_board_scroll(double /*dx*/, double dy) {
    if (!get_mapped() || dy == 0.0) return false;
    step_move(dy < 0.0 ? -1 : 1);
    return true;
}

// The tree decides the neighbour: the parent (including the loaded/start position at the root)
// or the first child, the main line. Called from the move list's keys, the plot's, and the tab's.
void AnalyzeTab::step_move(int delta) {
    MoveNode* next = nullptr;
    if (delta < 0) {
        next = m_current ? m_current->parent : nullptr;
    } else if (m_current && !m_current->children.empty()) {
        next = m_current->children.front().get();
    }
    if (!next) return;

    on_move_selected(next);
    // The list rebuilds its buffer inside on_move_selected; reveal the new move once that is done.
    Glib::signal_idle().connect_once(sigc::mem_fun(m_moves_view, &MoveListView::scroll_to_current));
}

// The two boxes in this tab where Left/Right belong to the caret: the FEN entry and the pasted-PGN
// text view. Walked by hand rather than with is_ancestor(), which excludes the widget itself — the
// PGN view takes the focus directly, while a Gtk::Entry hands it to an inner GtkText child.
bool AnalyzeTab::focus_is_text_input() {
    Gtk::Root* root = get_root();
    for (Gtk::Widget* w = root ? root->get_focus() : nullptr; w; w = w->get_parent()) {
        if (w == &m_fen_entry || w == &m_pgn_view) return true;
    }
    return false;
}

// One controller for the whole window, in the capture phase: it sees a key before the focused widget
// does, so the arrows work whatever is focused — a button, an engine card, the move list, the plot.
// It is installed once the tab is first shown, because that is the first moment the widget has a
// window to attach to.
void AnalyzeTab::install_window_keys() {
    if (m_window_keys_installed) return;
    auto* window = dynamic_cast<Gtk::Window*>(get_root());
    if (!window) return;
    m_window_keys_installed = true;

    auto keys = Gtk::EventControllerKey::create();
    keys->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    keys->signal_key_pressed().connect(
        sigc::mem_fun(*this, &AnalyzeTab::on_tab_key_pressed), false);
    window->add_controller(keys);
}

// Left/Right are the tab's, not the focus widget's: the position under the pointer used to decide
// whether stepping worked at all, so a button or the board swallowed the keys. The two text boxes opt
// out so their caret still moves.
bool AnalyzeTab::on_tab_key_pressed(guint keyval, guint, Gdk::ModifierType state) {
    // The controller lives on the window for the app's lifetime; `mapped` is what says this tab, not
    // Play or Setup, is the visible page.
    if (!get_mapped()) return false;
    if (keyval != GDK_KEY_Left && keyval != GDK_KEY_Right) return false;
    // Ctrl/Shift/Alt + arrow is a different gesture (word-wise caret movement, selections). Only the
    // bare keys are stepping, and a modified key is not consumed.
    if ((state & (Gdk::ModifierType::CONTROL_MASK | Gdk::ModifierType::ALT_MASK |
                  Gdk::ModifierType::SHIFT_MASK)) != Gdk::ModifierType::NO_MODIFIER_MASK) {
        return false;
    }
    if (focus_is_text_input()) return false;
    step_move(keyval == GDK_KEY_Left ? -1 : 1);
    return true;
}

// Replaces the position being analysed for every running engine. A search already running is
// stopped, and the worker starts the new position once that search reports its bestmove.
void AnalyzeTab::request_evaluation_all() {
    std::vector<EngineRun*> running;
    for (auto& run : m_runs) {
        if (run->engine) running.push_back(run.get());
    }

    for (EngineRun* run : running) {
        bool cleared_live = false;
        {
            std::lock_guard<std::mutex> lock(run->mutex);
            // A walk owns its engine until it ends; it is short, and the new position waits for it.
            if (run->walk_total > 0) continue;
            run->best_move.clear();
            run->pv_lines.clear();
            cleared_live = true;
            run->queue.clear();
            run->queue.push_back(live_request(*run));
            if (run->searching) {
                run->cut_short = true;
                chess_engine_send(run->engine, "stop");
            }
        }
        if (cleared_live) run->card->reset_pv_for_new_position();
        run->cv.notify_all();
    }
    // Old arrows point to moves from the previous position; hide them until the engines answer.
    m_board_analyze.clear_arrow();
    show_plotted_score();
    update_eval_status();
}

void AnalyzeTab::show_plotted_score() {
    // Only a main-line position has a curve point: the walk scores the main line alone.
    const MoveNode* main_node = m_tree.root();
    for (int i = 0; i < m_ply && main_node && !main_node->children.empty(); ++i) {
        main_node = main_node->children.front().get();
    }
    const bool on_main_line = main_node && main_node->ply == m_ply && main_node->fen == m_board_analyze.get_fen();

    const PlyScore* score = nullptr;
    if (on_main_line) {
        // A plotted engine's curve first, then any engine that has scored this ply.
        for (bool plotted_only : {true, false}) {
            for (const auto& run : m_runs) {
                if (score || (plotted_only && !run->plotted)) continue;
                auto found = run->eval_by_ply.find(m_ply);
                if (found != run->eval_by_ply.end()) score = &found->second;
            }
            if (score) break;
        }
    }

    if (score) {
        m_board_analyze.set_evaluation(score->white_centipawns, score->mate, score->mate_moves);
        return;
    }
    // A running engine reports its own score shortly; without one the old score would be stale.
    bool any_running = std::any_of(m_runs.begin(), m_runs.end(), [](const auto& run) { return run->engine != nullptr; });
    if (!any_running) m_board_analyze.clear_evaluation();
}

// Analysis runs until the position changes, like an analysis board on a web site: the engine
// searches deeper and deeper, and every info line refines the score shown.
void AnalyzeTab::eval_worker(EngineRun& run) {
    chess_engine_send(run.engine, "uci");
    char* uci_reply = chess_engine_read_all_until(run.engine, "uciok");
    if (!uci_reply) return;
    const EngineProbe probe = parse_uci_reply(uci_reply);
    chess_engine_free_string(uci_reply);
    auto declared = [&probe](const std::string& option) {
        return std::find(probe.options.begin(), probe.options.end(), option) != probe.options.end();
    };
    std::string multipv_option;
    for (const auto& opt : probe.options) {
        if (iequals(opt, "MultiPV")) {
            multipv_option = opt;
            break;
        }
    }
    for (const auto& [name, value] : run.entry.options) {
        if (!multipv_option.empty() && iequals(name, "MultiPV")) continue;
        if (declared(name)) {
            chess_engine_send(run.engine, ("setoption name " + name + " value " + value).c_str());
        }
    }

    chess_engine_send(run.engine, "isready");
    char* ready = chess_engine_read_until(run.engine, "readyok");
    if (!ready) return;
    chess_engine_free_string(ready);

    int applied_multipv = -1;
    for (;;) {
        EvalRequest request;
        {
            std::unique_lock<std::mutex> lock(run.mutex);
            run.cv.wait(lock, [&run] { return run.stop || !run.queue.empty(); });
            if (run.stop) return;
            request = std::move(run.queue.front());
            run.queue.pop_front();
        }

        // Do not send `go` on checkmate or stalemate (0 legal moves): some UCI engines such as
        // Stormphrax print "info string no legal moves" without a `bestmove`, which would leave
        // stream_search() waiting forever and stall a whole-game walk at N-1/N positions.
        bool is_checkmate = false;
        if (is_terminal_position(request.fen, is_checkmate)) {
            EvalResult terminal;
            terminal.fen = request.fen;
            terminal.ply = request.ply;
            terminal.walk = request.walk;
            terminal.walk_id = request.walk_id;
            terminal.ok = true;
            terminal.depth = 0;
            terminal.multipv = 1;
            if (is_checkmate) {
                std::istringstream fen_in(request.fen);
                std::string board, side;
                fen_in >> board >> side;
                terminal.mate = true;
                terminal.mate_moves = 0;
                terminal.white_centipawns = side == "b" ? kMateCp : -kMateCp;
            } else {
                terminal.mate = false;
                terminal.mate_moves = 0;
                terminal.white_centipawns = 0;
            }
            {
                std::lock_guard<std::mutex> lock(run.mutex);
                if (run.stop) return;
                run.results.push_back(std::move(terminal));
            }
            m_eval_dispatcher.emit();
            continue;
        }

        if (!multipv_option.empty() && applied_multipv != request.multipv) {
            chess_engine_send(run.engine,
                              ("setoption name " + multipv_option + " value " +
                               std::to_string(request.multipv)).c_str());
            chess_engine_send(run.engine, "isready");
            char* mpv_ready = chess_engine_read_until(run.engine, "readyok");
            if (!mpv_ready) return;
            chess_engine_free_string(mpv_ready);
            applied_multipv = request.multipv;
        }

        {
            std::lock_guard<std::mutex> lock(run.mutex);
            if (run.stop) return;
            if (!request.walk && !run.queue.empty()) continue;
            run.searching = true;
            run.cut_short = false;
            chess_engine_send(run.engine, request.position_cmd.c_str());
            chess_engine_send(run.engine, request.go_cmd.c_str());
        }

        stream_search(run, request);

        std::lock_guard<std::mutex> lock(run.mutex);
        run.searching = false;
    }
}

// Reads the search's output until its bestmove. The live view posts every scored line, so the bar
// and the curve follow the search as it deepens. A walk has asked a bounded question instead, and its
// last scored line is the answer: one result per position is what the curve wants and what the walk's
// progress counts, so a line per depth must not look like a finished ply.
void AnalyzeTab::stream_search(EngineRun& run, const EvalRequest& request) {
    bool posted = false;  // live: a scored line has already reached the GUI
    bool has_pv1 = false; // walk: the last MultiPV #1 line is waiting for the bestmove
    bool has_pv2 = false; // walk: the last MultiPV #2 line (to detect only-move replies)
    std::set<int> posted_exact_multipvs;
    EvalResult last_pv1;
    EvalResult last_pv2;

    for (;;) {
        char* raw = chess_engine_read_line(run.engine);
        if (!raw) return;
        const std::string line = raw;
        chess_engine_free_string(raw);

        if (line.rfind("bestmove", 0) == 0) {
            // A search cut short for a newer request reports nothing: that request is already queued.
            // A terminal position (checkmate) has no scored line, and a walk still has to hear about
            // it to move on to the next ply.
            std::lock_guard<std::mutex> lock(run.mutex);
            if (run.cut_short) return;
            if (!request.walk && posted) return;

            if (has_pv1) {
                if (has_pv2 && !last_pv2.best_move.empty() &&
                    last_pv2.best_move != last_pv1.best_move &&
                    last_pv2.depth >= last_pv1.depth - 1) {
                    last_pv1.has_second = true;
                    last_pv1.second_white_centipawns = last_pv2.white_centipawns;
                    last_pv1.second_mate = last_pv2.mate;
                    last_pv1.second_mate_moves = last_pv2.mate_moves;
                }
                run.results.push_back(last_pv1);
            } else {
                EvalResult empty{request.fen, request.ply, false, 0, 0};
                empty.walk = request.walk;
                empty.walk_id = request.walk_id;
                run.results.push_back(empty);
            }
            m_eval_dispatcher.emit();
            return;
        }

        EvalResult result;
        result.fen = request.fen;
        result.ply = request.ply;
        result.walk = request.walk;
        result.walk_id = request.walk_id;
        if (!parse_info_line(line, request.fen, result)) continue;

        if (request.walk) {
            if (result.multipv == 1) {
                if (result.is_bound && has_pv1) continue;
                last_pv1 = result;
                has_pv1 = true;
            } else if (result.multipv == 2) {
                if (result.is_bound && has_pv2) continue;
                last_pv2 = result;
                has_pv2 = true;
            }
            continue;
        }

        if (result.multipv > request.multipv) continue;
        if (result.is_bound && posted_exact_multipvs.count(result.multipv) > 0) continue;

        resolve_pv_moves(request.fen, result.pv_uci, result.pv_moves, result.pv_truncated);

        posted = true;
        if (!result.is_bound) posted_exact_multipvs.insert(result.multipv);
        {
            std::lock_guard<std::mutex> lock(run.mutex);
            run.results.push_back(result);
        }
        m_eval_dispatcher.emit();
    }
}

void AnalyzeTab::on_evaluation_finished() {
    EvalResult primary;
    bool have_primary = false;
    bool plot_changed = false;
    std::vector<EngineRun*> walks_done;

    for (auto& entry : m_runs) {
        EngineRun& run = *entry;
        // Every result the worker posted since the last drain, oldest first: a walk counts each one.
        std::deque<EvalResult> results;
        {
            std::lock_guard<std::mutex> lock(run.mutex);
            results.swap(run.results);
        }

        // The engine was stopped while results were queued.
        if (!run.engine) continue;

        bool pv_changed = false;

        for (const EvalResult& result : results) {
            const bool on_board = result.fen == m_board_analyze.get_fen() && result.ply == m_ply;
            // A walk's result belongs to a position the board may have left, so it never goes stale: it
            // is for the curve. Only a live result the board has moved off is dropped.
            if (!result.walk && !on_board) continue;

            if (result.walk && run.walk_total > 0 && result.walk_id == run.walk_id) {
                ++run.walk_done;
                run.card->set_status("Analysing " + std::to_string(run.walk_done) + "/" +
                                     std::to_string(run.walk_total) + " positions");
                if (run.walk_done >= run.walk_total) walks_done.push_back(&run);
            }

            if (!result.ok) {
                if (!result.walk) run.card->set_status("Running · no score yet");
                continue;
            }

            if (result.multipv == 1 &&
                (result.walk || is_main_line_position(result.ply, result.fen))) {
                // The curve: the last score per ply on the main line, kept whether or not this engine is plotted.
                PlyScore score{result.white_centipawns, result.mate, result.mate_moves, result.best_move};
                if (result.has_second) {
                    score.has_second = true;
                    score.second_white_centipawns = result.second_white_centipawns;
                    score.second_mate = result.second_mate;
                    score.second_mate_moves = result.second_mate_moves;
                } else if (!result.walk) {
                    if (auto existing = run.eval_by_ply.find(result.ply);
                        existing != run.eval_by_ply.end() && existing->second.has_second) {
                        score.has_second = true;
                        score.second_white_centipawns = existing->second.second_white_centipawns;
                        score.second_mate = existing->second.second_mate;
                        score.second_mate_moves = existing->second.second_mate_moves;
                    }
                }
                run.eval_by_ply[result.ply] = std::move(score);
                if (run.plotted) plot_changed = true;
            } else if (!result.walk && result.multipv == 2 &&
                       is_main_line_position(result.ply, result.fen)) {
                if (auto existing = run.eval_by_ply.find(result.ply);
                    existing != run.eval_by_ply.end() && !result.best_move.empty() &&
                    result.best_move != existing->second.best_move) {
                    existing->second.has_second = true;
                    existing->second.second_white_centipawns = result.white_centipawns;
                    existing->second.second_mate = result.mate;
                    existing->second.second_mate_moves = result.mate_moves;
                    if (run.plotted) plot_changed = true;
                }
            }

            // The bar, the arrows, the PV lines and the status line follow the position on the board only.
            if (!on_board) continue;

            if (!result.walk && !result.pv_moves.empty() &&
                result.multipv >= 1 && result.multipv <= std::max(1, run.entry.multipv)) {
                PvLine pv_line;
                pv_line.multipv = result.multipv;
                pv_line.depth = result.depth;
                pv_line.white_centipawns = result.white_centipawns;
                pv_line.mate = result.mate;
                pv_line.mate_moves = result.mate_moves;
                pv_line.base_fen = result.fen;
                pv_line.base_ply = result.ply;
                pv_line.moves = result.pv_moves;
                pv_line.truncated = result.pv_truncated;
                run.pv_lines[result.multipv] = std::move(pv_line);
                pv_changed = true;
            }

            if (result.multipv != 1) continue;

            // A walk scores the board's position only for the curve; it never draws an arrow.
            if (!result.walk && !result.best_move.empty()) run.best_move = result.best_move;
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

        if (pv_changed) {
            std::vector<PvLine> ordered;
            ordered.reserve(run.pv_lines.size());
            for (const auto& [mpv, line] : run.pv_lines) {
                if (!line.moves.empty()) ordered.push_back(line);
            }
            run.card->set_pv_lines(ordered);
        }
    }

    // One coloured arrow per engine that has suggested a move.
    refresh_arrows();
    if (plot_changed) rebuild_plot();

    // A finished walk hands its engine back to live analysis of the board's position, so later clicks
    // are scored. The curve stays on the chart.
    for (EngineRun* run : walks_done) {
        const int total = run->walk_total;
        run->evaluation_cache_complete = true;
        {
            std::lock_guard<std::mutex> lock(run->mutex);
            run->walk_total = 0;
            run->walk_done = 0;
            run->queue.clear();
            run->queue.push_back(live_request(*run));
        }
        run->cv.notify_all();
        run->card->set_status("Analysed " + std::to_string(total) + " positions");
    }
    if (!walks_done.empty()) {
        recompute_move_annotations();
    }

    // The bar and the status line stay single-valued, so the first engine with a score drives them.
    // The status text itself comes from update_eval_status(), the one place that formats it.
    if (have_primary) {
        m_board_analyze.set_evaluation(primary.white_centipawns, primary.mate, primary.mate_moves);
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

    // A whole-game walk reports its own progress instead of one position's score.
    for (const auto& run : m_runs) {
        if (run->walk_total == 0) continue;
        m_eval_status.set_text("Analysing the game · " + run->name + ": " +
                               std::to_string(run->walk_done) + "/" +
                               std::to_string(run->walk_total) + " positions");
        return;
    }

    // Name the first engine that has reported a score, and how many are running beside it.
    for (const auto& run : m_runs) {
        if (!run->engine || !run->has_score) continue;
        m_eval_status.set_text(std::to_string(running) + " engine" + (running == 1 ? "" : "s") +
                               " · " + run->name + ": " +
                               score_text(run->mate, run->mate_moves, run->white_centipawns) +
                               ", depth " + std::to_string(run->depth) +
                               (run->best_move.empty() ? "" : " · best " + run->best_move));
        return;
    }
    m_eval_status.set_text(std::to_string(running) + " engine" + (running == 1 ? "" : "s") +
                           " evaluating…");
}
