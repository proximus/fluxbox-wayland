// OutputManagement.cc - wlr-output-management (wlr-randr, kanshi, ...).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "OutputManagement.hh"
#include "Output.hh"
#include "Server.hh"

namespace fbwl {

OutputManagement::OutputManagement(Server &s) : m_server(s) {
    m_mgr = wlr_output_manager_v1_create(s.display);
    m_apply.connect(&m_mgr->events.apply, [this](void *d) {
        apply(static_cast<wlr_output_configuration_v1 *>(d), false);
    });
    m_test.connect(&m_mgr->events.test, [this](void *d) {
        apply(static_cast<wlr_output_configuration_v1 *>(d), true);
    });
}

void OutputManagement::update() {
    wlr_output_configuration_v1 *cfg = wlr_output_configuration_v1_create();
    for (Output *o : m_server.outputs) {
        wlr_output_configuration_head_v1 *head = wlr_output_configuration_head_v1_create(cfg, o->wlr);
        wlr_box box;
        wlr_output_layout_get_box(m_server.outputLayout, o->wlr, &box);
        head->state.enabled = o->wlr->enabled && !wlr_box_empty(&box);
        head->state.x = box.x;
        head->state.y = box.y;
    }
    wlr_output_manager_v1_set_configuration(m_mgr, cfg);
}

void OutputManagement::apply(wlr_output_configuration_v1 *cfg, bool test) {
    bool ok = true;
    wlr_output_configuration_head_v1 *head;
    wl_list_for_each(head, &cfg->heads, link) {
        wlr_output_state st;
        wlr_output_state_init(&st);
        wlr_output_head_v1_state_apply(&head->state, &st);
        if (test)
            ok &= wlr_output_test_state(head->state.output, &st);
        else
            ok &= wlr_output_commit_state(head->state.output, &st);
        wlr_output_state_finish(&st);
    }
    if (!test && ok) {
        wl_list_for_each(head, &cfg->heads, link) {
            if (head->state.enabled)
                wlr_output_layout_add(m_server.outputLayout, head->state.output, head->state.x, head->state.y);
            else
                wlr_output_layout_remove(m_server.outputLayout, head->state.output);
        }
        // what wlr-randr / kanshi set: in init-wayland, so it stays
        wl_list_for_each(head, &cfg->heads, link) {
            if (!head->state.enabled)
                continue;
            for (Output *o : m_server.outputs)
                if (o->wlr == head->state.output)
                    m_server.saveOutputState(o);
        }
    }
    if (ok)
        wlr_output_configuration_v1_send_succeeded(cfg);
    else
        wlr_output_configuration_v1_send_failed(cfg);
    wlr_output_configuration_v1_destroy(cfg);
    if (!test)
        m_server.outputLayoutChanged();
}

} // namespace fbwl
