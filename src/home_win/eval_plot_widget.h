#pragma once

#include <gdkmm/rgba.h>
#include <sigc++/sigc++.h>
#include <gtkmm/drawingarea.h>
#include <cairomm/cairomm.h>
#include <utility>
#include <vector>
#include <vector>

// The Analyze tab's evaluation chart: White's score against the plies since the position was
// loaded, one curve per engine the user asked to plot, each in that engine's own colour so several
// engines can be read together on one set of axes.
class EvalPlotWidget : public Gtk::DrawingArea {
public:
    struct Curve {
        Gdk::RGBA color;
        // One point per ply, in ascending ply order: (plies since the load, White centipawns).
        std::vector<std::pair<int, int>> points;
    };

    EvalPlotWidget();

    // Replaces the whole chart with these curves, drawn in this order.
    void show(std::vector<Curve> curves);

    // The ply the board is showing: drawn as a solid vertical line. -1 draws none.
    void set_current_ply(int ply);

    // Emitted when the user clicks the chart near a scored ply; carries that ply.
    sigc::signal<void(int)>& signal_ply_clicked() { return m_ply_clicked; }

private:
    // Where the last draw put the axes, so pointer positions map back to plies.
    struct Layout {
        bool valid = false;
        double left = 0.0, top = 0.0, plot_w = 0.0, plot_h = 0.0;
        int max_ply = 1;
    };

    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);
    void on_motion(double x, double y);
    void on_leave();
    void on_pressed(int n_press, double x, double y);
    // The scored ply nearest the pointer's x, or -1 when none is close enough.
    int ply_at(double x, double y) const;
    double x_of_ply(int ply) const;

    std::vector<Curve> m_curves;
    std::vector<int> m_plies; // every ply that has a point on any curve, ascending
    Layout m_layout;
    int m_hover_ply = -1;
    int m_current_ply = -1;
    sigc::signal<void(int)> m_ply_clicked;
};
