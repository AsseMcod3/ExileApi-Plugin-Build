// robrun_internal/game/robrun_sdk.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "robrun_sdk.hpp"
#include "../core/config.hpp"
#include "../features/world_cosmetics.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>

namespace rr {
    namespace {
        struct sdk_cls {
            il2::Il2CppClass* unity_object = nullptr;
            il2::Il2CppClass* component = nullptr;
            il2::Il2CppClass* transform = nullptr;
            il2::Il2CppClass* camera = nullptr;
            il2::Il2CppClass* physics = nullptr;
            il2::Il2CppClass* time = nullptr;
            il2::Il2CppClass* unity_entry = nullptr;
            il2::Il2CppClass* sky_controller = nullptr;
            il2::Il2CppClass* location_screen_view = nullptr;
            il2::Il2CppClass* renderer = nullptr;
            il2::Il2CppClass* skinned_renderer = nullptr;
            il2::Il2CppClass* char_entity_view = nullptr;
            il2::Il2CppClass* health_model = nullptr;
            il2::Il2CppClass* game_object = nullptr;
            il2::Il2CppClass* animator = nullptr;
            il2::Il2CppClass* knockout_model = nullptr;
            il2::Il2CppClass* knockdown_model = nullptr;
            il2::Il2CppClass* time_model = nullptr;
            il2::Il2CppClass* delegate_cls = nullptr;
            il2::Il2CppClass* battle_entities_updater = nullptr;
        } s_cls;

        struct sdk_meth {
            const il2::MethodInfo* obj_find_all = nullptr;
            const il2::MethodInfo* obj_get_name = nullptr;
            const il2::MethodInfo* comp_get_transform = nullptr;
            const il2::MethodInfo* comp_get_gameobject = nullptr;
            const il2::MethodInfo* go_get_components_in_children = nullptr;
            const il2::MethodInfo* go_get_layer = nullptr;
            const il2::MethodInfo* anim_get_bone_xf = nullptr;
            const il2::MethodInfo* knockout_is_knocked = nullptr;
            const il2::MethodInfo* knockdown_is_active = nullptr;
            const il2::MethodInfo* time_get_server_now = nullptr;
            const il2::MethodInfo* health_get_amt = nullptr;
            const il2::MethodInfo* health_get_max = nullptr;
            const il2::MethodInfo* xf_get_pos = nullptr;
            const il2::MethodInfo* xf_set_pos = nullptr;
            const il2::MethodInfo* xf_get_rot = nullptr;
            const il2::MethodInfo* xf_set_rot = nullptr;
            const il2::MethodInfo* xf_set_scale = nullptr;
            const il2::MethodInfo* xf_get_child_cnt = nullptr;
            const il2::MethodInfo* xf_get_child = nullptr;
            const il2::MethodInfo* xf_get_fwd = nullptr;
            const il2::MethodInfo* xf_get_right = nullptr;
            const il2::MethodInfo* xf_get_up = nullptr;
            const il2::MethodInfo* cam_get_main = nullptr;
            const il2::MethodInfo* cam_get_fov = nullptr;
            const il2::MethodInfo* cam_set_fov = nullptr;
            const il2::MethodInfo* cam_get_aspect = nullptr;
            const il2::MethodInfo* cam_set_aspect = nullptr;
            const il2::MethodInfo* phys_raycast = nullptr;
            int phys_raycast_kind = 0;
            const il2::MethodInfo* time_get_time = nullptr;
            const il2::MethodInfo* time_get_dt = nullptr;
            bool inited = false;
        } s_m;

        // Bone names matched in one recursive Transform walk per character
        constexpr const char* k_bone_names[ B_COUNT ] = {
            "M_spine_1_jnt",  // B_PELVIS
            "M_spine_2_jnt",  // B_SPINE_MID
            "M_spine_3_jnt",  // B_CHEST
            "M_neck_jnt",     // B_NECK
            "M_head_1_jnt",   // B_HEAD
            "L_arm_0_jnt",    // B_L_SHOULD
            "L_arm_1_jnt",    // B_L_ELBOW
            "L_arm_2_jnt",    // B_L_HAND
            "R_arm_0_jnt",    // B_R_SHOULD
            "R_arm_1_jnt",    // B_R_ELBOW
            "R_arm_2_jnt",    // B_R_HAND
            "L_leg_1_jnt",    // B_L_HIP
            "L_leg_2_jnt",    // B_L_KNEE
            "L_foot_1_jnt",   // B_L_FOOT
            "R_leg_1_jnt",    // B_R_HIP
            "R_leg_2_jnt",    // B_R_KNEE
            "R_foot_1_jnt"    // B_R_FOOT
        };

        // UnityEngine.HumanBodyBones indices matching B_PELVIS..B_R_FOOT
        constexpr int k_human_bones[ B_COUNT ] = {
            0,  // B_PELVIS (Hips)
            7,  // B_SPINE_MID (Spine)
            8,  // B_CHEST (Chest)
            9,  // B_NECK (Neck)
            10, // B_HEAD (Head)
            13, // B_L_SHOULD (LeftUpperArm)
            15, // B_L_ELBOW (LeftLowerArm)
            17, // B_L_HAND (LeftHand)
            14, // B_R_SHOULD (RightUpperArm)
            16, // B_R_ELBOW (RightLowerArm)
            18, // B_R_HAND (RightHand)
            1,  // B_L_HIP (LeftUpperLeg)
            3,  // B_L_KNEE (LeftLowerLeg)
            5,  // B_L_FOOT (LeftFoot)
            2,  // B_R_HIP (RightUpperLeg)
            4,  // B_R_KNEE (RightLowerLeg)
            6   // B_R_FOOT (RightFoot)
        };

        struct bone_cache_entry {
            void* view_ptr = nullptr;
            void* anim_ptr = nullptr;
            std::array<void*, B_COUNT> xfs{};
            std::vector<void*> renderers;
            std::uint64_t last_retry_ms = 0;
            std::uint64_t last_seen_ms = 0;
            bool valid = false;
            bool rends_valid = false;
        };

        struct view_snap_entry {
            void* view_ptr = nullptr;
            void* xf = nullptr;
            il2::vec3 pos{};
        };

        struct vel_track {
            il2::vec3 last_pos{};
            il2::vec3 smooth_vel{};
            std::uint64_t last_ms = 0;
        };

        struct vis_track {
            bool visible = true;
            std::uint64_t last_ray_ms = 0;
            std::uint64_t last_seen_ms = 0;
        };

        SRWLOCK g_sdk_srw = SRWLOCK_INIT;
        std::unordered_map<std::uint64_t, bone_cache_entry> g_bone_cache;
        std::unordered_map<std::uint64_t, vel_track> g_vel_cache;
        std::unordered_map<std::uint64_t, vis_track> g_vis_cache;
        std::vector<view_snap_entry> g_cached_char_views;
        std::uint64_t g_last_static_scan_ms = 0;
        std::uint64_t g_last_beu_scan_ms = 0;
        std::uint64_t g_last_views_scan_ms = 0;
        std::uint64_t g_last_world_scan_ms = 0;
        std::uint64_t g_last_prune_ms = 0;
        std::vector<world_snap> g_cached_world;
        int g_local_player_layer = -1;

        // Cached dynamic field offsets resolved via il2cpp_field_get_offset (zero guesswork)
        struct dyn_offs {
            bool resolved = false;
            std::int32_t uobj_cached_ptr = -1;
            std::int32_t entry_game = -1;
            std::int32_t g_game_model = -1;
            std::int32_t g_updaters = -1;
            std::int32_t game_battle = -1;
            std::int32_t game_skin_center = -1;
            std::int32_t game_global = -1;
            std::int32_t global_party = -1;

            std::int32_t bm_entities = -1;
            std::int32_t bm_camera = -1;
            std::int32_t bm_rot_input = -1;
            std::int32_t bm_battle_input = -1;
            std::int32_t bm_time = -1;
            std::int32_t bm_clan_team = -1;
            std::int32_t role_same_team = -1;

            std::int32_t time_server_now = -1;

            std::int32_t be_world = -1;
            std::int32_t be_slots = -1;
            std::int32_t be_player_battle = -1;

            std::int32_t pb_client_model = -1;
            std::int32_t pcm_recoil = -1;
            std::int32_t pcm_spread = -1;
            std::int32_t pcm_hitmarker = -1;
            std::int32_t pcm_popup_dmg = -1;

            std::int32_t bcm_priv = -1;
            std::int32_t bcm_id = -1;
            std::int32_t bcm_data = -1;
            std::int32_t bcm_transform = -1;
            std::int32_t bcm_repl_transform = -1;
            std::int32_t bcm_is_dead = -1;
            std::int32_t bcm_weapon = -1;
            std::int32_t bcm_crouch = -1;
            std::int32_t bcm_inveh = -1;
            std::int32_t bcm_nickname = -1;
            std::int32_t bcm_role = -1;
            std::int32_t bcm_has_armor = -1;
            std::int32_t bcm_pbm = -1;
            std::int32_t bcm_custom = -1;
            std::int32_t bcm_threaten_ts = -1;
            std::int32_t bcm_knockout = -1;
            std::int32_t bcm_knockdown = -1;

            std::int32_t bcd_common = -1;
            std::int32_t bcd_priv = -1;
            std::int32_t bcd_pub = -1;
            std::int32_t common_role = -1;
            std::int32_t common_is_dead = -1;
            std::int32_t common_knock_end_ts = -1;
            std::int32_t common_knock_phase = -1;
            std::int32_t common_custom = -1;
            std::int32_t pub_nick = -1;
            std::int32_t pub_armor = -1;
            std::int32_t priv_health = -1;
            std::int32_t hm_val = -1;
            std::int32_t hm_dead = -1;
            std::int32_t hm_max = -1;
            std::int32_t weap_item = -1;
            std::int32_t inveh_id = -1;

            std::int32_t wem_chars = -1;
            std::int32_t wem_containers = -1;
            std::int32_t wem_loots = -1;
            std::int32_t wem_veh_loots = -1;
            std::int32_t wem_doors = -1;
            std::int32_t wem_cars = -1;
            std::int32_t wem_helis = -1;
            std::int32_t wem_static_loot = -1;
            std::int32_t wem_rand_loot = -1;
            std::int32_t wem_loot_nodes = -1;
            std::int32_t wem_trunks = -1;
            std::int32_t wem_cargos = -1;
            std::int32_t wem_safe_doors = -1;
            std::int32_t wem_npcs = -1;
            std::int32_t wem_bots = -1;
            std::int32_t wem_hide_objs = -1;
            std::int32_t wem_cash = -1;
            std::int32_t car_transform = -1;
            std::int32_t lsv_npcs = -1;

            std::int32_t upd_chars_views = -1;
            std::int32_t bcv_anim = -1;
            std::int32_t anim_view_animator = -1;
            std::int32_t bcv_renders = -1;
            std::int32_t rvv_renderers = -1;
            std::int32_t bcv_custom = -1;
            std::int32_t bcv_head_pos = -1;

            std::int32_t lsv_sky_ctrl = -1;
            std::int32_t lsv_cameras = -1;
            std::int32_t lsv_buyer = -1;
            std::int32_t lsv_barter_traders = -1;
            std::int32_t lsv_hub_traders = -1;
            std::int32_t lsv_cargo_sellers = -1;
        } s_off;

        void resolve_dynamic_offsets( ) {
            if ( s_off.resolved ) return;
            auto FO = []( const char* ns, const char* cls_name, const char* field ) -> std::int32_t {
                auto* k = il2::find_class( ns, cls_name );
                return k ? il2::get_field_offset( k, field ) : -1;
            };

            s_off.uobj_cached_ptr = FO( "UnityEngine", "Object", "m_CachedPtr" );
            s_off.entry_game = FO( "Start", "UnityEntry", "_game" );
            s_off.g_game_model = FO( "Game", "Game", "<GameModel>k__BackingField" );
            s_off.g_updaters = FO( "Game", "Game", "_updaters" );
            s_off.game_battle = FO( "Game", "GameModel", "_battleModel" );
            s_off.game_skin_center = FO( "Game", "GameModel", "<SkinCenterModel>k__BackingField" );
            if ( s_off.game_skin_center < 0 ) s_off.game_skin_center = FO( "Game", "GameModel", "_skinCenterModel" );
            s_off.game_global = FO( "Game", "GameModel", "<GlobalModel>k__BackingField" );

            s_off.bm_entities = FO( "Game.Battle", "BattleModel", "<BattleEntitiesModel>k__BackingField" );
            s_off.bm_camera = FO( "Game.Battle", "BattleModel", "<BattleCameraModel>k__BackingField" );
            s_off.bm_rot_input = FO( "Game.Battle", "BattleModel", "<PlayerRotationInput>k__BackingField" );
            s_off.bm_battle_input = FO( "Game.Battle", "BattleModel", "<BattleInputModel>k__BackingField" );
            s_off.bm_time = FO( "Game.Battle", "BattleModel", "<Time>k__BackingField" );
            s_off.bm_clan_team = FO( "Game.Battle", "BattleModel", "<ClanBattleCharacterTeamModel>k__BackingField" );
            s_off.role_same_team = FO( "Models.References.Battle", "PlayerRoleDescription", "<NicknameSameRoleVisibleThroughWall>k__BackingField" );
            if ( s_off.role_same_team < 0 ) s_off.role_same_team = 0x54;

            s_off.time_server_now = FO( "ClientCore.Time", "TimeModel", "<ServerNow>k__BackingField" );

            s_off.be_world = FO( "Game.Battle", "BattleEntitiesModel", "_worldEntitiesModel" );
            s_off.be_slots = FO( "Game.Battle", "BattleEntitiesModel", "_characterSlotModel" );
            s_off.be_player_battle = FO( "Game.Battle", "BattleEntitiesModel", "_playerBattleModel" );

            s_off.pb_client_model = FO( "Game.Battle.Entities.Player", "PlayerBattleModel", "<PlayerClientModel>k__BackingField" );
            if ( s_off.pb_client_model < 0 ) s_off.pb_client_model = FO( "Models.Models.PlayerBattleModel", "PlayerBattleModel", "<PlayerClientModel>k__BackingField" );
            s_off.pcm_recoil = FO( "Game.Battle", "PlayerClientModel", "<RecoilModel>k__BackingField" );
            s_off.pcm_spread = FO( "Game.Battle", "PlayerClientModel", "<FakeSpreadModel>k__BackingField" );
            s_off.pcm_hitmarker = FO( "Game.Battle", "PlayerClientModel", "<HitMarkerModel>k__BackingField" );
            s_off.pcm_popup_dmg = FO( "Game.Battle", "PlayerClientModel", "<PopupDamageModel>k__BackingField" );

            s_off.bcm_priv = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<PrivateModel>k__BackingField" );
            s_off.bcm_id = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Id>k__BackingField" );
            s_off.bcm_data = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Data>k__BackingField" );
            s_off.bcm_transform = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Transform>k__BackingField" );
            s_off.bcm_repl_transform = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<ReplicatedTransform>k__BackingField" );
            s_off.bcm_is_dead = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<IsDead>k__BackingField" );
            s_off.bcm_weapon = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Weapon>k__BackingField" );
            s_off.bcm_crouch = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<CrouchModel>k__BackingField" );
            s_off.bcm_inveh = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<InVehicleModel>k__BackingField" );
            s_off.bcm_nickname = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Nickname>k__BackingField" );
            s_off.bcm_role = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Role>k__BackingField" );
            s_off.bcm_has_armor = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<HasArmor>k__BackingField" );
            s_off.bcm_pbm = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<PlayerBattleModel>k__BackingField" );
            s_off.bcm_custom = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<CustomizationModel>k__BackingField" );
            s_off.bcm_threaten_ts = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<ThreatenTs>k__BackingField" );
            s_off.bcm_knockout = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<KnockoutModel>k__BackingField" );
            s_off.bcm_knockdown = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<KnockdownModel>k__BackingField" );

            s_off.bcd_common = FO( "Models.Data", "BattleCharacterData", "<CommonData>k__BackingField" );
            if ( s_off.bcd_common < 0 ) s_off.bcd_common = 0x20;
            s_off.bcd_priv = FO( "Models.Data", "BattleCharacterData", "<PrivateData>k__BackingField" );
            if ( s_off.bcd_priv < 0 ) s_off.bcd_priv = 0x28;
            s_off.bcd_pub = FO( "Models.Data", "BattleCharacterData", "<PublicData>k__BackingField" );
            if ( s_off.bcd_pub < 0 ) s_off.bcd_pub = 0x30;

            s_off.common_role = FO( "Models.Data", "BattleCharacterCommonData", "<Role>k__BackingField" );
            if ( s_off.common_role < 0 )
                s_off.common_role = FO( "Models.Data", "BattleCharacterCommonData", "_role" );
            s_off.common_is_dead = FO( "Models.Data", "BattleCharacterCommonData", "<IsDead>k__BackingField" );
            s_off.common_knock_end_ts = FO( "Models.Data", "BattleCharacterCommonData", "<KnockoutEndTs>k__BackingField" );
            s_off.common_knock_phase = FO( "Models.Data", "BattleCharacterCommonData", "<KnockoutPhase>k__BackingField" );
            s_off.common_custom = FO( "Models.Data", "BattleCharacterCommonData", "<Customization>k__BackingField" );
            s_off.pub_nick = FO( "Models.Data", "BattleCharacterPublicData", "<Nickname>k__BackingField" );
            s_off.pub_armor = FO( "Models.Data", "BattleCharacterPublicData", "<HasArmor>k__BackingField" );
            s_off.priv_health = FO( "Models.Data", "BattleCharacterPrivateData", "<Health>k__BackingField" );
            s_off.hm_val = FO( "Models.Models.Health", "HealthModel", "_health" );
            if ( s_off.hm_val < 0 ) s_off.hm_val = 0x10;
            s_off.hm_dead = FO( "Models.Models.Health", "HealthModel", "_isDead" );
            if ( s_off.hm_dead < 0 ) s_off.hm_dead = 0x18;
            s_off.hm_max = FO( "Models.Models.Health", "HealthModel", "_maxAmount" );
            if ( s_off.hm_max < 0 ) s_off.hm_max = 0x20;
            s_off.weap_item = FO( "Models.Models.WeaponModel", "WeaponModel", "_itemInHands" );
            if ( s_off.weap_item < 0 ) s_off.weap_item = 0x10;
            s_off.inveh_id = FO( "Models.Models.InVehicle", "InVehicleModel", "_entityId" );
            if ( s_off.inveh_id < 0 ) s_off.inveh_id = 0x10;

            s_off.wem_chars = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_battleCharacters" );
            if ( s_off.wem_chars < 0 ) s_off.wem_chars = 0x18;
            s_off.wem_containers = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_containers" );
            s_off.wem_loots = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_loots" );
            s_off.wem_veh_loots = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_vehicleLoots" );
            s_off.wem_doors = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_doors" );
            s_off.wem_cars = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_cars" );
            s_off.wem_helis = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_helicopters" );
            s_off.wem_static_loot = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_staticLootObjects" );
            s_off.wem_rand_loot = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_randomLootObjects" );
            s_off.wem_loot_nodes = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_lootNodes" );
            s_off.wem_trunks = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_vehicleTrunks" );
            s_off.wem_cargos = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_cargos" );
            s_off.wem_safe_doors = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_safeDoors" );
            s_off.wem_npcs = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_vigilantNpc" );
            s_off.wem_bots = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_bots" );
            s_off.wem_hide_objs = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_hideObjects" );
            s_off.wem_cash = FO( "Models.Models.WorldEntities", "WorldEntitiesModel", "_settlementCashModels" );
            s_off.car_transform = FO( "Models.Models.Car", "CarModel", "<Transform>k__BackingField" );
            if ( s_off.car_transform < 0 ) s_off.car_transform = 0xC0;

            s_off.upd_chars_views = FO( "Game.Battle", "BattleEntitiesUpdater", "_characterEntityViews" );
            s_off.bcv_anim = FO( "Game.Battle.EntityModel.BattleCharacter.Views", "BattleCharacterEntityView", "<AnimationView>k__BackingField" );
            s_off.anim_view_animator = FO( "Game.Battle.EntityModel.BattleCharacter", "CharacterAnimationView", "_animator" );
            s_off.bcv_renders = FO( "Game.Battle.EntityModel.BattleCharacter.Views", "BattleCharacterEntityView", "<RendersVisibleView>k__BackingField" );
            s_off.rvv_renderers = FO( "Game.Battle.EntityModel.BattleCharacter", "RendersVisibleView", "_renderers" );
            s_off.bcv_custom = FO( "Game.Battle.EntityModel.BattleCharacter.Views", "BattleCharacterEntityView", "<BattleCustomizationView>k__BackingField" );
            s_off.bcv_head_pos = FO( "Game.Battle.EntityModel.BattleCharacter.Views", "BattleCharacterEntityView", "<HeadPosition>k__BackingField" );

            s_off.lsv_sky_ctrl = FO( "Game.Locations", "LocationScreenView", "<SkyController>k__BackingField" );
            s_off.lsv_cameras = FO( "Game.Locations", "LocationScreenView", "<LocationCameraViews>k__BackingField" );
            s_off.lsv_buyer = FO( "Game.Locations", "LocationScreenView", "<LocationBuyer>k__BackingField" );
            s_off.lsv_barter_traders = FO( "Game.Locations", "LocationScreenView", "<LocationBarterTraderViews>k__BackingField" );
            s_off.lsv_hub_traders = FO( "Game.Locations", "LocationScreenView", "<LocationHubTraderViews>k__BackingField" );
            s_off.lsv_cargo_sellers = FO( "Game.Locations", "LocationScreenView", "<LocationCargoSellerViews>k__BackingField" );
            s_off.lsv_npcs = FO( "Game.Locations", "LocationScreenView", "<LocationNpcs>k__BackingField" );

            g_sdk_diag.cls_bcm = il2::find_class( "Models.Models.BattleCharacter", "BattleCharacterModel" ) != nullptr;
            g_sdk_diag.cls_common = il2::find_class( "Models.Data", "BattleCharacterCommonData" ) != nullptr;
            g_sdk_diag.cls_pub = il2::find_class( "Models.Data", "BattleCharacterPublicData" ) != nullptr;
            g_sdk_diag.off_bcm_role = s_off.bcm_role;
            g_sdk_diag.off_bcm_data = s_off.bcm_data;
            g_sdk_diag.off_bcm_nick = s_off.bcm_nickname;
            g_sdk_diag.off_bcd_common = s_off.bcd_common;
            g_sdk_diag.off_common_role = s_off.common_role;

            s_off.resolved = true;
        }

        // Fallback name resolver: tries both primary ns and generic class lookup via Position model fields
        bool read_pos_model( void* pos_model, il2::vec3& out ) {
            if ( !il2::safe_ptr( pos_model ) ) return false;
            // CharacterTransformModel / PositionModel / InteractPositionModel store floats X,Y,Z at +0x10..+0x18 (doubles on TransformModel)
            const float fx = il2::read_field<float>( pos_model, 0x10, 0.0f );
            const float fy = il2::read_field<float>( pos_model, 0x14, 0.0f );
            const float fz = il2::read_field<float>( pos_model, 0x18, 0.0f );
            if ( std::isfinite( fx ) && std::isfinite( fy ) && std::isfinite( fz ) &&
                 std::fabs( fx ) < 25000.0f && std::fabs( fy ) < 5000.0f && std::fabs( fz ) < 25000.0f &&
                 ( std::fabs( fx ) > 1e-4f || std::fabs( fy ) > 1e-4f || std::fabs( fz ) > 1e-4f ) ) {
                out = { fx, fy, fz };
                return true;
            }
            const double dx = il2::read_field<double>( pos_model, 0x10, 0.0 );
            const double dy = il2::read_field<double>( pos_model, 0x18, 0.0 );
            const double dz = il2::read_field<double>( pos_model, 0x20, 0.0 );
            if ( std::isfinite( dx ) && std::isfinite( dy ) && std::isfinite( dz ) &&
                 std::fabs( dx ) < 25000.0 && std::fabs( dy ) < 5000.0 && std::fabs( dz ) < 25000.0 &&
                 ( std::fabs( dx ) > 1e-4 || std::fabs( dy ) > 1e-4 || std::fabs( dz ) > 1e-4 ) ) {
                out = { static_cast< float >( dx ), static_cast< float >( dy ), static_cast< float >( dz ) };
                return true;
            }
            return false;
        }

        using fn_aot_u8 = std::uint8_t( *)( void*, const il2::MethodInfo* );

        bool is_subclass_of( il2::Il2CppClass* cls, il2::Il2CppClass* base ) {
            if ( !cls || !base || !il2::g_api.class_get_parent ) return false;
            for ( il2::Il2CppClass* cur = cls; cur; cur = il2::g_api.class_get_parent( cur ) ) {
                if ( cur == base ) return true;
            }
            return false;
        }

        const il2::MethodInfo* find_method_exact_params( il2::Il2CppClass* klass, const char* name,
                                                         int param_count, const char* const* expected_substrs ) {
            if ( !klass || !name || !expected_substrs || param_count <= 0 ) return nullptr;
            if ( !il2::g_api.class_get_methods || !il2::g_api.method_get_name ||
                 !il2::g_api.method_get_param_count || !il2::g_api.method_get_param || !il2::g_api.type_get_name ) {
                return nullptr;
            }
            for ( il2::Il2CppClass* cur = klass; cur; cur = il2::g_api.class_get_parent( cur ) ) {
                void* iter = nullptr;
                while ( const auto* m = il2::g_api.class_get_methods( cur, &iter ) ) {
                    const char* mn = il2::g_api.method_get_name( m );
                    if ( !mn || std::strcmp( mn, name ) != 0 ) continue;
                    if ( static_cast<int>( il2::g_api.method_get_param_count( m ) ) != param_count ) continue;
                    bool all_ok = true;
                    for ( int i = 0; i < param_count; ++i ) {
                        const il2::Il2CppType* pt = il2::g_api.method_get_param( m, static_cast<std::uint32_t>( i ) );
                        const char* tn = pt ? il2::g_api.type_get_name( pt ) : nullptr;
                        if ( !tn || std::strstr( tn, expected_substrs[ i ] ) == nullptr ) {
                            all_ok = false;
                            break;
                        }
                    }
                    if ( all_ok ) return m;
                }
            }
            return nullptr;
        }

        bool call_aot_bool( const il2::MethodInfo* m, void* obj, bool def = false ) {
            if ( !il2::safe_ptr( m ) || !il2::safe_ptr( obj ) || !il2::g_api.object_unbox ) return def;
            if ( auto* o = il2::invoke_safe( m, obj ) ) {
                if ( void* u = il2::g_api.object_unbox( o ); il2::safe_ptr( u ) )
                    return *reinterpret_cast<const std::uint8_t*>( u ) != 0;
            }
            return def;
        }

        std::unordered_map<void*, std::string> g_str_cache;
        std::unordered_map<void*, std::string> g_item_name_cache;
        void* g_cached_beu = nullptr;
        std::unordered_map<void*, std::int32_t> g_prop_val_off;
        std::unordered_map<void*, const il2::MethodInfo*> g_prop_getval;

        // Reads the value of a reactive Property<T> (cached per generic specialization class).
        // Calls the get_Value() getter first (authoritative regardless of field layout), then
        // falls back to reading the value field directly.
        template <typename T>
        T read_prop( void* prop_obj, T def ) {
            auto* cls = il2::safe_get_class( prop_obj );
            if ( !cls ) return def;

            // Method path: get_Value() / get_value()
            const il2::MethodInfo* gm = nullptr;
            if ( auto mit = g_prop_getval.find( cls ); mit != g_prop_getval.end( ) ) {
                gm = mit->second;
            } else {
                gm = il2::find_method( cls, "get_Value", 0 );
                if ( !gm ) gm = il2::find_method( cls, "get_value", 0 );
                if ( !gm ) gm = il2::find_method( cls, "GetValue", 0 );
                g_prop_getval[ cls ] = gm;
            }
            if ( gm ) {
                if ( auto* o = il2::invoke_safe( gm, prop_obj ) ) {
                    if constexpr ( std::is_pointer_v<T> ) {
                        return reinterpret_cast<T>( o );
                    } else if ( il2::g_api.object_unbox ) {
                        return *reinterpret_cast<const T*>( il2::g_api.object_unbox( o ) );
                    }
                }
            }

            auto it = g_prop_val_off.find( cls );
            std::int32_t off = -1;
            if ( it != g_prop_val_off.end( ) ) {
                off = it->second;
            } else {
                static constexpr const char* k_cand[] = {
                    "_value", "<Value>k__BackingField", "value", "_currentValue",
                    "_latestValue", "latestValue", "m_value", "_val", "_field", "_data"
                };
                for ( const char* c : k_cand ) {
                    off = il2::get_field_offset( cls, c );
                    if ( off >= 0 ) break;
                }
                // Last resort: enumerate instance fields and pick the one whose name looks like the stored value
                if ( off < 0 && il2::g_api.class_get_fields && il2::g_api.field_get_name && il2::g_api.field_get_offset ) {
                    void* iter = nullptr;
                    while ( auto* f = il2::g_api.class_get_fields( cls, &iter ) ) {
                        const char* fn = il2::g_api.field_get_name( f );
                        if ( !fn ) continue;
                        std::string ln = fn;
                        for ( char& ch : ln ) ch = static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) );
                        if ( ln.find( "value" ) == std::string::npos && ln.find( "val" ) == std::string::npos ) continue;
                        if ( ln.find( "has" ) != std::string::npos || ln.find( "version" ) != std::string::npos ||
                             ln.find( "observ" ) != std::string::npos || ln.find( "count" ) != std::string::npos ||
                             ln.find( "event" ) != std::string::npos || ln.find( "valid" ) != std::string::npos ) continue;
                        off = static_cast<std::int32_t>( il2::g_api.field_get_offset( f ) );
                        break;
                    }
                }
                g_prop_val_off[ cls ] = off;
            }
            return ( off >= 0 ) ? il2::read_field<T>( prop_obj, off, def ) : def;
        }

        // Diagnostic: capture the Property<T> class name + field layout so a wrong value field is visible
        void dump_prop_class( void* prop_obj ) {
            g_sdk_diag.prop_cls[ 0 ] = 0;
            g_sdk_diag.prop_fields[ 0 ] = 0;
            g_sdk_diag.prop_val_off = -2;
            auto* cls = il2::safe_get_class( prop_obj );
            if ( !cls ) return;
            if ( il2::g_api.class_get_name ) {
                if ( const char* cn = il2::g_api.class_get_name( cls ) )
                    std::snprintf( g_sdk_diag.prop_cls, sizeof( g_sdk_diag.prop_cls ), "%s", cn );
            }
            if ( auto itv = g_prop_val_off.find( cls ); itv != g_prop_val_off.end( ) )
                g_sdk_diag.prop_val_off = itv->second;
            if ( !il2::g_api.class_get_fields || !il2::g_api.field_get_name || !il2::g_api.field_get_offset ) return;
            void* iter = nullptr;
            std::size_t used = 0;
            while ( auto* f = il2::g_api.class_get_fields( cls, &iter ) ) {
                const char* fn = il2::g_api.field_get_name( f );
                if ( !fn ) continue;
                const int off = static_cast<int>( il2::g_api.field_get_offset( f ) );
                const int w = std::snprintf( g_sdk_diag.prop_fields + used, sizeof( g_sdk_diag.prop_fields ) - used, "%s@%d ", fn, off );
                if ( w <= 0 || static_cast<std::size_t>( w ) >= sizeof( g_sdk_diag.prop_fields ) - used ) break;
                used += static_cast<std::size_t>( w );
            }
        }

        // Verifies UnityEngine.Object has not been destroyed across scene loads (m_CachedPtr != null)
        bool unity_obj_alive( void* obj ) {
            if ( !il2::safe_ptr( obj ) ) return false;
            if ( s_off.uobj_cached_ptr < 0 ) return true;
            return il2::safe_ptr( il2::read_field<void*>( obj, s_off.uobj_cached_ptr, nullptr ) );
        }

        void collect_bones_recursive( void* xf, std::array<void*, B_COUNT>& out, int& found_count, int depth ) {
            if ( !il2::safe_ptr( xf ) || depth > 14 || found_count >= B_COUNT ) return;
            const std::string nm = unity_object_get_name( xf );
            if ( !nm.empty( ) ) {
                for ( int b = 0; b < B_COUNT; ++b ) {
                    if ( !out[ b ] && nm == k_bone_names[ b ] ) {
                        out[ b ] = xf;
                        ++found_count;
                        break;
                    }
                }
            }
            if ( found_count >= B_COUNT || !s_m.xf_get_child_cnt || !s_m.xf_get_child ) return;
            auto* cnt_obj = il2::invoke_safe( s_m.xf_get_child_cnt, xf );
            if ( !cnt_obj || !il2::g_api.object_unbox ) return;
            const int cnt = *reinterpret_cast< const int* >( il2::g_api.object_unbox( cnt_obj ) );
            for ( int i = 0; i < cnt && i < 64 && found_count < B_COUNT; ++i ) {
                void* args[ 1 ] = { &i };
                if ( auto* child = il2::invoke_safe( s_m.xf_get_child, xf, args ) ) {
                    collect_bones_recursive( child, out, found_count, depth + 1 );
                }
            }
        }

        void build_fallback_skeleton( const il2::vec3& feet, float yaw_deg, bool crouch, std::array<il2::vec3, B_COUNT>& out ) {
            const float h = crouch ? 1.25f : 1.78f;
            const float yr = yaw_deg * 0.0174532925f;
            const float rx = std::cos( yr );
            const float rz = -std::sin( yr );

            out[ B_PELVIS ]    = { feet.x, feet.y + h * 0.52f, feet.z };
            out[ B_SPINE_MID ] = { feet.x, feet.y + h * 0.64f, feet.z };
            out[ B_CHEST ]     = { feet.x, feet.y + h * 0.77f, feet.z };
            out[ B_NECK ]      = { feet.x, feet.y + h * 0.87f, feet.z };
            out[ B_HEAD ]      = { feet.x, feet.y + h * 0.96f, feet.z };

            const float sh = 0.21f;
            out[ B_L_SHOULD ]  = { feet.x - rx * sh, out[ B_CHEST ].y, feet.z - rz * sh };
            out[ B_L_ELBOW ]   = { feet.x - rx * 0.26f, out[ B_SPINE_MID ].y, feet.z - rz * 0.26f };
            out[ B_L_HAND ]    = { feet.x - rx * 0.24f, out[ B_PELVIS ].y, feet.z - rz * 0.24f };
            out[ B_R_SHOULD ]  = { feet.x + rx * sh, out[ B_CHEST ].y, feet.z + rz * sh };
            out[ B_R_ELBOW ]   = { feet.x + rx * 0.26f, out[ B_SPINE_MID ].y, feet.z + rz * 0.26f };
            out[ B_R_HAND ]    = { feet.x + rx * 0.24f, out[ B_PELVIS ].y, feet.z + rz * 0.24f };

            const float hip = 0.11f;
            out[ B_L_HIP ]     = { feet.x - rx * hip, out[ B_PELVIS ].y, feet.z - rz * hip };
            out[ B_L_KNEE ]    = { feet.x - rx * hip, feet.y + h * 0.26f, feet.z - rz * hip };
            out[ B_L_FOOT ]    = { feet.x - rx * hip, feet.y, feet.z - rz * hip };
            out[ B_R_HIP ]     = { feet.x + rx * hip, out[ B_PELVIS ].y, feet.z + rz * hip };
            out[ B_R_KNEE ]    = { feet.x + rx * hip, feet.y + h * 0.26f, feet.z + rz * hip };
            out[ B_R_FOOT ]    = { feet.x + rx * hip, feet.y, feet.z + rz * hip };
        }

        bool cls_named( void* obj, const char* name ) {
            auto* c = il2::safe_get_class( obj );
            const char* cn = ( c && il2::g_api.class_get_name ) ? il2::g_api.class_get_name( c ) : nullptr;
            return cn && std::strcmp( cn, name ) == 0;
        }

        // Role is PrimitiveModel<PlayerRoleDescription> -> (ReferenceData<..>) -> PlayerRoleDescription.
        // Unwrap via get_Value() until we reach the description object itself.
        void* unwrap_to( void* obj, const char* target_cls ) {
            for ( int i = 0; i < 3 && il2::safe_ptr( obj ); ++i ) {
                if ( cls_named( obj, target_cls ) ) return obj;
                obj = read_prop<void*>( obj, nullptr );
            }
            return cls_named( obj, target_cls ) ? obj : nullptr;
        }

        // PlayerRoleDescription : MyEnumItem : EnumItem(<Index>@0x18) : Identified(<Id> string @0x10)
        std::int32_t g_off_ident_id = -2;
        std::int32_t g_off_enum_index = -2;
        std::unordered_map<void*, std::string> g_role_id_cache;

        std::string role_desc_id( void* desc ) {
            if ( !il2::safe_ptr( desc ) ) return {};
            if ( auto it = g_role_id_cache.find( desc ); it != g_role_id_cache.end( ) ) return it->second;
            if ( g_off_ident_id == -2 ) {
                auto* ic = il2::find_class( "Framework.Core.Identified", "Identified" );
                g_off_ident_id = ic ? il2::get_field_offset( ic, "<Id>k__BackingField" ) : -1;
                if ( g_off_ident_id < 0 ) g_off_ident_id = 0x10;
            }
            std::string id = il2::read_cs_string( il2::read_field<void*>( desc, g_off_ident_id, nullptr ) );
            g_role_id_cache[ desc ] = id;
            return id;
        }

        int role_desc_index( void* desc ) {
            if ( !il2::safe_ptr( desc ) ) return -1;
            if ( g_off_enum_index == -2 ) {
                auto* ec = il2::find_class( "Framework.Replication.EnumItem", "EnumItem" );
                g_off_enum_index = ec ? il2::get_field_offset( ec, "<Index>k__BackingField" ) : -1;
                if ( g_off_enum_index < 0 ) g_off_enum_index = 0x18;
            }
            return il2::read_field<std::int32_t>( desc, g_off_enum_index, -1 );
        }

        // Unwraps PrimitiveModel/ReferenceData wrappers until reaching a *Description object (subclasses allowed)
        void* unwrap_to_description( void* obj ) {
            for ( int i = 0; i < 3 && il2::safe_ptr( obj ); ++i ) {
                auto* c = il2::safe_get_class( obj );
                const char* cn = ( c && il2::g_api.class_get_name ) ? il2::g_api.class_get_name( c ) : nullptr;
                if ( cn ) {
                    const std::size_t n = std::strlen( cn );
                    if ( n > 11 && std::strcmp( cn + n - 11, "Description" ) == 0 ) return obj;
                }
                obj = read_prop<void*>( obj, nullptr );
            }
            return nullptr;
        }

        // "weapon_ak_47" / "Weapon.Ak47" -> "AK 47"
        std::string pretty_item_id( std::string id ) {
            static constexpr const char* k_prefixes[] = { "weapon_", "weapon.", "weapons/", "item_", "item." };
            std::string low = id;
            for ( char& c : low ) c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
            for ( const char* pf : k_prefixes ) {
                const std::size_t n = std::strlen( pf );
                if ( low.rfind( pf, 0 ) == 0 ) { id = id.substr( n ); break; }
            }
            for ( char& c : id ) {
                if ( c == '_' || c == '.' || c == '/' ) c = ' ';
                else c = static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) );
            }
            return id;
        }

        entity_category map_role_id( const std::string& id_raw ) {
            if ( id_raw.empty( ) ) return entity_category::player;
            std::string id = id_raw;
            for ( char& c : id ) c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
            auto has = [&]( const char* s ) { return id.find( s ) != std::string::npos; };
            if ( has( "cop" ) || has( "police" ) || has( "sheriff" ) || has( "swat" ) || has( "officer" ) )
                return entity_category::cop;
            if ( has( "robber" ) || has( "criminal" ) || has( "bandit" ) || has( "thief" ) || has( "wanted" ) )
                return entity_category::bandit;
            return entity_category::civilian; // Citizen / Prisoner / Settler / Hubber / etc.
        }

        rarity_tier map_rarity( int r ) {
            // RarityItem: 0=NoRare, 1=Common(White), 2=Uncommon(Green), 3=Rare/Epic(Purple), 4=Legendary(Gold), 5/6=Exotic(Red)
            if ( r <= 1 ) return rarity_tier::white;
            if ( r == 2 ) return rarity_tier::green;
            if ( r == 3 ) return rarity_tier::purple;
            if ( r == 4 ) return rarity_tier::gold;
            return rarity_tier::red;
        }

        // Calls a System.Func<T> delegate with no arguments (method cached per delegate class)
        void* invoke_func0( void* fn ) {
            auto* k = il2::safe_get_class( fn );
            if ( !k ) return nullptr;
            if ( s_cls.delegate_cls && !is_subclass_of( k, s_cls.delegate_cls ) ) return nullptr;
            // System.Delegate.method_ptr @+0x10 must be valid before invoking Invoke()
            if ( !il2::safe_ptr( il2::read_field<void*>( fn, 0x10, nullptr ) ) ) return nullptr;
            static std::unordered_map<void*, const il2::MethodInfo*> s_invoke;
            const il2::MethodInfo* m = nullptr;
            if ( auto it = s_invoke.find( k ); it != s_invoke.end( ) ) m = it->second;
            else { m = il2::find_method( k, "Invoke", 0 ); s_invoke[ k ] = m; }
            return m ? il2::invoke_safe( m, fn ) : nullptr;
        }

        // LootObjectItemDescription.<ItemDescriptionFunc> -> InventoryItemDescription.<Rare|Rarity|RarityItem> (RarityItem enum)
        std::unordered_map<void*, rarity_tier> g_loot_rarity_cache;
        rarity_tier loot_item_rarity( void* loot_item_desc ) {
            if ( !il2::safe_ptr( loot_item_desc ) ) return rarity_tier::white;
            if ( auto it = g_loot_rarity_cache.find( loot_item_desc ); it != g_loot_rarity_cache.end( ) ) return it->second;
            rarity_tier r = rarity_tier::white;
            std::int32_t fo = il2::get_field_offset( il2::safe_get_class( loot_item_desc ), "<ItemDescriptionFunc>k__BackingField" );
            if ( fo < 0 ) fo = 0x20;
            void* inv = invoke_func0( il2::read_field<void*>( loot_item_desc, fo, nullptr ) );
            if ( auto* ic = il2::safe_get_class( inv ) ) {
                for ( const char* fname : { "<Rare>k__BackingField", "<Rarity>k__BackingField", "<RarityItem>k__BackingField" } ) {
                    const std::int32_t o = il2::get_field_offset( ic, fname );
                    if ( o < 0 ) continue;
                    // Enum stored inline, or (if it is a reference) an EnumItem whose <Index> is @0x18
                    const std::int32_t v = il2::read_field<std::int32_t>( inv, o, -1 );
                    if ( v >= 0 && v < 16 ) { r = map_rarity( v ); break; }
                    void* pv = il2::read_field<void*>( inv, o, nullptr );
                    if ( il2::safe_get_class( pv ) ) { r = map_rarity( il2::read_field<std::int32_t>( pv, 0x18, 0 ) ); break; }
                }
            }
            g_loot_rarity_cache[ loot_item_desc ] = r;
            return r;
        }
    }

    bool sdk_init( ) {
        if ( !il2::init( ) ) return false;

        s_cls.unity_object = il2::find_class( "UnityEngine", "Object" );
        s_cls.component = il2::find_class( "UnityEngine", "Component" );
        s_cls.transform = il2::find_class( "UnityEngine", "Transform" );
        s_cls.camera = il2::find_class( "UnityEngine", "Camera" );
        s_cls.physics = il2::find_class( "UnityEngine", "Physics" );
        s_cls.time = il2::find_class( "UnityEngine", "Time" );
        s_cls.unity_entry = il2::find_class( "Start", "UnityEntry" );
        s_cls.sky_controller = il2::find_class( "Utils.SkySystem", "SkyController" );
        s_cls.location_screen_view = il2::find_class( "Game.Locations", "LocationScreenView" );
        s_cls.renderer = il2::find_class( "UnityEngine", "Renderer" );
        s_cls.skinned_renderer = il2::find_class( "UnityEngine", "SkinnedMeshRenderer" );
        s_cls.char_entity_view = il2::find_class( "Game.Battle.EntityModel.BattleCharacter.Views", "BattleCharacterEntityView" );
        s_cls.health_model = il2::find_class( "Models.Models.Health", "HealthModel" );
        s_cls.game_object = il2::find_class( "UnityEngine", "GameObject" );
        s_cls.animator = il2::find_class( "UnityEngine", "Animator" );
        s_cls.knockout_model = il2::find_class( "Models.Models.Knockout", "KnockoutModel" );
        s_cls.knockdown_model = il2::find_class( "Models.Models.Knockdown", "KnockdownModel" );
        s_cls.time_model = il2::find_class( "ClientCore.Time", "TimeModel" );
        s_cls.delegate_cls = il2::find_class( "System", "Delegate" );
        s_cls.battle_entities_updater = il2::find_class( "Game.Battle", "BattleEntitiesUpdater" );

        if ( s_cls.unity_object ) {
            s_m.obj_find_all = il2::find_method( s_cls.unity_object, "FindObjectsOfType", 1 );
            s_m.obj_get_name = il2::find_method( s_cls.unity_object, "get_name", 0 );
        }
        if ( s_cls.component ) {
            s_m.comp_get_transform = il2::find_method( s_cls.component, "get_transform", 0 );
            s_m.comp_get_gameobject = il2::find_method( s_cls.component, "get_gameObject", 0 );
        }
        if ( s_cls.game_object ) {
            s_m.go_get_components_in_children = il2::find_method( s_cls.game_object, "GetComponentsInChildren", 2 );
            s_m.go_get_layer = il2::find_method( s_cls.game_object, "get_layer", 0 );
        }
        if ( s_cls.animator ) {
            s_m.anim_get_bone_xf = il2::find_method( s_cls.animator, "GetBoneTransform", 1 );
        }
        if ( s_cls.knockout_model ) {
            s_m.knockout_is_knocked = il2::find_method( s_cls.knockout_model, "get_IsKnockedOut", 0 );
        }
        if ( s_cls.knockdown_model ) {
            s_m.knockdown_is_active = il2::find_method( s_cls.knockdown_model, "get_IsActive", 0 );
        }
        if ( s_cls.time_model ) {
            s_m.time_get_server_now = il2::find_method( s_cls.time_model, "get_ServerNow", 0 );
        }
        if ( s_cls.health_model ) {
            s_m.health_get_amt = il2::find_method( s_cls.health_model, "get_Amount", 0 );
            s_m.health_get_max = il2::find_method( s_cls.health_model, "get_MaxAmount", 0 );
        }
        if ( s_cls.transform ) {
            s_m.xf_get_pos = il2::find_method( s_cls.transform, "get_position", 0 );
            s_m.xf_set_pos = il2::find_method( s_cls.transform, "set_position", 1 );
            s_m.xf_get_rot = il2::find_method( s_cls.transform, "get_rotation", 0 );
            s_m.xf_set_rot = il2::find_method( s_cls.transform, "set_rotation", 1 );
            s_m.xf_set_scale = il2::find_method( s_cls.transform, "set_localScale", 1 );
            s_m.xf_get_child_cnt = il2::find_method( s_cls.transform, "get_childCount", 0 );
            s_m.xf_get_child = il2::find_method( s_cls.transform, "GetChild", 1 );
            s_m.xf_get_fwd = il2::find_method( s_cls.transform, "get_forward", 0 );
            s_m.xf_get_right = il2::find_method( s_cls.transform, "get_right", 0 );
            s_m.xf_get_up = il2::find_method( s_cls.transform, "get_up", 0 );
        }
        if ( s_cls.camera ) {
            s_m.cam_get_main = il2::find_method( s_cls.camera, "get_main", 0 );
            s_m.cam_get_fov = il2::find_method( s_cls.camera, "get_fieldOfView", 0 );
            s_m.cam_set_fov = il2::find_method( s_cls.camera, "set_fieldOfView", 1 );
            s_m.cam_get_aspect = il2::find_method( s_cls.camera, "get_aspect", 0 );
            s_m.cam_set_aspect = il2::find_method( s_cls.camera, "set_aspect", 1 );
        }
        if ( s_cls.physics ) {
            // Strictly match all parameter types so we never pick Ray/out RaycastHit overloads (which corrupt the stack).
            static constexpr const char* k_ray5[] = { "Vector3", "Vector3", "Single", "Int32", "QueryTriggerInteraction" };
            static constexpr const char* k_line4[] = { "Vector3", "Vector3", "Int32", "QueryTriggerInteraction" };
            static constexpr const char* k_ray4[] = { "Vector3", "Vector3", "Single", "Int32" };
            static constexpr const char* k_line3[] = { "Vector3", "Vector3", "Int32" };
            if ( ( s_m.phys_raycast = find_method_exact_params( s_cls.physics, "Raycast", 5, k_ray5 ) ) ) {
                s_m.phys_raycast_kind = 1;
            } else if ( ( s_m.phys_raycast = find_method_exact_params( s_cls.physics, "Linecast", 4, k_line4 ) ) ) {
                s_m.phys_raycast_kind = 2;
            } else if ( ( s_m.phys_raycast = find_method_exact_params( s_cls.physics, "Raycast", 4, k_ray4 ) ) ) {
                s_m.phys_raycast_kind = 3;
            } else if ( ( s_m.phys_raycast = find_method_exact_params( s_cls.physics, "Linecast", 3, k_line3 ) ) ) {
                s_m.phys_raycast_kind = 4;
            }
        }
        if ( s_cls.time ) {
            s_m.time_get_time = il2::find_method( s_cls.time, "get_time", 0 );
            s_m.time_get_dt = il2::find_method( s_cls.time, "get_deltaTime", 0 );
        }

        resolve_dynamic_offsets( );
        s_m.inited = ( s_cls.camera && s_m.cam_get_main && s_m.xf_get_pos );
        return s_m.inited;
    }

    void unity_find_objects_by_class( il2::Il2CppClass* klass, std::vector<void*>& out ) {
        out.clear( );
        if ( !klass || !s_m.obj_find_all || !s_cls.unity_object ) return;
        bool is_uobj = false;
        for ( auto* c = klass; c; c = il2::g_api.class_get_parent( c ) ) {
            if ( c == s_cls.unity_object ) {
                is_uobj = true;
                break;
            }
        }
        if ( !is_uobj ) return;
        auto* sys_type = il2::get_system_type( klass );
        if ( !sys_type ) return;
        void* params[ 1 ] = { sys_type };
        auto* arr = reinterpret_cast< il2::Il2CppArray* >( il2::invoke_safe( s_m.obj_find_all, nullptr, params ) );
        if ( arr )
            il2::read_cs_array_ptrs( arr, out );
    }

    void* unity_get_main_camera( ) {
        return s_m.cam_get_main ? il2::invoke_safe( s_m.cam_get_main, nullptr ) : nullptr;
    }

    std::string unity_object_get_name( void* obj ) {
        if ( !unity_obj_alive( obj ) || !s_m.obj_get_name || !s_cls.unity_object ) return {};
        if ( !is_subclass_of( il2::safe_get_class( obj ), s_cls.unity_object ) ) return {};
        return il2::read_cs_string( il2::invoke_safe( s_m.obj_get_name, obj ) );
    }

    void* unity_component_get_transform( void* comp ) {
        if ( !unity_obj_alive( comp ) || !s_m.comp_get_transform ) return nullptr;
        return il2::invoke_safe( s_m.comp_get_transform, comp );
    }

    void* unity_component_get_gameobject( void* comp ) {
        if ( !unity_obj_alive( comp ) || !s_m.comp_get_gameobject ) return nullptr;
        return il2::invoke_safe( s_m.comp_get_gameobject, comp );
    }

    bool unity_transform_get_pos( void* transform, il2::vec3& out ) {
        if ( !unity_obj_alive( transform ) || !s_m.xf_get_pos || !il2::g_api.object_unbox ) return false;
        auto* obj = il2::invoke_safe( s_m.xf_get_pos, transform );
        if ( !obj ) return false;
        const void* u = il2::g_api.object_unbox( obj );
        if ( !il2::safe_ptr( u ) ) return false;
        out = *reinterpret_cast< const il2::vec3* >( u );
        return std::isfinite( out.x ) && std::isfinite( out.y ) && std::isfinite( out.z );
    }

    bool unity_transform_set_pos( void* transform, const il2::vec3& pos ) {
        if ( !unity_obj_alive( transform ) || !s_m.xf_set_pos ) return false;
        il2::vec3 p = pos;
        void* params[ 1 ] = { &p };
        il2::invoke_safe( s_m.xf_set_pos, transform, params );
        return true;
    }

    bool unity_transform_get_rot( void* transform, il2::quat& out ) {
        if ( !unity_obj_alive( transform ) || !s_m.xf_get_rot || !il2::g_api.object_unbox ) return false;
        auto* obj = il2::invoke_safe( s_m.xf_get_rot, transform );
        if ( !obj ) return false;
        const void* u = il2::g_api.object_unbox( obj );
        if ( !il2::safe_ptr( u ) ) return false;
        out = *reinterpret_cast< const il2::quat* >( u );
        return std::isfinite( out.x ) && std::isfinite( out.y ) && std::isfinite( out.z ) && std::isfinite( out.w );
    }

    bool unity_transform_set_rot( void* transform, const il2::quat& q ) {
        if ( !il2::safe_ptr( transform ) || !s_m.xf_set_rot ) return false;
        il2::quat qc = q;
        void* params[ 1 ] = { &qc };
        il2::invoke_safe( s_m.xf_set_rot, transform, params );
        return true;
    }

    bool unity_transform_set_scale( void* transform, const il2::vec3& s ) {
        if ( !il2::safe_ptr( transform ) || !s_m.xf_set_scale ) return false;
        il2::vec3 sc = s;
        void* params[ 1 ] = { &sc };
        il2::invoke_safe( s_m.xf_set_scale, transform, params );
        return true;
    }

    float unity_get_time( ) {
        if ( !s_m.time_get_time || !il2::g_api.object_unbox ) return 0.0f;
        auto* o = il2::invoke_safe( s_m.time_get_time, nullptr );
        return o ? *reinterpret_cast< const float* >( il2::g_api.object_unbox( o ) ) : 0.0f;
    }

    float unity_get_deltatime( ) {
        if ( !s_m.time_get_dt || !il2::g_api.object_unbox ) return 0.016f;
        auto* o = il2::invoke_safe( s_m.time_get_dt, nullptr );
        float dt = o ? *reinterpret_cast< const float* >( il2::g_api.object_unbox( o ) ) : 0.016f;
        return ( dt > 0.0001f && dt < 0.25f ) ? dt : 0.016f;
    }

    bool is_friend_player( const std::string& public_id, const std::string& name ) {
        for ( const auto& f : g_cfg.friends ) {
            if ( !public_id.empty( ) && f.id == public_id ) return true;
            if ( !name.empty( ) && _stricmp( f.name.c_str( ), name.c_str( ) ) == 0 ) return true;
        }
        return false;
    }

    namespace {
        bool check_model_ally( void* model, const char* primary_name, const char* alt_name,
                               std::uint64_t entity_id, void* char_model ) {
            auto* cls = il2::safe_get_class( model );
            if ( !cls || !il2::g_api.object_unbox ) return false;

            struct cached_entry {
                const il2::MethodInfo* m = nullptr;
                bool takes_int = false;
            };
            struct cache_key {
                il2::Il2CppClass* cls = nullptr;
                const char* primary = nullptr;
                const char* alt = nullptr;
                cached_entry val{};
            };
            static std::vector<cache_key> s_cache;

            cached_entry entry{};
            bool found = false;
            for ( const auto& ck : s_cache ) {
                if ( ck.cls == cls && ck.primary == primary_name && ck.alt == alt_name ) {
                    entry = ck.val;
                    found = true;
                    break;
                }
            }
            if ( !found ) {
                auto try_name = [&]( const char* nm ) {
                    if ( !nm ) return;
                    if ( auto* mi = il2::find_method_with_param_type( cls, nm, 1, 0, "Int32" ) ) {
                        entry.m = mi;
                        entry.takes_int = true;
                        return;
                    }
                    if ( auto* mc = il2::find_method_with_param_type( cls, nm, 1, 0, "BattleCharacter" ) ) {
                        entry.m = mc;
                        entry.takes_int = false;
                    }
                };
                try_name( primary_name );
                if ( !entry.m ) try_name( alt_name );
                if ( s_cache.size( ) < 16 ) s_cache.push_back( { cls, primary_name, alt_name, entry } );
            }
            if ( !entry.m ) return false;

            std::int32_t eid = static_cast< std::int32_t >( entity_id );
            void* arg = entry.takes_int ? static_cast< void* >( &eid ) : char_model;
            if ( !entry.takes_int && !il2::safe_ptr( arg ) ) return false;
            void* a[ 1 ] = { arg };
            if ( auto* o = il2::invoke_safe( entry.m, model, a ) ) {
                return *reinterpret_cast< const std::uint8_t* >( il2::g_api.object_unbox( o ) ) != 0;
            }
            return false;
        }
    }

    bool check_line_of_sight( const il2::vec3& from, const il2::vec3& to ) {
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float dz = to.z - from.z;
        const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
        if ( dist < 0.65f ) return true;

        if ( !s_m.phys_raycast || s_m.phys_raycast_kind == 0 || !il2::g_api.object_unbox ) return true;
        int mask = ~( 1 << 2 ); // IgnoreRaycast (layer 2)
        if ( g_local_player_layer > 0 && g_local_player_layer < 32 )
            mask &= ~( 1 << g_local_player_layer );

        il2::vec3 dir = { dx / dist, dy / dist, dz / dist };
        il2::vec3 orig = from;
        float rem_dist = dist;

        // Skip past local player collider in 3rd person if camera ray passes through our own body
        if ( g_sdk.has_local ) {
            const il2::vec3 lc{ g_sdk.local.pos.x, g_sdk.local.pos.y + 1.15f, g_sdk.local.pos.z };
            const float lx = lc.x - from.x;
            const float ly = lc.y - from.y;
            const float lz = lc.z - from.z;
            const float t = lx * dir.x + ly * dir.y + lz * dir.z;
            if ( t > 0.0f && t < dist - 0.8f ) {
                const float px = lx - dir.x * t;
                const float py = ly - dir.y * t;
                const float pz = lz - dir.z * t;
                if ( ( px * px + py * py + pz * pz ) < ( 0.75f * 0.75f ) ) {
                    const float adv = t + 0.55f;
                    orig = { from.x + dir.x * adv, from.y + dir.y * adv, from.z + dir.z * adv };
                    rem_dist = dist - adv;
                }
            }
        }

        float max_d = rem_dist - 0.60f;
        if ( max_d <= 0.1f ) return true;

        il2::Il2CppObject* hit_obj = nullptr;
        int qti = 1; // QueryTriggerInteraction.Ignore
        switch ( s_m.phys_raycast_kind ) {
        case 1: {
            void* args5[ 5 ] = { &orig, &dir, &max_d, &mask, &qti };
            hit_obj = il2::invoke_safe( s_m.phys_raycast, nullptr, args5 );
            break;
        }
        case 2: {
            il2::vec3 end = { orig.x + dir.x * max_d, orig.y + dir.y * max_d, orig.z + dir.z * max_d };
            void* args4[ 4 ] = { &orig, &end, &mask, &qti };
            hit_obj = il2::invoke_safe( s_m.phys_raycast, nullptr, args4 );
            break;
        }
        case 3: {
            void* args4[ 4 ] = { &orig, &dir, &max_d, &mask };
            hit_obj = il2::invoke_safe( s_m.phys_raycast, nullptr, args4 );
            break;
        }
        case 4: {
            il2::vec3 end = { orig.x + dir.x * max_d, orig.y + dir.y * max_d, orig.z + dir.z * max_d };
            void* args3[ 3 ] = { &orig, &end, &mask };
            hit_obj = il2::invoke_safe( s_m.phys_raycast, nullptr, args3 );
            break;
        }
        default:
            return true;
        }
        if ( !hit_obj ) return true;
        const bool blocked = *reinterpret_cast< const std::uint8_t* >( il2::g_api.object_unbox( hit_obj ) ) != 0;
        return !blocked;
    }

    bool world_to_screen( const il2::vec3& world, float& out_x, float& out_y ) {
        const auto& c = g_sdk.cam;
        if ( !c.valid ) return false;

        const float dx = world.x - c.pos.x;
        const float dy = world.y - c.pos.y;
        const float dz = world.z - c.pos.z;

        const float z = dx * c.fwd.x + dy * c.fwd.y + dz * c.fwd.z;
        if ( z < 0.08f ) return false;

        const float x = dx * c.right.x + dy * c.right.y + dz * c.right.z;
        const float y = dx * c.up.x + dy * c.up.y + dz * c.up.z;

        const float inv_z = 1.0f / z;
        const float ndc_x = x * inv_z * c.inv_tan_h;
        const float ndc_y = y * inv_z * c.inv_tan_v;

        out_x = ( 0.5f + 0.5f * ndc_x ) * static_cast< float >( c.screen_w );
        out_y = ( 0.5f - 0.5f * ndc_y ) * static_cast< float >( c.screen_h );
        return std::isfinite( out_x ) && std::isfinite( out_y );
    }

    void sdk_lock( ) { AcquireSRWLockExclusive( &g_sdk_srw ); }
    void sdk_unlock( ) { ReleaseSRWLockExclusive( &g_sdk_srw ); }
    void sdk_read_lock( ) { AcquireSRWLockShared( &g_sdk_srw ); }
    void sdk_read_unlock( ) { ReleaseSRWLockShared( &g_sdk_srw ); }

    void sdk_tick( int screen_w, int screen_h ) {
        if ( !s_m.inited && !sdk_init( ) ) return;
        il2::ensure_thread_attached( );

        const std::uint64_t now_ms = GetTickCount64( );
        sdk_handles next_h = g_sdk.h;
        camera_snap next_cam{};
        next_cam.screen_w = ( screen_w > 0 ) ? screen_w : 1920;
        next_cam.screen_h = ( screen_h > 0 ) ? screen_h : 1080;

        // 1. Refresh root MonoBehaviour singletons only when null OR destroyed across scene change
        if ( !unity_obj_alive( next_h.unity_entry ) ) next_h.unity_entry = nullptr;
        if ( !unity_obj_alive( next_h.location_screen_view ) ) next_h.location_screen_view = nullptr;
        if ( !unity_obj_alive( next_h.sky_controller ) ) next_h.sky_controller = nullptr;

        if ( !next_h.sky_controller && next_h.location_screen_view && s_off.lsv_sky_ctrl >= 0 ) {
            void* sc_from_lsv = il2::read_field<void*>( next_h.location_screen_view, s_off.lsv_sky_ctrl, nullptr );
            if ( unity_obj_alive( sc_from_lsv ) )
                next_h.sky_controller = sc_from_lsv;
        }

        // 2. Follow UnityEntry._game (Game.Game) -> <GameModel>k__BackingField -> _battleModel
        void* game_inst = ( s_off.entry_game >= 0 && il2::safe_get_class( next_h.unity_entry ) )
            ? il2::read_field<void*>( next_h.unity_entry, s_off.entry_game, nullptr )
            : nullptr;
        next_h.game_model = ( s_off.g_game_model >= 0 && il2::safe_get_class( game_inst ) )
            ? il2::read_field<void*>( game_inst, s_off.g_game_model, nullptr )
            : nullptr;
        next_h.skin_center_model = ( s_off.game_skin_center >= 0 && il2::safe_get_class( next_h.game_model ) )
            ? il2::read_field<void*>( next_h.game_model, s_off.game_skin_center, nullptr )
            : nullptr;
        next_h.party_model = nullptr;
        if ( il2::safe_get_class( next_h.game_model ) && s_off.game_global >= 0 ) {
            if ( void* gm = il2::read_field<void*>( next_h.game_model, s_off.game_global, nullptr ); il2::safe_get_class( gm ) ) {
                if ( s_off.global_party < 0 ) {
                    if ( auto* gc = il2::safe_get_class( gm ) ) {
                        s_off.global_party = il2::get_field_offset( gc, "<PartyModel>k__BackingField" );
                        if ( s_off.global_party < 0 ) s_off.global_party = il2::get_field_offset( gc, "_partyModel" );
                    }
                }
                if ( s_off.global_party >= 0 )
                    next_h.party_model = il2::read_field<void*>( gm, s_off.global_party, nullptr );
            }
        }
        next_h.battle_model = ( s_off.game_battle >= 0 && il2::safe_get_class( next_h.game_model ) )
            ? il2::read_field<void*>( next_h.game_model, s_off.game_battle, nullptr )
            : nullptr;
        next_h.in_battle = ( il2::safe_get_class( next_h.battle_model ) != nullptr );

        const std::uint64_t static_scan_interval = ( next_h.unity_entry && !next_h.in_battle ) ? 3000ULL : 750ULL;
        if ( ( !next_h.unity_entry || !next_h.location_screen_view || !next_h.sky_controller ) &&
             ( now_ms - g_last_static_scan_ms ) > static_scan_interval ) {
            g_last_static_scan_ms = now_ms;
            std::vector<void*> found;

            if ( s_cls.unity_entry && !next_h.unity_entry ) {
                unity_find_objects_by_class( s_cls.unity_entry, found );
                for ( void* f : found ) {
                    if ( unity_obj_alive( f ) ) { next_h.unity_entry = f; break; }
                }
            }
            if ( next_h.in_battle && s_cls.location_screen_view && !next_h.location_screen_view ) {
                unity_find_objects_by_class( s_cls.location_screen_view, found );
                for ( void* f : found ) {
                    if ( unity_obj_alive( f ) ) { next_h.location_screen_view = f; break; }
                }
                if ( !next_h.sky_controller && next_h.location_screen_view && s_off.lsv_sky_ctrl >= 0 ) {
                    void* sc_from_lsv = il2::read_field<void*>( next_h.location_screen_view, s_off.lsv_sky_ctrl, nullptr );
                    if ( unity_obj_alive( sc_from_lsv ) )
                        next_h.sky_controller = sc_from_lsv;
                }
            }
            if ( next_h.in_battle && s_cls.sky_controller && !next_h.sky_controller ) {
                unity_find_objects_by_class( s_cls.sky_controller, found );
                for ( void* f : found ) {
                    if ( unity_obj_alive( f ) ) { next_h.sky_controller = f; break; }
                }
            }
        }

        // Resolve BattleEntitiesUpdater once per battle via Game._updaters -> ScreenManager / BattleScreenUpdater -> BattleUpdater
        if ( g_cached_beu && s_cls.battle_entities_updater &&
             il2::safe_get_class( g_cached_beu ) != s_cls.battle_entities_updater ) {
            g_cached_beu = nullptr;
        }
        if ( !next_h.in_battle ) {
            g_cached_beu = nullptr;
        } else if ( !il2::safe_ptr( g_cached_beu ) && il2::safe_ptr( game_inst ) && s_off.g_updaters >= 0 &&
                    ( now_ms - g_last_beu_scan_ms ) > 1000 ) {
            g_last_beu_scan_ms = now_ms;
            void* upd_list = il2::read_field<void*>( game_inst, s_off.g_updaters, nullptr );
            static std::vector<void*> updaters;
            updaters.clear( );
            if ( il2::read_cs_list( upd_list, updaters ) ) {
                auto* bu_cls = il2::find_class( "Game.Battle", "BattleUpdater" );
                auto* bsc_cls = il2::find_class( "Game.ScreenContent", "BattleScreenContentConfig" );
                auto* sm_cls = il2::find_class( "Game", "ScreenManager" );
                auto* bsu_cls = il2::find_class( "Game.Battle", "BattleScreenUpdater" );
                auto extract_beu = [&]( void* obj ) -> void* {
                    auto* k = il2::safe_get_class( obj );
                    if ( !k || !bu_cls ) return nullptr;
                    if ( k == bu_cls ) {
                        std::int32_t off_beu = il2::get_field_offset( bu_cls, "_battleEntitiesUpdater" );
                        return ( off_beu >= 0 ) ? il2::read_field<void*>( obj, off_beu, nullptr ) : nullptr;
                    }
                    if ( bsu_cls && k == bsu_cls ) {
                        std::int32_t off_u = il2::get_field_offset( bsu_cls, "_updater" );
                        void* bu = ( off_u >= 0 ) ? il2::read_field<void*>( obj, off_u, nullptr ) : nullptr;
                        if ( il2::safe_get_class( bu ) == bu_cls ) {
                            std::int32_t off_beu = il2::get_field_offset( bu_cls, "_battleEntitiesUpdater" );
                            return ( off_beu >= 0 ) ? il2::read_field<void*>( bu, off_beu, nullptr ) : nullptr;
                        }
                    }
                    if ( bsc_cls && k == bsc_cls ) {
                        std::int32_t off_bat = il2::get_field_offset( bsc_cls, "_battle" );
                        void* bu = ( off_bat >= 0 ) ? il2::read_field<void*>( obj, off_bat, nullptr ) : nullptr;
                        if ( il2::safe_get_class( bu ) == bu_cls ) {
                            std::int32_t off_beu = il2::get_field_offset( bu_cls, "_battleEntitiesUpdater" );
                            return ( off_beu >= 0 ) ? il2::read_field<void*>( bu, off_beu, nullptr ) : nullptr;
                        }
                    }
                    return nullptr;
                };
                for ( void* u : updaters ) {
                    if ( void* beu = extract_beu( u ) ) { g_cached_beu = beu; break; }
                    if ( sm_cls && il2::safe_get_class( u ) == sm_cls ) {
                        std::int32_t off_cur = il2::get_field_offset( sm_cls, "_currentUpdater" );
                        void* cur = ( off_cur >= 0 ) ? il2::read_field<void*>( u, off_cur, nullptr ) : nullptr;
                        if ( void* beu = extract_beu( cur ) ) { g_cached_beu = beu; break; }
                    }
                }
            }
        }
        next_h.battle_entities_updater = g_cached_beu;

        bool world_refreshed = false;
        if ( next_h.in_battle ) {
            void* bm = next_h.battle_model;
            next_h.battle_entities_model = il2::read_field<void*>( bm, s_off.bm_entities, nullptr );
            next_h.player_rot_input = il2::read_field<void*>( bm, s_off.bm_rot_input, nullptr );
            next_h.battle_input_model = il2::read_field<void*>( bm, s_off.bm_battle_input, nullptr );
            next_h.clan_battle_team_model = il2::read_field<void*>( bm, s_off.bm_clan_team, nullptr );
            void* tm = il2::read_field<void*>( bm, s_off.bm_time, nullptr );
            if ( il2::safe_ptr( tm ) ) {
                if ( s_m.time_get_server_now && il2::g_api.object_unbox ) {
                    if ( auto* o = il2::invoke_safe( s_m.time_get_server_now, tm ) ) {
                        float v = *reinterpret_cast<const float*>( il2::g_api.object_unbox( o ) );
                        if ( std::isfinite( v ) && v >= 0.0f && v < 1e9f ) next_h.server_now = v;
                    }
                } else if ( s_off.time_server_now >= 0 ) {
                    float v = il2::read_field<float>( tm, s_off.time_server_now, 0.0f );
                    if ( std::isfinite( v ) && v >= 0.0f && v < 1e9f ) next_h.server_now = v;
                }
            } else {
                next_h.server_now = 0.0f;
            }

            if ( il2::safe_ptr( next_h.battle_entities_model ) ) {
                next_h.world_entities_model = il2::read_field<void*>( next_h.battle_entities_model, s_off.be_world, nullptr );
                void* pbm = il2::read_field<void*>( next_h.battle_entities_model, s_off.be_player_battle, nullptr );
                next_h.player_client_model = il2::safe_ptr( pbm )
                    ? il2::read_field<void*>( pbm, s_off.pb_client_model, nullptr )
                    : nullptr;
                if ( il2::safe_ptr( next_h.player_client_model ) ) {
                    next_h.recoil_model = il2::read_field<void*>( next_h.player_client_model, s_off.pcm_recoil, nullptr );
                    next_h.fake_spread_model = il2::read_field<void*>( next_h.player_client_model, s_off.pcm_spread, nullptr );
                    next_h.hit_marker_model = il2::read_field<void*>( next_h.player_client_model, s_off.pcm_hitmarker, nullptr );
                    next_h.popup_damage_model = il2::read_field<void*>( next_h.player_client_model, s_off.pcm_popup_dmg, nullptr );
                } else {
                    next_h.recoil_model = nullptr;
                    next_h.fake_spread_model = nullptr;
                    next_h.hit_marker_model = nullptr;
                    next_h.popup_damage_model = nullptr;
                }
            } else {
                next_h.world_entities_model = nullptr;
                next_h.player_client_model = nullptr;
                next_h.recoil_model = nullptr;
                next_h.fake_spread_model = nullptr;
                next_h.hit_marker_model = nullptr;
                next_h.popup_damage_model = nullptr;
            }
        }
        else {
            next_h.battle_entities_model = nullptr;
            next_h.world_entities_model = nullptr;
            next_h.local_char_model = nullptr;
            next_h.local_char_view = nullptr;
            next_h.player_client_model = nullptr;
            next_h.player_rot_input = nullptr;
            next_h.battle_input_model = nullptr;
            next_h.clan_battle_team_model = nullptr;
            next_h.recoil_model = nullptr;
            next_h.fake_spread_model = nullptr;
            next_h.hit_marker_model = nullptr;
            next_h.popup_damage_model = nullptr;
            next_h.server_now = 0.0f;
            g_local_player_layer = -1;
            if ( !g_cached_world.empty( ) ) { g_cached_world.clear( ); world_refreshed = true; }
            if ( !g_cached_char_views.empty( ) ) g_cached_char_views.clear( );
            if ( !g_bone_cache.empty( ) ) g_bone_cache.clear( );
            if ( !g_vel_cache.empty( ) ) g_vel_cache.clear( );
            if ( !g_vis_cache.empty( ) ) g_vis_cache.clear( );
            if ( !g_str_cache.empty( ) ) g_str_cache.clear( );
            if ( !g_item_name_cache.empty( ) ) g_item_name_cache.clear( );
        }

        // 3. Read live UnityEngine.Camera.main transform + FOV + aspect for exact W2S
        void* cam = unity_get_main_camera( );
        next_cam.unity_cam = cam;
        if ( il2::safe_ptr( cam ) ) {
            if ( void* cam_xf = unity_component_get_transform( cam ) ) {
                unity_transform_get_pos( cam_xf, next_cam.pos );
                il2::quat rot{};
                if ( unity_transform_get_rot( cam_xf, rot ) ) {
                    const float x = rot.x, y = rot.y, z = rot.z, w = rot.w;
                    next_cam.fwd   = { 2.0f * ( x * z + w * y ), 2.0f * ( y * z - w * x ), 1.0f - 2.0f * ( x * x + y * y ) };
                    next_cam.right = { 1.0f - 2.0f * ( y * y + z * z ), 2.0f * ( x * y + w * z ), 2.0f * ( x * z - w * y ) };
                    next_cam.up    = { 2.0f * ( x * y - w * z ), 1.0f - 2.0f * ( x * x + z * z ), 2.0f * ( y * z + w * x ) };
                    next_cam.valid = true;
                }
            }
            if ( s_m.cam_get_fov && il2::g_api.object_unbox ) {
                if ( auto* o = il2::invoke_safe( s_m.cam_get_fov, cam ) )
                    next_cam.fov = *reinterpret_cast< const float* >( il2::g_api.object_unbox( o ) );
            }
            if ( s_m.cam_get_aspect && il2::g_api.object_unbox ) {
                if ( auto* o = il2::invoke_safe( s_m.cam_get_aspect, cam ) )
                    next_cam.aspect = *reinterpret_cast< const float* >( il2::g_api.object_unbox( o ) );
            }
            if ( next_cam.aspect <= 0.1f )
                next_cam.aspect = static_cast< float >( next_cam.screen_w ) / static_cast< float >( next_cam.screen_h );
            const float tan_v = std::tan( next_cam.fov * 0.5f * 0.0174532925199f );
            if ( tan_v > 1e-4f ) {
                next_cam.inv_tan_v = 1.0f / tan_v;
                next_cam.inv_tan_h = next_cam.inv_tan_v / next_cam.aspect;
            } else {
                next_cam.valid = false;
            }
        }

        // 4. Build view lookup map from BattleEntitiesUpdater._characterEntityViews (Dictionary key == EntityId)
        static std::unordered_map<std::uint64_t, void*> view_by_id;
        view_by_id.clear( );
        if ( il2::safe_ptr( next_h.battle_entities_updater ) && s_off.upd_chars_views >= 0 ) {
            void* views_dict = il2::read_field<void*>( next_h.battle_entities_updater, s_off.upd_chars_views, nullptr );
            static std::vector<std::pair<std::uint64_t, void*>> view_kv;
            view_kv.clear( );
            if ( il2::read_cs_dict_kv( views_dict, view_kv ) ) {
                for ( const auto& kv : view_kv ) {
                    view_by_id[ kv.first ] = kv.second;
                }
            }
        }

        // Fallback view cache via BattleCharacterEntityView (MonoBehaviour) throttled every 1200ms & updated O(N) once per tick
        if ( view_by_id.empty( ) && next_h.in_battle && s_cls.char_entity_view &&
             ( now_ms - g_last_views_scan_ms ) > 1200 ) {
            g_last_views_scan_ms = now_ms;
            static std::vector<void*> raw_views;
            raw_views.clear( );
            unity_find_objects_by_class( s_cls.char_entity_view, raw_views );
            g_cached_char_views.clear( );
            for ( void* v : raw_views ) {
                if ( !unity_obj_alive( v ) ) continue;
                void* xf = unity_component_get_transform( v );
                il2::vec3 vp{};
                if ( unity_obj_alive( xf ) && unity_transform_get_pos( xf, vp ) ) {
                    g_cached_char_views.push_back( { v, xf, vp } );
                }
            }
        } else if ( view_by_id.empty( ) && !g_cached_char_views.empty( ) ) {
            for ( auto& cv : g_cached_char_views ) {
                if ( unity_obj_alive( cv.view_ptr ) && unity_obj_alive( cv.xf ) )
                    unity_transform_get_pos( cv.xf, cv.pos );
            }
        }

        auto cached_cs_str = [&]( void* s_obj ) -> std::string {
            if ( !il2::safe_ptr( s_obj ) ) return {};
            auto it = g_str_cache.find( s_obj );
            if ( it != g_str_cache.end( ) ) return it->second;
            std::string val = il2::read_cs_string( s_obj );
            if ( g_str_cache.size( ) > 512 ) g_str_cache.clear( );
            g_str_cache[ s_obj ] = val;
            return val;
        };

        if ( g_local_player_layer < 0 && s_m.go_get_layer && il2::g_api.object_unbox && unity_obj_alive( g_sdk.h.local_char_view ) ) {
            if ( void* lgo = unity_component_get_gameobject( g_sdk.h.local_char_view ) ) {
                if ( auto* lo = il2::invoke_safe( s_m.go_get_layer, lgo ) ) {
                    int lyr = *reinterpret_cast<const int*>( il2::g_api.object_unbox( lo ) );
                    if ( lyr >= 0 && lyr < 32 ) g_local_player_layer = lyr;
                }
            }
        }

        int ray_budget = 8;

        // 5. Enumerate BattleCharacterModels from WorldEntitiesModel._battleCharacters
        std::vector<player_snap> next_players;
        struct char_team_meta {
            void* ch_ptr = nullptr;
            void* role_desc = nullptr;
            std::string role_id;
        };
        std::vector<char_team_meta> next_meta;
        void* local_role_desc = nullptr;
        std::string local_role_id;
        bool local_same_role_team = false;
        player_snap next_local{};
        bool next_has_local = false;
        next_h.local_char_model = nullptr;
        next_h.local_char_view = nullptr;

        if ( il2::safe_ptr( next_h.world_entities_model ) ) {
            void* chars_dict = il2::read_field<void*>( next_h.world_entities_model, s_off.wem_chars, nullptr );
            static std::vector<void*> char_ptrs;
            char_ptrs.clear( );
            il2::read_cs_dict_ptrs( chars_dict, char_ptrs );
            next_players.reserve( char_ptrs.size( ) + 8 );
            next_meta.reserve( char_ptrs.size( ) );

            const bool need_full_skel = g_cfg.skeleton_esp;
            const bool need_aim_bones = g_cfg.vector_aim || g_cfg.silent_aim || g_cfg.safe_mode ||
                                        g_cfg.esp_vischeck || ( g_cfg.chams_enabled && g_cfg.chams_xqz );
            const bool need_renderers = g_cfg.chams_enabled || g_cfg.pak_model_idx >= 0 || g_cfg.pak_apply_enemies;

            g_sdk_diag.live_chars = 0;
            for ( void* ch : char_ptrs ) {
                if ( !il2::safe_ptr( ch ) ) continue;
                player_snap p{};
                p.model_ptr = ch;
                p.entity_id = il2::read_field<std::uint64_t>( ch, s_off.bcm_id, 0 );
                if ( !p.entity_id ) p.entity_id = reinterpret_cast< std::uintptr_t >( ch );

                void* priv_model = il2::read_field<void*>( ch, s_off.bcm_priv, nullptr );
                p.is_local = il2::safe_ptr( priv_model );
                if ( p.is_local ) {
                    next_h.local_char_model = ch;
                }

                // Read position from Transform / ReplicatedTransform
                void* xf_m = il2::read_field<void*>( ch, s_off.bcm_transform, nullptr );
                void* active_xf_m = xf_m;
                if ( !read_pos_model( xf_m, p.pos ) ) {
                    void* rxf_m = il2::read_field<void*>( ch, s_off.bcm_repl_transform, nullptr );
                    if ( read_pos_model( rxf_m, p.pos ) ) active_xf_m = rxf_m;
                }
                p.yaw = il2::read_field<float>( active_xf_m, 0x20, 0.0f );
                if ( !std::isfinite( p.yaw ) ) p.yaw = 0.0f;

                // Dead / health / armor / role / nickname (Property<T> reactive wrappers on BattleCharacterModel)
                void* dead_prop = ( s_off.bcm_is_dead >= 0 ) ? il2::read_field<void*>( ch, s_off.bcm_is_dead, nullptr ) : nullptr;
                p.is_dead = read_prop<std::uint8_t>( dead_prop, 0 ) != 0;

                void* armor_prop = ( s_off.bcm_has_armor >= 0 ) ? il2::read_field<void*>( ch, s_off.bcm_has_armor, nullptr ) : nullptr;
                p.has_armor = read_prop<std::uint8_t>( armor_prop, 0 ) != 0;

                // Role is a PlayerRoleDescription object (not an int); identify it by its Id string
                int role_val = -1;
                int dbg_role_prop = -99, dbg_role_direct = -99;
                void* dbg_role_prop_obj = nullptr;
                void* role_desc = nullptr;
                if ( s_off.bcm_role >= 0 ) {
                    void* role_prop = il2::read_field<void*>( ch, s_off.bcm_role, nullptr );
                    dbg_role_prop_obj = role_prop;
                    role_desc = unwrap_to( role_prop, "PlayerRoleDescription" );
                    dbg_role_prop = role_desc_index( role_desc );
                }
                if ( s_off.bcm_nickname >= 0 ) {
                    void* nick_prop = il2::read_field<void*>( ch, s_off.bcm_nickname, nullptr );
                    if ( void* nick_str = unwrap_to( nick_prop, "String" ) )
                        p.name = cached_cs_str( nick_str );
                }
                p.customization_ptr = il2::read_field<void*>( ch, s_off.bcm_custom, nullptr );

                void* crouch_m = il2::read_field<void*>( ch, s_off.bcm_crouch, nullptr );
                p.is_crouching = il2::safe_ptr( crouch_m ) && il2::read_field<std::uint8_t>( crouch_m, 0x10, 0 ) != 0;

                void* inveh_m = il2::read_field<void*>( ch, s_off.bcm_inveh, nullptr );
                p.is_in_vehicle = il2::safe_ptr( inveh_m ) && il2::read_field<std::uint64_t>( inveh_m, s_off.inveh_id, 0 ) != 0;

                // Knockout / Knockdown state via zero-boxing AOT calls on KnockoutModel & KnockdownModel
                if ( s_off.bcm_knockout >= 0 && s_m.knockout_is_knocked ) {
                    if ( void* km = il2::read_field<void*>( ch, s_off.bcm_knockout, nullptr ); il2::safe_ptr( km ) )
                        p.is_knocked = call_aot_bool( s_m.knockout_is_knocked, km, false );
                }
                if ( !p.is_knocked && s_off.bcm_knockdown >= 0 && s_m.knockdown_is_active ) {
                    if ( void* kdm = il2::read_field<void*>( ch, s_off.bcm_knockdown, nullptr ); il2::safe_ptr( kdm ) )
                        p.is_knocked = call_aot_bool( s_m.knockdown_is_active, kdm, false );
                }

                int dbg_role_common = -99;
                bool dbg_data_ok = false, dbg_common_ok = false;
                void* data_m = il2::read_field<void*>( ch, s_off.bcm_data, nullptr );
                dbg_data_ok = il2::safe_ptr( data_m );
                if ( il2::safe_ptr( data_m ) ) {
                    void* common = il2::read_field<void*>( data_m, s_off.bcd_common, nullptr );
                    dbg_common_ok = il2::safe_ptr( common );
                    if ( il2::safe_ptr( common ) ) {
                        if ( !dead_prop && s_off.common_is_dead >= 0 )
                            p.is_dead = il2::read_field<std::uint8_t>( common, s_off.common_is_dead, 0 ) != 0;
                        if ( s_off.common_role >= 0 ) {
                            // CommonData.Role is ReferenceData<PlayerRoleDescription>
                            void* crole = unwrap_to( il2::read_field<void*>( common, s_off.common_role, nullptr ), "PlayerRoleDescription" );
                            dbg_role_common = role_desc_index( crole );
                            if ( !role_desc ) role_desc = crole;
                        }
                        // Held item: CommonData.ItemInHands = ReferenceData<InventoryItemDescription> -> Id string
                        static const std::int32_t s_off_item_in_hands = [] {
                            auto* k = il2::find_class( "Models.Data", "BattleCharacterCommonData" );
                            const std::int32_t o = k ? il2::get_field_offset( k, "<ItemInHands>k__BackingField" ) : -1;
                            return o >= 0 ? o : 0xB8;
                        }( );
                        if ( void* item_desc = unwrap_to_description( il2::read_field<void*>( common, s_off_item_in_hands, nullptr ) ) ) {
                            const std::string iid = role_desc_id( item_desc );
                            if ( !iid.empty( ) ) p.weapon_name = pretty_item_id( iid );
                        }
                    }
                    void* priv_d = il2::read_field<void*>( data_m, s_off.bcd_priv, nullptr );
                    if ( il2::safe_ptr( priv_d ) && s_off.priv_health >= 0 ) {
                        void* hm = il2::read_field<void*>( priv_d, s_off.priv_health, nullptr );
                        auto* hm_cls = il2::safe_get_class( hm );
                        if ( hm_cls && s_cls.health_model && hm_cls == s_cls.health_model ) {
                            if ( s_off.hm_val >= 0 ) {
                                float v = il2::read_field<float>( hm, s_off.hm_val, 100.0f );
                                if ( std::isfinite( v ) && v >= 0.0f && v <= 5000.0f ) p.health = v;
                            }
                            if ( s_off.hm_max >= 0 ) {
                                float mx = il2::read_field<float>( hm, s_off.hm_max, 100.0f );
                                if ( std::isfinite( mx ) && mx >= 1.0f && mx <= 5000.0f ) p.max_health = mx;
                            }
                        } else {
                            float hp_direct = il2::read_field<float>( priv_d, s_off.priv_health, -1.0f );
                            if ( std::isfinite( hp_direct ) && hp_direct >= 0.0f && hp_direct <= 5000.0f ) {
                                p.health = hp_direct;
                                p.max_health = 100.0f;
                            }
                        }
                    }
                    void* pub_d = il2::read_field<void*>( data_m, s_off.bcd_pub, nullptr );
                    if ( il2::safe_ptr( pub_d ) ) {
                        if ( p.name.empty( ) && s_off.pub_nick >= 0 ) {
                            // PublicData.Nickname is NicknameData (IPrimitiveData<string>), not a raw string
                            if ( void* n = unwrap_to( il2::read_field<void*>( pub_d, s_off.pub_nick, nullptr ), "String" ) )
                                p.name = cached_cs_str( n );
                        }
                        if ( !p.has_armor && s_off.pub_armor >= 0 ) {
                            p.has_armor = il2::read_field<std::uint8_t>( pub_d, s_off.pub_armor, 0 ) != 0;
                        }
                    }
                }
                const std::string role_id = role_desc_id( role_desc );
                role_val = role_desc_index( role_desc );
                p.category = p.is_local ? entity_category::local_player : map_role_id( role_id );

                if ( !p.is_local ) {
                    ++g_sdk_diag.live_chars;
                    if ( g_sdk_diag.live_chars == 1 ) {
                        g_sdk_diag.raw_role_prop = dbg_role_prop;
                        g_sdk_diag.raw_role_direct = dbg_role_direct;
                        g_sdk_diag.raw_role_common = dbg_role_common;
                        g_sdk_diag.final_role = role_val;
                        g_sdk_diag.data_m_ok = dbg_data_ok;
                        g_sdk_diag.common_ok = dbg_common_ok;
                        g_sdk_diag.nick_ok = !p.name.empty( );
                        dump_prop_class( dbg_role_prop_obj );
                    }
                }

                // Fallback only: WeaponModel._itemInHands is not a Unity object, so this usually yields "Armed"
                if ( void* wm = p.weapon_name.empty( ) ? il2::read_field<void*>( ch, s_off.bcm_weapon, nullptr ) : nullptr ) {
                    if ( void* item = il2::read_field<void*>( wm, s_off.weap_item, nullptr ) ) {
                        auto it_w = g_item_name_cache.find( item );
                        if ( it_w != g_item_name_cache.end( ) ) {
                            p.weapon_name = it_w->second;
                        } else {
                            std::string wn = unity_object_get_name( item );
                            if ( wn.empty( ) ) wn = "Armed";
                            if ( g_item_name_cache.size( ) > 256 ) g_item_name_cache.clear( );
                            g_item_name_cache[ item ] = wn;
                            p.weapon_name = std::move( wn );
                        }
                    }
                }

                // Distance from camera
                const float cdx = p.pos.x - next_cam.pos.x;
                const float cdy = p.pos.y - next_cam.pos.y;
                const float cdz = p.pos.z - next_cam.pos.z;
                p.dist = std::sqrt( cdx * cdx + cdy * cdy + cdz * cdz );

                // Velocity tracking for target prediction
                auto& vt = g_vel_cache[ p.entity_id ];
                if ( vt.last_ms != 0 && now_ms > vt.last_ms && ( now_ms - vt.last_ms ) < 500 ) {
                    const float dt = static_cast< float >( now_ms - vt.last_ms ) * 0.001f;
                    const il2::vec3 raw_v = {
                        std::clamp( ( p.pos.x - vt.last_pos.x ) / dt, -40.0f, 40.0f ),
                        std::clamp( ( p.pos.y - vt.last_pos.y ) / dt, -40.0f, 40.0f ),
                        std::clamp( ( p.pos.z - vt.last_pos.z ) / dt, -40.0f, 40.0f )
                    };
                    vt.smooth_vel.x = vt.smooth_vel.x * 0.65f + raw_v.x * 0.35f;
                    vt.smooth_vel.y = vt.smooth_vel.y * 0.65f + raw_v.y * 0.35f;
                    vt.smooth_vel.z = vt.smooth_vel.z * 0.65f + raw_v.z * 0.35f;
                } else {
                    vt.smooth_vel = {};
                }
                vt.last_pos = p.pos;
                vt.last_ms = now_ms;
                p.vel = vt.smooth_vel;

                // Resolve live BattleCharacterEntityView + 17 bones + Renderers (cached per entity_id & alive view_ptr)
                if ( auto it_v = view_by_id.find( p.entity_id ); it_v != view_by_id.end( ) && unity_obj_alive( it_v->second ) ) {
                    p.view_ptr = it_v->second;
                } else {
                    auto it_prev = g_bone_cache.find( p.entity_id );
                    if ( it_prev != g_bone_cache.end( ) && unity_obj_alive( it_prev->second.view_ptr ) ) {
                        p.view_ptr = it_prev->second.view_ptr;
                    } else if ( !g_cached_char_views.empty( ) ) {
                        float best_d2 = 6.25f;
                        void* best_v = nullptr;
                        for ( const auto& cv : g_cached_char_views ) {
                            if ( !unity_obj_alive( cv.view_ptr ) ) continue;
                            const float ddx = cv.pos.x - p.pos.x;
                            const float ddy = cv.pos.y - p.pos.y;
                            const float ddz = cv.pos.z - p.pos.z;
                            const float d2 = ddx * ddx + ddy * ddy + ddz * ddz;
                            if ( d2 < best_d2 ) {
                                best_d2 = d2;
                                best_v = cv.view_ptr;
                            }
                        }
                        p.view_ptr = best_v;
                    }
                }

                if ( unity_obj_alive( p.view_ptr ) ) {
                    if ( p.is_local ) {
                        next_h.local_char_view = p.view_ptr;
                        if ( g_local_player_layer < 0 && s_m.go_get_layer && il2::g_api.object_unbox ) {
                            if ( void* lgo = unity_component_get_gameobject( p.view_ptr ) ) {
                                if ( auto* lo = il2::invoke_safe( s_m.go_get_layer, lgo ) ) {
                                    int lyr = *reinterpret_cast<const int*>( il2::g_api.object_unbox( lo ) );
                                    if ( lyr >= 0 && lyr < 32 ) g_local_player_layer = lyr;
                                }
                            }
                        }
                    }

                    if ( s_off.bcv_anim >= 0 && s_off.anim_view_animator >= 0 ) {
                        if ( void* av = il2::read_field<void*>( p.view_ptr, s_off.bcv_anim, nullptr ) ) {
                            p.anim_ptr = il2::read_field<void*>( av, s_off.anim_view_animator, nullptr );
                        }
                    }

                    auto& bc = g_bone_cache[ p.entity_id ];
                    bc.last_seen_ms = now_ms;
                    const bool view_changed = ( bc.view_ptr != p.view_ptr );
                    const bool need_retry = !view_changed &&
                        ( !bc.valid || !bc.rends_valid || ( p.anim_ptr && bc.anim_ptr != p.anim_ptr ) ) &&
                        ( now_ms - bc.last_retry_ms ) > 1000;

                    if ( view_changed || need_retry ) {
                        if ( view_changed ) {
                            bc = bone_cache_entry{};
                            bc.view_ptr = p.view_ptr;
                            bc.last_seen_ms = now_ms;
                        }
                        bc.anim_ptr = p.anim_ptr;
                        bc.last_retry_ms = now_ms;

                        if ( !bc.rends_valid ) {
                            bc.renderers.clear( );
                            if ( s_off.bcv_renders >= 0 && s_off.rvv_renderers >= 0 ) {
                                if ( void* rvv = il2::read_field<void*>( p.view_ptr, s_off.bcv_renders, nullptr ) ) {
                                    void* rlist = il2::read_field<void*>( rvv, s_off.rvv_renderers, nullptr );
                                    il2::read_cs_list( rlist, bc.renderers );
                                }
                            }
                            if ( bc.renderers.empty( ) && s_m.go_get_components_in_children && s_cls.renderer ) {
                                if ( void* go = unity_component_get_gameobject( p.view_ptr ) ) {
                                    if ( auto* rtype = il2::get_system_type( s_cls.renderer ) ) {
                                        std::uint8_t inc = 1;
                                        void* a[ 2 ] = { rtype, &inc };
                                        if ( auto* arr = il2::invoke_safe( s_m.go_get_components_in_children, go, a ) ) {
                                            il2::read_cs_array_ptrs( reinterpret_cast<il2::Il2CppArray*>( arr ), bc.renderers );
                                        }
                                    }
                                }
                            }
                            bc.rends_valid = !bc.renderers.empty( );
                        }

                        if ( !bc.valid || ( p.anim_ptr && view_changed ) ) {
                            if ( unity_obj_alive( p.anim_ptr ) && s_m.anim_get_bone_xf ) {
                                for ( int b = 0; b < B_COUNT; ++b ) {
                                    if ( unity_obj_alive( bc.xfs[ b ] ) ) continue;
                                    int hb = k_human_bones[ b ];
                                    void* a[ 1 ] = { &hb };
                                    void* xf = il2::invoke_safe( s_m.anim_get_bone_xf, p.anim_ptr, a );
                                    if ( unity_obj_alive( xf ) ) bc.xfs[ b ] = xf;
                                }
                            }
                            if ( !bc.xfs[ B_HEAD ] || !bc.xfs[ B_PELVIS ] ) {
                                int found_count = 0;
                                for ( int b = 0; b < B_COUNT; ++b ) {
                                    if ( bc.xfs[ b ] ) ++found_count;
                                }
                                void* root_xf = unity_obj_alive( p.anim_ptr )
                                    ? unity_component_get_transform( p.anim_ptr )
                                    : unity_component_get_transform( p.view_ptr );
                                if ( unity_obj_alive( root_xf ) )
                                    collect_bones_recursive( root_xf, bc.xfs, found_count, 0 );
                            }
                            if ( !bc.xfs[ B_HEAD ] && s_off.bcv_head_pos >= 0 ) {
                                void* hxf = il2::read_field<void*>( p.view_ptr, s_off.bcv_head_pos, nullptr );
                                if ( unity_obj_alive( hxf ) ) bc.xfs[ B_HEAD ] = hxf;
                            }
                            bc.valid = ( bc.xfs[ B_HEAD ] != nullptr && bc.xfs[ B_PELVIS ] != nullptr );
                        }
                    }
                    if ( need_renderers ) p.renderers = bc.renderers;
                } else {
                    p.view_ptr = nullptr;
                }

                // Always seed procedural fallback skeleton, then overwrite every bone whose live Transform is valid
                build_fallback_skeleton( p.pos, p.yaw, p.is_crouching, p.bones );
                if ( !p.is_dead && p.view_ptr && p.dist <= g_cfg.esp_max_dist && ( need_full_skel || need_aim_bones ) ) {
                    auto it_b = g_bone_cache.find( p.entity_id );
                    if ( it_b != g_bone_cache.end( ) && it_b->second.valid ) {
                        if ( need_full_skel ) {
                            for ( int b = 0; b < B_COUNT; ++b ) {
                                void* xf = it_b->second.xfs[ b ];
                                if ( unity_obj_alive( xf ) ) {
                                    il2::vec3 bp{};
                                    if ( unity_transform_get_pos( xf, bp ) ) p.bones[ b ] = bp;
                                }
                            }
                        } else {
                            static constexpr int k_aim_bones[] = { B_PELVIS, B_CHEST, B_NECK, B_HEAD };
                            for ( int b : k_aim_bones ) {
                                void* xf = it_b->second.xfs[ b ];
                                if ( unity_obj_alive( xf ) ) {
                                    il2::vec3 bp{};
                                    if ( unity_transform_get_pos( xf, bp ) ) p.bones[ b ] = bp;
                                }
                            }
                        }
                    }
                }
                p.bones_valid = true;
                p.head_pos = p.bones[ B_HEAD ];
                p.is_friend = is_friend_player( p.public_id, p.name );

                // Line-of-sight vischeck (staggered with ray_budget per frame to eliminate frame spikes)
                if ( !p.is_local && !p.is_dead && p.dist <= g_cfg.esp_max_dist &&
                     ( g_cfg.esp_vischeck || g_cfg.aim_vischeck || ( g_cfg.chams_enabled && g_cfg.chams_xqz ) ) ) {
                    auto [it_v, inserted] = g_vis_cache.try_emplace( p.entity_id, vis_track{ true, 0ULL, now_ms } );
                    auto& vc = it_v->second;
                    vc.last_seen_ms = now_ms;
                    if ( ray_budget > 0 && ( vc.last_ray_ms == 0 || ( now_ms - vc.last_ray_ms ) > 100 ) ) {
                        bool vis = check_line_of_sight( next_cam.pos, p.head_pos );
                        --ray_budget;
                        if ( !vis && ray_budget > 0 ) {
                            vis = check_line_of_sight( next_cam.pos, p.bones[ B_CHEST ] );
                            --ray_budget;
                        }
                        vc.visible = vis;
                        vc.last_ray_ms = now_ms;
                    }
                    p.is_visible = vc.visible;
                }

                if ( p.is_local ) {
                    local_role_desc = role_desc;
                    local_role_id = role_id;
                    local_same_role_team = il2::safe_ptr( role_desc ) && s_off.role_same_team >= 0 &&
                        ( il2::read_field<std::uint8_t>( role_desc, s_off.role_same_team, 0 ) != 0 );
                    next_local = p;
                    next_has_local = true;
                }
                next_meta.push_back( { ch, role_desc, role_id } );
                next_players.push_back( std::move( p ) );
            }

            // Order-independent team/ally post-pass across all enumerated characters
            for ( std::size_t i = 0; i < next_meta.size( ) && i < next_players.size( ); ++i ) {
                if ( next_players[ i ].is_local ) continue;
                bool ally = next_players[ i ].is_friend;
                if ( !ally && local_same_role_team ) {
                    const auto& m = next_meta[ i ];
                    if ( ( local_role_desc && m.role_desc == local_role_desc ) ||
                         ( !local_role_id.empty( ) && m.role_id == local_role_id ) ) {
                        ally = true;
                    }
                }
                if ( !ally && il2::safe_ptr( next_h.party_model ) ) {
                    ally = check_model_ally( next_h.party_model, "IsTeammate", "IsPartyMember",
                                             next_players[ i ].entity_id, next_meta[ i ].ch_ptr );
                }
                if ( !ally && il2::safe_ptr( next_h.clan_battle_team_model ) ) {
                    ally = check_model_ally( next_h.clan_battle_team_model, "IsAlly", nullptr,
                                             next_players[ i ].entity_id, next_meta[ i ].ch_ptr );
                }
                next_players[ i ].is_friend = ally;
            }

            // Also scan _vigilantNpc if enabled in ESP or Aim
            if ( g_cfg.esp_npcs || g_cfg.aim_tgt_npcs ) {
                void* npcs_dict = il2::read_field<void*>( next_h.world_entities_model, s_off.wem_npcs, nullptr );
                static std::vector<void*> npc_ptrs;
                npc_ptrs.clear( );
                il2::read_cs_dict_ptrs( npcs_dict, npc_ptrs );
                for ( void* npc : npc_ptrs ) {
                    if ( !il2::safe_ptr( npc ) ) continue;
                    void* loc_desc = il2::read_field<void*>( npc, 0x28, nullptr );
                    if ( !il2::safe_ptr( loc_desc ) ) continue;
                    const float px = il2::read_field<float>( loc_desc, 0x28, 0.0f );
                    const float py = il2::read_field<float>( loc_desc, 0x2C, 0.0f );
                    const float pz = il2::read_field<float>( loc_desc, 0x30, 0.0f );
                    if ( !std::isfinite( px ) || !std::isfinite( py ) || !std::isfinite( pz ) ||
                         ( std::fabs( px ) < 1e-3f && std::fabs( pz ) < 1e-3f ) ) {
                        continue;
                    }

                    player_snap p{};
                    p.model_ptr = npc;
                    p.entity_id = reinterpret_cast< std::uintptr_t >( npc );
                    p.category = entity_category::npc;
                    p.name = "NPC";
                    p.pos = { px, py, pz };
                    const float cdx = p.pos.x - next_cam.pos.x;
                    const float cdy = p.pos.y - next_cam.pos.y;
                    const float cdz = p.pos.z - next_cam.pos.z;
                    p.dist = std::sqrt( cdx * cdx + cdy * cdy + cdz * cdz );
                    if ( p.dist > g_cfg.esp_max_dist ) continue;
                    build_fallback_skeleton( p.pos, 0.0f, false, p.bones );
                    p.bones_valid = true;
                    p.head_pos = p.bones[ B_HEAD ];
                    if ( g_cfg.esp_vischeck || g_cfg.aim_vischeck || ( g_cfg.chams_enabled && g_cfg.chams_xqz ) ) {
                        auto [it_v, inserted] = g_vis_cache.try_emplace( p.entity_id, vis_track{ true, 0ULL, now_ms } );
                        auto& vc = it_v->second;
                        vc.last_seen_ms = now_ms;
                        if ( ray_budget > 0 && ( vc.last_ray_ms == 0 || ( now_ms - vc.last_ray_ms ) > 240 ) ) {
                            vc.visible = check_line_of_sight( next_cam.pos, p.head_pos );
                            vc.last_ray_ms = now_ms;
                            --ray_budget;
                        }
                        p.is_visible = vc.visible;
                    }
                    next_players.push_back( std::move( p ) );
                }
            }
        }

        // Prune stale per-entity caches periodically (entries unseen > 10s)
        if ( ( now_ms - g_last_prune_ms ) > 5000 ) {
            g_last_prune_ms = now_ms;
            for ( auto it = g_bone_cache.begin( ); it != g_bone_cache.end( ); ) {
                if ( now_ms > it->second.last_seen_ms && ( now_ms - it->second.last_seen_ms ) > 10000 )
                    it = g_bone_cache.erase( it );
                else
                    ++it;
            }
            for ( auto it = g_vel_cache.begin( ); it != g_vel_cache.end( ); ) {
                if ( now_ms > it->second.last_ms && ( now_ms - it->second.last_ms ) > 10000 )
                    it = g_vel_cache.erase( it );
                else
                    ++it;
            }
            for ( auto it = g_vis_cache.begin( ); it != g_vis_cache.end( ); ) {
                if ( now_ms > it->second.last_seen_ms && ( now_ms - it->second.last_seen_ms ) > 10000 )
                    it = g_vis_cache.erase( it );
                else
                    ++it;
            }
        }

        // 6. Refresh World / Loot / Vehicles / Doors / Safes / Cameras every 500ms
        if ( next_h.in_battle && ( now_ms - g_last_world_scan_ms ) > 500 ) {
            g_last_world_scan_ms = now_ms;
            world_refreshed = true;
            g_cached_world.clear( );

            auto add_world_dict = [&]( void* dict, world_kind k, const char* def_label,
                                       std::int32_t pos_ptr_off, std::int32_t state_off = -1 ) {
                std::vector<void*> objs;
                if ( !il2::read_cs_dict_ptrs( dict, objs ) ) return;
                for ( void* o : objs ) {
                    world_snap w{};
                    w.obj_ptr = o;
                    w.id = reinterpret_cast< std::uintptr_t >( o );
                    w.kind = k;
                    w.label = def_label;
                    if ( pos_ptr_off >= 0 ) {
                        void* pm = il2::read_field<void*>( o, pos_ptr_off, nullptr );
                        if ( !read_pos_model( pm, w.pos ) ) continue;
                    }
                    const float dx = w.pos.x - next_cam.pos.x;
                    const float dy = w.pos.y - next_cam.pos.y;
                    const float dz = w.pos.z - next_cam.pos.z;
                    w.dist = std::sqrt( dx * dx + dy * dy + dz * dz );
                    if ( w.dist > g_cfg.world_max_dist ) continue;

                    if ( state_off >= 0 ) {
                        w.empty = il2::read_field<std::uint8_t>( o, state_off, 0 ) != 0;
                    }
                    g_cached_world.push_back( std::move( w ) );
                }
            };

            if ( il2::safe_ptr( next_h.world_entities_model ) ) {
                void* wem = next_h.world_entities_model;

                // Field offsets resolved by name on each element's own class (layouts verified in robrun_dump.txt);
                // the fallback numbers are the offsets observed there.
                static std::unordered_map<std::string, std::int32_t> s_off_cache;
                auto off_of = [&]( void* obj, const char* fname, std::int32_t fb ) -> std::int32_t {
                    auto* k = il2::safe_get_class( obj );
                    if ( !k ) return fb;
                    std::string key = std::to_string( reinterpret_cast<std::uintptr_t>( k ) ) + fname;
                    if ( auto it = s_off_cache.find( key ); it != s_off_cache.end( ) ) return it->second;
                    std::int32_t o = il2::get_field_offset( k, fname );
                    if ( o < 0 ) o = fb;
                    s_off_cache[ key ] = o;
                    return o;
                };
                auto fld = [&]( void* obj, const char* fname, std::int32_t fb ) -> void* {
                    return il2::safe_ptr( obj ) ? il2::read_field<void*>( obj, off_of( obj, fname, fb ), nullptr ) : nullptr;
                };
                auto vec_at = [&]( void* obj, const char* fname, std::int32_t fb, il2::vec3& out ) -> bool {
                    if ( !il2::safe_ptr( obj ) ) return false;
                    out = il2::read_field<il2::vec3>( obj, off_of( obj, fname, fb ), il2::vec3{} );
                    return std::isfinite( out.x ) && std::isfinite( out.y ) && std::isfinite( out.z ) &&
                           ( std::fabs( out.x ) > 1e-3f || std::fabs( out.z ) > 1e-3f ) &&
                           std::fabs( out.x ) < 25000.0f && std::fabs( out.y ) < 5000.0f && std::fabs( out.z ) < 25000.0f;
                };
                // PrimitiveModel<bool> / BoolData both expose get_Value()
                auto prim_bool = [&]( void* pm ) -> bool { return read_prop<std::uint8_t>( pm, 0 ) != 0; };
                auto desc_label = [&]( void* desc, const char* def ) -> std::string {
                    const std::string id = role_desc_id( desc );
                    return id.empty( ) ? std::string( def ) : pretty_item_id( id );
                };
                auto push_world = [&]( void* o, world_kind k, const il2::vec3& pos, std::string label, bool empty,
                                       rarity_tier rar = rarity_tier::white ) {
                    world_snap w{};
                    w.rarity = rar;
                    w.obj_ptr = o;
                    w.id = reinterpret_cast< std::uintptr_t >( o );
                    w.kind = k;
                    w.pos = pos;
                    w.label = std::move( label );
                    w.empty = empty;
                    const float dx = w.pos.x - next_cam.pos.x;
                    const float dy = w.pos.y - next_cam.pos.y;
                    const float dz = w.pos.z - next_cam.pos.z;
                    w.dist = std::sqrt( dx * dx + dy * dy + dz * dz );
                    if ( w.dist <= g_cfg.world_max_dist ) g_cached_world.push_back( std::move( w ) );
                };
                auto wem_dict = [&]( const char* fname, std::int32_t fb ) {
                    std::vector<void*> v;
                    const std::int32_t o = ( fb >= 0 ) ? fb : off_of( wem, fname, -1 );
                    if ( o >= 0 ) il2::read_cs_dict_ptrs( il2::read_field<void*>( wem, o, nullptr ), v );
                    return v;
                };

                // Containers: <PositionModel>@0x28 (PositionModel X/Y/Z), <IsEmpty>@0x38 PrimitiveModel<bool>, <Description>@0x18
                for ( void* o : wem_dict( "_containers", s_off.wem_containers ) ) {
                    il2::vec3 pos{};
                    if ( !read_pos_model( fld( o, "<PositionModel>k__BackingField", 0x28 ), pos ) ) continue;
                    push_world( o, world_kind::safe_container, pos,
                                desc_label( fld( o, "<Description>k__BackingField", 0x18 ), "Container" ),
                                prim_bool( fld( o, "<IsEmpty>k__BackingField", 0x38 ) ) );
                }
                // Doors: <Position>@0x38 InteractPositionModel X/Y/Z
                for ( void* o : wem_dict( "_doors", s_off.wem_doors ) ) {
                    il2::vec3 pos{};
                    if ( read_pos_model( fld( o, "<Position>k__BackingField", 0x38 ), pos ) )
                        push_world( o, world_kind::door, pos, "Door", false );
                }
                // Cars / helicopters: <Transform> VehicleTransformModel -> _centerOfMassPosition (Vector3 inline)
                auto add_vehicles = [&]( const char* fname, std::int32_t fb_off, world_kind k, const char* def ) {
                    for ( void* o : wem_dict( fname, fb_off ) ) {
                        il2::vec3 pos{};
                        if ( !vec_at( fld( o, "<Transform>k__BackingField", 0xC0 ), "_centerOfMassPosition", 0x38, pos ) ) continue;
                        push_world( o, k, pos, desc_label( fld( o, "<Description>k__BackingField", 0x78 ), def ), false );
                    }
                };
                add_vehicles( "_cars", s_off.wem_cars, world_kind::vehicle_car, "Car" );
                add_vehicles( "_helicopters", s_off.wem_helis, world_kind::vehicle_heli, "Heli" );
                // Random loot: <Description>@0x20 -> <Position>@0x24; _isTaken@0x10; _item@0x18 -> LootObjectItemDescription
                for ( void* o : wem_dict( "_randomLootObjects", s_off.wem_rand_loot ) ) {
                    void* desc = fld( o, "<Description>k__BackingField", 0x20 );
                    il2::vec3 pos{};
                    if ( !vec_at( desc, "<Position>k__BackingField", 0x24, pos ) ) continue;
                    void* item = unwrap_to_description( fld( o, "_item", 0x18 ) );
                    const bool taken = prim_bool( fld( o, "_isTaken", 0x10 ) );
                    push_world( o, world_kind::ground_loot, pos, desc_label( item ? item : desc, "Loot" ), taken || !item,
                                loot_item_rarity( item ) );
                }
                // Static loot: <Description>@0x18 -> <Position>@0x30; _isTaken@0x10
                for ( void* o : wem_dict( "_staticLootObjects", s_off.wem_static_loot ) ) {
                    void* desc = fld( o, "<Description>k__BackingField", 0x18 );
                    il2::vec3 pos{};
                    if ( !vec_at( desc, "<Position>k__BackingField", 0x30, pos ) ) continue;
                    // StaticLootObjectDescription.<LootObjectItemDescriptionFunc>@0x28 -> LootObjectItemDescription
                    void* sitem = invoke_func0( fld( desc, "<LootObjectItemDescriptionFunc>k__BackingField", 0x28 ) );
                    if ( !cls_named( sitem, "LootObjectItemDescription" ) ) sitem = nullptr;
                    push_world( o, world_kind::ground_loot, pos, desc_label( sitem ? sitem : desc, "Loot" ),
                                prim_bool( fld( o, "_isTaken", 0x10 ) ), loot_item_rarity( sitem ) );
                }
                // Loot nodes: <Description>@0x10 -> <Position>@0x38; <IsEmptyModel>@0x30
                for ( void* o : wem_dict( "_lootNodes", s_off.wem_loot_nodes ) ) {
                    void* desc = fld( o, "<Description>k__BackingField", 0x10 );
                    il2::vec3 pos{};
                    if ( !vec_at( desc, "<Position>k__BackingField", 0x38, pos ) ) continue;
                    push_world( o, world_kind::ground_loot, pos, desc_label( desc, "Loot Node" ),
                                prim_bool( fld( o, "<IsEmptyModel>k__BackingField", 0x30 ) ) );
                }
                // Building cargo: <Description>@0x18 -> <Position>@0x24; _data@0x10 -> CargoDescription (null = nothing there)
                for ( void* o : wem_dict( "_buildingCargos", -1 ) ) {
                    void* desc = fld( o, "<Description>k__BackingField", 0x18 );
                    il2::vec3 pos{};
                    if ( !vec_at( desc, "<Position>k__BackingField", 0x24, pos ) ) continue;
                    void* cargo = unwrap_to_description( fld( o, "_data", 0x10 ) );
                    push_world( o, world_kind::cargo, pos, desc_label( cargo, "Cargo" ), !cargo );
                }

                // Not observed populated in the dump (count 0), so their layouts are unverified; kept as before
                add_world_dict( il2::read_field<void*>( wem, s_off.wem_loots, nullptr ), world_kind::ground_loot, "Loot", 0x28 );
                add_world_dict( il2::read_field<void*>( wem, s_off.wem_cash, nullptr ), world_kind::cash, "Cash", 0x18 );
                add_world_dict( il2::read_field<void*>( wem, s_off.wem_cargos, nullptr ), world_kind::cargo, "Cargo", 0x28 );
                add_world_dict( il2::read_field<void*>( wem, s_off.wem_trunks, nullptr ), world_kind::vehicle_trunk, "Trunk", 0x20 );
                add_world_dict( il2::read_field<void*>( wem, s_off.wem_veh_loots, nullptr ), world_kind::vehicle_trunk, "VehLoot", 0x28 );
                add_world_dict( il2::read_field<void*>( wem, s_off.wem_safe_doors, nullptr ), world_kind::safe_container, "Safe", 0x28 );
            }
            if ( il2::safe_ptr( next_h.location_screen_view ) ) {
                auto add_monobehaviour_arr = [&]( std::int32_t fld_off, world_kind k, const char* lbl ) {
                    if ( fld_off < 0 ) return;
                    void* arr = il2::read_field<void*>( next_h.location_screen_view, fld_off, nullptr );
                    std::vector<void*> items;
                    if ( !il2::read_cs_array_ptrs( arr, items ) ) return;
                    for ( void* obj : items ) {
                        if ( !unity_obj_alive( obj ) ) continue;
                        if ( void* xf = unity_component_get_transform( obj ) ) {
                            world_snap w{};
                            w.obj_ptr = obj;
                            w.id = reinterpret_cast< std::uintptr_t >( obj );
                            w.kind = k;
                            std::string oname = unity_object_get_name( obj );
                            w.label = oname.empty( ) ? lbl : oname;
                            if ( unity_transform_get_pos( xf, w.pos ) ) {
                                const float dx = w.pos.x - next_cam.pos.x;
                                const float dy = w.pos.y - next_cam.pos.y;
                                const float dz = w.pos.z - next_cam.pos.z;
                                w.dist = std::sqrt( dx * dx + dy * dy + dz * dz );
                                if ( w.dist <= g_cfg.world_max_dist )
                                    g_cached_world.push_back( std::move( w ) );
                            }
                        }
                    }
                };
                add_monobehaviour_arr( s_off.lsv_cameras, world_kind::security_camera, "Camera" );
                add_monobehaviour_arr( s_off.lsv_barter_traders, world_kind::trader, "Fence" );
                add_monobehaviour_arr( s_off.lsv_hub_traders, world_kind::trader, "Trader" );
                add_monobehaviour_arr( s_off.lsv_cargo_sellers, world_kind::trader, "Buyer" );
                if ( s_off.lsv_buyer >= 0 ) {
                    if ( void* buyer = il2::read_field<void*>( next_h.location_screen_view, s_off.lsv_buyer, nullptr );
                         unity_obj_alive( buyer ) ) {
                        if ( void* xf = unity_component_get_transform( buyer ) ) {
                            world_snap w{};
                            w.obj_ptr = buyer;
                            w.id = reinterpret_cast< std::uintptr_t >( buyer );
                            w.kind = world_kind::trader;
                            w.label = "Buyer";
                            if ( unity_transform_get_pos( xf, w.pos ) ) {
                                const float dx = w.pos.x - next_cam.pos.x;
                                const float dy = w.pos.y - next_cam.pos.y;
                                const float dz = w.pos.z - next_cam.pos.z;
                                w.dist = std::sqrt( dx * dx + dy * dy + dz * dz );
                                if ( w.dist <= g_cfg.world_max_dist )
                                    g_cached_world.push_back( std::move( w ) );
                            }
                        }
                    }
                }
            }
        }

        // Publish updated snapshot with minimal lock duration so Present never stalls on IL2CPP work
        sdk_lock( );
        g_sdk.h = next_h;
        g_sdk.cam = next_cam;
        g_sdk.players = std::move( next_players );
        g_sdk.local = std::move( next_local );
        g_sdk.has_local = next_has_local;
        if ( world_refreshed )
            g_sdk.world = g_cached_world;
        sdk_unlock( );
    }
}

