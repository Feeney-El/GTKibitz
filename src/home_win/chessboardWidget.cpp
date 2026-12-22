#define _USE_MATH_DEFINES
#include "chessboardWidget.h"
#include "castling.h"       // rook squares of a castling move
#include "chess_logic_rs.h" // Rust FFI bindings
#include "color_utils.h"
#include "src/config/app_config.h"
#include "src/sound/sound_player.h"

#include <gtk/gtk.h>
#include <cairomm/surface.h>
#include <gdkmm/memorytexture.h>
#include <gdkmm/pixbuf.h>
#include <gdkmm/surface.h>
#include <gdkmm/texture.h>
#include <glibmm/bytes.h>
#include <glibmm/main.h>
#include <gtkmm/gesturedrag.h>
#include <gtkmm/native.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <iostream>
#include <sstream>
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
constexpr double kStripLogicalHeight = 20.0;
constexpr double kStripPadTop = 3.0;
// Captured pieces stay character-sized, as on lichess, and hug the board's top and bottom edges.
constexpr double kCapturedIconSize = 14.0;
constexpr double kCapturedBadgeGap = 5.0;
constexpr double kCapturedEdgeGap = 4.0;
// The row stops about one character short of the board's right edge: a bold badge's ink reaches past
// its advance, and right at the edge the last digit of `+12` was cut in half.
constexpr double kCapturedRightMargin = 8.0;

// Piece SVGs are rasterized once at 256 px into memory surfaces, then downscaled to the exact
// device-pixel square size on resize/DPI change so pieces stay razor-sharp even on HiDPI screens
// without re-parsing SVGs during window resize.
constexpr int kPieceSourceSize = 256;
constexpr int kIconSourceSize = 64;

constexpr double kMoveAnimDurationSec = 0.20;
// Frame-rate-independent exponential smoothing rate matching ~0.2 per 16 ms frame (~160 ms settle).
constexpr double kEvalEaseRate = 14.0;

// The position both a new board and the captured rows start from.
constexpr const char* kStartFen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

// The piece set the app ships with, and what an unusable choice in config.json falls back to.
constexpr const char* kFallbackPieceSet = "fresca";

constexpr std::array<const char*, 12> kPieceNames = {
    "wP", "wR", "wN", "wB", "wQ", "wK",
    "bP", "bR", "bN", "bB", "bQ", "bK",
};

// Zero-copy bridge from a Cairo::ImageSurface to a Gdk::MemoryTexture. The GBytes holds a
// reference to the underlying cairo_surface_t until GSK releases the texture.
Glib::RefPtr<Gdk::Texture> surface_to_texture(const Cairo::RefPtr<Cairo::ImageSurface>& surface,
                                              bool opaque = false) {
    if (!surface) return {};
    surface->flush();
    const int w = surface->get_width();
    const int h = surface->get_height();
    const int stride = surface->get_stride();
    if (w <= 0 || h <= 0 || stride <= 0) return {};

    cairo_surface_t* raw = cairo_surface_reference(surface->cobj());
    GBytes* gbytes = g_bytes_new_with_free_func(
        surface->get_data(),
        static_cast<gsize>(stride) * static_cast<gsize>(h),
        reinterpret_cast<GDestroyNotify>(cairo_surface_destroy),
        raw);
    auto bytes = Glib::wrap(gbytes, false);

#if G_BYTE_ORDER == G_LITTLE_ENDIAN
#if GTK_CHECK_VERSION(4, 14, 0)
    const auto format = opaque ? Gdk::MemoryTexture::Format::B8G8R8X8
                               : Gdk::MemoryTexture::Format::B8G8R8A8_PREMULTIPLIED;
#else
    (void)opaque;
    const auto format = Gdk::MemoryTexture::Format::B8G8R8A8_PREMULTIPLIED;
#endif
#else
#if GTK_CHECK_VERSION(4, 14, 0)
    const auto format = opaque ? Gdk::MemoryTexture::Format::X8R8G8B8
                               : Gdk::MemoryTexture::Format::A8R8G8B8_PREMULTIPLIED;
#else
    (void)opaque;
    const auto format = Gdk::MemoryTexture::Format::A8R8G8B8_PREMULTIPLIED;
#endif
#endif
    return Gdk::MemoryTexture::create(w, h, format, bytes, static_cast<gsize>(stride));
}

void append_texture_exact(const Glib::RefPtr<Gtk::Snapshot>& snapshot,
                          const Glib::RefPtr<Gdk::Texture>& texture,
                          float x, float y, float w, float h) {
    if (!texture || w <= 0.0f || h <= 0.0f) return;
    const graphene_rect_t bounds = GRAPHENE_RECT_INIT(x, y, w, h);
    gtk_snapshot_append_texture(snapshot->gobj(), texture->gobj(), &bounds);
}

void append_texture_linear(const Glib::RefPtr<Gtk::Snapshot>& snapshot,
                           const Glib::RefPtr<Gdk::Texture>& texture,
                           float x, float y, float w, float h) {
    if (!texture || w <= 0.0f || h <= 0.0f) return;
    const graphene_rect_t bounds = GRAPHENE_RECT_INIT(x, y, w, h);
#if GTK_CHECK_VERSION(4, 10, 0)
    gtk_snapshot_append_scaled_texture(snapshot->gobj(), texture->gobj(),
                                       GSK_SCALING_FILTER_LINEAR, &bounds);
#else
    gtk_snapshot_append_texture(snapshot->gobj(), texture->gobj(), &bounds);
#endif
}

void append_color_rect(const Glib::RefPtr<Gtk::Snapshot>& snapshot,
                       float r, float g, float b, float a,
                       float x, float y, float w, float h) {
    if (w <= 0.0f || h <= 0.0f) return;
    const GdkRGBA rgba{r, g, b, a};
    const graphene_rect_t bounds = GRAPHENE_RECT_INIT(x, y, w, h);
    gtk_snapshot_append_color(snapshot->gobj(), &rgba, &bounds);
}

// One piece SVG/PNG rasterized at `size` px. Empty when it will not load, which is reported here.
Cairo::RefPtr<Cairo::ImageSurface> load_piece_surface(const std::string& path,
                                                      int size = kIconSourceSize) {
    try {
        auto pixbuf = Gdk::Pixbuf::create_from_file(path, size, size, true);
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
                                                       const std::string& name,
                                                       int size) {
    for (const char* extension : {".svg", ".png"}) {
        const std::string path = directory + name + extension;
        if (!g_file_test(path.c_str(), G_FILE_TEST_EXISTS)) continue;
        if (auto surface = load_piece_surface(path, size)) return surface;
    }
    return {};
}

// Process-wide cache of decoded board, piece, captured-piece, and annotation surfaces so Play and
// Analyze share one decoded copy, and captured/annotation icons are only loaded when first drawn.
struct BoardAssetCache {
    Cairo::RefPtr<Cairo::ImageSurface> board;
    bool board_attempted = false;

    std::map<std::string, std::array<Cairo::RefPtr<Cairo::ImageSurface>, 12>> piece_sets;

    bool captured_loaded = false;
    std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> captured_pieces;
    std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> captured_shadows;

    bool annotations_loaded = false;
    std::map<MoveAnnotation, Cairo::RefPtr<Cairo::ImageSurface>> annotation_icons;

    static BoardAssetCache& instance() {
        static BoardAssetCache cache;
        return cache;
    }

    Cairo::RefPtr<Cairo::ImageSurface> board_surface() {
        if (!board_attempted) {
            board_attempted = true;
            try {
                board = Cairo::ImageSurface::create_from_png("static/board/wood4.png");
            } catch (const Glib::Error& ex) {
                std::cerr << "Failed to load board background: " << ex.what() << std::endl;
            }
        }
        return board;
    }

    const std::array<Cairo::RefPtr<Cairo::ImageSurface>, 12>& pieces_for(
        const std::string& requested_set, std::string& resolved_set) {
        auto load_set = [](const std::string& set) {
            std::array<Cairo::RefPtr<Cairo::ImageSurface>, 12> pieces;
            size_t loaded = 0;
            const std::string directory = "static/piece/" + set + "/";
            for (size_t i = 0; i < 12; ++i) {
                if (auto surface = load_piece_from_set(directory, kPieceNames[i], kPieceSourceSize)) {
                    pieces[i] = std::move(surface);
                    ++loaded;
                }
            }
            return std::make_pair(std::move(pieces), loaded);
        };

        if (auto it = piece_sets.find(requested_set); it != piece_sets.end()) {
            resolved_set = requested_set;
            return it->second;
        }

        auto [pieces, loaded] = load_set(requested_set);
        if (loaded == 12 || requested_set == kFallbackPieceSet) {
            resolved_set = requested_set;
            return piece_sets.emplace(requested_set, std::move(pieces)).first->second;
        }

        std::cerr << "Piece set '" << requested_set << "' is incomplete; using "
                  << kFallbackPieceSet << "." << std::endl;
        resolved_set = kFallbackPieceSet;
        if (auto it = piece_sets.find(kFallbackPieceSet); it != piece_sets.end()) {
            return it->second;
        }
        auto [fallback_pieces, fallback_loaded] = load_set(kFallbackPieceSet);
        (void)fallback_loaded;
        return piece_sets.emplace(kFallbackPieceSet, std::move(fallback_pieces)).first->second;
    }

    void ensure_captured_loaded() {
        if (captured_loaded) return;
        captured_loaded = true;
        for (const char* piece_name : kPieceNames) {
            auto surface = load_piece_surface(
                std::string("static/piece/companion/") + piece_name + ".svg", kIconSourceSize);
            if (!surface) continue;
            captured_pieces[piece_name] = surface;

            // The companion white pieces are white-filled, so at icon size they would vanish on
            // the light board and window backgrounds. A black silhouette drawn under each one
            // gives them the edge lichess's captured pieces have.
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
            captured_shadows[piece_name] = shadow;
        }
    }

    const std::map<MoveAnnotation, Cairo::RefPtr<Cairo::ImageSurface>>& annotation_icons_map() {
        if (!annotations_loaded) {
            annotations_loaded = true;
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
                if (auto surface = load_piece_surface(path, kIconSourceSize);
                    surface && surface->get_width() > 0 && surface->get_height() > 0) {
                    annotation_icons[ann] = surface;
                }
            }
        }
        return annotation_icons;
    }
};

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
} // namespace

ChessboardWidget::PieceId ChessboardWidget::piece_id_from_code(const std::string& code) {
    if (code.size() != 2) return PieceNone;
    const bool white = (code[0] == 'w' || code[0] == 'W');
    const bool black = (code[0] == 'b' || code[0] == 'B');
    if (!white && !black) return PieceNone;
    const int base = white ? 0 : 6;
    switch (std::toupper(static_cast<unsigned char>(code[1]))) {
    case 'P': return static_cast<PieceId>(base + 0);
    case 'R': return static_cast<PieceId>(base + 1);
    case 'N': return static_cast<PieceId>(base + 2);
    case 'B': return static_cast<PieceId>(base + 3);
    case 'Q': return static_cast<PieceId>(base + 4);
    case 'K': return static_cast<PieceId>(base + 5);
    default: return PieceNone;
    }
}

ChessboardWidget::ChessboardWidget() {
    for (auto& row : m_board_pieces) {
        for (auto& cell : row) cell = PieceNone;
    }

    set_hexpand(true);
    set_vexpand(true);
    set_size_request(300, 300);

    // 1. Load Board Surface (shared across board widgets)
    m_board_surface = BoardAssetCache::instance().board_surface();

    // 2. Load 256x256 Crisp SVG Piece Sources (shared); captured & annotation icons load lazily
    m_piece_set = AppConfig::instance().piece_set();
    load_pieces();
    SoundPlayer::instance().warmup();
    // Setup > Appearance writes the choice to AppConfig; every open board picks it up from here.
    m_piece_set_connection = AppConfig::instance().signal_piece_set_changed().connect(
        sigc::mem_fun(*this, &ChessboardWidget::on_piece_set_changed));

    // 3. Set Default Starting Position — and the baseline the captured-piece rows count from
    m_material_baseline = kStartFen;
    set_fen(m_material_baseline);

    // 4. Setup Mouse Gestures: left press/drag selects & moves pieces; right drag draws thinking arrows.
    auto drag_gesture = Gtk::GestureDrag::create();
    drag_gesture->set_button(GDK_BUTTON_PRIMARY);
    drag_gesture->signal_drag_begin().connect(sigc::mem_fun(*this, &ChessboardWidget::on_drag_begin));
    drag_gesture->signal_drag_update().connect(sigc::mem_fun(*this, &ChessboardWidget::on_drag_update));
    drag_gesture->signal_drag_end().connect(sigc::mem_fun(*this, &ChessboardWidget::on_drag_end));
    drag_gesture->signal_cancel().connect(sigc::mem_fun(*this, &ChessboardWidget::on_drag_cancel));
    add_controller(drag_gesture);

    m_right_drag_gesture = Gtk::GestureDrag::create();
    m_right_drag_gesture->set_button(GDK_BUTTON_SECONDARY);
    m_right_drag_gesture->signal_drag_begin().connect(
        sigc::mem_fun(*this, &ChessboardWidget::on_right_drag_begin));
    m_right_drag_gesture->signal_drag_update().connect(
        sigc::mem_fun(*this, &ChessboardWidget::on_right_drag_update));
    m_right_drag_gesture->signal_drag_end().connect(
        sigc::mem_fun(*this, &ChessboardWidget::on_right_drag_end));
    m_right_drag_gesture->signal_cancel().connect(
        sigc::mem_fun(*this, &ChessboardWidget::on_right_drag_cancel));
    add_controller(m_right_drag_gesture);
}

ChessboardWidget::~ChessboardWidget() {
    m_piece_set_connection.disconnect();
    cancel_animation();
    if (m_eval_tick_id != 0) {
        remove_tick_callback(m_eval_tick_id);
        m_eval_tick_id = 0;
    }
}

void ChessboardWidget::load_pieces() {
    std::string resolved;
    m_piece_sources = BoardAssetCache::instance().pieces_for(m_piece_set, resolved);
    m_piece_set = std::move(resolved);
    m_pieces_dirty = true;
    if (!m_arrows.empty()) m_arrows_dirty = true;
}

void ChessboardWidget::set_move_annotation(const std::string& dest_square, MoveAnnotation annotation) {
    if (m_annotation_square == dest_square && m_annotation == annotation) return;
    if (m_annotation != annotation) m_annotation_dirty = true;
    m_annotation_square = dest_square;
    m_annotation = annotation;
    queue_draw();
}

void ChessboardWidget::clear_move_annotation() {
    if (m_annotation == MoveAnnotation::None && m_annotation_square.empty()) return;
    m_annotation_square.clear();
    m_annotation = MoveAnnotation::None;
    m_annotation_dirty = true;
    m_annotation_texture.reset();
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

void ChessboardWidget::update_captured_pieces() {
    std::vector<std::string> by_white;
    std::vector<std::string> by_black;
    int lead = 0;
    captured_pieces(m_material_baseline, m_fen, by_white, by_black, lead);
    if (by_white != m_captured_by_white || by_black != m_captured_by_black || lead != m_material_lead) {
        m_captured_by_white = std::move(by_white);
        m_captured_by_black = std::move(by_black);
        m_material_lead = lead;
        m_strips_dirty = true;
    }
}

void ChessboardWidget::set_last_move(const std::string& uci_move) {
    if (m_explicit_last_move == uci_move) return;
    m_explicit_last_move = uci_move;
    update_last_move_squares();
    queue_draw();
}

void ChessboardWidget::update_last_move_squares() {
    m_last_move_squares.clear();
    const std::string& last = !m_uci_move_list.empty() ? m_uci_move_list.back() : m_explicit_last_move;
    if (last.length() < 4) return;

    auto [fr, fc] = algebraic_to_logical(last.substr(0, 2));
    auto [tr, tc] = algebraic_to_logical(last.substr(2, 2));
    if (fr >= 0 && fr < 8 && fc >= 0 && fc < 8) m_last_move_squares.push_back({fr, fc});
    if (tr >= 0 && tr < 8 && tc >= 0 && tc < 8) {
        m_last_move_squares.push_back({tr, tc});
        if (auto rook = castling_rook_squares(m_board_state[tr][tc], {fr, fc}, {tr, tc})) {
            m_last_move_squares.push_back(rook->from);
            m_last_move_squares.push_back(rook->to);
        }
    }
}

void ChessboardWidget::update_legal_targets() {
    m_legal_targets.clear();
    m_legal_targets.reserve(m_valid_destinations.size());
    for (const auto& dest : m_valid_destinations) {
        auto [dr, dc] = algebraic_to_logical(dest);
        if (dr < 0 || dr > 7 || dc < 0 || dc > 7) continue;
        // Deduplicate promotion targets (same destination square with q/r/b/n suffix).
        bool duplicate = false;
        for (const auto& existing : m_legal_targets) {
            if (existing.row == dr && existing.col == dc) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        const bool is_capture = m_board_pieces[dr][dc] != PieceNone;
        m_legal_targets.push_back(LegalTarget{dr, dc, is_capture});
    }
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
    m_strips_dirty = true;
    queue_draw();
}

void ChessboardWidget::clear_clock_display() {
    set_clock_display({}, {}, {}, {}, true);
}

bool ChessboardWidget::set_fen(const std::string& fen, bool keep_evaluation, bool animate) {
    // Validate and decode in one Rust FFI call: the Rust side aborts on an unreadable FEN.
    std::string decoded[8][8];
    if (!decode_fen_board(fen, decoded)) {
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
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            m_board_state[r][c] = std::move(decoded[r][c]);
            m_board_pieces[r][c] = piece_id_from_code(m_board_state[r][c]);
        }
    }
    update_captured_pieces();
    clear_selection();
    clear_user_arrows();
    // A new position has no last move: drop the previous one's highlight.
    m_uci_move_list.clear();
    m_explicit_last_move.clear();
    update_last_move_squares();
    if (!m_arrows.empty()) m_arrows_dirty = true;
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
    const double src_w = m_board_surface->get_width();
    const double src_h = m_board_surface->get_height();

    // The strips above and below the board hold the captured pieces, and the evaluation label when
    // the bar is shown, so they are always part of the layout.
    const double raw_scaled = std::max(0.0, std::min((width - reserved) / src_w,
                                                     (height - 2.0 * kBoardEdgeStrip) / src_h));
    if (raw_scaled <= 0.0) {
        scaled = 0.0;
        offset_x = 0.0;
        offset_y = 0.0;
        return;
    }

    // Snap each square to an exact integer device-pixel size and snap the board origin to exact
    // device pixels. Every static texture (board, 32 pieces, legal dots, arrows) then maps 1:1 to
    // device pixels — crisper on GPU and avoiding costly per-pixel resampling in Cairo fallback.
    const double tex_scale = surface_scale();
    const double sq_dev = std::max(1.0, std::floor((src_w * raw_scaled * tex_scale) / 8.0));
    const double snapped_board_w = (sq_dev * 8.0) / tex_scale;
    scaled = snapped_board_w / src_w;

    const double raw_ox = (width - (src_w * scaled + reserved)) / 2.0;
    const double raw_oy = (height - src_h * scaled) / 2.0;
    offset_x = std::floor(raw_ox * tex_scale) / tex_scale;
    offset_y = std::floor(raw_oy * tex_scale) / tex_scale;
}

void ChessboardWidget::set_evaluation_bar_visible(bool visible) {
    if (m_eval_bar_visible == visible) return;
    m_eval_bar_visible = visible;
    queue_draw();
}

void ChessboardWidget::set_evaluation(int white_centipawns, bool mate, int mate_moves) {
    const bool label_changed = !m_has_evaluation || m_evaluation != white_centipawns ||
                               m_eval_mate != mate || m_eval_mate_moves != mate_moves;
    if (!label_changed) return;

    m_evaluation = white_centipawns;
    m_eval_mate = mate;
    m_eval_mate_moves = mate_moves;
    m_has_evaluation = true;
    m_eval_label_dirty = true;

    if (!get_mapped()) {
        m_shown_evaluation = m_evaluation;
    } else if (m_eval_tick_id == 0) {
        m_eval_last_us = 0;
        m_eval_tick_id = add_tick_callback(
            sigc::mem_fun(*this, &ChessboardWidget::on_eval_animate_tick));
    }
    queue_draw();
}

void ChessboardWidget::set_arrows(const std::vector<BoardArrow>& arrows) {
    if (m_arrows == arrows) return;
    m_arrows = arrows;
    m_arrows_dirty = true;
    if (m_arrows.empty()) m_arrows_texture.reset();
    queue_draw();
}

void ChessboardWidget::set_arrow(const std::string& uci_move, const std::string& color) {
    set_arrows({BoardArrow{uci_move, color}});
}

void ChessboardWidget::clear_arrow() {
    if (m_arrows.empty()) return;
    m_arrows.clear();
    m_arrows_dirty = true;
    m_arrows_texture.reset();
    queue_draw();
}

void ChessboardWidget::clear_user_arrows() {
    const bool had_any = !m_user_arrows.empty() || m_right_dragging;
    m_user_arrows.clear();
    m_right_dragging = false;
    m_right_from_row = -1;
    m_right_from_col = -1;
    m_right_to_row = -1;
    m_right_to_col = -1;
    if (!had_any) return;
    m_user_arrows_dirty = true;
    m_user_arrows_texture.reset();
    queue_draw();
}

void ChessboardWidget::set_arrow_order(bool enabled) {
    if (m_arrow_order == enabled) return;
    m_arrow_order = enabled;
    m_user_arrows_dirty = true;
    m_user_arrows_texture.reset();
    queue_draw();
}

void ChessboardWidget::clear_evaluation() {
    if (m_eval_tick_id != 0) {
        remove_tick_callback(m_eval_tick_id);
        m_eval_tick_id = 0;
    }
    m_eval_last_us = 0;
    const bool changed = m_has_evaluation || m_evaluation != 0 || m_eval_mate || m_shown_evaluation != 0.0;
    m_evaluation = 0;
    m_eval_mate = false;
    m_eval_mate_moves = 0;
    m_shown_evaluation = 0.0;
    m_has_evaluation = false;
    m_eval_label_dirty = true;
    m_eval_label_texture.reset();
    if (changed) queue_draw();
}

bool ChessboardWidget::on_eval_animate_tick(const Glib::RefPtr<Gdk::FrameClock>& frame_clock) {
    const gint64 now_us = frame_clock ? frame_clock->get_frame_time() : 0;
    double dt = 1.0 / 60.0;
    if (m_eval_last_us > 0 && now_us > m_eval_last_us) {
        dt = std::clamp((now_us - m_eval_last_us) / 1e6, 0.0, 0.05);
    }
    m_eval_last_us = now_us;

    const double diff = m_evaluation - m_shown_evaluation;
    if (std::abs(diff) < 0.5) {
        m_shown_evaluation = m_evaluation;
        m_eval_tick_id = 0;
        queue_draw();
        return false;
    }
    const double factor = 1.0 - std::exp(-dt * kEvalEaseRate);
    m_shown_evaluation += diff * factor;
    queue_draw();
    return true;
}

void ChessboardWidget::flip_board() {
    m_is_flipped = !m_is_flipped;
    clear_selection();
    m_coords_dirty = true;
    m_strips_dirty = true;
    if (!m_arrows.empty()) m_arrows_dirty = true;
    if (!m_user_arrows.empty() || m_right_dragging) m_user_arrows_dirty = true;
    queue_draw();
}

void ChessboardWidget::set_input_enabled(bool enabled) {
    if (m_input_enabled == enabled) return;
    m_input_enabled = enabled;
    if (!enabled) clear_selection();
    queue_draw();
}

void ChessboardWidget::clear_selection() {
    m_select_col = -1;
    m_select_row = -1;
    m_valid_destinations.clear();
    m_legal_targets.clear();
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
        m_explicit_last_move.clear();
        // The evaluation is kept: the bar glides from the last score to the next one when it arrives.

        update_board_from_fen();
        update_last_move_squares();
        clear_selection();
        clear_user_arrows();
        if (!m_arrows.empty()) m_arrows_dirty = true;

        // A click lands with the piece, so it goes before the glide starts rather than with it.
        SoundPlayer::instance().play_move(captured, check_state == 1, check_state == 2);

        // Start the animation: the moving piece, plus the rook when castling
        const PieceId moving_id = piece_id_from_code(moving_piece);
        if (animate && moving_id != PieceNone) {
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
                    const PieceId rook_id = piece_id_from_code(rook_piece);
                    if (rook_id == PieceWR || rook_id == PieceBR) {
                        auto [rook_from_vrow, rook_from_vcol] = visual_to_logical(rook->from.first, rook->from.second);
                        auto [rook_to_vrow, rook_to_vcol]     = visual_to_logical(rook->to.first, rook->to.second);
                        m_anim_pieces.push_back({rook_id, rook_from_vrow, rook_from_vcol,
                                                 rook_to_vrow, rook_to_vcol});
                    }
                }

                m_anim_pieces.push_back({moving_id, from_vrow, from_vcol, to_vrow, to_vcol});
                start_animation();
            }
        }

        queue_draw();
        return true;
    }
    return false;
}

bool ChessboardWidget::undo_move() {
    if (m_uci_move_list.empty()) return false;

    // Rebuild from the position the history began at. The move list is copied first, so a
    // rejected replay leaves the board exactly as it was.
    std::vector<std::string> remaining = m_uci_move_list;
    remaining.pop_back();
    std::string fen = m_start_fen;
    std::vector<char> next_fen_buffer(256, 0);
    for (const auto& move : remaining) {
        std::fill(next_fen_buffer.begin(), next_fen_buffer.end(), '\0');
        if (play_move_and_get_fen(fen.c_str(), move.c_str(), next_fen_buffer.data(),
                                  next_fen_buffer.size()) != 0) {
            return false;
        }
        fen = std::string(next_fen_buffer.data());
    }

    cancel_animation();
    m_uci_move_list = std::move(remaining);
    m_explicit_last_move.clear();
    m_fen = std::move(fen);
    update_board_from_fen();
    update_last_move_squares();
    clear_selection();
    clear_user_arrows();
    if (!m_arrows.empty()) m_arrows_dirty = true;
    queue_draw();
    return true;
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
            m_board_pieces[r][c] = PieceNone;
        }
    }
    decode_fen_board(m_fen, m_board_state);
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            m_board_pieces[r][c] = piece_id_from_code(m_board_state[r][c]);
        }
    }
    // Every position change — a move, a loaded FEN, a jumped-to ply — goes through here, so the
    // captured rows can never describe a position other than the one on the board.
    update_captured_pieces();
}

// Mirrors chessground's computePlan (src/anim.ts): pieces that stand on the same square in
// both positions do not move; a piece that vanished is paired with the nearest new piece of
// the same kind, so that pair slides; vanished pieces left unpaired fade out, and new pieces
// with no partner (a promotion's queen, say) simply appear.
void ChessboardWidget::plan_position_animation(const std::string (&old_state)[8][8]) {
    struct Placed {
        PieceId id;
        int row;
        int col;
    };
    std::vector<Placed> vanished;
    std::vector<Placed> appeared;

    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            const PieceId before = piece_id_from_code(old_state[r][c]);
            const PieceId after  = m_board_pieces[r][c];
            const bool had = before != PieceNone;
            const bool has = after != PieceNone;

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
            if (paired[i] || vanished[i].id != fresh.id) continue;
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
        m_anim_pieces.push_back({fresh.id, from_vrow, from_vcol, to_vrow, to_vcol});
    }

    for (size_t i = 0; i < vanished.size(); ++i) {
        if (paired[i]) continue;
        auto [vrow, vcol] = visual_to_logical(vanished[i].row, vanished[i].col);
        m_anim_fadings.push_back({vanished[i].id, vrow, vcol});
    }

    // A castle relocates the king and the rook together; the king is drawn last so it
    // passes over the rook where their paths cross near the d/f file.
    std::stable_partition(m_anim_pieces.begin(), m_anim_pieces.end(),
        [](const AnimatedPiece& piece) {
            return piece.id != PieceWK && piece.id != PieceBK;
        });
}

void ChessboardWidget::start_animation() {
    if (m_anim_pieces.empty() && m_anim_fadings.empty()) return;
    if (!get_mapped()) {
        m_anim_pieces.clear();
        m_anim_fadings.clear();
        return;
    }

    m_anim_progress = 0.0;
    m_animating = true;
    m_anim_start_us = 0;
    m_anim_tick_id = add_tick_callback(
        sigc::mem_fun(*this, &ChessboardWidget::on_animate_tick));
}

void ChessboardWidget::cancel_animation() {
    if (m_anim_tick_id != 0) {
        remove_tick_callback(m_anim_tick_id);
        m_anim_tick_id = 0;
    }
    m_animating = false;
    m_anim_progress = 0.0;
    m_anim_start_us = 0;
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

bool ChessboardWidget::is_legal_destination(int row, int col) const {
    for (const auto& target : m_legal_targets) {
        if (target.row == row && target.col == col) return true;
    }
    return false;
}

void ChessboardWidget::select_square(int row, int col) {
    m_select_row = row;
    m_select_col = col;
    m_valid_destinations = get_valid_moves(m_fen, logical_to_algebraic(row, col));
    update_legal_targets();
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

void ChessboardWidget::on_drag_begin(double x, double y) {
    // Any left press clears user-drawn thinking arrows, matching lichess/chess.com.
    clear_user_arrows();

    m_press_x = x;
    m_press_y = y;
    m_press_row = -1;
    m_press_col = -1;
    m_dragging = false;
    m_press_was_already_selected = false;
    m_press_was_legal_dest = false;
    m_lifted = false;
    m_hover_row = -1;
    m_hover_col = -1;
    if (!m_board_surface || !m_input_enabled) return;

    int row = -1;
    int col = -1;
    if (!square_at(x, y, row, col)) {
        clear_selection();
        queue_draw();
        return;
    }

    // Pressing a legal destination for the already-selected piece (including an enemy capture
    // square) commits the move on release without lifting or selecting that target square.
    if (m_select_row >= 0 && m_select_col >= 0 && is_legal_destination(row, col)) {
        m_press_row = row;
        m_press_col = col;
        m_press_was_legal_dest = true;
        return;
    }

    if (m_board_pieces[row][col] != PieceNone) {
        m_press_row = row;
        m_press_col = col;
        m_press_was_already_selected = (m_select_row == row && m_select_col == col);
        // Select immediately on mouse press so legal-move markers appear right away rather than
        // waiting for mouse release or drag travel.
        if (!m_press_was_already_selected) {
            select_square(row, col);
        }
        m_lifted = true;
        m_drag_x = x;
        m_drag_y = y;
        queue_draw();
        return;
    }

    clear_selection();
    queue_draw();
}

void ChessboardWidget::on_drag_update(double offset_x, double offset_y) {
    if (!m_lifted) return;
    // The pointer drives both the floating piece and the grey drop preview, including movement
    // under the drag threshold where the piece follows the cursor without yet being a drag.
    const double new_x = m_press_x + offset_x;
    const double new_y = m_press_y + offset_y;
    const bool moved = (new_x != m_drag_x || new_y != m_drag_y);
    m_drag_x = new_x;
    m_drag_y = new_y;
    update_hover_square(m_drag_x, m_drag_y);

    if (!m_dragging) {
        if (std::hypot(offset_x, offset_y) < kDragThreshold) {
            if (moved) queue_draw();
            return;
        }
        m_dragging = true;
        queue_draw();
        return;
    }
    if (moved) queue_draw();
}

void ChessboardWidget::on_drag_end(double offset_x, double offset_y) {
    // The lifted piece lands (or goes back) before anything else reads the board, so the draw that
    // follows the release shows the piece on its square and no grey preview.
    m_lifted = false;
    m_hover_row = -1;
    m_hover_col = -1;

    const int from_row = m_press_row;
    const int from_col = m_press_col;
    const bool was_already_selected = m_press_was_already_selected;
    const bool was_legal_dest = m_press_was_legal_dest;
    const bool was_dragging = m_dragging;

    m_dragging = false;
    m_press_was_already_selected = false;
    m_press_was_legal_dest = false;
    m_press_row = -1;
    m_press_col = -1;

    if (!m_board_surface || !m_input_enabled) {
        queue_draw();
        return;
    }

    int row = -1;
    int col = -1;
    const bool on_board = square_at(m_press_x + offset_x, m_press_y + offset_y, row, col);

    if (was_legal_dest) {
        // Complete click-to-move if released on the same legal destination square.
        if (on_board && row == from_row && col == from_col) {
            play_selected_to(from_row, from_col, true);
        }
        queue_draw();
        return;
    }

    if (!was_dragging) {
        // Click without drag: pressing an already-selected piece toggles selection off; pressing
        // a fresh piece already selected it on mousedown, so leave it selected.
        if (was_already_selected && from_row >= 0 && from_col >= 0) {
            clear_selection();
        }
        queue_draw();
        return;
    }

    if (!on_board) {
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
    m_press_was_already_selected = false;
    m_press_was_legal_dest = false;
    m_hover_row = -1;
    m_hover_col = -1;
    m_press_row = -1;
    m_press_col = -1;
    queue_draw();
}

void ChessboardWidget::on_right_drag_begin(double x, double y) {
    m_right_dragging = false;
    m_right_from_row = -1;
    m_right_from_col = -1;
    m_right_to_row = -1;
    m_right_to_col = -1;
    if (!m_board_surface) return;

    int row = -1;
    int col = -1;
    if (!square_at(x, y, row, col)) return;

    m_right_press_x = x;
    m_right_press_y = y;
    m_right_from_row = row;
    m_right_from_col = col;
    m_right_to_row = row;
    m_right_to_col = col;
    m_right_dragging = true;

    m_right_color = "#F59E0B"; // warm amber/orange by default
    if (m_right_drag_gesture) {
        const auto mods = m_right_drag_gesture->get_current_event_state();
        if ((mods & Gdk::ModifierType::SHIFT_MASK) != Gdk::ModifierType::NO_MODIFIER_MASK) {
            m_right_color = "#D93025"; // red
        } else if ((mods & Gdk::ModifierType::CONTROL_MASK) != Gdk::ModifierType::NO_MODIFIER_MASK) {
            m_right_color = "#2E9E5B"; // green
        } else if ((mods & Gdk::ModifierType::ALT_MASK) != Gdk::ModifierType::NO_MODIFIER_MASK) {
            m_right_color = "#1A73E8"; // blue
        }
    }
}

void ChessboardWidget::on_right_drag_update(double offset_x, double offset_y) {
    if (!m_right_dragging) return;
    int row = -1;
    int col = -1;
    if (!square_at(m_right_press_x + offset_x, m_right_press_y + offset_y, row, col)) {
        row = -1;
        col = -1;
    }
    if (row == m_right_to_row && col == m_right_to_col) return;
    m_right_to_row = row;
    m_right_to_col = col;
    m_user_arrows_dirty = true;
    queue_draw();
}

void ChessboardWidget::on_right_drag_end(double offset_x, double offset_y) {
    if (!m_right_dragging) return;
    const int from_row = m_right_from_row;
    const int from_col = m_right_from_col;
    const std::string color = m_right_color;

    int to_row = -1;
    int to_col = -1;
    const bool on_board =
        square_at(m_right_press_x + offset_x, m_right_press_y + offset_y, to_row, to_col);

    m_right_dragging = false;
    m_right_from_row = -1;
    m_right_from_col = -1;
    m_right_to_row = -1;
    m_right_to_col = -1;

    if (on_board && from_row >= 0 && from_col >= 0) {
        auto it = std::find_if(m_user_arrows.begin(), m_user_arrows.end(),
                               [&](const UserArrow& a) {
                                   return a.from_row == from_row && a.from_col == from_col &&
                                          a.to_row == to_row && a.to_col == to_col;
                               });
        if (it != m_user_arrows.end()) {
            if (it->color == color) {
                m_user_arrows.erase(it);
            } else {
                it->color = color;
            }
        } else {
            m_user_arrows.push_back({from_row, from_col, to_row, to_col, color});
        }
    }

    m_user_arrows_dirty = true;
    queue_draw();
}

void ChessboardWidget::on_right_drag_cancel(Gdk::EventSequence* /*sequence*/) {
    if (!m_right_dragging) return;
    m_right_dragging = false;
    m_right_from_row = -1;
    m_right_from_col = -1;
    m_right_to_row = -1;
    m_right_to_col = -1;
    m_user_arrows_dirty = true;
    queue_draw();
}

bool ChessboardWidget::on_animate_tick(const Glib::RefPtr<Gdk::FrameClock>& frame_clock) {
    const gint64 now_us = frame_clock ? frame_clock->get_frame_time() : 0;
    if (m_anim_start_us == 0) {
        m_anim_start_us = now_us;
        m_anim_progress = 0.0;
        queue_draw();
        return true;
    }

    const double elapsed = (now_us - m_anim_start_us) / 1e6;
    m_anim_progress = elapsed / kMoveAnimDurationSec;

    if (m_anim_progress >= 1.0) {
        m_anim_progress = 1.0;
        m_animating = false;
        m_anim_tick_id = 0;
        m_anim_start_us = 0;
        m_anim_pieces.clear();
        m_anim_fadings.clear();
        queue_draw(); // Final clean draw without animation overlay
        return false; // Stop tick callback
    }
    queue_draw();
    return true; // Continue on next display vsync
}

double ChessboardWidget::surface_scale() const {
#if GTK_CHECK_VERSION(4, 12, 0)
    if (auto native = get_native()) {
        if (auto surface = native->get_surface()) {
            const double scale = gdk_surface_get_scale(const_cast<GdkSurface*>(surface->gobj()));
            if (scale > 0.0) return scale;
        }
    }
#endif
    return std::max(1.0, static_cast<double>(get_scale_factor()));
}

void ChessboardWidget::rebuild_board_and_piece_textures(int board_dev_w, int board_dev_h,
                                                        int sq_dev_w, int sq_dev_h) {
    if (m_board_surface) {
#if GTK_CHECK_VERSION(4, 14, 0)
        constexpr auto kBoardFormat = Cairo::Surface::Format::RGB24;
        constexpr bool kOpaqueBoard = true;
#else
        constexpr auto kBoardFormat = Cairo::Surface::Format::ARGB32;
        constexpr bool kOpaqueBoard = false;
#endif
        auto cached = Cairo::ImageSurface::create(kBoardFormat, board_dev_w, board_dev_h);
        auto cr = Cairo::Context::create(cached);
        cr->scale(static_cast<double>(board_dev_w) / m_board_surface->get_width(),
                  static_cast<double>(board_dev_h) / m_board_surface->get_height());
        cr->set_source(m_board_surface, 0.0, 0.0);
        cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_GOOD);
        cr->paint();
        m_board_texture = surface_to_texture(cached, kOpaqueBoard);
    }

    for (size_t i = 0; i < PieceCount; ++i) {
        const auto& src = m_piece_sources[i];
        if (!src) {
            m_piece_textures[i].reset();
            continue;
        }
        auto cached = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, sq_dev_w, sq_dev_h);
        auto cr = Cairo::Context::create(cached);
        cr->scale(static_cast<double>(sq_dev_w) / src->get_width(),
                  static_cast<double>(sq_dev_h) / src->get_height());
        cr->set_source(src, 0.0, 0.0);
        cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_GOOD);
        cr->paint();
        m_piece_textures[i] = surface_to_texture(cached, false);
    }
    m_pieces_dirty = false;
}

void ChessboardWidget::rebuild_legal_textures(int sq_dev_w, int sq_dev_h) {
    // 1. Empty-square destination dot
    {
        auto surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, sq_dev_w, sq_dev_h);
        auto cr = Cairo::Context::create(surf);
        cr->set_source_rgba(0.0, 1.0, 0.0, 0.25);
        cr->arc(sq_dev_w * 0.5, sq_dev_h * 0.5, sq_dev_w * 0.15, 0.0, 2.0 * M_PI);
        cr->fill();
        m_legal_dot_texture = surface_to_texture(surf, false);
    }
    // 2. Capture-square border frame
    {
        auto surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, sq_dev_w, sq_dev_h);
        auto cr = Cairo::Context::create(surf);
        const double line_w = sq_dev_w * 0.08;
        cr->set_line_width(line_w);
        cr->set_source_rgba(1.0, 0.0, 0.0, 0.35);
        cr->rectangle(line_w / 2.0, line_w / 2.0, sq_dev_w - line_w, sq_dev_h - line_w);
        cr->stroke();
        m_legal_capture_texture = surface_to_texture(surf, false);
    }
}

void ChessboardWidget::rebuild_coord_textures(double sq_w, double sq_h, double tex_scale) {
    auto measure_surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, 1, 1);
    auto measure_cr = Cairo::Context::create(measure_surf);
    measure_cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL,
                                 Cairo::ToyFontFace::Weight::BOLD);
    const double font_size = sq_h * 0.19;
    const double inset = sq_h * 0.06;
    constexpr double kPad = 2.0;
    measure_cr->set_font_size(font_size);

    auto make_glyph = [&](const std::string& text, bool dark_square,
                          double anchor_x, double anchor_y) -> CoordGlyph {
        Cairo::TextExtents ext{};
        measure_cr->get_text_extents(text, ext);

        const double ink_left = ext.x_bearing;
        const double ink_top = ext.y_bearing;
        const double w_logical = std::max(1.0, ext.width + 2.0 * kPad);
        const double h_logical = std::max(1.0, ext.height + 2.0 * kPad);
        const int dev_w = std::max(1, static_cast<int>(std::ceil(w_logical * tex_scale)));
        const int dev_h = std::max(1, static_cast<int>(std::ceil(h_logical * tex_scale)));

        auto surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, dev_w, dev_h);
        auto cr = Cairo::Context::create(surf);
        cr->scale(tex_scale, tex_scale);
        cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL,
                             Cairo::ToyFontFace::Weight::BOLD);
        cr->set_font_size(font_size);
        if (dark_square) cr->set_source_rgba(0.95, 0.95, 0.95, 0.50);
        else cr->set_source_rgba(0.30, 0.30, 0.30, 0.55);
        cr->move_to(kPad - ink_left, kPad - ink_top);
        cr->show_text(text);

        CoordGlyph g;
        g.texture = surface_to_texture(surf, false);
        g.rel_x = static_cast<float>(std::floor((anchor_x + ink_left - kPad) * tex_scale) / tex_scale);
        g.rel_y = static_cast<float>(std::floor((anchor_y + ink_top - kPad) * tex_scale) / tex_scale);
        g.width = static_cast<float>(dev_w / tex_scale);
        g.height = static_cast<float>(dev_h / tex_scale);
        return g;
    };

    // File letters along the bottom rank (indices 0..7)
    for (int vc = 0; vc < 8; ++vc) {
        const std::string letter(1, static_cast<char>('a' + (m_is_flipped ? 7 - vc : vc)));
        const auto [row, col] = visual_to_logical(7, vc);
        Cairo::TextExtents ext{};
        measure_cr->get_text_extents(letter, ext);
        const double ax = (vc + 1) * sq_w - inset - ext.width;
        const double ay = 8.0 * sq_h - inset - (ext.y_bearing + ext.height);
        m_coord_glyphs[vc] = make_glyph(letter, (row + col) % 2 == 1, ax, ay);
    }

    // Rank numbers along the left file (indices 8..15)
    for (int vr = 0; vr < 8; ++vr) {
        const std::string number = std::to_string(m_is_flipped ? vr + 1 : 8 - vr);
        const auto [row, col] = visual_to_logical(vr, 0);
        Cairo::TextExtents ext{};
        measure_cr->get_text_extents(number, ext);
        const double ax = inset;
        const double ay = vr * sq_h + inset - ext.y_bearing;
        m_coord_glyphs[8 + vr] = make_glyph(number, (row + col) % 2 == 1, ax, ay);
    }

    m_coords_dirty = false;
}

void ChessboardWidget::ensure_strip_textures(double board_w, double tex_scale) {
    if (!m_strips_dirty) return;
    m_strips_dirty = false;

    const bool white_on_top = m_is_flipped;
    const bool white_ahead = m_material_lead > 0;
    const bool black_ahead = m_material_lead < 0;

    auto build_strip = [&](const std::string& clock_text, const std::string& spent_text,
                           bool active, const std::vector<std::string>& pieces, int lead)
                           -> Glib::RefPtr<Gdk::Texture> {
        if (clock_text.empty() && spent_text.empty() && pieces.empty() && lead <= 0) {
            return {};
        }
        const int dev_w = std::max(1, static_cast<int>(std::lround(board_w * tex_scale)));
        const int dev_h = std::max(1, static_cast<int>(std::lround(kStripLogicalHeight * tex_scale)));
        auto surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, dev_w, dev_h);
        auto cr = Cairo::Context::create(surf);
        cr->scale(static_cast<double>(dev_w) / board_w,
                  static_cast<double>(dev_h) / kStripLogicalHeight);

        const double clock_right = draw_clock_badge(cr, clock_text, spent_text, active, 0.0, kStripPadTop);
        draw_captured_row(cr, pieces, lead, clock_right, board_w - kCapturedRightMargin, kStripPadTop);
        return surface_to_texture(surf, false);
    };

    m_top_strip_texture = build_strip(
        white_on_top ? m_white_clock : m_black_clock,
        white_on_top ? m_white_spent : m_black_spent,
        white_on_top ? m_clock_white_to_move : !m_clock_white_to_move,
        white_on_top ? m_captured_by_white : m_captured_by_black,
        white_on_top ? (white_ahead ? m_material_lead : 0)
                     : (black_ahead ? -m_material_lead : 0));

    m_bottom_strip_texture = build_strip(
        white_on_top ? m_black_clock : m_white_clock,
        white_on_top ? m_black_spent : m_white_spent,
        white_on_top ? !m_clock_white_to_move : m_clock_white_to_move,
        white_on_top ? m_captured_by_black : m_captured_by_white,
        white_on_top ? (black_ahead ? -m_material_lead : 0)
                     : (white_ahead ? m_material_lead : 0));
}

void ChessboardWidget::ensure_arrows_texture(double board_w, double board_h,
                                             int board_dev_w, int board_dev_h) {
    if (!m_arrows_dirty) return;
    m_arrows_dirty = false;

    if (m_arrows.empty()) {
        m_arrows_texture.reset();
        return;
    }

    auto surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, board_dev_w, board_dev_h);
    auto cr = Cairo::Context::create(surf);
    cr->scale(static_cast<double>(board_dev_w) / board_w,
              static_cast<double>(board_dev_h) / board_h);

    const double sq_w = board_w / 8.0;
    const double sq_h = board_h / 8.0;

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
        const bool on_board = fr >= 0 && fr < 8 && fc >= 0 && fc < 8 &&
                              tr >= 0 && tr < 8 && tc >= 0 && tc < 8;
        if (!on_board || (fr == tr && fc == tc)) continue;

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
        if (len <= 0.0) continue;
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
            const PieceId pid = piece_id_from_code(std::string(side == "b" ? "b" : "w") + promoted);
            if (pid != PieceNone && m_piece_sources[pid]) {
                const auto& piece_src = m_piece_sources[pid];
                cr->save();
                cr->translate(tvc * sq_w, tvr * sq_h);
                cr->scale(sq_w / piece_src->get_width(), sq_h / piece_src->get_height());
                cr->set_source(piece_src, 0.0, 0.0);
                cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_GOOD);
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

    m_arrows_texture = surface_to_texture(surf, false);
}

void ChessboardWidget::ensure_user_arrows_texture(double board_w, double board_h,
                                                  int board_dev_w, int board_dev_h) {
    if (!m_user_arrows_dirty) return;
    m_user_arrows_dirty = false;

    const bool has_preview = m_right_dragging && m_right_from_row >= 0 && m_right_from_col >= 0 &&
                             m_right_to_row >= 0 && m_right_to_col >= 0 &&
                             (m_right_to_row != m_right_from_row || m_right_to_col != m_right_from_col);
    if (m_user_arrows.empty() && !has_preview) {
        m_user_arrows_texture.reset();
        return;
    }

    auto surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, board_dev_w, board_dev_h);
    auto cr = Cairo::Context::create(surf);
    cr->scale(static_cast<double>(board_dev_w) / board_w,
              static_cast<double>(board_dev_h) / board_h);

    const double sq_w = board_w / 8.0;
    const double sq_h = board_h / 8.0;

    auto draw_shape = [&](const UserArrow& arrow, double alpha) {
        if (arrow.from_row < 0 || arrow.from_row >= 8 || arrow.from_col < 0 || arrow.from_col >= 8 ||
            arrow.to_row < 0 || arrow.to_row >= 8 || arrow.to_col < 0 || arrow.to_col >= 8) {
            return;
        }
        const Gdk::RGBA colour = rgba_from_hex(arrow.color, Gdk::RGBA("#F59E0B"));
        auto [fvr, fvc] = visual_to_logical(arrow.from_row, arrow.from_col);
        auto [tvr, tvc] = visual_to_logical(arrow.to_row, arrow.to_col);
        const double x0 = (fvc + 0.5) * sq_w;
        const double y0 = (fvr + 0.5) * sq_h;

        cr->save();
        cr->set_source_rgba(colour.get_red(), colour.get_green(), colour.get_blue(), alpha);

        if (arrow.from_row == arrow.to_row && arrow.from_col == arrow.to_col) {
            cr->begin_new_path();
            cr->set_line_width(sq_w * 0.08);
            cr->arc(x0, y0, sq_w * 0.43, 0.0, 2.0 * M_PI);
            cr->stroke();
            cr->restore();
            return;
        }

        const double x1 = (tvc + 0.5) * sq_w;
        const double y1 = (tvr + 0.5) * sq_h;
        const double len = std::hypot(x1 - x0, y1 - y0);
        if (len <= 0.0) {
            cr->restore();
            return;
        }
        const double ux = (x1 - x0) / len;
        const double uy = (y1 - y0) / len;

        const double shaft_w = sq_w * 0.14;
        const double head_len = sq_w * 0.35;
        const double half_w = sq_w * 0.22;
        const double tip_x = x1 - ux * sq_w * 0.22;
        const double tip_y = y1 - uy * sq_w * 0.22;
        const double base_x = tip_x - ux * head_len;
        const double base_y = tip_y - uy * head_len;

        cr->set_line_cap(Cairo::Context::LineCap::ROUND);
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
    };

    auto draw_number = [&](const std::string& text, const Gdk::RGBA& colour,
                           double x0, double y0, double x1, double y1) {
        const double len = std::hypot(x1 - x0, y1 - y0);
        if (len <= 0.0) return;
        const double ux = (x1 - x0) / len;
        const double uy = (y1 - y0) / len;
        const double radius = sq_w * 0.16;
        // Beside the arrow, slightly behind its midpoint.
        double cx = x0 + ux * len * 0.45 - uy * sq_w * 0.30;
        double cy = y0 + uy * len * 0.45 + ux * sq_w * 0.30;
        cx = std::clamp(cx, radius * 0.5, board_w - radius * 0.5);
        cy = std::clamp(cy, radius * 0.5, board_h - radius * 0.5);

        cr->save();
        cr->begin_new_path();
        cr->set_source_rgba(colour.get_red(), colour.get_green(), colour.get_blue(), 0.95);
        cr->arc(cx, cy, radius, 0.0, 2.0 * M_PI);
        cr->fill();

        cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL,
                             Cairo::ToyFontFace::Weight::BOLD);
        cr->set_font_size(sq_w * 0.22);
        cr->set_source_rgba(1.0, 1.0, 1.0, 1.0);
        Cairo::TextExtents ext{};
        cr->get_text_extents(text, ext);
        cr->move_to(cx - ext.x_bearing - ext.width / 2.0,
                    cy - ext.y_bearing - ext.height / 2.0);
        cr->show_text(text);
        // show_text leaves a current point in the path (which restore() does not clear),
        // so clear it here or a following arc() will draw a line from the order number.
        cr->begin_new_path();
        cr->restore();
    };

    int arrow_number = 0;
    for (const auto& arrow : m_user_arrows) {
        draw_shape(arrow, 0.80);
        if (!m_arrow_order) continue;
        if (arrow.from_row == arrow.to_row && arrow.from_col == arrow.to_col) continue;
        ++arrow_number;
        if (arrow.from_row < 0 || arrow.from_row >= 8 || arrow.from_col < 0 || arrow.from_col >= 8 ||
            arrow.to_row < 0 || arrow.to_row >= 8 || arrow.to_col < 0 || arrow.to_col >= 8) {
            continue;
        }
        auto [fvr, fvc] = visual_to_logical(arrow.from_row, arrow.from_col);
        auto [tvr, tvc] = visual_to_logical(arrow.to_row, arrow.to_col);
        const Gdk::RGBA colour = rgba_from_hex(arrow.color, Gdk::RGBA("#F59E0B"));
        draw_number(std::to_string(arrow_number), colour,
                    (fvc + 0.5) * sq_w, (fvr + 0.5) * sq_h,
                    (tvc + 0.5) * sq_w, (tvr + 0.5) * sq_h);
    }
    if (has_preview) {
        draw_shape({m_right_from_row, m_right_from_col, m_right_to_row, m_right_to_col, m_right_color},
                   0.55);
    }

    m_user_arrows_texture = surface_to_texture(surf, false);
}

void ChessboardWidget::ensure_annotation_texture(double sq_w, double sq_h, double tex_scale) {
    if (!m_annotation_dirty) return;
    m_annotation_dirty = false;

    if (m_annotation == MoveAnnotation::None) {
        m_annotation_texture.reset();
        return;
    }
    const auto& icons = BoardAssetCache::instance().annotation_icons_map();
    const auto icon_it = icons.find(m_annotation);
    if (icon_it == icons.end() || !icon_it->second) {
        m_annotation_texture.reset();
        return;
    }

    const auto& surface = icon_it->second;
    const double badge_size = sq_w * 0.36;
    const double extra_h = sq_h * 0.04;
    const double logical_w = badge_size;
    const double logical_h = badge_size + extra_h;
    const int dev_w = std::max(1, static_cast<int>(std::ceil(logical_w * tex_scale)));
    const int dev_h = std::max(1, static_cast<int>(std::ceil(logical_h * tex_scale)));

    auto surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, dev_w, dev_h);
    auto cr = Cairo::Context::create(surf);
    cr->scale(static_cast<double>(dev_w) / logical_w,
              static_cast<double>(dev_h) / logical_h);

    cr->set_source_rgba(0.0, 0.0, 0.0, 0.28);
    cr->arc(badge_size / 2.0, badge_size / 2.0 + sq_h * 0.02, badge_size * 0.48, 0.0, 2.0 * M_PI);
    cr->fill();

    const double scale = badge_size / std::max(surface->get_width(), surface->get_height());
    const double draw_x = (badge_size - surface->get_width() * scale) / 2.0;
    const double draw_y = (badge_size - surface->get_height() * scale) / 2.0;
    cr->translate(draw_x, draw_y);
    cr->scale(scale, scale);
    cr->set_source(surface, 0.0, 0.0);
    cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_GOOD);
    cr->paint();

    m_annotation_texture = surface_to_texture(surf, false);
}

void ChessboardWidget::ensure_eval_label_texture(double tex_scale) {
    if (!m_eval_label_dirty) return;
    m_eval_label_dirty = false;

    if (!m_has_evaluation) {
        m_eval_label_texture.reset();
        m_eval_label_w = 0.0f;
        m_eval_label_h = 0.0f;
        return;
    }

    const std::string text = m_eval_mate
        ? "M" + std::to_string(m_eval_mate_moves)
        : pawns_label(m_evaluation);

    auto measure_surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, 1, 1);
    auto measure_cr = Cairo::Context::create(measure_surf);
    measure_cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL,
                                 Cairo::ToyFontFace::Weight::BOLD);
    measure_cr->set_font_size(11.0);
    Cairo::TextExtents ext{};
    measure_cr->get_text_extents(text, ext);

    constexpr double kPad = 2.0;
    const double w_logical = std::max(1.0, ext.width + 2.0 * kPad);
    const double h_logical = std::max(1.0, ext.height + 2.0 * kPad);
    const int dev_w = std::max(1, static_cast<int>(std::ceil(w_logical * tex_scale)));
    const int dev_h = std::max(1, static_cast<int>(std::ceil(h_logical * tex_scale)));

    auto surf = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, dev_w, dev_h);
    auto cr = Cairo::Context::create(surf);
    cr->scale(tex_scale, tex_scale);
    cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL,
                         Cairo::ToyFontFace::Weight::BOLD);
    cr->set_font_size(11.0);

    // A filled pill, like the clock badge: the score sits above or below the bar on the window
    // background, which is black in a dark theme, so its text needs its own contrasting colour.
    // Black better -> black pill with white number; otherwise white pill with black number.
    const bool black_better = m_evaluation < 0;
    const double radius = std::min(3.5, std::min(w_logical, h_logical) / 2.0);
    cr->begin_new_sub_path();
    cr->arc(w_logical - radius, radius, radius, -M_PI / 2.0, 0.0);
    cr->arc(w_logical - radius, h_logical - radius, radius, 0.0, M_PI / 2.0);
    cr->arc(radius, h_logical - radius, radius, M_PI / 2.0, M_PI);
    cr->arc(radius, radius, radius, M_PI, 1.5 * M_PI);
    cr->close_path();
    cr->set_source_rgb(black_better ? 0.0 : 1.0, black_better ? 0.0 : 1.0,
                       black_better ? 0.0 : 1.0);
    cr->fill();

    cr->set_source_rgb(black_better ? 1.0 : 0.0, black_better ? 1.0 : 0.0,
                       black_better ? 1.0 : 0.0);
    cr->move_to(kPad - ext.x_bearing, kPad - ext.y_bearing);
    cr->show_text(text);

    m_eval_label_texture = surface_to_texture(surf, false);
    m_eval_label_w = static_cast<float>(dev_w / tex_scale);
    m_eval_label_h = static_cast<float>(dev_h / tex_scale);
}

void ChessboardWidget::ensure_size_caches(double board_w, double board_h, double tex_scale) {
    const int board_dev_w = std::max(1, static_cast<int>(std::lround(board_w * tex_scale)));
    const int board_dev_h = std::max(1, static_cast<int>(std::lround(board_h * tex_scale)));
    const int sq_dev_w = std::max(1, static_cast<int>(std::lround((board_w / 8.0) * tex_scale)));
    const int sq_dev_h = std::max(1, static_cast<int>(std::lround((board_h / 8.0) * tex_scale)));

    const bool geom_changed =
        !m_board_texture ||
        board_dev_w != m_cached_board_dev_w ||
        board_dev_h != m_cached_board_dev_h ||
        sq_dev_w != m_cached_sq_dev_w ||
        sq_dev_h != m_cached_sq_dev_h ||
        std::abs(tex_scale - m_cached_tex_scale) > 1e-4;

    if (geom_changed) {
        m_cached_board_dev_w = board_dev_w;
        m_cached_board_dev_h = board_dev_h;
        m_cached_sq_dev_w = sq_dev_w;
        m_cached_sq_dev_h = sq_dev_h;
        m_cached_tex_scale = tex_scale;

        rebuild_board_and_piece_textures(board_dev_w, board_dev_h, sq_dev_w, sq_dev_h);
        rebuild_legal_textures(sq_dev_w, sq_dev_h);
        m_coords_dirty = true;
        m_strips_dirty = true;
        m_arrows_dirty = true;
        m_user_arrows_dirty = true;
        m_annotation_dirty = true;
        m_eval_label_dirty = true;
    } else if (m_pieces_dirty) {
        // Piece set changed without a resize: only rebuild the 12 piece textures.
        for (size_t i = 0; i < PieceCount; ++i) {
            const auto& src = m_piece_sources[i];
            if (!src) {
                m_piece_textures[i].reset();
                continue;
            }
            auto cached = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, sq_dev_w, sq_dev_h);
            auto cr = Cairo::Context::create(cached);
            cr->scale(static_cast<double>(sq_dev_w) / src->get_width(),
                      static_cast<double>(sq_dev_h) / src->get_height());
            cr->set_source(src, 0.0, 0.0);
            cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_GOOD);
            cr->paint();
            m_piece_textures[i] = surface_to_texture(cached, false);
        }
        m_pieces_dirty = false;
    }

    const double sq_w = board_w / 8.0;
    const double sq_h = board_h / 8.0;
    if (m_coords_dirty) rebuild_coord_textures(sq_w, sq_h, tex_scale);
    ensure_strip_textures(board_w, tex_scale);
    ensure_arrows_texture(board_w, board_h, board_dev_w, board_dev_h);
    ensure_user_arrows_texture(board_w, board_h, board_dev_w, board_dev_h);
    ensure_annotation_texture(sq_w, sq_h, tex_scale);
    if (m_eval_bar_visible) ensure_eval_label_texture(tex_scale);
}

void ChessboardWidget::snapshot_vfunc(const Glib::RefPtr<Gtk::Snapshot>& snapshot) {
    const int width = get_width();
    const int height = get_height();
    if (width <= 0 || height <= 0 || !m_board_surface) return;

    double offset_x = 0.0;
    double offset_y = 0.0;
    double scaled   = 0.0;
    board_layout(width, height, offset_x, offset_y, scaled);

    const double board_w = m_board_surface->get_width() * scaled;
    const double board_h = m_board_surface->get_height() * scaled;
    if (board_w <= 0.0 || board_h <= 0.0) return;

    const double tex_scale = surface_scale();
    ensure_size_caches(board_w, board_h, tex_scale);

    const float bx = static_cast<float>(offset_x);
    const float by = static_cast<float>(offset_y);
    const float bw = static_cast<float>(board_w);
    const float bh = static_cast<float>(board_h);
    const float sq_w = bw / 8.0f;
    const float sq_h = bh / 8.0f;

    // 0. Top and bottom strips (clock badges + captured pieces + material lead)
    if (m_top_strip_texture) {
        const float top_y = static_cast<float>(
            std::floor((offset_y - kCapturedEdgeGap - kCapturedIconSize - kStripPadTop) * tex_scale) / tex_scale);
        append_texture_exact(snapshot, m_top_strip_texture, bx, top_y, bw,
                             static_cast<float>(kStripLogicalHeight));
    }
    if (m_bottom_strip_texture) {
        const float bot_y = static_cast<float>(
            std::floor((offset_y + board_h + kCapturedEdgeGap - kStripPadTop) * tex_scale) / tex_scale);
        append_texture_exact(snapshot, m_bottom_strip_texture, bx, bot_y, bw,
                             static_cast<float>(kStripLogicalHeight));
    }

    // 0b. Evaluation bar, beside the board (pure GPU color quads + cached score label texture)
    if (m_eval_bar_visible) {
        const float bar_x = bx + bw + static_cast<float>(kEvalBarGap);
        const float bar_y = by;
        const float bar_w = static_cast<float>(kEvalBarWidth);
        const float bar_h = bh;

        if (m_has_evaluation) {
            const double white_share = m_eval_mate ? (m_evaluation > 0 ? 1.0 : 0.0)
                                                   : white_share_for(m_shown_evaluation);
            const float white_h = static_cast<float>(bar_h * white_share);
            append_color_rect(snapshot, 0.15f, 0.15f, 0.15f, 1.0f, bar_x, bar_y, bar_w, bar_h);
            append_color_rect(snapshot, 0.92f, 0.92f, 0.92f, 1.0f,
                              bar_x, bar_y + (bar_h - white_h), bar_w, white_h);
        } else {
            append_color_rect(snapshot, 0.5f, 0.5f, 0.5f, 1.0f, bar_x, bar_y, bar_w, bar_h);
        }
        // Centre 0.0 divider line
        append_color_rect(snapshot, 0.5f, 0.5f, 0.5f, 1.0f, bar_x, bar_y + bar_h * 0.5f - 0.5f, bar_w, 1.0f);
        // 1px border around the bar
        append_color_rect(snapshot, 0.0f, 0.0f, 0.0f, 0.6f, bar_x, bar_y, bar_w, 1.0f);
        append_color_rect(snapshot, 0.0f, 0.0f, 0.0f, 0.6f, bar_x, bar_y + bar_h - 1.0f, bar_w, 1.0f);
        append_color_rect(snapshot, 0.0f, 0.0f, 0.0f, 0.6f, bar_x, bar_y + 1.0f, 1.0f, bar_h - 2.0f);
        append_color_rect(snapshot, 0.0f, 0.0f, 0.0f, 0.6f, bar_x + bar_w - 1.0f, bar_y + 1.0f, 1.0f, bar_h - 2.0f);

        if (m_has_evaluation && m_eval_label_texture) {
            const float text_x = static_cast<float>(std::floor(
                std::max(0.0, std::min(bar_x + bar_w * 0.5 - m_eval_label_w * 0.5,
                                       static_cast<double>(width) - m_eval_label_w - 1.0)) * tex_scale) / tex_scale);
            const float text_y = static_cast<float>(std::floor(
                (m_evaluation > 0 ? (bar_y - m_eval_label_h - 3.0)
                                  : (bar_y + bar_h + 3.0)) * tex_scale) / tex_scale);
            append_texture_exact(snapshot, m_eval_label_texture,
                                 text_x, text_y, m_eval_label_w, m_eval_label_h);
        }
    }

    // 1. Background Board (single GPU-cached opaque texture, 1:1 device-pixel aligned)
    append_texture_exact(snapshot, m_board_texture, bx, by, bw, bh);

    // 2. Highlight Last Move
    for (const auto& [r, c] : m_last_move_squares) {
        auto [vr, vc] = visual_to_logical(r, c);
        append_color_rect(snapshot, 0.0f, 0.8f, 0.2f, 0.3f,
                          bx + vc * sq_w, by + vr * sq_h, sq_w, sq_h);
    }

    // 3. Highlight Selected Square
    if (m_select_row >= 0 && m_select_col >= 0) {
        auto [vr, vc] = visual_to_logical(m_select_row, m_select_col);
        append_color_rect(snapshot, 0.0f, 1.0f, 0.0f, 0.2f,
                          bx + vc * sq_w, by + vr * sq_h, sq_w, sq_h);
    }

    // 4. Valid Destination Dots / Capture Boxes
    for (const auto& target : m_legal_targets) {
        auto [vr, vc] = visual_to_logical(target.row, target.col);
        const auto& tex = target.is_capture ? m_legal_capture_texture : m_legal_dot_texture;
        append_texture_exact(snapshot, tex, bx + vc * sq_w, by + vr * sq_h, sq_w, sq_h);
    }

    // 4b. Drop preview highlight while a piece is held
    if (m_lifted && m_hover_row >= 0 && m_hover_col >= 0) {
        auto [hvr, hvc] = visual_to_logical(m_hover_row, m_hover_col);
        append_color_rect(snapshot, 0.35f, 0.35f, 0.35f, 0.38f,
                          bx + hvc * sq_w, by + hvr * sq_h, sq_w, sq_h);
    }

    // 4c. File and rank labels (16 tiny cached glyph textures, over highlights and under pieces)
    for (const auto& g : m_coord_glyphs) {
        if (g.texture) {
            append_texture_exact(snapshot, g.texture, bx + g.rel_x, by + g.rel_y, g.width, g.height);
        }
    }

    // 5. Fading pieces (vanished during position jump animation)
    const bool sliding = animation_running();
    double ease = 0.0;
    if (sliding) {
        ease = m_anim_progress;
        ease = ease * ease * (3.0 - 2.0 * ease);
    }
    if (sliding && !m_anim_fadings.empty()) {
        snapshot->push_opacity(1.0 - ease);
        for (const auto& fading : m_anim_fadings) {
            if (fading.id == PieceNone) continue;
            append_texture_exact(snapshot, m_piece_textures[fading.id],
                                 bx + fading.vcol * sq_w, by + fading.vrow * sq_h, sq_w, sq_h);
        }
        snapshot->pop();
    }

    // 6. Stationary Pieces
    auto is_animated_destination = [this](int vr, int vc) {
        for (const auto& anim : m_anim_pieces) {
            if (anim.to_vrow == vr && anim.to_vcol == vc) return true;
        }
        return false;
    };

    for (int vr = 0; vr < 8; ++vr) {
        for (int vc = 0; vc < 8; ++vc) {
            if (sliding && is_animated_destination(vr, vc)) continue;

            auto [lr, lc] = visual_to_logical(vr, vc);
            if (m_lifted && lr == m_press_row && lc == m_press_col) continue;

            const PieceId pid = m_board_pieces[lr][lc];
            if (pid == PieceNone) continue;

            append_texture_exact(snapshot, m_piece_textures[pid],
                                 bx + vc * sq_w, by + vr * sq_h, sq_w, sq_h);
        }
    }

    // 7. Animated gliding pieces (rook first, king last on castling)
    if (sliding) {
        for (const auto& anim : m_anim_pieces) {
            if (anim.id == PieceNone) continue;
            const float interp_vrow = static_cast<float>(anim.from_vrow + (anim.to_vrow - anim.from_vrow) * ease);
            const float interp_vcol = static_cast<float>(anim.from_vcol + (anim.to_vcol - anim.from_vcol) * ease);
            append_texture_linear(snapshot, m_piece_textures[anim.id],
                                  bx + interp_vcol * sq_w, by + interp_vrow * sq_h, sq_w, sq_h);
        }
    }

    // 7b. Lifted / dragged piece following the pointer
    if (m_lifted && m_press_row >= 0 && m_press_col >= 0) {
        const PieceId pid = m_board_pieces[m_press_row][m_press_col];
        if (pid != PieceNone) {
            append_texture_linear(snapshot, m_piece_textures[pid],
                                  static_cast<float>(m_drag_x) - sq_w * 0.5f,
                                  static_cast<float>(m_drag_y) - sq_h * 0.5f,
                                  sq_w, sq_h);
        }
    }

    // 8. Suggestion arrows and user thinking arrows (single cached texture per layer)
    if (m_arrows_texture) {
        append_texture_exact(snapshot, m_arrows_texture, bx, by, bw, bh);
    }
    if (m_user_arrows_texture) {
        append_texture_exact(snapshot, m_user_arrows_texture, bx, by, bw, bh);
    }

    // 9. Move classification badge at the top-right corner of the destination square
    if (m_annotation != MoveAnnotation::None && m_annotation_square.size() == 2 && m_annotation_texture) {
        auto [arow, acol] = algebraic_to_logical(m_annotation_square);
        if (arow >= 0 && arow < 8 && acol >= 0 && acol < 8) {
            auto [vr, vc] = visual_to_logical(arow, acol);
            const float badge_size = sq_w * 0.36f;
            const float badge_h = badge_size + sq_h * 0.04f;
            const float badge_x = bx + std::min((vc + 1) * sq_w - badge_size * 0.85f,
                                                8.0f * sq_w - badge_size);
            const float badge_y = by + std::max(vr * sq_h - badge_size * 0.15f, 0.0f);
            if (sliding) {
                snapshot->push_opacity(ease);
                append_texture_linear(snapshot, m_annotation_texture, badge_x, badge_y, badge_size, badge_h);
                snapshot->pop();
            } else {
                append_texture_linear(snapshot, m_annotation_texture, badge_x, badge_y, badge_size, badge_h);
            }
        }
    }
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
                                         double board_left, double board_right, double y_top) const {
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
    if (!pieces.empty()) {
        auto& cache = BoardAssetCache::instance();
        cache.ensure_captured_loaded();
        for (const auto& code : pieces) {
            const auto piece = cache.captured_pieces.find(code);
            if (piece == cache.captured_pieces.end()) {
                x += kCapturedIconSize;
                continue;
            }
            const auto shadow = cache.captured_shadows.find(code);
            if (shadow != cache.captured_shadows.end()) paint_at(x, shadow->second, 0.5, 0.6, 0.35);
            paint_at(x, piece->second, 0.0, 0.0, 1.0);
            x += kCapturedIconSize;
        }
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
