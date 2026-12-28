// MediaPlayers.cc - the player a media key goes to.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "MediaPlayers.hh"

namespace fbwl {

int chooseMediaPlayer(const std::vector<MediaPlayer> &players, const std::string &lastPlaying) {
    int playing = -1, last = -1, paused = -1, any = -1;
    for (size_t i = 0; i < players.size(); ++i) {
        const MediaPlayer &p = players[i];
        if (p.owner.empty())
            continue; // did not answer
        int idx = static_cast<int>(i);
        bool isLast = !lastPlaying.empty() && p.owner == lastPlaying;
        if (p.status == "Playing" && (playing < 0 || isLast))
            playing = idx;
        if (isLast)
            last = idx;
        if (p.status == "Paused" && paused < 0)
            paused = idx;
        if (any < 0)
            any = idx;
    }
    if (playing >= 0)
        return playing;
    if (last >= 0)
        return last;
    if (paused >= 0)
        return paused;
    return any;
}

} // namespace fbwl
