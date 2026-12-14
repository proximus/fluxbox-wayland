// OutputManagement.hh - wlr-output-management (wlr-randr, kanshi, ...).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Listener.hh"
#include "wlr.hh"

namespace fbwl {

class Server;

class OutputManagement {
public:
    explicit OutputManagement(Server &s);
    void update(); // publish the current configuration

private:
    void apply(wlr_output_configuration_v1 *cfg, bool test);
    Server &m_server;
    wlr_output_manager_v1 *m_mgr;
    Listener m_apply, m_test;
};

} // namespace fbwl
