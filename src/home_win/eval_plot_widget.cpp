#include "eval_plot_widget.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

#include <gdkmm/cursor.h>
#include <gdkmm/general.h>
#include <gdk/gdkkeysyms.h>
#include <gtkmm/eventcontrollerfocus.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/gestureclick.h>

namespace {
constexpr int kPlotCap = 1000;
constexpr double kTwoPi = 6.283185307179586;
// How far, in pixels, the pointer may be from a ply's x and still pick it.
constexpr double kHitRadius = 12.0;

std::string pawns_label(int centipawns) {
    if (centipawns == 0) return "0";
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%+.1f", centipawns / 100.0);
    return buf;
}

// Secondary text and guide marks are derived from the theme foreground so they
// remain visible without embedding a light/dark palette in the custom plot.
Gdk::RGBA with_alpha(Gdk::RGBA color, double alpha) {
    color.set_alpha(alpha);
    return color;
}

// Centred theme-colored message in the plot area, for the states with nothing to draw yet.
void plot_message(const Cairo::RefPtr<Cairo::Context>& cr, const Gdk::RGBA& color,
                  const std::string& text, double left, double plot_w, double top, double plot_h) {
    Gdk::Cairo::set_source_rgba(cr, color);
    Cairo::TextExtents ext;
    cr->get_text_extents(text, ext);
    cr->move_to(left + (plot_w - ext.width) / 2.0, top + plot_h / 2.0);
    cr->show_text(text);
}
}

EvalPlotWidget::EvalPlotWidget() {
    set_size_request(-1, 180);
    add_css_class("view");
    // The chart is a board control too: once it has focus, Left/Right step through the game like
    // the move list. It is not a text view, so it needs focusability explicitly.
    set_focusable(true);
    set_draw_func(sigc::mem_fun(*this, &EvalPlotWidget::on_draw));

    auto motion = Gtk::EventControllerMotion::create();
    motion->signal_motion().connect(sigc::mem_fun(*this, &EvalPlotWidget::on_motion));
    motion->signal_leave().connect(sigc::mem_fun(*this, &EvalPlotWidget::on_leave));
    add_controller(motion);

    auto click = Gtk::GestureClick::create();
    click->signal_pressed().connect(sigc::mem_fun(*this, &EvalPlotWidget::on_pressed));
    add_controller(click);

    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        sigc::mem_fun(*this, &EvalPlotWidget::on_key_pressed), false);
    add_controller(keys);

    auto focus = Gtk::EventControllerFocus::create();
    focus->signal_enter().connect(sigc::mem_fun(*this, &EvalPlotWidget::on_focus_enter));
    focus->signal_leave().connect(sigc::mem_fun(*this, &EvalPlotWidget::on_focus_leave));
    add_controller(focus);
}

void EvalPlotWidget::set_current_ply(int ply) {
    if (ply == m_current_ply) return;
    m_current_ply = ply;
    queue_draw();
}

void EvalPlotWidget::show(std::vector<Curve> curves) {
    m_curves = std::move(curves);
    std::set<int> plies;
    for (const auto& curve : m_curves) {
        for (const auto& point : curve.points) plies.insert(point.first);
    }
    m_plies.assign(plies.begin(), plies.end());
    m_hover_ply = -1;
    queue_draw();
}

double EvalPlotWidget::x_of_ply(int ply) const {
    return m_layout.left + m_layout.plot_w * ply / m_layout.max_ply;
}

int EvalPlotWidget::ply_at(double x, double y) const {
    if (!m_layout.valid || m_plies.empty()) return -1;
    if (y < m_layout.top || y > m_layout.top + m_layout.plot_h) return -1;
    int best = -1;
    double best_distance = kHitRadius;
    for (int ply : m_plies) {
        const double distance = std::abs(x_of_ply(ply) - x);
        if (distance < best_distance) {
            best_distance = distance;
            best = ply;
        }
    }
    return best;
}

void EvalPlotWidget::on_motion(double x, double y) {
    const int ply = ply_at(x, y);
    set_cursor(ply >= 0 ? Gdk::Cursor::create("pointer") : Glib::RefPtr<Gdk::Cursor>());
    if (ply == m_hover_ply) return;
    m_hover_ply = ply;
    queue_draw();
}

void EvalPlotWidget::on_leave() {
    set_cursor(Glib::RefPtr<Gdk::Cursor>());
    if (m_hover_ply < 0) return;
    m_hover_ply = -1;
    queue_draw();
}

void EvalPlotWidget::on_pressed(int, double x, double y) {
    // A press anywhere in the chart focuses it, so the arrow keys work right after a click even
    // when the click did not land on a scored ply.
    grab_focus();
    const int ply = ply_at(x, y);
    if (ply >= 0) m_ply_clicked.emit(ply);
}

bool EvalPlotWidget::on_key_pressed(guint keyval, guint, Gdk::ModifierType) {
    if (keyval != GDK_KEY_Left && keyval != GDK_KEY_Right) return false;
    m_step_requested.emit(keyval == GDK_KEY_Left ? -1 : 1);
    return true;
}

void EvalPlotWidget::on_focus_enter() {
    m_has_focus = true;
    queue_draw();
}

void EvalPlotWidget::on_focus_leave() {
    m_has_focus = false;
    queue_draw();
}

void EvalPlotWidget::on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) {
    m_layout.valid = false;
    if (width <= 0 || height <= 0) return;

    const Gdk::RGBA foreground = get_color();
    const Gdk::RGBA secondary = with_alpha(foreground, 0.72);
    const Gdk::RGBA guide = with_alpha(foreground, 0.5);
    const Gdk::RGBA current_guide = with_alpha(foreground, 0.8);
    const Gdk::RGBA hover_guide = with_alpha(foreground, 0.35);

    // Focus ring at the edge, away from the axes' margins, so it survives early returns below.
    if (m_has_focus) {
        Gdk::Cairo::set_source_rgba(cr, foreground);
        cr->set_line_width(2.0);
        cr->rectangle(1.0, 1.0, width - 2.0, height - 2.0);
        cr->stroke();
    }

    const double left = 44.0, right = 12.0, top = 14.0, bottom = 22.0;
    const double plot_w = width - left - right;
    const double plot_h = height - top - bottom;
    if (plot_w <= 10.0 || plot_h <= 10.0) return;

    cr->set_font_size(10.0);

    if (m_curves.empty()) {
        plot_message(cr, secondary, "Press Evaluation on an engine card", left, plot_w, top, plot_h);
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
        plot_message(cr, secondary, "No scores yet", left, plot_w, top, plot_h);
        return;
    }
    // The axis reaches the selected ply, so its line is on the chart even past the last score.
    if (m_current_ply >= 0) max_ply = std::max(max_ply, m_current_ply);
    const int half = std::min(kPlotCap, std::max(200, ((max_abs + 199) / 200) * 200));
    m_layout = Layout{true, left, top, plot_w, plot_h, max_ply};

    auto x_of = [&](int ply) { return x_of_ply(ply); };
    auto y_of = [&](int cp) {
        const int c = std::clamp(cp, -half, half);
        return top + plot_h * (half - c) / (2.0 * half);
    };

    for (int v = -half; v <= half; v += half / 2) {
        const double y = y_of(v);

        const std::string label = pawns_label(v);
        Cairo::TextExtents ext;
        cr->get_text_extents(label, ext);
        Gdk::Cairo::set_source_rgba(cr, secondary);
        cr->move_to(left - ext.width - 6.0, y + 3.0);
        cr->show_text(label);
    }

    const int ply_step = std::max(1, (max_ply + 7) / 8);
    for (int ply = 0; ply <= max_ply; ply += ply_step) {
        const std::string label = std::to_string(ply);
        Cairo::TextExtents ext;
        cr->get_text_extents(label, ext);
        Gdk::Cairo::set_source_rgba(cr, secondary);
        cr->move_to(x_of(ply) - ext.width / 2.0, height - 6.0);
        cr->show_text(label);
    }

    const double zero_y = y_of(0);

    Gdk::Cairo::set_source_rgba(cr, guide);
    cr->set_line_width(0.5);
    cr->move_to(left, zero_y);
    cr->line_to(left + plot_w, zero_y);
    cr->stroke();

    for (const auto& curve : m_curves) {
        if (curve.points.empty()) continue;

        Gdk::RGBA curve_color = curve.color;
        Gdk::Cairo::set_source_rgba(cr, curve_color);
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

    // The selected ply: a solid line, following the move list selection.
    if (m_current_ply >= 0) {
        const double cx = x_of(m_current_ply);
        Gdk::RGBA selected_color = current_guide;
        Gdk::Cairo::set_source_rgba(cr, selected_color);
        cr->set_line_width(1.5);
        cr->move_to(cx, top);
        cr->line_to(cx, top + plot_h);
        cr->stroke();
    }

    // Hovered ply: a thin vertical guide, and a ring on each curve's point at that ply.
    if (m_hover_ply >= 0) {
        const double hx = x_of(m_hover_ply);
        Gdk::RGBA hover_color = hover_guide;
        Gdk::Cairo::set_source_rgba(cr, hover_color);
        cr->set_line_width(1.0);
        cr->move_to(hx, top);
        cr->line_to(hx, top + plot_h);
        cr->stroke();

        for (const auto& curve : m_curves) {
            for (const auto& [ply, cp] : curve.points) {
                if (ply != m_hover_ply) continue;
                Gdk::RGBA curve_color = curve.color;
                curve_color.set_alpha(1.0);
                Gdk::Cairo::set_source_rgba(cr, curve_color);
                cr->set_line_width(2.0);
                cr->arc(hx, y_of(cp), 5.0, 0.0, kTwoPi);
                cr->stroke();
            }
        }
    }
}
