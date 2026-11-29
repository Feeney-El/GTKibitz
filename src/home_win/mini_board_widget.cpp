#include "mini_board_widget.h"

#include "castling.h"
#include "chess_logic_rs.h"
#include "src/config/app_config.h"

#include <gdkmm/pixbuf.h>
#include <gdkmm/texture.h>

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <utility>
#include <vector>

namespace {

constexpr int kMiniBoardSize = 184;
constexpr const char* kFallbackPieceSet = "fresca";

Cairo::RefPtr<Cairo::ImageSurface> load_piece_surface(const std::string& path) {
    try {
        auto pixbuf = Gdk::Pixbuf::create_from_file(path, 64, 64, true);
        auto texture = Gdk::Texture::create_for_pixbuf(pixbuf);
        auto surface = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32,
                                                   texture->get_width(), texture->get_height());
        texture->download(surface->get_data(), surface->get_stride());
        surface->mark_dirty();
        return surface;
    } catch (const std::exception&) {
        return {};
    }
}

Cairo::RefPtr<Cairo::ImageSurface> load_piece_from_set(const std::string& directory,
                                                       const std::string& name) {
    for (const char* ext : {".svg", ".png"}) {
        const std::string path = directory + name + ext;
        if (!g_file_test(path.c_str(), G_FILE_TEST_EXISTS)) continue;
        if (auto surface = load_piece_surface(path)) return surface;
    }
    return {};
}

// Shared Cairo surfaces so multiple EngineCards do not reload the board and twelve piece SVGs.
struct MiniBoardAssets {
    Cairo::RefPtr<Cairo::ImageSurface> board;
    std::string piece_set;
    std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> pieces;

    static MiniBoardAssets& instance() {
        static MiniBoardAssets assets;
        return assets;
    }

    void ensure_loaded() {
        if (!board) {
            try {
                board = Cairo::ImageSurface::create_from_png("static/board/wood4.png");
            } catch (const Glib::Error& ex) {
                std::cerr << "MiniBoardWidget failed to load board: " << ex.what() << std::endl;
            }
        }
        const std::string wanted = AppConfig::instance().piece_set();
        if (!pieces.empty() && piece_set == wanted) return;

        static const std::vector<std::string> names = {
            "wP", "wR", "wN", "wB", "wQ", "wK",
            "bP", "bR", "bN", "bB", "bQ", "bK",
        };
        auto load_set = [](const std::string& set) {
            std::map<std::string, Cairo::RefPtr<Cairo::ImageSurface>> map;
            const std::string dir = "static/piece/" + set + "/";
            for (const auto& name : names) {
                if (auto surface = load_piece_from_set(dir, name)) map[name] = surface;
            }
            return map;
        };

        auto loaded = load_set(wanted);
        if (loaded.size() != names.size() && wanted != kFallbackPieceSet) {
            loaded = load_set(kFallbackPieceSet);
        }
        piece_set = wanted;
        pieces = std::move(loaded);
    }
};

std::pair<int, int> algebraic_to_logical(const std::string& sq) {
    if (sq.size() < 2) return {-1, -1};
    return {'8' - sq[1], sq[0] - 'a'};
}

} // namespace

MiniBoardWidget::MiniBoardWidget() {
    set_size_request(kMiniBoardSize, kMiniBoardSize);
    set_halign(Gtk::Align::CENTER);
    set_valign(Gtk::Align::CENTER);
    set_can_target(false);
    set_draw_func(sigc::mem_fun(*this, &MiniBoardWidget::on_draw));

    m_piece_set_connection = AppConfig::instance().signal_piece_set_changed().connect(
        sigc::mem_fun(*this, &MiniBoardWidget::on_piece_set_changed));
}

MiniBoardWidget::~MiniBoardWidget() {
    m_piece_set_connection.disconnect();
}

void MiniBoardWidget::on_piece_set_changed() {
    MiniBoardAssets::instance().ensure_loaded();
    queue_draw();
}

void MiniBoardWidget::set_flipped(bool flipped) {
    if (m_flipped == flipped) return;
    m_flipped = flipped;
    queue_draw();
}

void MiniBoardWidget::set_position(const std::string& fen, const std::string& last_uci, bool flipped) {
    m_flipped = flipped;
    m_last_uci = last_uci;

    std::vector<uint8_t> buf(128);
    if (get_board_array(fen.c_str(), buf.data(), buf.size()) != 0) {
        m_valid = false;
        queue_draw();
        return;
    }

    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            const size_t idx = (r * 8 + c) * 2;
            m_board_state[r][c] = std::string{static_cast<char>(buf[idx]), static_cast<char>(buf[idx + 1])};
        }
    }
    m_valid = true;
    queue_draw();
}

void MiniBoardWidget::on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) {
    if (width <= 0 || height <= 0 || !m_valid) return;

    auto& assets = MiniBoardAssets::instance();
    assets.ensure_loaded();
    if (!assets.board) return;

    const double size = static_cast<double>(std::min(width, height));
    const double ox = (width - size) / 2.0;
    const double oy = (height - size) / 2.0;
    const double sq = size / 8.0;

    auto to_visual = [this](int r, int c) -> std::pair<int, int> {
        return m_flipped ? std::pair<int, int>{7 - r, 7 - c} : std::pair<int, int>{r, c};
    };

    cr->save();
    cr->translate(ox, oy);

    // 1. Board background
    cr->save();
    cr->scale(size / assets.board->get_width(), size / assets.board->get_height());
    cr->set_source(assets.board, 0.0, 0.0);
    cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_BILINEAR);
    cr->paint();
    cr->restore();

    // 2. Highlight the move that produced this preview position
    if (m_last_uci.size() >= 4) {
        auto [fr, fc] = algebraic_to_logical(m_last_uci.substr(0, 2));
        auto [tr, tc] = algebraic_to_logical(m_last_uci.substr(2, 2));
        std::vector<std::pair<int, int>> squares = {{fr, fc}, {tr, tc}};
        if (tr >= 0 && tr < 8 && tc >= 0 && tc < 8) {
            if (auto rook = castling_rook_squares(m_board_state[tr][tc], {fr, fc}, {tr, tc})) {
                squares.push_back(rook->from);
                squares.push_back(rook->to);
            }
        }
        cr->save();
        cr->set_source_rgba(0.0, 0.8, 0.2, 0.32);
        for (const auto& [r, c] : squares) {
            if (r < 0 || r > 7 || c < 0 || c > 7) continue;
            auto [vr, vc] = to_visual(r, c);
            cr->rectangle(vc * sq, vr * sq, sq, sq);
            cr->fill();
        }
        cr->restore();
    }

    // 3. Pieces
    for (int vr = 0; vr < 8; ++vr) {
        for (int vc = 0; vc < 8; ++vc) {
            auto [lr, lc] = to_visual(vr, vc);
            const std::string& code = m_board_state[lr][lc];
            if (code.empty() || code == "  ") continue;
            auto it = assets.pieces.find(code);
            if (it == assets.pieces.end() || !it->second) continue;

            auto surface = it->second;
            cr->save();
            cr->translate(vc * sq, vr * sq);
            cr->scale(sq / surface->get_width(), sq / surface->get_height());
            cr->set_source(surface, 0.0, 0.0);
            cairo_pattern_set_filter(cairo_get_source(cr->cobj()), CAIRO_FILTER_BEST);
            cr->paint();
            cr->restore();
        }
    }

    // 4. Subtle frame border
    cr->set_source_rgba(0.0, 0.0, 0.0, 0.28);
    cr->set_line_width(1.0);
    cr->rectangle(0.5, 0.5, size - 1.0, size - 1.0);
    cr->stroke();

    cr->restore();
}
