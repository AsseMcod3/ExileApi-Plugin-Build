// robrun_internal/core/localization.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

namespace rr {
    inline int g_lang = 1; // English only

    inline const char* tr( const char*, const char* en ) {
        return en;
    }
}
