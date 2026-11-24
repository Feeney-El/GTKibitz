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

// Centred grey message in the plot area, for the states with nothing to draw yet.
void plot_message(const Cairo::RefPtr<Cairo::Context>& cr, const std::string& text, double left,
                  double plot_w, double top, double plot_h) {
    cr->set_source_rgb(0.4, 0.4, 0.4);
    Cairo::TextExtents ext;
    cr->get_text_extents(text, ext);
    cr->move_to(left + (plot_w - ext.width) / 2.0, top + plot_h / 2.0);
    cr->show_text(text);
}
}

EvalPlotWidget::EvalPlotWidget() {
    set_size_request(-1, 180);
    set_draw_func(sigc::mem_fun(*this, &EvalPlotWidget::on_draw));
}

void EvalPlotWidget::show(std::vector<Curve> curves) {
    m_curves = std::move(curves);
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

    if (m_curves.empty()) {
        plot_message(cr, "Press Evaluation on an engine card", left, plot_w, top, plot_h);
        return;
    }

    // One set of axes for every curve: the widest ply and the largest swing of them all.
    int max_abs = 0;
    int max_ply = 1;
    int point_count = 0;
    for (const auto& curve : m_curves) {
        for (const auto& [ply, cp] : curve.points) {
            max_abs = std::max(max_abs, std::abs(std::clamp(cp, -kPlotCap, kPlotCap)));
            max_ply = std::max(max_ply, ply);
            ++point_count;
        }
    }
    if (point_count == 0) {
        plot_message(cr, "No scores yet", left, plot_w, top, plot_h);
        return;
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

    const double zero_y = y_of(0);

    cr->set_source_rgba(0.0, 0.0, 0.0, 0.5);
    cr->set_line_width(0.5);
    cr->move_to(left, zero_y);
    cr->line_to(left + plot_w, zero_y);
    cr->stroke();

    for (const auto& curve : m_curves) {
        if (curve.points.empty()) continue;

        cr->set_source_rgba(curve.color.get_red(), curve.color.get_green(), curve.color.get_blue(),
                            curve.color.get_alpha());
        cr->set_line_width(1.5);
        for (size_t i = 0; i < curve.points.size(); ++i) {
            const double x = x_of(curve.points[i].first);
            const double y = y_of(curve.points[i].second);
            if (i == 0) cr->move_to(x, y);
            else cr->line_to(x, y);
        }
        cr->stroke();

        for (const auto& [ply, cp] : curve.points) {
            cr->arc(x_of(ply), y_of(cp), 2.5, 0.0, kTwoPi);
            cr->fill();
        }
    }
}
