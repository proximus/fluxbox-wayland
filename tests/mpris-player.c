// mpris-player.c - a media player as the media keys see it (MPRIS), for
// tests/mediakeys.sh:
//
//   mpris-player NAME STATUS LOGFILE
//
// Owns org.mpris.MediaPlayer2.NAME; its PlaybackStatus starts as STATUS
// (Playing, Paused, Stopped). PlayPause, Next, Previous and Stop append
// "NAME METHOD" to LOGFILE; PlayPause switches between Playing and Paused
// and says so (PropertiesChanged). Runs until killed.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <systemd/sd-bus.h>

static const char *name, *logfile;
static char status[16];
static sd_bus *bus;

static void note(const char *method) {
    FILE *f = fopen(logfile, "a");
    if (f) {
        fprintf(f, "%s %s\n", name, method);
        fclose(f);
    }
}

static int method(sd_bus_message *m, void *d, sd_bus_error *e) {
    const char *member = sd_bus_message_get_member(m);
    note(member);
    if (!strcmp(member, "PlayPause")) {
        strcpy(status, strcmp(status, "Playing") ? "Playing" : "Paused");
        sd_bus_emit_properties_changed(bus, "/org/mpris/MediaPlayer2", "org.mpris.MediaPlayer2.Player",
                                       "PlaybackStatus", NULL);
    }
    return sd_bus_reply_method_return(m, "");
}

static int get_status(sd_bus *b, const char *path, const char *iface, const char *prop, sd_bus_message *reply,
                      void *d, sd_bus_error *e) {
    return sd_bus_message_append(reply, "s", status);
}

static const sd_bus_vtable player[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("PlayPause", "", "", method, 0),
    SD_BUS_METHOD("Next", "", "", method, 0),
    SD_BUS_METHOD("Previous", "", "", method, 0),
    SD_BUS_METHOD("Stop", "", "", method, 0),
    SD_BUS_PROPERTY("PlaybackStatus", "s", get_status, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END,
};

int main(int argc, char **argv) {
    if (argc < 4)
        return 2;
    name = argv[1];
    snprintf(status, sizeof status, "%s", argv[2]);
    logfile = argv[3];
    if (sd_bus_open_user(&bus) < 0) {
        fprintf(stderr, "mpris-player: no session bus\n");
        return 1;
    }
    sd_bus_add_object_vtable(bus, NULL, "/org/mpris/MediaPlayer2", "org.mpris.MediaPlayer2.Player", player, NULL);
    char well_known[128];
    snprintf(well_known, sizeof well_known, "org.mpris.MediaPlayer2.%s", name);
    if (sd_bus_request_name(bus, well_known, 0) < 0) {
        fprintf(stderr, "mpris-player: cannot own %s\n", well_known);
        return 1;
    }
    for (;;) {
        int r = sd_bus_process(bus, NULL);
        if (r < 0)
            return 1;
        if (r == 0)
            sd_bus_wait(bus, (uint64_t)-1);
    }
}
