// MediaPlayers.hh - which media player a media key (play/pause, next,
// previous, stop) goes to: the players are the MPRIS ones on the session
// bus (org.mpris.MediaPlayer2.*).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

namespace fbwl {

struct MediaPlayer {
    std::string name;   // org.mpris.MediaPlayer2.mpv
    std::string owner;  // its unique bus name (":1.42"), "" when it did not answer
    std::string status; // PlaybackStatus: Playing, Paused, Stopped ("" no answer)
};

// The player playing (if several: the one that played last), else the
// one that played last, else a paused one, else the first that answered;
// -1 when none. lastPlaying: the owner that was seen playing last.
int chooseMediaPlayer(const std::vector<MediaPlayer> &players, const std::string &lastPlaying);

} // namespace fbwl
