// robrun_internal/game/robrun_sdk.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

#include "../core/il2cpp.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace rr {
    enum class entity_category : std::uint8_t {
        local_player = 0,
        player       = 1,
        bandit       = 2, // Robber
        cop          = 3, // Cop
        civilian     = 4, // Settler / Citizen / Prisoner / Hubber
        npc          = 5  // VigilantNpc / Static NPC
    };

    // Canonical 17-bone indices for skeleton ESP + aim targeting
    enum bone_id : int {
        B_PELVIS    = 0,  // M_spine_1_jnt
        B_SPINE_MID = 1,  // M_spine_2_jnt
        B_CHEST     = 2,  // M_spine_3_jnt
        B_NECK      = 3,  // M_neck_jnt
        B_HEAD      = 4,  // M_head_1_jnt
        B_L_SHOULD  = 5,  // L_arm_0_jnt
        B_L_ELBOW   = 6,  // L_arm_1_jnt
        B_L_HAND    = 7,  // L_arm_2_jnt
        B_R_SHOULD  = 8,  // R_arm_0_jnt
        B_R_ELBOW   = 9,  // R_arm_1_jnt
        B_R_HAND    = 10, // R_arm_2_jnt
        B_L_HIP     = 11, // L_leg_1_jnt
        B_L_KNEE    = 12, // L_leg_2_jnt
        B_L_FOOT    = 13, // L_foot_1_jnt
        B_R_HIP     = 14, // R_leg_1_jnt
        B_R_KNEE    = 15, // R_leg_2_jnt
        B_R_FOOT    = 16, // R_foot_1_jnt
        B_COUNT     = 17
    };

    enum class world_kind : std::uint8_t {
        ground_loot = 0,
        cash,
        cargo,
        player_bag,
        vehicle_trunk,
        weapon_crate,
        safe_container,
        vehicle_car,
        vehicle_heli,
        door,
        trader,
        security_camera
    };

    enum class rarity_tier : std::uint8_t {
        none   = 0,
        white  = 1,
        green  = 2,
        purple = 3,
        gold   = 4,
        red    = 5
    };

    struct player_snap {
        void* model_ptr = nullptr;
        void* view_ptr = nullptr;
        void* anim_ptr = nullptr;
        void* customization_ptr = nullptr;
        std::uint64_t entity_id = 0;
        std::string public_id;
        std::string name;
        std::string weapon_name;
        entity_category category = entity_category::player;

        il2::vec3 pos{};
        il2::vec3 head_pos{};
        il2::vec3 vel{};
        std::array<il2::vec3, B_COUNT> bones{};
        bool bones_valid = false;
        std::vector<void*> renderers;

        float dist = 0.0f;
        float yaw = 0.0f;
        float health = 100.0f;
        float max_health = 100.0f;
        bool has_armor = false;
        bool is_dead = false;
        bool is_knocked = false;
        bool is_crouching = false;
        bool is_in_vehicle = false;
        bool is_friend = false;
        bool is_visible = true;
        bool is_local = false;
    };

    struct world_snap {
        void* obj_ptr = nullptr;
        std::uint64_t id = 0;
        world_kind kind = world_kind::ground_loot;
        rarity_tier rarity = rarity_tier::white;
        il2::vec3 pos{};
        float dist = 0.0f;
        int price = 0;
        bool locked = false;
        bool broken = false;
        bool empty = false;
        float unlock_remaining_s = 0.0f;
        int occupants = 0;
        std::string label;
    };

    struct camera_snap {
        bool valid = false;
        void* unity_cam = nullptr;
        il2::vec3 pos{};
        il2::vec3 fwd{};
        il2::vec3 right{};
        il2::vec3 up{};
        float fov = 60.0f;
        float aspect = 16.0f / 9.0f;
        float inv_tan_v = 1.7320508f;
        float inv_tan_h = 0.9742786f;
        il2::mat4x4 view_proj{};
        int screen_w = 1920;
        int screen_h = 1080;
    };

    struct sdk_handles {
        void* unity_entry = nullptr;
        void* game_model = nullptr;
        void* battle_model = nullptr;
        void* battle_entities_model = nullptr;
        void* world_entities_model = nullptr;
        void* battle_entities_updater = nullptr;
        void* location_screen_view = nullptr;
        void* sky_controller = nullptr;
        void* local_char_model = nullptr;
        void* local_char_view = nullptr;
        void* player_client_model = nullptr;
        void* battle_input_model = nullptr;
        void* player_rot_input = nullptr;
        void* recoil_model = nullptr;
        void* fake_spread_model = nullptr;
        void* hit_marker_model = nullptr;
        void* popup_damage_model = nullptr;
        void* skin_center_model = nullptr;
        void* party_model = nullptr;
        void* clan_battle_team_model = nullptr;
        float server_now = 0.0f;
        bool in_battle = false;
    };

    struct sdk_state {
        sdk_handles h;
        camera_snap cam;
        std::vector<player_snap> players;
        std::vector<world_snap> world;
        player_snap local;
        bool has_local = false;
    };

    inline sdk_state g_sdk{};

    // Runtime diagnostic snapshot — populated each tick for the first live non-local character.
    // Rendered in the menu to find why role/name reads fail without a fresh il2cpp dump.
    struct sdk_diag {
        bool cls_bcm = false;        // BattleCharacterModel class resolved
        bool cls_common = false;     // BattleCharacterCommonData class resolved
        bool cls_pub = false;        // BattleCharacterPublicData class resolved
        std::int32_t off_bcm_role = -2;
        std::int32_t off_bcm_data = -2;
        std::int32_t off_bcm_nick = -2;
        std::int32_t off_bcd_common = -2;
        std::int32_t off_common_role = -2;
        int raw_role_prop = -99;     // read_prop<int> via bcm_role Property<T>
        int raw_role_direct = -99;   // direct int at bcm_role offset
        int raw_role_common = -99;   // common->common_role
        int final_role = -99;
        bool data_m_ok = false;
        bool common_ok = false;
        bool nick_ok = false;
        int live_chars = 0;
        char prop_cls[96]{};       // class name of the role Property<T> object
        char prop_fields[384]{};   // "name@offset" list of that class's fields
        std::int32_t prop_val_off = -2; // offset read_prop resolved for the value

        // Anti-aim verification (degrees). server = local CommonData.LookDirection echoed by the server.
        float aa_cam_yaw = 0.0f;
        float aa_sent_yaw = 0.0f;
        float aa_bim_yaw = 0.0f;
        float aa_server_yaw = 0.0f;
        bool aa_bim_flag = false;
        bool aa_server_ok = false;

        // Shot timing diagnostics (ms, 0..49 for 50ms tick).
        bool shot_is_shot = false;
        int shot_game_player_off = 0;
        int shot_game_sim_off = 0;
        int shot_game_look_off = 0;
        int shot_written_off = 0;
        bool shot_wrote_last = false;
    };
    inline sdk_diag g_sdk_diag{};

    bool sdk_init( );
    void sdk_tick( int screen_w, int screen_h );
    void sdk_lock( );
    void sdk_unlock( );
    void sdk_read_lock( );
    void sdk_read_unlock( );

    bool world_to_screen( const il2::vec3& world, float& out_x, float& out_y );
    bool check_line_of_sight( const il2::vec3& from, const il2::vec3& to );
    bool is_friend_player( const std::string& public_id, const std::string& name );

    // Unity engine interop helpers shared across modules
    void* unity_get_main_camera( );
    void unity_find_objects_by_class( il2::Il2CppClass* klass, std::vector<void*>& out );
    bool unity_transform_get_pos( void* transform, il2::vec3& out );
    bool unity_transform_set_pos( void* transform, const il2::vec3& pos );
    bool unity_transform_get_rot( void* transform, il2::quat& out );
    bool unity_transform_set_rot( void* transform, const il2::quat& q );
    bool unity_transform_set_scale( void* transform, const il2::vec3& s );
    void* unity_component_get_transform( void* comp );
    void* unity_component_get_gameobject( void* comp );
    std::string unity_object_get_name( void* obj );
    float unity_get_time( );
    float unity_get_deltatime( );
}
