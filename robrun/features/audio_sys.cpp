// robrun_internal/features/audio_sys.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "audio_sys.hpp"
#include "../core/config.hpp"
#include "../core/dx11_hook.hpp"
#include "../core/il2cpp.hpp"
#include "../game/robrun_sdk.hpp"

#include <Windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace rr {
    namespace {
        constexpr std::uint32_t k_sr = 48000;
        constexpr int k_ch = 2;
        constexpr int k_chunk_frames = 4800; // 100ms per ring buffer slot
        constexpr int k_num_bufs = 3;

        struct wav_pcm_streamer {
            HWAVEOUT hwo = nullptr;
            int opened_dev = -999;
            WAVEHDR hdr[ k_num_bufs ]{};
            std::vector<int16_t> buf[ k_num_bufs ];
            bool active = false;

            void close( ) {
                if ( hwo ) {
                    waveOutReset( hwo );
                    for ( int i = 0; i < k_num_bufs; ++i ) {
                        if ( hdr[ i ].dwFlags & WHDR_PREPARED ) {
                            waveOutUnprepareHeader( hwo, &hdr[ i ], sizeof( WAVEHDR ) );
                        }
                        std::memset( &hdr[ i ], 0, sizeof( WAVEHDR ) );
                    }
                    waveOutClose( hwo );
                    hwo = nullptr;
                }
                opened_dev = -999;
                active = false;
            }

            bool ensure_open( int dev_id ) {
                if ( hwo && opened_dev == dev_id ) return true;
                close( );
                WAVEFORMATEX wfx{};
                wfx.wFormatTag = WAVE_FORMAT_PCM;
                wfx.nChannels = k_ch;
                wfx.nSamplesPerSec = k_sr;
                wfx.wBitsPerSample = 16;
                wfx.nBlockAlign = ( wfx.nChannels * wfx.wBitsPerSample ) / 8;
                wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
                UINT id = ( dev_id < 0 ) ? WAVE_MAPPER : static_cast<UINT>( dev_id );
                if ( waveOutOpen( &hwo, id, &wfx, 0, 0, CALLBACK_NULL ) != MMSYSERR_NOERROR ) {
                    hwo = nullptr;
                    return false;
                }
                opened_dev = dev_id;
                for ( int i = 0; i < k_num_bufs; ++i ) {
                    buf[ i ].assign( k_chunk_frames * k_ch, 0 );
                    std::memset( &hdr[ i ], 0, sizeof( WAVEHDR ) );
                    hdr[ i ].lpData = reinterpret_cast<LPSTR>( buf[ i ].data( ) );
                    hdr[ i ].dwBufferLength = static_cast<DWORD>( buf[ i ].size( ) * sizeof( int16_t ) );
                    if ( waveOutPrepareHeader( hwo, &hdr[ i ], sizeof( WAVEHDR ) ) != MMSYSERR_NOERROR ) {
                        close( );
                        return false;
                    }
                    hdr[ i ].dwFlags |= WHDR_DONE;
                }
                active = true;
                return true;
            }

            bool all_done( ) const {
                if ( !hwo ) return true;
                for ( int i = 0; i < k_num_bufs; ++i ) {
                    if ( !( hdr[ i ].dwFlags & WHDR_DONE ) ) return false;
                }
                return true;
            }

            template <typename FillFn>
            void pump( FillFn&& fill_samples ) {
                if ( !hwo ) return;
                for ( int i = 0; i < k_num_bufs; ++i ) {
                    if ( hdr[ i ].dwFlags & WHDR_DONE ) {
                        bool more = fill_samples( buf[ i ].data( ), k_chunk_frames );
                        if ( !more ) continue;
                        hdr[ i ].dwFlags &= ~WHDR_DONE;
                        if ( waveOutWrite( hwo, &hdr[ i ], sizeof( WAVEHDR ) ) != MMSYSERR_NOERROR ) {
                            close( );
                            return;
                        }
                    }
                }
            }
        };

        std::vector<audio_out_dev> g_devs;
        std::vector<std::string> g_tracks = {
            "Airhorn", "Police Siren", "Sad Brass", "Synth Drop"
        };

        // Cached hit sound PCM buffer + waveOut streamer
        std::mutex g_hit_mtx;
        std::vector<int16_t> g_hit_pcm;
        std::size_t g_hit_cursor = 0;
        bool g_hit_playing = false;
        int g_hit_cached_type = -1;
        float g_hit_cached_vol = -1.0f;
        wav_pcm_streamer g_hit_out;

        // Ambient menu music stereo buffer (lazy-built)
        std::vector<int16_t> g_menu_pcm;
        std::size_t g_menu_cursor = 0;
        wav_pcm_streamer g_menu_out;

        // Soundboard PCM + two output streams (headphones + virtual mic)
        std::mutex g_sb_mtx;
        std::vector<int16_t> g_sb_pcm;
        std::string g_sb_cached_path;
        std::vector<int16_t> g_sb_cached_file_pcm;
        std::size_t g_sb_cursor_hp = 0;
        std::size_t g_sb_cursor_mic = 0;
        std::atomic<bool> g_sb_playing{ false };
        std::atomic<bool> g_sb_cmd_start{ false };
        std::atomic<bool> g_sb_cmd_stop{ false };
        wav_pcm_streamer g_sb_hp_out;
        wav_pcm_streamer g_sb_mic_out;

        std::int32_t g_off_has_active_in = -1;
        bool g_pushed_mic = false;
        bool g_prev_sb_key = false;

        int16_t clamp_s16( float v ) {
            if ( v > 1.0f ) v = 1.0f;
            if ( v < -1.0f ) v = -1.0f;
            return static_cast<int16_t>( v * 32767.0f );
        }

        void build_hitsound_pcm( int type, float volume, std::vector<int16_t>& out ) {
            const std::uint32_t n = k_sr / 6; // ~166 ms @ 48 kHz stereo
            out.resize( static_cast<std::size_t>( n ) * k_ch );
            const float vol = std::clamp( volume, 0.0f, 1.0f );
            for ( std::uint32_t i = 0; i < n; ++i ) {
                float t = static_cast<float>( i ) / static_cast<float>( k_sr );
                float env = std::expf( -t * 24.0f );
                float s = 0.0f;
                switch ( type ) {
                case 0:
                    s = 0.65f * std::sinf( 6.28318f * 1320.0f * t )
                      + 0.35f * std::sinf( 6.28318f * 2640.0f * t );
                    break;
                case 1:
                    s = 0.7f * std::sinf( 6.28318f * ( 1850.0f - 420.0f * t ) * t )
                      + 0.3f * std::sinf( 6.28318f * 3700.0f * t );
                    env = std::expf( -t * 32.0f );
                    break;
                case 2:
                    s = std::sinf( 6.28318f * ( 720.0f - 1800.0f * t ) * t );
                    if ( t > 0.055f ) s *= 0.25f;
                    env = std::expf( -t * 40.0f );
                    break;
                case 3:
                    s = ( i < 260 ) ? std::sinf( 6.28318f * 2400.0f * t ) : 0.0f;
                    env = std::expf( -t * 95.0f );
                    break;
                case 4:
                    s = std::sinf( 6.28318f * ( 175.0f - 520.0f * t ) * t );
                    env = std::expf( -t * 18.0f );
                    break;
                default:
                    s = std::sinf( 6.28318f * 1100.0f * t );
                    break;
                }
                const int16_t sample = clamp_s16( s * env * vol );
                out[ i * 2 + 0 ] = sample;
                out[ i * 2 + 1 ] = sample;
            }
        }

        void build_ambient_menu_loop( ) {
            const std::size_t frames = k_sr * 8;
            g_menu_pcm.resize( frames * k_ch );
            const float chords[ 4 ][ 4 ] = {
                { 185.00f, 220.00f, 277.18f, 329.63f },
                { 146.83f, 220.00f, 277.18f, 369.99f },
                { 220.00f, 277.18f, 329.63f, 440.00f },
                { 164.81f, 246.94f, 329.63f, 415.30f }
            };
            for ( std::size_t i = 0; i < frames; ++i ) {
                float t = static_cast<float>( i ) / k_sr;
                float bar = t * 0.5f;
                int ci = static_cast<int>( bar ) % 4;
                float frac = bar - static_cast<float>( static_cast<int>( bar ) );
                float env = std::sinf( frac * 3.14159265f );
                env = 0.25f + 0.75f * env;

                float l = 0.0f, r = 0.0f;
                for ( int k = 0; k < 4; ++k ) {
                    float f = chords[ ci ][ k ];
                    float p = 6.2831853f * f * t;
                    float w = std::sinf( p ) * 0.16f + std::sinf( p * 2.0f ) * 0.03f;
                    if ( k % 2 == 0 ) {
                        l += w * 0.85f;
                        r += w * 0.65f;
                    } else {
                        l += w * 0.65f;
                        r += w * 0.85f;
                    }
                }
                g_menu_pcm[ i * 2 + 0 ] = clamp_s16( l * env );
                g_menu_pcm[ i * 2 + 1 ] = clamp_s16( r * env );
            }
        }

        void build_builtin_track( int idx, std::vector<int16_t>& out ) {
            const float dur_s = ( idx == 0 ) ? 1.8f : ( idx == 1 ) ? 2.4f : 2.6f;
            const std::size_t frames = static_cast<std::size_t>( dur_s * k_sr );
            out.resize( frames * k_ch );
            for ( std::size_t i = 0; i < frames; ++i ) {
                float t = static_cast<float>( i ) / k_sr;
                float s = 0.0f;
                if ( idx == 0 ) {
                    bool burst = ( t < 0.22f ) || ( t >= 0.28f && t < 0.50f ) || ( t >= 0.56f && t < 1.55f );
                    if ( burst ) {
                        float f = 466.16f;
                        s = 0.35f * ( std::sinf( 6.28318f * f * t )
                                    + 0.7f * std::sinf( 6.28318f * f * 1.498f * t )
                                    + 0.5f * std::sinf( 6.28318f * f * 2.0f * t ) );
                        if ( t > 1.25f ) s *= std::max( 0.0f, 1.0f - ( t - 1.25f ) / 0.3f );
                    }
                } else if ( idx == 1 ) {
                    int step = static_cast<int>( t * 2.5f ) % 2;
                    float f = ( step == 0 ) ? 770.0f : 560.0f;
                    s = 0.55f * std::sinf( 6.28318f * f * t );
                } else if ( idx == 2 ) {
                    const float notes[ 4 ] = { 293.66f, 277.18f, 261.63f, 246.94f };
                    int ni = std::min( 3, static_cast<int>( t / 0.45f ) );
                    float f = notes[ ni ];
                    if ( ni == 3 ) f += std::sinf( 6.28318f * 6.5f * t ) * 9.0f;
                    s = 0.45f * ( std::sinf( 6.28318f * f * t ) + 0.4f * std::sinf( 6.28318f * f * 3.0f * t ) );
                    if ( t > 2.2f ) s *= std::max( 0.0f, 1.0f - ( t - 2.2f ) / 0.4f );
                } else {
                    float f = 60.0f + 780.0f * std::expf( -t * 1.6f );
                    s = 0.55f * std::sinf( 6.28318f * f * t );
                }
                int16_t v = clamp_s16( s );
                out[ i * 2 + 0 ] = v;
                out[ i * 2 + 1 ] = v;
            }
        }

        bool read_exact_h( HANDLE h, void* dst, std::size_t n ) {
            auto* p = static_cast< std::uint8_t* >( dst );
            std::size_t got = 0;
            while ( got < n ) {
                DWORD chunk = 0;
                const DWORD want = static_cast< DWORD >( ( std::min< std::size_t > )( n - got, 0x1000000ULL ) );
                if ( !ReadFile( h, p + got, want, &chunk, nullptr ) || chunk == 0 ) return false;
                got += chunk;
            }
            return true;
        }

        // Lightweight 16-bit PCM WAV parser (no LoadLibraryA("mfplat.dll" / "mfreadwrite.dll") or CoInitializeEx).
        bool decode_audio_file_wav( const std::string& path, std::vector<int16_t>& out ) {
            if ( path.empty( ) ) return false;
            HANDLE h = CreateFileA( path.c_str( ), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr );
            if ( h == INVALID_HANDLE_VALUE ) return false;

            char riff[ 12 ]{};
            if ( !read_exact_h( h, riff, 12 ) || std::memcmp( riff, "RIFF", 4 ) != 0 || std::memcmp( riff + 8, "WAVE", 4 ) != 0 ) {
                CloseHandle( h );
                return false;
            }

            std::uint16_t audio_fmt = 0, ch = 0, bps = 0;
            std::uint32_t sr = 0;
            std::vector<std::uint8_t> pcm_bytes;
            for ( ;; ) {
                char hdr[ 8 ]{};
                if ( !read_exact_h( h, hdr, 8 ) ) break;
                std::uint32_t csz = 0;
                std::memcpy( &csz, hdr + 4, 4 );
                if ( csz > 32U * 1024U * 1024U ) break;
                if ( std::memcmp( hdr, "fmt ", 4 ) == 0 && csz >= 16 ) {
                    std::vector<std::uint8_t> fb( csz );
                    if ( !read_exact_h( h, fb.data( ), csz ) ) break;
                    std::memcpy( &audio_fmt, fb.data( ) + 0, 2 );
                    std::memcpy( &ch, fb.data( ) + 2, 2 );
                    std::memcpy( &sr, fb.data( ) + 4, 4 );
                    std::memcpy( &bps, fb.data( ) + 14, 2 );
                } else if ( std::memcmp( hdr, "data", 4 ) == 0 ) {
                    pcm_bytes.resize( csz );
                    if ( !read_exact_h( h, pcm_bytes.data( ), csz ) ) pcm_bytes.clear( );
                    break;
                } else {
                    LARGE_INTEGER dist{};
                    dist.QuadPart = static_cast< LONGLONG >( csz + ( csz & 1U ) );
                    if ( !SetFilePointerEx( h, dist, nullptr, FILE_CURRENT ) ) break;
                }
            }
            CloseHandle( h );
            if ( audio_fmt != 1 || bps != 16 || ( ch != 1 && ch != 2 ) || sr < 8000 || sr > 192000 || pcm_bytes.size( ) < 4 )
                return false;

            const std::size_t in_frames = pcm_bytes.size( ) / ( ch * 2U );
            const std::size_t out_frames = static_cast<std::size_t>(
                ( static_cast<double>( in_frames ) * static_cast<double>( k_sr ) ) / static_cast<double>( sr ) );
            if ( out_frames == 0 || out_frames > k_sr * 120U ) return false;

            const auto* src = reinterpret_cast<const int16_t*>( pcm_bytes.data( ) );
            out.resize( out_frames * k_ch );
            for ( std::size_t i = 0; i < out_frames; ++i ) {
                const std::size_t si = ( i * sr ) / k_sr;
                const std::size_t clamped = ( si < in_frames ) ? si : ( in_frames - 1 );
                out[ i * 2 + 0 ] = src[ clamped * ch ];
                out[ i * 2 + 1 ] = ( ch == 2 ) ? src[ clamped * 2 + 1 ] : src[ clamped * ch ];
            }
            return true;
        }

        void push_game_mic_state( bool active ) {
            if ( !il2::safe_ptr( g_sdk.h.voice_chat_room ) ) return;
            if ( g_off_has_active_in < 0 ) {
                auto* vc_cls = il2::find_class( "Game.Global.VoiceChat", "VoiceChatRoomModel" );
                if ( vc_cls ) {
                    g_off_has_active_in = il2::get_field_offset( vc_cls, "<HasActiveInput>k__BackingField" );
                }
            }
            if ( g_off_has_active_in >= 0 ) {
                il2::write_field<std::uint8_t>( g_sdk.h.voice_chat_room, g_off_has_active_in, active ? 1 : 0 );
            }
        }

        void sb_stop_impl( ) {
            g_sb_playing.store( false );
            g_sb_hp_out.close( );
            g_sb_mic_out.close( );
            if ( g_pushed_mic ) {
                push_game_mic_state( false );
                g_pushed_mic = false;
            }
        }

        void sb_start_impl( ) {
            sb_stop_impl( );
            g_sb_pcm.clear( );
            if ( !g_cfg.soundboard_custom_path.empty( ) ) {
                if ( g_sb_cached_path == g_cfg.soundboard_custom_path && !g_sb_cached_file_pcm.empty( ) ) {
                    g_sb_pcm = g_sb_cached_file_pcm;
                } else if ( decode_audio_file_wav( g_cfg.soundboard_custom_path, g_sb_pcm ) ) {
                    g_sb_cached_path = g_cfg.soundboard_custom_path;
                    g_sb_cached_file_pcm = g_sb_pcm;
                } else {
                    build_builtin_track( g_cfg.soundboard_track, g_sb_pcm );
                }
            } else {
                build_builtin_track( g_cfg.soundboard_track, g_sb_pcm );
            }
            if ( g_sb_pcm.empty( ) ) return;

            g_sb_cursor_hp = 0;
            g_sb_cursor_mic = 0;
            g_sb_playing.store( true );
        }
    }

    void play_hitsound( int type, float volume ) {
        if ( volume <= 0.005f ) return;
        std::lock_guard<std::mutex> lk( g_hit_mtx );
        if ( g_hit_pcm.empty( ) || type != g_hit_cached_type || std::fabs( volume - g_hit_cached_vol ) > 0.005f ) {
            build_hitsound_pcm( type, volume, g_hit_pcm );
            g_hit_cached_type = type;
            g_hit_cached_vol = volume;
        }
        g_hit_cursor = 0;
        g_hit_playing = true;
    }

    void audio_sys_init( ) {
        g_devs.clear( );
        UINT count = waveOutGetNumDevs( );
        for ( UINT i = 0; i < count; ++i ) {
            WAVEOUTCAPSW caps{};
            if ( waveOutGetDevCapsW( i, &caps, sizeof( caps ) ) == MMSYSERR_NOERROR ) {
                int len = WideCharToMultiByte( CP_UTF8, 0, caps.szPname, -1, nullptr, 0, nullptr, nullptr );
                std::string nm( len > 0 ? static_cast<std::size_t>( len - 1 ) : 0, '\0' );
                if ( len > 1 ) WideCharToMultiByte( CP_UTF8, 0, caps.szPname, -1, nm.data( ), len, nullptr, nullptr );
                g_devs.push_back( { static_cast<int>( i ), nm } );
            }
        }
    }

    const std::vector<audio_out_dev>& get_wave_out_devices( ) {
        return g_devs;
    }

    const std::vector<std::string>& get_builtin_tracks( ) {
        return g_tracks;
    }

    void sb_start_track( ) {
        g_sb_cmd_stop.store( false );
        g_sb_cmd_start.store( true );
    }

    void sb_stop( ) {
        g_sb_cmd_start.store( false );
        g_sb_cmd_stop.store( true );
    }

    bool sb_is_playing( ) {
        return g_sb_playing.load( );
    }

    void audio_sys_tick( float ) {
        std::lock_guard<std::mutex> lk( g_sb_mtx );

        // 0. Pump hitsound PCM streamer if active
        {
            std::lock_guard<std::mutex> hlk( g_hit_mtx );
            if ( g_hit_playing && !g_hit_pcm.empty( ) ) {
                if ( g_hit_out.ensure_open( -1 ) ) {
                    const std::size_t total = g_hit_pcm.size( ) / k_ch;
                    g_hit_out.pump( [&]( int16_t* dst, int frames ) -> bool {
                        if ( g_hit_cursor >= total ) return false;
                        for ( int i = 0; i < frames; ++i ) {
                            if ( g_hit_cursor < total ) {
                                dst[ i * 2 + 0 ] = g_hit_pcm[ g_hit_cursor * 2 + 0 ];
                                dst[ i * 2 + 1 ] = g_hit_pcm[ g_hit_cursor * 2 + 1 ];
                                ++g_hit_cursor;
                            } else {
                                dst[ i * 2 + 0 ] = 0;
                                dst[ i * 2 + 1 ] = 0;
                            }
                        }
                        return true;
                    } );
                    if ( g_hit_cursor >= total && g_hit_out.all_done( ) )
                        g_hit_playing = false;
                } else {
                    g_hit_playing = false;
                }
            }
        }

        // 1. Hotkey toggle & queued UI commands
        if ( g_cfg.sb_trigger_key > 0 && g_cfg.sb_trigger_key < 256 ) {
            bool down = rr::is_vk_down( g_cfg.sb_trigger_key );
            if ( down && !g_prev_sb_key ) {
                if ( g_sb_playing.load( ) ) g_sb_cmd_stop.store( true );
                else g_sb_cmd_start.store( true );
            }
            g_prev_sb_key = down;
        }
        if ( g_sb_cmd_stop.exchange( false ) ) {
            sb_stop_impl( );
        }
        if ( g_sb_cmd_start.exchange( false ) ) {
            sb_start_impl( );
        }

        // 2. Menu Music loop (lazy-synthesized only when enabled)
        if ( g_cfg.menu_music && g_cfg.menu_music_vol > 0.005f ) {
            if ( g_menu_pcm.empty( ) ) build_ambient_menu_loop( );
            if ( !g_menu_pcm.empty( ) && g_menu_out.ensure_open( -1 ) ) {
                const float vol = std::clamp( g_cfg.menu_music_vol, 0.0f, 1.0f );
                g_menu_out.pump( [&]( int16_t* dst, int frames ) -> bool {
                    std::size_t total = g_menu_pcm.size( ) / k_ch;
                    for ( int i = 0; i < frames; ++i ) {
                        std::size_t idx = ( g_menu_cursor + i ) % total;
                        dst[ i * 2 + 0 ] = static_cast<int16_t>( g_menu_pcm[ idx * 2 + 0 ] * vol );
                        dst[ i * 2 + 1 ] = static_cast<int16_t>( g_menu_pcm[ idx * 2 + 1 ] * vol );
                    }
                    g_menu_cursor = ( g_menu_cursor + frames ) % total;
                    return true;
                } );
            }
        } else if ( g_menu_out.active ) {
            g_menu_out.close( );
        }

        // 3. Soundboard playback + auto-mic voice push
        if ( g_sb_playing.load( ) && !g_sb_pcm.empty( ) ) {
            const float vol = std::clamp( g_cfg.sb_volume, 0.0f, 1.5f );
            const std::size_t total_frames = g_sb_pcm.size( ) / k_ch;
            bool hp_done = !g_cfg.sb_play_headphones;
            bool mic_done = !( g_cfg.sb_send_voice && g_cfg.sb_virtual_mic_dev >= 0 );

            if ( hp_done && g_sb_hp_out.active ) g_sb_hp_out.close( );
            if ( mic_done && g_sb_mic_out.active ) g_sb_mic_out.close( );

            auto pump_stream = [&]( wav_pcm_streamer& st, int dev_id, std::size_t& cursor, bool& done_flag ) {
                if ( st.ensure_open( dev_id ) ) {
                    st.pump( [&]( int16_t* dst, int frames ) -> bool {
                        if ( cursor >= total_frames ) {
                            if ( g_cfg.sb_repeat ) cursor = 0;
                            else return false;
                        }
                        for ( int i = 0; i < frames; ++i ) {
                            if ( cursor >= total_frames ) {
                                if ( g_cfg.sb_repeat ) cursor = 0;
                                else {
                                    dst[ i * 2 + 0 ] = 0;
                                    dst[ i * 2 + 1 ] = 0;
                                    continue;
                                }
                            }
                            float l = g_sb_pcm[ cursor * 2 + 0 ] * vol;
                            float r = g_sb_pcm[ cursor * 2 + 1 ] * vol;
                            dst[ i * 2 + 0 ] = static_cast<int16_t>( std::clamp( l, -32767.0f, 32767.0f ) );
                            dst[ i * 2 + 1 ] = static_cast<int16_t>( std::clamp( r, -32767.0f, 32767.0f ) );
                            ++cursor;
                        }
                        return true;
                    } );
                    if ( !g_cfg.sb_repeat && cursor >= total_frames && st.all_done( ) )
                        done_flag = true;
                } else {
                    done_flag = true;
                }
            };

            if ( !hp_done ) pump_stream( g_sb_hp_out, -1, g_sb_cursor_hp, hp_done );
            if ( !mic_done ) pump_stream( g_sb_mic_out, g_cfg.sb_virtual_mic_dev, g_sb_cursor_mic, mic_done );

            const bool want_mic = g_cfg.sb_auto_mic && g_cfg.sb_send_voice;
            if ( want_mic != g_pushed_mic ) {
                push_game_mic_state( want_mic );
                g_pushed_mic = want_mic;
            }

            if ( hp_done && mic_done && !g_cfg.sb_repeat ) {
                sb_stop_impl( );
            }
        }
    }

    void audio_sys_restore_all( ) {
        {
            std::lock_guard<std::mutex> lk( g_hit_mtx );
            g_hit_playing = false;
            g_hit_out.close( );
        }
        std::lock_guard<std::mutex> lk( g_sb_mtx );
        g_menu_out.close( );
        sb_stop_impl( );
    }
}
