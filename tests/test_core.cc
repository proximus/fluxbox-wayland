// test_core.cc - unit tests for the parsers and the theme code.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Corners.hh"
#include "AdaptiveSync.hh"
#include "AppsEdit.hh"
#include "AudioCommands.hh"
#include "MediaPlayers.hh"
#include "DdcCommands.hh"
#include "MimeDefaults.hh"
#include "Programs.hh"
#include "AppsFile.hh"
#include "Color.hh"
#include "CommandParser.hh"
#include "Config.hh"
#include "KeyboardConfig.hh"
#include "KeysParser.hh"
#include "LineEdit.hh"
#include "MenuFile.hh"
#include "IconTheme.hh"
#include "ClipboardPolicy.hh"
#include "DefaultFiles.hh"
#include "DesktopApps.hh"
#include "FocusProtection.hh"
#include "IdlePolicy.hh"
#include "InputConfig.hh"
#include "Image.hh"
#include "OutputModes.hh"
#include "HeldBuffers.hh"
#include "Hdr.hh"
#include "RefreshStats.hh"
#include "ResizeDirection.hh"
#include "ResourceDB.hh"
#include "SlitLayout.hh"
#include "Spawn.hh"
#include "StringUtil.hh"
#include "Texture.hh"
#include "Theme.hh"
#include "ToolbarSettings.hh"
#include "Trace.hh"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <cmath>
#include <map>
#include <set>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace fbwl;

static int failures = 0, checks = 0;
#define CHECK(cond)                                                                 \
    do {                                                                            \
        ++checks;                                                                   \
        if (!(cond)) {                                                              \
            ++failures;                                                             \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                           \
    } while (0)
#define CHECK_EQ(a, b)                                                                       \
    do {                                                                                     \
        ++checks;                                                                            \
        auto va = (a);                                                                       \
        auto vb = (b);                                                                       \
        if (!(va == vb)) {                                                                   \
            ++failures;                                                                      \
            fprintf(stderr, "%s:%d: CHECK_EQ failed: %s != %s\n", __FILE__, __LINE__, #a, #b); \
        }                                                                                    \
    } while (0)

static void testResourceDB() {
    ResourceDB db;
    db.merge("window.title.focus: flat gradient\n"
             "*textColor: grey85\n"
             "*Font: lucidasans-10\n"
             "menu*textColor: red\n"
             "! comment\n"
             "toolbar.clock.textColor:   white  \n"
             "multi: a \\\n b\n");
    CHECK_EQ(*db.get("window.title.focus"), std::string("flat gradient"));
    CHECK_EQ(*db.get("window.label.focus.textColor"), std::string("grey85"));
    CHECK_EQ(*db.get("toolbar.clock.textColor"), std::string("white"));
    CHECK_EQ(*db.get("menu.frame.textColor"), std::string("red")); // more specific wildcard wins
    CHECK_EQ(*db.get("window.font"), std::string("lucidasans-10"));  // class "Font" match
    CHECK(!db.get("window.title.unfocus"));
    CHECK_EQ(*db.get("multi"), std::string("a  b"));
    // later entries override
    db.merge("*textColor: black\n");
    CHECK_EQ(*db.get("window.label.focus.textColor"), std::string("black"));
}

// fluxbox' round corners: the names, what is cut out
static void testCorners() {
    CHECK(parseCorners("TopLeft TopRight") == (CornerTopLeft | CornerTopRight));
    CHECK(parseCorners("bottomright BottomLeft") == (CornerBottomLeft | CornerBottomRight));
    CHECK(parseCorners("") == 0 && parseCorners("Left") == 0);
    unsigned all = CornerTopLeft | CornerTopRight | CornerBottomLeft | CornerBottomRight;
    // the corner pixel goes, one well inside the quarter circle stays
    double r = kCornerRadius;
    CHECK(inCutCorner(0.5, 0.5, 200, 100, all, r));
    CHECK(!inCutCorner(4.5, 4.5, 200, 100, all, r));
    CHECK(inCutCorner(199.5, 0.5, 200, 100, all, r) && inCutCorner(0.5, 99.5, 200, 100, all, r) &&
          inCutCorner(199.5, 99.5, 200, 100, all, r));
    // only the corners asked for, nothing along the edges
    CHECK(!inCutCorner(199.5, 0.5, 200, 100, CornerTopLeft, r));
    CHECK(!inCutCorner(100, 0.5, 200, 100, all, r) && !inCutCorner(0.5, 50, 200, 100, all, r));
    // a box lower than the radius (a handle) with the frame's: its corner
    // pixel goes as in a big one
    CHECK(inCutCorner(0.5, 6.5, 200, 7, CornerBottomLeft, r) && !inCutCorner(4.5, 2.5, 200, 7, CornerBottomLeft, r));
    // like fluxbox' 8x8 masks: the first row loses about 6 pixels, the
    // sixth about none
    int row0 = 0, row5 = 0;
    for (int x = 0; x < 8; ++x) {
        row0 += inCutCorner(x + 0.5, 0.5, 200, 100, CornerTopLeft, r);
        row5 += inCutCorner(x + 0.5, 5.5, 200, 100, CornerTopLeft, r);
    }
    CHECK(row0 >= 5 && row0 <= 6 && row5 <= 1);
    // a box smaller than two radii: a smaller radius, the middle kept
    CHECK(cornerRadius(10, 10, r) == 5 && cornerRadius(200, 100, r) == r && cornerRadius(200, 100, 16) == 16);
    CHECK(!inCutCorner(5, 5, 10, 10, all, cornerRadius(10, 10, r)) &&
          inCutCorner(0.2, 0.2, 10, 10, all, cornerRadius(10, 10, r)));
    // the names written back (the Round Corners menu)
    CHECK(cornersName(CornerTopLeft | CornerBottomRight) == "TopLeft BottomRight" && cornersName(0).empty());
    CHECK(parseCorners(cornersName(all)) == all);
    // the overlay: one key changed, the rest of the file (comments, other
    // keys) kept; a new key at the end; a new file with its header
    {
        std::string dir = "/tmp/fbwl-test-overlayfile"; // not testTheme's /tmp/fbwl-test-overlay
        std::string cmd = "rm -rf " + dir + " && mkdir -p " + dir;
        CHECK(system(cmd.c_str()) == 0);
        FILE *f = fopen((dir + "/overlay").c_str(), "w");
        fputs("! mine\nbackground: none\nwindow.roundCorners: TopLeft\nwindow.justify: left\n", f);
        fclose(f);
        CHECK(setFileResource(dir + "/overlay", "window.roundCorners", "TopLeft TopRight", "! header"));
        CHECK(setFileResource(dir + "/overlay", "menu.roundCorners.radius", "4", "! header"));
        CHECK_EQ(readFile(dir + "/overlay"), std::string("! mine\nbackground: none\nwindow.roundCorners:\tTopLeft TopRight\n"
                                                         "window.justify: left\nmenu.roundCorners.radius:\t4\n"));
        CHECK(setFileResource(dir + "/new", "toolbar.shaped", "true", "! header"));
        CHECK_EQ(readFile(dir + "/new"), std::string("! header\ntoolbar.shaped:\ttrue\n"));
        // taken out: its lines (a second one too), the rest kept
        FILE *g = fopen((dir + "/two").c_str(), "w");
        fputs("! mine\ntoolbar.roundCorners: TopLeft\nmenu.font: sans-10\ntoolbar.roundCorners: TopRight\n", g);
        fclose(g);
        CHECK(removeFileResource(dir + "/two", "toolbar.roundCorners"));
        CHECK_EQ(readFile(dir + "/two"), std::string("! mine\nmenu.font: sans-10\n"));
        CHECK(removeFileResource(dir + "/none", "toolbar.roundCorners") && !fileExists(dir + "/none"));
    }
    // the room round corners leave: none from the radius on, more the
    // closer a part is to the round edge
    CHECK(cornerInset(8, 8) == 0 && cornerInset(8, 20) == 0 && cornerInset(0, 1) == 0);
    CHECK(std::abs(cornerInset(24, 2) - (24 - std::sqrt(24.0 * 24 - 22.0 * 22))) < 1e-9);
    CHECK(cornerInset(24, 2) > cornerInset(24, 6) && cornerInset(24, 6) > 0);
    {
        int l = -1, rt = -1;
        // a title's content 2 in from the top left and right of a 300x200 frame, radius 24
        cornerInsets(300, 200, CornerTopLeft | CornerTopRight, 24, 2, 2, 296, 16, l, rt);
        CHECK(l == static_cast<int>(std::ceil(cornerInset(24, 2) - 2)) && l == rt && l > 0);
        // only the corners there: the top left one
        cornerInsets(300, 200, CornerTopLeft, 24, 2, 2, 296, 16, l, rt);
        CHECK(l > 0 && rt == 0);
        // far from the round edge (the bottom corners, a box at the top): none
        cornerInsets(300, 200, CornerBottomLeft | CornerBottomRight, 24, 2, 2, 296, 16, l, rt);
        CHECK(l == 0 && rt == 0);
    }
    // the apps file's [RoundCorners]: corners, a radius, none; the rest the
    // style's; a word it does not know: nothing
    {
        RoundCornersRule r;
        CHECK(parseRoundCornersRule("none", r) && r.cornersSet && r.corners == 0 && r.radius < 0);
        CHECK(parseRoundCornersRule("8", r) && !r.cornersSet && r.radius == 8);
        CHECK(parseRoundCornersRule("TopLeft topright 12", r) && r.cornersSet &&
              r.corners == (CornerTopLeft | CornerTopRight) && r.radius == 12);
        CHECK(parseRoundCornersRule("12 BottomLeft", r) && r.corners == CornerBottomLeft && r.radius == 12);
        RoundCornersRule keep = r;
        CHECK(!parseRoundCornersRule("TopLeft round", r) && r.corners == keep.corners && r.radius == keep.radius);
        CHECK(!parseRoundCornersRule("TopLeftTopRight", r)); // one name each
        CHECK(roundCornersRuleText(CornerTopLeft | CornerBottomRight, 8) == "TopLeft BottomRight 8" &&
              roundCornersRuleText(0, 8) == "none");
        CHECK(appsPropertyLine("roundcorners", "", "none") == "  [RoundCorners]\t{none}");
        CHECK(appsPropertyLine("parent", "", "focused") == "  [Parent]\t{focused}");
    }
    // fluxbox' toolbar.shaped table (and the slit's)
    CHECK(cornersOffEdges("BottomCenter") == (CornerTopLeft | CornerTopRight));
    CHECK(cornersOffEdges("TopLeft") == CornerBottomRight && cornersOffEdges("TopRight") == CornerBottomLeft);
    CHECK(cornersOffEdges("LeftTop") == CornerBottomRight && cornersOffEdges("leftbottom") == CornerTopRight);
    CHECK(cornersOffEdges("RightCenter") == (CornerTopLeft | CornerBottomLeft));
    CHECK(cornersOffEdges("RightBottom") == CornerTopLeft && cornersOffEdges("middle") == 0);
    // the style's radius: 16 cuts deeper than 8, 0 nothing
    CHECK(inCutCorner(3.5, 3.5, 200, 100, all, 16) && !inCutCorner(3.5, 3.5, 200, 100, all, r));
    CHECK(!inCutCorner(0.5, 0.5, 200, 100, all, cornerRadius(200, 100, 0)));
}

// Text is as wide drawn at any scale as measured: in a box exactly as wide
// as textWidth it is drawn whole, the same pixels as in a much wider box
// (with hinted metrics, at 1.25 it came out wider and ended in "...")
static void testTextFits() {
    auto draw = [](const Font &f, const std::string &s, double scale, int box_w) {
        int W = 400, H = 40;
        int pw = static_cast<int>(std::ceil(W * scale)), ph = static_cast<int>(std::ceil(H * scale));
        cairo_surface_t *su = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
        cairo_t *cr = cairo_create(su);
        cairo_scale(cr, scale, scale);
        f.drawInBox(cr, s, 0, 0, box_w, H, Justify::Left, Color::rgb(255, 255, 255), 0);
        cairo_destroy(cr);
        cairo_surface_flush(su);
        const unsigned char *d = cairo_image_surface_get_data(su);
        std::string px(reinterpret_cast<const char *>(d), static_cast<size_t>(cairo_image_surface_get_stride(su)) * ph);
        cairo_surface_destroy(su);
        return px;
    };
    for (const char *spec : {"sans 9", "sans 10", "sans bold 9", "serif 11", "monospace 9"}) {
        Font f(spec);
        for (const char *s : {"Window Radius: 10", "Toolbar Radius: 50", "Bottom Right", "fluxbox-wayland"})
            for (double scale : {1.0, 1.25, 1.5, 1.75}) {
                int w = f.textWidth(s);
                CHECK(draw(f, s, scale, w) == draw(f, s, scale, w + 100));
            }
    }
}

static void testColor() {
    auto c = Color::parse("rgb:6/9/c");
    CHECK(c && c->r == 0x66 && c->g == 0x99 && c->b == 0xcc);
    c = Color::parse("rgb:3/48/6");
    CHECK(c && c->r == 0x33 && c->g == 0x48 && c->b == 0x66);
    c = Color::parse("#ff8000");
    CHECK(c && c->r == 255 && c->g == 128 && c->b == 0);
    c = Color::parse("#fff");
    CHECK(c && c->r == 255 && c->b == 255);
    c = Color::parse("grey50");
    CHECK(c && c->r == 127);
    c = Color::parse("White");
    CHECK(c && c->r == 255);
    CHECK(Color::parse("Dark Slate Gray").has_value());
    CHECK(!Color::parse("notacolor").has_value());
    CHECK_EQ(Color::rgb(0, 8, 255).brighter().g, 38);
    CHECK_EQ(Color::rgb(100, 0, 0).darker().r, 75);
}

static void testTexture() {
    Texture t;
    t.setFromString("Raised Gradient Vertical Bevel2 Interlaced");
    CHECK(t.kind == Texture::Gradient && t.gradient == Texture::Vertical);
    CHECK(t.bevel == Texture::Raised && t.bevelType == 2 && t.interlaced);
    t.setFromString("flatcrossdiagonalgradient");
    CHECK(t.kind == Texture::Gradient && t.gradient == Texture::CrossDiagonal && t.bevel == Texture::Flat);
    t.setFromString("ParentRelative");
    CHECK(t.isParentRelative());
    t.setFromString("sunken solid");
    CHECK(t.kind == Texture::Solid && t.bevel == Texture::Sunken);

    // render a gradient and check corner colors
    t.setFromString("flat gradient horizontal");
    t.color = Color::rgb(0, 0, 0);
    t.colorTo = Color::rgb(255, 255, 255);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 100, 10);
    cairo_t *cr = cairo_create(s);
    t.render(cr, 0, 0, 100, 10);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    auto *px = reinterpret_cast<uint32_t *>(cairo_image_surface_get_data(s));
    CHECK((px[0] & 0xff) < 5);
    CHECK((px[99] & 0xff) > 245);
    cairo_surface_destroy(s);
}

static void testKeys() {
    auto r = parseKeys("# comment\n"
                       "Mod1 Tab :NextWindow {groups} (workspace=[current])\n"
                       "OnTitlebar Double Mouse1 :Shade\n"
                       "OnWindow Mod1 Mouse3 :MacroCmd {Raise} {Focus} {StartResizing NearestCorner}\n"
                       "Control Mod1 Delete :Exit\n"
                       "176 :Exec amixer sset Master,0 1+\n"
                       "Mod4 1 :Tab 1\n"
                       "Mod4 x Mod4 y :Exec foo\n"
                       "resize: Left :ResizeHorizontal -10\n"
                       "Mod1 F1:Exec xterm\n"
                       "bogus_key_name :Exec x\n");
    CHECK_EQ(r.bindings.size(), size_t(9));
    CHECK_EQ(r.errors.size(), size_t(1));
    const auto &b0 = r.bindings[0];
    CHECK(b0.chain.size() == 1 && b0.chain[0].mods == MOD_MOD1 && b0.chain[0].keysym == XKB_KEY_Tab);
    CHECK_EQ(b0.command, std::string("NextWindow {groups} (workspace=[current])"));
    const auto &b1 = r.bindings[1];
    CHECK(b1.chain[0].type == KeyStep::MousePress && b1.chain[0].button == 1 && b1.chain[0].isDouble &&
          b1.chain[0].context == CTX_TITLEBAR);
    CHECK(r.bindings[2].chain[0].mods == MOD_MOD1 && r.bindings[2].chain[0].context == CTX_WINDOW);
    CHECK(r.bindings[3].chain[0].mods == (MOD_CONTROL | MOD_MOD1));
    CHECK_EQ(r.bindings[4].chain[0].keycode, 176u);
    CHECK_EQ(r.bindings[5].chain[0].keysym, uint32_t(XKB_KEY_1));
    CHECK_EQ(r.bindings[6].chain.size(), size_t(2));
    CHECK_EQ(r.bindings[7].mode, std::string("resize"));
    CHECK_EQ(r.bindings[8].command, std::string("Exec xterm"));
}

static void testCommandParser() {
    auto c = parseCommand("MacroCmd {Raise} {Focus} {StartResizing NearestCorner}");
    CHECK(c && c->name == "macrocmd" && c->children.size() == 3);
    CHECK(c->children[2].name == "startresizing" && c->children[2].args == "NearestCorner");
    c = parseCommand("If {Matches (name=xterm)} {Close} {Exec xterm}");
    CHECK(c && c->name == "if" && c->children.size() == 3);
    CHECK(c->children[0].name == "matches" && c->children[0].args == "(name=xterm)");
    CHECK(c->children[2].name == "exec" && c->children[2].args == "xterm");
    c = parseCommand("If {Not {Matches (minimized=yes)}} {Minimize}");
    CHECK(c && c->children[0].name == "not" && c->children[0].children.size() == 1);
    c = parseCommand("ToggleCmd {Exec a} {Exec b {c}}");
    CHECK(c && c->children.size() == 2 && c->children[1].args == "b {c}");
    c = parseCommand("Delay {Exec beep} 500000");
    CHECK(c && c->children.size() == 1 && c->args == "500000");
    c = parseCommand(":NextWindow {static groups} (iconhidden=no)");
    CHECK(c && c->name == "nextwindow" && c->args == "{static groups} (iconhidden=no)");
    CHECK(!parseCommand("   ").has_value());
}

static void testMenu() {
    std::string text = "[begin] (fluxbox)\n"
                       "  [exec] (Firefox)  {firefox}   </usr/share/icons/firefox.png>\n"
                       "#  [exec] (Disabled) {nope}\n"
                       "  [submenu] (Work)\n"
                       "    [exec] (Teams) {teams-for-linux}\n"
                       "    [exec] (Pulse) {/usr/bin/env A=$B /usr/local/pulse/pulseUi}\n"
                       "  [end]\n"
                       "  [nop] (-----)\n"
                       "  [submenu] (Wallpaper){}\n"
                       "    [wallpapers] (~/Pictures/wallpaper) {feh --bg-scale}\n"
                       "  [end]\n"
                       "  [separator]\n"
                       "  [exit] (Exit)\n"
                       "[end]\n";
    MenuFile m = parseMenuText(text);
    CHECK_EQ(m.title, std::string("fluxbox"));
    CHECK_EQ(m.items.size(), size_t(6));
    CHECK(m.items[0].tag == "exec" && m.items[0].label == "Firefox" && m.items[0].command == "firefox" &&
          m.items[0].icon == "/usr/share/icons/firefox.png");
    CHECK(m.items[1].tag == "submenu" && m.items[1].children.size() == 2);
    CHECK_EQ(m.items[1].children[1].command, std::string("/usr/bin/env A=$B /usr/local/pulse/pulseUi"));
    CHECK(m.items[3].tag == "submenu" && m.items[3].children.size() == 1 &&
          m.items[3].children[0].tag == "wallpapers" && m.items[3].children[0].command == "feh --bg-scale");
    CHECK(m.items[5].tag == "exit");

    // Debian's generated menu escapes ")" inside labels; fluxbox does not nest
    MenuFile d = parseMenuText("[begin] (x)\n"
                               "[exec] (sympy (Python3\\)) { x-terminal-emulator -T \"sympy (Python3)\" -e isympy} <>\n"
                               "[exec] (a\\b) {echo \\(x\\)} </i.png>\n"
                               "[end]\n");
    CHECK_EQ(d.items.size(), size_t(2));
    CHECK_EQ(d.items[0].label, std::string("sympy (Python3)"));
    CHECK_EQ(d.items[0].command, std::string(" x-terminal-emulator -T \"sympy (Python3)\" -e isympy"));
    CHECK_EQ(d.items[1].label, std::string("a\\b"));
    CHECK_EQ(d.items[1].command, std::string("echo \\(x\\)"));
    CHECK_EQ(d.items[1].icon, std::string("/i.png"));
}

static void testApps() {
    AppsFile a = parseApps("[app] (name=fbrun)\n"
                           "  [Position]\t(CENTER)\t{0 0}\n"
                           "  [Layer]\t{2}\n"
                           "[end]\n"
                           "[app] (name=gl) (class=mpv) {1}\n"
                           "  [Close]\t{yes}\n"
                           "[end]\n"
                           "[group] (workspace)\n"
                           "  [app] (class=XTerm)\n"
                           "  [app] (class=URxvt)\n"
                           "  [Workspace] {2}\n"
                           "[end]\n"
                           "[startup] {nm-applet}\n");
    CHECK_EQ(a.rules.size(), size_t(4));
    CHECK_EQ(a.rules[0].pattern, std::string("(name=fbrun)"));
    const AppProperty *p = a.rules[0].find("position");
    CHECK(p && p->arg == "CENTER" && p->value == "0 0");
    CHECK(a.rules[0].find("layer") && a.rules[0].find("layer")->value == "2");
    CHECK_EQ(a.rules[1].pattern, std::string("(name=gl) (class=mpv)"));
    CHECK_EQ(a.rules[1].count, 1);
    CHECK(a.rules[2].group == 0 && a.rules[3].group == 0);
    CHECK(a.rules[2].find("workspace") && a.rules[3].find("workspace"));
    CHECK_EQ(a.startup.size(), size_t(1));
}

static void testTheme() {
    std::string op = std::string(STYLES_DIR) + "/Operation";
    if (!fileExists(op)) {
        fprintf(stderr, "skipping theme test, %s missing\n", op.c_str());
        return;
    }
    Theme t;
    CHECK(t.load(op));
    CHECK(t.window.focus.title.kind == Texture::Gradient &&
          t.window.focus.title.gradient == Texture::CrossDiagonal);
    CHECK(t.window.focus.title.color == Color::rgb(0x66, 0x99, 0xcc));
    CHECK(t.window.focus.label.isParentRelative());
    CHECK(t.window.focus.labelText == Color::rgb(255, 255, 255));
    CHECK(t.window.unfocus.labelText == Color::rgb(153, 153, 153)); // grey60
    CHECK_EQ(t.window.handleWidth, 4);
    CHECK_EQ(t.window.bevelWidth, 1);
    CHECK(t.window.focus.borderColor == Color::rgb(0x22, 0x33, 0x44));
    CHECK(t.toolbar.clockText.color == *Color::parse("grey85"));
    CHECK(t.toolbar.workspace.isParentRelative()); // from toolbar.label
    CHECK(t.menu.bullet == MenuTheme::Bullet::Triangle && !t.menu.bulletLeft);
    CHECK(t.menu.frameText.justify == Justify::Center);
    CHECK(t.background.present && !t.background.none);
    CHECK(t.window.effectiveTitleHeight() > 10);

    // the overlay can disable the background
    std::string overlay = "/tmp/fbwl-test-overlay";
    FILE *f = fopen(overlay.c_str(), "w");
    fputs("background: none\n", f);
    fclose(f);
    Theme t2;
    t2.load(op, overlay);
    CHECK(t2.background.none);
}

static void testConfig() {
    std::string path = "/tmp/fbwl-test-init";
    FILE *f = fopen(path.c_str(), "w");
    fputs("session.screen0.workspaces: 4\n"
          "session.screen0.workspaceNames: one,two,three,four,\n"
          "session.keyFile: ~/.fluxbox/keys\n"
          "session.menuFile: mymenu\n"
          "session.screen0.focusModel: ClickFocus\n",
          f);
    fclose(f);
    Config c;
    CHECK(c.load(path));
    CHECK_EQ(c.scrInt("workspaces", 1), 4);
    auto names = c.workspaceNames();
    CHECK(names.size() >= 4 && names[1] == "two");
    CHECK_EQ(c.menuFile(), std::string("/tmp/mymenu"));
    CHECK(c.keyFile().find("/.fluxbox/keys") != std::string::npos);
    // every change counts: what is worked out from the settings is kept
    // until they differ
    uint64_t g = c.generation();
    CHECK(g > 0); // loaded
    c.setScr("workspaces", "5");
    CHECK(c.generation() > g);
    CHECK(c.save());
    Config c2;
    c2.load(path);
    CHECK_EQ(c2.scrInt("workspaces", 1), 5);
    CHECK_EQ(c2.scr("focusModel"), std::string("ClickFocus"));

    // saving must keep the user's formatting, order and comments
    const char *orig = "! my comment\n"
                       "session.screen0.workspaces:                 4\n"
                       "session.styleFile:                          /usr/share/fluxbox/styles/Operation\n"
                       "session.screen0.toolbar.tools:              a,  b\n";
    f = fopen(path.c_str(), "w");
    fputs(orig, f);
    fclose(f);
    Config c3;
    c3.load(path);
    CHECK(c3.save()); // nothing changed: file identical
    CHECK_EQ(readFile(path), std::string(orig));
    c3.set("session.styleFile", "/tmp/x");
    c3.setScr("newKey", "1");
    CHECK(c3.save());
    CHECK_EQ(readFile(path), std::string("! my comment\n"
                                         "session.screen0.workspaces:                 4\n"
                                         "session.styleFile:                          /tmp/x\n"
                                         "session.screen0.toolbar.tools:              a,  b\n"
                                         "session.screen0.newKey:                     1\n"));
}

static void testStringUtil() {
    size_t pos = 0;
    auto v = takeDelimited("{a {b} c} rest", pos, '{', '}');
    CHECK(v && *v == "a {b} c" && pos == 9);
    CHECK_EQ(braceGroups("{x} {y z}").size(), size_t(2));
    setenv("FBWL_T", "val", 1);
    CHECK_EQ(expandPath("$FBWL_T/x"), std::string("val/x"));
    CHECK_EQ(homeRelative("/home/sam/Pictures/a.jpg", "/home/sam"), std::string("~/Pictures/a.jpg"));
    CHECK_EQ(homeRelative("/home/sam/", "/home/sam/"), std::string("~/"));
    CHECK_EQ(homeRelative("/home/sam", "/home/sam"), std::string("~"));
    CHECK_EQ(homeRelative("/home/samuel/a.jpg", "/home/sam"), std::string("/home/samuel/a.jpg")); // not under it
    CHECK_EQ(homeRelative("/usr/share/a.jpg", "/home/sam"), std::string("/usr/share/a.jpg"));
    CHECK_EQ(expandPath(homeRelative(homeDir() + "/x.png", homeDir())), homeDir() + "/x.png");
    CHECK_EQ(expandPath("${FBWL_T}y"), std::string("valy"));
}

static void testIconTheme() {
    // a small icon theme tree in /tmp: "mytheme" inherits "parent", then hicolor
    std::string b = "/tmp/fbwl-icontest";
    if (system(("rm -rf " + b + " && mkdir -p " + b + "/icons/mytheme/16x16/apps " + b + "/icons/mytheme/48x48/apps " +
            b + "/icons/mytheme/scalable/apps " + b + "/icons/parent/22x22/status " + b +
            "/icons/hicolor/32x32/apps " + b + "/app/hicolor/24x24/apps " + b + "/flat")
                   .c_str()) != 0)
        return;
    auto write = [](const std::string &p, const std::string &text) {
        FILE *f = fopen(p.c_str(), "w");
        if (f) {
            fputs(text.c_str(), f);
            fclose(f);
        }
    };
    write(b + "/icons/mytheme/index.theme",
          "[Icon Theme]\nName=My\nInherits=parent\nDirectories=16x16/apps,48x48/apps,scalable/apps\n"
          "[16x16/apps]\nSize=16\nType=Fixed\n[48x48/apps]\nSize=48\nType=Fixed\n"
          "[scalable/apps]\nSize=48\nMinSize=8\nMaxSize=512\nType=Scalable\n");
    write(b + "/icons/parent/index.theme", "[Icon Theme]\nDirectories=22x22/status\n[22x22/status]\nSize=22\n");
    write(b + "/icons/hicolor/index.theme", "[Icon Theme]\nDirectories=32x32/apps\n[32x32/apps]\nSize=32\nType=Fixed\n");
    write(b + "/app/hicolor/index.theme", "[Icon Theme]\nDirectories=24x24/apps\n[24x24/apps]\nSize=24\nType=Fixed\n");
    for (const char *f : {"/icons/mytheme/scalable/apps/audio-volume-high-symbolic.svg",
                          "/icons/mytheme/scalable/apps/network-wireless.svg",
                          "/icons/mytheme/16x16/apps/net.png", "/icons/mytheme/48x48/apps/net.png",
                          "/icons/mytheme/scalable/apps/vol.svg", "/icons/parent/22x22/status/bt.png",
                          "/icons/hicolor/32x32/apps/term.png", "/app/hicolor/24x24/apps/own.png", "/flat/flat.png"})
        write(b + f, "x");
    std::vector<std::string> bases = {b + "/icons"};
    CHECK_EQ(findIcon("net", 16, 1, "mytheme", {}, bases), b + "/icons/mytheme/16x16/apps/net.png");
    CHECK_EQ(findIcon("net", 44, 1, "mytheme", {}, bases), b + "/icons/mytheme/48x48/apps/net.png"); // closest
    CHECK_EQ(findIcon("vol", 24, 1, "mytheme", {}, bases), b + "/icons/mytheme/scalable/apps/vol.svg");
    CHECK_EQ(findIcon("bt", 22, 1, "mytheme", {}, bases), b + "/icons/parent/22x22/status/bt.png");    // inherited
    CHECK_EQ(findIcon("term", 24, 1, "mytheme", {}, bases), b + "/icons/hicolor/32x32/apps/term.png"); // hicolor
    CHECK_EQ(findIcon("own", 24, 1, "mytheme", {b + "/app"}, bases), b + "/app/hicolor/24x24/apps/own.png");
    CHECK_EQ(findIcon("flat", 24, 1, "mytheme", {b + "/flat"}, bases), b + "/flat/flat.png");          // IconThemePath
    CHECK_EQ(findIcon("missing", 24, 1, "mytheme", {}, bases), std::string());
    CHECK_EQ(findIcon(b + "/flat/flat.png", 24, 1, "", {}, bases), b + "/flat/flat.png");                // a path
    CHECK_EQ(findIcon("net", 16, 1, "nosuchtheme", {}, bases), std::string());                          // hicolor only
    // GTK's fallbacks: -symbolic, then the generic names
    CHECK_EQ(findIconWithFallbacks("audio-volume-high", 24, 1, "mytheme", {}, bases),
             b + "/icons/mytheme/scalable/apps/audio-volume-high-symbolic.svg");
    CHECK_EQ(findIconWithFallbacks("network-wireless-signal-ok", 24, 1, "mytheme", {}, bases),
             b + "/icons/mytheme/scalable/apps/network-wireless.svg");
    CHECK_EQ(findIconWithFallbacks("network-wireless-symbolic", 24, 1, "mytheme", {}, bases),
             b + "/icons/mytheme/scalable/apps/network-wireless.svg"); // no symbolic one: the normal
    CHECK_EQ(findIconWithFallbacks("nothing-at-all", 24, 1, "mytheme", {}, bases), std::string());
    CHECK(isSymbolicIcon("/x/audio-volume-high-symbolic.svg") && !isSymbolicIcon("/x/net.png"));
    if (system(("rm -rf " + b).c_str()) != 0) {
    }
}

static void testTabBorder() {
    // window.tab.border.width/color: the line between tabs in the titlebar
    std::string path = "/tmp/fbwl-test-tabborder.style";
    {
        std::ofstream f(path);
        f << "window.tab.border.width: 3\nwindow.tab.border.color: #ff0000\n";
    }
    Theme t;
    CHECK(t.load(path));
    CHECK_EQ(t.window.tabBorderWidth, 3);
    CHECK(t.window.tabBorderColorSet);
    CHECK_EQ(int(t.window.tabBorderColor.r), 255);
    {
        std::ofstream f(path);
        f << "window.borderWidth: 1\n";
    }
    Theme d;
    CHECK(d.load(path));
    CHECK_EQ(d.window.tabBorderWidth, 1); // without a colour the window's border colour
    CHECK(!d.window.tabBorderColorSet);
    std::remove(path.c_str());
}

static void testFocusProtection() {
    CHECK_EQ(parseFocusProtection("Deny"), unsigned(FocusProtect::Deny));
    CHECK_EQ(parseFocusProtection("gain, lock"), unsigned(FocusProtect::Gain | FocusProtect::Lock));
    CHECK_EQ(parseFocusProtection("Gain Refuse"), unsigned(FocusProtect::Refuse)); // the last of the two
    CHECK_EQ(parseFocusProtection("lock none deny"), unsigned(FocusProtect::Deny));
    CHECK_EQ(parseFocusProtection("bogus"), 0u);
    CHECK(focusProtectionName(FocusProtect::Refuse | FocusProtect::Lock) == "refuse,lock");
    CHECK(focusProtectionName(0) == "none");
}

static void testClipboardPolicy() {
    using V = std::vector<std::string>;
    // a terminal: its text types, in its order
    CHECK(clipboardTypesToKeep({"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "TARGETS"}, false) ==
          V({"text/plain;charset=utf-8", "text/plain", "UTF8_STRING"}));
    // Firefox' Copy Image: the text types and one image, image/png of them
    CHECK(clipboardTypesToKeep({"text/html", "image/jpeg", "image/png", "image/bmp", "application/x-moz-file"},
                               false) == V({"text/html", "image/png"}));
    // without png the first image
    CHECK(clipboardTypesToKeep({"image/bmp", "image/jpeg"}, false) == V({"image/bmp"}));
    // the primary selection: text only
    CHECK(clipboardTypesToKeep({"image/png", "STRING", "TEXT"}, true) == V({"STRING", "TEXT"}));
    // nothing else, nothing twice
    CHECK(clipboardTypesToKeep({"application/octet-stream", "chromium/x-web-custom-data"}, false).empty());
    CHECK(clipboardTypesToKeep({"text/plain", "text/plain"}, false) == V({"text/plain"}));
    // KeePassXC: never kept
    CHECK(clipboardIsSecret({"text/plain", "x-kde-passwordManagerHint"}));
    CHECK(!clipboardIsSecret({"text/plain"}));
    CHECK(clipboardTypesToKeep({"text/plain", "x-kde-passwordManagerHint"}, false).empty());
}

static void testIdlePolicy() {
    CHECK_EQ(parseIdleMinutes("10", 1, false), int64_t(600000));
    CHECK_EQ(parseIdleMinutes(" 0.5 ", 1, false), int64_t(30000));
    CHECK_EQ(parseIdleMinutes("never", 1, false), int64_t(0));
    CHECK_EQ(parseIdleMinutes("0", 1, false), int64_t(0));
    CHECK_EQ(parseIdleMinutes("always", 7, true), int64_t(-1));
    CHECK_EQ(parseIdleMinutes("always", 7, false), int64_t(7)); // not for the timeout
    CHECK_EQ(parseIdleMinutes("-5", 7, false), int64_t(7));
    CHECK_EQ(parseIdleMinutes("ten", 7, false), int64_t(7));
    CHECK_EQ(parseIdleMinutes("", 7, false), int64_t(7));

    IdleSettings c;  // 10 min, fullscreen up to 2 h
    IdleState st;
    st.idleMs = 0;
    IdleDecision d = idleDecision(c, st);
    CHECK(!d.offNow && d.recheckMs == 600000);
    st.idleMs = 599000;
    d = idleDecision(c, st);
    CHECK(!d.offNow && d.recheckMs == 1000);
    st.idleMs = 600000;
    CHECK(idleDecision(c, st).offNow); // idle long enough: off
    st.inhibited = true;               // a visible video player
    d = idleDecision(c, st);
    CHECK(!d.offNow && d.recheckMs > 0);
    IdleSettings shortc;
    shortc.timeoutMs = 3000;           // polling never later than one timeout
    CHECK_EQ(idleDecision(shortc, st).recheckMs, int64_t(3000));
    st.inhibited = false;
    st.fullscreen = true;              // a game: up to 2 h
    st.idleMs = 3600000;
    d = idleDecision(c, st);
    CHECK(!d.offNow && d.recheckMs > 0 && d.recheckMs <= 30000);
    st.idleMs = 7199000;
    d = idleDecision(c, st);
    CHECK(!d.offNow && d.recheckMs == 1000);
    st.idleMs = 7200000;
    CHECK(idleDecision(c, st).offNow); // a forgotten paused game: off after 2 h
    c.fullscreenMs = 0;                // fullscreen does not keep it on
    st.idleMs = 600000;
    CHECK(idleDecision(c, st).offNow);
    c.fullscreenMs = -1;               // always
    st.idleMs = 100000000;
    CHECK(!idleDecision(c, st).offNow);
    c.timeoutMs = 0;                   // never
    st.fullscreen = false;
    d = idleDecision(c, st);
    CHECK(!d.offNow && d.recheckMs == 0);
    // the lock: the same rules with lockMs as the timeout
    IdleSettings lk;
    lk.timeoutMs = 10 * 60000;
    lk.fullscreenMs = 120 * 60000;
    lk.lockMs = 5 * 60000;
    IdleState ls;
    ls.idleMs = 4 * 60000;
    CHECK(!lockDecision(lk, ls).offNow);
    CHECK_EQ(lockDecision(lk, ls).recheckMs, int64_t(60000));
    ls.idleMs = 5 * 60000;
    CHECK(lockDecision(lk, ls).offNow);
    CHECK(!idleDecision(lk, ls).offNow); // the screen goes off later
    ls.inhibited = true;
    CHECK(!lockDecision(lk, ls).offNow); // a video player
    ls.inhibited = false;
    ls.fullscreen = true;
    CHECK(!lockDecision(lk, ls).offNow); // a game, up to the fullscreen limit
    ls.idleMs = 121 * 60000;
    CHECK(lockDecision(lk, ls).offNow);
    lk.lockMs = 0;
    CHECK(!lockDecision(lk, ls).offNow); // never
    CHECK_EQ(lockDecision(lk, ls).recheckMs, int64_t(0));
}

static void testOutputModes() {
    // Gigabyte AORUS FO32U2P on a GeForce RTX 3070 (DP 1.4 + DSC): the
    // monitor marks 3840x2160@60 as preferred although it does 240 Hz
    std::vector<ModeInfo> m = {
        {3840, 2160, 60000, true}, {3840, 2160, 240000, false}, {3840, 2160, 199980, false},
        {3840, 2160, 164990, false}, {3840, 2160, 119880, false}, {3840, 2160, 100000, false},
        {3840, 2160, 59940, false}, {3840, 2160, 50000, false}, {2560, 1440, 240000, false},
        {1920, 1080, 60000, false},
    };
    auto c = modeCandidates(m, ModePolicy::Highest);
    CHECK_EQ(c.size(), m.size());
    CHECK_EQ(describeMode(m[c[0]]), std::string("3840x2160 @ 240.000 Hz"));
    CHECK_EQ(m[c[1]].refresh, 199980); // fallbacks: same resolution, lower rates
    CHECK_EQ(m[c[4]].refresh, 100000);
    CHECK_EQ(m[c[5]].refresh, 60000);  // the preferred 60 Hz before 59.94
    CHECK_EQ(m[c[6]].refresh, 59940);
    CHECK(m[c[8]].width == 2560 && m[c[9]].width == 1920); // then smaller resolutions
    auto p = modeCandidates(m, ModePolicy::Preferred);
    CHECK(m[p[0]].preferred && m[p[1]].refresh == 240000);
    // no preferred flag: largest resolution, highest rate
    std::vector<ModeInfo> np = {{1920, 1080, 144000, false}, {2560, 1440, 60000, false}, {2560, 1440, 165000, false}};
    CHECK_EQ(describeMode(np[modeCandidates(np, ModePolicy::Highest)[0]]), std::string("2560x1440 @ 165.000 Hz"));
    CHECK(modeCandidates({}, ModePolicy::Highest).empty());

    // session.screen0.output.<name>.mode
    ModeSetting ms;
    CHECK(parseModeSetting("3840x2160@240", ms) && ms.width == 3840 && ms.height == 2160 && ms.refresh == 240000);
    CHECK(parseModeSetting(" 3840x2160 @ 239.99 Hz ", ms) && ms.refresh == 239990);
    CHECK(parseModeSetting("2560x1440", ms) && ms.refresh == 0);
    CHECK(!parseModeSetting("3840*2160", ms));
    CHECK(!parseModeSetting("3840x2160@fast", ms));
    CHECK(!parseModeSetting("x2160@60", ms));
    std::vector<ModeInfo> dm = {{3840, 2160, 60000, true}, {3840, 2160, 239990, false},
                                {3840, 2160, 120000, false}, {2560, 1440, 59951, false}};
    ModeSetting w240{3840, 2160, 240000}, w120{3840, 2160, 120000}, whi{3840, 2160, 0}, w59{2560, 1440, 59940},
        wno{1920, 1080, 60000};
    CHECK_EQ(findMode(dm, w240), 1);   // 239.99 Hz is "240"
    CHECK_EQ(findMode(dm, w120), 2);
    CHECK_EQ(findMode(dm, whi), 1);    // no rate: the highest
    CHECK_EQ(findMode(dm, w59), 3);    // within 0.5 Hz
    CHECK_EQ(findMode(dm, wno), -1);
    CHECK_EQ(formatModeSetting(dm[1]), std::string("3840x2160@239.99"));
    CHECK_EQ(formatModeSetting(dm[0]), std::string("3840x2160@60"));
    CHECK_EQ(formatModeSetting({1024, 768, 0, false}), std::string("1024x768"));
    CHECK_EQ(refreshLabel(239990), std::string("240 Hz"));
    CHECK_EQ(refreshLabel(59940), std::string("59.94 Hz"));
    // TV's video rates keep their decimals; a monitor's timing a hair off is
    // the whole number
    CHECK_EQ(refreshLabel(29970), std::string("29.97 Hz"));
    CHECK_EQ(refreshLabel(23976), std::string("23.98 Hz"));
    CHECK_EQ(refreshLabel(119880), std::string("119.88 Hz"));
    CHECK_EQ(refreshLabel(59997), std::string("60 Hz"));
    CHECK_EQ(refreshLabel(60020), std::string("60 Hz"));
    CHECK_EQ(refreshLabel(60317), std::string("60.32 Hz"));
    CHECK_EQ(refreshLabel(30000), std::string("30 Hz"));
    {
        // the LG C1: 3840x2160 at 60 Hz twice (its preferred timing first),
        // a rate of another size not in it: each rate once, the highest first
        std::vector<ModeInfo> tv = {{3840, 2160, 60000, true}, {4096, 2160, 60000, false},
                                    {3840, 2160, 60000, false}, {3840, 2160, 59940, false},
                                    {3840, 2160, 30000, false}, {3840, 2160, 29970, false},
                                    {3840, 2160, 120000, false}};
        std::vector<ModeInfo> r = refreshRates(tv, 3840, 2160);
        CHECK_EQ(r.size(), size_t(5));
        CHECK(r.size() == 5 && r[0].refresh == 120000 && r[1].refresh == 60000 && r[1].preferred &&
              r[2].refresh == 59940 && r[3].refresh == 30000 && r[4].refresh == 29970);
        // the resolutions: each once, the largest first, the native marked
        std::vector<Resolution> res = resolutions(tv);
        CHECK(res.size() == 2 && res[0].width == 4096 && !res[0].native && res[1].width == 3840 && res[1].native);
        // two timings with one label (59.997 and 60.000 are both "60 Hz"):
        // one entry, the preferred one
        std::vector<ModeInfo> mon = {{3840, 2160, 60000, false}, {3840, 2160, 59997, true}};
        std::vector<ModeInfo> m = refreshRates(mon, 3840, 2160);
        CHECK(m.size() == 1 && m[0].refresh == 59997 && m[0].preferred);
    }
    CHECK(parseModePolicy("Preferred") == ModePolicy::Preferred && parseModePolicy("") == ModePolicy::Highest);
}

static void testKeyboardConfig() {
    // Ubuntu's /etc/default/keyboard as on the user's desktop
    KeyboardConfig k = parseDefaultKeyboard("# KEYBOARD CONFIGURATION FILE\n\n"
                                            "XKBMODEL=\"pc105\"\nXKBLAYOUT=\"se\"\nXKBVARIANT=\"\"\n"
                                            "XKBOPTIONS=\"\"\n\nBACKSPACE=\"guess\"\n");
    CHECK(k.model == "pc105" && k.layout == "se" && k.variant.empty() && k.options.empty());
    k = parseDefaultKeyboard("XKBLAYOUT='us,se'\nexport XKBOPTIONS=\"grp:alt_shift_toggle,ctrl:nocaps\"\n");
    CHECK(k.layout == "us,se" && k.options == "grp:alt_shift_toggle,ctrl:nocaps");
    // systemd-localed's 00-keyboard.conf
    k = parseXorgKeyboardConf("Section \"InputClass\"\n"
                              "        Identifier \"system-keyboard\"\n"
                              "        MatchIsKeyboard \"on\"\n"
                              "        Option \"XkbLayout\" \"se\"\n"
                              "        Option \"XkbModel\" \"pc105\"\n"
                              "        Option \"XkbVariant\" \"nodeadkeys\"\n"
                              "EndSection\n");
    CHECK(k.layout == "se" && k.model == "pc105" && k.variant == "nodeadkeys");
    CHECK(parseDefaultKeyboard("").empty());
}

static void testResizeDirection() {
    // frame 600x450; same answers as fluxbox' getResizeDirection()
    const int W = 600, H = 450;
    const uint32_t BR = EDGE_BOTTOM | EDGE_RIGHT, BL = EDGE_BOTTOM | EDGE_LEFT;
    // NearestEdge never resizes a corner: dragging next to the bottom right
    // corner only changes the height (the reported problem)
    CHECK_EQ(resizeEdgesFor("NearestEdge", 590, 449, W, H), uint32_t(EDGE_BOTTOM));
    CHECK_EQ(resizeEdgesFor("NearestEdge", 599, 300, W, H), uint32_t(EDGE_RIGHT));
    // NearestCornerOrEdge: corner within 50 px or 30% of half the size
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge", 590, 449, W, H), BR);
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge", 560, 449, W, H), BR);           // 39 px from the right
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge", 80, 449, W, H), BL);            // 8000 < 30% * 300 * 100
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge", 100, 449, W, H), uint32_t(EDGE_BOTTOM)); // outside the corner
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge", 300, 449, W, H), uint32_t(EDGE_BOTTOM)); // middle of the handle
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge", 0, 225, W, H), uint32_t(EDGE_LEFT));
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge", 5, 5, W, H), uint32_t(EDGE_TOP | EDGE_LEFT));
    // explicit corner sizes: "<px> <pc>" and "<pc>%"
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge 120 0", 480, 449, W, H), BR);
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge 10 0", 560, 449, W, H), uint32_t(EDGE_BOTTOM));
    CHECK_EQ(resizeEdgesFor("NearestCornerOrEdge 50%", 460, 449, W, H), BR);
    // NearestCorner always resizes a corner
    CHECK_EQ(resizeEdgesFor("NearestCorner", 200, 449, W, H), BL);
    CHECK_EQ(resizeEdgesFor("NearestCorner", 300, 449, W, H), BR); // the middle counts as right, like fluxbox
    CHECK_EQ(resizeEdgesFor("nearestcorner", 400, 10, W, H), uint32_t(EDGE_TOP | EDGE_RIGHT));
    // fixed directions, empty and unknown arguments
    CHECK_EQ(resizeEdgesFor("bottomright", 0, 0, W, H), BR);
    CHECK_EQ(resizeEdgesFor("Top", 0, 0, W, H), uint32_t(EDGE_TOP));
    CHECK_EQ(resizeEdgesFor("", 0, 0, W, H, EDGE_LEFT), uint32_t(EDGE_LEFT));
    CHECK_EQ(resizeEdgesFor("bogus", 0, 0, W, H), BR);
}

static void testInitWayland() {
    // init is shared with X11 fluxbox; init-wayland overrides it for the
    // Wayland session and is never written into init
    std::string dir = "/tmp/fbwl-test-initwl";
    std::string cmd = "rm -rf " + dir + " && mkdir -p " + dir;
    CHECK(system(cmd.c_str()) == 0);
    FILE *f = fopen((dir + "/init").c_str(), "w");
    fputs("session.screen0.workspaces:                 4\n"
          "session.screen0.toolbar.widthPercent:       90\n", f);
    fclose(f);
    f = fopen((dir + "/init-wayland").c_str(), "w");
    fputs("! Wayland-only settings\n"
          "session.screen0.resizeMargin: 16\n"
          "session.screen0.toolbar.widthPercent: 100\n", f);
    fclose(f);
    Config c;
    CHECK(c.load(dir + "/init"));
    CHECK_EQ(c.scrInt("resizeMargin", 10), 16);
    CHECK_EQ(c.scrInt("toolbar.widthPercent", 0), 100); // override
    CHECK_EQ(c.scrInt("workspaces", 0), 4);             // from init
    c.setScr("workspaces", "5");
    CHECK(c.save());
    std::string init = readFile(dir + "/init");
    CHECK(init.find("resizeMargin") == std::string::npos);
    CHECK(init.find("widthPercent:       90") != std::string::npos);
    CHECK(init.find("workspaces:                 5") != std::string::npos);
    CHECK(readFile(dir + "/init-wayland").find("resizeMargin: 16") != std::string::npos);
    Config none;
    none.load("/tmp/fbwl-test-initwl-missing/init");
    CHECK_EQ(none.scrInt("resizeMargin", 10), 10);
}

static void testLineEdit() {
    LineEdit e;
    e.insert("hej");
    CHECK_EQ(e.text(), std::string("hej"));
    e.insert("\xc3\xa5");                 // å (2 bytes)
    CHECK_EQ(e.cursor(), size_t(5));
    e.left();                               // over the whole å
    CHECK_EQ(e.cursor(), size_t(3));
    e.insert("X");
    CHECK_EQ(e.text(), std::string("hejX\xc3\xa5"));
    e.end();
    e.backspace();                          // removes å, not half of it
    CHECK_EQ(e.text(), std::string("hejX"));
    e.home();
    e.del();
    CHECK_EQ(e.text(), std::string("ejX"));
    e.insert("a\nb\tc");                  // control characters dropped
    CHECK_EQ(e.text(), std::string("abcejX"));
    e.setText("ls -la /tmp");
    e.killWord();                           // Ctrl+W
    CHECK_EQ(e.text(), std::string("ls -la "));
    e.wordLeft();
    CHECK_EQ(e.cursor(), size_t(3));
    e.killToEnd();                          // Ctrl+K
    CHECK_EQ(e.text(), std::string("ls "));
    e.killToStart();                        // Ctrl+U
    CHECK_EQ(e.text(), std::string());
    CHECK_EQ(e.cursor(), size_t(0));

    // history: Up the newest first, Down back to what was typed
    LineEdit h;
    h.setHistory({"firefox", "xterm", "steam"});
    h.insert("ga");
    h.up();
    CHECK_EQ(h.text(), std::string("steam"));
    h.up();
    h.up();
    h.up();                                 // stays at the oldest
    CHECK_EQ(h.text(), std::string("firefox"));
    h.down();
    CHECK_EQ(h.text(), std::string("xterm"));
    h.down();
    h.down();
    CHECK_EQ(h.text(), std::string("ga"));  // what was typed
    h.down();
    CHECK_EQ(h.text(), std::string("ga"));

    // completion: one match with a space, several to the prefix, then one by one
    auto progs = [](const std::string &w, bool first) {
        std::vector<std::string> all = first ? std::vector<std::string>{"gimp", "gkrellm", "gnome-terminal", "xterm"}
                                             : std::vector<std::string>{"/tmp/", "/tmpfile"};
        std::vector<std::string> o;
        for (auto &a : all)
            if (a.compare(0, w.size(), w) == 0)
                o.push_back(a);
        return o;
    };
    LineEdit c;
    c.insert("xt");
    c.complete(progs);
    CHECK_EQ(c.text(), std::string("xterm "));
    c.setText("gn");
    c.complete(progs);
    CHECK_EQ(c.text(), std::string("gnome-terminal "));
    c.setText("g");
    c.complete(progs);                       // gimp gkrellm gnome-terminal: no longer prefix
    CHECK_EQ(c.text(), std::string("gimp")); // the first
    c.complete(progs);
    CHECK_EQ(c.text(), std::string("gkrellm"));
    c.complete(progs);
    c.complete(progs);
    CHECK_EQ(c.text(), std::string("gimp")); // round again
    c.setText("ls /tm");
    c.complete(progs);                       // not the first word: files
    CHECK_EQ(c.text(), std::string("ls /tmp"));
    c.complete(progs);
    CHECK_EQ(c.text(), std::string("ls /tmp/"));  // a directory: no space after it
    LineEdit none;
    none.insert("zz");
    none.complete(progs);
    CHECK_EQ(none.text(), std::string("zz"));

    // runCompletions on a real directory
    std::string d = "/tmp/fbwl-runcomp";
    if (system(("rm -rf " + d + " && mkdir -p " + d + "/bin " + d + "/sub && touch " + d + "/bin/fbwltool " +
                d + "/bin/fbwlnotexec " + d + "/file.txt && chmod +x " + d + "/bin/fbwltool").c_str()) == 0) {
        auto r = runCompletions("fbwl", true, d + "/bin:/nonexistent");
        CHECK_EQ(r.size(), size_t(1));       // only the executable
        if (!r.empty())
            CHECK_EQ(r[0], std::string("fbwltool"));
        r = runCompletions(d + "/s", false, "");
        CHECK(r.size() == 1 && r[0] == d + "/sub/");
        r = runCompletions(d + "/fi", true, "");  // a first word with a '/': a file
        CHECK(r.size() == 1 && r[0] == d + "/file.txt");
    }
}

static void testInputConfig() {
    std::map<std::string, std::string> cfgv, envv;
    SettingLookup cfg = [&](const std::string &n) { auto it = cfgv.find(n); return it == cfgv.end() ? std::string() : it->second; };
    EnvLookup env = [&](const char *n) -> const char * { auto it = envv.find(n); return it == envv.end() ? nullptr : it->second.c_str(); };
    KeyboardConfig sys;
    sys.layout = "se";
    sys.variant = "nodeadkeys";
    sys.model = "pc105";
    // nothing set: the system's
    KeyboardSettings k = resolveKeyboard(cfg, env, sys);
    CHECK_EQ(k.xkb.layout, std::string("se"));
    CHECK_EQ(k.xkb.variant, std::string("nodeadkeys"));
    CHECK_EQ(k.xkb.model, std::string("pc105"));
    CHECK_EQ(k.source, std::string("system"));
    CHECK_EQ(k.repeatRate, 25);
    CHECK_EQ(k.repeatDelay, 600);
    // the environment before the system; its layout without the system's variant
    envv["XKB_DEFAULT_LAYOUT"] = "de";
    envv["FBWL_REPEAT_RATE"] = "40";
    k = resolveKeyboard(cfg, env, sys);
    CHECK_EQ(k.xkb.layout, std::string("de"));
    CHECK_EQ(k.xkb.variant, std::string());
    CHECK_EQ(k.source, std::string("environment"));
    CHECK_EQ(k.repeatRate, 40);
    // init-wayland before both
    cfgv["session.keyboard.layout"] = "us";
    cfgv["session.keyboard.variant"] = "intl";
    cfgv["session.keyboard.options"] = "ctrl:nocaps";
    cfgv["session.keyboard.repeatRate"] = "33";
    cfgv["session.keyboard.repeatDelay"] = "250";
    k = resolveKeyboard(cfg, env, sys);
    CHECK_EQ(k.xkb.layout, std::string("us"));
    CHECK_EQ(k.xkb.variant, std::string("intl"));
    CHECK_EQ(k.xkb.options, std::string("ctrl:nocaps"));
    CHECK_EQ(k.xkb.model, std::string("pc105")); // not set there: the system's
    CHECK_EQ(k.source, std::string("init-wayland"));
    CHECK_EQ(k.repeatRate, 33);
    CHECK_EQ(k.repeatDelay, 250);
    // clamped and invalid values
    cfgv["session.keyboard.repeatRate"] = "5000";
    cfgv["session.keyboard.repeatDelay"] = "10";
    k = resolveKeyboard(cfg, env, sys);
    CHECK_EQ(k.repeatRate, 200);
    CHECK_EQ(k.repeatDelay, 100);
    cfgv["session.keyboard.repeatRate"] = "fast";
    CHECK_EQ(resolveKeyboard(cfg, env, sys).repeatRate, 25); // ignored: the default
    cfgv["session.keyboard.repeatRate"] = "0";
    CHECK_EQ(resolveKeyboard(cfg, env, sys).repeatRate, 0);  // no repeat
    // nothing anywhere: libxkbcommon's default
    cfgv.clear();
    envv.clear();
    k = resolveKeyboard(cfg, env, KeyboardConfig{});
    CHECK_EQ(k.source, std::string("default"));
    CHECK(k.xkb.layout.empty());

    // pointers
    PointerSettings p = resolvePointer(cfg, env, false);
    CHECK(!p.accelSpeed && !p.flatAccel && !p.naturalScroll && !p.leftHanded && !p.tap);
    p = resolvePointer(cfg, env, true);
    CHECK(p.tap && *p.tap && p.disableWhileTyping && *p.disableWhileTyping); // a touchpad taps by default
    cfgv["session.pointer.accelSpeed"] = "-0.5";
    cfgv["session.pointer.accelProfile"] = "flat";
    cfgv["session.pointer.naturalScroll"] = "true";
    cfgv["session.touchpad.accelSpeed"] = "0.3";
    cfgv["session.touchpad.tap"] = "false";
    cfgv["session.touchpad.clickMethod"] = "clickfinger";
    p = resolvePointer(cfg, env, false);
    CHECK(p.accelSpeed && *p.accelSpeed == -0.5);
    CHECK(p.flatAccel && *p.flatAccel);
    CHECK(p.naturalScroll && *p.naturalScroll);
    CHECK(!p.tap); // not a touchpad
    p = resolvePointer(cfg, env, true);
    CHECK(p.accelSpeed && *p.accelSpeed == 0.3);  // the touchpad's own
    CHECK(p.flatAccel && *p.flatAccel);           // the pointer's
    CHECK(p.tap && !*p.tap);
    CHECK(p.clickFinger && *p.clickFinger);
    cfgv["session.pointer.accelSpeed"] = "7";
    CHECK(*resolvePointer(cfg, env, false).accelSpeed == 1.0); // clamped
    cfgv["session.pointer.accelSpeed"] = "much";
    CHECK(!resolvePointer(cfg, env, false).accelSpeed);       // invalid: unset
    cfgv.clear();
    envv["FBWL_NATURAL_SCROLL"] = "1";
    CHECK(resolvePointer(cfg, env, false).naturalScroll.value_or(false)); // the old variable
}

static void testSlitLayout() {
    SlitPlacement p = SlitPlacement::RightBottom;
    CHECK(parseSlitPlacement("LeftCenter", p) && p == SlitPlacement::LeftCenter);
    CHECK(parseSlitPlacement(" bottomright ", p) && p == SlitPlacement::BottomRight);
    CHECK(!parseSlitPlacement("Middle", p) && p == SlitPlacement::BottomRight); // unknown: unchanged
    CHECK_EQ(std::string(slitPlacementName(SlitPlacement::TopCenter)), std::string("TopCenter"));
    CHECK(slitVertical(SlitPlacement::LeftTop) && slitVertical(SlitPlacement::RightBottom));
    CHECK(!slitVertical(SlitPlacement::TopLeft) && !slitVertical(SlitPlacement::BottomCenter));

    const SlitRect out{0, 0, 3072, 1728};
    // gkrellm alone at the left edge, centred (the user's setup at scale 1.25)
    SlitGeometry g = layoutSlit(SlitPlacement::LeftCenter, out, {{154, 1579}}, 1, 2);
    CHECK_EQ(g.frame, (SlitRect{0, (1728 - 1585) / 2, 160, 1585}));
    CHECK_EQ(g.items.size(), size_t(1));
    if (!g.items.empty())
        CHECK_EQ(g.items[0], (SlitRect{3, g.frame.y + 3, 154, 1579}));
    CHECK_EQ(g.strutLeft, 160);
    CHECK_EQ(g.strutRight + g.strutTop + g.strutBottom, 0);
    CHECK_EQ(g.hidden, (SlitRect{-158, g.frame.y, 160, 1585})); // 2 px left
    // two dock apps stacked at the right bottom, the narrower one centred
    g = layoutSlit(SlitPlacement::RightBottom, out, {{64, 64}, {48, 32}}, 0, 4);
    CHECK_EQ(g.frame, (SlitRect{3072 - 72, 1728 - 108, 72, 108}));
    if (g.items.size() == 2) {
        CHECK_EQ(g.items[0], (SlitRect{3072 - 68, 1728 - 104, 64, 64}));
        CHECK_EQ(g.items[1], (SlitRect{3072 - 72 + 4 + 8, 1728 - 104 + 68, 48, 32}));
    }
    CHECK_EQ(g.strutRight, 72);
    CHECK_EQ(g.hidden.x, 3072 - 2);
    // horizontal at the top centre of a second monitor
    g = layoutSlit(SlitPlacement::TopCenter, {3072, 0, 1920, 1080}, {{64, 64}, {64, 48}}, 1, 2);
    CHECK_EQ(g.frame, (SlitRect{3072 + (1920 - 136) / 2, 0, 136, 70}));
    if (g.items.size() == 2)
        CHECK_EQ(g.items[1], (SlitRect{g.frame.x + 1 + 2 + 64 + 2, 1 + 2 + 8, 64, 48}));
    CHECK_EQ(g.strutTop, 70);
    CHECK_EQ(g.hidden.y, -70 + 2);
    // bottom: hidden below; a border wider than the peek stays visible
    g = layoutSlit(SlitPlacement::BottomLeft, out, {{10, 10}}, 5, 0);
    CHECK_EQ(g.hidden.y, 1728 - 5);
    CHECK_EQ(g.strutBottom, 20);
    // no dock apps: nothing
    g = layoutSlit(SlitPlacement::LeftCenter, out, {}, 1, 2);
    CHECK_EQ(g.frame.w + g.frame.h + g.strutLeft, 0);
    CHECK(g.items.empty());
}

static void testToolbarDim() {
    CHECK_EQ(parseDimAfter("10"), int64_t(10000));
    CHECK_EQ(parseDimAfter(" 0.5 "), int64_t(500));
    CHECK_EQ(parseDimAfter("0"), int64_t(0));
    CHECK_EQ(parseDimAfter(""), int64_t(0));
    CHECK_EQ(parseDimAfter("Never"), int64_t(0));
    CHECK_EQ(parseDimAfter("off"), int64_t(0));
    CHECK_EQ(parseDimAfter("-5"), int64_t(0));
    CHECK_EQ(parseDimAfter("10s"), int64_t(0)); // invalid: never
    CHECK_EQ(parseDimAfter("nan"), int64_t(0));
    CHECK_EQ(parseDimAfter("1e9"), int64_t(86400000)); // at most a day
    CHECK_EQ(parseDimLevel("25", 1), 0.25);
    CHECK_EQ(parseDimLevel("25%", 1), 0.25);
    CHECK_EQ(parseDimLevel(" 50 % ", 1), 0.5);
    CHECK_EQ(parseDimLevel("0", 1), 0.0);
    CHECK_EQ(parseDimLevel("150", 1), 1.0);
    CHECK_EQ(parseDimLevel("-3", 1), 0.0);
    CHECK_EQ(parseDimLevel("", 0.25), 0.25);
    CHECK_EQ(parseDimLevel("dark", 0.25), 0.25);
    CHECK_EQ(parseDimLevel("nan", 0.25), 0.25);
    CHECK_EQ(fadeValue(0, 1, 0, 800), 0.0);
    CHECK_EQ(fadeValue(0, 1, 400, 800), 0.5);   // halfway
    CHECK(fadeValue(0, 1, 100, 800) < 0.125);   // eased: slow start
    CHECK_EQ(fadeValue(0, 1, 800, 800), 1.0);
    CHECK_EQ(fadeValue(0.75, 0, 9999, 150), 0.0);
    CHECK_EQ(fadeValue(0.75, 0, 10, 0), 0.0);   // no duration: there at once
    double prev = 0;
    bool monotonic = true;
    for (int t = 0; t <= 800; t += 8) {
        double v = fadeValue(0, 0.75, t, 800);
        monotonic &= v >= prev;
        prev = v;
    }
    CHECK(monotonic);
}

static void testAppIcons() {
    // desktop entries and an icon theme in /tmp
    std::string b = "/tmp/fbwl-appicontest";
    if (system(("rm -rf " + b + " && mkdir -p " + b + "/apps/sub " + b + "/apps2 " + b + "/icons/hicolor/32x32/apps")
                   .c_str()) != 0)
        return;
    auto write = [](const std::string &p, const std::string &text) {
        FILE *f = fopen(p.c_str(), "w");
        if (f) {
            fputs(text.c_str(), f);
            fclose(f);
        }
    };
    write(b + "/apps/foot.desktop", "[Desktop Entry]\nName=Foot\nIcon=foot\n[Desktop Action new]\nIcon=other\n");
    write(b + "/apps/steam.desktop", "[Desktop Entry]\nIcon=steam-icon\nStartupWMClass=Steam\n");
    write(b + "/apps/org.gnome.Nautilus.desktop", "[Desktop Entry]\nIcon=org.gnome.Nautilus\n");
    write(b + "/apps/sub/app.desktop", "[Desktop Entry]\nIcon=/opt/app/icon.png\n");
    write(b + "/apps/gimp.desktop", "[Desktop Entry]\nIcon=gimp.png\n");
    write(b + "/apps/hidden.desktop", "[Desktop Entry]\nHidden=true\nIcon=first\n");
    write(b + "/apps2/hidden.desktop", "[Desktop Entry]\nIcon=second\n"); // hidden by the first
    write(b + "/apps2/foot.desktop", "[Desktop Entry]\nIcon=later\n");    // the first one counts
    std::vector<std::string> dirs = {b + "/apps", b + "/apps2"};
    clearDesktopEntryCache();
    CHECK_EQ(desktopEntryIcon("foot", "", dirs), std::string("foot"));
    CHECK_EQ(desktopEntryIcon("Foot", "", dirs), std::string("foot"));               // any case
    CHECK_EQ(desktopEntryIcon("Steam", "steam", dirs), std::string("steam-icon"));   // id / StartupWMClass
    CHECK_EQ(desktopEntryIcon("xyz", "Steam", dirs), std::string("steam-icon"));     // the instance name
    CHECK_EQ(desktopEntryIcon("nautilus", "", dirs), std::string("org.gnome.Nautilus")); // reverse DNS id
    CHECK_EQ(desktopEntryIcon("sub-app", "", dirs), std::string("/opt/app/icon.png"));    // in a subdirectory
    CHECK_EQ(desktopEntryIcon("hidden", "", dirs), std::string());
    CHECK_EQ(desktopEntryIcon("none", "", dirs), std::string());
    CHECK_EQ(desktopEntryIcon("", "", dirs), std::string());

    write(b + "/icons/hicolor/index.theme", "[Icon Theme]\nDirectories=32x32/apps\n[32x32/apps]\nSize=32\nType=Fixed\n");
    for (const char *f : {"foot", "steam-icon", "gimp", "xterm"})
        write(b + "/icons/hicolor/32x32/apps/" + f + ".png", "x");
    std::vector<std::string> bases = {b + "/icons"};
    std::string d = b + "/icons/hicolor/32x32/apps/";
    CHECK_EQ(findAppIcon("foot", "foot", 32, 1, "hicolor", bases, dirs), d + "foot.png");
    CHECK_EQ(findAppIcon("Steam", "steam", 32, 1, "hicolor", bases, dirs), d + "steam-icon.png");
    CHECK_EQ(findAppIcon("gimp", "", 32, 1, "hicolor", bases, dirs), d + "gimp.png"); // Icon=gimp.png
    CHECK_EQ(findAppIcon("XTerm", "xterm", 32, 1, "hicolor", bases, dirs), d + "xterm.png"); // no entry: the names
    CHECK_EQ(findAppIcon("XTerm", "", 32, 1, "hicolor", bases, dirs), d + "xterm.png");      // in lower case
    CHECK_EQ(findAppIcon("none", "", 32, 1, "hicolor", bases, dirs), std::string());
    CHECK_EQ(findAppIcon("../../etc/x", "", 32, 1, "hicolor", bases, dirs), std::string());
    clearDesktopEntryCache();
}

static void testNetWmIcon() {
    auto px = [](const SurfacePtr &s, int x, int y) {
        cairo_surface_flush(s.get());
        auto *row = cairo_image_surface_get_data(s.get()) + y * cairo_image_surface_get_stride(s.get());
        return reinterpret_cast<const uint32_t *>(row)[x];
    };
    // 2x1: opaque red, half transparent white; then 1x1 opaque blue
    std::vector<uint32_t> d = {2, 1, 0xffff0000, 0x80ffffff, 1, 1, 0xff0000ff};
    auto im = parseNetWmIcon(d.data(), d.size());
    CHECK_EQ(im.size(), size_t(2));
    if (im.size() == 2) {
        CHECK_EQ(cairo_image_surface_get_width(im[0].get()), 2);
        CHECK_EQ(px(im[0], 0, 0), 0xffff0000u);
        CHECK_EQ(px(im[0], 1, 0), 0x80808080u); // premultiplied
        CHECK_EQ(px(im[1], 0, 0), 0xff0000ffu);
    }
    // a truncated entry ends it; a too large or empty one too
    std::vector<uint32_t> t = {1, 1, 0xff00ff00, 4, 4, 1, 2, 3};
    CHECK_EQ(parseNetWmIcon(t.data(), t.size()).size(), size_t(1));
    std::vector<uint32_t> big = {5000, 1, 0};
    CHECK_EQ(parseNetWmIcon(big.data(), big.size()).size(), size_t(0));
    std::vector<uint32_t> zero = {0, 0, 1, 1, 0xff00ff00};
    CHECK_EQ(parseNetWmIcon(zero.data(), zero.size()).size(), size_t(0));
    CHECK_EQ(parseNetWmIcon(nullptr, 0).size(), size_t(0));
    std::vector<uint32_t> one = {7};
    CHECK_EQ(parseNetWmIcon(one.data(), one.size()).size(), size_t(0));
    std::vector<uint32_t> huge = {0xffffffffu, 0xffffffffu, 0};
    CHECK_EQ(parseNetWmIcon(huge.data(), huge.size()).size(), size_t(0));

    // the best size: the smallest at least as large, else the largest
    std::vector<uint32_t> sizes;
    for (uint32_t side : {16u, 48u, 32u}) {
        sizes.push_back(side);
        sizes.push_back(side);
        for (uint32_t i = 0; i < side * side; ++i)
            sizes.push_back(side == 16 ? 0xffff0000 : side == 32 ? 0xff00ff00 : 0xff0000ff);
    }
    auto imgs = parseNetWmIcon(sizes.data(), sizes.size());
    CHECK_EQ(imgs.size(), size_t(3));
    auto at = iconAtSize(imgs, 24);
    CHECK(at && cairo_image_surface_get_width(at.get()) == 24);
    if (at)
        CHECK_EQ(px(at, 12, 12), 0xff00ff00u); // from 32x32
    at = iconAtSize(imgs, 16);
    if (at)
        CHECK_EQ(px(at, 8, 8), 0xffff0000u);   // 16x16 as is
    at = iconAtSize(imgs, 64);
    if (at)
        CHECK_EQ(px(at, 32, 32), 0xff0000ffu); // the largest, 48x48
    CHECK(!iconAtSize({}, 24));
    CHECK(!iconAtSize(imgs, 0));
}

static void writeText(const std::string &p, const std::string &text) {
    FILE *f = fopen(p.c_str(), "w");
    if (f) {
        fputs(text.c_str(), f);
        fclose(f);
    }
}

static void testDefaultFiles() {
    // the texts: they parse, the menu has its programs and the styles
    std::string menu = defaultFileText("menu", "/opt/fbwl");
    CHECK(menu.find("@FBWL_DATADIR@") == std::string::npos);
    CHECK(menu.find("[stylesdir] (/opt/fbwl/styles)") != std::string::npos);
    MenuFile mf = parseMenuText(menu);
    CHECK(mf.errors.empty());
    CHECK_EQ(mf.title, std::string("Fluxbox"));
    bool apps = false, terminal = false;
    for (const MenuEntry &e : mf.items) {
        apps |= e.tag == "applications" && e.label == "Applications";
        terminal |= e.tag == "exec" && e.command == "x-terminal-emulator";
    }
    CHECK(apps);
    CHECK(terminal);
    KeysParseResult kr = parseKeys(defaultFileText("keys"));
    CHECK(kr.errors.empty());
    CHECK(kr.bindings.size() > 50);
    std::string init = defaultFileText("init");
    CHECK(init.find("session.screen0.workspaces:") != std::string::npos);
    CHECK(defaultFileText("apps").empty());

    // written where missing, never over a file (or a dangling symlink)
    std::string d = "/tmp/fbwl-defaultfiles";
    if (system(("rm -rf " + d).c_str()) != 0)
        return;
    std::string err;
    auto w = installDefaultFiles(d + "/sub/.fluxbox", &err);
    CHECK_EQ(w.size(), size_t(3));
    CHECK(err.empty());
    CHECK_EQ(readFile(d + "/sub/.fluxbox/keys"), defaultFileText("keys"));
    CHECK(installDefaultFiles(d + "/sub/.fluxbox").empty()); // all there
    writeText(d + "/sub/.fluxbox/menu", "mine\n");
    unlink((d + "/sub/.fluxbox/keys").c_str());
    CHECK(symlink((d + "/nowhere").c_str(), (d + "/sub/.fluxbox/keys").c_str()) == 0);
    unlink((d + "/sub/.fluxbox/init").c_str());
    w = installDefaultFiles(d + "/sub/.fluxbox", &err);
    CHECK_EQ(w.size(), size_t(1));
    CHECK(w.size() == 1 && w[0] == "init");
    CHECK_EQ(readFile(d + "/sub/.fluxbox/menu"), std::string("mine\n"));
    CHECK(!fileExists(d + "/nowhere")); // the symlink was not followed
    // a directory that cannot be made
    writeText(d + "/file", "x");
    err.clear();
    CHECK(installDefaultFiles(d + "/file/.fluxbox", &err).empty());
    CHECK(!err.empty());
}

static void testDesktopApps() {
    DesktopEnv env;
    env.desktops = {"fluxbox"};
    env.locales = localeNames("sv_SE.UTF-8");
    env.terminal = "term";
    env.haveProgram = [](const std::string &p) { return p.find("missing") == std::string::npos; };

    CHECK(localeNames("sv_SE.UTF-8@euro") == (std::vector<std::string>{"sv_SE@euro", "sv_SE", "sv@euro", "sv"}));
    CHECK(localeNames("de") == (std::vector<std::string>{"de"}));
    CHECK(localeNames("C.UTF-8").empty());
    CHECK(localeNames("").empty());

    // field codes
    CHECK_EQ(execToCommand("firefox %u", "Firefox", "firefox", ""), std::string("firefox"));
    CHECK_EQ(execToCommand("gimp-2.10 %U", "GIMP", "", ""), std::string("gimp-2.10"));
    CHECK_EQ(execToCommand("app %i --name %c %k 100%%", "It's", "ic", "/a b.desktop"),
             std::string("app --icon 'ic' --name 'It'\\''s' '/a b.desktop' 100%"));
    CHECK_EQ(execToCommand("app %i", "A", "", ""), std::string("app"));
    CHECK_EQ(execToCommand("sh -c \"echo \\\"x\\\"\" %f", "A", "", ""), std::string("sh -c \"echo \\\"x\\\"\""));
    CHECK_EQ(execToCommand("app %", "A", "", ""), std::string("app"));

    // the program an entry runs
    CHECK_EQ(execProgram("firefox %u"), std::string("firefox"));
    CHECK_EQ(execProgram("  \"/opt/my app/run\" --x"), std::string("/opt/my app/run"));
    CHECK_EQ(execProgram("env WINEPREFIX=\"/home/u/Games/a b\" wine C:\\\\x.exe"), std::string("wine"));
    CHECK_EQ(execProgram("env -u FOO BAR=1 -i prog"), std::string("prog"));
    CHECK_EQ(execProgram("/usr/bin/env A=1 prog"), std::string("prog"));
    CHECK_EQ(execProgram("LANG=C prog"), std::string("prog"));
    CHECK_EQ(execProgram("'it'\\''s' x"), std::string("it's"));
    CHECK_EQ(execProgram("my\\ prog x"), std::string("my prog"));
    CHECK_EQ(execProgram("sh -c \"a=1 b\""), std::string("sh"));
    CHECK_EQ(execProgram("1=x prog"), std::string("1=x")); // not a NAME=
    CHECK_EQ(execProgram("env A=1"), std::string());
    CHECK_EQ(execProgram(""), std::string());

    DesktopApp a;
    CHECK(parseDesktopEntry("[Desktop Entry]\nType=Application\nName=Files\nName[sv]=Filer\nExec=nautilus "
                            "--new-window %U\nIcon=org.gnome.Nautilus\nCategories=GNOME;GTK;Utility;Core;\n"
                            "[Desktop Action new-window]\nName=New Window\nExec=other\n",
                            "org.gnome.Nautilus", env, a));
    CHECK_EQ(a.name, std::string("Filer")); // Name[sv] for sv_SE
    CHECK_EQ(a.command, std::string("nautilus --new-window"));
    CHECK_EQ(a.category, std::string("Utility"));
    CHECK_EQ(a.icon, std::string("org.gnome.Nautilus"));
    CHECK(parseDesktopEntry("[Desktop Entry]\nType=Application\nName=Top\nExec=htop\nTerminal=true\n"
                            "Categories=System;Monitor;\nPath=/tmp/my dir\n", "htop", env, a));
    CHECK_EQ(a.command, std::string("cd '/tmp/my dir' && term -e htop"));
    CHECK_EQ(a.category, std::string("System"));
    CHECK(parseDesktopEntry("[Desktop Entry]\nType=Application\nName=Player\nExec=mpv\nCategories=Video;Player\n",
                            "mpv", env, a));
    CHECK_EQ(a.category, std::string("AudioVideo"));
    CHECK(parseDesktopEntry("[Desktop Entry]\nType=Application\nName=X\\sY\nExec=x\n", "x", env, a));
    CHECK_EQ(a.name, std::string("X Y")); // \s
    CHECK_EQ(a.category, std::string());
    // not for the menu
    const char *no[] = {
        "[Desktop Entry]\nType=Link\nName=L\nURL=http://x\n",
        "[Desktop Entry]\nName=NoType\nExec=x\n",
        "[Desktop Entry]\nType=Application\nName=N\nExec=x\nNoDisplay=true\n",
        "[Desktop Entry]\nType=Application\nName=H\nExec=x\nHidden=True\n",
        "[Desktop Entry]\nType=Application\nName=G\nExec=x\nOnlyShowIn=GNOME;Unity;\n",
        "[Desktop Entry]\nType=Application\nName=K\nExec=x\nNotShowIn=KDE;FluxBox;\n",
        "[Desktop Entry]\nType=Application\nName=T\nExec=x\nTryExec=missing\n",
        "[Desktop Entry]\nType=Application\nName=E\n",
        "[Desktop Entry]\nType=Application\nExec=x\n",
        "[Other]\nType=Application\nName=O\nExec=x\n",
        "[Desktop Entry]\nType=Application\nName=M\nExec=missing --x\n",
        "[Desktop Entry]\nType=Application\nName=W\nExec=env WINEPREFIX=\"/p\" missing C:\\\\a.exe\n",
        "[Desktop Entry]\nType=Application\nName=P\nExec=./missing\nPath=.\n",
        "[Desktop Entry]\nType=Application\nName=Q\nExec=\"\"\n",
    };
    for (const char *t : no)
        CHECK(!parseDesktopEntry(t, "no", env, a));
    CHECK(parseDesktopEntry("[Desktop Entry]\nType=Application\nName=F\nExec=x\nOnlyShowIn=GNOME;fluxbox;\n"
                            "TryExec=there\n", "f", env, a));
    // ./game in Path=: looked for there
    std::string asked;
    DesktopEnv env2 = env;
    env2.haveProgram = [&asked](const std::string &p) { asked = p; return true; };
    CHECK(parseDesktopEntry("[Desktop Entry]\nType=Application\nName=G\nExec=./game -w\nPath=/opt/g\n", "g", env2, a));
    CHECK_EQ(asked, std::string("/opt/g/./game"));
    CHECK_EQ(a.command, std::string("cd '/opt/g' && ./game -w"));
    CHECK(parseDesktopEntry("[Desktop Entry]\nType=Application\nName=Wi\nExec=winecfg\nCategories=Wine;\n", "w", env, a));
    CHECK_EQ(a.category, std::string("Wine"));

    // directories: the first one with an id decides, subdirectories, sorted
    std::string b = "/tmp/fbwl-desktopapps";
    if (system(("rm -rf " + b + " && mkdir -p " + b + "/user " + b + "/sys/kde").c_str()) != 0)
        return;
    std::vector<std::string> dirs = {b + "/user", b + "/sys"};
    std::string sig0 = applicationsSignature(dirs);
    usleep(20000); // a directory's time may be coarse
    writeText(b + "/sys/zed.desktop", "[Desktop Entry]\nType=Application\nName=zed\nExec=zed\n");
    writeText(b + "/sys/alpha.desktop", "[Desktop Entry]\nType=Application\nName=Alpha\nExec=alpha\n");
    writeText(b + "/sys/gone.desktop", "[Desktop Entry]\nType=Application\nName=Gone\nExec=gone\n");
    writeText(b + "/user/gone.desktop", "[Desktop Entry]\nType=Application\nName=Gone\nExec=gone\nHidden=true\n");
    writeText(b + "/user/alpha.desktop", "[Desktop Entry]\nType=Application\nName=Alpha mine\nExec=mine\n");
    writeText(b + "/sys/kde/konsole.desktop", "[Desktop Entry]\nType=Application\nName=Konsole\nExec=konsole\n");
    writeText(b + "/sys/readme.txt", "not an entry");
    auto list = readApplications(dirs, env);
    std::string got;
    for (const auto &x : list)
        got += x.id + "=" + x.command + ";";
    CHECK_EQ(got, std::string("alpha=mine;kde-konsole=konsole;zed=zed;"));

    // Wine's entries: in its folders, the Wine category; deep ones too
    std::string w = b + "/wine/applications";
    if (system(("mkdir -p '" + w + "/wine/Programs/Pub/Game One/Extras'").c_str()) != 0)
        return;
    writeText(w + "/wine/Programs/Pub/Game One/Game One.desktop",
              "[Desktop Entry]\nType=Application\nName=Game One\nExec=env WINEPREFIX=\"/p\" wine a.exe\n");
    writeText(w + "/wine/Programs/Pub/Game One/Extras/Manual.desktop",
              "[Desktop Entry]\nType=Application\nName=Manual\nExec=env WINEPREFIX=\"/p\" wine m.exe\n");
    writeText(w + "/wine/Programs/Gone.desktop",
              "[Desktop Entry]\nType=Application\nName=Gone\nExec=env WINEPREFIX=\"/p\" missing g.exe\n");
    auto wl = readApplications({w}, env);
    got.clear();
    for (const auto &x : wl) {
        got += x.name + "=" + x.category + ":";
        for (const auto &f : x.folders)
            got += f + "/";
        got += ";";
    }
    CHECK_EQ(got, std::string("Game One=Wine:Pub/Game One/;Manual=Wine:Pub/Game One/Extras/;"));
    std::string sig1 = applicationsSignature(dirs);
    CHECK(sig1 != sig0);
    CHECK_EQ(applicationsSignature(dirs), sig1); // nothing changed
    usleep(20000);
    unlink((b + "/sys/zed.desktop").c_str());
    CHECK(applicationsSignature(dirs) != sig1); // a program removed
    // a directory that does not exist yet, then does
    std::vector<std::string> later = {b + "/later"};
    std::string s0 = applicationsSignature(later);
    usleep(20000);
    mkdir((b + "/later").c_str(), 0755);
    CHECK(applicationsSignature(later) != s0);
}

static void testAutoScale() {
    CHECK_EQ(autoScale(3840, 2160, 699, 395, false), 1.25); // 32" 4K
    CHECK_EQ(autoScale(3840, 2160, 597, 336, false), 1.5);  // 27" 4K
    CHECK_EQ(autoScale(2560, 1440, 597, 336, false), 1.0);  // 27" 1440p
    CHECK_EQ(autoScale(1920, 1080, 527, 296, false), 1.0);  // 24" 1080p
    CHECK_EQ(autoScale(5120, 2880, 597, 336, false), 2.0);  // 27" 5K
    CHECK_EQ(autoScale(2880, 1800, 302, 189, true), 1.75);  // 14" laptop panel
    CHECK_EQ(autoScale(1920, 1080, 344, 194, true), 1.0);   // 15.6" 1080p laptop
    CHECK_EQ(autoScale(2160, 3840, 699, 395, false), 1.25); // rotated
    CHECK_EQ(autoScale(3840, 2160, 0, 0, false), 1.0);      // size not known
    CHECK_EQ(autoScale(3840, 2160, 160, 90, false), 1.0);   // a TV's aspect ratio as its size (16 x 9 cm)
    CHECK_EQ(autoScale(1920, 1080, 160, 90, false), 1.0);   // the same at 1080p (305 dpi)
    CHECK_EQ(autoScale(1920, 1200, 160, 100, false), 1.0);  // 16 x 10 cm
    CHECK_EQ(autoScale(3840, 2160, 40, 30, false), 1.0);    // under 10 cm
    CHECK_EQ(autoScale(1920, 1080, 400, 400, false), 1.0);  // not the shape of the picture
    CHECK_EQ(autoScale(7680, 4320, 700, 394, false), 2.5);  // 32" 8K
    CHECK_EQ(autoScale(3840, 2160, 290, 163, false), 3.0);  // 336 dpi: at most 3
    CHECK_EQ(autoScale(3840, 2400, 302, 189, true), 2.5);   // 14" 4K laptop panel
    CHECK_EQ(autoScale(0, 0, 600, 340, false), 1.0);

    // output.<name>.transform and .position
    int t = -1;
    CHECK(parseTransform("90", t) && t == 1);
    CHECK(parseTransform(" Flipped-270 ", t) && t == 7);
    CHECK(parseTransform("normal", t) && t == 0);
    CHECK(!parseTransform("45", t));
    CHECK_EQ(transformName(6), std::string("flipped-180"));
    CHECK_EQ(transformName(9), std::string("normal"));
    int px = 0, py = 0;
    CHECK(parsePosition("3072,0", px, py) && px == 3072 && py == 0);
    CHECK(parsePosition(" -1280 , 100 ", px, py) && px == -1280 && py == 100);
    CHECK(parsePosition("10 20", px, py) && px == 10 && py == 20);
    CHECK(!parsePosition("10", px, py));
    CHECK(!parsePosition("a,b", px, py));
}

static void testToolbarSettings() {
    // the clock: 12 / 24 hours (fluxbox' ClockTool menu)
    CHECK(!clockIs12h("%k:%M"));
    CHECK(clockIs12h("%l:%M %p"));
    CHECK(clockIs12h("%r"));
    CHECK(!clockIs12h("100%% %H"));
    CHECK_EQ(clock12h("%k:%M"), std::string("%l:%M %p"));
    CHECK_EQ(clock12h("%a %H:%M"), std::string("%a %I:%M %p"));
    CHECK_EQ(clock12h("%T"), std::string("%r")); // %r has AM/PM
    CHECK_EQ(clock12h("%I:%M %p"), std::string("%I:%M %p"));
    CHECK_EQ(clock24h("%l:%M %p"), std::string("%k:%M"));
    CHECK_EQ(clock24h("%a %I:%M%P"), std::string("%a %H:%M"));
    CHECK_EQ(clock24h("%r"), std::string("%T"));
    CHECK_EQ(clock24h(clock12h("%d %b %k:%M")), std::string("%d %b %k:%M"));
    CHECK_EQ(clock12h("50%%H %H"), std::string("50%%H %I %p")); // %% is a literal %
    // glibc's flags and width: %02k
    CHECK(!clockIs12h("%d %b, %a %02k:%M:%S"));
    CHECK_EQ(clock12h("%d %b, %a %02k:%M:%S"), std::string("%d %b, %a %02l:%M:%S %p"));
    CHECK(clockIs12h("%d %b, %a %02l:%M:%S %p"));
    CHECK_EQ(clock24h("%d %b, %a %02l:%M:%S %p"), std::string("%d %b, %a %02k:%M:%S"));
    CHECK_EQ(clock24h("%-I:%M %^p"), std::string("%-H:%M"));
    CHECK_EQ(clock12h("%OH"), std::string("%OI %p"));
    CHECK_EQ(clock12h("x %"), std::string("x % %p")); // a lone % at the end

    // iconbar.mode: the pattern and the {static} {groups} options
    CHECK_EQ(iconbarPattern("{static groups} (workspace)"), std::string("(workspace)"));
    CHECK_EQ(iconbarPattern("{static}  (Workspace)   (minimized=no)"), std::string("(workspace) (minimized=no)"));
    CHECK_EQ(iconbarPattern("{static groups}"), std::string());
    CHECK_EQ(iconbarPattern("none"), std::string("none"));
    CHECK(iconbarOption("{static groups} (workspace)", "groups"));
    CHECK(!iconbarOption("{static} (workspace)", "groups"));
    CHECK_EQ(iconbarWithPattern("{static} (workspace)", ""), std::string("{static}"));
    CHECK_EQ(iconbarWithPattern("{static groups} (workspace)", "(minimized=yes)"),
             std::string("{static groups} (minimized=yes)"));
    CHECK_EQ(iconbarWithPattern("(workspace)", "none"), std::string("none"));
    CHECK_EQ(iconbarWithOption("{static} (workspace)", "groups", true), std::string("{static groups} (workspace)"));
    CHECK_EQ(iconbarWithOption("{groups} (workspace)", "static", true), std::string("{static groups} (workspace)"));
    CHECK_EQ(iconbarWithOption("{static groups} (workspace)", "static", false), std::string("{groups} (workspace)"));
    CHECK_EQ(iconbarWithOption("{static} (workspace)", "static", false), std::string("(workspace)"));
    CHECK_EQ(iconbarWithOption("{static groups}", "groups", false), std::string("{static}"));
    // the fps tool's text: %d the number, %% a %, nothing else read
    CHECK_EQ(formatNumber("%d fps", 240), std::string("240 fps"));
    CHECK_EQ(formatNumber("%d Hz", 48), std::string("48 Hz"));
    CHECK_EQ(formatNumber("%d%%", 7), std::string("7%"));
    CHECK_EQ(formatNumber("%s %n %x", 1), std::string("%s %n %x"));
    CHECK_EQ(formatNumber("fps", 5), std::string("fps"));
    CHECK_EQ(formatNumber("%d/%d", 3), std::string("3/3"));
    // toolbar.tools: on and off from the Tools menu, the others kept in order
    const std::string mine = "prevworkspace, workspacename, nextworkspace, iconbar, keyboardlayout, fps, clock";
    CHECK(toolsHas(mine, "fps"));
    CHECK(toolsHas(" iconbar ,FPS", "fps"));
    CHECK(!toolsHas(mine, "systemtray"));
    CHECK_EQ(toolsWith(mine, "fps", false),
             std::string("prevworkspace, workspacename, nextworkspace, iconbar, keyboardlayout, clock"));
    // back to its place: after keyboardlayout, before the clock
    CHECK_EQ(toolsWith(toolsWith(mine, "fps", false), "fps", true), mine);
    CHECK_EQ(toolsWith("iconbar, clock", "systemtray", true), std::string("iconbar, systemtray, clock"));
    CHECK_EQ(toolsWith("clock, iconbar", "fps", true), std::string("clock, iconbar, fps"));
    CHECK_EQ(toolsWith("", "clock", true), std::string("clock"));
    CHECK_EQ(toolsWith("clock", "clock", false), std::string(""));
    // already there: not twice
    CHECK_EQ(toolsWith("iconbar, fps", "fps", true), std::string("iconbar, fps"));
    CHECK(toolsHas(kDefaultToolbarTools, "clock"));
}

static void testLayoutNames() {
    CHECK_EQ(layoutShortName("se,us", "", 0, "Swedish"), std::string("se"));
    CHECK_EQ(layoutShortName("se,us", "", 1, "English (US)"), std::string("us"));
    CHECK_EQ(layoutShortName(" se , us ", "", 1, "x"), std::string("us"));
    CHECK_EQ(layoutShortName("us,us", ",intl", 0, "x"), std::string("us"));
    CHECK_EQ(layoutShortName("us,us", ",intl", 1, "x"), std::string("us(intl)"));
    CHECK_EQ(layoutShortName("de", "nodeadkeys", 0, "x"), std::string("de")); // only one: no variant
    CHECK_EQ(layoutShortName("se", "", 2, "Third"), std::string("Third"));     // beyond the setting
    CHECK_EQ(layoutShortName("se,,us", "", 1, "Empty"), std::string("Empty"));

    // the XKB list
    auto list = parseXkbLayoutList("! model\n  pc105  Generic 105-key PC\n\n! layout\n  us   English (US)\n"
                                   "  se   Swedish\n  de   German\n  custom  A user-defined custom Layout\n\n! variant\n  nodeadkeys  de: German (no dead keys)\n"
                                   "  deadacute   de: German (dead acute)\n  intl  us: English (US, intl.)\n\n"
                                   "! option\n  grp  Switching\n");
    CHECK_EQ(list.size(), size_t(3));
    if (list.size() == 3) {
        CHECK_EQ(list[0].name, std::string("English (US)")); // by name
        CHECK_EQ(list[1].code, std::string("de"));
        CHECK_EQ(list[2].code, std::string("se"));
        CHECK_EQ(list[1].variants.size(), size_t(2));
        if (list[1].variants.size() == 2)
            CHECK_EQ(list[1].variants[0].first, std::string("deadacute")); // by name too
        CHECK(list[2].variants.empty());
    }
    // adding and removing in the settings, the variants in step
    std::string l = "se,us", v = "";
    addKeyboardLayout(l, v, "de", "");
    CHECK_EQ(l + "|" + v, std::string("se,us,de|"));
    addKeyboardLayout(l, v, "us", "intl");
    CHECK_EQ(l + "|" + v, std::string("se,us,de,us|,,,intl"));
    removeKeyboardLayout(l, v, 3);
    CHECK_EQ(l + "|" + v, std::string("se,us,de|"));
    removeKeyboardLayout(l, v, 0);
    CHECK_EQ(l + "|" + v, std::string("us,de|"));
    removeKeyboardLayout(l, v, 7); // not there
    CHECK_EQ(l + "|" + v, std::string("us,de|"));
    l = "";
    v = "";
    addKeyboardLayout(l, v, "se", "nodeadkeys");
    CHECK_EQ(l + "|" + v, std::string("se|nodeadkeys"));
}

static void testAppsEdit() {
    const std::string text = "# my apps\n[app] (name=mpv) (class=mpv)\n  [Layer]\t{2}\n  [Close]\t{yes}\n[end]\n\n"
                             "[group] (workspace)\n[app] (name=a)\n[app] (name=b)\n  [Sticky]\t{yes}\n[end]\n"
                             "[app] (class=Foot)\n[end]\n";
    AppsFile f = parseApps(text);
    CHECK_EQ(f.rules.size(), size_t(4));
    if (f.rules.size() != 4)
        return;
    CHECK_EQ(f.rules[0].line, 2);
    CHECK_EQ(f.rules[0].lineEnd, 5);
    CHECK_EQ(f.rules[1].groupLine, 7);
    CHECK_EQ(f.rules[2].lineEnd, 11);
    CHECK_EQ(f.rules[3].line, 12);
    CHECK_EQ(appsPropertyLine("position", "UPPERLEFT", "10 20"), std::string("  [Position]\t(UPPERLEFT)\t{10 20}"));

    // a property set: its line replaced, the rest byte for byte
    std::string t = appsSetProperty(text, 0, "layer", "", "6");
    CHECK_EQ(t, std::string("# my apps\n[app] (name=mpv) (class=mpv)\n  [Layer]\t{6}\n  [Close]\t{yes}\n[end]\n\n"
                            "[group] (workspace)\n[app] (name=a)\n[app] (name=b)\n  [Sticky]\t{yes}\n[end]\n"
                            "[app] (class=Foot)\n[end]\n"));
    // added before [end]
    t = appsSetProperty(text, 3, "workspace", "", "1");
    CHECK(t.find("[app] (class=Foot)\n  [Workspace]\t{1}\n[end]\n") != std::string::npos);
    CHECK_EQ(t.substr(0, 100), text.substr(0, 100));
    // removed
    t = appsRemoveProperty(text, 0, "close");
    CHECK(t.find("[Close]") == std::string::npos);
    CHECK(t.find("  [Layer]\t{2}\n[end]\n") != std::string::npos);
    // a group's [app]: not changed (an entry of its own instead)
    CHECK_EQ(appsSetProperty(text, 1, "layer", "", "6"), text);
    CHECK_EQ(appsRemoveRule(text, 2), text);
    // a new entry before a line, and at the end
    int line = 0;
    t = appsAddRule(text, "(name=a) (class=A)", 7, line);
    CHECK_EQ(line, 7);
    CHECK(t.find("\n[app] (name=a) (class=A)\n[end]\n[group] (workspace)\n") != std::string::npos);
    AppsFile f2 = parseApps(t);
    CHECK(f2.rules.size() == 5 && f2.rules[1].line == 7 && f2.rules[1].groupLine == 0);
    t = appsAddRule("", "(name=x)", 0, line);
    CHECK_EQ(t, std::string("[app] (name=x)\n[end]\n"));
    CHECK_EQ(line, 1);
    // a rule removed: its lines, the others stay
    t = appsRemoveRule(text, 0);
    CHECK_EQ(t, std::string("# my apps\n\n[group] (workspace)\n[app] (name=a)\n[app] (name=b)\n  [Sticky]\t{yes}\n[end]\n"
                            "[app] (class=Foot)\n[end]\n"));
    // every other line exactly as it was (also indented ones)
    t = appsRemoveRule(text, 3);
    CHECK_EQ(t, text.substr(0, text.find("[app] (class=Foot)")));
    // duplicates of a property: one left
    t = appsSetProperty("[app] (name=d)\n  [Layer] {2}\n  [Layer] {4}\n[end]\n", 0, "layer", "", "8");
    CHECK_EQ(t, std::string("[app] (name=d)\n  [Layer]\t{8}\n[end]\n"));
    // no final newline: none added
    CHECK_EQ(appsSetProperty("[app] (name=n)\n[end]", 0, "sticky", "", "yes"),
             std::string("[app] (name=n)\n  [Sticky]\t{yes}\n[end]"));
    // patterns
    CHECK_EQ(appsEscapePattern("org.gnome.Nautilus"), std::string("org\\.gnome\\.Nautilus"));
    CHECK_EQ(appsEscapePattern("a(b)c"), std::string("a\\(b.c"));
}

static void testAdaptiveSync() {
    using M = AdaptiveSyncMode;
    CHECK(parseAdaptiveSyncMode("") == M::Fullscreen); // the default
    CHECK(parseAdaptiveSyncMode("fullscreen") == M::Fullscreen);
    CHECK(parseAdaptiveSyncMode(" FullScreen ") == M::Fullscreen);
    CHECK(parseAdaptiveSyncMode("true") == M::On);
    CHECK(parseAdaptiveSyncMode("on") == M::On);
    CHECK(parseAdaptiveSyncMode("1") == M::On);
    CHECK(parseAdaptiveSyncMode("false") == M::Off);
    CHECK(parseAdaptiveSyncMode("Off") == M::Off);
    CHECK(parseAdaptiveSyncMode("no") == M::Off);
    CHECK(!parseAdaptiveSyncMode("sometimes"));
    CHECK(parseAdaptiveSyncMode("auto") == M::Auto);
    CHECK(parseAdaptiveSyncMode(" Auto ") == M::Auto);
    // what the menu writes reads back as the same
    for (M m : {M::Off, M::On, M::Fullscreen, M::Auto})
        CHECK(parseAdaptiveSyncMode(adaptiveSyncSettingValue(m)) == m);
    CHECK_EQ(std::string(adaptiveSyncSettingValue(M::On)), std::string("true"));
    using P = AdaptiveSyncPlan;
    CHECK(adaptiveSyncPlan(M::Off, false) == (P{false, false}));
    CHECK(adaptiveSyncPlan(M::Off, true) == (P{false, false}));
    CHECK(adaptiveSyncPlan(M::On, false) == (P{true, false}));
    CHECK(adaptiveSyncPlan(M::On, true) == (P{true, false}));
    // fullscreen: on all the time (no switching), steady on the desktop
    CHECK(adaptiveSyncPlan(M::Fullscreen, false) == (P{true, true}));
    CHECK(adaptiveSyncPlan(M::Fullscreen, true) == (P{true, false}));
    // auto: the same, for the fullscreen window that is a game
    // (the caller tells whether one is shown)
    CHECK(adaptiveSyncPlan(M::Auto, false) == (P{true, true}));
    CHECK(adaptiveSyncPlan(M::Auto, true) == (P{true, false}));
    CHECK_EQ(std::string(adaptiveSyncSettingValue(M::Auto)), std::string("auto"));
}

static void testHdr() {
    CHECK(parseHdrSetting("") == false); // the default: off
    CHECK(parseHdrSetting("true") == true);
    CHECK(parseHdrSetting(" On ") == true);
    CHECK(parseHdrSetting("1") == true);
    CHECK(parseHdrSetting("false") == false);
    CHECK(parseHdrSetting("no") == false);
    CHECK(!parseHdrSetting("maybe"));
    using P = HdrPlan;
    // not wanted: off, nothing to say
    CHECK(hdrPlan(false, true, true) == (P{false, HdrBlocker::None}));
    CHECK(hdrPlan(false, false, false) == (P{false, HdrBlocker::None}));
    // wanted: on when the monitor and the renderer can, else why not
    CHECK(hdrPlan(true, true, true) == (P{true, HdrBlocker::None}));
    CHECK(hdrPlan(true, false, true) == (P{false, HdrBlocker::Monitor}));
    CHECK(hdrPlan(true, true, false) == (P{false, HdrBlocker::Renderer}));
    CHECK(hdrPlan(true, false, false) == (P{false, HdrBlocker::Monitor})); // the monitor first
    CHECK_EQ(std::string(hdrBlockerText(HdrBlocker::Monitor)), std::string("not supported by this monitor"));
    CHECK_EQ(std::string(hdrBlockerText(HdrBlocker::Renderer)), std::string("needs the Vulkan renderer"));
}

static void testMimeDefaults() {
    MimeEnv e;
    e.configHome = "/h/.config";
    e.dataHome = "/h/.local/share";
    e.configDirs = {"/etc/xdg"};
    e.dataDirs = {"/usr/share"};
    e.desktops = {"gnome"};
    std::vector<std::string> files = mimeappsFiles(e);
    CHECK(!files.empty() && files[0] == "/h/.config/gnome-mimeapps.list");
    CHECK(files.size() > 1 && files[1] == "/h/.config/mimeapps.list");
    CHECK(files.back() == "/usr/share/applications/defaults.list");
    const char *mine = "[Added Associations]\nx-scheme-handler/https=chrome.desktop;\n"
                       "[Default Applications]\nx-scheme-handler/https=firefox_firefox.desktop\n"
                       "inode/directory=thunar.desktop;nautilus.desktop;\n";
    CHECK(mimeappsDefaults(mine, "x-scheme-handler/https") == std::vector<std::string>{"firefox_firefox.desktop"});
    CHECK(mimeappsDefaults(mine, "inode/directory") ==
          (std::vector<std::string>{"thunar.desktop", "nautilus.desktop"}));
    CHECK(mimeappsDefaults(mine, "text/plain").empty());
    std::vector<DesktopApp> apps(4);
    apps[0].id = "chrome";
    apps[0].mimeTypes = {"x-scheme-handler/https", "text/html"};
    apps[1].id = "firefox_firefox";
    apps[2].id = "nautilus";
    apps[3].id = "gnome-calculator";
    apps[3].categories = {"GNOME", "Utility", "Calculator"};
    const char *system = "[Default Applications]\nx-scheme-handler/mailto=thunderbird.desktop\n";
    // the user's default wins; one not installed (thunar) is passed over
    const DesktopApp *b = defaultAppFor(defaultKindTypes("browser"), {mine, system}, apps);
    CHECK(b && b->id == "firefox_firefox");
    const DesktopApp *f = defaultAppFor(defaultKindTypes("files"), {mine, system}, apps);
    CHECK(f && f->id == "nautilus");
    // no default installed: a program that says it handles it
    const DesktopApp *h = defaultAppFor({"text/html"}, {mine}, apps);
    CHECK(h && h->id == "chrome");
    CHECK(!defaultAppFor(defaultKindTypes("mail"), {mine, system}, apps));
    const DesktopApp *c = appWithCategory("Calculator", apps);
    CHECK(c && c->id == "gnome-calculator");
    CHECK(defaultKindTypes("music").empty());
}

static void testDdc() {
    const char *detect = "Display 1\n   I2C bus:          /dev/i2c-2\n   DRM connector:    card1-DP-1\n"
                         "   Monitor:          GBT:AORUS FO32U2P:24090B001535\n\n"
                         "Display 2\n   I2C bus:          /dev/i2c-7\n   DRM_connector:    card1-HDMI-A-1\n"
                         "Invalid display\n   I2C bus:          /dev/i2c-9\n";
    auto b = parseDdcDetect(detect);
    CHECK_EQ(b.size(), size_t(2));
    CHECK_EQ(b["DP-1"], 2);
    CHECK_EQ(b["HDMI-A-1"], 7);
    CHECK(parseDdcDetect("").empty());
    auto l = parseDdcGetvcp("VCP 10 C 80 100\n");
    CHECK(l && l->current == 80 && l->max == 100);
    CHECK(!parseDdcGetvcp("VCP 10 ERR\n"));
    CHECK(!parseDdcGetvcp("nothing"));
    CHECK_EQ(ddcPercent({40, 200}), 20);
    CHECK_EQ(ddcValue(55, 200), 110);
    CHECK_EQ(ddcValue(150, 100), 100);
    using V = std::vector<std::string>;
    CHECK(ddcSetBrightness(2, 70) == (V{"ddcutil", "--bus", "2", "--noverify", "setvcp", "10", "70"}));
    CHECK(ddcGetBrightness(2) == (V{"ddcutil", "--bus", "2", "getvcp", "10", "--terse"}));
}

static void testMediaPlayers() {
    using P = MediaPlayer;
    std::vector<P> none;
    CHECK_EQ(chooseMediaPlayer(none, ""), -1);
    // the one playing
    std::vector<P> one = {{"org.mpris.MediaPlayer2.mpv", ":1.5", "Paused"},
                          {"org.mpris.MediaPlayer2.firefox", ":1.7", "Playing"}};
    CHECK_EQ(chooseMediaPlayer(one, ""), 1);
    // none playing: the one that played last, else a paused one
    std::vector<P> two = {{"a", ":1.5", "Stopped"}, {"b", ":1.6", "Paused"}, {"c", ":1.7", "Stopped"}};
    CHECK_EQ(chooseMediaPlayer(two, ":1.7"), 2);
    CHECK_EQ(chooseMediaPlayer(two, ""), 1);
    CHECK_EQ(chooseMediaPlayer(two, ":1.99"), 1); // gone
    // several playing: the one that played last
    std::vector<P> three = {{"a", ":1.5", "Playing"}, {"b", ":1.6", "Playing"}};
    CHECK_EQ(chooseMediaPlayer(three, ":1.6"), 1);
    CHECK_EQ(chooseMediaPlayer(three, ""), 0);
    // one that did not answer is left out
    std::vector<P> four = {{"a", "", ""}, {"b", ":1.6", "Stopped"}};
    CHECK_EQ(chooseMediaPlayer(four, ""), 1);
    std::vector<P> five = {{"a", "", ""}};
    CHECK_EQ(chooseMediaPlayer(five, ""), -1);
}

static void testFrameStep() {
    using S = FrameSituation;
    using F = FrameStep;
    auto st = [](bool steady, bool shown, bool needs, bool waiting, bool ready) {
        S s;
        s.steady = steady;
        s.haveShown = shown;
        s.needsFrame = needs;
        s.waiting = waiting;
        s.waitingReady = ready;
        return nextFrameStep(s);
    };
    // not held steady: draw when something changed, else nothing
    CHECK(st(false, true, true, false, false) == F::Render);
    CHECK(st(false, true, false, false, false) == F::Idle);
    // held steady: the shown frame again, a new one kept for the GPU
    CHECK(st(true, true, false, false, false) == F::Repeat);
    CHECK(st(true, true, true, false, false) == F::RenderAndWait);
    // nothing of ours on the screen to show again: at once
    CHECK(st(true, false, true, false, false) == F::Render);
    // a kept frame: the shown one again until the GPU is done, then it
    CHECK(st(true, true, true, true, false) == F::Repeat);
    CHECK(st(true, true, false, true, true) == F::CommitWaiting);
    // not held steady any more (a fullscreen window): shown as it is
    CHECK(st(false, true, false, true, false) == F::CommitWaiting);
}

static void testRefreshStats() {
    // 240 Hz: 4.17 ms; a fifth more is late
    const int64_t P = 4166667;
    using C = RefreshStats::Cause;
    RefreshStats r;
    int64_t t = 1000000000;
    uint32_t seq = 10;
    for (int i = 0; i < 5; ++i) { // on time, rendered and repeats
        r.committed(++seq, i % 2, t + 100000, t + 300000);
        CHECK(!r.presented(seq, t += P, P, true));
    }
    CHECK_EQ(r.presents(), uint64_t(5));
    CHECK(r.lateRendered() == 0 && r.lateRepeats() == 0);
    // rendered, its frame event in time, the commit after a refresh: slow
    r.committed(++seq, false, t + 200000, t + P + 500000);
    auto l1 = r.presented(seq, t += P + P / 2, P, true);
    CHECK(l1 && !l1->repeat && l1->cause == C::SlowCommit && l1->gapNs == P + P / 2);
    CHECK_EQ(l1 ? l1->commitAfterNs : 0, P + 500000);
    // a repeat whose frame event came late: the main loop was busy
    r.committed(++seq, true, t + P + 100000, t + P + 200000);
    auto l2 = r.presented(seq, t += 2 * P, P, true);
    CHECK(l2 && l2->repeat && l2->cause == C::LoopBusy);
    // committed in time, still late: the flip
    r.committed(++seq, false, t + 100000, t + 400000);
    auto l3 = r.presented(seq, t += P + P / 2, P, true);
    CHECK(l3 && l3->cause == C::LateFlip);
    CHECK_EQ(r.lateRendered(), uint64_t(2));
    CHECK_EQ(r.lateRepeats(), uint64_t(1));
    CHECK_EQ(r.maxGapNs(), 2 * P);
    r.committed(++seq, false, t, t); // a little jitter: not late
    CHECK(!r.presented(seq, t += P + P / 10, P, true));
    r.committed(++seq, false, t, t); // not held steady: long gaps are idle
    CHECK(!r.presented(seq, t += 50 * P, P, false));
    auto l4 = r.presented(999, t += 3 * P, P, true); // a commit not noted
    CHECK(l4 && !l4->repeat && l4->cause == C::Unknown);
    CHECK_EQ(r.lateRendered(), uint64_t(3));
    CHECK_EQ(std::string(RefreshStats::causeText(C::LoopBusy)).find("main loop") != std::string::npos, true);
}

static void testSpecialKeys() {
    // level changes
    auto up = parseLevelChange("+5%");
    CHECK(up && up->relative && up->percent == 5);
    auto down = parseLevelChange("-10%");
    CHECK(down && down->relative && down->percent == -10);
    auto abs = parseLevelChange("50%");
    CHECK(abs && !abs->relative && abs->percent == 50);
    CHECK(parseLevelChange(" 30 ") && parseLevelChange(" 30 ")->percent == 30);
    CHECK(!parseLevelChange(""));
    CHECK(!parseLevelChange("+%"));
    CHECK(!parseLevelChange("loud"));
    CHECK(!parseLevelChange("+5.5%"));
    CHECK_EQ(applyLevelChange(45, *up), 50);
    CHECK_EQ(applyLevelChange(98, *up), 100); // not above 100
    CHECK_EQ(applyLevelChange(3, *down), 0);
    CHECK_EQ(applyLevelChange(10, *abs), 50);
    // PulseAudio's volume in percent (65536 is 100 %), and back
    CHECK_EQ(volumePercent(65536), 100);
    CHECK_EQ(volumePercent(29491), 45); // as pactl shows it
    CHECK_EQ(volumePercent(0), 0);
    CHECK_EQ(volumePercent(98304), 150); // above 100 % is possible on the server
    CHECK_EQ(volumeFromPercent(100), uint32_t(65536));
    CHECK_EQ(volumePercent(volumeFromPercent(45)), 45);
    CHECK_EQ(volumeFromPercent(-5), uint32_t(0));
    // the speaker for a level (the volume tool, its slider)
    CHECK_EQ(volumeIconName(std::nullopt), std::string("audio-volume-medium-symbolic"));
    CHECK_EQ(volumeIconName(AudioLevel{80, true}), std::string("audio-volume-muted-symbolic"));
    CHECK_EQ(volumeIconName(AudioLevel{0, false}), std::string("audio-volume-muted-symbolic"));
    CHECK_EQ(volumeIconName(AudioLevel{33, false}), std::string("audio-volume-low-symbolic"));
    CHECK_EQ(volumeIconName(AudioLevel{34, false}), std::string("audio-volume-medium-symbolic"));
    CHECK_EQ(volumeIconName(AudioLevel{67, false}), std::string("audio-volume-high-symbolic"));
    // finding programs
    std::string dir = "/tmp/fbwl-test-programs";
    mkdir(dir.c_str(), 0755);
    std::string prog = dir + "/fbwl-fake-tool";
    { std::ofstream f(prog); f << "#!/bin/sh\n"; }
    chmod(prog.c_str(), 0755);
    std::string path = "/nonexistent:" + dir;
    CHECK_EQ(findProgram("fbwl-fake-tool", path.c_str()), prog);
    CHECK_EQ(findProgram("fbwl-no-such-tool", path.c_str()), std::string());
    CHECK_EQ(firstProgram({"fbwl-no-such-tool", "fbwl-fake-tool"}, path.c_str()), std::string("fbwl-fake-tool"));
    CHECK_EQ(firstProgram({"fbwl-no-such-tool"}, path.c_str()), std::string());
    unlink(prog.c_str());
    rmdir(dir.c_str());
}

// what a program started with spawnProgram wrote to its stdout, and its
// exit status (-1: not started)
static std::string spawnOutput(const std::vector<std::string> &argv, int *status, SpawnOptions o = {}) {
    int p[2];
    if (pipe(p) < 0)
        return "(no pipe)";
    o.in = kSpawnDevNull;
    o.out = p[1];
    pid_t pid = spawnProgram(argv, o);
    close(p[1]);
    std::string out;
    char buf[4096];
    ssize_t n;
    while ((n = read(p[0], buf, sizeof buf)) > 0)
        out.append(buf, static_cast<size_t>(n));
    close(p[0]);
    *status = -1;
    if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
        *status = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    }
    return out;
}

// the signals a program started has blocked ("SigBlk") or ignored
// ("SigIgn"), from its /proc/self/status, without glibc's own (32 up to
// SIGRTMIN: its threads' signals, no program's; an environment may have
// them ignored, posix_spawn leaves them)
static unsigned long long spawnedSignals(const std::string &name) {
    int st = 0;
    std::string out = spawnOutput({"cat", "/proc/self/status"}, &st);
    size_t at = out.find(name + ":\t");
    if (at == std::string::npos)
        return ~0ull;
    unsigned long long m = std::stoull(out.substr(at + name.size() + 2, 16), nullptr, 16);
    for (int sig = 32; sig < SIGRTMIN; ++sig)
        m &= ~(1ull << (sig - 1));
    return m;
}

static void testSpawn() {
    int st = 0;
    // its output, its exit status
    CHECK_EQ(spawnOutput({"sh", "-c", "echo started; exit 3"}, &st), std::string("started\n"));
    CHECK_EQ(st, 3);
    // the environment and the working directory are the compositor's
    setenv("FBWL_SPAWN_TEST", "inherited", 1);
    CHECK_EQ(spawnOutput({"sh", "-c", "printf %s \"$FBWL_SPAWN_TEST\""}, &st), std::string("inherited"));
    unsetenv("FBWL_SPAWN_TEST");
    char cwd[4096];
    CHECK(getcwd(cwd, sizeof cwd) != nullptr);
    CHECK_EQ(spawnOutput({"pwd", "-P"}, &st), std::string(cwd) + "\n");
    // stdin /dev/null: nothing to read
    CHECK_EQ(spawnOutput({"sh", "-c", "cat; echo end"}, &st), std::string("end\n"));
    // a program that is not there: not started, said at once
    errno = 0;
    CHECK_EQ(spawnProgram({"fbwl-no-such-program"}), pid_t(-1));
    CHECK_EQ(errno, ENOENT);
    CHECK_EQ(spawnProgram({}), pid_t(-1));
    // what the compositor blocks (the signals it handles) and ignores
    // (SIGPIPE) is not the program's: an empty mask, nothing ignored
    sigset_t blocked, before;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGUSR1);
    sigaddset(&blocked, SIGCHLD);
    sigprocmask(SIG_BLOCK, &blocked, &before);
    void (*pipeBefore)(int) = signal(SIGPIPE, SIG_IGN);
    CHECK_EQ(spawnedSignals("SigBlk"), 0ull);
    CHECK_EQ(spawnedSignals("SigIgn"), 0ull);
    signal(SIGPIPE, pipeBefore);
    sigprocmask(SIG_SETMASK, &before, nullptr);
    // a session of its own, or the compositor's
    SpawnOptions own;
    own.newSession = true;
    // the same number twice: its session is its own pid
    std::string both = spawnOutput({"sh", "-c", "ps -o sid= -p $$ | tr -d \" \"; echo $$"}, &st, own);
    size_t nl = both.find('\n');
    CHECK(nl != std::string::npos && both.substr(0, nl) + "\n" == both.substr(nl + 1));
    std::string sid = spawnOutput({"sh", "-c", "ps -o sid= -p $$ | tr -d \" \""}, &st);
    CHECK_EQ(sid, std::to_string(getsid(0)) + "\n");
}

static void testTrace() {
    const unsigned x11 = unsigned(TraceCategory::X11), xdg = unsigned(TraceCategory::Xdg),
                   grab = unsigned(TraceCategory::Grab), sync = unsigned(TraceCategory::Sync),
                   frame = unsigned(TraceCategory::Frame), focus = unsigned(TraceCategory::Focus),
                   place = unsigned(TraceCategory::Place);
    CHECK_EQ(parseTraceSpec("").mask, 0u);
    CHECK_EQ(parseTraceSpec("x11").mask, x11);
    CHECK_EQ(parseTraceSpec("x11,xdg").mask, x11 | xdg);
    CHECK_EQ(parseTraceSpec(" XDG , Sync ").mask, xdg | sync);
    CHECK_EQ(parseTraceSpec("grab sync").mask, grab | sync);
    CHECK_EQ(parseTraceSpec("all").mask, x11 | xdg | grab | sync | frame | focus | place);
    CHECK_EQ(parseTraceSpec("frame").mask, frame);
    CHECK_EQ(parseTraceSpec("focus").mask, focus);
    CHECK_EQ(parseTraceSpec("place").mask, place);
    TraceSpec bad = parseTraceSpec("xdg,bogus,,");
    CHECK_EQ(bad.mask, xdg);
    CHECK_EQ(bad.unknown.size(), size_t(1));
    CHECK_EQ(bad.unknown.empty() ? std::string() : bad.unknown[0], std::string("bogus"));
    // the older FBWL_TRACE_X11 traced X11 windows and grabs
    CHECK_EQ(traceSpecFromEnv(nullptr, nullptr).mask, 0u);
    CHECK_EQ(traceSpecFromEnv(nullptr, "1").mask, x11 | grab);
    CHECK_EQ(traceSpecFromEnv(nullptr, "0").mask, 0u);
    CHECK_EQ(traceSpecFromEnv("xdg", "1").mask, xdg | x11 | grab);
    CHECK_EQ(traceCategoryNames(), std::string("x11, xdg, grab, sync, frame, focus, place"));
    // the ones in a mask, for the log line saying what is traced
    CHECK_EQ(traceMaskNames(x11 | grab), std::string("x11 grab"));
    CHECK_EQ(traceMaskNames(frame | focus | xdg), std::string("xdg frame focus"));
    CHECK_EQ(traceMaskNames(0), std::string());
    setTraceMask(xdg);
    CHECK(traceOn(TraceCategory::Xdg));
    CHECK(!traceOn(TraceCategory::X11));
    setTraceMask(0);
}

static void testHeldBuffers() {
    int buf1 = 0, buf2 = 0, surfA = 0, surfB = 0; // their addresses are the ids
    auto notCurrent = [](HeldBuffers::Buffer, HeldBuffers::Surface) { return false; };
    {
        // committed, then released: no longer held
        HeldBuffers h;
        CHECK(h.committed(&buf1, &surfA, 0));
        CHECK(!h.committed(&buf1, &surfA, 10)); // again: not new
        CHECK(h.tracks(&buf1));
        h.released(&buf1);
        CHECK(!h.tracks(&buf1));
        CHECK(!h.tracksAny());
        CHECK(h.heldLongerThan(0, 10000, notCurrent).empty());
    }
    {
        // held too long: reported once, not when shown, again after a new commit
        HeldBuffers h;
        h.committed(&buf1, &surfA, 1000);
        h.committed(&buf2, &surfA, 1000);
        auto isBuf2 = [&](HeldBuffers::Buffer b, HeldBuffers::Surface) { return b == &buf2; };
        CHECK(h.heldLongerThan(3000, 3000, notCurrent).empty());
        auto held = h.heldLongerThan(3000, 4500, isBuf2);
        CHECK_EQ(held.size(), size_t(1));
        if (!held.empty()) {
            CHECK(held[0].buffer == &buf1);
            CHECK(held[0].surface == &surfA);
            CHECK_EQ(held[0].ms, 3500u);
        }
        CHECK(h.heldLongerThan(3000, 9000, isBuf2).empty());
        h.committed(&buf1, &surfA, 9000);
        CHECK(h.heldLongerThan(3000, 11000, isBuf2).empty());
        CHECK_EQ(h.heldLongerThan(3000, 12500, isBuf2).size(), size_t(1));
    }
    {
        // its surface gone: reported without it; another surface's buffer stays
        HeldBuffers h;
        h.committed(&buf1, &surfA, 0);
        h.committed(&buf2, &surfB, 0);
        h.surfaceGone(&surfA);
        auto held = h.heldLongerThan(3000, 5000, [&](HeldBuffers::Buffer b, HeldBuffers::Surface) { return b == &buf2; });
        CHECK_EQ(held.size(), size_t(1));
        if (!held.empty()) {
            CHECK(held[0].buffer == &buf1);
            CHECK(held[0].surface == nullptr);
        }
        CHECK(h.tracks(&buf2));
    }
}

int main() {
    testCorners();
    testTextFits();
    testStringUtil();
    testInitWayland();
    testResizeDirection();
    testKeyboardConfig();
    testOutputModes();
    testTabBorder();
    testFocusProtection();
    testClipboardPolicy();
    testIdlePolicy();
    testIconTheme();
    testAppIcons();
    testDefaultFiles();
    testDesktopApps();
    testAutoScale();
    testToolbarSettings();
    testLayoutNames();
    testAppsEdit();
    testTrace();
    testSpawn();
    testSpecialKeys();
    testRefreshStats();
    testFrameStep();
    testMediaPlayers();
    testDdc();
    testMimeDefaults();
    testAdaptiveSync();
    testHeldBuffers();
    testHdr();
    testToolbarDim();
    testSlitLayout();
    testInputConfig();
    testLineEdit();
    testNetWmIcon();
    testResourceDB();
    testColor();
    testTexture();
    testKeys();
    testCommandParser();
    testMenu();
    testApps();
    testTheme();
    testConfig();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
