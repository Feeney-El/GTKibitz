#pragma once

#include <gdkmm/rgba.h>
#include <gtkmm/drawingarea.h>
#include <cairomm/cairomm.h>
#include <utility>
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

private:
    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);

    std::vector<Curve> m_curves;
};
