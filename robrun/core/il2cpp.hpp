// robrun_internal/core/il2cpp.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace il2 {
    struct Il2CppDomain;
    struct Il2CppAssembly;
    struct Il2CppImage;
    struct Il2CppClass;
    struct FieldInfo;
    struct Il2CppType;
    struct Il2CppObject;
    struct Il2CppString;
    struct Il2CppArray;
    struct Il2CppThread;

    struct MethodInfo {
        void* methodPointer;
        void* virtualMethodPointer;
        void* invoker_method;
        const char* name;
        Il2CppClass* klass;
        const Il2CppType* return_type;
        const void* parameters;
    };

    struct vec2 { float x{}, y{}; };
    struct vec3 { float x{}, y{}, z{}; };
    struct vec4 { float x{}, y{}, z{}, w{}; };
    struct quat { float x{}, y{}, z{}, w{}; };
    struct color_t { float r{}, g{}, b{}, a{ 1.0f }; };
    struct mat4x4 { float m[ 16 ]{}; };

    struct api_t {
        HMODULE game_assembly = nullptr;
        HMODULE unity_player = nullptr;

        Il2CppDomain* ( *domain_get )( ) = nullptr;
        const Il2CppAssembly** ( *domain_get_assemblies )( const Il2CppDomain*, std::size_t* ) = nullptr;
        const Il2CppImage* ( *assembly_get_image )( const Il2CppAssembly* ) = nullptr;
        Il2CppThread* ( *thread_current )( ) = nullptr;
        Il2CppThread* ( *thread_attach )( Il2CppDomain* ) = nullptr;

        Il2CppClass* ( *class_from_name )( const Il2CppImage*, const char* ns, const char* name ) = nullptr;
        const char* ( *class_get_name )( Il2CppClass* ) = nullptr;
        const char* ( *class_get_namespace )( Il2CppClass* ) = nullptr;
        Il2CppClass* ( *class_get_parent )( Il2CppClass* ) = nullptr;
        Il2CppClass* ( *class_get_element_class )( Il2CppClass* ) = nullptr;
        void ( *runtime_class_init )( Il2CppClass* ) = nullptr;

        FieldInfo* ( *class_get_field_from_name )( Il2CppClass*, const char* name ) = nullptr;
        FieldInfo* ( *class_get_fields )( Il2CppClass*, void** iter ) = nullptr;
        const char* ( *field_get_name )( FieldInfo* ) = nullptr;
        const Il2CppType* ( *field_get_type )( FieldInfo* ) = nullptr;
        int ( *field_get_flags )( FieldInfo* ) = nullptr;
        std::size_t ( *field_get_offset )( FieldInfo* ) = nullptr;
        void ( *field_get_value )( Il2CppObject*, FieldInfo*, void* val ) = nullptr;
        void ( *field_set_value )( Il2CppObject*, FieldInfo*, void* val ) = nullptr;
        void ( *field_static_get_value )( FieldInfo*, void* val ) = nullptr;

        const MethodInfo* ( *class_get_method_from_name )( Il2CppClass*, const char* name, int args ) = nullptr;
        const MethodInfo* ( *class_get_methods )( Il2CppClass*, void** iter ) = nullptr;
        const char* ( *method_get_name )( const MethodInfo* ) = nullptr;
        std::uint32_t ( *method_get_param_count )( const MethodInfo* ) = nullptr;
        const Il2CppType* ( *method_get_param )( const MethodInfo*, std::uint32_t index ) = nullptr;
        Il2CppObject* ( *runtime_invoke )( const MethodInfo*, void* obj, void** params, Il2CppObject** exc ) = nullptr;
        void* ( *resolve_icall )( const char* name ) = nullptr;

        Il2CppString* ( *string_new )( const char* str ) = nullptr;
        const wchar_t* ( *string_chars )( Il2CppString* ) = nullptr;
        std::int32_t ( *string_length )( Il2CppString* ) = nullptr;

        Il2CppArray* ( *array_new )( Il2CppClass* elem_type, std::uintptr_t len ) = nullptr;
        std::uint32_t ( *array_length )( Il2CppArray* ) = nullptr;
        std::int32_t ( *class_array_element_size )( Il2CppClass* ) = nullptr;
        Il2CppObject* ( *object_new )( Il2CppClass* ) = nullptr;
        void* ( *object_unbox )( Il2CppObject* ) = nullptr;
        Il2CppClass* ( *object_get_class )( Il2CppObject* ) = nullptr;
        const Il2CppType* ( *class_get_type )( Il2CppClass* ) = nullptr;
        Il2CppObject* ( *type_get_object )( const Il2CppType* ) = nullptr;
        const char* ( *type_get_name )( const Il2CppType* ) = nullptr;
        std::uintptr_t ( *gchandle_new )( Il2CppObject* obj, bool pinned ) = nullptr;
        void ( *gchandle_free )( std::uintptr_t gchandle ) = nullptr;
    };

    inline api_t g_api{};

    bool init( );
    void ensure_thread_attached( );

    Il2CppClass* find_class( const char* ns, const char* name );
    Il2CppObject* get_system_type( Il2CppClass* klass );
    std::int32_t get_field_offset( Il2CppClass* klass, const char* field_name );
    const MethodInfo* find_method( Il2CppClass* klass, const char* name, int param_count = -1 );
    const MethodInfo* find_method_with_param_type( Il2CppClass* klass, const char* name, int param_count, int param_idx, const char* type_substr );

    // Bounds-checked memory & C# container helpers (no SEH / RtlAddFunctionTable dependency)
    bool safe_ptr( const void* p );
    bool is_exec_addr( HMODULE mod, const void* addr );
    bool is_writable_addr( HMODULE mod, const void* addr );
    Il2CppClass* safe_get_class( const void* obj );
    // True when obj is a valid UnityEngine.Object wrapper whose native m_CachedPtr (@0x10) is still alive.
    inline bool unity_obj_alive( void* obj ) {
        if ( !safe_get_class( obj ) ) return false;
        return safe_ptr( *reinterpret_cast< void* const* >( static_cast< const std::uint8_t* >( obj ) + 0x10 ) );
    }
    // Strong GC root for managed objects stored in native C++ containers across frames.
    // Uses uintptr_t so both 32-bit (Unity <=2021) and 64-bit (Unity 2022+/6) Il2CppGCHandle ABIs work without truncation.
    inline std::uintptr_t gc_retain( void* obj ) {
        return ( safe_ptr( obj ) && g_api.gchandle_new )
            ? g_api.gchandle_new( static_cast< Il2CppObject* >( obj ), false )
            : 0;
    }
    inline void gc_release( std::uintptr_t& handle ) {
        if ( handle != 0 ) {
            if ( g_api.gchandle_free ) g_api.gchandle_free( handle );
            handle = 0;
        }
    }
    template<typename T>
    inline T read_field( void* obj, std::int32_t off, T fallback = {} ) {
        if ( !safe_ptr( obj ) || off < 0 || off > 0x10000 ) return fallback;
        return *reinterpret_cast< const T* >( static_cast< const std::uint8_t* >( obj ) + off );
    }

    template<typename T>
    inline bool write_field( void* obj, std::int32_t off, const T& val ) {
        if ( !safe_ptr( obj ) || off < 0 || off > 0x10000 ) return false;
        *reinterpret_cast< T* >( static_cast< std::uint8_t* >( obj ) + off ) = val;
        return true;
    }

    std::string read_cs_string( void* cs_str );
    Il2CppObject* invoke_safe( const MethodInfo* m, void* obj, void** params = nullptr );
    void* resolve_icall_cached( const char* name );

    // Read C# List<T> raw item pointer array & count
    bool read_cs_list( void* list_obj, std::vector< void* >& out_ptrs );
    // Read C# Dictionary<K,V> values (object/struct pointers at entry + value_off)
    bool read_cs_dict_ptrs( void* dict_obj, std::vector< void* >& out_values );
    bool read_cs_dict_kv( void* dict_obj, std::vector< std::pair< std::uint64_t, void* > >& out_kv );
    // Read C# single-dimensional reference array (object[])
    bool read_cs_array_ptrs( void* arr_obj, std::vector< void* >& out_ptrs );

    // Runtime pointer-pattern scanner for UnityPlayer.dll
    std::uintptr_t pattern_scan_module( HMODULE mod, const char* ida_pattern );
}
