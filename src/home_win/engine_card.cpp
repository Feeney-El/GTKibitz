#include "engine_card.h"

#include "color_utils.h"

namespace {
constexpr int kActivityIndicatorSize = 24;
constexpr unsigned int kActivityFrameIntervalMs = 40;

// Shared lazily-loaded spinner animation so constructing multiple EngineCards does not decode
// the GIF repeatedly on startup.
GdkPixbufAnimation* shared_activity_animation() {
    static bool attempted = false;
    static GdkPixbufAnimation* animation = nullptr;
    if (!attempted) {
        attempted = true;
        GError* load_error = nullptr;
        animation = gdk_pixbuf_animation_new_from_file(
            "static/gifs/Dual Ball@1x-1.0s-200px-200px.gif", &load_error);
        if (load_error) g_error_free(load_error);
    }
    return animation;
}
}

EngineCard::EngineCard(const std::string& engine_name, const std::string& color_hex)
    : m_engine_name(engine_name) {
    m_title_label.set_text(engine_name);
    m_title_row.append(m_activity_image);
    m_title_row.append(m_title_label);
    set_label_widget(m_title_row);
    m_activity_image.set_size_request(kActivityIndicatorSize, kActivityIndicatorSize);
    m_activity_image.set_visible(false);

    set_child(m_body);
    m_body.set_margin(8);

    m_color_label.set_xalign(0.0);
    m_color_label.set_tooltip_text("Colour of this engine's best-move arrow on the board");
    m_color_button.set_tooltip_text("Pick the arrow colour for " + engine_name);
    m_color_connection = m_color_button.property_rgba().signal_changed().connect(
        sigc::mem_fun(*this, &EngineCard::on_color_changed));
    set_color(color_hex);

    m_color_row.append(m_color_label);
    m_color_row.append(m_color_button);

    m_status.set_xalign(0.0);
    m_status.set_wrap(true);
    m_status.set_text("Engine off");

    m_button.set_halign(Gtk::Align::START);
    m_button.signal_clicked().connect(sigc::mem_fun(*this, &EngineCard::on_button_clicked));

    m_plot_button.set_tooltip_text("Plot this engine's evaluation in the chart below");
    m_plot_connection = m_plot_button.signal_toggled().connect(
        sigc::mem_fun(*this, &EngineCard::on_plot_toggled));
    m_settings_button.signal_clicked().connect(sigc::mem_fun(*this, &EngineCard::on_settings_clicked));

    m_buttons.append(m_button);
    m_buttons.append(m_plot_button);
    m_buttons.append(m_settings_button);
    m_buttons.set_halign(Gtk::Align::START);

    m_body.append(m_color_row);
    m_body.append(m_status);
    m_body.append(m_buttons);
    m_body.append(m_pv_lines);
}

EngineCard::~EngineCard() {
    stop_activity_animation();
}

std::string EngineCard::color_hex() const {
    return hex_from_rgba(m_color_button.get_rgba());
}

void EngineCard::set_color(const std::string& color_hex) {
    m_color_connection.block();
    m_color_button.set_rgba(rgba_from_hex(color_hex, Gdk::RGBA("#1A73E8")));
    m_color_connection.unblock();
}

void EngineCard::set_running(bool running) {
    m_button.set_label(running ? "Stop engine" : "Start engine");
    if (running) {
        start_activity_animation();
    } else {
        stop_activity_animation();
        m_pv_lines.clear();
    }
}

void EngineCard::set_pv_lines(const std::vector<PvLine>& lines) {
    m_pv_lines.set_lines(lines);
}

void EngineCard::reset_pv_for_new_position() {
    m_pv_lines.reset_for_new_position();
}

void EngineCard::clear_pv_lines() {
    m_pv_lines.clear();
}

void EngineCard::set_board_flipped(bool flipped) {
    m_pv_lines.set_board_flipped(flipped);
}

void EngineCard::detach_popovers() {
    m_pv_lines.detach_preview();
}

void EngineCard::set_status(const std::string& text) {
    m_status.set_text(text);
}

void EngineCard::set_plot_active(bool active) {
    if (m_plot_button.get_active() == active) return;
    m_plot_connection.block();
    m_plot_button.set_active(active);
    m_plot_connection.unblock();
}

void EngineCard::on_color_changed() {
    m_color_changed(m_engine_name, color_hex());
}

void EngineCard::on_button_clicked() {
    m_toggle_requested(m_engine_name);
}

void EngineCard::on_plot_toggled() {
    m_plot_toggled(m_engine_name, m_plot_button.get_active());
}

void EngineCard::on_settings_clicked() {
    m_settings_requested(m_engine_name);
}

void EngineCard::start_activity_animation() {
    GdkPixbufAnimation* animation = shared_activity_animation();
    if (!animation || m_activity_iter) return;
    GTimeVal start_time{};
    const gint64 now = g_get_real_time();
    start_time.tv_sec = now / G_USEC_PER_SEC;
    start_time.tv_usec = now % G_USEC_PER_SEC;
    m_activity_iter = gdk_pixbuf_animation_get_iter(animation, &start_time);
    if (!m_activity_iter) return;

    m_activity_image.set_visible(true);
    show_activity_frame();
    m_activity_connection = Glib::signal_timeout().connect(
        sigc::mem_fun(*this, &EngineCard::advance_activity_animation), kActivityFrameIntervalMs);
}

void EngineCard::stop_activity_animation() {
    m_activity_connection.disconnect();
    if (m_activity_iter) {
        g_object_unref(m_activity_iter);
        m_activity_iter = nullptr;
    }
    m_activity_image.set_visible(false);
}

bool EngineCard::advance_activity_animation() {
    if (!m_activity_iter) return false;
    GTimeVal now_time{};
    const gint64 now = g_get_real_time();
    now_time.tv_sec = now / G_USEC_PER_SEC;
    now_time.tv_usec = now % G_USEC_PER_SEC;
    if (gdk_pixbuf_animation_iter_advance(m_activity_iter, &now_time)) show_activity_frame();
    return true;
}

void EngineCard::show_activity_frame() {
    if (!m_activity_iter) return;
    GdkPixbuf* frame = gdk_pixbuf_animation_iter_get_pixbuf(m_activity_iter);
    if (!frame) return;
    GdkPixbuf* scaled = gdk_pixbuf_scale_simple(
        frame, kActivityIndicatorSize, kActivityIndicatorSize, GDK_INTERP_BILINEAR);
    if (!scaled) return;
    const GdkMemoryFormat format = gdk_pixbuf_get_has_alpha(scaled)
        ? GDK_MEMORY_R8G8B8A8 : GDK_MEMORY_R8G8B8;
    GBytes* pixels = g_bytes_new(gdk_pixbuf_get_pixels(scaled), gdk_pixbuf_get_byte_length(scaled));
    GdkTexture* texture = gdk_memory_texture_new(
        gdk_pixbuf_get_width(scaled), gdk_pixbuf_get_height(scaled), format, pixels,
        gdk_pixbuf_get_rowstride(scaled));
    g_bytes_unref(pixels);
    gtk_image_set_from_paintable(m_activity_image.gobj(), GDK_PAINTABLE(texture));
    g_object_unref(texture);
    g_object_unref(scaled);
}
