#pragma once

#include "CatRenderer.hpp"
#include "CodexActivity.hpp"
#include "../../shared/CodexPose.hpp"

namespace CodexAnimation {

inline void drawStatus(cairo_t* cr, CodexFrame frame, const CatSettings& settings, const SkinSpec& skin) {
    const bool working = frame.phase == CodexPhase::Working;
    const double t = frame.elapsed;
    const double alpha = statusOpacity(frame);
    if (alpha <= 0.01) return;
    constexpr double pi = 3.141592653589793;
    const double width = working ? 60 : 32;
    const double x = skin.renderStyle == SkinRenderStyle::Douni ? 101 : 271;
    const double y = 82 + 1.4 * std::sin(t * 3.4);
    cairo_save(cr);
    cairo_translate(cr, settings.flipHorizontal ? CatPhysics::CanvasWidth - x : x, y);
    const double scale = 0.86 + 0.14 * alpha;
    cairo_scale(cr, scale, scale);
    cairo_move_to(cr, -width * 0.33, 8);
    cairo_line_to(cr, -width * 0.37 - 3, 16);
    cairo_line_to(cr, -width * 0.10, 8);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, working ? 0.5 : 0.56, working ? 0.42 : 0.72, working ? 0.75 : 0.27, alpha);
    cairo_fill(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, width / 2 - 9, -4, 9, -pi / 2, 0);
    cairo_arc(cr, width / 2 - 9, 4, 9, 0, pi / 2);
    cairo_arc(cr, -width / 2 + 9, 4, 9, pi / 2, pi);
    cairo_arc(cr, -width / 2 + 9, -4, 9, pi, 3 * pi / 2);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 0.11, working ? 0.10 : 0.18, working ? 0.20 : 0.11, alpha);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, working ? 0.58 : 0.63, working ? 0.51 : 0.79, working ? 0.84 : 0.30, alpha);
    cairo_set_line_width(cr, 1.3);
    cairo_stroke(cr);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    if (working) {
        cairo_set_source_rgba(cr, 0.79, 0.72, 1, alpha);
        cairo_set_line_width(cr, 1.6);
        cairo_move_to(cr, -20, -3.5);
        cairo_line_to(cr, -16, 0);
        cairo_line_to(cr, -20, 3.5);
        cairo_move_to(cr, -13, 4);
        cairo_line_to(cr, -8, 4);
        cairo_stroke(cr);
        for (int i = 0; i < 3; ++i) {
            const double glow = (1.0 + std::sin(t * 7.8 - i * 1.45)) / 2.0;
            cairo_set_source_rgba(cr, 0.84, 0.77, 1, alpha * (0.34 + 0.66 * glow));
            cairo_arc(cr, 3 + i * 8, -2 * glow, 1.4 + glow * 0.8, 0, 2 * pi);
            cairo_fill(cr);
        }
    } else {
        cairo_set_source_rgba(cr, 0.79, 0.95, 0.43, alpha);
        cairo_set_line_width(cr, 2.5);
        cairo_move_to(cr, -6, 0);
        cairo_line_to(cr, -2, 4);
        cairo_line_to(cr, 6.5, -4.5);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}

}
