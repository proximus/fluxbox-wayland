// Brightness.hh - SetBrightness for the monitor under the pointer: an
// external one over DDC/CI with ddcutil (the monitor's own brightness).
// Which bus a monitor is on is found once (ddcutil detect); then per
// monitor one change at a time (ddcutil takes a while), changes asked for
// meanwhile (a held key) added up; the level is shown (LevelOsd).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "AudioCommands.hh"
#include "DdcCommands.hh"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fbwl {

class Server;

class Brightness {
public:
    explicit Brightness(Server &s) : m_server(s) {}
    void change(const std::string &output, const LevelChange &c);

private:
    struct Monitor {
        bool busy = false;
        std::optional<LevelChange> pending;
        std::optional<DdcLevel> level; // last read or set
        uint32_t levelAtMs = 0;
        bool said = false; // that it cannot: once
    };
    void detect();
    void runNext(const std::string &output);
    void apply(const std::string &output, const LevelChange &c, const DdcLevel &now);

    Server &m_server;
    enum class Detect { NotYet, Running, Done } m_detect = Detect::NotYet;
    bool m_noDdcutil = false;
    std::map<std::string, int> m_buses;        // output name -> its I2C bus
    std::map<std::string, Monitor> m_monitors; // by output name
    std::vector<std::string> m_waiting;        // asked while detecting
};

} // namespace fbwl
