// robrun_internal/features/world_cosmetics.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "world_cosmetics.hpp"
#include "../core/config.hpp"
#include "../core/dx11_hook.hpp"
#include "../core/obf_str.hpp"
#include "../game/robrun_sdk.hpp"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace rr {
    namespace {
        struct win_file_reader {
            HANDLE h = INVALID_HANDLE_VALUE;
            explicit win_file_reader( const std::wstring& path ) {
                h = CreateFileW( path.c_str( ), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr );
            }
            ~win_file_reader( ) {
                if ( h != INVALID_HANDLE_VALUE ) CloseHandle( h );
            }
            win_file_reader( const win_file_reader& ) = delete;
            win_file_reader& operator=( const win_file_reader& ) = delete;
            bool valid( ) const { return h != INVALID_HANDLE_VALUE; }
            bool read( void* dst, std::size_t n ) const {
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
            LONGLONG tell( ) const {
                LARGE_INTEGER zero{}, cur{};
                return SetFilePointerEx( h, zero, &cur, FILE_CURRENT ) ? cur.QuadPart : 0;
            }
            bool seek( LONGLONG off ) const {
                LARGE_INTEGER dst{};
                dst.QuadPart = off;
                return SetFilePointerEx( h, dst, nullptr, FILE_BEGIN ) != FALSE;
            }
        };

        std::vector<pak_model_entry> g_paks;
        std::mutex g_pak_list_mtx;
        ID3D11Device* g_dx_dev = nullptr;
        std::atomic<bool> g_pak_rescan_dirty{ false };
        std::atomic<bool> g_cosmetics_dirty{ false };
        char g_pak_status_buf[ 160 ] = "Idle";
        char g_pak_build_diag[ 200 ] = "";

        // Cached SkySettings/RenderSettings snapshot for clean Original/restore
        struct sky_backup {
            void* sky_obj = nullptr;
            bool captured = false;
            float skybox_rot = 0.0f;
            float ambient_int = 1.0f;
            il2::color_t skybox_col{};
            il2::color_t amb_sky{}, amb_eq{}, amb_gnd{};
            bool enable_fog = true;
            il2::color_t fog_col{};
            float fog_density = 0.01f;
            float main_light_int = 1.0f;
            il2::color_t main_light_col{};
            int main_light_shadows = 2;
            il2::quat light_rot{ 0.0f, 0.0f, 0.0f, 1.0f };
            bool has_light_rot = false;
        } g_sky_bk;

        // Original description objects held by the local CustomizationData holders, restored on "Default".
        struct cust_backup {
            bool captured = false;
            void* body = nullptr;
            void* fbody = nullptr;
            void* mask = nullptr;
            void* fmask = nullptr;
            void* bag = nullptr;
            void* fbag = nullptr;
            bool show_mask = true;
            bool skin_captured = false;
            void* weapon_skin = nullptr;
        } g_cust_bk;

        // Camera FOV / Stretch / Scale / Freecam state
        bool g_fov_was_on = false;
        float g_orig_fov = 60.0f;
        int g_last_stretch_mode = 0;
        float g_last_stretch_custom = 0.0f;
        void* g_last_stretch_cam = nullptr;

        float g_last_char_scale = 1.0f;
        void* g_last_scale_view = nullptr;
        void* g_last_cos_local_model = nullptr;

        bool g_freecam_was_on = false;
        il2::vec3 g_freecam_pos{};
        il2::vec3 g_freecam_orig_pos{};

        // Fast-loot interaction tracking
        std::uint64_t g_last_prolonged_id = 0;
        float g_last_prolonged_end = 0.0f;

        // Dynamic field offsets cache for Atmosphere / Cosmetics / FastLoot
        struct wc_offs {
            bool inited = false;
            std::int32_t sky_settings = -1;
            std::int32_t sky_main_light = -1;
            std::int32_t sky_light_xf = -1;

            std::int32_t ss_enable_sky = -1;
            std::int32_t ss_rot = -1;
            std::int32_t ss_color = -1;
            std::int32_t ss_amb_int = -1;
            std::int32_t ss_amb_sky = -1;
            std::int32_t ss_amb_eq = -1;
            std::int32_t ss_amb_gnd = -1;
            std::int32_t ss_enable_fog = -1;
            std::int32_t ss_fog_col = -1;

            std::int32_t cust_data = -1;

            std::int32_t bcm_data = -1;
            std::int32_t bcm_cust_ver = -1;
            std::int32_t bcm_weapon_skin = -1;
            std::int32_t bcd_common = -1;
            std::int32_t cc_cust_data = -1;
            std::int32_t cc_prolonged_id = -1;
            std::int32_t cc_prolonged_end = -1;
            std::int32_t cc_weapon_skin = -1;
            const il2::MethodInfo* cust_ver_inc = nullptr;
            bool was_atmo_active = false;

            // Unity API methods
            const il2::MethodInfo* rs_set_fog = nullptr;
            const il2::MethodInfo* rs_set_fog_col = nullptr;
            const il2::MethodInfo* rs_get_fog_den = nullptr;
            const il2::MethodInfo* rs_set_fog_den = nullptr;
            const il2::MethodInfo* rs_set_amb_light = nullptr;
            const il2::MethodInfo* rs_set_amb_int = nullptr;
            const il2::MethodInfo* rs_set_amb_sky = nullptr;
            const il2::MethodInfo* light_set_col = nullptr;
            const il2::MethodInfo* light_get_col = nullptr;
            const il2::MethodInfo* light_set_int = nullptr;
            const il2::MethodInfo* light_get_int = nullptr;
            const il2::MethodInfo* light_set_shadows = nullptr;
            const il2::MethodInfo* light_get_shadows = nullptr;
            const il2::MethodInfo* cam_get_fov = nullptr;
            const il2::MethodInfo* cam_set_fov = nullptr;
            const il2::MethodInfo* cam_set_aspect = nullptr;
            const il2::MethodInfo* cam_reset_aspect = nullptr;
            const il2::MethodInfo* sky_update_skybox = nullptr;
            const il2::MethodInfo* sky_update_fog = nullptr;
            const il2::MethodInfo* sky_update_amb = nullptr;
            void* last_atmo_ss = nullptr;
            std::uint64_t last_atmo_hash = 0;
            std::uint64_t last_anim_atmo_ms = 0;
            float anim_sky_rot = 0.0f;

            // MKPK runtime mesh/texture creation methods (cached once)
            il2::Il2CppClass* cls_mesh = nullptr;
            il2::Il2CppClass* cls_tex2d = nullptr;
            il2::Il2CppClass* cls_go = nullptr;
            il2::Il2CppClass* cls_mf = nullptr;
            il2::Il2CppClass* cls_mr = nullptr;
            il2::Il2CppClass* cls_skinned_mr = nullptr;
            il2::Il2CppClass* cls_bone_weight = nullptr;
            il2::Il2CppClass* cls_mat4x4 = nullptr;
            il2::Il2CppClass* cls_mat = nullptr;
            il2::Il2CppClass* cls_shader = nullptr;
            il2::Il2CppClass* cls_imgconv = nullptr;
            il2::Il2CppClass* cls_vec3 = nullptr;
            il2::Il2CppClass* cls_vec2 = nullptr;
            il2::Il2CppClass* cls_int32 = nullptr;
            il2::Il2CppClass* cls_xf = nullptr;
            il2::Il2CppClass* cls_byte = nullptr;
            const il2::MethodInfo* mesh_ctor = nullptr;
            const il2::MethodInfo* mesh_set_verts = nullptr;
            const il2::MethodInfo* mesh_set_norms = nullptr;
            const il2::MethodInfo* mesh_set_uvs = nullptr;
            const il2::MethodInfo* mesh_set_tris = nullptr;
            const il2::MethodInfo* mesh_recalc_bounds = nullptr;
            const il2::MethodInfo* mesh_set_bone_weights = nullptr;
            const il2::MethodInfo* mesh_get_bindposes = nullptr;
            const il2::MethodInfo* mesh_set_bindposes = nullptr;
            const il2::MethodInfo* mf_set_mesh = nullptr;
            const il2::MethodInfo* smr_get_bones = nullptr;
            const il2::MethodInfo* smr_set_bones = nullptr;
            const il2::MethodInfo* smr_get_mesh = nullptr;
            const il2::MethodInfo* smr_set_mesh = nullptr;
            const il2::MethodInfo* smr_get_root = nullptr;
            const il2::MethodInfo* smr_set_root = nullptr;
            const il2::MethodInfo* smr_set_offscreen = nullptr;
            const il2::MethodInfo* sh_find = nullptr;
            const il2::MethodInfo* sh_prop_to_id = nullptr;
            const il2::MethodInfo* res_find_all = nullptr;
            const il2::MethodInfo* mat_ctor_shader = nullptr;
            const il2::MethodInfo* mat_ctor_mat = nullptr;
            const il2::MethodInfo* mat_set_tex = nullptr;
            const il2::MethodInfo* mat_get_tex = nullptr;
            const il2::MethodInfo* mat_set_main_tex = nullptr;
            const il2::MethodInfo* mat_get_main_tex = nullptr;
            const il2::MethodInfo* mat_get_shader = nullptr;
            const il2::MethodInfo* mat_set_color = nullptr;
            const il2::MethodInfo* mat_set_color_id = nullptr;
            const il2::MethodInfo* mat_set_float_id = nullptr;
            const il2::MethodInfo* mat_get_render_queue = nullptr;
            const il2::MethodInfo* mat_set_render_queue = nullptr;
            const il2::MethodInfo* mat_enable_kw = nullptr;
            const il2::MethodInfo* mat_disable_kw = nullptr;
            int pid_base_col = -1;
            int pid_col = -1;
            int pid_spec_col = -1;
            int pid_metallic = -1;
            int pid_smoothness = -1;
            int pid_smooth_chan = -1;
            int pid_glossiness = -1;
            int pid_gloss_scale = -1;
            int pid_roughness = -1;
            int pid_spec_hl = -1;
            int pid_env_refl = -1;
            int pid_surface = -1;
            int pid_blend = -1;
            int pid_alpha_clip = -1;
            int pid_zwrite = -1;
            int pid_ztest = -1;
            int pid_cull = -1;
            const il2::MethodInfo* tex_ctor = nullptr;
            const il2::MethodInfo* img_load = nullptr;
            const il2::MethodInfo* go_ctor = nullptr;
            const il2::MethodInfo* go_add_comp = nullptr;
            const il2::MethodInfo* go_get_xf = nullptr;
            const il2::MethodInfo* obj_destroy = nullptr;
            const il2::MethodInfo* obj_set_hide_flags = nullptr;
            const il2::MethodInfo* rend_get_mat = nullptr;
            const il2::MethodInfo* rend_set_mat = nullptr;
            const il2::MethodInfo* rend_get_enabled = nullptr;
            const il2::MethodInfo* rend_set_enabled = nullptr;
            const il2::MethodInfo* rend_get_shadow = nullptr;
            const il2::MethodInfo* rend_set_shadow = nullptr;
            const il2::MethodInfo* rend_get_rlm = nullptr;
            const il2::MethodInfo* rend_set_rlm = nullptr;
            const il2::MethodInfo* comp_get_go = nullptr;
            const il2::MethodInfo* go_get_layer = nullptr;
            const il2::MethodInfo* go_set_layer = nullptr;
            const il2::MethodInfo* xf_set_parent = nullptr;
            const il2::MethodInfo* xf_get_w2l = nullptr;
            const il2::MethodInfo* xf_get_l2w = nullptr;
            const il2::MethodInfo* xf_set_local_pos = nullptr;
            const il2::MethodInfo* xf_set_local_rot = nullptr;
        } s_w;

        // Built once on the Unity main thread, then published via g_catalogs_ready and never mutated.
        std::vector<cosmetic_item> g_cos_items[ static_cast<int>( cosmetic_slot::count ) ];
        std::vector<ID3D11ShaderResourceView*> g_cos_srvs;
        std::atomic<bool> g_catalogs_ready{ false };
        std::atomic<bool> g_catalogs_requested{ false }; // set by the menu; nothing is read at inject
        std::uint64_t g_catalog_retry_ms = 0;

        constexpr int k_field_static = 0x10;
        constexpr int k_field_literal = 0x40;

        // Declared type name of a field, e.g. "Models.Foo.CharacterBodyDescription". Fields are only ever
        // dereferenced when this name says they hold a plain object reference of a type we expect.
        const char* field_type_name( il2::FieldInfo* f ) {
            const auto* t = il2::g_api.field_get_type( f );
            return ( t && il2::g_api.type_get_name ) ? il2::g_api.type_get_name( t ) : nullptr;
        }

        bool is_plain_ref_name( const char* tn ) {
            return tn && !std::strpbrk( tn, "[]<>`" ) && std::strncmp( tn, "System.", 7 ) != 0;
        }

        const char* il2_class_name( void* obj ) {
            auto* c = il2::safe_get_class( obj );
            return ( c && il2::g_api.class_get_name ) ? il2::g_api.class_get_name( c ) : nullptr;
        }

        bool ends_with( const char* s, const char* suffix ) {
            if ( !s ) return false;
            const std::size_t n = std::strlen( s ), m = std::strlen( suffix );
            return n >= m && std::strcmp( s + n - m, suffix ) == 0;
        }

        void* static_field_obj( il2::Il2CppClass* k, il2::FieldInfo* f ) {
            if ( !il2::g_api.field_static_get_value ) return nullptr;
            if ( il2::g_api.runtime_class_init ) il2::g_api.runtime_class_init( k );
            void* v = nullptr;
            il2::g_api.field_static_get_value( f, &v );
            return v;
        }

        // A description container either holds its items in static fields, or is itself a singleton
        // reachable through a static field of its own type (checked by declared type name only).
        void* find_container_instance( il2::Il2CppClass* k, const char* full_name ) {
            void* iter = nullptr;
            while ( auto* f = il2::g_api.class_get_fields( k, &iter ) ) {
                const int fl = il2::g_api.field_get_flags( f );
                if ( !( fl & k_field_static ) || ( fl & k_field_literal ) ) continue;
                const char* tn = field_type_name( f );
                if ( !tn || std::strcmp( tn, full_name ) != 0 ) continue;
                void* v = static_field_obj( k, f );
                if ( il2::safe_get_class( v ) == k ) return v;
            }
            return nullptr;
        }

        int enum_item_index( void* desc ) {
            static std::int32_t off = -2;
            if ( off == -2 ) {
                auto* ec = il2::find_class( "Framework.Replication.EnumItem", "EnumItem" );
                off = ec ? il2::get_field_offset( ec, "<Index>k__BackingField" ) : -1;
                if ( off < 0 ) off = 0x18;
            }
            return il2::read_field<std::int32_t>( desc, off, -1 );
        }

        // Icons live in the Skin Center view layer, not on the item descriptions:
        //   <Slot>ViewDescriptions (ScriptableObject).get_List() -> item views
        //   view.GetIconBySexData(CharacterSexDescription.Male) -> LoadedContent<Sprite> (Addressables)
        // Contents load asynchronously, so each item gets a job that is polled until its sprite is ready.
        struct icon_job {
            int slot;
            std::size_t item;
            void* content; // LoadedContent<Sprite>; nullptr once finished
            bool load_requested;
            std::uint64_t requested_ms;
        };
        std::vector<icon_job> g_icon_jobs;
        std::vector<std::string> g_cos_ids[ static_cast<int>( cosmetic_slot::count ) ]; // raw item Id, aligned with g_cos_items
        std::vector<void*> g_cos_descs[ static_cast<int>( cosmetic_slot::count ) ];    // item description object, aligned too
        // Skin Center view per item (lives in a loaded ScriptableObject list), used to load the item's 3D content in matches.
        std::vector<void*> g_cos_views[ static_cast<int>( cosmetic_slot::count ) ];
        struct view_ref { void* content; void* view; };
        std::unordered_map<void*, ID3D11ShaderResourceView*> g_srv_by_tex;
        std::uint64_t g_icon_poll_ms = 0;

        std::vector<void*> find_objects_of_type( il2::Il2CppClass* k ) {
            static const il2::MethodInfo* m_find = nullptr;
            if ( !m_find ) {
                if ( auto* rc = il2::find_class( "UnityEngine", "Resources" ) )
                    m_find = il2::find_method_with_param_type( rc, "FindObjectsOfTypeAll", 1, 0, "System.Type" );
            }
            std::vector<void*> out;
            void* type_obj = il2::get_system_type( k );
            if ( !m_find || !type_obj ) return out;
            void* a[ 1 ] = { type_obj };
            il2::read_cs_array_ptrs( il2::invoke_safe( m_find, nullptr, a ), out );
            return out;
        }

        // Maps view Id ("body_2_type_1_paint_1") -> its icon LoadedContent<Sprite>, for one view collection class.
        void collect_icon_contents( const char* ns, const char* cls, void* sex, std::unordered_map<std::string, view_ref>& out ) {
            auto* k = il2::find_class( ns, cls );
            if ( !k ) return;
            for ( void* so : find_objects_of_type( k ) ) {
                auto* so_cls = il2::safe_get_class( so );
                if ( !so_cls ) continue;
                std::vector<void*> views;
                if ( !il2::read_cs_list( il2::invoke_safe( il2::find_method( so_cls, "get_List", 0 ), so ), views ) ) continue;
                for ( void* v : views ) {
                    auto* vc = il2::safe_get_class( v );
                    if ( !vc ) continue;
                    const auto* m_icon = il2::find_method( vc, "GetIconBySexData", 1 );
                    if ( !m_icon )
                        m_icon = il2::find_method( vc, "Game.Global.SkinCenter.ViewDescriptions.Base.ISkinCenterCellViewDescription.GetIconBySexData", 1 );
                    const auto* m_id = il2::find_method( vc, "get_Id", 0 );
                    if ( !m_icon || !m_id ) continue;
                    std::string id = il2::read_cs_string( il2::invoke_safe( m_id, v ) );
                    if ( id.empty( ) || out.contains( id ) ) continue;
                    void* a[ 1 ] = { sex };
                    void* content = il2::invoke_safe( m_icon, v, a );
                    if ( il2::safe_get_class( content ) ) out.emplace( std::move( id ), view_ref{ content, v } );
                }
            }
        }

        DXGI_FORMAT typeless_to_unorm( DXGI_FORMAT f ) {
            switch ( f ) {
            case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
            case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
            case DXGI_FORMAT_BC1_TYPELESS:      return DXGI_FORMAT_BC1_UNORM;
            case DXGI_FORMAT_BC2_TYPELESS:      return DXGI_FORMAT_BC2_UNORM;
            case DXGI_FORMAT_BC3_TYPELESS:      return DXGI_FORMAT_BC3_UNORM;
            case DXGI_FORMAT_BC7_TYPELESS:      return DXGI_FORMAT_BC7_UNORM;
            default:                            return DXGI_FORMAT_UNKNOWN;
            }
        }

        // Sprite -> (shared) SRV on its texture + UV rect. Many sprites share one atlas texture.
        // Texture.GetNativeTexturePtr is stripped from this build, so call the engine icall behind it.
        // Newer Unity bindings take the native object (UnityEngine.Object.m_CachedPtr @0x10), older ones the managed object.
        void* texture_native_ptr( void* tex_obj, const il2::MethodInfo* m_managed ) {
            if ( m_managed ) {
                if ( auto* boxed = il2::invoke_safe( m_managed, tex_obj ) )
                    return *static_cast<void**>( il2::g_api.object_unbox( boxed ) );
                return nullptr;
            }
            using native_fn = void* ( * )( void* );
            static native_fn inj = nullptr, old = nullptr;
            static bool resolved = false;
            if ( !resolved ) {
                resolved = true;
                inj = reinterpret_cast<native_fn>( il2::resolve_icall_cached( "UnityEngine.Texture::GetNativeTexturePtr_Injected(System.IntPtr)" ) );
                if ( !inj ) inj = reinterpret_cast<native_fn>( il2::resolve_icall_cached( "UnityEngine.Texture::GetNativeTexturePtr_Injected" ) );
                if ( !inj ) old = reinterpret_cast<native_fn>( il2::resolve_icall_cached( "UnityEngine.Texture::GetNativeTexturePtr" ) );
            }
            if ( inj ) {
                void* self = il2::read_field<void*>( tex_obj, 0x10, nullptr );
                return il2::safe_ptr( self ) ? inj( self ) : nullptr;
            }
            return old ? old( tex_obj ) : nullptr;
        }

        // Returns nullptr on success, otherwise the step that failed (counted for the diag file).
        const char* attach_sprite_icon( void* sprite, cosmetic_item& it ) {
            auto& srv_by_tex = g_srv_by_tex;
            static const il2::MethodInfo* m_tex = nullptr;
            static const il2::MethodInfo* m_rect = nullptr;
            static const il2::MethodInfo* m_uv = nullptr;
            static const il2::MethodInfo* m_native = nullptr;
            if ( !m_tex ) {
                if ( auto* sc = il2::find_class( "UnityEngine", "Sprite" ) ) {
                    m_tex = il2::find_method( sc, "get_texture", 0 );
                    m_rect = il2::find_method( sc, "get_textureRect", 0 );
                    m_uv = il2::find_method( sc, "get_uv", 0 );
                }
                if ( auto* tc = il2::find_class( "UnityEngine", "Texture" ) )
                    m_native = il2::find_method( tc, "GetNativeTexturePtr", 0 );
            }
            if ( !m_tex ) return "sprite.get_texture missing";
            if ( !g_dx_dev ) return "no d3d device";
            if ( !il2::g_api.object_unbox ) return "object_unbox missing";

            void* tex_obj = il2::invoke_safe( m_tex, sprite );
            if ( !il2::safe_get_class( tex_obj ) ) return "sprite.texture null";
            void* native = texture_native_ptr( tex_obj, m_native );
            if ( !il2::safe_ptr( native ) ) return "native texture ptr unavailable";

            ID3D11Texture2D* t2 = nullptr;
            if ( FAILED( static_cast<IUnknown*>( native )->QueryInterface( __uuidof( ID3D11Texture2D ), reinterpret_cast<void**>( &t2 ) ) ) || !t2 )
                return "not a d3d11 texture2d";
            D3D11_TEXTURE2D_DESC td{};
            t2->GetDesc( &td );

            ID3D11ShaderResourceView* srv = nullptr;
            if ( auto f = srv_by_tex.find( native ); f != srv_by_tex.end( ) ) {
                srv = f->second;
            } else {
                if ( FAILED( g_dx_dev->CreateShaderResourceView( t2, nullptr, &srv ) ) ) {
                    srv = nullptr;
                    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
                    sd.Format = typeless_to_unorm( td.Format );
                    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                    sd.Texture2D.MipLevels = static_cast<UINT>( -1 );
                    if ( sd.Format == DXGI_FORMAT_UNKNOWN || FAILED( g_dx_dev->CreateShaderResourceView( t2, &sd, &srv ) ) )
                        srv = nullptr;
                }
                srv_by_tex[ native ] = srv;
                if ( srv ) g_cos_srvs.push_back( srv );
            }
            t2->Release( );
            if ( !srv ) return "srv create failed";
            if ( td.Width == 0 || td.Height == 0 ) return "empty texture";
            const float tw = static_cast<float>( td.Width ), th = static_cast<float>( td.Height );

            // Icons are packed into atlases, so the sprite's area on the atlas is needed (else the tile shows the
            // whole sheet). Sprite.uv works for tight-packed sprites, where textureRect throws.
            float u0 = 2.0f, v0 = 2.0f, u1 = -1.0f, v1 = -1.0f;
            if ( m_uv ) {
                void* arr = il2::invoke_safe( m_uv, sprite );
                const std::uint32_t n = ( il2::safe_get_class( arr ) && il2::g_api.array_length )
                    ? il2::g_api.array_length( static_cast<il2::Il2CppArray*>( arr ) ) : 0;
                const auto* uv = n ? reinterpret_cast<const float*>( static_cast<const std::uint8_t*>( arr ) + 0x20 ) : nullptr;
                for ( std::uint32_t i = 0; uv && i < n && i < 4096; ++i ) {
                    u0 = ( std::min )( u0, uv[ i * 2 ] );
                    u1 = ( std::max )( u1, uv[ i * 2 ] );
                    v0 = ( std::min )( v0, uv[ i * 2 + 1 ] );
                    v1 = ( std::max )( v1, uv[ i * 2 + 1 ] );
                }
            }
            if ( !( u1 > u0 && v1 > v0 ) && m_rect ) {
                if ( auto* boxed_rect = il2::invoke_safe( m_rect, sprite ) ) {
                    const float* r = static_cast<const float*>( il2::g_api.object_unbox( boxed_rect ) );
                    if ( r && r[ 2 ] > 0.0f && r[ 3 ] > 0.0f ) {
                        u0 = r[ 0 ] / tw; u1 = ( r[ 0 ] + r[ 2 ] ) / tw;
                        v0 = r[ 1 ] / th; v1 = ( r[ 1 ] + r[ 3 ] ) / th;
                    }
                }
            }
            if ( !( u1 > u0 && v1 > v0 ) ) return "no sprite area (uv/rect)";

            // Unity UVs are bottom-left based and Unity textures are stored bottom row first.
            it.uv0[ 0 ] = u0;
            it.uv0[ 1 ] = v1;
            it.uv1[ 0 ] = u1;
            it.uv1[ 1 ] = v0;
            it.aspect = ( ( u1 - u0 ) * tw ) / ( ( v1 - v0 ) * th );
            // The menu reads items from the render thread: publish the icon only after its UVs are written.
            std::atomic_ref<ID3D11ShaderResourceView*>( it.icon ).store( srv, std::memory_order_release );
            return nullptr;
        }

        void poll_icon_jobs( ) {
            if ( g_icon_jobs.empty( ) ) return;
            const std::uint64_t now = GetTickCount64( );
            if ( now < g_icon_poll_ms ) return;
            g_icon_poll_ms = now + 250;

            int load_budget = 48;   // async loads started per poll
            int attach_budget = 24; // sprite -> texture conversions per poll
            for ( auto& j : g_icon_jobs ) {
                auto* cc = il2::safe_get_class( j.content );
                if ( !cc ) { j.content = nullptr; continue; }
                const auto* m_loaded = il2::find_method( cc, "get_IsLoaded", 0 );
                const auto* m_value = il2::find_method( cc, "get_Value", 0 );
                const auto* m_load = il2::find_method( cc, "Load", 0 );
                if ( !m_loaded || !m_value ) { j.content = nullptr; continue; }

                auto* boxed = il2::invoke_safe( m_loaded, j.content );
                const bool loaded = boxed && *static_cast<const bool*>( il2::g_api.object_unbox( boxed ) );
                if ( !loaded ) {
                    // Same async Addressables load the Skin Center performs; the returned Task is not needed.
                    if ( !j.load_requested && m_load && load_budget > 0 ) {
                        il2::invoke_safe( m_load, j.content );
                        j.load_requested = true;
                        j.requested_ms = now;
                        --load_budget;
                    } else if ( j.load_requested && now - j.requested_ms > 30000 ) {
                        j.content = nullptr; // never loaded; keep the name tile
                    }
                    continue;
                }
                if ( attach_budget <= 0 ) continue;
                --attach_budget;
                void* spr = il2::invoke_safe( m_value, j.content );
                if ( il2::safe_get_class( spr ) ) attach_sprite_icon( spr, g_cos_items[ j.slot ][ j.item ] );
                j.content = nullptr;
            }
            std::erase_if( g_icon_jobs, []( const icon_job& j ) { return j.content == nullptr; } );
        }

        std::string pretty_field_name( const char* fn ) {
            std::string s = fn;
            if ( const auto p = s.find( ">k__BackingField" ); p != std::string::npos && s[ 0 ] == '<' )
                s = s.substr( 1, p - 1 );
            for ( char& c : s ) if ( c == '_' ) c = ' ';
            return s;
        }

        void build_catalog( const char* ns, const char* cls_name, std::vector<cosmetic_item>& out, std::vector<std::string>& ids,
                            std::vector<void*>& descs ) {
            out.clear( );
            ids.clear( );
            descs.clear( );
            auto* k = il2::find_class( ns, cls_name );
            if ( !k ) return;
            const std::string full_name = std::string( ns ) + "." + cls_name;
            void* inst = nullptr;
            bool inst_looked_up = false;
            void* iter = nullptr;
            while ( auto* f = il2::g_api.class_get_fields( k, &iter ) ) {
                const int fl = il2::g_api.field_get_flags( f );
                if ( fl & k_field_literal ) continue;
                const char* tn = field_type_name( f );
                if ( !is_plain_ref_name( tn ) || !ends_with( tn, "Description" ) ) continue;
                const char* fn = il2::g_api.field_get_name( f );
                if ( !fn || fn[ 0 ] == '_' ) continue;

                void* desc = nullptr;
                if ( fl & k_field_static ) {
                    desc = static_field_obj( k, f );
                } else {
                    if ( !inst_looked_up ) { inst = find_container_instance( k, full_name.c_str( ) ); inst_looked_up = true; }
                    if ( inst ) desc = il2::read_field<void*>( inst, static_cast<std::int32_t>( il2::g_api.field_get_offset( f ) ), nullptr );
                }
                if ( !ends_with( il2_class_name( desc ), "Description" ) ) continue;

                const int idx = enum_item_index( desc );
                if ( idx < 0 ) continue;
                if ( const auto hid = il2::get_field_offset( il2::safe_get_class( desc ), "<IsHidden>k__BackingField" );
                     hid >= 0 && il2::read_field<bool>( desc, hid, false ) ) continue;
                if ( std::any_of( out.begin( ), out.end( ), [&]( const cosmetic_item& e ) { return e.index == idx; } ) ) continue;

                cosmetic_item it{};
                // Identified.<Id> e.g. "body_2_type_1_paint_1" -> "Body 2 type 1 paint 1"
                std::string raw_id = il2::read_cs_string( il2::read_field<void*>( desc, 0x10, nullptr ) );
                it.name = raw_id.empty( ) ? pretty_field_name( fn ) : raw_id;
                for ( char& c : it.name ) if ( c == '_' ) c = ' ';
                if ( !it.name.empty( ) ) it.name[ 0 ] = static_cast<char>( std::toupper( static_cast<unsigned char>( it.name[ 0 ] ) ) );
                it.index = idx;
                out.push_back( std::move( it ) );
                ids.push_back( std::move( raw_id ) );
                descs.push_back( desc );
            }
        }

        std::atomic<bool> g_local_female{ false };

        void* sex_static( const char* getter ) {
            auto* sex_cls = il2::find_class( "Models.References.Character.Customizer", "CharacterSexDescription" );
            return sex_cls ? il2::invoke_safe( il2::find_method( sex_cls, getter, 0 ), nullptr ) : nullptr;
        }
        void* sex_male( ) { return sex_static( "get_Male" ); }
        void* sex_female( ) { return sex_static( "get_Female" ); }

        // Lobby customization (GameModel.SkinCenterModel.Customization) or the in-match one; both are CustomizationModel.
        void* local_customization_model( ) {
            if ( il2::safe_ptr( g_sdk.h.skin_center_model ) ) {
                void* cm = il2::read_field<void*>( g_sdk.h.skin_center_model, 0x10, nullptr );
                if ( il2::safe_get_class( cm ) ) return cm;
            }
            return il2::safe_get_class( g_sdk.local.customization_ptr ) ? g_sdk.local.customization_ptr : nullptr;
        }

        void update_local_sex( ) {
            void* cm = local_customization_model( );
            if ( !cm ) return;
            void* sex = il2::invoke_safe( il2::find_method( il2::safe_get_class( cm ), "get_Sex", 0 ), cm );
            void* female = sex_female( );
            if ( il2::safe_get_class( sex ) && il2::safe_get_class( female ) ) g_local_female.store( sex == female );
        }

        void try_build_catalogs( ) {
            if ( g_catalogs_ready.load( ) || !g_catalogs_requested.load( ) ) return;
            update_local_sex( );
            const std::uint64_t now = GetTickCount64( );
            if ( now < g_catalog_retry_ms ) return;
            g_catalog_retry_ms = now + 2000;
            if ( !il2::g_api.class_get_fields || !il2::g_api.field_get_flags || !il2::g_api.field_get_type ||
                 !il2::g_api.field_get_offset || !il2::g_api.field_get_name || !il2::g_api.class_get_parent ) return;

            constexpr int k_suit = static_cast<int>( cosmetic_slot::suit );
            constexpr int k_mask = static_cast<int>( cosmetic_slot::mask );
            constexpr int k_bag = static_cast<int>( cosmetic_slot::bag );
            constexpr int k_skin = static_cast<int>( cosmetic_slot::weapon_skin );
            constexpr int k_fsuit = static_cast<int>( cosmetic_slot::suit_female );
            constexpr int k_car = static_cast<int>( cosmetic_slot::car );
            constexpr const char* k_cust_ns = "Models.ReferencesProject.Descriptions.Character.Customization";
            build_catalog( k_cust_ns, "CharacterBodyDescriptions", g_cos_items[ k_suit ], g_cos_ids[ k_suit ], g_cos_descs[ k_suit ] );
            build_catalog( k_cust_ns, "CharacterFBodyDescriptions", g_cos_items[ k_fsuit ], g_cos_ids[ k_fsuit ], g_cos_descs[ k_fsuit ] );
            build_catalog( k_cust_ns, "CharacterMaskDescriptions", g_cos_items[ k_mask ], g_cos_ids[ k_mask ], g_cos_descs[ k_mask ] );
            build_catalog( k_cust_ns, "CharacterBagDescriptions", g_cos_items[ k_bag ], g_cos_ids[ k_bag ], g_cos_descs[ k_bag ] );
            build_catalog( "Models.ReferencesProject.Descriptions.Weapon", "WeaponSkinDescriptions", g_cos_items[ k_skin ], g_cos_ids[ k_skin ], g_cos_descs[ k_skin ] );
            build_catalog( "Models.ReferencesProject.Descriptions.Car", "CarDescriptions", g_cos_items[ k_car ], g_cos_ids[ k_car ], g_cos_descs[ k_car ] );

            const bool any = std::any_of( std::begin( g_cos_items ), std::end( g_cos_items ),
                                          []( const auto& v ) { return !v.empty( ); } );
            if ( any ) {
                for ( int s = 0; s < static_cast<int>( cosmetic_slot::count ); ++s )
                    g_cos_views[ s ].assign( g_cos_items[ s ].size( ), nullptr );
                // Icon handles from the Skin Center views; masks/bags use the icon matching the character's sex.
                const bool female = g_local_female.load( );
                void* sex = female ? sex_female( ) : sex_male( );
                if ( il2::safe_get_class( sex ) ) {
                    constexpr const char* k_view_ns = "Game.Global.SkinCenter.ViewDescriptions.Character";
                    std::unordered_map<std::string, view_ref> contents[ static_cast<int>( cosmetic_slot::count ) ];
                    collect_icon_contents( k_view_ns, "CharacterBodiesViewDescription", sex_male( ), contents[ k_suit ] );
                    collect_icon_contents( k_view_ns, "CharacterFBodiesViewDescription", sex_female( ), contents[ k_fsuit ] );
                    collect_icon_contents( k_view_ns, female ? "CharacterFMasksViewDescription" : "CharacterMasksViewDescription", sex, contents[ k_mask ] );
                    collect_icon_contents( k_view_ns, female ? "CharacterMasksViewDescription" : "CharacterFMasksViewDescription", sex, contents[ k_mask ] );
                    collect_icon_contents( k_view_ns, "CharacterBagsViewDescription", sex, contents[ k_bag ] );
                    collect_icon_contents( "Game.Global.SkinCenter.ViewDescriptions", "WeaponSkinViewDescriptions", sex, contents[ k_skin ] );
                    collect_icon_contents( "Game.Global.SkinCenter.ViewDescriptions", "CarSkinViewDescriptions", sex, contents[ k_car ] );
                    for ( int s = 0; s < static_cast<int>( cosmetic_slot::count ); ++s ) {
                        for ( std::size_t i = 0; i < g_cos_ids[ s ].size( ); ++i ) {
                            if ( auto f = contents[ s ].find( g_cos_ids[ s ][ i ] ); f != contents[ s ].end( ) )
                                {
                                g_icon_jobs.push_back( { s, i, f->second.content, false, 0 } );
                                g_cos_views[ s ][ i ] = f->second.view;
                            }
                        }
                    }
                }
                g_catalogs_ready.store( true );
                g_cosmetics_dirty.store( true ); // re-apply now that saved IDs can be validated
            }
        }

        // Only indices the game actually defines are ever written; anything else means "keep original".
        void* cosmetic_desc( cosmetic_slot slot, int idx ) {
            if ( idx < 0 || !g_catalogs_ready.load( ) ) return nullptr;
            if ( slot == cosmetic_slot::suit && g_local_female.load( ) ) slot = cosmetic_slot::suit_female;
            const int s = static_cast<int>( slot );
            for ( std::size_t i = 0; i < g_cos_items[ s ].size( ); ++i )
                if ( g_cos_items[ s ][ i ].index == idx ) return g_cos_descs[ s ][ i ];
            return nullptr;
        }

        bool cosmetic_valid( cosmetic_slot slot, int idx ) { return cosmetic_desc( slot, idx ) != nullptr; }

        void ensure_wc_init( ) {
            if ( !il2::g_api.object_new || !il2::g_api.domain_get ) return;

            try_build_catalogs( );
            poll_icon_jobs( );

            if ( s_w.inited ) return;
            auto FO = []( const char* ns, const char* cls, const char* fld ) {
                auto* k = il2::find_class( ns, cls );
                return k ? il2::get_field_offset( k, fld ) : -1;
            };
            s_w.sky_settings = FO( "Utils.SkySystem", "SkyController", "Settings" );
            s_w.sky_main_light = FO( "Utils.SkySystem", "SkyController", "MainLight" );
            s_w.sky_light_xf = FO( "Utils.SkySystem", "SkyController", "LightTransform" );

            s_w.ss_enable_sky = FO( "Utils.SkySystem", "SkySettings", "EnableSkybox" );
            s_w.ss_rot = FO( "Utils.SkySystem", "SkySettings", "SkyboxRotation" );
            s_w.ss_color = FO( "Utils.SkySystem", "SkySettings", "SkyboxColor" );
            s_w.ss_amb_int = FO( "Utils.SkySystem", "SkySettings", "AmbientIntensity" );
            s_w.ss_amb_sky = FO( "Utils.SkySystem", "SkySettings", "AmbientSkyColor" );
            s_w.ss_amb_eq = FO( "Utils.SkySystem", "SkySettings", "AmbientEquatorColor" );
            s_w.ss_amb_gnd = FO( "Utils.SkySystem", "SkySettings", "AmbientGroundColor" );
            s_w.ss_enable_fog = FO( "Utils.SkySystem", "SkySettings", "EnableFog" );
            s_w.ss_fog_col = FO( "Utils.SkySystem", "SkySettings", "FogColor" );

            s_w.cust_data = FO( "Models.Models.CustomizationModel", "CustomizationModel", "_customizationData" );
            if ( auto* cv_cls = il2::find_class( "Models.Models.CustomizationVersionModel", "CustomizationVersionModel" ) ) {
                s_w.cust_ver_inc = il2::find_method( cv_cls, "Inc", 0 );
            }
            s_w.bcm_data = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Data>k__BackingField" );
            s_w.bcm_cust_ver = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<CustomizationVersionModel>k__BackingField" );
            s_w.bcm_weapon_skin = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<CurrentWeaponSkin>k__BackingField" );
            s_w.bcd_common = FO( "Models.Data", "BattleCharacterData", "<CommonData>k__BackingField" );
            if ( s_w.bcd_common < 0 ) s_w.bcd_common = 0x20;
            s_w.cc_cust_data = FO( "Models.Data", "BattleCharacterCommonData", "<Customization>k__BackingField" );
            s_w.cc_prolonged_id = FO( "Models.Data", "BattleCharacterCommonData", "<ProlongedInteractionEntityId>k__BackingField" );
            s_w.cc_prolonged_end = FO( "Models.Data", "BattleCharacterCommonData", "<ProlongedInteractionEndTs>k__BackingField" );
            s_w.cc_weapon_skin = FO( "Models.Data", "BattleCharacterCommonData", "<CurrentWeaponSkin>k__BackingField" );

            if ( auto* k = il2::find_class( "UnityEngine", "RenderSettings" ) ) {
                s_w.rs_set_fog = il2::find_method( k, "set_fog", 1 );
                s_w.rs_set_fog_col = il2::find_method( k, "set_fogColor", 1 );
                s_w.rs_get_fog_den = il2::find_method( k, "get_fogDensity", 0 );
                s_w.rs_set_fog_den = il2::find_method( k, "set_fogDensity", 1 );
                s_w.rs_set_amb_light = il2::find_method( k, "set_ambientLight", 1 );
                s_w.rs_set_amb_int = il2::find_method( k, "set_ambientIntensity", 1 );
                s_w.rs_set_amb_sky = il2::find_method( k, "set_ambientSkyColor", 1 );
            }
            if ( auto* k = il2::find_class( "UnityEngine", "Light" ) ) {
                s_w.light_set_col = il2::find_method( k, "set_color", 1 );
                s_w.light_get_col = il2::find_method( k, "get_color", 0 );
                s_w.light_set_int = il2::find_method( k, "set_intensity", 1 );
                s_w.light_get_int = il2::find_method( k, "get_intensity", 0 );
                s_w.light_set_shadows = il2::find_method( k, "set_shadows", 1 );
                s_w.light_get_shadows = il2::find_method( k, "get_shadows", 0 );
            }
            if ( auto* k = il2::find_class( "UnityEngine", "Camera" ) ) {
                s_w.cam_get_fov = il2::find_method( k, "get_fieldOfView", 0 );
                s_w.cam_set_fov = il2::find_method( k, "set_fieldOfView", 1 );
                s_w.cam_set_aspect = il2::find_method( k, "set_aspect", 1 );
                s_w.cam_reset_aspect = il2::find_method( k, "ResetAspect", 0 );
            }
            if ( auto* k = il2::find_class( "Utils.SkySystem", "SkyController" ) ) {
                s_w.sky_update_skybox = il2::find_method( k, "UpdateSkybox", 0 );
                s_w.sky_update_fog = il2::find_method( k, "UpdateFog", 0 );
                s_w.sky_update_amb = il2::find_method( k, "UpdateAmbientLight", 0 );
            }

            s_w.cls_mesh = il2::find_class( "UnityEngine", "Mesh" );
            s_w.cls_tex2d = il2::find_class( "UnityEngine", "Texture2D" );
            s_w.cls_go = il2::find_class( "UnityEngine", "GameObject" );
            s_w.cls_mf = il2::find_class( "UnityEngine", "MeshFilter" );
            s_w.cls_mr = il2::find_class( "UnityEngine", "MeshRenderer" );
            s_w.cls_skinned_mr = il2::find_class( "UnityEngine", "SkinnedMeshRenderer" );
            s_w.cls_bone_weight = il2::find_class( "UnityEngine", "BoneWeight" );
            s_w.cls_mat4x4 = il2::find_class( "UnityEngine", "Matrix4x4" );
            s_w.cls_mat = il2::find_class( "UnityEngine", "Material" );
            s_w.cls_shader = il2::find_class( "UnityEngine", "Shader" );
            s_w.cls_imgconv = il2::find_class( "UnityEngine", "ImageConversion" );
            s_w.cls_vec3 = il2::find_class( "UnityEngine", "Vector3" );
            s_w.cls_vec2 = il2::find_class( "UnityEngine", "Vector2" );
            s_w.cls_int32 = il2::find_class( "System", "Int32" );
            s_w.cls_byte = il2::find_class( "System", "Byte" );
            s_w.cls_xf = il2::find_class( "UnityEngine", "Transform" );

            if ( s_w.cls_mesh ) {
                s_w.mesh_ctor = il2::find_method( s_w.cls_mesh, ".ctor", 0 );
                s_w.mesh_set_verts = il2::find_method( s_w.cls_mesh, "set_vertices", 1 );
                s_w.mesh_set_norms = il2::find_method( s_w.cls_mesh, "set_normals", 1 );
                s_w.mesh_set_uvs = il2::find_method( s_w.cls_mesh, "set_uv", 1 );
                s_w.mesh_set_tris = il2::find_method( s_w.cls_mesh, "set_triangles", 1 );
                s_w.mesh_recalc_bounds = il2::find_method( s_w.cls_mesh, "RecalculateBounds", 0 );
                s_w.mesh_set_bone_weights = il2::find_method( s_w.cls_mesh, "set_boneWeights", 1 );
                s_w.mesh_get_bindposes = il2::find_method( s_w.cls_mesh, "get_bindposes", 0 );
                s_w.mesh_set_bindposes = il2::find_method( s_w.cls_mesh, "set_bindposes", 1 );
            }
            if ( s_w.cls_mf ) {
                s_w.mf_set_mesh = il2::find_method( s_w.cls_mf, "set_sharedMesh", 1 );
            }
            if ( s_w.cls_skinned_mr ) {
                s_w.smr_get_bones = il2::find_method( s_w.cls_skinned_mr, "get_bones", 0 );
                s_w.smr_set_bones = il2::find_method( s_w.cls_skinned_mr, "set_bones", 1 );
                s_w.smr_get_mesh = il2::find_method( s_w.cls_skinned_mr, "get_sharedMesh", 0 );
                s_w.smr_set_mesh = il2::find_method( s_w.cls_skinned_mr, "set_sharedMesh", 1 );
                s_w.smr_get_root = il2::find_method( s_w.cls_skinned_mr, "get_rootBone", 0 );
                s_w.smr_set_root = il2::find_method( s_w.cls_skinned_mr, "set_rootBone", 1 );
                s_w.smr_set_offscreen = il2::find_method( s_w.cls_skinned_mr, "set_updateWhenOffscreen", 1 );
            }
            if ( s_w.cls_shader ) {
                s_w.sh_find = il2::find_method( s_w.cls_shader, "Find", 1 );
                s_w.sh_prop_to_id = il2::find_method( s_w.cls_shader, "PropertyToID", 1 );
                if ( s_w.sh_prop_to_id && il2::g_api.string_new && il2::g_api.object_unbox ) {
                    auto prop_id = [&]( const char* pn ) -> int {
                        void* s = il2::g_api.string_new( pn );
                        void* a[ 1 ] = { s };
                        auto* o = il2::invoke_safe( s_w.sh_prop_to_id, nullptr, a );
                        return o ? *reinterpret_cast<const int*>( il2::g_api.object_unbox( o ) ) : -1;
                    };
                    s_w.pid_base_col = prop_id( "_BaseColor" );
                    s_w.pid_col = prop_id( "_Color" );
                    s_w.pid_spec_col = prop_id( "_SpecColor" );
                    s_w.pid_metallic = prop_id( "_Metallic" );
                    s_w.pid_smoothness = prop_id( "_Smoothness" );
                    s_w.pid_smooth_chan = prop_id( "_SmoothnessTextureChannel" );
                    s_w.pid_glossiness = prop_id( "_Glossiness" );
                    s_w.pid_gloss_scale = prop_id( "_GlossMapScale" );
                    s_w.pid_roughness = prop_id( "_Roughness" );
                    s_w.pid_spec_hl = prop_id( "_SpecularHighlights" );
                    s_w.pid_env_refl = prop_id( "_EnvironmentReflections" );
                    s_w.pid_surface = prop_id( "_Surface" );
                    s_w.pid_blend = prop_id( "_Blend" );
                    s_w.pid_alpha_clip = prop_id( "_AlphaClip" );
                    s_w.pid_zwrite = prop_id( "_ZWrite" );
                    s_w.pid_ztest = prop_id( "_ZTest" );
                    s_w.pid_cull = prop_id( "_Cull" );
                }
            }
            if ( auto* cls_res = il2::find_class( "UnityEngine", "Resources" ) ) {
                s_w.res_find_all = il2::find_method( cls_res, "FindObjectsOfTypeAll", 1 );
            }
            if ( s_w.cls_mat ) {
                s_w.mat_ctor_shader = il2::find_method_with_param_type( s_w.cls_mat, ".ctor", 1, 0, "Shader" );
                if ( !s_w.mat_ctor_shader )
                    s_w.mat_ctor_shader = il2::find_method( s_w.cls_mat, ".ctor", 1 );
                s_w.mat_ctor_mat = il2::find_method_with_param_type( s_w.cls_mat, ".ctor", 1, 0, "Material" );
                s_w.mat_set_tex = il2::find_method_with_param_type( s_w.cls_mat, "SetTexture", 2, 0, "String" );
                if ( !s_w.mat_set_tex )
                    s_w.mat_set_tex = il2::find_method( s_w.cls_mat, "SetTexture", 2 );
                s_w.mat_get_tex = il2::find_method_with_param_type( s_w.cls_mat, "GetTexture", 1, 0, "String" );
                s_w.mat_set_main_tex = il2::find_method( s_w.cls_mat, "set_mainTexture", 1 );
                s_w.mat_get_main_tex = il2::find_method( s_w.cls_mat, "get_mainTexture", 0 );
                s_w.mat_get_shader = il2::find_method( s_w.cls_mat, "get_shader", 0 );
                s_w.mat_set_color = il2::find_method( s_w.cls_mat, "set_color", 1 );
                s_w.mat_set_color_id = il2::find_method( s_w.cls_mat, "SetColorImpl", 2 );
                s_w.mat_set_float_id = il2::find_method( s_w.cls_mat, "SetFloatImpl", 2 );
                s_w.mat_get_render_queue = il2::find_method( s_w.cls_mat, "get_renderQueue", 0 );
                s_w.mat_set_render_queue = il2::find_method( s_w.cls_mat, "set_renderQueue", 1 );
                s_w.mat_enable_kw = il2::find_method( s_w.cls_mat, "EnableKeyword", 1 );
                s_w.mat_disable_kw = il2::find_method( s_w.cls_mat, "DisableKeyword", 1 );
            }
            if ( s_w.cls_go ) {
                s_w.go_ctor = il2::find_method( s_w.cls_go, ".ctor", 1 );
                s_w.go_add_comp = il2::find_method( s_w.cls_go, "AddComponent", 1 );
                s_w.go_get_xf = il2::find_method( s_w.cls_go, "get_transform", 0 );
                s_w.go_get_layer = il2::find_method( s_w.cls_go, "get_layer", 0 );
                s_w.go_set_layer = il2::find_method( s_w.cls_go, "set_layer", 1 );
            }
            if ( auto* comp = il2::find_class( "UnityEngine", "Component" ) )
                s_w.comp_get_go = il2::find_method( comp, "get_gameObject", 0 );
            if ( auto* rend = il2::find_class( "UnityEngine", "Renderer" ) ) {
                s_w.rend_get_mat = il2::find_method( rend, "get_sharedMaterial", 0 );
                s_w.rend_set_mat = il2::find_method( rend, "set_sharedMaterial", 1 );
                s_w.rend_get_enabled = il2::find_method( rend, "get_enabled", 0 );
                s_w.rend_set_enabled = il2::find_method( rend, "set_enabled", 1 );
                s_w.rend_get_shadow = il2::find_method( rend, "get_shadowCastingMode", 0 );
                s_w.rend_set_shadow = il2::find_method( rend, "set_shadowCastingMode", 1 );
                s_w.rend_get_rlm = il2::find_method( rend, "get_renderingLayerMask", 0 );
                s_w.rend_set_rlm = il2::find_method( rend, "set_renderingLayerMask", 1 );
            }
            if ( s_w.cls_xf ) {
                s_w.xf_set_parent = il2::find_method( s_w.cls_xf, "SetParent", 2 );
                s_w.xf_get_w2l = il2::find_method( s_w.cls_xf, "get_worldToLocalMatrix", 0 );
                s_w.xf_get_l2w = il2::find_method( s_w.cls_xf, "get_localToWorldMatrix", 0 );
                s_w.xf_set_local_pos = il2::find_method( s_w.cls_xf, "set_localPosition", 1 );
                s_w.xf_set_local_rot = il2::find_method( s_w.cls_xf, "set_localEulerAngles", 1 );
            }
            if ( auto* obj_k = il2::find_class( "UnityEngine", "Object" ) ) {
                s_w.obj_destroy = il2::find_method( obj_k, "Destroy", 1 );
                s_w.obj_set_hide_flags = il2::find_method( obj_k, "set_hideFlags", 1 );
            }
            if ( s_w.cls_tex2d ) s_w.tex_ctor = il2::find_method( s_w.cls_tex2d, ".ctor", 2 );
            if ( s_w.cls_imgconv ) s_w.img_load = il2::find_method( s_w.cls_imgconv, "LoadImage", 2 );

            s_w.inited = ( s_w.cls_go != nullptr && s_w.cls_mesh != nullptr && s_w.cls_mat != nullptr && s_w.cls_shader != nullptr );
        }

        struct rrm_bone_info {
            std::string name;
            il2::vec3 rest_pos{};
        };

        struct unity_bone_weight_t {
            float w0, w1, w2, w3;
            std::int32_t i0, i1, i2, i3;
        };

        // Shared Unity asset cache per .pak index (prevents re-reading 32MB+ and re-decoding PNGs per player)
        struct cached_pak_asset {
            void* mesh = nullptr;
            void* mat = nullptr;
            void* tex = nullptr;
            std::uintptr_t gc_mesh = 0;
            std::uintptr_t gc_mat = 0;
            std::uintptr_t gc_tex = 0;
            bool bindposes_set = false;
            std::string shader_name;
            std::vector<rrm_bone_info> bones;
            bool failed = false;
            std::uint64_t last_fail_ms = 0;
        };
        std::unordered_map<int, cached_pak_asset> g_pak_asset_cache;
        void* g_cached_pak_shader = nullptr;
        std::uintptr_t g_cached_pak_shader_gc = 0;
        std::string g_cached_pak_shader_name;

        struct spawned_pak_obj {
            void* go = nullptr;
            void* xf = nullptr;
            void* owner_view = nullptr;
            int pak_idx = -1;
            float applied_scale = -999.0f;
            float applied_height = -999.0f;
            float applied_yaw = -999.0f;
            std::vector<void*> hidden_renderers;
            std::vector<std::uintptr_t> gc_hidden;
            void* src_renderer = nullptr; // the character's own (hidden) body renderer
            void* own_renderer = nullptr; // renderer on the custom model
            std::uintptr_t gc_go = 0;
            std::uintptr_t gc_xf = 0;
            std::uintptr_t gc_src_rend = 0;
            std::uintptr_t gc_own_rend = 0;
            bool is_local = false;
        };
        std::vector<spawned_pak_obj> g_spawned_paks;

        // Reads a boxed 32-bit int/uint/enum return value; false when the call failed.
        bool boxed_u32( il2::Il2CppObject* o, std::uint32_t& out ) {
            if ( !o || !il2::g_api.object_unbox ) return false;
            out = *static_cast<const std::uint32_t*>( il2::g_api.object_unbox( o ) );
            return true;
        }

        // The game keeps the local body out of the first-person camera (shadow-only / layer / rendering layers);
        // mirror those settings from the hidden body renderer onto the custom model so it follows the same rules.
        void mirror_render_settings( const spawned_pak_obj& sp ) {
            void* src = sp.src_renderer;
            void* dst = sp.own_renderer;
            if ( !il2::unity_obj_alive( src ) || !il2::unity_obj_alive( dst ) ) return;
            auto copy_int = [&]( const il2::MethodInfo* get, const il2::MethodInfo* set, void* from, void* to ) {
                if ( !get || !set ) return;
                std::uint32_t want = 0, cur = 0;
                if ( !boxed_u32( il2::invoke_safe( get, from ), want ) ) return;
                if ( boxed_u32( il2::invoke_safe( get, to ), cur ) && cur == want ) return;
                void* a[ 1 ] = { &want };
                il2::invoke_safe( set, to, a );
            };
            copy_int( s_w.rend_get_shadow, s_w.rend_set_shadow, src, dst );
            copy_int( s_w.rend_get_rlm, s_w.rend_set_rlm, src, dst );
            if ( s_w.comp_get_go ) {
                void* src_go = il2::invoke_safe( s_w.comp_get_go, src );
                void* dst_go = il2::invoke_safe( s_w.comp_get_go, dst );
                if ( il2::unity_obj_alive( src_go ) && il2::unity_obj_alive( dst_go ) )
                    copy_int( s_w.go_get_layer, s_w.go_set_layer, src_go, dst_go );
            }
        }
        bool g_last_pak_animate = true;

        void set_hide_dont_save( void* unity_obj ) {
            if ( !il2::unity_obj_alive( unity_obj ) || !s_w.obj_set_hide_flags ) return;
            int flags = 61; // HideFlags.HideAndDontSave
            void* a[ 1 ] = { &flags };
            il2::invoke_safe( s_w.obj_set_hide_flags, unity_obj, a );
        }

        void destroy_unity_obj( void* obj ) {
            if ( il2::unity_obj_alive( obj ) && s_w.obj_destroy ) {
                void* a[ 1 ] = { obj };
                il2::invoke_safe( s_w.obj_destroy, nullptr, a );
            }
        }

        void destroy_spawned_entry( spawned_pak_obj& sp ) {
            if ( s_w.rend_set_enabled ) {
                std::uint8_t en = 1;
                void* a[ 1 ] = { &en };
                for ( void* r : sp.hidden_renderers ) {
                    if ( il2::unity_obj_alive( r ) )
                        il2::invoke_safe( s_w.rend_set_enabled, r, a );
                }
            }
            destroy_unity_obj( sp.go );
            for ( auto& h : sp.gc_hidden ) il2::gc_release( h );
            sp.gc_hidden.clear( );
            il2::gc_release( sp.gc_own_rend );
            il2::gc_release( sp.gc_src_rend );
            il2::gc_release( sp.gc_xf );
            il2::gc_release( sp.gc_go );
        }

        void cleanup_spawned_paks( ) {
            for ( auto& sp : g_spawned_paks ) {
                destroy_spawned_entry( sp );
            }
            g_spawned_paks.clear( );
        }

        void release_pak_asset( cached_pak_asset& asset ) {
            destroy_unity_obj( asset.mat );
            destroy_unity_obj( asset.tex );
            destroy_unity_obj( asset.mesh );
            il2::gc_release( asset.gc_mat );
            il2::gc_release( asset.gc_tex );
            il2::gc_release( asset.gc_mesh );
            asset.mat = asset.tex = asset.mesh = nullptr;
            asset.bindposes_set = false;
        }

        void clear_pak_asset_cache( ) {
            for ( auto& [idx, asset] : g_pak_asset_cache ) {
                release_pak_asset( asset );
            }
            g_pak_asset_cache.clear( );
            il2::gc_release( g_cached_pak_shader_gc );
            g_cached_pak_shader = nullptr;
            g_cached_pak_shader_name.clear( );
        }

        bool get_xf_mat4( void* xf, const il2::MethodInfo* m, il2::mat4x4& out ) {
            if ( !il2::safe_ptr( xf ) || !m || !il2::g_api.object_unbox ) return false;
            auto* o = il2::invoke_safe( m, xf );
            if ( !o ) return false;
            out = *reinterpret_cast<const il2::mat4x4*>( il2::g_api.object_unbox( o ) );
            return true;
        }

        il2::mat4x4 mul_mat4( const il2::mat4x4& a, const il2::mat4x4& b ) {
            il2::mat4x4 r{};
            for ( int col = 0; col < 4; ++col ) {
                for ( int row = 0; row < 4; ++row ) {
                    r.m[ col * 4 + row ] =
                        a.m[ 0 * 4 + row ] * b.m[ col * 4 + 0 ] +
                        a.m[ 1 * 4 + row ] * b.m[ col * 4 + 1 ] +
                        a.m[ 2 * 4 + row ] * b.m[ col * 4 + 2 ] +
                        a.m[ 3 * 4 + row ] * b.m[ col * 4 + 3 ];
                }
            }
            return r;
        }

        void set_mat_float( void* mat, int pid, float fv ) {
            if ( pid < 0 || !s_w.mat_set_float_id ) return;
            void* fa[ 2 ] = { &pid, &fv };
            il2::invoke_safe( s_w.mat_set_float_id, mat, fa );
        }

        // Opaque, non-metallic, no specular/reflection. Used for every pak material: a cloned character material keeps
        // the original skin's metallic/smoothness values, which made pak models render like polished chrome.
        void configure_clean_matte_material( void* mat ) {
            if ( s_w.mat_set_render_queue ) {
                int rq = 2000;
                void* rqa[ 1 ] = { &rq };
                il2::invoke_safe( s_w.mat_set_render_queue, mat, rqa );
            }
            set_mat_float( mat, s_w.pid_surface, 0.0f );
            set_mat_float( mat, s_w.pid_blend, 0.0f );
            set_mat_float( mat, s_w.pid_alpha_clip, 0.0f );
            set_mat_float( mat, s_w.pid_zwrite, 1.0f );
            set_mat_float( mat, s_w.pid_metallic, 0.0f );
            set_mat_float( mat, s_w.pid_smoothness, 0.0f );
            set_mat_float( mat, s_w.pid_smooth_chan, 0.0f );
            set_mat_float( mat, s_w.pid_glossiness, 0.0f );
            set_mat_float( mat, s_w.pid_gloss_scale, 0.0f );
            set_mat_float( mat, s_w.pid_roughness, 0.9f );
            set_mat_float( mat, s_w.pid_spec_hl, 0.0f );
            set_mat_float( mat, s_w.pid_env_refl, 0.0f );
            if ( s_w.mat_set_color_id && s_w.pid_spec_col >= 0 ) {
                int pid = s_w.pid_spec_col;
                il2::color_t zc{ 0.0f, 0.0f, 0.0f, 0.0f };
                void* ca[ 2 ] = { &pid, &zc };
                il2::invoke_safe( s_w.mat_set_color_id, mat, ca );
            }
            if ( s_w.mat_enable_kw ) {
                static constexpr const char* k_en_kws[] = {
                    "_SPECULARHIGHLIGHTS_OFF", "_ENVIRONMENTREFLECTIONS_OFF"
                };
                for ( const char* kw : k_en_kws ) {
                    void* kws = il2::g_api.string_new( kw );
                    void* kwa[ 1 ] = { kws };
                    il2::invoke_safe( s_w.mat_enable_kw, mat, kwa );
                }
            }

            // Kefir/Kefir_Character_BSSDF shines through a matcap scaled by per-pixel smoothness (from _MaskMap). Keep the
            // matcap itself (it is part of the base lighting: removing it renders black) and only zero the smoothness scale.
            static const il2::MethodInfo* m_set_f = il2::find_method_with_param_type( s_w.cls_mat, "SetFloat", 2, 0, "String" );
            if ( m_set_f ) {
                for ( const char* name : { "_MatCapMapSkinSmoothnessMultiplier", "_MatCapMapClothSmoothnessMultiplier" } ) {
                    void* ns = il2::g_api.string_new( name );
                    float zero = 0.0f;
                    void* a[ 2 ] = { ns, &zero };
                    il2::invoke_safe( m_set_f, mat, a );
                }
            }

            // Metallic/specular come from texture maps when these are on; the maps are cleared, so force the plain values.
            if ( s_w.mat_disable_kw ) {
                static constexpr const char* k_dis_kws[] = { "_METALLICSPECGLOSSMAP", "_SPECGLOSSMAP", "_MASKMAP" };
                for ( const char* kw : k_dis_kws ) {
                    void* kws = il2::g_api.string_new( kw );
                    void* kwa[ 1 ] = { kws };
                    il2::invoke_safe( s_w.mat_disable_kw, mat, kwa );
                }
            }
        }

        void* create_opaque_urp_material( void* avoid_shader, std::string& out_name ) {
            out_name.clear( );
            auto build_mat_with_shader = [&]( void* sh ) -> void* {
                if ( !il2::safe_ptr( sh ) || !s_w.cls_mat || !s_w.mat_ctor_shader ) return nullptr;
                void* mat = il2::g_api.object_new( s_w.cls_mat );
                if ( !mat ) return nullptr;
                void* a1[ 1 ] = { sh };
                il2::invoke_safe( s_w.mat_ctor_shader, mat, a1 );
                configure_clean_matte_material( mat );
                return mat;
            };

            if ( il2::unity_obj_alive( g_cached_pak_shader ) ) {
                if ( void* mat = build_mat_with_shader( g_cached_pak_shader ) ) {
                    out_name = g_cached_pak_shader_name;
                    return mat;
                }
            } else {
                il2::gc_release( g_cached_pak_shader_gc );
                g_cached_pak_shader = nullptr;
            }

            void* chosen_sh = nullptr;
            std::string chosen_name;

            // 1. Prefer built-in URP opaque shaders if included in the build
            if ( s_w.sh_find && s_w.mat_ctor_shader ) {
                static constexpr const char* k_urp_shaders[] = {
                    "Universal Render Pipeline/Lit",
                    "Universal Render Pipeline/Simple Lit",
                    "Universal Render Pipeline/Baked Lit",
                    "Universal Render Pipeline/Unlit"
                };
                for ( const char* sname : k_urp_shaders ) {
                    void* sn = il2::g_api.string_new( sname );
                    void* a0[ 1 ] = { sn };
                    if ( void* sh = il2::invoke_safe( s_w.sh_find, nullptr, a0 ) ) {
                        std::string resolved = unity_object_get_name( sh );
                        chosen_sh = sh;
                        chosen_name = resolved.empty( ) ? sname : resolved;
                        break;
                    }
                }
            }

            // 2. Deterministically pick one live opaque textured URP Material's shader
            if ( !chosen_sh && s_w.res_find_all && s_w.cls_mat && s_w.mat_ctor_shader && s_w.mat_get_shader && s_w.mat_get_render_queue ) {
                if ( void* sys_type = il2::get_system_type( s_w.cls_mat ) ) {
                    void* a0[ 1 ] = { sys_type };
                    if ( void* arr = il2::invoke_safe( s_w.res_find_all, nullptr, a0 ) ) {
                        std::vector<void*> mats;
                        il2::read_cs_array_ptrs( arr, mats );

                        static constexpr const char* k_reject[] = {
                            "sprite", "ui/", "text", "tmp", "particle", "sky", "hidden/",
                            "transparent", "fade", "water", "decal", "fx", "vfx",
                            "shadow", "depth", "post", "blit", "error", "gui",
                            "font", "trail", "line", "wire", "chams", "outline",
                            "character", "skin", "hair", "eye", "glass", "fog",
                            "cloud", "terrain", "grass", "foliage", "tree", "leaf",
                            "wind", "dissolve", "standard", "legacy", "mobile/",
                            "metal", "chrome", "car", "vehicle", "paint", "mask",
                            "tint", "custom", "blood", "dirt", "rust", "damage",
                            "emissive", "glow", "neon", "screen", "monitor", "hologram",
                            "triplanar", "detail", "blend", "vertex"
                        };

                        void* best_sh = nullptr;
                        int best_score = -1;
                        std::string best_sh_name;
                        std::string best_lower;

                        for ( void* m : mats ) {
                            if ( !il2::safe_ptr( m ) ) continue;
                            auto* rq_obj = il2::invoke_safe( s_w.mat_get_render_queue, m );
                            if ( !rq_obj || !il2::g_api.object_unbox ) continue;
                            const int rq = *reinterpret_cast<const int*>( il2::g_api.object_unbox( rq_obj ) );
                            if ( rq < 1900 || rq > 2100 ) continue;

                            void* sh = il2::invoke_safe( s_w.mat_get_shader, m );
                            if ( !il2::safe_ptr( sh ) || sh == avoid_shader ) continue;

                            std::string sh_name = unity_object_get_name( sh );
                            if ( sh_name.empty( ) ) continue;

                            std::string lower = sh_name;
                            for ( char& c : lower )
                                c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );

                            bool rejected = false;
                            for ( const char* rk : k_reject ) {
                                if ( lower.find( rk ) != std::string::npos ) {
                                    rejected = true;
                                    break;
                                }
                            }
                            if ( rejected ) continue;

                            bool has_diffuse = false;
                            if ( s_w.mat_get_main_tex && il2::safe_ptr( il2::invoke_safe( s_w.mat_get_main_tex, m ) ) ) {
                                has_diffuse = true;
                            } else if ( s_w.mat_get_tex ) {
                                void* s_bm = il2::g_api.string_new( "_BaseMap" );
                                void* a_bm[ 1 ] = { s_bm };
                                if ( il2::safe_ptr( il2::invoke_safe( s_w.mat_get_tex, m, a_bm ) ) ) {
                                    has_diffuse = true;
                                } else {
                                    void* s_mt = il2::g_api.string_new( "_MainTex" );
                                    void* a_mt[ 1 ] = { s_mt };
                                    if ( il2::safe_ptr( il2::invoke_safe( s_w.mat_get_tex, m, a_mt ) ) )
                                        has_diffuse = true;
                                }
                            }
                            if ( !has_diffuse ) continue;

                            int score = 60;
                            if ( lower == "universal render pipeline/lit" || lower == "universal render pipeline/simple lit" ) {
                                score = 100;
                            } else if ( lower == "universal render pipeline/unlit" ) {
                                score = 90;
                            } else if ( lower.find( "universal" ) != std::string::npos || lower.find( "urp" ) != std::string::npos ) {
                                score = 80;
                            }

                            if ( score > best_score || ( score == best_score && lower < best_lower ) ) {
                                best_score = score;
                                best_sh = sh;
                                best_sh_name = std::move( sh_name );
                                best_lower = std::move( lower );
                            }
                        }

                        if ( best_sh ) {
                            chosen_sh = best_sh;
                            chosen_name = "clean:" + best_sh_name;
                        }
                    }
                }
            }

            if ( chosen_sh ) {
                il2::gc_release( g_cached_pak_shader_gc );
                g_cached_pak_shader = chosen_sh;
                g_cached_pak_shader_gc = il2::gc_retain( chosen_sh );
                g_cached_pak_shader_name = chosen_name;
                if ( void* mat = build_mat_with_shader( chosen_sh ) ) {
                    out_name = std::move( chosen_name );
                    return mat;
                }
            }

            // 3. Last-resort fallback: original character shader so mesh stays visible
            if ( il2::safe_ptr( avoid_shader ) ) {
                if ( void* mat = build_mat_with_shader( avoid_shader ) ) {
                    std::string resolved = unity_object_get_name( avoid_shader );
                    out_name = "fallback:" + ( resolved.empty( ) ? std::string( "preferred" ) : resolved );
                    return mat;
                }
            }
            return nullptr;
        }

        bool build_unity_mesh_and_mat_from_pak( int idx, void* preferred_shader, void* preferred_mat, cached_pak_asset& out_asset ) {
            std::wstring path;
            {
                std::lock_guard<std::mutex> lk( g_pak_list_mtx );
                if ( idx < 0 || idx >= static_cast<int>( g_paks.size( ) ) ) return false;
                path = g_paks[ idx ].full_path;
            }
            if ( !s_w.cls_mesh || !s_w.mesh_ctor || !s_w.mesh_set_verts || !s_w.mesh_set_tris ) return false;

            win_file_reader ifs( path );
            if ( !ifs.valid( ) ) return false;

            char hdr[ 16 ]{};
            if ( !ifs.read( hdr, 16 ) || std::memcmp( hdr, "MKPK", 4 ) != 0 ) return false;
            std::uint32_t cnt = 0;
            std::memcpy( &cnt, hdr + 8, 4 );
            if ( cnt > 32 ) return false;

            std::uint32_t rrm_off = 0, rrm_sz = 0, png_off = 0, png_sz = 0;
            for ( std::uint32_t i = 0; i < cnt; ++i ) {
                char ent[ 64 ]{};
                if ( !ifs.read( ent, 64 ) ) break;
                std::uint32_t off = 0, sz = 0;
                std::memcpy( &off, ent + 56, 4 );
                std::memcpy( &sz, ent + 60, 4 );
                if ( std::strncmp( ent, "model.rrm", 56 ) == 0 ) { rrm_off = off; rrm_sz = sz; }
                else if ( std::strncmp( ent, "model.png", 56 ) == 0 ) { png_off = off; png_sz = sz; }
            }
            if ( !rrm_off || rrm_sz < 16 ) return false;

            std::vector<std::uint8_t> rrm( rrm_sz );
            if ( !ifs.seek( rrm_off ) || !ifs.read( rrm.data( ), rrm_sz ) ) return false;
            if ( std::memcmp( rrm.data( ), "RRM1", 4 ) != 0 ) return false;

            std::uint32_t vtx_cnt = 0, idx_cnt = 0, bone_cnt = 0;
            std::memcpy( &vtx_cnt, rrm.data( ) + 4, 4 );
            std::memcpy( &idx_cnt, rrm.data( ) + 8, 4 );
            std::memcpy( &bone_cnt, rrm.data( ) + 12, 4 );
            const std::uint64_t idx_end = 16ULL + static_cast< std::uint64_t >( vtx_cnt ) * 64ULL + static_cast< std::uint64_t >( idx_cnt ) * 4ULL;
            if ( idx_end > rrm_sz ) return false;

            void* mesh = il2::g_api.object_new( s_w.cls_mesh );
            if ( !mesh ) return false;
            il2::invoke_safe( s_w.mesh_ctor, mesh );
            set_hide_dont_save( mesh );

            auto* va = s_w.cls_vec3 ? il2::g_api.array_new( s_w.cls_vec3, vtx_cnt ) : nullptr;
            auto* na = s_w.cls_vec3 ? il2::g_api.array_new( s_w.cls_vec3, vtx_cnt ) : nullptr;
            auto* ua = s_w.cls_vec2 ? il2::g_api.array_new( s_w.cls_vec2, vtx_cnt ) : nullptr;
            auto* ta = s_w.cls_int32 ? il2::g_api.array_new( s_w.cls_int32, idx_cnt ) : nullptr;
            if ( !va || !ta ) { destroy_unity_obj( mesh ); return false; }

            auto* vp = reinterpret_cast< il2::vec3* >( reinterpret_cast< std::uint8_t* >( va ) + 0x20 );
            auto* np = na ? reinterpret_cast< il2::vec3* >( reinterpret_cast< std::uint8_t* >( na ) + 0x20 ) : nullptr;
            auto* up = ua ? reinterpret_cast< il2::vec2* >( reinterpret_cast< std::uint8_t* >( ua ) + 0x20 ) : nullptr;
            auto* tp = reinterpret_cast< std::int32_t* >( reinterpret_cast< std::uint8_t* >( ta ) + 0x20 );

            const auto* raw_v = rrm.data( ) + 16;
            for ( std::uint32_t i = 0; i < vtx_cnt; ++i ) {
                const float* f = reinterpret_cast< const float* >( raw_v + static_cast< std::size_t >( i ) * 32ULL );
                vp[ i ] = { f[ 0 ], f[ 1 ], f[ 2 ] };
                if ( np ) np[ i ] = { f[ 3 ], f[ 4 ], f[ 5 ] };
                if ( up ) up[ i ] = { f[ 6 ], f[ 7 ] };
            }
            std::memcpy( tp, rrm.data( ) + 16 + static_cast< std::size_t >( vtx_cnt ) * 64ULL,
                         static_cast< std::size_t >( idx_cnt ) * 4ULL );

            void* av[ 1 ] = { va }; il2::invoke_safe( s_w.mesh_set_verts, mesh, av );
            if ( np && s_w.mesh_set_norms ) { void* an[ 1 ] = { na }; il2::invoke_safe( s_w.mesh_set_norms, mesh, an ); }
            if ( up && s_w.mesh_set_uvs ) { void* au[ 1 ] = { ua }; il2::invoke_safe( s_w.mesh_set_uvs, mesh, au ); }
            void* at[ 1 ] = { ta }; il2::invoke_safe( s_w.mesh_set_tris, mesh, at );

            if ( bone_cnt > 0 && idx_end + static_cast< std::uint64_t >( bone_cnt ) * 288ULL <= rrm_sz ) {
                if ( s_w.cls_bone_weight && s_w.mesh_set_bone_weights ) {
                    if ( auto* bwa = il2::g_api.array_new( s_w.cls_bone_weight, vtx_cnt ) ) {
                        auto* bwp = reinterpret_cast< unity_bone_weight_t* >( reinterpret_cast< std::uint8_t* >( bwa ) + 0x20 );
                        const auto* raw_bw = rrm.data( ) + 16ULL + static_cast< std::size_t >( vtx_cnt ) * 32ULL;
                        for ( std::uint32_t i = 0; i < vtx_cnt; ++i ) {
                            const auto* bi = reinterpret_cast< const std::int32_t* >( raw_bw + static_cast< std::size_t >( i ) * 32ULL );
                            const auto* bf = reinterpret_cast< const float* >( raw_bw + static_cast< std::size_t >( i ) * 32ULL + 16ULL );
                            bwp[ i ] = {
                                bf[ 0 ], bf[ 1 ], bf[ 2 ], bf[ 3 ],
                                ( bi[ 0 ] >= 0 && bi[ 0 ] < static_cast< int >( bone_cnt ) ) ? bi[ 0 ] : 0,
                                ( bi[ 1 ] >= 0 && bi[ 1 ] < static_cast< int >( bone_cnt ) ) ? bi[ 1 ] : 0,
                                ( bi[ 2 ] >= 0 && bi[ 2 ] < static_cast< int >( bone_cnt ) ) ? bi[ 2 ] : 0,
                                ( bi[ 3 ] >= 0 && bi[ 3 ] < static_cast< int >( bone_cnt ) ) ? bi[ 3 ] : 0
                            };
                        }
                        void* abw[ 1 ] = { bwa };
                        il2::invoke_safe( s_w.mesh_set_bone_weights, mesh, abw );
                    }
                }
                const auto* raw_b = rrm.data( ) + idx_end;
                out_asset.bones.reserve( bone_cnt );
                for ( std::uint32_t b = 0; b < bone_cnt; ++b ) {
                    const auto* rec = raw_b + static_cast< std::size_t >( b ) * 288ULL;
                    rrm_bone_info info{};
                    char bname[ 49 ]{};
                    std::memcpy( bname, rec, 48 );
                    info.name = bname;
                    std::memcpy( &info.rest_pos, rec + 48, sizeof( il2::vec3 ) );
                    out_asset.bones.push_back( std::move( info ) );
                }
            }

            if ( s_w.mesh_recalc_bounds ) il2::invoke_safe( s_w.mesh_recalc_bounds, mesh );
            out_asset.mesh = mesh;

            if ( s_w.cls_shader && s_w.cls_mat ) {
                // Prefer a clone of the character's own material: its shader is the game's character
                // shader, so the skinned mesh lights correctly. The generic shader scan can pick world
                // shaders (e.g. Kefir/Kefir_City_Road), which made the model look melted.
                void* mat = nullptr;
                if ( il2::safe_ptr( preferred_mat ) && s_w.mat_ctor_mat && il2::g_api.object_new ) {
                    if ( void* cloned = il2::g_api.object_new( s_w.cls_mat ) ) {
                        void* ca[ 1 ] = { preferred_mat };
                        il2::invoke_safe( s_w.mat_ctor_mat, cloned, ca );
                        set_hide_dont_save( cloned );
                        configure_clean_matte_material( cloned );
                        mat = cloned;
                        const std::string sn = unity_object_get_name( preferred_shader );
                        out_asset.shader_name = "clone:" + ( sn.empty( ) ? std::string( "char" ) : sn );
                    }
                }
                if ( !il2::safe_ptr( mat ) )
                    mat = create_opaque_urp_material( preferred_shader, out_asset.shader_name );
                if ( mat ) {
                    set_hide_dont_save( mat );
                    il2::color_t wc{ 1.0f, 1.0f, 1.0f, 1.0f };
                    if ( s_w.mat_set_color ) {
                        void* ca[ 1 ] = { &wc };
                        il2::invoke_safe( s_w.mat_set_color, mat, ca );
                    }
                    if ( s_w.mat_set_color_id ) {
                        if ( s_w.pid_base_col >= 0 ) {
                            int pid = s_w.pid_base_col;
                            void* ca[ 2 ] = { &pid, &wc };
                            il2::invoke_safe( s_w.mat_set_color_id, mat, ca );
                        }
                        if ( s_w.pid_col >= 0 ) {
                            int pid = s_w.pid_col;
                            void* ca[ 2 ] = { &pid, &wc };
                            il2::invoke_safe( s_w.mat_set_color_id, mat, ca );
                        }
                    }
                    if ( png_off && png_sz > 0 && s_w.cls_tex2d && s_w.tex_ctor && s_w.img_load && s_w.cls_byte ) {
                        std::vector<std::uint8_t> png( png_sz );
                        if ( ifs.seek( png_off ) && ifs.read( png.data( ), png_sz ) ) {
                            void* tex = il2::g_api.object_new( s_w.cls_tex2d );
                            if ( tex ) {
                                int w2 = 2, h2 = 2;
                                void* tc_a[ 2 ] = { &w2, &h2 };
                                il2::invoke_safe( s_w.tex_ctor, tex, tc_a );
                                set_hide_dont_save( tex );
                                auto* ba = il2::g_api.array_new( s_w.cls_byte, png_sz );
                                if ( ba ) {
                                    std::memcpy( reinterpret_cast< std::uint8_t* >( ba ) + 0x20, png.data( ), png_sz );
                                    void* li_a[ 2 ] = { tex, ba };
                                    il2::invoke_safe( s_w.img_load, nullptr, li_a );
                                    if ( s_w.mat_set_main_tex ) {
                                        void* mt_a[ 1 ] = { tex };
                                        il2::invoke_safe( s_w.mat_set_main_tex, mat, mt_a );
                                    }
                                    if ( s_w.mat_set_tex ) {
                                        void* bm_s = il2::g_api.string_new( "_BaseMap" );
                                        void* bm_a[ 2 ] = { bm_s, tex };
                                        il2::invoke_safe( s_w.mat_set_tex, mat, bm_a );
                                        void* bcm_s = il2::g_api.string_new( "_BaseColorMap" );
                                        void* bcm_a[ 2 ] = { bcm_s, tex };
                                        il2::invoke_safe( s_w.mat_set_tex, mat, bcm_a );
                                        void* mt_s = il2::g_api.string_new( "_MainTex" );
                                        void* mt2_a[ 2 ] = { mt_s, tex };
                                        il2::invoke_safe( s_w.mat_set_tex, mat, mt2_a );

                                        // The cloned character material carries the original skin's maps under
                                        // shader-specific names: put the pak texture in every albedo slot and clear
                                        // normal/mask maps so the original skin doesn't bleed through.
                                        static const il2::MethodInfo* s_get_tex_names = il2::find_method( s_w.cls_mat, "GetTexturePropertyNames", 0 );
                                        std::vector<void*> tnames;
                                        if ( s_get_tex_names ) {
                                            if ( auto* arr = il2::invoke_safe( s_get_tex_names, mat ) )
                                                il2::read_cs_array_ptrs( arr, tnames );
                                        }
                                        std::string slots;
                                        for ( void* ts : tnames ) {
                                            std::string tn = il2::read_cs_string( ts );
                                            if ( tn.empty( ) ) continue;
                                            std::string ln = tn;
                                            for ( char& c : ln ) c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
                                            const bool albedo = ln.find( "base" ) != std::string::npos || ln.find( "main" ) != std::string::npos ||
                                                ln.find( "albedo" ) != std::string::npos || ln.find( "diffuse" ) != std::string::npos ||
                                                ln == "_colormap" || ln == "_tex" || ln == "_texture";
                                            const bool clear = !albedo && ( ln.find( "normal" ) != std::string::npos || ln.find( "bump" ) != std::string::npos ||
                                                ln.find( "mask" ) != std::string::npos || ln.find( "detail" ) != std::string::npos ||
                                                ln.find( "emiss" ) != std::string::npos || ln.find( "occlusion" ) != std::string::npos ||
                                                ln.find( "metal" ) != std::string::npos || ln.find( "spec" ) != std::string::npos );
                                            if ( !albedo && !clear ) continue;
                                            // An empty _MaskMap falls back to a texture that reads as fully smooth (chrome
                                            // matcap); black keeps smoothness at 0.
                                            void* black = ( ln == "_maskmap" )
                                                ? il2::invoke_safe( il2::find_method( s_w.cls_tex2d, "get_blackTexture", 0 ), nullptr ) : nullptr;
                                            void* repl = albedo ? tex : black;
                                            void* ns = il2::g_api.string_new( tn.c_str( ) );
                                            void* ta[ 2 ] = { ns, repl };
                                            il2::invoke_safe( s_w.mat_set_tex, mat, ta );
                                            if ( slots.size( ) < 60 ) slots += ( albedo ? "+" : "-" ) + tn + " ";
                                        }
                                        if ( !slots.empty( ) ) out_asset.shader_name += " [" + slots + "]";
                                    }
                                }
                                out_asset.tex = tex;
                            }
                        }
                    }
                    out_asset.mat = mat;
                }
            }
            return true;
        }

        cached_pak_asset* get_or_build_pak_asset( int idx, void* preferred_shader, void* preferred_mat ) {
            auto& entry = g_pak_asset_cache[ idx ];
            if ( il2::unity_obj_alive( entry.mesh ) && il2::unity_obj_alive( entry.mat ) ) return &entry;
            const std::uint64_t now_ms = GetTickCount64( );
            if ( entry.failed && ( now_ms - entry.last_fail_ms ) < 2000 ) return nullptr;
            release_pak_asset( entry );
            entry = cached_pak_asset{};
            const bool built = build_unity_mesh_and_mat_from_pak( idx, preferred_shader, preferred_mat, entry );
            std::snprintf( g_pak_build_diag, sizeof( g_pak_build_diag ),
                "prefsh=%d mesh=%d mat=%d tex=%d bones=%d sh=%s",
                il2::safe_ptr( preferred_shader ) ? 1 : 0,
                il2::unity_obj_alive( entry.mesh ) ? 1 : 0,
                il2::unity_obj_alive( entry.mat ) ? 1 : 0,
                il2::unity_obj_alive( entry.tex ) ? 1 : 0,
                static_cast<int>( entry.bones.size( ) ),
                entry.shader_name.empty( ) ? "?" : entry.shader_name.c_str( ) );
            if ( built && il2::unity_obj_alive( entry.mesh ) && il2::unity_obj_alive( entry.mat ) ) {
                entry.gc_mesh = il2::gc_retain( entry.mesh );
                entry.gc_mat = il2::gc_retain( entry.mat );
                entry.gc_tex = il2::gc_retain( entry.tex );
                return &entry;
            }
            // Mesh without a real material renders as Unity's default (melted/chrome) — drop and retry.
            release_pak_asset( entry );
            entry = cached_pak_asset{};
            entry.failed = true;
            entry.last_fail_ms = now_ms;
            return nullptr;
        }

        void sync_pak_models( ) {
            if ( g_pak_rescan_dirty.exchange( false ) ) {
                cleanup_spawned_paks( );
                clear_pak_asset_cache( );
            }

            const int local_pak = ( g_cfg.pak_first_person && g_cfg.pak_model_idx >= 0 ) ? g_cfg.pak_model_idx : -1;
            const int enemy_pak = g_cfg.pak_apply_enemies
                ? ( g_cfg.pak_enemy_model_idx >= 0 ? g_cfg.pak_enemy_model_idx : g_cfg.pak_model_idx )
                : -1;

            if ( ( local_pak < 0 && enemy_pak < 0 ) || !g_sdk.h.in_battle ) {
                if ( !g_spawned_paks.empty( ) ) cleanup_spawned_paks( );
                if ( !g_sdk.h.in_battle && !g_pak_asset_cache.empty( ) ) clear_pak_asset_cache( );
                if ( local_pak < 0 && enemy_pak < 0 )
                    std::snprintf( g_pak_status_buf, sizeof( g_pak_status_buf ), "Inactive (select a model above)" );
                else
                    std::snprintf( g_pak_status_buf, sizeof( g_pak_status_buf ), "In lobby - model applies in battle" );
                return;
            }

            if ( g_cfg.pak_animate != g_last_pak_animate ) {
                cleanup_spawned_paks( );
                g_last_pak_animate = g_cfg.pak_animate;
            }

            if ( !s_w.cls_go || !s_w.go_ctor || !s_w.go_add_comp || !s_w.go_get_xf || !s_w.xf_set_parent ||
                 !s_w.cls_mf || !s_w.cls_mr || !s_w.mf_set_mesh ) {
                std::snprintf( g_pak_status_buf, sizeof( g_pak_status_buf ), "Waiting for Unity classes..." );
                return;
            }

            // Prune spawned models for dead/despawned players or changed target pak index
            for ( std::size_t i = 0; i < g_spawned_paks.size( ); ) {
                auto& sp = g_spawned_paks[ i ];
                bool keep = false;
                for ( const auto& p : g_sdk.players ) {
                    if ( p.is_dead ) continue;
                    void* view_ptr = il2::safe_ptr( p.view_ptr ) ? p.view_ptr : ( p.is_local ? g_sdk.h.local_char_view : nullptr );
                    if ( view_ptr == sp.owner_view ) {
                        const int want_idx = p.is_local ? local_pak : enemy_pak;
                        if ( want_idx == sp.pak_idx && il2::unity_obj_alive( sp.go ) && il2::unity_obj_alive( sp.own_renderer ) )
                            keep = true;
                        break;
                    }
                }
                if ( !keep ) {
                    destroy_spawned_entry( sp );
                    g_spawned_paks.erase( g_spawned_paks.begin( ) + static_cast<std::ptrdiff_t>( i ) );
                } else {
                    ++i;
                }
            }

            bool any_build_fail = false;
            for ( const auto& p : g_sdk.players ) {
                if ( p.is_dead ) continue;
                const int target_pak = p.is_local ? local_pak : enemy_pak;
                if ( target_pak < 0 ) continue;

                void* view_ptr = il2::safe_ptr( p.view_ptr ) ? p.view_ptr : ( p.is_local ? g_sdk.h.local_char_view : nullptr );
                if ( !il2::safe_ptr( view_ptr ) ) continue;

                bool exists = false;
                for ( const auto& sp : g_spawned_paks ) {
                    if ( sp.owner_view == view_ptr ) { exists = true; break; }
                }
                if ( exists ) continue;

                void* preferred_shader = nullptr;
                void* preferred_mat = nullptr;
                void* preferred_rend = nullptr;
                if ( s_w.rend_get_mat && s_w.mat_get_shader ) {
                    // Pick the body material: renderers include the held weapon (Kefir/Kefir_Weapon) and chams
                    // overlays, so score candidates and take the best skinned character-shader material.
                    int best = -1;
                    for ( void* r : p.renderers ) {
                        if ( !il2::safe_ptr( r ) ) continue;
                        void* om = il2::invoke_safe( s_w.rend_get_mat, r );
                        if ( !il2::safe_ptr( om ) ) continue;
                        void* sh = il2::invoke_safe( s_w.mat_get_shader, om );
                        if ( !il2::safe_ptr( sh ) ) continue;
                        std::string sn = unity_object_get_name( sh );
                        for ( char& c : sn ) c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
                        if ( sn.rfind( "hidden/", 0 ) == 0 || sn.rfind( "sprites/", 0 ) == 0 || sn.rfind( "gui/", 0 ) == 0 ||
                             sn.find( "unlit" ) != std::string::npos || sn.find( "weapon" ) != std::string::npos )
                            continue;
                        int score = 1;
                        if ( il2::safe_get_class( r ) == s_w.cls_skinned_mr ) score += 10;
                        if ( sn.find( "character" ) != std::string::npos || sn.find( "skin" ) != std::string::npos ||
                             sn.find( "body" ) != std::string::npos || sn.find( "cloth" ) != std::string::npos ) score += 5;
                        if ( score > best ) {
                            best = score;
                            preferred_mat = om;
                            preferred_shader = sh;
                            preferred_rend = r;
                        }
                    }
                }

                cached_pak_asset* asset = get_or_build_pak_asset( target_pak, preferred_shader, preferred_mat );
                if ( !asset || !il2::unity_obj_alive( asset->mesh ) || !il2::unity_obj_alive( asset->mat ) ) {
                    any_build_fail = true;
                    continue;
                }

                void* parent_xf = il2::safe_ptr( p.anim_ptr ) ? unity_component_get_transform( p.anim_ptr ) : unity_component_get_transform( view_ptr );
                if ( !parent_xf ) continue;

                // Collect live character rig bone -> {Transform*, bindpose} from existing SkinnedMeshRenderers
                struct char_bone_bind { void* xf = nullptr; il2::mat4x4 bp{}; bool has_bp = false; };
                std::unordered_map<std::string, char_bone_bind> char_rig;
                void* orig_root_bone = nullptr;
                if ( g_cfg.pak_animate && !asset->bones.empty( ) && s_w.cls_skinned_mr && s_w.smr_get_bones ) {
                    for ( void* r : p.renderers ) {
                        if ( il2::safe_get_class( r ) != s_w.cls_skinned_mr )
                            continue;
                        if ( !orig_root_bone && s_w.smr_get_root )
                            orig_root_bone = il2::invoke_safe( s_w.smr_get_root, r );

                        std::vector<void*> rbones;
                        if ( auto* ba = il2::invoke_safe( s_w.smr_get_bones, r ) )
                            il2::read_cs_array_ptrs( ba, rbones );

                        std::vector<il2::mat4x4> rbps;
                        if ( s_w.smr_get_mesh && s_w.mesh_get_bindposes ) {
                            if ( void* sm = il2::invoke_safe( s_w.smr_get_mesh, r ) ) {
                                if ( auto* bpa = il2::invoke_safe( s_w.mesh_get_bindposes, sm ) ) {
                                    const std::uint32_t bp_len = il2::read_field<std::uint32_t>( bpa, 0x18, 0 );
                                    if ( bp_len > 0 && bp_len <= 1024 ) {
                                        rbps.resize( bp_len );
                                        std::memcpy( rbps.data( ), reinterpret_cast<const std::uint8_t*>( bpa ) + 0x20,
                                                     static_cast<std::size_t>( bp_len ) * sizeof( il2::mat4x4 ) );
                                    }
                                }
                            }
                        }

                        for ( std::size_t bi = 0; bi < rbones.size( ); ++bi ) {
                            void* bx = rbones[ bi ];
                            if ( !il2::safe_ptr( bx ) ) continue;
                            std::string bname = unity_object_get_name( bx );
                            if ( bname.empty( ) || char_rig.find( bname ) != char_rig.end( ) ) continue;
                            char_bone_bind cb{};
                            cb.xf = bx;
                            if ( bi < rbps.size( ) ) {
                                cb.bp = rbps[ bi ];
                                cb.has_bp = true;
                            }
                            char_rig[ std::move( bname ) ] = cb;
                        }
                    }
                }

                void* go = il2::g_api.object_new( s_w.cls_go );
                void* gn = il2::g_api.string_new( "MKPKModel" );
                void* ga[ 1 ] = { gn };
                il2::invoke_safe( s_w.go_ctor, go, ga );
                void* xf = il2::invoke_safe( s_w.go_get_xf, go );

                void* own_rend = nullptr;
                const bool use_skinned = g_cfg.pak_animate && !asset->bones.empty( ) && !char_rig.empty( ) &&
                    s_w.cls_skinned_mr && s_w.smr_set_mesh && s_w.smr_set_bones &&
                    s_w.mesh_set_bindposes && s_w.cls_mat4x4 && s_w.cls_xf;

                if ( use_skinned ) {
                    const std::size_t bc = asset->bones.size( );
                    auto* xf_arr = il2::g_api.array_new( s_w.cls_xf, bc );
                    auto* bp_arr = il2::g_api.array_new( s_w.cls_mat4x4, bc );
                    if ( xf_arr && bp_arr ) {
                        auto* xf_dst = reinterpret_cast<void**>( reinterpret_cast<std::uint8_t*>( xf_arr ) + 0x20 );
                        auto* bp_dst = reinterpret_cast<il2::mat4x4*>( reinterpret_cast<std::uint8_t*>( bp_arr ) + 0x20 );
                        void* fallback_bone = il2::safe_ptr( orig_root_bone ) ? orig_root_bone : parent_xf;
                        il2::mat4x4 parent_l2w{};
                        const bool has_parent_l2w = get_xf_mat4( parent_xf, s_w.xf_get_l2w, parent_l2w );
                        for ( std::size_t bi = 0; bi < bc; ++bi ) {
                            auto it_cb = char_rig.find( asset->bones[ bi ].name );
                            void* bone_xf = ( it_cb != char_rig.end( ) ) ? it_cb->second.xf : fallback_bone;
                            xf_dst[ bi ] = bone_xf;
                            if ( it_cb != char_rig.end( ) && it_cb->second.has_bp ) {
                                bp_dst[ bi ] = it_cb->second.bp;
                                continue;
                            }
                            il2::mat4x4 bone_w2l{};
                            if ( has_parent_l2w && get_xf_mat4( bone_xf, s_w.xf_get_w2l, bone_w2l ) ) {
                                bp_dst[ bi ] = mul_mat4( bone_w2l, parent_l2w );
                                continue;
                            }
                            il2::mat4x4 m{};
                            m.m[ 0 ] = 1.0f; m.m[ 5 ] = 1.0f; m.m[ 10 ] = 1.0f; m.m[ 15 ] = 1.0f;
                            m.m[ 12 ] = -asset->bones[ bi ].rest_pos.x;
                            m.m[ 13 ] = -asset->bones[ bi ].rest_pos.y;
                            m.m[ 14 ] = -asset->bones[ bi ].rest_pos.z;
                            bp_dst[ bi ] = m;
                        }
                        if ( !asset->bindposes_set ) {
                            void* abp[ 1 ] = { bp_arr };
                            il2::invoke_safe( s_w.mesh_set_bindposes, asset->mesh, abp );
                            asset->bindposes_set = true;
                        }

                        void* smr_a[ 1 ] = { il2::get_system_type( s_w.cls_skinned_mr ) };
                        void* smr = il2::invoke_safe( s_w.go_add_comp, go, smr_a );
                        own_rend = smr;
                        if ( smr ) {
                            void* sm[ 1 ] = { asset->mesh }; il2::invoke_safe( s_w.smr_set_mesh, smr, sm );
                            void* sb[ 1 ] = { xf_arr }; il2::invoke_safe( s_w.smr_set_bones, smr, sb );
                            if ( s_w.smr_set_root ) {
                                void* rb[ 1 ] = { fallback_bone };
                                il2::invoke_safe( s_w.smr_set_root, smr, rb );
                            }
                            if ( s_w.smr_set_offscreen ) {
                                std::uint8_t on = 1;
                                void* uo[ 1 ] = { &on };
                                il2::invoke_safe( s_w.smr_set_offscreen, smr, uo );
                            }
                            if ( asset->mat && s_w.rend_set_mat ) {
                                void* rm_a[ 1 ] = { asset->mat };
                                il2::invoke_safe( s_w.rend_set_mat, smr, rm_a );
                            }
                        }
                    }
                } else {
                    void* mf_a[ 1 ] = { il2::get_system_type( s_w.cls_mf ) };
                    void* mf = il2::invoke_safe( s_w.go_add_comp, go, mf_a );
                    void* mr_a[ 1 ] = { il2::get_system_type( s_w.cls_mr ) };
                    void* mr = il2::invoke_safe( s_w.go_add_comp, go, mr_a );
                    own_rend = mr;
                    if ( mf ) { void* sm[ 1 ] = { asset->mesh }; il2::invoke_safe( s_w.mf_set_mesh, mf, sm ); }
                    if ( mr && asset->mat && s_w.rend_set_mat ) { void* sm[ 1 ] = { asset->mat }; il2::invoke_safe( s_w.rend_set_mat, mr, sm ); }
                }

                if ( xf ) {
                    std::uint8_t world_stay = 0;
                    void* sp_a[ 2 ] = { parent_xf, &world_stay };
                    il2::invoke_safe( s_w.xf_set_parent, xf, sp_a );
                }

                spawned_pak_obj rec{};
                rec.go = go;
                rec.xf = xf;
                rec.owner_view = view_ptr;
                rec.pak_idx = target_pak;
                rec.hidden_renderers = p.renderers;
                rec.src_renderer = preferred_rend;
                rec.own_renderer = own_rend;
                rec.gc_go = il2::gc_retain( go );
                rec.gc_xf = il2::gc_retain( xf );
                rec.gc_src_rend = il2::gc_retain( preferred_rend );
                rec.gc_own_rend = il2::gc_retain( own_rend );
                rec.gc_hidden.reserve( p.renderers.size( ) );
                for ( void* r : p.renderers )
                    rec.gc_hidden.push_back( il2::gc_retain( r ) );
                rec.is_local = p.is_local;
                if ( s_w.rend_set_enabled ) {
                    std::uint8_t dis = 0;
                    void* da[ 1 ] = { &dis };
                    for ( void* r : p.renderers ) {
                        if ( il2::unity_obj_alive( r ) )
                            il2::invoke_safe( s_w.rend_set_enabled, r, da );
                    }
                }
                g_spawned_paks.push_back( std::move( rec ) );
            }

            // First person = camera at the local head. There the local model must never be drawn for the camera
            // (it would fill the view), only its shadow; otherwise follow whatever the game does with the real body.
            bool first_person = false;
            if ( g_sdk.has_local && g_sdk.cam.valid && !g_cfg.freecam ) {
                const float dx = g_sdk.cam.pos.x - g_sdk.local.head_pos.x;
                const float dy = g_sdk.cam.pos.y - g_sdk.local.head_pos.y;
                const float dz = g_sdk.cam.pos.z - g_sdk.local.head_pos.z;
                first_person = ( dx * dx + dy * dy + dz * dz ) < ( 0.6f * 0.6f );
            }
            for ( const auto& sp : g_spawned_paks ) {
                // The game's own visibility controller re-enables original body renderers when exiting scope/ADS
                // or swapping weapons; re-disable them immediately so they never clip through the custom model.
                if ( s_w.rend_set_enabled ) {
                    std::uint8_t dis = 0;
                    void* da[ 1 ] = { &dis };
                    for ( void* r : sp.hidden_renderers ) {
                        if ( r == sp.own_renderer || !il2::unity_obj_alive( r ) ) continue;
                        if ( s_w.rend_get_enabled && il2::g_api.object_unbox ) {
                            auto* boxed = il2::invoke_safe( s_w.rend_get_enabled, r );
                            if ( boxed && !*static_cast<const std::uint8_t*>( il2::g_api.object_unbox( boxed ) ) )
                                continue;
                        }
                        il2::invoke_safe( s_w.rend_set_enabled, r, da );
                    }
                }
                if ( sp.is_local && first_person ) {
                    if ( il2::unity_obj_alive( sp.own_renderer ) && s_w.rend_get_shadow && s_w.rend_set_shadow ) {
                        std::uint32_t cur = 0, shadows_only = 3; // ShadowCastingMode.ShadowsOnly
                        if ( !boxed_u32( il2::invoke_safe( s_w.rend_get_shadow, sp.own_renderer ), cur ) || cur != shadows_only ) {
                            void* a[ 1 ] = { &shadows_only };
                            il2::invoke_safe( s_w.rend_set_shadow, sp.own_renderer, a );
                        }
                    }
                } else {
                    mirror_render_settings( sp );
                }
            }

            // Live transform adjustment ONLY when Scale / Height / Yaw Rotation changed
            for ( auto& sp : g_spawned_paks ) {
                if ( !il2::unity_obj_alive( sp.xf ) ) continue;
                if ( std::fabs( sp.applied_scale - g_cfg.pak_scale ) > 1e-4f ) {
                    unity_transform_set_scale( sp.xf, { g_cfg.pak_scale, g_cfg.pak_scale, g_cfg.pak_scale } );
                    sp.applied_scale = g_cfg.pak_scale;
                }
                if ( s_w.xf_set_local_pos && std::fabs( sp.applied_height - g_cfg.pak_height_off ) > 1e-4f ) {
                    il2::vec3 lp{ 0.0f, g_cfg.pak_height_off, 0.0f };
                    void* pa[ 1 ] = { &lp };
                    il2::invoke_safe( s_w.xf_set_local_pos, sp.xf, pa );
                    sp.applied_height = g_cfg.pak_height_off;
                }
                if ( s_w.xf_set_local_rot && std::fabs( sp.applied_yaw - g_cfg.pak_yaw_deg ) > 1e-3f ) {
                    il2::vec3 le{ 0.0f, g_cfg.pak_yaw_deg, 0.0f };
                    void* ra[ 1 ] = { &le };
                    il2::invoke_safe( s_w.xf_set_local_rot, sp.xf, ra );
                    sp.applied_yaw = g_cfg.pak_yaw_deg;
                }
            }

            if ( any_build_fail && g_spawned_paks.empty( ) ) {
                std::snprintf( g_pak_status_buf, sizeof( g_pak_status_buf ), "Build failed: %s", g_pak_build_diag );
            } else {
                const char* sh_label = "none";
                if ( !g_spawned_paks.empty( ) ) {
                    auto it = g_pak_asset_cache.find( g_spawned_paks.front( ).pak_idx );
                    if ( it != g_pak_asset_cache.end( ) && !it->second.shader_name.empty( ) )
                        sh_label = it->second.shader_name.c_str( );
                }
                std::snprintf( g_pak_status_buf, sizeof( g_pak_status_buf ), "Active: %zu model(s) [%s]", g_spawned_paks.size( ), sh_label );
            }
        }

        void restore_sky_backup_full( void* sc, void* ss, void* ml ) {
            if ( !g_sky_bk.captured || !il2::safe_ptr( ss ) ) return;
            il2::write_field( ss, s_w.ss_rot, g_sky_bk.skybox_rot );
            il2::write_field( ss, s_w.ss_color, g_sky_bk.skybox_col );
            il2::write_field<std::uint8_t>( ss, s_w.ss_enable_fog, g_sky_bk.enable_fog ? 1 : 0 );
            il2::write_field( ss, s_w.ss_fog_col, g_sky_bk.fog_col );
            il2::write_field( ss, s_w.ss_amb_int, g_sky_bk.ambient_int );
            il2::write_field( ss, s_w.ss_amb_sky, g_sky_bk.amb_sky );
            il2::write_field( ss, s_w.ss_amb_eq, g_sky_bk.amb_eq );
            il2::write_field( ss, s_w.ss_amb_gnd, g_sky_bk.amb_gnd );

            if ( s_w.rs_set_fog ) {
                std::uint8_t en = g_sky_bk.enable_fog ? 1 : 0;
                void* a[ 1 ] = { &en };
                il2::invoke_safe( s_w.rs_set_fog, nullptr, a );
            }
            if ( s_w.rs_set_fog_col ) {
                il2::color_t fc = g_sky_bk.fog_col;
                void* a[ 1 ] = { &fc };
                il2::invoke_safe( s_w.rs_set_fog_col, nullptr, a );
            }
            if ( s_w.rs_set_fog_den ) {
                float fd = g_sky_bk.fog_density;
                void* a[ 1 ] = { &fd };
                il2::invoke_safe( s_w.rs_set_fog_den, nullptr, a );
            }
            if ( s_w.rs_set_amb_light ) {
                il2::color_t al = g_sky_bk.amb_sky;
                void* a[ 1 ] = { &al };
                il2::invoke_safe( s_w.rs_set_amb_light, nullptr, a );
            }
            if ( il2::safe_ptr( ml ) ) {
                if ( s_w.light_set_shadows ) {
                    int sh = g_sky_bk.main_light_shadows;
                    void* a[ 1 ] = { &sh };
                    il2::invoke_safe( s_w.light_set_shadows, ml, a );
                }
                if ( s_w.light_set_col ) {
                    il2::color_t lc = g_sky_bk.main_light_col;
                    void* a[ 1 ] = { &lc };
                    il2::invoke_safe( s_w.light_set_col, ml, a );
                }
                if ( s_w.light_set_int ) {
                    float li = g_sky_bk.main_light_int;
                    void* a[ 1 ] = { &li };
                    il2::invoke_safe( s_w.light_set_int, ml, a );
                }
            }
            if ( g_sky_bk.has_light_rot && il2::safe_ptr( sc ) && s_w.sky_light_xf >= 0 ) {
                if ( void* lxf = il2::read_field<void*>( sc, s_w.sky_light_xf, nullptr ) )
                    unity_transform_set_rot( lxf, g_sky_bk.light_rot );
            }
            if ( il2::safe_ptr( sc ) ) {
                if ( s_w.sky_update_skybox ) il2::invoke_safe( s_w.sky_update_skybox, sc );
                if ( s_w.sky_update_fog ) il2::invoke_safe( s_w.sky_update_fog, sc );
                if ( s_w.sky_update_amb ) il2::invoke_safe( s_w.sky_update_amb, sc );
            }
        }

        void apply_atmosphere_and_camera( float ) {
            void* sc = g_sdk.h.sky_controller;
            if ( il2::safe_ptr( sc ) && s_w.sky_settings >= 0 ) {
                void* ss = il2::read_field<void*>( sc, s_w.sky_settings, nullptr );
                void* ml = ( s_w.sky_main_light >= 0 ) ? il2::read_field<void*>( sc, s_w.sky_main_light, nullptr ) : nullptr;

                if ( il2::safe_ptr( ss ) && ( !g_sky_bk.captured || g_sky_bk.sky_obj != ss ) ) {
                    g_sky_bk.captured = true;
                    g_sky_bk.sky_obj = ss;
                    g_sky_bk.skybox_rot = il2::read_field<float>( ss, s_w.ss_rot, 0.0f );
                    g_sky_bk.skybox_col = il2::read_field<il2::color_t>( ss, s_w.ss_color, { 0.5f, 0.5f, 0.6f, 1.0f } );
                    g_sky_bk.ambient_int = il2::read_field<float>( ss, s_w.ss_amb_int, 1.0f );
                    g_sky_bk.amb_sky = il2::read_field<il2::color_t>( ss, s_w.ss_amb_sky, { 0.5f, 0.5f, 0.6f, 1.0f } );
                    g_sky_bk.amb_eq = il2::read_field<il2::color_t>( ss, s_w.ss_amb_eq, { 0.4f, 0.4f, 0.4f, 1.0f } );
                    g_sky_bk.amb_gnd = il2::read_field<il2::color_t>( ss, s_w.ss_amb_gnd, { 0.3f, 0.3f, 0.3f, 1.0f } );
                    g_sky_bk.enable_fog = il2::read_field<std::uint8_t>( ss, s_w.ss_enable_fog, 1 ) != 0;
                    g_sky_bk.fog_col = il2::read_field<il2::color_t>( ss, s_w.ss_fog_col, { 0.5f, 0.5f, 0.5f, 1.0f } );
                    if ( s_w.rs_get_fog_den && il2::g_api.object_unbox ) {
                        if ( auto* o = il2::invoke_safe( s_w.rs_get_fog_den, nullptr ) )
                            g_sky_bk.fog_density = *reinterpret_cast<const float*>( il2::g_api.object_unbox( o ) );
                    }
                    if ( il2::safe_ptr( ml ) && s_w.light_get_int && s_w.light_get_shadows && il2::g_api.object_unbox ) {
                        if ( auto* o = il2::invoke_safe( s_w.light_get_int, ml ) )
                            g_sky_bk.main_light_int = *reinterpret_cast< const float* >( il2::g_api.object_unbox( o ) );
                        if ( auto* o = il2::invoke_safe( s_w.light_get_col, ml ) )
                            g_sky_bk.main_light_col = *reinterpret_cast< const il2::color_t* >( il2::g_api.object_unbox( o ) );
                        if ( auto* o = il2::invoke_safe( s_w.light_get_shadows, ml ) )
                            g_sky_bk.main_light_shadows = *reinterpret_cast< const int* >( il2::g_api.object_unbox( o ) );
                    }
                    if ( s_w.sky_light_xf >= 0 ) {
                        if ( void* lxf = il2::read_field<void*>( sc, s_w.sky_light_xf, nullptr ) )
                            g_sky_bk.has_light_rot = unity_transform_get_rot( lxf, g_sky_bk.light_rot );
                    }
                    s_w.anim_sky_rot = g_sky_bk.skybox_rot;
                }

                if ( il2::safe_ptr( ss ) ) {
                    const bool atmo_active =
                        ( g_cfg.atmo_preset != 0 ) || g_cfg.custom_sky ||
                        ( g_cfg.fog_mode != 0 ) || g_cfg.fullbright || g_cfg.disable_shadows ||
                        g_cfg.custom_world_light || g_cfg.custom_sun;

                    if ( !atmo_active ) {
                        if ( s_w.was_atmo_active && g_sky_bk.captured ) {
                            restore_sky_backup_full( sc, ss, ml );
                            s_w.was_atmo_active = false;
                            s_w.last_atmo_ss = nullptr;
                        }
                    } else {
                        s_w.was_atmo_active = true;

                        const std::uint64_t now_ms = GetTickCount64( );
                        const bool is_animated = ( g_cfg.atmo_preset == 6 ) || ( ( g_cfg.custom_sky || g_cfg.atmo_preset == 8 ) && std::fabs( g_cfg.sky_spin_speed ) > 0.01f );
                        std::uint64_t h = 14695981039346656037ULL;
                        auto mix_bytes = [&]( const void* p, std::size_t n ) {
                            const auto* b = static_cast<const std::uint8_t*>( p );
                            for ( std::size_t i = 0; i < n; ++i ) { h ^= b[ i ]; h *= 1099511628211ULL; }
                        };
                        mix_bytes( &g_cfg.atmo_preset, sizeof( g_cfg.atmo_preset ) );
                        mix_bytes( &g_cfg.custom_sky, sizeof( g_cfg.custom_sky ) );
                        mix_bytes( g_cfg.sky_tint, sizeof( g_cfg.sky_tint ) );
                        mix_bytes( &g_cfg.sky_brightness, sizeof( g_cfg.sky_brightness ) );
                        mix_bytes( &g_cfg.sky_rotation, sizeof( g_cfg.sky_rotation ) );
                        mix_bytes( &g_cfg.sky_spin_speed, sizeof( g_cfg.sky_spin_speed ) );
                        mix_bytes( &g_cfg.sky_sync_light, sizeof( g_cfg.sky_sync_light ) );
                        mix_bytes( &g_cfg.fog_mode, sizeof( g_cfg.fog_mode ) );
                        mix_bytes( g_cfg.fog_color, sizeof( g_cfg.fog_color ) );
                        mix_bytes( &g_cfg.fog_density, sizeof( g_cfg.fog_density ) );
                        mix_bytes( &g_cfg.fullbright, sizeof( g_cfg.fullbright ) );
                        mix_bytes( &g_cfg.disable_shadows, sizeof( g_cfg.disable_shadows ) );
                        mix_bytes( &g_cfg.custom_world_light, sizeof( g_cfg.custom_world_light ) );
                        mix_bytes( g_cfg.world_light_col, sizeof( g_cfg.world_light_col ) );
                        mix_bytes( &g_cfg.world_light_int, sizeof( g_cfg.world_light_int ) );
                        mix_bytes( &g_cfg.custom_sun, sizeof( g_cfg.custom_sun ) );
                        mix_bytes( g_cfg.sun_col, sizeof( g_cfg.sun_col ) );
                        mix_bytes( &g_cfg.sun_int, sizeof( g_cfg.sun_int ) );
                        mix_bytes( &g_cfg.sun_pitch, sizeof( g_cfg.sun_pitch ) );
                        mix_bytes( &g_cfg.sun_yaw, sizeof( g_cfg.sun_yaw ) );

                        const bool need_apply = ( s_w.last_atmo_ss != ss ) || ( h != s_w.last_atmo_hash ) ||
                                                ( is_animated && ( now_ms - s_w.last_anim_atmo_ms ) >= 50 );
                        if ( need_apply ) {
                            const float elapsed_s = ( s_w.last_anim_atmo_ms > 0 && now_ms > s_w.last_anim_atmo_ms )
                                ? std::min( 0.5f, static_cast<float>( now_ms - s_w.last_anim_atmo_ms ) * 0.001f )
                                : 0.05f;
                            if ( h != s_w.last_atmo_hash )
                                s_w.anim_sky_rot = g_cfg.sky_rotation;
                            s_w.last_atmo_ss = ss;
                            s_w.last_atmo_hash = h;
                            s_w.last_anim_atmo_ms = now_ms;

                            il2::color_t sky_col = g_sky_bk.skybox_col;
                            float amb_i = g_sky_bk.ambient_int;
                            const float t_sec = static_cast< float >( now_ms ) * 0.001f;

                            switch ( g_cfg.atmo_preset ) {
                            case 1: sky_col = { 0.05f, 0.07f, 0.16f, 1.0f }; amb_i = 0.35f; break; // Night
                            case 2: sky_col = { 0.18f, 0.04f, 0.35f, 1.0f }; amb_i = 1.20f; break; // Cyberpunk
                            case 3: sky_col = { 0.10f, 0.03f, 0.03f, 1.0f }; amb_i = 0.45f; break; // Eclipse
                            case 4: sky_col = { 0.95f, 0.42f, 0.16f, 1.0f }; amb_i = 1.15f; break; // Sunset
                            case 5: sky_col = { 0.95f, 0.58f, 0.78f, 1.0f }; amb_i = 1.25f; break; // Sakura
                            case 6: // Chroma
                                sky_col = { 0.5f + 0.5f * std::sin( t_sec ), 0.5f + 0.5f * std::sin( t_sec + 2.0f ), 0.5f + 0.5f * std::sin( t_sec + 4.0f ), 1.0f };
                                amb_i = 1.2f;
                                break;
                            case 7: sky_col = { 0.55f, 0.65f, 0.80f, 1.0f }; amb_i = 1.6f; break; // Clean FPS
                            case 8: // Custom
                            default: break;
                            }

                            if ( g_cfg.custom_sky || g_cfg.atmo_preset == 8 ) {
                                sky_col = { g_cfg.sky_tint[ 0 ] * g_cfg.sky_brightness,
                                            g_cfg.sky_tint[ 1 ] * g_cfg.sky_brightness,
                                            g_cfg.sky_tint[ 2 ] * g_cfg.sky_brightness, 1.0f };
                                if ( std::fabs( g_cfg.sky_spin_speed ) > 0.01f )
                                    s_w.anim_sky_rot = std::fmod( s_w.anim_sky_rot + g_cfg.sky_spin_speed * elapsed_s, 360.0f );
                                else
                                    s_w.anim_sky_rot = g_cfg.sky_rotation;
                                il2::write_field( ss, s_w.ss_rot, s_w.anim_sky_rot );
                            } else {
                                il2::write_field( ss, s_w.ss_rot, g_sky_bk.skybox_rot );
                            }
                            il2::write_field( ss, s_w.ss_color, sky_col );

                            // Fog modes
                            if ( g_cfg.fog_mode == 1 || g_cfg.atmo_preset == 7 ) {
                                il2::write_field<std::uint8_t>( ss, s_w.ss_enable_fog, 0 );
                                if ( s_w.rs_set_fog ) { std::uint8_t off = 0; void* a[ 1 ] = { &off }; il2::invoke_safe( s_w.rs_set_fog, nullptr, a ); }
                            } else if ( g_cfg.fog_mode == 2 || g_cfg.fog_mode == 3 ) {
                                il2::write_field<std::uint8_t>( ss, s_w.ss_enable_fog, 1 );
                                il2::color_t fc = ( g_cfg.fog_mode == 3 ) ? sky_col
                                    : il2::color_t{ g_cfg.fog_color[ 0 ], g_cfg.fog_color[ 1 ], g_cfg.fog_color[ 2 ], 1.0f };
                                il2::write_field( ss, s_w.ss_fog_col, fc );
                                if ( s_w.rs_set_fog ) { std::uint8_t on = 1; void* a[ 1 ] = { &on }; il2::invoke_safe( s_w.rs_set_fog, nullptr, a ); }
                                if ( s_w.rs_set_fog_col ) { void* a[ 1 ] = { &fc }; il2::invoke_safe( s_w.rs_set_fog_col, nullptr, a ); }
                                if ( s_w.rs_set_fog_den ) { float fd = g_cfg.fog_density; void* a[ 1 ] = { &fd }; il2::invoke_safe( s_w.rs_set_fog_den, nullptr, a ); }
                            } else {
                                il2::write_field<std::uint8_t>( ss, s_w.ss_enable_fog, g_sky_bk.enable_fog ? 1 : 0 );
                                il2::write_field( ss, s_w.ss_fog_col, g_sky_bk.fog_col );
                                if ( s_w.rs_set_fog ) { std::uint8_t en = g_sky_bk.enable_fog ? 1 : 0; void* a[ 1 ] = { &en }; il2::invoke_safe( s_w.rs_set_fog, nullptr, a ); }
                                if ( s_w.rs_set_fog_col ) { il2::color_t fc = g_sky_bk.fog_col; void* a[ 1 ] = { &fc }; il2::invoke_safe( s_w.rs_set_fog_col, nullptr, a ); }
                                if ( s_w.rs_set_fog_den ) { float fd = g_sky_bk.fog_density; void* a[ 1 ] = { &fd }; il2::invoke_safe( s_w.rs_set_fog_den, nullptr, a ); }
                            }

                            // Fullbright & Custom World Lighting
                            if ( g_cfg.fullbright ) {
                                il2::color_t bright{ 1.0f, 1.0f, 1.0f, 1.0f };
                                il2::write_field( ss, s_w.ss_amb_sky, bright );
                                il2::write_field( ss, s_w.ss_amb_eq, bright );
                                il2::write_field( ss, s_w.ss_amb_gnd, bright );
                                il2::write_field( ss, s_w.ss_amb_int, 2.5f );
                                if ( s_w.rs_set_amb_light ) { void* a[ 1 ] = { &bright }; il2::invoke_safe( s_w.rs_set_amb_light, nullptr, a ); }
                            } else if ( g_cfg.custom_world_light || g_cfg.atmo_preset != 0 ) {
                                il2::color_t wc = g_cfg.custom_world_light
                                    ? il2::color_t{ g_cfg.world_light_col[ 0 ], g_cfg.world_light_col[ 1 ], g_cfg.world_light_col[ 2 ], 1.0f }
                                    : sky_col;
                                float wi = g_cfg.custom_world_light ? g_cfg.world_light_int : amb_i;
                                il2::write_field( ss, s_w.ss_amb_sky, wc );
                                il2::write_field( ss, s_w.ss_amb_eq, g_sky_bk.amb_eq );
                                il2::write_field( ss, s_w.ss_amb_gnd, g_sky_bk.amb_gnd );
                                il2::write_field( ss, s_w.ss_amb_int, wi );
                                if ( s_w.rs_set_amb_light ) { void* a[ 1 ] = { &wc }; il2::invoke_safe( s_w.rs_set_amb_light, nullptr, a ); }
                            } else {
                                il2::write_field( ss, s_w.ss_amb_sky, g_sky_bk.amb_sky );
                                il2::write_field( ss, s_w.ss_amb_eq, g_sky_bk.amb_eq );
                                il2::write_field( ss, s_w.ss_amb_gnd, g_sky_bk.amb_gnd );
                                il2::write_field( ss, s_w.ss_amb_int, g_sky_bk.ambient_int );
                                if ( s_w.rs_set_amb_light ) { il2::color_t al = g_sky_bk.amb_sky; void* a[ 1 ] = { &al }; il2::invoke_safe( s_w.rs_set_amb_light, nullptr, a ); }
                            }

                            // Shadows & Sun
                            if ( il2::safe_ptr( ml ) ) {
                                if ( s_w.light_set_shadows ) {
                                    int sh = ( g_cfg.disable_shadows || g_cfg.atmo_preset == 7 ) ? 0 : g_sky_bk.main_light_shadows;
                                    void* a[ 1 ] = { &sh };
                                    il2::invoke_safe( s_w.light_set_shadows, ml, a );
                                }
                                if ( g_cfg.custom_sun || ( g_cfg.custom_sky && g_cfg.sky_sync_light ) ) {
                                    il2::color_t sc_col = g_cfg.custom_sun
                                        ? il2::color_t{ g_cfg.sun_col[ 0 ], g_cfg.sun_col[ 1 ], g_cfg.sun_col[ 2 ], 1.0f }
                                        : sky_col;
                                    float si = g_cfg.custom_sun ? g_cfg.sun_int : g_sky_bk.main_light_int;
                                    if ( s_w.light_set_col ) { void* a[ 1 ] = { &sc_col }; il2::invoke_safe( s_w.light_set_col, ml, a ); }
                                    if ( s_w.light_set_int ) { void* a[ 1 ] = { &si }; il2::invoke_safe( s_w.light_set_int, ml, a ); }
                                } else {
                                    if ( s_w.light_set_col ) { il2::color_t lc = g_sky_bk.main_light_col; void* a[ 1 ] = { &lc }; il2::invoke_safe( s_w.light_set_col, ml, a ); }
                                    if ( s_w.light_set_int ) { float li = g_sky_bk.main_light_int; void* a[ 1 ] = { &li }; il2::invoke_safe( s_w.light_set_int, ml, a ); }
                                }
                                if ( s_w.sky_light_xf >= 0 ) {
                                    if ( void* lxf = il2::read_field<void*>( sc, s_w.sky_light_xf, nullptr ) ) {
                                        if ( g_cfg.custom_sun ) {
                                            const float p = g_cfg.sun_pitch * 0.5f * 0.01745329f;
                                            const float y = g_cfg.sun_yaw * 0.5f * 0.01745329f;
                                            il2::quat q{
                                                std::sin( p ) * std::cos( y ),
                                                std::cos( p ) * std::sin( y ),
                                                -std::sin( p ) * std::sin( y ),
                                                std::cos( p ) * std::cos( y )
                                            };
                                            unity_transform_set_rot( lxf, q );
                                        } else if ( g_sky_bk.has_light_rot ) {
                                            unity_transform_set_rot( lxf, g_sky_bk.light_rot );
                                        }
                                    }
                                }
                            }

                            if ( s_w.sky_update_skybox ) il2::invoke_safe( s_w.sky_update_skybox, sc );
                            if ( s_w.sky_update_fog ) il2::invoke_safe( s_w.sky_update_fog, sc );
                            if ( s_w.sky_update_amb ) il2::invoke_safe( s_w.sky_update_amb, sc );
                        }
                    }
                }
            }

            // Camera FOV & Screen Stretch (with clean restore when toggled off)
            void* cam = g_sdk.cam.unity_cam;
            if ( il2::safe_ptr( cam ) ) {
                if ( g_cfg.override_fov && s_w.cam_set_fov ) {
                    if ( !g_fov_was_on && s_w.cam_get_fov && il2::g_api.object_unbox ) {
                        if ( auto* o = il2::invoke_safe( s_w.cam_get_fov, cam ) )
                            g_orig_fov = *reinterpret_cast<const float*>( il2::g_api.object_unbox( o ) );
                    }
                    float f = g_cfg.camera_fov;
                    void* a[ 1 ] = { &f };
                    il2::invoke_safe( s_w.cam_set_fov, cam, a );
                    g_fov_was_on = true;
                } else if ( g_fov_was_on && s_w.cam_set_fov ) {
                    float f = g_orig_fov;
                    void* a[ 1 ] = { &f };
                    il2::invoke_safe( s_w.cam_set_fov, cam, a );
                    g_fov_was_on = false;
                }

                if ( g_cfg.stretch_mode > 0 && s_w.cam_set_aspect ) {
                    if ( g_last_stretch_cam != cam || g_last_stretch_mode != g_cfg.stretch_mode ||
                         ( g_cfg.stretch_mode == 5 && std::fabs( g_last_stretch_custom - g_cfg.stretch_custom ) > 1e-4f ) ) {
                        float ar = 16.0f / 9.0f;
                        switch ( g_cfg.stretch_mode ) {
                        case 1: ar = 4.0f / 3.0f; break;
                        case 2: ar = 5.0f / 4.0f; break;
                        case 3: ar = 16.0f / 10.0f; break;
                        case 4: ar = 21.0f / 9.0f; break;
                        case 5: ar = std::clamp( g_cfg.stretch_custom, 0.5f, 4.0f ); break;
                        }
                        void* a[ 1 ] = { &ar };
                        il2::invoke_safe( s_w.cam_set_aspect, cam, a );
                        g_last_stretch_cam = cam;
                        g_last_stretch_mode = g_cfg.stretch_mode;
                        g_last_stretch_custom = g_cfg.stretch_custom;
                    }
                } else if ( g_last_stretch_mode > 0 ) {
                    if ( s_w.cam_reset_aspect )
                        il2::invoke_safe( s_w.cam_reset_aspect, cam );
                    g_last_stretch_mode = 0;
                    g_last_stretch_cam = nullptr;
                }
            } else {
                g_fov_was_on = false;
                g_last_stretch_cam = nullptr;
            }
        }

        void apply_fast_loot_and_freecam( float dt ) {
            if ( g_cfg.fast_loot && il2::safe_ptr( g_sdk.h.local_char_model ) && s_w.bcm_data >= 0 ) {
                void* dm = il2::read_field<void*>( g_sdk.h.local_char_model, s_w.bcm_data, nullptr );
                void* cd = il2::safe_ptr( dm ) ? il2::read_field<void*>( dm, s_w.bcd_common, nullptr ) : nullptr;
                if ( il2::safe_ptr( cd ) && s_w.cc_prolonged_id >= 0 && s_w.cc_prolonged_end >= 0 ) {
                    const auto eid = il2::read_field<std::uint64_t>( cd, s_w.cc_prolonged_id, 0 );
                    const float end_ts = il2::read_field<float>( cd, s_w.cc_prolonged_end, 0.0f );
                    if ( eid != 0 && end_ts > g_sdk.h.server_now ) {
                        if ( eid != g_last_prolonged_id || std::fabs( end_ts - g_last_prolonged_end ) > 0.25f ) {
                            const float rem = end_ts - g_sdk.h.server_now;
                            const float fast_end = g_sdk.h.server_now + rem / ( std::max )( 1.0f, g_cfg.fast_loot_mult );
                            il2::write_field( cd, s_w.cc_prolonged_end, fast_end );
                            g_last_prolonged_id = eid;
                            g_last_prolonged_end = fast_end;
                        }
                    } else {
                        g_last_prolonged_id = 0;
                    }
                }
            }

            if ( g_cfg.freecam && il2::safe_ptr( g_sdk.cam.unity_cam ) ) {
                void* cam_xf = unity_component_get_transform( g_sdk.cam.unity_cam );
                if ( cam_xf ) {
                    if ( !g_freecam_was_on ) {
                        g_freecam_was_on = true;
                        unity_transform_get_pos( cam_xf, g_freecam_pos );
                        g_freecam_orig_pos = g_freecam_pos;
                    }
                    if ( !g_cfg.menu_open ) {
                        const float spd = g_cfg.freecam_speed * ( rr::is_vk_down( VK_SHIFT ) ? 2.5f : 1.0f ) * dt;
                        if ( rr::is_vk_down( 'W' ) ) {
                            g_freecam_pos.x += g_sdk.cam.fwd.x * spd;
                            g_freecam_pos.y += g_sdk.cam.fwd.y * spd;
                            g_freecam_pos.z += g_sdk.cam.fwd.z * spd;
                        }
                        if ( rr::is_vk_down( 'S' ) ) {
                            g_freecam_pos.x -= g_sdk.cam.fwd.x * spd;
                            g_freecam_pos.y -= g_sdk.cam.fwd.y * spd;
                            g_freecam_pos.z -= g_sdk.cam.fwd.z * spd;
                        }
                        if ( rr::is_vk_down( 'D' ) ) {
                            g_freecam_pos.x += g_sdk.cam.right.x * spd;
                            g_freecam_pos.z += g_sdk.cam.right.z * spd;
                        }
                        if ( rr::is_vk_down( 'A' ) ) {
                            g_freecam_pos.x -= g_sdk.cam.right.x * spd;
                            g_freecam_pos.z -= g_sdk.cam.right.z * spd;
                        }
                        if ( rr::is_vk_down( VK_SPACE ) ) g_freecam_pos.y += spd;
                        if ( rr::is_vk_down( VK_CONTROL ) ) g_freecam_pos.y -= spd;
                    }
                    unity_transform_set_pos( cam_xf, g_freecam_pos );
                }
            } else if ( g_freecam_was_on ) {
                if ( il2::safe_ptr( g_sdk.cam.unity_cam ) ) {
                    if ( void* cam_xf = unity_component_get_transform( g_sdk.cam.unity_cam ) )
                        unity_transform_set_pos( cam_xf, g_freecam_orig_pos );
                }
                g_freecam_was_on = false;
            }
        }

        // CustomizationData fields are IPrimitiveData<TDescription> holder objects (replicated data), so items are
        // changed through holder.set_Value(description) - never by writing into the object's memory.
        void* holder_get( void* holder ) {
            auto* hc = il2::safe_get_class( holder );
            return hc ? il2::invoke_safe( il2::find_method( hc, "get_Value", 0 ), holder ) : nullptr;
        }

        void holder_set( void* holder, void* value ) {
            auto* hc = il2::safe_get_class( holder );
            if ( !hc ) return;
            void* a[ 1 ] = { value };
            il2::invoke_safe( il2::find_method( hc, "set_Value", 1 ), holder, a );
        }

        // Sets want (or the captured original when want is null). Only replaces a value of the same class, so a male
        // body never lands in the FBody holder and nothing is written into an unexpected type.
        void holder_apply( void* holder, void* want, void* original ) {
            void* target = want ? want : original;
            if ( !il2::safe_get_class( holder ) || !il2::safe_get_class( target ) ) return;
            void* cur = holder_get( holder );
            if ( cur == target ) return;
            if ( il2::safe_get_class( cur ) && il2::safe_get_class( cur ) != il2::safe_get_class( target ) ) return;
            holder_set( holder, target );
        }

        void* cd_holder( void* cd, const char* field ) {
            const auto off = il2::get_field_offset( il2::safe_get_class( cd ), field );
            return off >= 0 ? il2::read_field<void*>( cd, off, nullptr ) : nullptr;
        }

        // Bumps the lobby's customization version so the lobby character rebuilds from the changed data
        // (GameModel.<GlobalModel>.<RegionUserCustomizationVersionModel>.Inc()).
        void bump_lobby_customization_version( ) {
            void* gm = g_sdk.h.game_model;
            if ( !il2::safe_get_class( gm ) ) return;
            const auto off_global = il2::get_field_offset( il2::safe_get_class( gm ), "<GlobalModel>k__BackingField" );
            void* global = off_global >= 0 ? il2::read_field<void*>( gm, off_global, nullptr ) : nullptr;
            if ( !il2::safe_get_class( global ) ) return;
            const auto off_ver = il2::get_field_offset( il2::safe_get_class( global ), "<RegionUserCustomizationVersionModel>k__BackingField" );
            void* ver = off_ver >= 0 ? il2::read_field<void*>( global, off_ver, nullptr ) : nullptr;
            if ( auto* vc = il2::safe_get_class( ver ) ) il2::invoke_safe( il2::find_method( vc, "Inc", 0 ), ver );
        }

        // ---- In-match cosmetics: visual only ----
        // In a match the outfit data is server-synced (changing it crashed the game), so only the drawn character is
        // changed: load the item's 3D content, put it into the local CharacterCustomizationView's view model with the
        // game's own SetBody/SetMask/SetBag, then call view.Customize. Nothing is written to synced data.
        // No managed pointers are kept between ticks except item views/descriptions (owned by loaded game assets).
        struct match_cos_state {
            std::uint64_t next_ms = 0;
            bool overridden[ 3 ]{}; // suit, mask, bag currently drawn by us
            // Compared only, never dereferenced: what the view model held right after our Set*, and the source lods.
            void* seen[ 3 ]{};
            void* src[ 3 ]{};
        } g_match_cos;

        void* cosmetic_view( cosmetic_slot slot, int idx ) {
            if ( idx < 0 || !g_catalogs_ready.load( ) ) return nullptr;
            if ( slot == cosmetic_slot::suit && g_local_female.load( ) ) slot = cosmetic_slot::suit_female;
            const int s = static_cast<int>( slot );
            for ( std::size_t i = 0; i < g_cos_items[ s ].size( ) && i < g_cos_views[ s ].size( ); ++i )
                if ( g_cos_items[ s ][ i ].index == idx ) return g_cos_views[ s ][ i ];
            return nullptr;
        }

        void* obj_field( void* obj, const char* name ) {
            const auto off = il2::get_field_offset( il2::safe_get_class( obj ), name );
            return off >= 0 ? il2::read_field<void*>( obj, off, nullptr ) : nullptr;
        }

        il2::vec3 vec_field( void* obj, const char* name, il2::vec3 fallback = {} ) {
            const auto off = il2::get_field_offset( il2::safe_get_class( obj ), name );
            return off >= 0 ? il2::read_field<il2::vec3>( obj, off, fallback ) : fallback;
        }

        // The item's 3D content asset (CharacterBodyContent / MaskContent / BagContent), or null while it loads.
        // Uses the same async Load() the Skin Center uses; the load is requested once and polled afterwards.
        void* item_content( void* view ) {
            auto* vc = il2::safe_get_class( view );
            if ( !vc ) return nullptr;
            void* lc = il2::invoke_safe( il2::find_method( vc, "get_Content", 0 ), view );
            auto* lcc = il2::safe_get_class( lc );
            if ( !lcc ) return nullptr;
            auto* boxed = il2::invoke_safe( il2::find_method( lcc, "get_IsLoaded", 0 ), lc );
            if ( boxed && *static_cast<const bool*>( il2::g_api.object_unbox( boxed ) ) )
                return il2::invoke_safe( il2::find_method( lcc, "get_Value", 0 ), lc );
            static std::unordered_map<void*, std::uint64_t> s_requested; // keyed only, never dereferenced
            const std::uint64_t now = GetTickCount64( );
            if ( auto it = s_requested.find( lc ); it == s_requested.end( ) || now - it->second > 10000 ) {
                s_requested[ lc ] = now;
                il2::invoke_safe( il2::find_method( lcc, "Load", 0 ), lc );
            }
            return nullptr;
        }

        void* local_customization_view( ) {
            static il2::Il2CppClass* k = il2::find_class( "Game.Global.SkinCenter.Customization.Views", "CharacterCustomizationView" );
            static const il2::MethodInfo* m_find = s_w.cls_go
                ? il2::find_method_with_param_type( s_w.cls_go, "GetComponentInChildren", 2, 0, "System.Type" ) : nullptr;
            void* lcv = g_sdk.h.local_char_view;
            if ( !k || !m_find || !s_w.comp_get_go || !il2::safe_get_class( lcv ) ) return nullptr;
            void* go = il2::invoke_safe( s_w.comp_get_go, lcv );
            void* type = il2::get_system_type( k );
            if ( !il2::safe_get_class( go ) || !type ) return nullptr;
            std::uint8_t inactive = 1;
            void* a[ 2 ] = { type, &inactive };
            void* cv = il2::invoke_safe( m_find, go, a );
            return il2::safe_get_class( cv ) == k ? cv : nullptr;
        }

        // Asks the game to redraw the local character from its real data (used to undo our visual override).
        void bump_battle_customization_version( ) {
            void* ch = g_sdk.h.local_char_model;
            if ( !il2::safe_get_class( ch ) || s_w.bcm_cust_ver < 0 || !s_w.cust_ver_inc ) return;
            if ( void* cv = il2::read_field<void*>( ch, s_w.bcm_cust_ver, nullptr ); il2::safe_get_class( cv ) )
                il2::invoke_safe( s_w.cust_ver_inc, cv );
        }

        void tick_match_cosmetics( ) {
            if ( !g_sdk.h.in_battle ) {
                g_match_cos = {};
                return;
            }
            const std::uint64_t now = GetTickCount64( );
            if ( now < g_match_cos.next_ms ) return;
            g_match_cos.next_ms = now + 200;
            update_local_sex( );

            void* want[ 3 ] = { cosmetic_view( cosmetic_slot::suit, g_cfg.cos_suit_idx ),
                                cosmetic_view( cosmetic_slot::mask, g_cfg.cos_mask_idx ),
                                cosmetic_view( cosmetic_slot::bag, g_cfg.cos_bag_idx ) };

            // A slot switched back to Default: let the game redraw the real outfit (it then re-applies any other slots).
            for ( int s = 0; s < 3; ++s ) {
                if ( g_match_cos.overridden[ s ] && !want[ s ] ) {
                    g_match_cos = {};
                    g_match_cos.next_ms = now + 200;
                    bump_battle_customization_version( );
                    return;
                }
            }
            if ( !want[ 0 ] && !want[ 1 ] && !want[ 2 ] ) return;

            void* cv = local_customization_view( );
            if ( !cv ) return;
            void* vm = obj_field( cv, "_model" );
            void* color = obj_field( cv, "_customizationColorModel" );
            auto* vmc = il2::safe_get_class( vm );
            if ( !vmc ) return;

            // Re-apply when the game redrew the slot itself (view model changed) or a different item was picked.
            auto needs_apply = [&]( int s, void* vm_cur, void* lods ) { return vm_cur != g_match_cos.seen[ s ] || lods != g_match_cos.src[ s ]; };
            auto mark_applied = [&]( int s, void* vm_now, void* lods ) { g_match_cos.seen[ s ] = vm_now; g_match_cos.src[ s ] = lods; };
            bool changed = false;
            if ( void* c = want[ 0 ] ? item_content( want[ 0 ] ) : nullptr ) { // suit: CharacterBodyContent
                void* mats = obj_field( c, "Materials" );
                void* lods = obj_field( c, "Lods" );
                if ( il2::safe_get_class( mats ) && il2::safe_get_class( lods ) && needs_apply( 0, obj_field( vm, "_bodyMeshLods" ), lods ) ) {
                    void* a[ 2 ] = { mats, lods };
                    il2::invoke_safe( il2::find_method( vmc, "SetBody", 2 ), vm, a );
                    changed = g_match_cos.overridden[ 0 ] = true;
                    mark_applied( 0, obj_field( vm, "_bodyMeshLods" ), lods );
                }
            }
            if ( void* c = want[ 1 ] ? item_content( want[ 1 ] ) : nullptr ) { // mask: CharacterMaskContent
                void* mats = obj_field( c, "Materials" );
                void* lods = obj_field( c, "Lods" );
                if ( il2::safe_get_class( mats ) && il2::safe_get_class( lods ) && needs_apply( 1, obj_field( vm, "_maskMeshLods" ), lods ) ) {
                    il2::vec3 pos = vec_field( vm, "<MaskPosition>k__BackingField" );
                    il2::vec3 scale = vec_field( vm, "<MaskScale>k__BackingField" );
                    if ( scale.x == 0.0f && scale.y == 0.0f && scale.z == 0.0f ) scale = { 1.0f, 1.0f, 1.0f };
                    void* a[ 4 ] = { mats, lods, &pos, &scale };
                    il2::invoke_safe( il2::find_method( vmc, "SetMask", 4 ), vm, a );
                    changed = g_match_cos.overridden[ 1 ] = true;
                    mark_applied( 1, obj_field( vm, "_maskMeshLods" ), lods );
                }
            }
            if ( void* c = want[ 2 ] ? item_content( want[ 2 ] ) : nullptr ) { // bag: CharacterBagContent
                void* mat = obj_field( c, "BagMaterial" );
                void* lods = obj_field( c, "Lods" );
                if ( il2::safe_get_class( mat ) && il2::safe_get_class( lods ) && needs_apply( 2, obj_field( vm, "_bagMeshLods" ), lods ) ) {
                    il2::vec3 body_off = vec_field( vm, "<BodyBagPositionOffset>k__BackingField" );
                    il2::vec3 bag_pos = vec_field( want[ 2 ], "<BagPositionOffset>k__BackingField" );
                    il2::vec3 bag_rot = vec_field( want[ 2 ], "<BagEulerAngles>k__BackingField" );
                    il2::vec3 key_pos = vec_field( want[ 2 ], "<KeychainPositionOffset>k__BackingField" );
                    void* a[ 6 ] = { mat, lods, &body_off, &bag_pos, &bag_rot, &key_pos };
                    il2::invoke_safe( il2::find_method( vmc, "SetBag", 6 ), vm, a );
                    changed = g_match_cos.overridden[ 2 ] = true;
                    mark_applied( 2, obj_field( vm, "_bagMeshLods" ), lods );
                }
            }

            if ( changed ) {
                void* a[ 2 ] = { vm, color };
                il2::invoke_safe( il2::find_method( il2::safe_get_class( cv ), "Customize", 2 ), cv, a );
            }
        }

        // ---- Car skins: visual only ----
        // Cars are built from CarViewDescriptions (car id -> CarViewDescription: prefab, effects, view tuning). Pointing
        // every entry at the chosen skin's view description makes the game itself build each newly spawned car with that
        // model (wheels, doors, lights and seats wired by its own CreateCar). Cars already built keep their model until
        // they respawn. Originals are kept (they stay referenced by the asset's List) and restored on Default/unload.
        struct car_skin_state {
            std::string applied_id;                         // chosen car id currently mapped
            std::unordered_map<std::string, void*> originals; // car id -> original CarViewDescription
            std::unordered_map<std::string, void*> hybrids;   // car id -> our copy (alive while held by the dictionary)
            std::uint64_t next_check_ms = 0;
            int last_cfg = -2;
        } g_car_skin;

        // A copy of the car's own CarViewDescription with only the model swapped in from the chosen skin. Engine, gear,
        // seat and handling data must stay the real car's: game logic (CarEngineModelUpdater) indexes them by the real
        // car's gearbox, and the whole-entry swap threw IndexOutOfRangeException.
        void* make_hybrid_car_view( void* orig, void* skin ) {
            using size_fn = std::uint32_t ( * )( il2::Il2CppClass* );
            static const auto inst_size = reinterpret_cast<size_fn>( GetProcAddress( il2::g_api.game_assembly, "il2cpp_class_instance_size" ) );
            auto* k = il2::safe_get_class( orig );
            if ( !k || il2::safe_get_class( skin ) != k || !inst_size || !il2::g_api.object_new || !il2::g_api.array_new ) return nullptr;
            const std::uint32_t size = inst_size( k );
            if ( size <= 0x10 || size > 0x1000 ) return nullptr;
            void* copy = il2::g_api.object_new( k );
            if ( !copy ) return nullptr;
            std::memcpy( static_cast<std::uint8_t*>( copy ) + 0x10, static_cast<const std::uint8_t*>( orig ) + 0x10, size - 0x10 );

            const auto off_prefab = il2::get_field_offset( k, "_prefab" );
            const auto off_view = il2::get_field_offset( k, "<EntityView>k__BackingField" );
            const auto off_content = il2::get_field_offset( k, "<Content>k__BackingField" );
            if ( off_prefab < 0 || off_view < 0 || off_content < 0 ) return nullptr;
            void* orig_view = il2::read_field<void*>( orig, off_view, nullptr );
            void* skin_view = il2::read_field<void*>( skin, off_view, nullptr );
            if ( !il2::safe_get_class( skin_view ) ) return nullptr;
            il2::write_field( copy, off_prefab, il2::read_field<void*>( skin, off_prefab, nullptr ) );
            il2::write_field( copy, off_view, skin_view );

            // Loading scope: same contents as the real car, with its model replaced by the skin's model.
            std::vector<void*> contents;
            void* orig_arr = il2::read_field<void*>( orig, off_content, nullptr );
            il2::read_cs_array_ptrs( orig_arr, contents );
            auto* elem = ( il2::safe_get_class( orig_arr ) && il2::g_api.class_get_element_class )
                ? il2::g_api.class_get_element_class( il2::safe_get_class( orig_arr ) ) : nullptr;
            if ( !elem ) return nullptr;
            bool replaced = false;
            for ( auto& c : contents ) if ( c == orig_view ) { c = skin_view; replaced = true; }
            if ( !replaced ) contents.push_back( skin_view );
            auto* arr = il2::g_api.array_new( elem, contents.size( ) );
            if ( !arr ) return nullptr;
            std::memcpy( reinterpret_cast<std::uint8_t*>( arr ) + 0x20, contents.data( ), contents.size( ) * sizeof( void* ) );
            il2::write_field( copy, off_content, static_cast<void*>( arr ) );
            return copy;
        }

        void* car_view_dictionary( ) {
            auto* k = il2::find_class( "Game.Battle.Car", "CarViewDescriptions" );
            if ( !k ) return nullptr;
            for ( void* so : find_objects_of_type( k ) ) {
                if ( void* d = obj_field( so, "_dictionary" ); il2::safe_get_class( d ) ) return d;
            }
            return nullptr;
        }

        void* dict_get( void* dict, const std::string& key ) {
            void* a[ 1 ] = { il2::g_api.string_new( key.c_str( ) ) };
            return il2::invoke_safe( il2::find_method( il2::safe_get_class( dict ), "get_Item", 1 ), dict, a );
        }

        void dict_set( void* dict, const std::string& key, void* value ) {
            void* a[ 2 ] = { il2::g_api.string_new( key.c_str( ) ), value };
            il2::invoke_safe( il2::find_method( il2::safe_get_class( dict ), "set_Item", 2 ), dict, a );
        }

        void restore_car_skins( void* dict ) {
            if ( dict )
                for ( const auto& [ id, orig ] : g_car_skin.originals )
                    if ( il2::safe_get_class( orig ) ) dict_set( dict, id, orig );
            g_car_skin.originals.clear( );
            g_car_skin.hybrids.clear( );
            g_car_skin.applied_id.clear( );
        }

        // Car ids the local player has selected in their car slots:
        // GameModel.<GlobalModel>.<RegionUserSkinCenterModel>.<Vehicle>.<SelectedCars>._selectedVehicles -> get_Vehicle().
        std::vector<std::string> own_car_ids( ) {
            std::vector<std::string> ids;
            void* global = obj_field( g_sdk.h.game_model, "<GlobalModel>k__BackingField" );
            void* scm = obj_field( global, "<RegionUserSkinCenterModel>k__BackingField" );
            void* veh = obj_field( scm, "<Vehicle>k__BackingField" );
            void* sel = obj_field( veh, "<SelectedCars>k__BackingField" );
            void* dict = obj_field( sel, "_selectedVehicles" );
            std::vector<void*> vals;
            if ( !il2::safe_get_class( dict ) || !il2::read_cs_dict_ptrs( dict, vals ) ) return ids;
            for ( void* v : vals ) {
                auto* vc = il2::safe_get_class( v );
                if ( !vc ) continue;
                void* car = il2::invoke_safe( il2::find_method( vc, "get_Vehicle", 0 ), v );
                std::string id = il2::safe_get_class( car ) ? il2::read_cs_string( il2::read_field<void*>( car, 0x10, nullptr ) ) : std::string( );
                if ( !id.empty( ) && std::find( ids.begin( ), ids.end( ), id ) == ids.end( ) ) ids.push_back( std::move( id ) );
            }
            return ids;
        }

        void tick_car_skin( ) {
            const std::uint64_t now = GetTickCount64( );
            const bool cfg_changed = g_cfg.cos_car_idx != g_car_skin.last_cfg;
            if ( !cfg_changed && now < g_car_skin.next_check_ms ) return;
            g_car_skin.next_check_ms = now + 5000;
            g_car_skin.last_cfg = g_cfg.cos_car_idx;
            if ( !g_catalogs_ready.load( ) ) return;

            constexpr int k_car = static_cast<int>( cosmetic_slot::car );
            std::string want_id;
            for ( std::size_t i = 0; i < g_cos_items[ k_car ].size( ); ++i )
                if ( g_cos_items[ k_car ][ i ].index == g_cfg.cos_car_idx ) want_id = g_cos_ids[ k_car ][ i ];

            if ( want_id.empty( ) && g_car_skin.originals.empty( ) ) return;
            void* dict = car_view_dictionary( );
            if ( !dict ) return;
            if ( want_id.empty( ) ) { restore_car_skins( dict ); return; }

            // Skin source: the chosen car's own (original) view description.
            void* skin = g_car_skin.originals.count( want_id ) ? g_car_skin.originals[ want_id ] : dict_get( dict, want_id );
            if ( !il2::safe_get_class( skin ) ) return;
            if ( want_id != g_car_skin.applied_id ) g_car_skin.hybrids.clear( ); // copies were built for another skin

            // Only the local player's own selected car models get the skin; everything else is (re)set to original.
            const std::vector<std::string> own = own_car_ids( );
            auto is_target = [&]( const std::string& id ) {
                return id != want_id && std::find( own.begin( ), own.end( ), id ) != own.end( );
            };
            for ( const auto& [ id, orig ] : g_car_skin.originals ) {
                if ( is_target( id ) ) continue;
                if ( dict_get( dict, id ) != orig && il2::safe_get_class( orig ) ) dict_set( dict, id, orig );
                g_car_skin.hybrids.erase( id );
            }
            for ( const auto& id : own ) {
                if ( !is_target( id ) ) continue;
                void* cur = dict_get( dict, id ); // null when the id has no view (exception caught by invoke_safe)
                if ( !il2::safe_get_class( cur ) ) continue;
                if ( !g_car_skin.originals.count( id ) ) g_car_skin.originals[ id ] = cur;
                void* orig = g_car_skin.originals[ id ];
                auto it = g_car_skin.hybrids.find( id );
                if ( it != g_car_skin.hybrids.end( ) && cur == it->second ) continue; // still ours
                void* hybrid = make_hybrid_car_view( orig, skin );
                if ( !hybrid ) continue;
                g_car_skin.hybrids[ id ] = hybrid;
                dict_set( dict, id, hybrid );
            }
            g_car_skin.applied_id = want_id;
        }

        // Lobby only: in a match the outfit is server-synced character data, and changing it locally crashed the game.
        void apply_cosmetics_impl( ) {
            update_local_sex( );
            void* suit = cosmetic_desc( cosmetic_slot::suit, g_cfg.cos_suit_idx ); // female list for female characters
            void* mask = cosmetic_desc( cosmetic_slot::mask, g_cfg.cos_mask_idx );
            void* bag = cosmetic_desc( cosmetic_slot::bag, g_cfg.cos_bag_idx );

            if ( g_sdk.h.in_battle ) return;
            void* cm = local_customization_model( );
            void* cd = ( cm && s_w.cust_data >= 0 ) ? il2::read_field<void*>( cm, s_w.cust_data, nullptr ) : nullptr;
            const char* cn = il2_class_name( cd );
            if ( !cn || std::strcmp( cn, "CustomizationData" ) != 0 )
                return;

            void* h_body = cd_holder( cd, "<Body>k__BackingField" );
            void* h_fbody = cd_holder( cd, "<FBody>k__BackingField" );
            void* h_mask = cd_holder( cd, "<Mask>k__BackingField" );
            void* h_fmask = cd_holder( cd, "<FMask>k__BackingField" );
            void* h_bag = cd_holder( cd, "<Bag>k__BackingField" );
            void* h_fbag = cd_holder( cd, "<FBag>k__BackingField" );
            void* h_show = cd_holder( cd, "<IsShowMaskEnabled>k__BackingField" );

            if ( !g_cust_bk.captured ) {
                g_cust_bk.captured = true;
                g_cust_bk.body = holder_get( h_body );
                g_cust_bk.fbody = holder_get( h_fbody );
                g_cust_bk.mask = holder_get( h_mask );
                g_cust_bk.fmask = holder_get( h_fmask );
                g_cust_bk.bag = holder_get( h_bag );
                g_cust_bk.fbag = holder_get( h_fbag );
                if ( auto* boxed = static_cast<il2::Il2CppObject*>( holder_get( h_show ) ) )
                    g_cust_bk.show_mask = *static_cast<const bool*>( il2::g_api.object_unbox( boxed ) );
            }

            // holder_apply only replaces a value of the same type, so a male body never lands in FBody or vice versa.
            holder_apply( h_body, suit, g_cust_bk.body );
            holder_apply( h_fbody, suit, g_cust_bk.fbody );
            holder_apply( h_mask, mask, g_cust_bk.mask );
            holder_apply( h_fmask, mask, g_cust_bk.fmask );
            holder_apply( h_bag, bag, g_cust_bk.bag );
            holder_apply( h_fbag, bag, g_cust_bk.fbag );

            if ( il2::safe_get_class( h_show ) ) {
                bool show = g_cfg.cos_show_mask ? g_cust_bk.show_mask : false;
                void* a[ 1 ] = { &show };
                il2::invoke_safe( il2::find_method( il2::safe_get_class( h_show ), "set_Value", 1 ), h_show, a );
            }
            bump_lobby_customization_version( );
        }
        void scan_pak_folder( ) {
            std::vector<pak_model_entry> next_paks;
            const auto dir_w = OBF_WSTR( L"C:\\Users\\Administrator\\Desktop\\templates\\models" );
            const std::wstring models_dir( dir_w.c_str( ) );
            const std::wstring pattern = models_dir + L"\\*.pak";
            WIN32_FIND_DATAW fd{};
            HANDLE h = FindFirstFileW( pattern.c_str( ), &fd );
            if ( h != INVALID_HANDLE_VALUE ) {
                do {
                    if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) continue;
                    pak_model_entry pe{};
                    pe.full_path = models_dir + L"\\" + fd.cFileName;
                    char nb[ 260 ]{};
                    WideCharToMultiByte( CP_UTF8, 0, fd.cFileName, -1, nb, sizeof( nb ), nullptr, nullptr );
                    pe.filename = nb;

                    win_file_reader ifs( pe.full_path );
                    if ( ifs.valid( ) ) {
                        char hdr[ 16 ]{};
                        if ( ifs.read( hdr, 16 ) && std::memcmp( hdr, "MKPK", 4 ) == 0 ) {
                            std::uint32_t cnt = 0;
                            std::memcpy( &cnt, hdr + 8, 4 );
                            for ( std::uint32_t i = 0; i < cnt && i < 32; ++i ) {
                                char ent[ 64 ]{};
                                if ( !ifs.read( ent, 64 ) ) break;
                                std::uint32_t off = 0, sz = 0;
                                std::memcpy( &off, ent + 56, 4 );
                                std::memcpy( &sz, ent + 60, 4 );
                                if ( std::strncmp( ent, "icon.rgba", 56 ) == 0 && sz > 8 && sz <= ( 4u * 1024u * 1024u ) && g_dx_dev ) {
                                    std::vector<std::uint8_t> rgba( sz );
                                    const auto cur = ifs.tell( );
                                    if ( ifs.seek( off ) && ifs.read( rgba.data( ), sz ) ) {
                                        std::uint32_t iw = 0, ih = 0;
                                        std::memcpy( &iw, rgba.data( ), 4 );
                                        std::memcpy( &ih, rgba.data( ) + 4, 4 );
                                        if ( iw > 0 && ih > 0 && iw <= 512 && ih <= 512 && 8ULL + iw * ih * 4ULL <= sz ) {
                                            D3D11_TEXTURE2D_DESC td{};
                                            td.Width = iw;
                                            td.Height = ih;
                                            td.MipLevels = 1;
                                            td.ArraySize = 1;
                                            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                                            td.SampleDesc.Count = 1;
                                            td.Usage = D3D11_USAGE_IMMUTABLE;
                                            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                                            D3D11_SUBRESOURCE_DATA sd{};
                                            sd.pSysMem = rgba.data( ) + 8;
                                            sd.SysMemPitch = iw * 4;
                                            ID3D11Texture2D* tex = nullptr;
                                            if ( SUCCEEDED( g_dx_dev->CreateTexture2D( &td, &sd, &tex ) ) && tex ) {
                                                g_dx_dev->CreateShaderResourceView( tex, nullptr, &pe.icon_srv );
                                                tex->Release( );
                                                pe.icon_w = static_cast< int >( iw );
                                                pe.icon_h = static_cast< int >( ih );
                                            }
                                        }
                                    }
                                    ifs.seek( cur );
                                } else if ( std::strncmp( ent, "model.rrm", 56 ) == 0 && sz >= 16 ) {
                                    const auto cur = ifs.tell( );
                                    char rh[ 16 ]{};
                                    if ( ifs.seek( off ) && ifs.read( rh, 16 ) && std::memcmp( rh, "RRM1", 4 ) == 0 ) {
                                        std::memcpy( &pe.vtx_count, rh + 4, 4 );
                                        std::memcpy( &pe.idx_count, rh + 8, 4 );
                                        std::memcpy( &pe.bone_count, rh + 12, 4 );
                                        pe.parsed_header = true;
                                    }
                                    ifs.seek( cur );
                                }
                            }
                        }
                    }
                    if ( pe.parsed_header ) {
                        next_paks.push_back( std::move( pe ) );
                    } else if ( pe.icon_srv ) {
                        pe.icon_srv->Release( );
                        pe.icon_srv = nullptr;
                    }
                } while ( FindNextFileW( h, &fd ) );
                FindClose( h );
            }

            {
                std::lock_guard<std::mutex> lk( g_pak_list_mtx );
                for ( auto& old : g_paks ) {
                    if ( old.icon_srv ) {
                        old.icon_srv->Release( );
                        old.icon_srv = nullptr;
                    }
                }
                g_paks = std::move( next_paks );
            }
            g_pak_rescan_dirty.store( true );
        }
    }

    const std::vector<pak_model_entry>& get_pak_models( ) { return g_paks; }
    const std::vector<cosmetic_item>& get_cosmetics( cosmetic_slot slot ) {
        static const std::vector<cosmetic_item> k_empty;
        g_catalogs_requested.store( true );
        if ( slot == cosmetic_slot::suit && g_local_female.load( ) ) slot = cosmetic_slot::suit_female;
        const int i = static_cast<int>( slot );
        if ( !g_catalogs_ready.load( ) || i < 0 || i >= static_cast<int>( cosmetic_slot::count ) ) return k_empty;
        return g_cos_items[ i ];
    }
    const char* get_pak_status_text( ) { return g_pak_status_buf; }

    void world_cosmetics_init( ID3D11Device* device ) {
        g_dx_dev = device;
        scan_pak_folder( );
    }

    void world_cosmetics_rescan_paks( ) {
        scan_pak_folder( );
    }

    void apply_cosmetics_now( ) {
        g_cosmetics_dirty.store( true );
    }

    void world_cosmetics_tick( float dt ) {
        ensure_wc_init( );
        if ( !s_w.inited ) return;

        static bool s_cosmetics_ever_applied = false;
        const bool cos_any_active = cosmetic_valid( cosmetic_slot::suit, g_cfg.cos_suit_idx ) ||
                                    cosmetic_valid( cosmetic_slot::mask, g_cfg.cos_mask_idx ) ||
                                    cosmetic_valid( cosmetic_slot::bag, g_cfg.cos_bag_idx ) ||
                                    cosmetic_valid( cosmetic_slot::weapon_skin, g_cfg.cos_weapon_skin_idx ) ||
                                    !g_cfg.cos_show_mask;
        // Cosmetics are lobby-only; the original-outfit backup belongs to the lobby customization object.
        void* lobby_cm = g_sdk.h.in_battle ? nullptr : local_customization_model( );
        if ( ( lobby_cm || il2::safe_get_class( g_sdk.h.local_char_model ) ) &&
             ( g_cfg.cos_suit_idx >= 0 || g_cfg.cos_mask_idx >= 0 || g_cfg.cos_bag_idx >= 0 || g_cfg.cos_car_idx >= 0 ) )
            g_catalogs_requested.store( true );
        if ( !g_sdk.h.in_battle && lobby_cm != g_last_cos_local_model ) {
            g_last_cos_local_model = lobby_cm;
            g_cust_bk = {};
            if ( lobby_cm && ( cos_any_active || s_cosmetics_ever_applied ) )
                g_cosmetics_dirty.store( true );
        }
        const bool dirty = g_cosmetics_dirty.exchange( false );
        if ( dirty && ( cos_any_active || s_cosmetics_ever_applied ) ) {
            s_cosmetics_ever_applied = cos_any_active;
            apply_cosmetics_impl( );
        }

        tick_match_cosmetics( );
        tick_car_skin( );
        apply_atmosphere_and_camera( dt );
        apply_fast_loot_and_freecam( dt );
        sync_pak_models( );

        // Character scale: apply only when changed (including clean restore back to 1.0f)
        void* lcv = g_sdk.h.local_char_view;
        if ( il2::safe_ptr( lcv ) ) {
            if ( lcv != g_last_scale_view || std::fabs( g_cfg.char_scale - g_last_char_scale ) > 0.005f ) {
                if ( void* xf = unity_component_get_transform( lcv ) ) {
                    unity_transform_set_scale( xf, { g_cfg.char_scale, g_cfg.char_scale, g_cfg.char_scale } );
                    g_last_scale_view = lcv;
                    g_last_char_scale = g_cfg.char_scale;
                }
            }
        } else {
            g_last_scale_view = nullptr;
        }
    }

    void world_cosmetics_restore_all( ) {
        cleanup_spawned_paks( );
        clear_pak_asset_cache( );
        {
            std::lock_guard<std::mutex> lk( g_pak_list_mtx );
            for ( auto& p : g_paks ) {
                if ( p.icon_srv ) { p.icon_srv->Release( ); p.icon_srv = nullptr; }
            }
            g_paks.clear( );
        }
        if ( !g_car_skin.originals.empty( ) ) restore_car_skins( car_view_dictionary( ) );
        g_catalogs_ready.store( false );
        g_icon_jobs.clear( );
        for ( auto& v : g_cos_items ) v.clear( );
        for ( auto& v : g_cos_ids ) v.clear( );
        for ( auto& v : g_cos_views ) v.clear( );
        for ( auto* srv : g_cos_srvs ) srv->Release( );
        g_cos_srvs.clear( );
        g_srv_by_tex.clear( );
        if ( il2::safe_ptr( g_sdk.h.local_char_view ) ) {
            if ( void* xf = unity_component_get_transform( g_sdk.h.local_char_view ) )
                unity_transform_set_scale( xf, { 1.0f, 1.0f, 1.0f } );
        }
        if ( g_fov_was_on && il2::safe_ptr( g_sdk.cam.unity_cam ) && s_w.cam_set_fov ) {
            float f = g_orig_fov;
            void* a[ 1 ] = { &f };
            il2::invoke_safe( s_w.cam_set_fov, g_sdk.cam.unity_cam, a );
            g_fov_was_on = false;
        }
        if ( g_last_stretch_mode > 0 && il2::safe_ptr( g_sdk.cam.unity_cam ) && s_w.cam_reset_aspect ) {
            il2::invoke_safe( s_w.cam_reset_aspect, g_sdk.cam.unity_cam );
            g_last_stretch_mode = 0;
        }
        if ( g_freecam_was_on && il2::safe_ptr( g_sdk.cam.unity_cam ) ) {
            if ( void* cam_xf = unity_component_get_transform( g_sdk.cam.unity_cam ) )
                unity_transform_set_pos( cam_xf, g_freecam_orig_pos );
            g_freecam_was_on = false;
        }
        if ( g_sky_bk.captured && il2::safe_ptr( g_sky_bk.sky_obj ) ) {
            void* sc = g_sdk.h.sky_controller;
            void* ml = ( il2::safe_ptr( sc ) && s_w.sky_main_light >= 0 )
                ? il2::read_field<void*>( sc, s_w.sky_main_light, nullptr ) : nullptr;
            restore_sky_backup_full( sc, g_sky_bk.sky_obj, ml );
        }
        g_sky_bk.captured = false;
        s_w.was_atmo_active = false;
    }
}
