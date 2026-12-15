// robrun_internal/core/il2cpp.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "il2cpp.hpp"
#include "obf_str.hpp"

#include <cstdlib>
#include <cstring>

namespace il2 {
    namespace {
        struct dict_entry_layout {
            std::uint32_t elem_size = 0x18;
            std::uint32_t key_off   = 8;
            std::uint32_t key_size  = 8;
            std::uint32_t val_off   = 16;
        };

        SRWLOCK g_cache_lock = SRWLOCK_INIT;
        std::unordered_map< std::string, Il2CppClass* > g_class_cache;
        std::unordered_map< std::string, std::int32_t > g_field_cache;
        std::unordered_map< std::string, const MethodInfo* > g_method_cache;
        std::unordered_map< std::string, void* > g_icall_cache;
        std::unordered_map< Il2CppClass*, dict_entry_layout > g_dict_layout_cache;

        bool raw_read_checked( const void* src, void* dst, std::size_t sz ) {
            if ( !safe_ptr( src ) || !dst || !sz ) return false;
            std::memcpy( dst, src, sz );
            return true;
        }

        template<typename Fn>
        bool resolve_export( HMODULE mod, const char* name, Fn& out ) {
            out = reinterpret_cast< Fn >( GetProcAddress( mod, name ) );
            return out != nullptr;
        }

        int hex_val( char c ) {
            if ( c >= '0' && c <= '9' ) return c - '0';
            if ( c >= 'a' && c <= 'f' ) return 10 + ( c - 'a' );
            if ( c >= 'A' && c <= 'F' ) return 10 + ( c - 'A' );
            return -1;
        }

        std::uintptr_t scan_region( const std::uint8_t* cur, std::size_t span, const int* pat, std::size_t pat_sz ) {
            for ( std::size_t i = 0; i < span; ++i ) {
                bool match = true;
                for ( std::size_t j = 0; j < pat_sz; ++j ) {
                    if ( pat[ j ] != -1 && cur[ i + j ] != static_cast< std::uint8_t >( pat[ j ] ) ) {
                        match = false;
                        break;
                    }
                }
                if ( match )
                    return reinterpret_cast< std::uintptr_t >( cur + i );
            }
            return 0;
        }

        bool addr_section_flags( HMODULE mod, const void* addr, bool& out_in_mod, std::uint32_t& out_chars ) {
            out_in_mod = false;
            out_chars = 0;
            if ( !mod || !safe_ptr( addr ) ) return false;
            const auto base = reinterpret_cast< std::uintptr_t >( mod );
            const auto* dos = reinterpret_cast< const IMAGE_DOS_HEADER* >( base );
            if ( dos->e_magic != IMAGE_DOS_SIGNATURE ) return false;
            const auto* nt = reinterpret_cast< const IMAGE_NT_HEADERS64* >( base + dos->e_lfanew );
            if ( nt->Signature != IMAGE_NT_SIGNATURE ) return false;
            const auto target = reinterpret_cast< std::uintptr_t >( addr );
            if ( target < base || target >= base + nt->OptionalHeader.SizeOfImage ) return true;
            out_in_mod = true;
            const auto* secs = IMAGE_FIRST_SECTION( nt );
            for ( WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i ) {
                const std::uintptr_t s_beg = base + secs[ i ].VirtualAddress;
                const std::size_t vsz = secs[ i ].Misc.VirtualSize ? secs[ i ].Misc.VirtualSize : secs[ i ].SizeOfRawData;
                if ( target >= s_beg && target < s_beg + vsz ) {
                    out_chars = secs[ i ].Characteristics;
                    return true;
                }
            }
            return true;
        }
    }

    bool init( ) {
        g_api.game_assembly = GetModuleHandleW( OBF_WSTR( L"GameAssembly.dll" ) );
        g_api.unity_player = GetModuleHandleW( OBF_WSTR( L"UnityPlayer.dll" ) );
        if ( !g_api.game_assembly || !g_api.unity_player )
            return false;

        bool ok = true;
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_domain_get" ), g_api.domain_get );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_domain_get_assemblies" ), g_api.domain_get_assemblies );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_assembly_get_image" ), g_api.assembly_get_image );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_thread_current" ), g_api.thread_current );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_thread_attach" ), g_api.thread_attach );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_from_name" ), g_api.class_from_name );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_name" ), g_api.class_get_name );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_namespace" ), g_api.class_get_namespace );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_parent" ), g_api.class_get_parent );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_runtime_class_init" ), g_api.runtime_class_init );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_field_from_name" ), g_api.class_get_field_from_name );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_fields" ), g_api.class_get_fields );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_field_get_name" ), g_api.field_get_name );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_field_get_offset" ), g_api.field_get_offset );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_field_get_value" ), g_api.field_get_value );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_field_set_value" ), g_api.field_set_value );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_field_static_get_value" ), g_api.field_static_get_value );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_method_from_name" ), g_api.class_get_method_from_name );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_methods" ), g_api.class_get_methods );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_method_get_name" ), g_api.method_get_name );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_method_get_param_count" ), g_api.method_get_param_count );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_runtime_invoke" ), g_api.runtime_invoke );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_resolve_icall" ), g_api.resolve_icall );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_string_new" ), g_api.string_new );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_string_chars" ), g_api.string_chars );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_string_length" ), g_api.string_length );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_array_new" ), g_api.array_new );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_array_length" ), g_api.array_length );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_array_element_size" ), g_api.class_array_element_size );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_object_new" ), g_api.object_new );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_object_unbox" ), g_api.object_unbox );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_object_get_class" ), g_api.object_get_class );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_type" ), g_api.class_get_type );
        ok &= resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_type_get_object" ), g_api.type_get_object );

        // Optional introspection exports for overload disambiguation & dict entry layout
        resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_class_get_element_class" ), g_api.class_get_element_class );
        resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_field_get_type" ), g_api.field_get_type );
        resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_field_get_flags" ), g_api.field_get_flags );
        resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_method_get_param" ), g_api.method_get_param );
        resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_type_get_name" ), g_api.type_get_name );
        resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_gchandle_new" ), g_api.gchandle_new );
        resolve_export( g_api.game_assembly, OBF_STR( "il2cpp_gchandle_free" ), g_api.gchandle_free );

        if ( !ok ) return false;
        ensure_thread_attached( );
        return true;
    }

    void ensure_thread_attached( ) {
        if ( !g_api.domain_get || !g_api.thread_current || !g_api.thread_attach ) return;
        if ( !g_api.thread_current( ) ) {
            if ( auto* dom = g_api.domain_get( ) )
                g_api.thread_attach( dom );
        }
    }

    bool safe_ptr( const void* p ) {
        const auto v = reinterpret_cast< std::uintptr_t >( p );
        return v >= 0x10000ULL && v < 0x7FFFFFFFFFFFULL;
    }

    bool is_exec_addr( HMODULE mod, const void* addr ) {
        bool in_mod = false;
        std::uint32_t chars = 0;
        if ( !addr_section_flags( mod, addr, in_mod, chars ) ) return false;
        return in_mod && ( ( chars & IMAGE_SCN_MEM_EXECUTE ) != 0 );
    }

    bool is_writable_addr( HMODULE mod, const void* addr ) {
        if ( !safe_ptr( addr ) ) return false;
        bool in_mod = false;
        std::uint32_t chars = 0;
        if ( !addr_section_flags( mod, addr, in_mod, chars ) ) return false;
        // Heap-allocated MethodInfo outside module image is writable; inside module, require IMAGE_SCN_MEM_WRITE.
        return !in_mod || ( ( chars & IMAGE_SCN_MEM_WRITE ) != 0 );
    }

    Il2CppClass* safe_get_class( const void* obj ) {
        const auto v = reinterpret_cast< std::uintptr_t >( obj );
        if ( v < 0x100000ULL || v >= 0x7FFFFFFFFFFFULL || ( v & 0x7ULL ) != 0 )
            return nullptr;
        auto* k = read_field< Il2CppClass* >( const_cast< void* >( obj ), 0, nullptr );
        const auto kv = reinterpret_cast< std::uintptr_t >( k );
        if ( kv < 0x100000ULL || kv >= 0x7FFFFFFFFFFFULL || ( kv & 0x7ULL ) != 0 )
            return nullptr;
        return k;
    }

    Il2CppClass* find_class( const char* ns, const char* name ) {
        if ( !name || !*name || !g_api.domain_get || !g_api.domain_get_assemblies || !g_api.class_from_name )
            return nullptr;

        std::string key = std::string( ns ? ns : "" ) + "::" + name;
        {
            AcquireSRWLockShared( &g_cache_lock );
            auto it = g_class_cache.find( key );
            Il2CppClass* cached = ( it != g_class_cache.end( ) ) ? it->second : nullptr;
            ReleaseSRWLockShared( &g_cache_lock );
            if ( cached ) return cached;
        }

        ensure_thread_attached( );
        auto* dom = g_api.domain_get( );
        if ( !dom ) return nullptr;

        std::size_t count = 0;
        const auto** asms = g_api.domain_get_assemblies( dom, &count );
        if ( !asms ) return nullptr;

        Il2CppClass* found = nullptr;
        for ( std::size_t i = 0; i < count; ++i ) {
            const auto* img = g_api.assembly_get_image( asms[ i ] );
            if ( !img ) continue;
            found = g_api.class_from_name( img, ns ? ns : "", name );
            if ( found ) break;
        }
        if ( found ) {
            AcquireSRWLockExclusive( &g_cache_lock );
            g_class_cache[ key ] = found;
            ReleaseSRWLockExclusive( &g_cache_lock );
        }
        return found;
    }

    Il2CppObject* get_system_type( Il2CppClass* klass ) {
        if ( !klass || !g_api.class_get_type || !g_api.type_get_object )
            return nullptr;
        const auto* t = g_api.class_get_type( klass );
        return t ? g_api.type_get_object( t ) : nullptr;
    }

    std::int32_t get_field_offset( Il2CppClass* klass, const char* field_name ) {
        if ( !klass || !field_name || !*field_name || !g_api.class_get_field_from_name || !g_api.field_get_offset )
            return -1;

        char key_buf[ 256 ]{};
        std::snprintf( key_buf, sizeof( key_buf ), "%p::%s", static_cast< void* >( klass ), field_name );
        {
            AcquireSRWLockShared( &g_cache_lock );
            auto it = g_field_cache.find( key_buf );
            bool hit = ( it != g_field_cache.end( ) );
            std::int32_t cached = hit ? it->second : -1;
            ReleaseSRWLockShared( &g_cache_lock );
            if ( hit ) return cached;
        }

        std::int32_t off = -1;
        for ( Il2CppClass* cur = klass; cur; cur = g_api.class_get_parent( cur ) ) {
            if ( auto* f = g_api.class_get_field_from_name( cur, field_name ) ) {
                off = static_cast< std::int32_t >( g_api.field_get_offset( f ) );
                break;
            }
        }
        AcquireSRWLockExclusive( &g_cache_lock );
        g_field_cache[ key_buf ] = off;
        ReleaseSRWLockExclusive( &g_cache_lock );
        return off;
    }

    const MethodInfo* find_method( Il2CppClass* klass, const char* name, int param_count ) {
        if ( !klass || !name || !*name ) return nullptr;

        char key_buf[ 256 ]{};
        std::snprintf( key_buf, sizeof( key_buf ), "%p::%s#%d", static_cast< void* >( klass ), name, param_count );
        {
            AcquireSRWLockShared( &g_cache_lock );
            auto it = g_method_cache.find( key_buf );
            bool hit = ( it != g_method_cache.end( ) );
            const MethodInfo* cached = hit ? it->second : nullptr;
            ReleaseSRWLockShared( &g_cache_lock );
            if ( hit ) return cached;
        }

        const MethodInfo* found = nullptr;
        for ( Il2CppClass* cur = klass; cur && !found; cur = g_api.class_get_parent( cur ) ) {
            if ( param_count >= 0 && g_api.class_get_method_from_name ) {
                found = g_api.class_get_method_from_name( cur, name, param_count );
                if ( found ) break;
            }
            if ( g_api.class_get_methods && g_api.method_get_name ) {
                void* iter = nullptr;
                while ( const auto* m = g_api.class_get_methods( cur, &iter ) ) {
                    const char* mn = g_api.method_get_name( m );
                    if ( mn && std::strcmp( mn, name ) == 0 ) {
                        if ( param_count < 0 ||
                             static_cast< int >( g_api.method_get_param_count( m ) ) == param_count ) {
                            found = m;
                            break;
                        }
                    }
                }
            }
        }
        if ( found ) {
            AcquireSRWLockExclusive( &g_cache_lock );
            g_method_cache[ key_buf ] = found;
            ReleaseSRWLockExclusive( &g_cache_lock );
        }
        return found;
    }

    const MethodInfo* find_method_with_param_type( Il2CppClass* klass, const char* name, int param_count, int param_idx, const char* type_substr ) {
        if ( !klass || !name || !*name || !type_substr || param_count < 0 || param_idx < 0 || param_idx >= param_count )
            return nullptr;
        if ( !g_api.method_get_param || !g_api.type_get_name || !g_api.class_get_methods || !g_api.method_get_name || !g_api.method_get_param_count )
            return nullptr;

        char key_buf[ 256 ]{};
        std::snprintf( key_buf, sizeof( key_buf ), "%p::%s#%d@%d=%s", static_cast< void* >( klass ), name, param_count, param_idx, type_substr );
        {
            AcquireSRWLockShared( &g_cache_lock );
            auto it = g_method_cache.find( key_buf );
            bool hit = ( it != g_method_cache.end( ) );
            const MethodInfo* cached = hit ? it->second : nullptr;
            ReleaseSRWLockShared( &g_cache_lock );
            if ( hit ) return cached;
        }

        const MethodInfo* found = nullptr;
        for ( Il2CppClass* cur = klass; cur && !found; cur = g_api.class_get_parent( cur ) ) {
            void* iter = nullptr;
            while ( const auto* m = g_api.class_get_methods( cur, &iter ) ) {
                const char* mn = g_api.method_get_name( m );
                if ( !mn || std::strcmp( mn, name ) != 0 ) continue;
                if ( static_cast< int >( g_api.method_get_param_count( m ) ) != param_count ) continue;
                const Il2CppType* pt = g_api.method_get_param( m, static_cast< std::uint32_t >( param_idx ) );
                const char* tn = pt ? g_api.type_get_name( pt ) : nullptr;
                if ( tn && std::strstr( tn, type_substr ) != nullptr ) {
                    found = m;
                    break;
                }
            }
        }
        if ( found ) {
            AcquireSRWLockExclusive( &g_cache_lock );
            g_method_cache[ key_buf ] = found;
            ReleaseSRWLockExclusive( &g_cache_lock );
        }
        return found;
    }

    Il2CppObject* invoke_safe( const MethodInfo* m, void* obj, void** params ) {
        if ( !safe_ptr( m ) || !g_api.runtime_invoke ) return nullptr;
        ensure_thread_attached( );
        Il2CppObject* exc = nullptr;
        auto* ret = g_api.runtime_invoke( m, obj, params, &exc );
        return exc ? nullptr : ret;
    }

    void* resolve_icall_cached( const char* name ) {
        if ( !name || !*name || !g_api.resolve_icall ) return nullptr;
        {
            AcquireSRWLockShared( &g_cache_lock );
            auto it = g_icall_cache.find( name );
            void* cached = ( it != g_icall_cache.end( ) ) ? it->second : nullptr;
            ReleaseSRWLockShared( &g_cache_lock );
            if ( cached ) return cached;
        }
        void* fn = g_api.resolve_icall( name );
        if ( fn ) {
            AcquireSRWLockExclusive( &g_cache_lock );
            g_icall_cache[ name ] = fn;
            ReleaseSRWLockExclusive( &g_cache_lock );
        }
        return fn;
    }

    std::string read_cs_string( void* cs_str ) {
        if ( !safe_ptr( cs_str ) ) return {};
        std::int32_t len = 0;
        if ( !raw_read_checked( static_cast< const std::uint8_t* >( cs_str ) + 0x10, &len, sizeof( len ) ) )
            return {};
        if ( len <= 0 || len > 512 ) return {};

        const wchar_t* wchars = g_api.string_chars
            ? g_api.string_chars( reinterpret_cast< Il2CppString* >( cs_str ) )
            : reinterpret_cast< const wchar_t* >( static_cast< const std::uint8_t* >( cs_str ) + 0x14 );
        if ( !safe_ptr( wchars ) ) return {};

        wchar_t wbuf[ 513 ]{};
        if ( !raw_read_checked( wchars, wbuf, static_cast< std::size_t >( len ) * sizeof( wchar_t ) ) )
            return {};
        const int u8len = WideCharToMultiByte( CP_UTF8, 0, wbuf, len, nullptr, 0, nullptr, nullptr );
        if ( u8len <= 0 ) return {};
        std::string out( static_cast< std::size_t >( u8len ), '\0' );
        WideCharToMultiByte( CP_UTF8, 0, wbuf, len, out.data( ), u8len, nullptr, nullptr );
        return out;
    }

    namespace {
        bool is_managed_array( const void* obj ) {
            Il2CppClass* cls = safe_get_class( obj );
            if ( !cls ) return false;
            if ( g_api.class_get_element_class ) {
                Il2CppClass* elem = g_api.class_get_element_class( cls );
                if ( !elem || elem == cls ) return false;
            }
            return true;
        }
    }

    bool read_cs_array_ptrs( void* arr_obj, std::vector< void* >& out_ptrs ) {
        out_ptrs.clear( );
        if ( !is_managed_array( arr_obj ) ) return false;
        std::uint32_t len = 0;
        if ( !raw_read_checked( static_cast< const std::uint8_t* >( arr_obj ) + 0x18, &len, sizeof( len ) ) )
            return false;
        if ( len == 0 || len > 8192 ) return len == 0;
        out_ptrs.resize( len, nullptr );
        return raw_read_checked( static_cast< const std::uint8_t* >( arr_obj ) + 0x20,
                                 out_ptrs.data( ),
                                 static_cast< std::size_t >( len ) * sizeof( void* ) );
    }

    bool read_cs_list( void* list_obj, std::vector< void* >& out_ptrs ) {
        out_ptrs.clear( );
        if ( !safe_get_class( list_obj ) ) return false;
        void* items = read_field< void* >( list_obj, 0x10, nullptr );
        std::int32_t size = read_field< std::int32_t >( list_obj, 0x18, 0 );
        if ( size == 0 ) return true;
        if ( size < 0 || size > 8192 || !is_managed_array( items ) ) return false;
        std::uint32_t max_len = 0;
        if ( !raw_read_checked( static_cast< const std::uint8_t* >( items ) + 0x18, &max_len, sizeof( max_len ) ) )
            return false;
        if ( static_cast< std::uint32_t >( size ) > max_len || max_len > 16384 ) return false;
        out_ptrs.resize( static_cast< std::size_t >( size ), nullptr );
        return raw_read_checked( static_cast< const std::uint8_t* >( items ) + 0x20,
                                 out_ptrs.data( ),
                                 static_cast< std::size_t >( size ) * sizeof( void* ) );
    }

    bool read_cs_dict_kv( void* dict_obj, std::vector< std::pair< std::uint64_t, void* > >& out_kv ) {
        out_kv.clear( );
        if ( !safe_get_class( dict_obj ) ) return false;

        void* entries = read_field< void* >( dict_obj, 0x18, nullptr );
        std::int32_t count = read_field< std::int32_t >( dict_obj, 0x20, 0 );
        if ( count == 0 ) return true;
        if ( count < 0 || count > 8192 || !is_managed_array( entries ) ) return false;

        dict_entry_layout layout{};
        if ( Il2CppClass* entries_cls = safe_get_class( entries ) ) {
            bool found_layout = false;
            {
                AcquireSRWLockShared( &g_cache_lock );
                auto it = g_dict_layout_cache.find( entries_cls );
                if ( it != g_dict_layout_cache.end( ) ) {
                    layout = it->second;
                    found_layout = true;
                }
                ReleaseSRWLockShared( &g_cache_lock );
            }
            if ( !found_layout ) {
                Il2CppClass* elem_cls = g_api.class_get_element_class
                    ? g_api.class_get_element_class( entries_cls )
                    : nullptr;
                if ( elem_cls ) {
                    if ( g_api.class_array_element_size ) {
                        const int esz = g_api.class_array_element_size( elem_cls );
                        if ( esz >= 0x18 && esz <= 0x100 )
                            layout.elem_size = static_cast< std::uint32_t >( esz );
                    }
                    if ( g_api.class_get_field_from_name && g_api.field_get_offset ) {
                        if ( FieldInfo* kf = g_api.class_get_field_from_name( elem_cls, "key" ) ) {
                            const auto koff = static_cast< std::int32_t >( g_api.field_get_offset( kf ) );
                            if ( koff >= 0x18 ) layout.key_off = static_cast< std::uint32_t >( koff - 0x10 );
                            if ( g_api.field_get_type && g_api.type_get_name ) {
                                if ( const char* kn = g_api.type_get_name( g_api.field_get_type( kf ) ) ) {
                                    if ( std::strstr( kn, "Int32" ) || std::strstr( kn, "UInt32" ) ||
                                         std::strstr( kn, "Single" ) ) {
                                        layout.key_size = 4;
                                    } else {
                                        layout.key_size = 8;
                                    }
                                }
                            }
                        }
                        if ( FieldInfo* vf = g_api.class_get_field_from_name( elem_cls, "value" ) ) {
                            const auto voff = static_cast< std::int32_t >( g_api.field_get_offset( vf ) );
                            if ( voff >= 0x18 ) layout.val_off = static_cast< std::uint32_t >( voff - 0x10 );
                        } else {
                            layout.val_off = layout.elem_size - 8U;
                        }
                    } else {
                        layout.val_off = layout.elem_size - 8U;
                    }
                }
                AcquireSRWLockExclusive( &g_cache_lock );
                g_dict_layout_cache[ entries_cls ] = layout;
                ReleaseSRWLockExclusive( &g_cache_lock );
            }
        }

        std::uint32_t arr_len = 0;
        if ( !raw_read_checked( static_cast< const std::uint8_t* >( entries ) + 0x18, &arr_len, sizeof( arr_len ) ) )
            return false;
        if ( arr_len == 0 || arr_len > 16384 ) return false;
        if ( layout.val_off + sizeof( void* ) > layout.elem_size || layout.key_off + layout.key_size > layout.elem_size )
            return false;

        const std::int32_t scan = ( count < static_cast< std::int32_t >( arr_len ) )
            ? count
            : static_cast< std::int32_t >( arr_len );
        const auto* base = static_cast< const std::uint8_t* >( entries ) + 0x20;
        std::vector< std::uint8_t > raw( static_cast< std::size_t >( scan ) * layout.elem_size );
        if ( !raw_read_checked( base, raw.data( ), raw.size( ) ) )
            return false;

        out_kv.reserve( static_cast< std::size_t >( scan ) );
        for ( std::int32_t i = 0; i < scan; ++i ) {
            const auto* ent = raw.data( ) + static_cast< std::size_t >( i ) * layout.elem_size;
            std::int32_t hash_code = -1;
            std::memcpy( &hash_code, ent, sizeof( hash_code ) );
            if ( hash_code < 0 ) continue;
            std::uint64_t key = 0;
            std::memcpy( &key, ent + layout.key_off, layout.key_size );
            void* val = nullptr;
            std::memcpy( &val, ent + layout.val_off, sizeof( val ) );
            if ( safe_ptr( val ) )
                out_kv.emplace_back( key, val );
        }
        return true;
    }

    bool read_cs_dict_ptrs( void* dict_obj, std::vector< void* >& out_values ) {
        out_values.clear( );
        std::vector< std::pair< std::uint64_t, void* > > kv;
        if ( !read_cs_dict_kv( dict_obj, kv ) ) return false;
        out_values.reserve( kv.size( ) );
        for ( const auto& p : kv )
            out_values.push_back( p.second );
        return true;
    }

    std::uintptr_t pattern_scan_module( HMODULE mod, const char* ida_pattern ) {
        if ( !mod || !ida_pattern ) return 0;
        const auto base = reinterpret_cast< const std::uint8_t* >( mod );
        const auto* dos = reinterpret_cast< const IMAGE_DOS_HEADER* >( base );
        if ( dos->e_magic != IMAGE_DOS_SIGNATURE ) return 0;
        const auto* nt = reinterpret_cast< const IMAGE_NT_HEADERS64* >( base + dos->e_lfanew );
        if ( nt->Signature != IMAGE_NT_SIGNATURE ) return 0;

        std::vector< int > bytes;
        for ( const char* p = ida_pattern; *p; ) {
            while ( *p == ' ' ) ++p;
            if ( !*p ) break;
            if ( *p == '?' ) {
                bytes.push_back( -1 );
                if ( *( p + 1 ) == '?' ) ++p;
                ++p;
            } else {
                const int hi = hex_val( p[ 0 ] );
                const int lo = hex_val( p[ 1 ] );
                if ( hi < 0 || lo < 0 ) return 0;
                bytes.push_back( ( hi << 4 ) | lo );
                p += 2;
            }
        }
        if ( bytes.empty( ) ) return 0;

        const std::size_t img_sz = nt->OptionalHeader.SizeOfImage;
        const std::size_t pat_sz = bytes.size( );
        if ( img_sz < pat_sz ) return 0;

        // Walk PE sections directly without calling VirtualQuery (NtQueryVirtualMemory is hooked by eac_usermode).
        const auto* secs = IMAGE_FIRST_SECTION( nt );
        for ( WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i ) {
            const std::uint32_t ch = secs[ i ].Characteristics;
            if ( ( ch & IMAGE_SCN_MEM_DISCARDABLE ) != 0 ) continue;
            if ( ( ch & ( IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_EXECUTE ) ) == 0 ) continue;
            const std::size_t vsz = secs[ i ].Misc.VirtualSize ? secs[ i ].Misc.VirtualSize : secs[ i ].SizeOfRawData;
            if ( secs[ i ].VirtualAddress >= img_sz || vsz < pat_sz ) continue;
            const std::size_t clamped = ( secs[ i ].VirtualAddress + vsz > img_sz )
                ? ( img_sz - secs[ i ].VirtualAddress )
                : vsz;
            if ( clamped < pat_sz ) continue;
            const std::size_t span = clamped - pat_sz + 1;
            if ( const std::uintptr_t hit = scan_region( base + secs[ i ].VirtualAddress, span, bytes.data( ), pat_sz ) )
                return hit;
        }
        return 0;
    }
}
