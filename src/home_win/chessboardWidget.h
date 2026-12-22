#pragma once

#include <gtkmm/widget.h>
#include <gtkmm/snapshot.h>
#include <gtkmm/window.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/gesturedrag.h>
#include <gtkmm/label.h>
#include <gdkmm/texture.h>
#include <gdkmm/frameclock.h>
#include <cairomm/cairomm.h>
#include <sigc++/sigc++.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <utility>

#include "position_command.h"
#include "src/analyze/move_annotation.h"

// One suggestion arrow on the board. Each running Analyze engine contributes its best move
// (rank 1, full thickness and opacity) and, when MultiPV > 1, thinner and more transparent arrows
// for alternative lines, painted in that engine's colour.
struct BoardArrow {
    std::string uci_move;
    std::string color; // "#RRGGBB"
    int rank = 1;      // 1 = best move (full style); >= 2 = alternative line (thinner, more transparent)

    bool operator==(const BoardArrow& other) const {
        return uci_move == other.uci_move && color == other.color && rank == other.rank;
    }
    bool operator!=(const BoardArrow& other) const { return !(*this == other); }
};

class ChessboardWidget : public Gtk::Widget {
public:
    ChessboardWidget();
    virtual ~ChessboardWidget();

    // Public API to control the board from outside
    // Replaces the position. Returns false, leaving the board untouched, when the
    // FEN cannot be parsed into a legal position — the Rust side aborts the process
    // on such a FEN rather than reporting an error, so it must never reach it.
    // keep_evaluation: the score and the bar's drawn position survive, so the bar glides from the
    // last score to the next one. Used when moving through a known line, not for a new game.
    // animate: pieces that moved since the previous position glide to their new squares, the way
    // chessground (lichess) animates setPieces; vanished pieces fade out. Used when stepping through
    // a game in Analyze. A new game or a pasted FEN loads instantly.
    bool set_fen(const std::string& fen, bool keep_evaluation = false, bool animate = false);
    std::string get_fen() const { return m_fen; }
    const std::string& start_fen() const { return m_start_fen; }

    // UCI "position" command built from the start of this board's history: the FEN the
    // game/analysis began at, followed by every UCI move played since. Engines replay the
    // moves to handle threefold repetition and the fifty-move rule; a bare current FEN
    // carries neither. Call this on the UI thread and pass a copy to worker threads.
    std::string position_command() const;

    // `animate` false places the pieces at once: a drag has already carried the piece to the square.
    bool play_move(const std::string& uci_move, bool animate = true); // Call this when the engine plays
    // Removes the last move from this board's history and rebuilds the position from m_start_fen.
    // Returns false when there is no move to undo.
    bool undo_move();
    // Highlights `uci_move` (from/to squares, plus the rook's squares for a castle) without adding
    // it to this board's move history or changing position_command(). Analyze uses this after
    // set_fen(), which clears the history and therefore the automatic last-move highlight. An
    // empty string clears the highlight.
    void set_last_move(const std::string& uci_move);
    void flip_board();
    bool is_flipped() const { return m_is_flipped; }
    void clear_selection();
    // Off: clicks are ignored (used when a game is over). Engine moves still play.
    void set_input_enabled(bool enabled);

    // The directory under static/piece the board's pieces come from — the set chosen in
    // Setup > Appearance. An incomplete or missing set falls back to the shipped one.
    void set_piece_set(const std::string& set);
    const std::string& piece_set() const { return m_piece_set; }

    // Evaluation bar to the right of the board; only the Analyze tab turns it on.
    void set_evaluation_bar_visible(bool visible);
    // Score from White's point of view, in centipawns (+ = White better). `mate` means the
    // side ahead has a forced mate in `mate_moves` moves: the bar is then filled completely for
    // that side, and its label reads M<mate_moves>.
    void set_evaluation(int white_centipawns, bool mate = false, int mate_moves = 0);
    void clear_evaluation();
    bool has_evaluation() const { return m_has_evaluation; }
    int evaluation() const { return m_evaluation; }

    // Best-move arrows over the board, from UCI moves; only the Analyze tab draws them. Each
    // entry carries the colour of the engine that suggested it.
    void set_arrows(const std::vector<BoardArrow>& arrows);
    void set_arrow(const std::string& uci_move, const std::string& color = "#1A73E8");
    void clear_arrow();
    // Clears any user-drawn right-click thinking arrows and square highlights.
    void clear_user_arrows();
    // Numbers the right-click thinking arrows 1, 2, 3… beside each arrow. Off by default;
    // the Play tab follows the Setup > Appearance "Arrow order" setting.
    void set_arrow_order(bool enabled);

    // The position the captured-piece rows count from: every piece a side has lost since then is
    // shown beside the board. The default is the standard starting position, which is what the Play
    // tab wants. The Analyze tab calls this after set_fen() whenever it loads a position or a game,
    // so the rows describe the game that was loaded rather than a standard game. Stepping through
    // positions with set_fen() does not change it.
    void set_material_baseline(const std::string& fen);

    // Optional per-side clock badges drawn at the left of the top/bottom board strips (Analyze tab
    // when a loaded PGN carries [%clk] / [%timestamp] tags). Empty strings draw nothing.
    void set_clock_display(const std::string& white_clock, const std::string& white_spent,
                           const std::string& black_clock, const std::string& black_spent,
                           bool white_to_move);
    void clear_clock_display();

    // Move classification badge drawn at the top-right corner of `dest_square` (e.g. "c5").
    void set_move_annotation(const std::string& dest_square, MoveAnnotation annotation);
    void clear_move_annotation();

    // Signal emitted when the user makes a valid move with the mouse
    sigc::signal<void(const std::string& /* uci_move */)> signal_move_played() {
        return m_signal_move_played;
    }

protected:
    // GTK4 GPU scene-graph rendering & input handlers
    void snapshot_vfunc(const Glib::RefPtr<Gtk::Snapshot>& snapshot) override;
    // Drag a piece to a square. Left press selects immediately; a press that moves is a drag.
    void on_drag_begin(double x, double y);
    void on_drag_update(double offset_x, double offset_y);
    void on_drag_end(double offset_x, double offset_y);
    // A cancelled gesture never gets drag-end: drop the lift so no piece is left floating.
    void on_drag_cancel(Gdk::EventSequence* sequence);
    // Right-click drag draws user thinking arrows (or toggles a square ring on a single-square click).
    void on_right_drag_begin(double x, double y);
    void on_right_drag_update(double offset_x, double offset_y);
    void on_right_drag_end(double offset_x, double offset_y);
    void on_right_drag_cancel(Gdk::EventSequence* sequence);

private:
    enum PieceId : uint8_t {
        PieceWP = 0, PieceWR, PieceWN, PieceWB, PieceWQ, PieceWK,
        PieceBP, PieceBR, PieceBN, PieceBB, PieceBQ, PieceBK,
        PieceCount = 12,
        PieceNone = 12
    };
    static PieceId piece_id_from_code(const std::string& code);

    struct LegalTarget {
        int row = -1;
        int col = -1;
        bool is_capture = false;
    };

    struct CoordGlyph {
        Glib::RefPtr<Gdk::Texture> texture;
        float rel_x = 0.0f;
        float rel_y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    void load_pieces();
    // Follows AppConfig when the set is changed from Setup > Appearance.
    void on_piece_set_changed();
    // The same pieces for the captured rows: the companion set, plus a black silhouette of each
    // so a white piece stays visible on the light background at icon size.
    void load_captured_pieces();
    void load_annotation_icons();
    // Re-derives both captured rows and the material lead from m_material_baseline and m_fen.
    void update_captured_pieces();
    void update_last_move_squares();
    void update_legal_targets();

    // Cached GPU texture builders — only invoked on resize, DPI change, or state mutation,
    // never on per-frame drag or piece-slide ticks.
    double surface_scale() const;
    void ensure_size_caches(double board_w, double board_h, double tex_scale);
    void rebuild_board_and_piece_textures(int board_dev_w, int board_dev_h, int sq_dev_w, int sq_dev_h);
    void rebuild_coord_textures(double sq_w, double sq_h, double tex_scale);
    void rebuild_legal_textures(int sq_dev_w, int sq_dev_h);
    void ensure_strip_textures(double board_w, double tex_scale);
    void ensure_arrows_texture(double board_w, double board_h, int board_dev_w, int board_dev_h);
    void ensure_user_arrows_texture(double board_w, double board_h, int board_dev_w, int board_dev_h);
    void ensure_annotation_texture(double sq_w, double sq_h, double tex_scale);
    void ensure_eval_label_texture(double tex_scale);

    // One row of small piece icons and, when this side is ahead, the material lead, right-aligned
    // to `board_right` so it reads outwards from the board like lichess's player bar.
    void draw_captured_row(const Cairo::RefPtr<Cairo::Context>& cr,
                           const std::vector<std::string>& pieces, int lead,
                           double board_left, double board_right, double y_top) const;
    // Draws a compact clock pill (and optional move-spent duration) at the left of a board edge
    // strip, returning the x coordinate past its right edge so captured pieces stay clear of it.
    double draw_clock_badge(const Cairo::RefPtr<Cairo::Context>& cr,
                            const std::string& clock_text, const std::string& spent_text,
                            bool active, double board_left, double y_top) const;
    // Fills a board-state array from `fen`; empty squares read "  ". False when the FEN cannot be
    // read, which the public API has already ruled out.
    static bool decode_fen_board(const std::string& fen, std::string (&board)[8][8]);
    void update_board_from_fen();
    // Plans the glide from `old_state` to the position now in m_fen, mirroring chessground's
    // computePlan (src/anim.ts): each piece that appeared takes the nearest vanished piece of the
    // same code as its origin, and vanished pieces left unpaired fade out where they stood.
    void plan_position_animation(const std::string (&old_state)[8][8]);
    void start_animation();
    void cancel_animation();
    bool animation_running() const { return m_animating && m_anim_progress < 1.0; }
    void board_layout(int width, int height, double& offset_x, double& offset_y, double& scaled) const;
    bool square_at(double x, double y, int& row, int& col) const;
    bool is_legal_destination(int row, int col) const;
    void select_square(int row, int col);
    bool play_selected_to(int row, int col, bool animate = true);
    std::string show_prom_alert();
    bool on_animate_tick(const Glib::RefPtr<Gdk::FrameClock>& frame_clock);
    bool on_eval_animate_tick(const Glib::RefPtr<Gdk::FrameClock>& frame_clock);

    // Coordinate helpers
    std::string logical_to_algebraic(int row, int col) const;
    std::pair<int, int> algebraic_to_logical(const std::string& sq) const;
    std::pair<int, int> visual_to_logical(int visual_row, int visual_col) const;
    std::vector<std::string> get_valid_moves(const std::string& fen, const std::string& from_sq);

    // State
    std::string m_fen;
    // The FEN the current move history started from. set_fen() resets both this and
    // m_uci_move_list, so position_command() can always replay the full history.
    std::string m_start_fen;
    std::string m_board_state[8][8];
    PieceId m_board_pieces[8][8];
    bool m_is_flipped = false;
    bool m_input_enabled = true;
    int m_select_row = -1;
    int m_select_col = -1;
    std::vector<std::string> m_valid_destinations;
    std::vector<LegalTarget> m_legal_targets;
    std::vector<std::string> m_uci_move_list;
    // Last move highlighted on demand when the history is empty (Analyze stepping through a game).
    std::string m_explicit_last_move;
    std::vector<std::pair<int, int>> m_last_move_squares;

    // Drag state: the square a drag started from, the pointer, and whether the piece is moving.
    int m_press_row = -1;
    int m_press_col = -1;
    double m_press_x = 0.0;
    double m_press_y = 0.0;
    bool m_dragging = false;
    bool m_press_was_already_selected = false;
    bool m_press_was_legal_dest = false;
    double m_drag_x = 0.0;
    double m_drag_y = 0.0;

    // A pressed piece is lifted immediately: it is drawn centred on the pointer from the press on,
    // before the pointer has travelled far enough for a drag — chess.com and lichess pick a piece up
    // on mousedown. m_dragging stays false until kDragThreshold is passed.
    bool m_lifted = false;
    // Square under the pointer while a piece is lifted, drawn grey as the drop preview. -1 when the
    // pointer is off the board or back over the piece's own square.
    int m_hover_row = -1;
    int m_hover_col = -1;
    // Drop preview from the pointer position; clears the pair off the board or over the origin.
    void update_hover_square(double x, double y);

    struct UserArrow {
        int from_row = -1;
        int from_col = -1;
        int to_row = -1;
        int to_col = -1;
        std::string color;
    };
    Glib::RefPtr<Gtk::GestureDrag> m_right_drag_gesture;
    std::vector<UserArrow> m_user_arrows;
    bool m_arrow_order = false;
    bool m_right_dragging = false;
    double m_right_press_x = 0.0;
    double m_right_press_y = 0.0;
    int m_right_from_row = -1;
    int m_right_from_col = -1;
    int m_right_to_row = -1;
    int m_right_to_col = -1;
    std::string m_right_color = "#F59E0B";

    std::vector<BoardArrow> m_arrows;

    bool m_eval_bar_visible = false;
    bool m_has_evaluation = false;
    bool m_eval_mate = false;
    int m_eval_mate_moves = 0;
    int m_evaluation = 0;
    // The bar glides toward m_evaluation rather than jumping to it.
    double m_shown_evaluation = 0.0;
    guint m_eval_tick_id = 0;
    gint64 m_eval_last_us = 0;

    // Captured-piece rows. `by_white` holds the codes of the black pieces White took, and vice
    // versa; both are one icon per captured piece, highest value first. The lead is in pawns, from
    // White's point of view, so a positive lead is White's.
    std::string m_material_baseline;
    std::vector<std::string> m_captured_by_white;
    std::vector<std::string> m_captured_by_black;
    int m_material_lead = 0;

    // Optional PGN clock display in the top/bottom board strips (follows flip).
    std::string m_white_clock;
    std::string m_white_spent;
    std::string m_black_clock;
    std::string m_black_spent;
    bool m_clock_white_to_move = true;

    // Source assets (loaded once on startup or piece-set change)
    Cairo::RefPtr<Cairo::ImageSurface> m_board_surface;
    std::array<Cairo::RefPtr<Cairo::ImageSurface>, PieceCount> m_piece_sources;
    // Which directory under static/piece those surfaces came from.
    std::string m_piece_set = "fresca";
    std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> m_captured_pieces;
    std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> m_captured_shadows;
    std::string m_annotation_square;
    MoveAnnotation m_annotation = MoveAnnotation::None;
    std::map<MoveAnnotation, Cairo::RefPtr<Cairo::ImageSurface>> m_annotation_icons;

    // GPU-backed texture caches keyed by device pixel geometry & dirty flags.
    // Rebuilt only on resize, DPI change, or content mutation — never on drag/animation frames.
    int m_cached_board_dev_w = 0;
    int m_cached_board_dev_h = 0;
    int m_cached_sq_dev_w = 0;
    int m_cached_sq_dev_h = 0;
    double m_cached_tex_scale = 0.0;
    bool m_pieces_dirty = true;
    bool m_coords_dirty = true;
    bool m_strips_dirty = true;
    bool m_arrows_dirty = true;
    bool m_user_arrows_dirty = true;
    bool m_annotation_dirty = true;
    bool m_eval_label_dirty = true;

    Glib::RefPtr<Gdk::Texture> m_board_texture;
    std::array<Glib::RefPtr<Gdk::Texture>, PieceCount> m_piece_textures;
    std::array<CoordGlyph, 16> m_coord_glyphs;
    Glib::RefPtr<Gdk::Texture> m_legal_dot_texture;
    Glib::RefPtr<Gdk::Texture> m_legal_capture_texture;
    Glib::RefPtr<Gdk::Texture> m_top_strip_texture;
    Glib::RefPtr<Gdk::Texture> m_bottom_strip_texture;
    Glib::RefPtr<Gdk::Texture> m_arrows_texture;
    Glib::RefPtr<Gdk::Texture> m_user_arrows_texture;
    Glib::RefPtr<Gdk::Texture> m_annotation_texture;
    Glib::RefPtr<Gdk::Texture> m_eval_label_texture;
    float m_eval_label_w = 0.0f;
    float m_eval_label_h = 0.0f;

    sigc::connection m_piece_set_connection;

    // Signal
    sigc::signal<void(const std::string&)> m_signal_move_played;

    // A piece whose draw position is interpolated while a move animates.
    // Castling animates two of them. Vector order is draw order, so the rook is
    // stored first and the king last: the king renders on top where their paths
    // cross near the f/d file.
    struct AnimatedPiece {
        PieceId id = PieceNone;
        int from_vrow = -1;
        int from_vcol = -1;
        int to_vrow   = -1;
        int to_vcol   = -1;
    };

    // A piece that vanished between two positions: drawn at its old square while it fades out.
    struct FadingPiece {
        PieceId id = PieceNone;
        int vrow = -1;
        int vcol = -1;
    };

    // Animation state (driven by GTK FrameClock vsync tick callback)
    bool m_animating = false;
    double m_anim_progress = 0.0;
    std::vector<AnimatedPiece> m_anim_pieces;
    std::vector<FadingPiece> m_anim_fadings;
    gint64 m_anim_start_us = 0;
    guint m_anim_tick_id = 0;
};
