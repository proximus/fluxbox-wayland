// Font.cc - fluxbox font names rendered with pango.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Font.hh"
#include "StringUtil.hh"

#include <pango/pangocairo.h>
#include <cctype>
#include <cmath>

namespace fbwl {

Justify parseJustify(const std::string &s, Justify def) {
    std::string l = toLower(trim(s));
    if (l == "left")
        return Justify::Left;
    if (l == "center" || l == "centre")
        return Justify::Center;
    if (l == "right")
        return Justify::Right;
    return def;
}

namespace {

// Text is measured without a scale and drawn at the monitor's: both with
// the metrics not hinted (glyph widths not rounded to device pixels), so
// text is as wide drawn at any scale as measured. Hinted, at 1.25 a
// label measured 104 pixels was drawn 106.4 wide, and a menu item exactly
// as wide as its widest label ended in "..." (as GTK 4 does at fractional
// scales; the glyphs' own hinting is kept)
const cairo_font_options_t *textOptions() {
    static cairo_font_options_t *o = nullptr;
    if (!o) {
        o = cairo_font_options_create();
        cairo_font_options_set_hint_metrics(o, CAIRO_HINT_METRICS_OFF);
    }
    return o;
}

PangoContext *measureContext() {
    static PangoContext *ctx = nullptr;
    if (!ctx) {
        PangoFontMap *fm = pango_cairo_font_map_get_default();
        ctx = pango_font_map_create_context(fm);
        pango_cairo_context_set_resolution(ctx, 96.0);
        pango_cairo_context_set_font_options(ctx, textOptions());
    }
    return ctx;
}

bool allDigits(const std::string &s) {
    if (s.empty())
        return false;
    for (char c : s)
        if (!std::isdigit(static_cast<unsigned char>(c)) && c != '.')
            return false;
    return true;
}

void applyStyleWord(PangoFontDescription *d, const std::string &w_in) {
    std::string w = toLower(trim(w_in));
    if (w == "bold" || w == "weight=bold")
        pango_font_description_set_weight(d, PANGO_WEIGHT_BOLD);
    else if (w == "medium" || w == "weight=medium")
        pango_font_description_set_weight(d, PANGO_WEIGHT_MEDIUM);
    else if (w == "light" || w == "weight=light")
        pango_font_description_set_weight(d, PANGO_WEIGHT_LIGHT);
    else if (w == "italic" || w == "slant=italic")
        pango_font_description_set_style(d, PANGO_STYLE_ITALIC);
    else if (w == "oblique" || w == "slant=oblique")
        pango_font_description_set_style(d, PANGO_STYLE_OBLIQUE);
    else if (w.rfind("size=", 0) == 0) {
        if (auto v = toDouble(w.substr(5)))
            pango_font_description_set_size(d, static_cast<int>(*v * PANGO_SCALE));
    } else if (w.rfind("pixelsize=", 0) == 0) {
        if (auto v = toDouble(w.substr(10)))
            pango_font_description_set_absolute_size(d, *v * PANGO_SCALE);
    }
}

PangoFontDescription *parseSpec(const std::string &spec_in) {
    PangoFontDescription *d = pango_font_description_new();
    pango_font_description_set_family(d, "sans");
    pango_font_description_set_size(d, 9 * PANGO_SCALE);

    std::string spec = trim(spec_in);
    // fluxbox allows a list of fonts separated by '|', use the first one
    if (size_t bar = spec.find('|'); bar != std::string::npos)
        spec = trim(spec.substr(0, bar));
    if (spec.empty() || spec == "fixed")
        return d;

    if (spec[0] == '-') {
        // XLFD: -foundry-family-weight-slant-setwidth-addstyle-pixel-point-...
        auto f = split(spec, '-', false);
        // split drops leading empty element only if skip_empty, so index from 1
        if (f.size() > 2 && f[2] != "*" && !f[2].empty())
            pango_font_description_set_family(d, f[2].c_str());
        if (f.size() > 3)
            applyStyleWord(d, f[3]);
        if (f.size() > 4 && (f[4] == "i" || f[4] == "o"))
            pango_font_description_set_style(d, PANGO_STYLE_ITALIC);
        if (f.size() > 7 && allDigits(f[7]))
            pango_font_description_set_absolute_size(d, std::stod(f[7]) * PANGO_SCALE);
        else if (f.size() > 8 && allDigits(f[8]))
            pango_font_description_set_size(d, static_cast<int>(std::stod(f[8]) / 10.0 * PANGO_SCALE));
        return d;
    }

    auto parts = split(spec, ':', true);
    std::string family = parts.empty() ? spec : parts[0];
    // "family-size" form (xft short form)
    size_t dash = family.find_last_of('-');
    if (dash != std::string::npos && dash > 0 && allDigits(family.substr(dash + 1))) {
        pango_font_description_set_size(
            d, static_cast<int>(std::stod(family.substr(dash + 1)) * PANGO_SCALE));
        family = family.substr(0, dash);
    }
    // X core names like "lucidasans" are usually not known to fontconfig;
    // map the well known ones to something similar.
    std::string lf = toLower(family);
    if (lf == "lucidasans" || lf == "lucida" || lf == "helvetica")
        family = "sans";
    else if (lf == "lucidatypewriter" || lf == "courier")
        family = "monospace";
    else if (lf == "times")
        family = "serif";
    if (!family.empty())
        pango_font_description_set_family(d, family.c_str());
    for (size_t i = 1; i < parts.size(); ++i)
        for (const auto &w : split(parts[i], ','))
            applyStyleWord(d, w);
    return d;
}

PangoLayout *makeLayout(cairo_t *cr, PangoFontDescription *desc, const std::string &text) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    pango_cairo_context_set_resolution(pango_layout_get_context(l), 96.0);
    pango_cairo_context_set_font_options(pango_layout_get_context(l), textOptions());
    pango_layout_context_changed(l);
    pango_layout_set_font_description(l, desc);
    pango_layout_set_single_paragraph_mode(l, TRUE);
    pango_layout_set_text(l, text.c_str(), -1);
    return l;
}

} // namespace

Font::Font() { load("sans-9"); }
Font::Font(const std::string &spec) { load(spec); }
Font::Font(const Font &o) { *this = o; }
Font &Font::operator=(const Font &o) {
    if (this == &o)
        return *this;
    if (m_desc)
        pango_font_description_free(m_desc);
    m_spec = o.m_spec;
    m_desc = o.m_desc ? pango_font_description_copy(o.m_desc) : nullptr;
    m_height = o.m_height;
    m_ascent = o.m_ascent;
    effect = o.effect;
    effectColor = o.effectColor;
    shadowX = o.shadowX;
    shadowY = o.shadowY;
    return *this;
}
Font::~Font() {
    if (m_desc)
        pango_font_description_free(m_desc);
}

void Font::load(const std::string &spec) {
    if (m_desc)
        pango_font_description_free(m_desc);
    m_spec = spec;
    m_desc = parseSpec(spec);
    m_height = m_ascent = -1;
}

std::string Font::pangoDescription() const {
    char *s = pango_font_description_to_string(m_desc);
    std::string r = s;
    g_free(s);
    return r;
}

void Font::measure() const {
    if (m_height >= 0)
        return;
    PangoFontMetrics *m = pango_context_get_metrics(measureContext(), m_desc, nullptr);
    int asc = pango_font_metrics_get_ascent(m);
    int desc = pango_font_metrics_get_descent(m);
    pango_font_metrics_unref(m);
    m_ascent = static_cast<int>(std::ceil(asc / double(PANGO_SCALE)));
    m_height = m_ascent + static_cast<int>(std::ceil(desc / double(PANGO_SCALE)));
}

int Font::height() const {
    measure();
    return m_height;
}

int Font::ascent() const {
    measure();
    return m_ascent;
}

int Font::textWidth(const std::string &utf8) const {
    PangoLayout *l = pango_layout_new(measureContext());
    pango_layout_set_font_description(l, m_desc);
    pango_layout_set_text(l, utf8.c_str(), -1);
    int w, h;
    pango_layout_get_pixel_size(l, &w, &h);
    g_object_unref(l);
    return w;
}

void Font::draw(cairo_t *cr, const std::string &utf8, double x, double y, const Color &color) const {
    PangoLayout *l = makeLayout(cr, m_desc, utf8);
    int baseline = pango_layout_get_baseline(l) / PANGO_SCALE;
    double ty = y + ascent() - baseline;
    auto paint = [&](double px, double py, const Color &c) {
        cairo_set_source_rgba(cr, c.rf(), c.gf(), c.bf(), c.af());
        cairo_move_to(cr, px, py);
        pango_cairo_show_layout(cr, l);
    };
    if (effect == Effect::Shadow) {
        paint(x + shadowX, ty + shadowY, effectColor);
    } else if (effect == Effect::Halo) {
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx || dy)
                    paint(x + dx, ty + dy, effectColor);
    }
    paint(x, ty, color);
    g_object_unref(l);
}

bool Font::drawInBox(cairo_t *cr, const std::string &utf8, double x, double y, double w,
                     double h, Justify j, const Color &color, int padding) const {
    double avail = w - 2 * padding;
    if (avail <= 0)
        return utf8.empty();
    PangoLayout *l = makeLayout(cr, m_desc, utf8);
    pango_layout_set_width(l, static_cast<int>(avail * PANGO_SCALE));
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    int tw, th;
    pango_layout_get_pixel_size(l, &tw, &th);
    double tx = x + padding;
    if (j == Justify::Center)
        tx = x + (w - tw) / 2.0;
    else if (j == Justify::Right)
        tx = x + w - padding - tw;
    double ty = y + std::floor((h - height()) / 2.0);
    int baseline = pango_layout_get_baseline(l) / PANGO_SCALE;
    ty += ascent() - baseline;

    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    auto paint = [&](double px, double py, const Color &c) {
        cairo_set_source_rgba(cr, c.rf(), c.gf(), c.bf(), c.af());
        cairo_move_to(cr, px, py);
        pango_cairo_show_layout(cr, l);
    };
    if (effect == Effect::Shadow) {
        paint(tx + shadowX, ty + shadowY, effectColor);
    } else if (effect == Effect::Halo) {
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx || dy)
                    paint(tx + dx, ty + dy, effectColor);
    }
    paint(tx, ty, color);
    cairo_restore(cr);
    bool all = !pango_layout_is_ellipsized(l);
    g_object_unref(l);
    return all;
}

} // namespace fbwl
