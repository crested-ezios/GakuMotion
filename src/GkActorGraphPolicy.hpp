#pragma once
#include <algorithm>
namespace GakuMotion::live_physics_clock
{
    // An owned graph borrowing the rig has to stop before its graph can be
    // destroyed and before the game's original graph may resume.
    template<typename Playing, typename Stop, typename Destroy>
    bool StopBeforeDestroy(Playing playing, Stop stop, Destroy destroy)
    {
        if (playing() != 0 && (!stop() || playing() != 0)) return false;
        return destroy();
    }

    inline bool ValidEmptyTrack(int ports,bool forward,bool reverse,float weight)
    {
        return ports==1 && forward && reverse && weight==1.f;
    }

    // Only a running GameTime graph may be borrowed. Never resume it
    // until the replacement has finished releasing the rig.
    template<class Read, class SetGameTime, class Play>
    bool RestoreRunningGraph(Read read, SetGameTime setGameTime, Play play)
    {
        int mode{};
        unsigned char playing{};
        if (!read(mode,playing)) return false;
        if (mode!=3 && mode!=1) return true; // another owner changed the clock
        if (mode==3 && !setGameTime()) return false;
        if (!playing && !play()) return false;
        return read(mode,playing) && mode==1 && playing;
    }

}
