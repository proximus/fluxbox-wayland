// Background.hh - the desktop background (style texture or wallpaper image).
//
// fbsetbg and feh do not work on wayland. Their command lines (as used in
// session.screen0.rootCommand, menus and ~/.fluxbox/lastwallpaper) are
// interpreted here and the wallpaper is drawn by the compositor itself.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Image.hh"

#include <map>
#include <string>

namespace fbwl {

class Output;
class Server;

class Background {
public:
    explicit Background(Server &s) : m_server(s) {}

    // Returns true when `cmd` was a wallpaper setter that we handled.
    // `remember` stores the choice in ~/.fluxbox/lastwallpaper.wayland
    // (not done for session.screen0.rootCommand at startup).
    bool handleCommand(const std::string &cmd, bool remember = true);
    void setWallpaper(const std::string &path, FillMode mode, bool remember = true);
    bool setRandom(const std::string &dir, FillMode mode); // false: no images in dir
    void restoreLast();      // ~/.fluxbox/lastwallpaper
    void render();           // all outputs
    void render(Output *o);
    void clearWallpaper();
    bool hasWallpaper() const { return !m_path.empty(); }
    bool foundNoPictures() const { return m_noPictures; } // last command: empty random folder

private:
    void saveLast(const std::string &mode_flag, bool random, const std::string &arg);
    Server &m_server;
    std::string m_path;
    FillMode m_mode = FillMode::Fill;
    bool m_randomPerOutput = false;
    std::string m_randomDir;
    // the picture picked for each monitor (by name), kept until the
    // command runs again: redrawing (a mode or scale change, the monitor
    // coming back after a console switch) shows the same one, like X11
    std::map<std::string, std::string> m_randomPick;
    bool m_noPictures = false;
};

} // namespace fbwl
