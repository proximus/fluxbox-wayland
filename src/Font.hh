// Font.hh - fluxbox font names rendered with pango.
//
// Accepts the forms used in fluxbox styles:
//   "sans-8", "lucidasans-10:bold", "DejaVu Sans:size=9:italic",
//   XLFD "-*-helvetica-bold-r-normal-*-12-*-*-*-*-*-*-*"
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Color.hh"

#include <cairo.h>
#include <memory>
#include <string>

typedef struct _PangoFontDescription PangoFontDescription;

namespace fbwl {

enum class Justify { Left, Center, Right };
Justify parseJustify(const std::string &s, Justify def = Justify::Left);

class Font {
public:
    Font();
    explicit Font(const std::string &spec);
    Font(const Font &o);
    Font &operator=(const Font &o);
    ~Font();

    void load(const std::string &spec);
    const std::string &spec() const { return m_spec; }
    std::string pangoDescription() const;

    // Logical sizes in user (unscaled) pixels.
    int height() const;
    int ascent() const;
    int textWidth(const std::string &utf8) const;

    // Draws text with the top of the line box at y.
    void draw(cairo_t *cr, const std::string &utf8, double x, double y,
              const Color &color) const;

    // Draws text into a box with justification, eliding with "..." when it
    // does not fit. Vertically centred. Whether all of it was shown (as it
    // is drawn: at the scale of cr).
    bool drawInBox(cairo_t *cr, const std::string &utf8, double x, double y,
                   double w, double h, Justify j, const Color &color,
                   int padding = 0) const;
    // whether drawInBox shows all of it (does not elide)
    bool fitsIn(const std::string &utf8, double w, int padding = 0) const {
        return textWidth(utf8) <= w - 2 * padding;
    }

    // optional effects (fluxbox *.font.effect)
    enum class Effect { None, Shadow, Halo };
    Effect effect = Effect::None;
    Color effectColor = Color::rgb(0, 0, 0);
    int shadowX = 2, shadowY = 2;

private:
    void measure() const;
    std::string m_spec;
    PangoFontDescription *m_desc = nullptr;
    mutable int m_height = -1, m_ascent = -1;
};

} // namespace fbwl
