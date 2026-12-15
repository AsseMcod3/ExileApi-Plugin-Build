// robrun_internal/core/obf_str.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace rr::obf {
    template < typename CharT, std::size_t N, std::uint32_t Key >
    struct xstr_t {
        std::array< CharT, N > enc{};

        consteval xstr_t( const CharT( &lit )[ N ] ) {
            for ( std::size_t i = 0; i < N; ++i ) {
                const auto k = static_cast< CharT >( ( Key + i * 0x9Du + ( Key >> ( ( i & 3u ) * 8u ) ) ) & 0x7Fu );
                enc[ i ] = static_cast< CharT >( lit[ i ] ^ k );
            }
        }

        struct holder_t {
            CharT buf[ N ];
            __forceinline const CharT* c_str( ) const noexcept { return buf; }
            __forceinline operator const CharT*( ) const noexcept { return buf; }
        };

        __forceinline holder_t dec( ) const noexcept {
            holder_t out{};
            for ( std::size_t i = 0; i < N; ++i ) {
                const auto k = static_cast< CharT >( ( Key + i * 0x9Du + ( Key >> ( ( i & 3u ) * 8u ) ) ) & 0x7Fu );
                out.buf[ i ] = static_cast< CharT >( enc[ i ] ^ k );
            }
            return out;
        }
    };
}

#define RR_OBF_KEY( s ) ( static_cast< std::uint32_t >( __LINE__ * 0x45D9F3Bu ^ sizeof( s ) * 0x27D4EB2Du ) )
#define OBF_STR( s ) ( []() { \
    constexpr ::rr::obf::xstr_t< char, sizeof( s ), RR_OBF_KEY( s ) > x{ s }; \
    return x.dec( ); \
}() )
#define OBF_WSTR( s ) ( []() { \
    constexpr ::rr::obf::xstr_t< wchar_t, sizeof( s ) / sizeof( wchar_t ), RR_OBF_KEY( s ) > x{ s }; \
    return x.dec( ); \
}() )
