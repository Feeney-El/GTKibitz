#include "eval_plot_widget.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {
constexpr int kPlotCap = 1000;
constexpr double kTwoPi = 6.283185307179586;

std::string pawns_label(int centipawns) {
    if (centipawns == 0) return "0";
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%+.1f", centipawns / 100.0);
    return buf;
}
}

EvalPlotWidget::EvalPlotWidget() {
    set_size_request(-1, 180);
    set_draw_func(sigc::mem_fun(*this, &EvalPlotWidget::on_draw));
}

void EvalPlotWidget::add_point(int ply, int white_centipawns) {
    if (!m_points.empty() && m_points.back().first == ply) {
        m_points.back().second = white_centipawns;
    } else {
        m_points.emplace_back(ply, white_centipawns);
    }
    queue_draw();
}

void EvalPlotWidget::clear() {
    m_points.clear();
    queue_draw();
}

void EvalPlotWidget::on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) {
    if (width <= 0 || height <= 0) return;

    cr->set_source_rgb(1.0, 1.0, 1.0);
    cr->paint();

    const double left = 44.0, right = 12.0, top = 14.0, bottom = 22.0;
    const double plot_w = width - left - right;
    const double plot_h = height - top - bottom;
    if (plot_w <= 10.0 || plot_h <= 10.0) return;

    cr->set_font_size(10.0);

    if (m_points.empty()) {
        cr->set_source_rgb(0.4, 0.4, 0.4);
        Cairo::TextExtents ext;
        cr->get_text_extents("No evaluation yet", ext);
        cr->move_to(left + (plot_w - ext.width) / 2.0, top + plot_h / 2.0);
        cr->show_text("No evaluation yet");
        return;
    }

    int max_abs = 0;
    int max_ply = 1;
    for (const auto& [ply, cp] : m_points) {
        max_abs = std::max(max_abs, std::abs(std::clamp(cp, -kPlotCap, kPlotCap)));
        max_ply = std::max(max_ply, ply);
    }
    const int half = std::min(kPlotCap, std::max(200, ((max_abs + 199) / 200) * 200));

    auto x_of = [&](int ply) { return left + plot_w * ply / max_ply; };
    auto y_of = [&](int cp) {
        const int c = std::clamp(cp, -half, half);
        return top + plot_h * (half - c) / (2.0 * half);
    };

    for (int v = -half; v <= half; v += half / 2) {
        const double y = y_of(v);

        const std::string label = pawns_label(v);
        Cairo::TextExtents ext;
        cr->get_text_extents(label, ext);
        cr->set_source_rgb(0.3, 0.3, 0.3);
        cr->move_to(left - ext.width - 6.0, y + 3.0);
        cr->show_text(label);
    }

    const int ply_step = std::max(1, (max_ply + 7) / 8);
    for (int ply = 0; ply <= max_ply; ply += ply_step) {
        const std::string label = std::to_string(ply);
        Cairo::TextExtents ext;
        cr->get_text_extents(label, ext);
        cr->set_source_rgb(0.3, 0.3, 0.3);
        cr->move_to(x_of(ply) - ext.width / 2.0, height - 6.0);
        cr->show_text(label);
    }

    // Area between the curve and the zero line: white where White is ahead, black where Black is.
    const double zero_y = y_of(0);
    auto fill_region = [&](const std::vector<std::pair<double, double>>& pts, double shade) {
        cr->move_to(pts[0].first, pts[0].second);
        for (size_t k = 1; k < pts.size(); ++k) cr->line_to(pts[k].first, pts[k].second);
        cr->close_path();
        cr->set_source_rgb(shade, shade, shade);
        cr->fill();
    };
    for (size_t i = 0; i + 1 < m_points.size(); ++i) {
        const int ca = std::clamp(m_points[i].second, -half, half);
        const int cb = std::clamp(m_points[i + 1].second, -half, half);
        if (ca == 0 && cb == 0) continue;

        const double xa = x_of(m_points[i].first);
        const double xb = x_of(m_points[i + 1].first);
        const double ya = y_of(ca);
        const double yb = y_of(cb);

        if ((ca > 0 && cb < 0) || (ca < 0 && cb > 0)) {
            const double t = static_cast<double>(ca) / (ca - cb);
            const double xm = xa + t * (xb - xa);
            fill_region({{xa, zero_y}, {xa, ya}, {xm, zero_y}}, ca > 0 ? 1.0 : 0.0);
            fill_region({{xm, zero_y}, {xb, yb}, {xb, zero_y}}, cb > 0 ? 1.0 : 0.0);
        } else {
            fill_region({{xa, zero_y}, {xa, ya}, {xb, yb}, {xb, zero_y}}, (ca + cb) > 0 ? 1.0 : 0.0);
        }
    }

    cr->set_source_rgba(0.0, 0.0, 0.0, 0.5);
    cr->set_line_width(0.5);
    cr->move_to(left, zero_y);
    cr->line_to(left + plot_w, zero_y);
    cr->stroke();

    cr->set_source_rgb(0.5, 0.5, 0.5);
    cr->set_line_width(1.5);
    for (size_t i = 0; i < m_points.size(); ++i) {
        const double x = x_of(m_points[i].first);
        const double y = y_of(m_points[i].second);
        if (i == 0) cr->move_to(x, y);
        else cr->line_to(x, y);
    }
    cr->stroke();

    for (const auto& [ply, cp] : m_points) {
        cr->arc(x_of(ply), y_of(cp), 2.5, 0.0, kTwoPi);
        cr->fill();
    }
}
