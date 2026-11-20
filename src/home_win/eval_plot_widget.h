#pragma once

#include <gtkmm/drawingarea.h>
#include <cairomm/cairomm.h>
#include <utility>
#include <vector>

class EvalPlotWidget : public Gtk::DrawingArea {
public:
    EvalPlotWidget();

    // Same ply twice replaces the earlier value.
    void add_point(int ply, int white_centipawns);
    void clear();

private:
    void on_draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height);

    std::vector<std::pair<int, int>> m_points;
};
