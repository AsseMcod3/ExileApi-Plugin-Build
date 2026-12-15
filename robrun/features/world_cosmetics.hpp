// robrun_internal/features/world_cosmetics.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

#include <d3d11.h>
#include <cstdint>
#include <string>
#include <vector>

namespace rr {
    struct pak_model_entry {
        std::string filename;
        std::wstring full_path;
        ID3D11ShaderResourceView* icon_srv = nullptr;
        int icon_w = 0;
        int icon_h = 0;
        std::uint32_t vtx_count = 0;
        std::uint32_t idx_count = 0;
        std::uint32_t bone_count = 0;
        bool parsed_header = false;
    };

    // suit resolves to the female body list for female characters; suit_female is internal storage for that list.
    enum class cosmetic_slot { suit, mask, bag, weapon_skin, suit_female, car, count };

    struct cosmetic_item {
        std::string name;
        int index = -1; // the game's EnumItem index, which is what customization data stores
        ID3D11ShaderResourceView* icon = nullptr;
        float uv0[ 2 ]{ 0.0f, 0.0f };
        float uv1[ 2 ]{ 1.0f, 1.0f };
        float aspect = 1.0f;
    };

    const std::vector<pak_model_entry>& get_pak_models( );
    // Empty until the game's catalogs have been read on the main thread; never mutated afterwards.
    const std::vector<cosmetic_item>& get_cosmetics( cosmetic_slot slot );

    void world_cosmetics_init( ID3D11Device* device );
    void world_cosmetics_rescan_paks( );
    const char* get_pak_status_text( );
    void world_cosmetics_tick( float dt );
    void apply_cosmetics_now( );
    void world_cosmetics_restore_all( );
}
