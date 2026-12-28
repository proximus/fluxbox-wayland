// Brightness.cc - the brightness keys' monitor brightness (DDC/CI).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Brightness.hh"

#include "LevelOsd.hh"
#include "Process.hh"
#include "Programs.hh"
#include "Server.hh"

#include <algorithm>
#include <cstdlib>

namespace fbwl {

namespace {
// a level read this long ago is trusted (the monitor's own buttons may
// change it meanwhile: read again after that)
constexpr uint32_t kLevelFreshMs = 5000;
} // namespace

void Brightness::change(const std::string &output, const LevelChange &c) {
    if (output.empty())
        return;
    Monitor &m = m_monitors[output];
    if (m.pending && c.relative && m.pending->relative)
        m.pending->percent += c.percent; // a held key: added up
    else
        m.pending = c;
    if (m_detect != Detect::Done) {
        if (std::find(m_waiting.begin(), m_waiting.end(), output) == m_waiting.end())
            m_waiting.push_back(output);
        detect();
        return;
    }
    runNext(output);
}

void Brightness::detect() {
    if (m_detect != Detect::NotYet)
        return;
    if (findProgram("ddcutil", getenv("PATH")).empty()) {
        m_detect = Detect::Done;
        m_noDdcutil = true;
        wlr_log(WLR_ERROR, "brightness: ddcutil is not installed (the monitors' brightness over DDC/CI)");
        m_waiting.clear();
        return;
    }
    m_detect = Detect::Running;
    m_server.processes->run(ddcDetectArgs(), [this](int, const std::string &out) {
        m_buses = parseDdcDetect(out);
        m_detect = Detect::Done;
        for (const auto &[name, bus] : m_buses)
            wlr_log(WLR_INFO, "brightness: %s over DDC/CI on I2C bus %d", name.c_str(), bus);
        std::vector<std::string> waiting;
        waiting.swap(m_waiting);
        for (const std::string &o : waiting)
            runNext(o);
    });
}

void Brightness::runNext(const std::string &output) {
    Monitor &m = m_monitors[output];
    if (m.busy || !m.pending || m_noDdcutil)
        return;
    auto it = m_buses.find(output);
    if (it == m_buses.end()) {
        m.pending.reset();
        if (!m.said)
            wlr_log(WLR_INFO, "brightness: %s has no DDC/CI (not found by ddcutil detect)", output.c_str());
        m.said = true;
        return;
    }
    int bus = it->second;
    LevelChange c = *m.pending;
    m.pending.reset();
    m.busy = true;
    if (m.level && m_server.nowMsec() - m.levelAtMs < kLevelFreshMs) {
        apply(output, c, *m.level);
        return;
    }
    m_server.processes->run(ddcGetBrightness(bus), [this, output, c](int, const std::string &out) {
        Monitor &m = m_monitors[output];
        std::optional<DdcLevel> now = parseDdcGetvcp(out);
        if (!now) {
            if (!m.said)
                wlr_log(WLR_ERROR, "brightness: could not read the brightness of %s over DDC/CI", output.c_str());
            m.said = true;
            m.busy = false;
            m.pending.reset();
            return;
        }
        apply(output, c, *now);
    });
}

void Brightness::apply(const std::string &output, const LevelChange &c, const DdcLevel &now) {
    int bus = m_buses[output];
    int percent = applyLevelChange(ddcPercent(now), c);
    DdcLevel next{ddcValue(percent, now.max), now.max};
    m_server.processes->run(ddcSetBrightness(bus, next.current), [this, output, next, percent](int st, const std::string &) {
        Monitor &m = m_monitors[output];
        m.busy = false;
        if (st == 0) {
            m.level = next;
            m.levelAtMs = m_server.nowMsec();
            if (m_server.levelOsd)
                m_server.levelOsd->show("Brightness", percent);
        } else {
            m.level.reset(); // read again next time
            if (!m.said)
                wlr_log(WLR_ERROR, "brightness: ddcutil could not set the brightness of %s", output.c_str());
            m.said = true;
        }
        runNext(output);
    });
}

} // namespace fbwl
