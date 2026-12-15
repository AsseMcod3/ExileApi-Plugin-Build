// robrun_internal/features/audio_sys.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

#include <string>
#include <vector>

namespace rr {
    struct audio_out_dev {
        int wave_id = -1;
        std::string name;
    };

    void play_hitsound( int type, float volume );
    void audio_sys_init( );
    void audio_sys_tick( float dt );
    void audio_sys_restore_all( );

    const std::vector<audio_out_dev>& get_wave_out_devices( );
    const std::vector<std::string>& get_builtin_tracks( );
    void sb_start_track( );
    void sb_stop( );
    bool sb_is_playing( );
}
