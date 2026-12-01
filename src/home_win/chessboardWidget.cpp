#define _USE_MATH_DEFINES
#include "chessboardWidget.h"
#include "castling.h"         // rook squares of a castling move
#include "chess_logic_rs.h" // Rust FFI bindings
#include "color_utils.h"
#include "src/config/app_config.h"
#include "src/sound/sound_player.h"

#include <cairomm/surface.h>
#include <gtkmm/gesturedrag.h>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <gdkmm/pixbuf.h>
#include <gdkmm/texture.h>
#include <glibmm/main.h>
#include <iostream>
#include <sstream>

#include <cmath>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace {
constexpr double kEvalBarWidth = 14.0;
constexpr double kEvalBarGap = 8.0;
// Pointer travel, in pixels, before a press counts as a drag rather than a click.
constexpr double kDragThreshold = 4.0;
// Room above and below the board. The evaluation bar's score label sits in it when the bar is shown,
// and the captured-piece rows always do; it is reserved even with nothing to show, so the board does
// not change size when the first piece is captured.
constexpr double kBoardEdgeStrip = 22.0;
// Captured pieces stay character-sized, as on lichess, and hug the board's top and bottom edges.
constexpr double kCapturedIconSize = 14.0;
constexpr double kCapturedBadgeGap = 5.0;
constexpr double kCapturedEdgeGap = 4.0;
// The row stops about one character short of the board's right edge: a bold badge's ink reaches past
// its advance, and right at the edge the last digit of `+12` was cut in half.
constexpr double kCapturedRightMargin = 8.0;

// The position both a new board and the captured rows start from.
constexpr const char* kStartFen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

// The piece set the app ships with, and what an unusable choice in config.json falls back to.
constexpr const char* kFallbackPieceSet = "fresca";

// One piece SVG rasterized at 64 px. Empty when it will not load, which is reported here.
Cairo::RefPtr<Cairo::ImageSurface> load_piece_surface(const std::string& path) {
    try {
        auto pixbuf = Gdk::Pixbuf::create_from_file(path, 64, 64, true);
        auto texture = Gdk::Texture::create_for_pixbuf(pixbuf);
        auto surface = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32,
                                                   texture->get_width(), texture->get_height());
        texture->download(surface->get_data(), surface->get_stride());
        surface->mark_dirty();
        return surface;
    } catch (const std::exception& e) {
        std::cerr << "Failed to load piece: " << path << " " << e.what() << std::endl;
        return {};
    }
}

// One piece from a set folder. The sets ship as SVG; a hand-made one may be PNG, so both are tried.
Cairo::RefPtr<Cairo::ImageSurface> load_piece_from_set(const std::string& directory,
                                                       const std::string& name) {
    for (const char* extension : {".svg", ".png"}) {
        const std::string path = directory + name + extension;
        if (!g_file_test(path.c_str(), G_FILE_TEST_EXISTS)) continue;
        if (auto surface = load_piece_surface(path)) return surface;
    }
    return {};
}

// Two-character piece code from the logic library; an empty square arrives as "  ".
bool is_piece_code(const std::string& code) {
    return code.size() == 2 && !std::isspace(static_cast<unsigned char>(code[0])) &&
           !std::isspace(static_cast<unsigned char>(code[1]));
}

// Pieces on the board, counted from the placement field of a FEN. A capture is the only move that
// leaves fewer of them — en passant included, whose captured pawn never stands on the destination.
int piece_count(const std::string& fen) {
    const size_t space = fen.find(' ');
    const size_t end = space == std::string::npos ? fen.size() : space;
    int pieces = 0;
    for (size_t i = 0; i < end; ++i) {
        if (fen[i] != '/' && !std::isdigit(static_cast<unsigned char>(fen[i]))) ++pieces;
    }
    return pieces;
}

// Score label in pawns from White's point of view, one decimal, with a sign (0.0 has none).
std::string pawns_label(int white_centipawns) {
    if (white_centipawns == 0) return "0.0";
    char buf[16];
    std::snprintf(buf, sizeof buf, "%+.1f", white_centipawns / 100.0);
    return buf;
}

// Share of the bar that White fills for a score in centipawns. The logistic curve is the one
// lichess uses for winning chances: it never reaches 0 or 1, so a normal score always leaves
// some of both colours showing, and only a forced mate fills the bar.
double white_share_for(double centipawns) {
    return 1.0 / (1.0 + std::exp(-0.00368208 * centipawns));
}

// Roles in the captured rows' order: most valuable first, which is how the icons read. The value of
// each is what the material lead adds up.
enum PieceRole { RoleQueen = 0, RoleRook, RoleBishop, RoleKnight, RolePawn, RoleKing };

// How many of each piece a FEN's placement field holds, by colour and role.
struct PieceTally {
    int count[2][6] = {}; // [0] White, [1] Black
};

PieceTally tally_pieces(const std::string& fen) {
    PieceTally tally;
    const size_t end = std::min(fen.find(' '), fen.size());
    for (size_t i = 0; i < end; ++i) {
        const char square = fen[i];
        if (square == '/' || std::isdigit(static_cast<unsigned char>(square))) continue;
        const int colour = std::isupper(static_cast<unsigned char>(square)) ? 0 : 1;
        switch (std::toupper(static_cast<unsigned char>(square))) {
        case 'Q': ++tally.count[colour][RoleQueen]; break;
        case 'R': ++tally.count[colour][RoleRook]; break;
        case 'B': ++tally.count[colour][RoleBishop]; break;
        case 'N': ++tally.count[colour][RoleKnight]; break;
        case 'P': ++tally.count[colour][RolePawn]; break;
        case 'K': ++tally.count[colour][RoleKing]; break;
        default: break;
        }
    }
    return tally;
}

const char* role_letter(int role) {
    switch (role) {
    case RoleQueen: return "Q";
    case RoleRook: return "R";
    case RoleBishop: return "B";
    case RoleKnight: return "N";
    default: return "P";
    }
}

int role_value(int role) {
    switch (role) {
    case RoleQueen: return 9;
    case RoleRook: return 5;
    case RoleBishop: return 3;
    case RoleKnight: return 3;
    case RolePawn: return 1;
    default: return 0;
    }
}

// The pieces each side has captured since `baseline_fen`, one entry per piece, and the material lead
// in pawns from White's point of view. A piece missing from the board was captured, with one
// exception: a pawn that an extra queen, rook, bishop or knight on the same side explains is a
// promotion, not a capture. A jump between positions carries no move history, so the position is
// all there is to go on.
void captured_pieces(const std::string& baseline_fen, const std::string& fen,
                     std::vector<std::string>& captured_by_white,
                     std::vector<std::string>& captured_by_black, int& lead) {
    const PieceTally baseline = tally_pieces(baseline_fen);
    const PieceTally current = tally_pieces(fen);

    // [0] White's captures, [1] Black's, by role.
    int captured[2][5] = {};
    for (int colour = 0; colour < 2; ++colour) {
        int missing[5] = {};
        for (int role = RoleQueen; role <= RolePawn; ++role) {
            missing[role] = std::max(0, baseline.count[colour][role] - current.count[colour][role]);
        }
        for (int role = RoleQueen; role <= RoleKnight; ++role) {
            const int extra = std::max(0, current.count[colour][role] - baseline.count[colour][role]);
            missing[RolePawn] -= std::min(extra, missing[RolePawn]);
        }
        // White's losses are Black's captures, and vice versa.
        const int capturer = colour == 0 ? 1 : 0;
        for (int role = 0; role < 5; ++role) captured[capturer][role] = missing[role];
    }

    // An eye for an eye: a bishop each cancels out, so a row only shows the material its side is
    // actually ahead. The pair carries equal value, so the lead it is compared against is unchanged.
    for (int role = 0; role < 5; ++role) {
        const int common = std::min(captured[0][role], captured[1][role]);
        captured[0][role] -= common;
        captured[1][role] -= common;
    }

    captured_by_white.clear();
    captured_by_black.clear();
    lead = 0;
    for (int capturer = 0; capturer < 2; ++capturer) {
        // A row shows the opponent's pieces: black ones in White's row, white ones in Black's.
        std::vector<std::string>& row = capturer == 0 ? captured_by_white : captured_by_black;
        const char prefix = capturer == 0 ? 'b' : 'w';
        int value = 0;
        for (int role = RoleQueen; role <= RolePawn; ++role) {
            for (int i = 0; i < captured[capturer][role]; ++i) {
                row.push_back(std::string(1, prefix) + role_letter(role));
                value += role_value(role);
            }
        }
        lead += capturer == 0 ? value : -value;
    }
}
}

ChessboardWidget::ChessboardWidget() {
    set_hexpand(true);
    set_vexpand(true);
    set_size_request(300, 300);

    // 1. Load Board Surface
    try {
        m_board_surface = Cairo::ImageSurface::create_from_png("static/board/wood4.png");
    } catch (const Glib::Error& ex) {
        std::cerr << "Failed to load board background: " << ex.what() << std::endl;
    }

    // 2. Load 512x512 Crisp SVG Pieces, and the companion set for the captured rows
    m_piece_set = AppConfig::instance().piece_set();
    load_pieces();
    load_captured_pieces();
    load_annotation_icons();
    // Setup > Appearance writes the choice to AppConfig; every open board picks it up from here.
    AppConfig::instance().signal_piece_set_changed().connect(
        sigc::mem_fun(*this, &ChessboardWidget::on_piece_set_changed));

    // 3. Set Default Starting Position — and the baseline the captured-piece rows count from
    m_material_baseline = kStartFen;
    set_fen(m_material_baseline);

    // 4. Setup Draw Callback
    set_draw_func(sigc::mem_fun(*this, &ChessboardWidget::on_draw));

    // 5. Setup Mouse Gesture: a press that moves is a drag, anything else is a click.
    auto drag_gesture = Gtk::GestureDrag::create();
    drag_gesture->signal_drag_begin().connect(sigc::mem_fun(*this, &ChessboardWidget::on_drag_begin));
    drag_gesture->signal_drag_update().connect(sigc::mem_fun(*this, &ChessboardWidget::on_drag_update));
    drag_gesture->signal_drag_end().connect(sigc::mem_fun(*this, &ChessboardWidget::on_drag_end));
    drag_gesture->signal_cancel().connect(sigc::mem_fun(*this, &ChessboardWidget::on_drag_cancel));
    add_controller(drag_gesture);
}

ChessboardWidget::~ChessboardWidget() {
    cancel_animation();
    m_eval_anim_connection.disconnect();
}

void ChessboardWidget::load_pieces() {
    const std::vector<std::string> names ={
        "wP", "wR", "wN", "wB", "wQ", "wK",
        "bP", "bR", "bN", "bB", "bQ", "bK",
    };

    auto load = [&names](const std::string& set) {
        std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> pieces;
        const std::string directory = "static/piece/" + set + "/";
        for (const auto& piece_name : names) {
            if (auto surface = load_piece_from_set(directory, piece_name)) {
                pieces[piece_name] = surface;
            }
        }
        return pieces;
    };

    auto pieces = load(m_piece_set);
    // A set that a hand-edited config.json names but the folder no longer holds would leave an
    // empty board, so anything short of all twelve files falls back to the shipped set.
    if (pieces.size() != names.size() && m_piece_set != kFallbackPieceSet) {
        std::cerr << "Piece set '" << m_piece_set << "' is incomplete; using " << kFallbackPieceSet
                  << "." << std::endl;
        m_piece_set = kFallbackPieceSet;
        pieces = load(m_piece_set);
    }
    m_pieces = std::move(pieces);
}

void ChessboardWidget::load_annotation_icons() {
    constexpr std::array<MoveAnnotation, 6> kTypes = {
        MoveAnnotation::Brilliant,
        MoveAnnotation::Great,
        MoveAnnotation::Interesting,
        MoveAnnotation::Inaccuracy,
        MoveAnnotation::Mistake,
        MoveAnnotation::Blunder,
    };
    for (MoveAnnotation ann : kTypes) {
        const char* path = move_annotation_icon_path(ann);
        if (!path) continue;
        // load_piece_surface uses Gdk::Pixbuf -> Gdk::Texture -> Cairo::ImageSurface so both SVG and PNG load cleanly.
        if (auto surface = load_piece_surface(path);
            surface && surface->get_width() > 0 && surface->get_height() > 0) {
            m_annotation_icons[ann] = surface;
        }
    }
}

void ChessboardWidget::set_move_annotation(const std::string& dest_square, MoveAnnotation annotation) {
    if (m_annotation_square == dest_square && m_annotation == annotation) return;
    m_annotation_square = dest_square;
    m_annotation = annotation;
    queue_draw();
}

void ChessboardWidget::clear_move_annotation() {
    if (m_annotation == MoveAnnotation::None && m_annotation_square.empty()) return;
    m_annotation_square.clear();
    m_annotation = MoveAnnotation::None;
    queue_draw();
}

void ChessboardWidget::set_piece_set(const std::string& set) {
    if (set == m_piece_set) return;
    m_piece_set = set;
    load_pieces(); // may fall back, which updates m_piece_set
    queue_draw();
}

void ChessboardWidget::on_piece_set_changed() {
    set_piece_set(AppConfig::instance().piece_set());
}

void ChessboardWidget::load_captured_pieces() {
    const std::vector<std::string> names = {
        "wP", "wR", "wN", "wB", "wQ", "wK",
        "bP", "bR", "bN", "bB", "bQ", "bK",
    };

    for (const auto& piece_name : names) {
        auto surface = load_piece_surface("static/piece/companion/" + piece_name + ".svg");
        if (!surface) continue;
        m_captured_pieces[piece_name] = surface;

        // The companion white pieces are white-filled, so at icon size they would vanish on the
        // light board and window backgrounds. A black silhouette drawn under each one gives them
        // the edge lichess's captured pieces have.
        auto shadow = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32,
                                                  surface->get_width(), surface->get_height());
        auto shadow_cr = Cairo::Context::create(shadow);
        shadow_cr->set_source(surface, 0.0, 0.0);
        shadow_cr->paint();
        shadow_cr->set_operator(Cairo::Context::Operator::IN);
        shadow_cr->set_source_rgb(0.0, 0.0, 0.0);
        shadow_cr->paint();
        shadow_cr->set_operator(Cairo::Context::Operator::OVER);
        shadow->mark_dirty();
        m_captured_shadows[piece_name] = shadow;
    }
}

void ChessboardWidget::update_captured_pieces() {
    captured_pieces(m_material_baseline, m_fen,
                    m_captured_by_white, m_captured_by_black, m_material_lead);
}

void ChessboardWidget::set_material_baseline(const std::string& fen) {
    m_material_baseline = fen;
    update_captured_pieces();
    queue_draw();
}

void ChessboardWidget::set_clock_display(const std::string& white_clock, const std::string& white_spent,
                                         const std::string& black_clock, const std::string& black_spent,
                                         bool white_to_move) {
    if (m_white_clock == white_clock && m_white_spent == white_spent &&
        m_black_clock == black_clock && m_black_spent == black_spent &&
        m_clock_white_to_move == white_to_move) {
        return;
    }
    m_white_clock = white_clock;
    m_white_spent = white_spent;
    m_black_clock = black_clock;
    m_black_spent = black_spent;
    m_clock_white_to_move = white_to_move;
    queue_draw();
}

void ChessboardWidget::clear_clock_display() {
    set_clock_display({}, {}, {}, {}, true);
}

bool ChessboardWidget::set_fen(const std::string& fen, bool keep_evaluation, bool animate) {
    // Validate first: the Rust side aborts the process on a FEN it cannot parse,
    // so an unreadable one must never be stored or reach generate_valid_move.
    std::vector<uint8_t> probe(128);
    if (get_board_array(fen.c_str(), probe.data(), probe.size()) != 0) {
        return false;
    }

    // The position the pieces are leaving. The animation plan is a diff between this
    // and the new board, so it has to be taken before m_board_state is replaced.
    std::string old_state[8][8];
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            old_state[r][c] = m_board_state[r][c];
        }
    }

    cancel_animation();

    m_fen = fen;
    // This is the root of a new move history: every move from here is replayed to the
    // engine so it sees repetitions, not just the final position.
    m_start_fen = fen;
    update_board_from_fen();
    clear_selection();
    // A new position has no last move: drop the previous one's highlight.
    m_uci_move_list.clear();
    if (!keep_evaluation) clear_evaluation();

    if (animate) {
        plan_position_animation(old_state);
        start_animation();
    }
    queue_draw();

    return true;
}

std::string ChessboardWidget::position_command() const {
    return build_position_command(m_start_fen, m_uci_move_list);
}

void ChessboardWidget::board_layout(int width, int height, double& offset_x, double& offset_y, double& scaled) const {
    const double reserved = m_eval_bar_visible ? kEvalBarWidth + kEvalBarGap : 0.0;
    const double board_w = m_board_surface->get_width();
    const double board_h = m_board_surface->get_height();

    // The strips above and below the board hold the captured pieces, and the evaluation label when
    // the bar is shown, so they are always part of the layout.
    scaled = std::max(0.0, std::min((width - reserved) / board_w, (height - 2.0 * kBoardEdgeStrip) / board_h));
    offset_x = (width - (board_w * scaled + reserved)) / 2.0;
    offset_y = (height - board_h * scaled) / 2.0;
}

void ChessboardWidget::set_evaluation_bar_visible(bool visible) {
    m_eval_bar_visible = visible;
    queue_draw();
}

void ChessboardWidget::set_evaluation(int white_centipawns, bool mate, int mate_moves) {
    m_evaluation = white_centipawns;
    m_eval_mate = mate;
    m_eval_mate_moves = mate_moves;
    m_has_evaluation = true;
    if (!m_eval_animating) {
        m_eval_animating = true;
        m_eval_anim_connection = Glib::signal_timeout().connect(
            sigc::mem_fun(*this, &ChessboardWidget::on_eval_animate), 16);
    }
    queue_draw();
}

void ChessboardWidget::set_arrows(const std::vector<BoardArrow>& arrows) {
    m_arrows = arrows;
    queue_draw();
}

void ChessboardWidget::set_arrow(const std::string& uci_move, const std::string& color) {
    m_arrows = {BoardArrow{uci_move, color}};
    queue_draw();
}

void ChessboardWidget::clear_arrow() {
    m_arrows.clear();
    queue_draw();
}

void ChessboardWidget::clear_evaluation() {
    m_eval_anim_connection.disconnect();
    m_eval_animating = false;
    m_evaluation = 0;
    m_eval_mate = false;
    m_eval_mate_moves = 0;
    m_shown_evaluation = 0.0;
    m_has_evaluation = false;
    queue_draw();
}

bool ChessboardWidget::on_eval_animate() {
    const double diff = m_evaluation - m_shown_evaluation;
    if (std::abs(diff) < 0.5) {
        m_shown_evaluation = m_evaluation;
        m_eval_animating = false;
        queue_draw();
        return false;
    }
    m_shown_evaluation += diff * 0.2;
    queue_draw();
    return true;
}

void ChessboardWidget::flip_board() {
    m_is_flipped = !m_is_flipped;
    clear_selection();
    queue_draw();
    
}

void ChessboardWidget::set_input_enabled(bool enabled) {
    m_input_enabled = enabled;
    if (!enabled) clear_selection();
    queue_draw();
}

void ChessboardWidget::clear_selection() {
    m_select_col = -1;
    m_select_row = -1;
    m_valid_destinations.clear();
}

bool ChessboardWidget::play_move(const std::string& uci_move, bool animate) {
    cancel_animation();

    // Capture pre-move board state so we know which piece is moving
    std::string old_state[8][8];
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c)
            old_state[r][c] = m_board_state[r][c];

    std::vector<char> next_fen_buffer(256, 0);
    int32_t result = play_move_and_get_fen(m_fen.c_str(), uci_move.c_str(), next_fen_buffer.data(), next_fen_buffer.size());

    if (result == 0) {
        // The FEN just produced has the opponent to move, so its check state is what this move did:
        // nothing, check, or mate. That is all the sound needs to know about the position.
        const bool captured = piece_count(m_fen) > piece_count(next_fen_buffer.data());
        const int check_state = check_state_from_fen(next_fen_buffer.data()); // 0 none, 1 check, 2 mate

        // Determine the moving piece from the pre-move state
        std::string from_sq = uci_move.substr(0, 2);
        auto [from_row, from_col] = algebraic_to_logical(from_sq);
        std::string moving_piece;
        if (from_row >= 0 && from_row < 8 && from_col >= 0 && from_col < 8) {
            moving_piece = old_state[from_row][from_col];
        }

        m_fen = std::string(next_fen_buffer.data());
        m_uci_move_list.push_back(uci_move);
        // The evaluation is kept: the bar glides from the last score to the next one when it arrives.

        update_board_from_fen();
        clear_selection();

        // A click lands with the piece, so it goes before the glide starts rather than with it.
        SoundPlayer::instance().play_move(captured, check_state == 1, check_state == 2);

        // Start the animation: the moving piece, plus the rook when castling
        if (animate && moving_piece.length() == 2) {
            std::string to_sq = uci_move.substr(2, 2);
            auto [to_row, to_col] = algebraic_to_logical(to_sq);
            if (from_row >= 0 && from_row < 8 && from_col >= 0 && from_col < 8 &&
                to_row >= 0 && to_row < 8 && to_col >= 0 && to_col < 8) {

                auto [from_vrow, from_vcol] = visual_to_logical(from_row, from_col);
                auto [to_vrow, to_vcol]     = visual_to_logical(to_row, to_col);

                // A castling move is the only one that relocates two pieces, and
                // its UCI string names just the king — the rook's squares have to
                // be derived. It goes in first so the king is drawn on top of it.
                if (auto rook = castling_rook_squares(moving_piece, {from_row, from_col},
                                                     {to_row, to_col})) {
                    const std::string& rook_piece = old_state[rook->from.first][rook->from.second];
                    if (rook_piece.length() == 2 && (rook_piece[1] == 'R' || rook_piece[1] == 'r')) {
                        auto [rook_from_vrow, rook_from_vcol] = visual_to_logical(rook->from.first, rook->from.second);
                        auto [rook_to_vrow, rook_to_vcol]     = visual_to_logical(rook->to.first, rook->to.second);
                        m_anim_pieces.push_back({rook_piece, rook_from_vrow, rook_from_vcol,
                                                 rook_to_vrow, rook_to_vcol});
                    }
                }

                m_anim_pieces.push_back({moving_piece, from_vrow, from_vcol, to_vrow, to_vcol});
                start_animation();
            }
        }

        queue_draw();
        return true;
    }
    return false;
    
}

bool ChessboardWidget::decode_fen_board(const std::string& fen, std::string (&board)[8][8]) {
    std::vector<uint8_t> board_buffer(128);
    if (get_board_array(fen.c_str(), board_buffer.data(), board_buffer.size()) != 0) {
        return false;
    }

    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            const size_t idx = (r * 8 + c) * 2;
            const char color = static_cast<char>(board_buffer[idx]);
            const char role  = static_cast<char>(board_buffer[idx + 1]);
            board[r][c] = std::string{color, role};
        }
    }
    return true;
}

void ChessboardWidget::update_board_from_fen() {
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            m_board_state[r][c].clear();
        }
    }
    decode_fen_board(m_fen, m_board_state);
    // Every position change — a move, a loaded FEN, a jumped-to ply — goes through here, so the
    // captured rows can never describe a position other than the one on the board.
    update_captured_pieces();
}

// Mirrors chessground's computePlan (src/anim.ts): pieces that stand on the same square in
// both positions do not move; a piece that vanished is paired with the nearest new piece of
// the same kind, so that pair slides; vanished pieces left unpaired fade out, and new pieces
// with no partner (a promotion's queen, say) simply appear.
void ChessboardWidget::plan_position_animation(const std::string (&old_state)[8][8]) {
    std::string new_state[8][8];
    if (!decode_fen_board(m_fen, new_state)) return;

    struct Placed {
        std::string code;
        int row;
        int col;
    };
    std::vector<Placed> vanished;
    std::vector<Placed> appeared;

    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            const std::string& before = old_state[r][c];
            const std::string& after  = new_state[r][c];
            const bool had = is_piece_code(before);
            const bool has = is_piece_code(after);

            if (has) {
                if (had && before != after) {
                    // A capture replaces one piece with another on the same square.
                    vanished.push_back({before, r, c});
                    appeared.push_back({after, r, c});
                } else if (!had) {
                    appeared.push_back({after, r, c});
                }
            } else if (had) {
                vanished.push_back({before, r, c});
            }
        }
    }

    // chessground's `closer`: the same kind of piece that disappeared nearest to the
    // square this one now occupies is the one that moved there.
    std::vector<bool> paired(vanished.size(), false);
    for (const Placed& fresh : appeared) {
        int best = -1;
        long best_distance = 0;
        for (size_t i = 0; i < vanished.size(); ++i) {
            if (paired[i] || vanished[i].code != fresh.code) continue;
            const long dr = vanished[i].row - fresh.row;
            const long dc = vanished[i].col - fresh.col;
            const long distance = dr * dr + dc * dc;
            if (best < 0 || distance < best_distance) {
                best = static_cast<int>(i);
                best_distance = distance;
            }
        }
        if (best < 0) continue; // no piece of this kind left: it simply appears

        paired[best] = true;
        auto [from_vrow, from_vcol] = visual_to_logical(vanished[best].row, vanished[best].col);
        auto [to_vrow, to_vcol]     = visual_to_logical(fresh.row, fresh.col);
        m_anim_pieces.push_back({fresh.code, from_vrow, from_vcol, to_vrow, to_vcol});
    }

    for (size_t i = 0; i < vanished.size(); ++i) {
        if (paired[i]) continue;
        auto [vrow, vcol] = visual_to_logical(vanished[i].row, vanished[i].col);
        m_anim_fadings.push_back({vanished[i].code, vrow, vcol});
    }

    // A castle relocates the king and the rook together; the king is drawn last so it
    // passes over the rook where their paths cross near the d/f file.
    std::stable_partition(m_anim_pieces.begin(), m_anim_pieces.end(),
        [](const AnimatedPiece& piece) {
            return piece.code.size() != 2 || (piece.code[1] != 'K' && piece.code[1] != 'k');
        });
}

void ChessboardWidget::start_animation() {
    if (m_anim_pieces.empty() && m_anim_fadings.empty()) return;

    m_anim_progress = 0.0;
    m_animating = true;
    m_anim_start = std::chrono::steady_clock::now();
    m_anim_connection = Glib::signal_timeout().connect(
        sigc::mem_fun(*this, &ChessboardWidget::on_animate), 16); // ~60 FPS
}

void ChessboardWidget::cancel_animation() {
    m_anim_connection.disconnect();
    m_animating = false;
    m_anim_progress = 0.0;
    m_anim_pieces.clear();
    m_anim_fadings.clear();
}

std::string ChessboardWidget::logical_to_algebraic(int row, int col) const {
    char file = 'a' + col;
    char rank = '8' - row;
    return std::string{file, rank};
}

std::pair<int, int> ChessboardWidget::algebraic_to_logical(const std::string& sq) const {
    if (sq.size() < 2) return {-1, -1};
    return {'8' - sq[1], sq[0] - 'a'};
}

std::pair<int, int> ChessboardWidget::visual_to_logical(int visual_row, int visual_col) const {
    if (m_is_flipped) {
        return {7 - visual_row, 7 - visual_col};
    }
    return {visual_row, visual_col};
}

std::vector<std::string> ChessboardWidget::get_valid_moves(const std::string& fen, const std::string& from_sq) {
    std::vector<char> buffer(4096, 0);
    int32_t result = generate_valid_move(fen.c_str(), buffer.data(), buffer.size());
    std::vector<std::string> destinations;
    
    if (result == 0) {
        std::istringstream iss(buffer.data());
        std::string mv;
        while (iss >> mv) {
            if (mv.size() >= 4 && mv.substr(0, 2) == from_sq) {
                destinations.push_back(mv.substr(2));
            }
        }
    }
    destinations.erase(std::unique(destinations.begin(), destinations.end()), destinations.end());
    return destinations;
}

std::string ChessboardWidget::show_prom_alert() {
    std::string chosen;
    auto alert_window = std::make_shared<Gtk::Window>();
    alert_window->set_title("Pawn Promotion");
    alert_window->set_default_size(320, 100);
    alert_window->set_modal(true);
    
    if (auto parent = dynamic_cast<Gtk::Window*>(this->get_root())) {
        alert_window->set_transient_for(*parent);
    }
    
    auto main_box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 15);
    auto btn_box  = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
    auto label    = Gtk::make_managed<Gtk::Label>("Promote pawn to:");
    
    main_box->set_margin(15);
    btn_box->set_halign(Gtk::Align::CENTER);
    main_box->append(*label);
    main_box->append(*btn_box);
    
    const std::vector<std::pair<std::string, std::string>> options = {
        {"Queen", "q"}, {"Rook", "r"}, {"Bishop", "b"}, {"Knight", "n"}
    };
    
    auto loop = Glib::MainLoop::create();
    for (const auto& [name, code] : options) {
        auto btn = Gtk::make_managed<Gtk::Button>(name);
        btn->signal_clicked().connect([alert_window, &chosen, code, loop]() {
            chosen = code;
            alert_window->hide();
            loop->quit();
        });
        btn_box->append(*btn);
    }
    
    alert_window->set_child(*main_box);
    alert_window->show();
    loop->run();
    alert_window->hide();
    
    return chosen;
}

bool ChessboardWidget::square_at(double x, double y, int& row, int& col) const {
    if (!m_board_surface) return false;
    double top_left_x = 0.0;
    double top_left_y = 0.0;
    double scaled     = 0.0;
    board_layout(get_width(), get_height(), top_left_x, top_left_y, scaled);
    const double sq_len = (m_board_surface->get_width() * scaled) / 8.0;
    if (sq_len <= 0.0) return false;

    const int v_col = static_cast<int>(std::floor((x - top_left_x) / sq_len));
    const int v_row = static_cast<int>(std::floor((y - top_left_y) / sq_len));
    if (v_col < 0 || v_col > 7 || v_row < 0 || v_row > 7) return false;

    auto [log_row, log_col] = visual_to_logical(v_row, v_col);
    row = log_row;
    col = log_col;
    return true;
}

void ChessboardWidget::update_hover_square(double x, double y) {
    int row = -1;
    int col = -1;
    if (!square_at(x, y, row, col) || (row == m_press_row && col == m_press_col)) {
        // Off the board, or back over the square the piece came from: no drop preview. The origin
        // keeps its own selection highlight instead of a grey square on top of it.
        m_hover_row = -1;
        m_hover_col = -1;
        return;
    }
    m_hover_row = row;
    m_hover_col = col;
}

void ChessboardWidget::select_square(int row, int col) {
    m_select_row = row;
    m_select_col = col;
    m_valid_destinations = get_valid_moves(m_fen, logical_to_algebraic(row, col));
}

// Plays the selected piece to (row, col) when that is one of its legal destinations. Returns false,
// leaving the selection alone, when it is not.
bool ChessboardWidget::play_selected_to(int log_row, int log_col, bool animate) {
    if (m_select_row < 0 || m_select_col < 0) return false;

    std::string from_sq = logical_to_algebraic(m_select_row, m_select_col);
    std::string to_sq   = logical_to_algebraic(log_row, log_col);
    std::string piece   = m_board_state[m_select_row][m_select_col];

    bool is_legal = false;
    bool needs_prom = false;
    for (const auto& dest : m_valid_destinations) {
        if (dest.substr(0, 2) == to_sq) {
            is_legal = true;
            if (dest.length() > 2) needs_prom = true;
            break;
        }
    }
    if (!is_legal) return false;

    std::string uci_move = from_sq + to_sq;
    bool is_pawn = (piece.size() == 2 && (piece[1] == 'P' || piece[1] == 'p'));
    if (is_pawn && needs_prom) {
        std::string prom = show_prom_alert();
        if (prom.empty()) {
            clear_selection();
            queue_draw();
            return true;
        }
        uci_move += prom;
    }

    if (play_move(uci_move, animate)) {
        // Emit signal to parent tab (PlayTab or AnalyzeTab)
        m_signal_move_played.emit(uci_move);
    }
    return true;
}

void ChessboardWidget::on_mouse_clicked(int /* n_press */, double x, double y) {
    if (!m_board_surface || !m_input_enabled) return;

    int log_row = -1;
    int log_col = -1;
    if (!square_at(x, y, log_row, log_col)) {
        clear_selection();
        queue_draw();
        return;
    }

    // Clicked the selected square -> deselect
    if (m_select_row == log_row && m_select_col == log_col) {
        clear_selection();
        queue_draw();
        return;
    }

    // A legal destination is played.
    if (play_selected_to(log_row, log_col)) {
        queue_draw();
        return;
    }

    // Not a destination: the clicked square may hold another piece, which is selected instead.
    clear_selection();
    if (m_board_state[log_row][log_col] != "  " && !m_board_state[log_row][log_col].empty()) {
        select_square(log_row, log_col);
    }
    queue_draw();
}

void ChessboardWidget::on_drag_begin(double x, double y) {
    m_press_x = x;
    m_press_y = y;
    m_press_row = -1;
    m_press_col = -1;
    m_dragging = false;
    m_lifted = false;
    m_hover_row = -1;
    m_hover_col = -1;
    if (!m_board_surface || !m_input_enabled) return;

    int row = -1;
    int col = -1;
    if (square_at(x, y, row, col) && m_board_state[row][col] != "  " && !m_board_state[row][col].empty()) {
        m_press_row = row;
        m_press_col = col;
        // Hold effect: the piece is lifted on the press itself and drawn centred on the pointer, so
        // a click that never moves still reads as picking the piece up. The drag proper (selection,
        // legal-move dots) only starts once the pointer passes kDragThreshold in on_drag_update.
        m_lifted = true;
        m_drag_x = x;
        m_drag_y = y;
        queue_draw();
    }
}

void ChessboardWidget::on_drag_update(double offset_x, double offset_y) {
    if (!m_lifted) return;
    // The pointer drives both the floating piece and the grey drop preview, including movement
    // under the drag threshold where the piece follows the cursor without yet being a drag.
    m_drag_x = m_press_x + offset_x;
    m_drag_y = m_press_y + offset_y;
    update_hover_square(m_drag_x, m_drag_y);

    if (!m_dragging) {
        if (std::hypot(offset_x, offset_y) < kDragThreshold) {
            queue_draw();
            return;
        }
        m_dragging = true;
        select_square(m_press_row, m_press_col);
    }
    queue_draw();
}

void ChessboardWidget::on_drag_end(double offset_x, double offset_y) {
    // The lifted piece lands (or goes back) before anything else reads the board, so the draw that
    // follows the release shows the piece on its square and no grey preview.
    m_lifted = false;
    m_hover_row = -1;
    m_hover_col = -1;

    if (!m_dragging) {
        // No real movement: this is a click at the press point.
        const double x = m_press_x;
        const double y = m_press_y;
        m_press_row = -1;
        m_press_col = -1;
        on_mouse_clicked(0, x, y);
        return;
    }

    const int from_row = m_press_row;
    const int from_col = m_press_col;
    m_dragging = false;
    m_press_row = -1;
    m_press_col = -1;

    int row = -1;
    int col = -1;
    if (!square_at(m_press_x + offset_x, m_press_y + offset_y, row, col)) {
        // Dropped off the board: the piece goes back and the selection ends.
        clear_selection();
    } else if (row == from_row && col == from_col) {
        // Dropped where it started: it stays selected, ready for a click.
    } else if (!play_selected_to(row, col, false)) {
        clear_selection();
    }
    queue_draw();
}

void ChessboardWidget::on_drag_cancel(Gdk::EventSequence* /*sequence*/) {
    m_lifted = false;
    m_dragging = false;
    m_hover_row = -1;
    m_hover_col = -1;
    m_press_row = -1;
    m_press_col = -1;
    queue_draw();
}

bool ChessboardWidget::on_animate() {
    auto now = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(now - m_anim_start).count();
    constexpr double duration = 0.20; // 200 ms

    m_anim_progress = elapsed / duration;

    if (m_anim_progress >= 1.0) {
        m_anim_progress = 1.0;
        m_animating = false;
        m_anim_connection.disconnect();
        queue_draw(); // Final clean draw without animation overlay
        return false; // Stop timer
    }
    queue_draw();
    return true; // Continue
}

void ChessboardWidget::on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) {
    if (width <= 0 || height <= 0 || !m_board_surface) return;
    
    cr->save();

    double offset_x = 0.0;
    double offset_y = 0.0;
    double scaled   = 0.0;
    board_layout(width, height, offset_x, offset_y, scaled);

    // Captured pieces, in the strip above and below the board. The row above belongs to the player
    // whose pieces are at the top, so a flip swaps both the rows and the player who owns each.
    const double board_w = m_board_surface->get_width() * scaled;
    const double board_h = m_board_surface->get_height() * scaled;
    const bool white_on_top = m_is_flipped;
    const bool white_ahead = m_material_lead > 0;
    const bool black_ahead = m_material_lead < 0;
    const double top_strip_y = offset_y - kCapturedEdgeGap - kCapturedIconSize;
    const double bottom_strip_y = offset_y + board_h + kCapturedEdgeGap;
    const double top_clock_right = draw_clock_badge(
        cr,
        white_on_top ? m_white_clock : m_black_clock,
        white_on_top ? m_white_spent : m_black_spent,
        white_on_top ? m_clock_white_to_move : !m_clock_white_to_move,
        offset_x, top_strip_y);
    const double bottom_clock_right = draw_clock_badge(
        cr,
        white_on_top ? m_black_clock : m_white_clock,
        white_on_top ? m_black_spent : m_white_spent,
        white_on_top ? !m_clock_white_to_move : m_clock_white_to_move,
        offset_x, bottom_strip_y);
    draw_captured_row(cr,
                      white_on_top ? m_captured_by_white : m_captured_by_black,
                      white_on_top ? (white_ahead ? m_material_lead : 0)
                                   : (black_ahead ? -m_material_lead : 0),
                      top_clock_right, offset_x + board_w - kCapturedRightMargin,
                      top_strip_y);
    draw_captured_row(cr,
                      white_on_top ? m_captured_by_black : m_captured_by_white,
                      white_on_top ? (black_ahead ? -m_material_lead : 0)
                                   : (white_ahead ? m_material_lead : 0),
                      bottom_clock_right, offset_x + board_w - kCapturedRightMargin,
                      bottom_strip_y);

    // Evaluation bar, in device space, beside the board. White's share fills from the bottom.
    if (m_eval_bar_visible) {
        const double bar_x = offset_x + m_board_surface->get_width() * scaled + kEvalBarGap;
        const double bar_y = offset_y;
        const double bar_h = m_board_surface->get_height() * scaled;

        cr->save();
        if (m_has_evaluation) {
            const double white_share = m_eval_mate ? (m_evaluation > 0 ? 1.0 : 0.0)
                                                   : white_share_for(m_shown_evaluation);
            cr->set_source_rgb(0.15, 0.15, 0.15);
            cr->rectangle(bar_x, bar_y, kEvalBarWidth, bar_h);
            cr->fill();
            cr->set_source_rgb(0.92, 0.92, 0.92);
            cr->rectangle(bar_x, bar_y + bar_h * (1.0 - white_share), kEvalBarWidth, bar_h * white_share);
            cr->fill();
        } else {
            cr->set_source_rgb(0.5, 0.5, 0.5);
            cr->rectangle(bar_x, bar_y, kEvalBarWidth, bar_h);
            cr->fill();
        }
        cr->set_source_rgba(0.5, 0.5, 0.5, 1.0);
        cr->set_line_width(1.0);
        cr->move_to(bar_x, bar_y + bar_h / 2.0);
        cr->line_to(bar_x + kEvalBarWidth, bar_y + bar_h / 2.0);
        cr->stroke();
        cr->set_source_rgba(0.0, 0.0, 0.0, 0.6);
        cr->rectangle(bar_x + 0.5, bar_y + 0.5, kEvalBarWidth - 1.0, bar_h - 1.0);
        cr->stroke();

        // Score label: above the bar when White is ahead, below it when Black is ahead.
        if (m_has_evaluation) {
            const std::string text = m_eval_mate
                ? "M" + std::to_string(m_eval_mate_moves)
                : pawns_label(m_evaluation);
            cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL, Cairo::ToyFontFace::Weight::BOLD);
            cr->set_font_size(11.0);
            Cairo::TextExtents ext;
            cr->get_text_extents(text, ext);
            const double text_x = std::max(0.0, std::min(bar_x + kEvalBarWidth / 2.0 - ext.width / 2.0,
                                                         width - ext.width - 1.0));
            const double text_y = m_evaluation > 0 ? bar_y - 5.0 : bar_y + bar_h + 14.0;
            cr->set_source_rgb(0.2, 0.2, 0.2);
            cr->move_to(text_x, text_y);
            cr->show_text(text);
        }
        cr->restore();
    }

    // 1. Draw Background Board. The source is 1024px square; scaling it during every mouse-motion
    //    frame costs tens of milliseconds in Windows Cairo. Cache it at the current device-pixel
    //    size, then this is a 1:1 blit. The key changes only on resize, flip-independent layout changes,
    //    or a monitor DPI change.
    const int device_scale = get_scale_factor();
    const int cached_w = std::max(1, static_cast<int>(std::lround(board_w * device_scale)));
    const int cached_h = std::max(1, static_cast<int>(std::lround(board_h * device_scale)));
    if (!m_scaled_board_surface || m_scaled_board_width != cached_w ||
        m_scaled_board_height != cached_h || m_scaled_board_scale_factor != device_scale) {
        auto cached = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, cached_w, cached_h);
        auto cached_cr = Cairo::Context::create(cached);
        cached_cr->scale(static_cast<double>(cached_w) / m_board_surface->get_width(),
                         static_cast<double>(cached_h) / m_board_surface->get_height());
        cached_cr->set_source(m_board_surface, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cached_cr->cobj()), CAIRO_FILTER_BILINEAR);
        cached_cr->paint();
        m_scaled_board_surface = cached;
        m_scaled_board_width = cached_w;
        m_scaled_board_height = cached_h;
        m_scaled_board_scale_factor = device_scale;
    }
    cr->save();
    cr->translate(offset_x, offset_y);
    cr->scale(1.0 / device_scale, 1.0 / device_scale);
    cr->set_source(m_scaled_board_surface, 0, 0);
    cr->paint();
    cr->restore();

    // Board-space coordinates below are expressed in the 1024px source board's units.
    cr->translate(offset_x, offset_y);
    cr->scale(scaled, scaled);
    
    double sq_w = m_board_surface->get_width()  / 8.0;
    double sq_h = m_board_surface->get_height() / 8.0;
    
    // 2. Highlight Last Move — the move's own two squares, plus the rook's two
    // squares when the move was a castle.
    if (!m_uci_move_list.empty()) {
        const std::string& last = m_uci_move_list.back();
        if (last.length() >= 4) {
            auto [fr, fc] = algebraic_to_logical(last.substr(0, 2));
            auto [tr, tc] = algebraic_to_logical(last.substr(2, 2));

            std::vector<std::pair<int, int>> squares = {{fr, fc}, {tr, tc}};
            // The destination square of a finished move holds the piece that
            // moved, so a king sitting there after a two-file move is a castle
            // (promotion never yields a king).
            if (tr >= 0 && tr < 8 && tc >= 0 && tc < 8) {
                if (auto rook = castling_rook_squares(m_board_state[tr][tc], {fr, fc}, {tr, tc})) {
                    squares.push_back(rook->from);
                    squares.push_back(rook->to);
                }
            }

            cr->save();
            cr->set_source_rgba(0.0, 0.8, 0.2, 0.3);
            for (const auto& [r, c] : squares) {
                if (r < 0 || r > 7 || c < 0 || c > 7) continue;
                auto [vr, vc] = visual_to_logical(r, c);
                cr->rectangle(vc * sq_w, vr * sq_h, sq_w, sq_h);
                cr->fill();
            }
            cr->restore();
        }
    }
    
    // 3. Highlight Selected Square
    if (m_select_row >= 0 && m_select_col >= 0) {
        auto [vr, vc] = visual_to_logical(m_select_row, m_select_col);
        cr->save();
        cr->set_source_rgba(0.0, 1.0, 0.0, 0.2);
        cr->rectangle(vc * sq_w, vr * sq_h, sq_w, sq_h);
        cr->fill();
        cr->restore();
    }
    
    // 4. Draw Valid Destination Dots/Boxes
    for (const auto& dest : m_valid_destinations) {
        auto [dr, dc] = algebraic_to_logical(dest);
        if (dr < 0 || dr > 7 || dc < 0 || dc > 7) continue;
        
        auto [vr, vc] = visual_to_logical(dr, dc);
        std::string piece = m_board_state[dr][dc];
        bool is_capture = !piece.empty() && piece != "  " && piece != " ";
        
        cr->save();
        if (is_capture) {
            double line_w = sq_w * 0.08;
            cr->set_line_width(line_w);
            cr->set_source_rgba(1.0, 0.0, 0.0, 0.35);
            cr->rectangle(vc * sq_w + line_w / 2.0, vr * sq_h + line_w / 2.0,
                          sq_w - line_w, sq_h - line_w);
            cr->stroke();
        } else {
            cr->set_source_rgba(0.0, 1.0, 0.0, 0.25);
            cr->arc((vc + 0.5) * sq_w, (vr + 0.5) * sq_h, sq_w * 0.15, 0.0, 2.0 * M_PI);
            cr->fill();
        }
        cr->restore();
    }
    
    // 4b. Drop preview: the square under the pointer turns grey while a piece is held, so a release
    //     reads as landing exactly there. Drawn after the destination dots it covers, but under the
    //     pieces so the square's own occupant stays visible through the translucent fill.
    if (m_lifted && m_hover_row >= 0 && m_hover_col >= 0) {
        auto [hvr, hvc] = visual_to_logical(m_hover_row, m_hover_col);
        cr->save();
        cr->set_source_rgba(0.35, 0.35, 0.35, 0.38);
        cr->rectangle(hvc * sq_w, hvr * sq_h, sq_w, sq_h);
        cr->fill();
        cr->restore();
    }

    // 4c. File and rank labels, over the highlights so a highlighted square cannot hide them.
    draw_coordinates(cr, sq_w, sq_h);

    // 5. Pieces that vanished between the two positions fade out where they stood. They are
    //    drawn under the current pieces, so the piece that takes a captured square covers them.
    const bool sliding = animation_running();
    double ease = 0.0;
    if (sliding) {
        // Smoothstep easing for a natural feel
        ease = m_anim_progress;
        ease = ease * ease * (3.0 - 2.0 * ease);
    }
    if (sliding) {
        for (const auto& fading : m_anim_fadings) {
            auto it = m_pieces.find(fading.code);
            if (it == m_pieces.end() || !it->second) continue;

            auto surface = it->second;
            cr->save();
            cr->translate(fading.vcol * sq_w, fading.vrow * sq_h);
            cr->scale(sq_w / surface->get_width(), sq_h / surface->get_height());
            cr->set_source(surface, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_BILINEAR);
            cr->paint_with_alpha(1.0 - ease);
            cr->restore();
        }
    }

    // 6. Draw Pieces
    // The destination square of every animated piece is skipped: those pieces are
    // overlaid at their interpolated position in step 7 instead, which keeps a
    // piece from appearing on two squares at once.
    auto is_animated_destination = [this](int vr, int vc) {
        for (const auto& anim : m_anim_pieces) {
            if (anim.to_vrow == vr && anim.to_vcol == vc) return true;
        }
        return false;
    };

    for (int vr = 0; vr < 8; ++vr) {
        for (int vc = 0; vc < 8; ++vc) {
            if (sliding && is_animated_destination(vr, vc)) {
                continue;
            }

            auto [lr, lc] = visual_to_logical(vr, vc);
            // The lifted piece is drawn under the pointer at step 6b instead of on its square.
            if (m_lifted && lr == m_press_row && lc == m_press_col) continue;
            std::string code = m_board_state[lr][lc];
            if (code.empty()) continue;
            
            auto it = m_pieces.find(code);
            if (it != m_pieces.end() && it->second) {
                auto surface = it->second;
                cr->save();
                cr->translate(vc * sq_w, vr * sq_h);
                cr->scale(sq_w / surface->get_width(), sq_h / surface->get_height());
                cr->set_source(surface, 0, 0);
                cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_BILINEAR);
                cr->paint();
                cr->restore();
            }
        }
    }

    // 7. Draw the animated pieces at their interpolated positions, in stored
    // order so the king of a castle lands on top of the rook it crosses.
    if (sliding) {
        for (const auto& anim : m_anim_pieces) {
            if (anim.code.empty()) continue;

            auto it = m_pieces.find(anim.code);
            if (it == m_pieces.end() || !it->second) continue;

            auto surface = it->second;
            double interp_vrow = anim.from_vrow + (anim.to_vrow - anim.from_vrow) * ease;
            double interp_vcol = anim.from_vcol + (anim.to_vcol - anim.from_vcol) * ease;

            cr->save();
            cr->translate(interp_vcol * sq_w, interp_vrow * sq_h);
            cr->scale(sq_w / surface->get_width(), sq_h / surface->get_height());
            cr->set_source(surface, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_BILINEAR);
            cr->paint();
            cr->restore();
        }
    }
    
    // 6b. The held piece follows the pointer, centred on it — from the press itself, not only once a
    //     drag is recognised, which is what gives a click its lift.
    if (m_lifted && m_press_row >= 0) {
        auto piece = m_pieces.find(m_board_state[m_press_row][m_press_col]);
        if (piece != m_pieces.end() && piece->second) {
            auto surface = piece->second;
            const double px = (m_drag_x - offset_x) / scaled;
            const double py = (m_drag_y - offset_y) / scaled;
            cr->save();
            cr->translate(px - sq_w / 2.0, py - sq_h / 2.0);
            cr->scale(sq_w / surface->get_width(), sq_h / surface->get_height());
            cr->set_source(surface, 0, 0);
            cr->paint();
            cr->restore();
        }
    }

    // 7. Suggestion arrows, drawn over the pieces from the origin square to the destination.
    //    Secondary lines (rank >= 2) are drawn first — thinner and more transparent — so each
    //    engine's best-move arrow (rank 1, full style) always stays clear on top.
    std::vector<const BoardArrow*> ordered_arrows;
    ordered_arrows.reserve(m_arrows.size());
    for (const auto& arrow : m_arrows) ordered_arrows.push_back(&arrow);
    std::stable_sort(ordered_arrows.begin(), ordered_arrows.end(),
                     [](const BoardArrow* a, const BoardArrow* b) { return a->rank > b->rank; });

    for (const BoardArrow* arrow_ptr : ordered_arrows) {
        const BoardArrow& arrow = *arrow_ptr;
        const std::string& uci = arrow.uci_move;
        if (uci.length() < 4) continue;
        auto [fr, fc] = algebraic_to_logical(uci.substr(0, 2));
        auto [tr, tc] = algebraic_to_logical(uci.substr(2, 2));
        const bool on_board = fr >= 0 && fr < 8 && fc >= 0 && fc < 8 && tr >= 0 && tr < 8 && tc >= 0 && tc < 8;
        if (!on_board || (fr == tr && fc == tc)) continue;
        {
            const bool primary = arrow.rank <= 1;
            const double alpha = primary ? 0.8 : std::max(0.25, 0.48 - 0.06 * (arrow.rank - 1));
            const double shaft_w = primary ? sq_w * 0.14 : sq_w * 0.08;
            const double head_len = primary ? sq_w * 0.35 : sq_w * 0.25;
            const double half_w = primary ? sq_w * 0.22 : sq_w * 0.15;
            const double prom_alpha = primary ? 0.45 : 0.24;

            auto [fvr, fvc] = visual_to_logical(fr, fc);
            auto [tvr, tvc] = visual_to_logical(tr, tc);
            const double x0 = (fvc + 0.5) * sq_w;
            const double y0 = (fvr + 0.5) * sq_h;
            const double x1 = (tvc + 0.5) * sq_w;
            const double y1 = (tvr + 0.5) * sq_h;
            const double len = std::hypot(x1 - x0, y1 - y0);
            const double ux = (x1 - x0) / len;
            const double uy = (y1 - y0) / len;

            const double tip_x = x1 - ux * sq_w * 0.3;
            const double tip_y = y1 - uy * sq_w * 0.3;
            const double base_x = tip_x - ux * head_len;
            const double base_y = tip_y - uy * head_len;

            // A promotion shows the piece it promotes to, semi-transparent on the promotion square,
            // so the arrow's choice of piece (queen, rook, bishop or knight) is visible.
            if (uci.length() == 5) {
                std::istringstream fen_in(m_fen);
                std::string placement, side;
                fen_in >> placement >> side;
                const char promoted = static_cast<char>(std::toupper(static_cast<unsigned char>(uci[4])));
                const std::string code = std::string(side == "b" ? "b" : "w") + promoted;
                auto piece = m_pieces.find(code);
                if (piece != m_pieces.end() && piece->second) {
                    auto surface = piece->second;
                    cr->save();
                    cr->translate(tvc * sq_w, tvr * sq_h);
                    cr->scale(sq_w / surface->get_width(), sq_h / surface->get_height());
                    cr->set_source(surface, 0, 0);
                    cr->paint_with_alpha(prom_alpha);
                    cr->restore();
                }
            }

            const Gdk::RGBA colour = rgba_from_hex(arrow.color, Gdk::RGBA("#1A73E8"));
            cr->save();
            cr->set_source_rgba(colour.get_red(), colour.get_green(), colour.get_blue(), alpha);
            cr->set_line_width(shaft_w);
            cr->move_to(x0, y0);
            cr->line_to(base_x, base_y);
            cr->stroke();
            cr->move_to(tip_x, tip_y);
            cr->line_to(base_x - uy * half_w, base_y + ux * half_w);
            cr->line_to(base_x + uy * half_w, base_y - ux * half_w);
            cr->close_path();
            cr->fill();
            cr->restore();
        }
    }

    // 8. Move classification badge at the top-right corner of the destination square.
    if (m_annotation != MoveAnnotation::None && m_annotation_square.size() == 2) {
        auto [arow, acol] = algebraic_to_logical(m_annotation_square);
        if (arow >= 0 && arow < 8 && acol >= 0 && acol < 8) {
            const auto icon_it = m_annotation_icons.find(m_annotation);
            if (icon_it != m_annotation_icons.end() && icon_it->second) {
                const auto& surface = icon_it->second;
                auto [vr, vc] = visual_to_logical(arow, acol);
                const double badge_size = sq_w * 0.36;
                const double bx = std::min((vc + 1) * sq_w - badge_size * 0.85,
                                           8.0 * sq_w - badge_size);
                const double by = std::max(vr * sq_h - badge_size * 0.15, 0.0);
                const double alpha = sliding ? ease : 1.0;

                cr->save();
                cr->set_source_rgba(0.0, 0.0, 0.0, 0.28 * alpha);
                cr->arc(bx + badge_size / 2.0, by + badge_size / 2.0 + sq_h * 0.02,
                        badge_size * 0.48, 0.0, 2.0 * M_PI);
                cr->fill();

                const double scale = badge_size / std::max(surface->get_width(), surface->get_height());
                const double draw_x = bx + (badge_size - surface->get_width() * scale) / 2.0;
                const double draw_y = by + (badge_size - surface->get_height() * scale) / 2.0;
                cr->translate(draw_x, draw_y);
                cr->scale(scale, scale);
                cr->set_source(surface, 0.0, 0.0);
                cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_BILINEAR);
                if (alpha >= 1.0) cr->paint();
                else cr->paint_with_alpha(alpha);
                cr->restore();
            }
        }
    }

    cr->restore();
}

double ChessboardWidget::draw_clock_badge(const Cairo::RefPtr<Cairo::Context>& cr,
                                          const std::string& clock_text, const std::string& spent_text,
                                          bool active, double board_left, double y_top) const {
    if (clock_text.empty() && spent_text.empty()) return board_left;

    cr->save();
    double cursor_x = board_left;
    const double pill_h = 16.0;
    const double pill_y = y_top + (kCapturedIconSize - pill_h) / 2.0;

    if (!clock_text.empty()) {
        cr->select_font_face("Monospace", Cairo::ToyFontFace::Slant::NORMAL,
                             Cairo::ToyFontFace::Weight::BOLD);
        cr->set_font_size(11.0);
        Cairo::TextExtents ext{};
        cr->get_text_extents(clock_text, ext);

        const double pad_x = 5.0;
        const double pill_w = ext.width + 2.0 * pad_x;
        const double r = 3.5;

        // Rounded rectangle pill
        cr->begin_new_sub_path();
        cr->arc(cursor_x + pill_w - r, pill_y + r, r, -M_PI / 2.0, 0.0);
        cr->arc(cursor_x + pill_w - r, pill_y + pill_h - r, r, 0.0, M_PI / 2.0);
        cr->arc(cursor_x + r, pill_y + pill_h - r, r, M_PI / 2.0, M_PI);
        cr->arc(cursor_x + r, pill_y + r, r, M_PI, 1.5 * M_PI);
        cr->close_path();

        if (active) {
            cr->set_source_rgb(0.18, 0.18, 0.18);
            cr->fill();
            cr->set_source_rgb(1.0, 1.0, 1.0);
        } else {
            cr->set_source_rgb(0.93, 0.93, 0.93);
            cr->fill_preserve();
            cr->set_source_rgba(0.0, 0.0, 0.0, 0.18);
            cr->set_line_width(1.0);
            cr->stroke();
            cr->set_source_rgb(0.22, 0.22, 0.22);
        }

        const double text_x = cursor_x + pad_x - ext.x_bearing;
        const double text_y = pill_y + (pill_h - ext.height) / 2.0 - ext.y_bearing;
        cr->move_to(text_x, text_y);
        cr->show_text(clock_text);
        cursor_x += pill_w;
    }

    if (!spent_text.empty()) {
        if (!clock_text.empty()) cursor_x += 5.0;
        cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL,
                             Cairo::ToyFontFace::Weight::NORMAL);
        cr->set_font_size(10.5);
        Cairo::TextExtents ext{};
        cr->get_text_extents(spent_text, ext);
        const double text_y = pill_y + (pill_h - ext.height) / 2.0 - ext.y_bearing;
        cr->set_source_rgb(0.45, 0.45, 0.45);
        cr->move_to(cursor_x - ext.x_bearing, text_y);
        cr->show_text(spent_text);
        cursor_x += ext.width;
    }

    cr->restore();
    return cursor_x + 6.0;
}

void ChessboardWidget::draw_captured_row(const Cairo::RefPtr<Cairo::Context>& cr,
                                         const std::vector<std::string>& pieces, int lead,
                                         double board_left, double board_right, double y_top) {
    if (pieces.empty() && lead <= 0) return;

    // The lead is the only text in the row, and it always sits at its right end, past the pieces.
    std::string badge;
    Cairo::TextExtents badge_extents{};
    if (lead > 0) {
        badge = "+" + std::to_string(lead);
        cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL,
                             Cairo::ToyFontFace::Weight::BOLD);
        cr->set_font_size(11.0);
        cr->get_text_extents(badge, badge_extents);
    }

    const double row_width = pieces.size() * kCapturedIconSize +
                             (badge.empty() ? 0.0 : kCapturedBadgeGap + badge_extents.width);

    cr->save();
    // Right-aligned to the board, so the row reads outwards from it the way lichess's player bar
    // does. A row longer than the board is clipped at the board's left edge, never over the margin.
    cr->rectangle(board_left, y_top - 2.0, board_right - board_left, kCapturedIconSize + 4.0);
    cr->clip();

    // Every surface is 64 px; each one is painted at icon size, and the shadow a fraction of a
    // pixel down and to the right of it.
    const auto paint_at = [&cr, y_top](double x, const Cairo::RefPtr<Cairo::ImageSurface>& surface,
                                       double dx, double dy, double alpha) {
        cr->save();
        cr->translate(x + dx, y_top + dy);
        const double scale = kCapturedIconSize / surface->get_width();
        cr->scale(scale, scale);
        cr->set_source(surface, 0.0, 0.0);
        if (alpha >= 1.0) cr->paint();
        else cr->paint_with_alpha(alpha);
        cr->restore();
    };

    double x = board_right - row_width;
    for (const auto& code : pieces) {
        const auto piece = m_captured_pieces.find(code);
        if (piece == m_captured_pieces.end()) {
            x += kCapturedIconSize;
            continue;
        }
        const auto shadow = m_captured_shadows.find(code);
        if (shadow != m_captured_shadows.end()) paint_at(x, shadow->second, 0.5, 0.6, 0.35);
        paint_at(x, piece->second, 0.0, 0.0, 1.0);
        x += kCapturedIconSize;
    }

    if (!badge.empty()) {
        const double baseline =
            y_top + (kCapturedIconSize - badge_extents.height) / 2.0 - badge_extents.y_bearing;
        cr->set_source_rgb(0.27, 0.27, 0.27);
        cr->move_to(x + kCapturedBadgeGap, baseline);
        cr->show_text(badge);
    }
    cr->restore();
}

void ChessboardWidget::draw_coordinates(const Cairo::RefPtr<Cairo::Context>& cr,
                                        double sq_w, double sq_h) const {
    // A dark grey on the light squares and a light one on the dark squares: a single mid grey would
    // wash out against one of the two wood tones, while a pair stays legible and still quiet.
    const auto set_grey = [&cr](bool dark_square) {
        if (dark_square) cr->set_source_rgba(0.95, 0.95, 0.95, 0.50);
        else cr->set_source_rgba(0.30, 0.30, 0.30, 0.55);
    };

    cr->save();
    cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL,
                         Cairo::ToyFontFace::Weight::BOLD);
    cr->set_font_size(sq_h * 0.19);
    const double inset = sq_h * 0.06;

    // The bottom rank and the left file are the board as it is displayed, so a flip moves the labels
    // with the squares they name and reverses the letters and numbers.
    for (int vc = 0; vc < 8; ++vc) {
        const std::string letter(1, static_cast<char>('a' + (m_is_flipped ? 7 - vc : vc)));
        const auto [row, col] = visual_to_logical(7, vc);
        Cairo::TextExtents ext;
        cr->get_text_extents(letter, ext);
        set_grey((row + col) % 2 == 1);
        cr->move_to((vc + 1) * sq_w - inset - ext.width,
                    8 * sq_h - inset - (ext.y_bearing + ext.height));
        cr->show_text(letter);
    }
    for (int vr = 0; vr < 8; ++vr) {
        const std::string number = std::to_string(m_is_flipped ? vr + 1 : 8 - vr);
        const auto [row, col] = visual_to_logical(vr, 0);
        Cairo::TextExtents ext;
        cr->get_text_extents(number, ext);
        set_grey((row + col) % 2 == 1);
        cr->move_to(inset, vr * sq_h + inset - ext.y_bearing);
        cr->show_text(number);
    }
    cr->restore();
}
