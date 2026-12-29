cmake_minimum_required(VERSION 3.20)
project(FR3_SWITCH LANGUAGES C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# 1. Offline Maxwell shader compilation (GLSL 4.60 -> uam.exe -> .dksh -> C header)
set(FR3_SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/switch/shaders")
set(FR3_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(FR3_DKSH_DIR "${FR3_GEN_DIR}/dksh")
set(FR3_EMBEDDED_SHADERS_H "${FR3_GEN_DIR}/fr3_embedded_shaders.h")
set(FR3_SHADER_MANIFEST "${FR3_GEN_DIR}/shader_manifest.json")

file(GLOB FR3_SHADER_SOURCES CONFIGURE_DEPENDS
    "${FR3_SHADER_DIR}/*.vert.glsl"
    "${FR3_SHADER_DIR}/*.frag.glsl"
)

add_custom_command(
    OUTPUT "${FR3_EMBEDDED_SHADERS_H}" "${FR3_SHADER_MANIFEST}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_shaders.py"
        --uam "${NX_UAM_EXE}"
        --shader-dir "${FR3_SHADER_DIR}"
        --out-dir "${FR3_DKSH_DIR}"
        --out-header "${FR3_EMBEDDED_SHADERS_H}"
        --out-manifest "${FR3_SHADER_MANIFEST}"
    DEPENDS ${FR3_SHADER_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_shaders.py"
    COMMENT "Compiling Switch Maxwell .dksh shaders with uam.exe"
    VERBATIM
)

add_custom_target(fr3_shaders DEPENDS "${FR3_EMBEDDED_SHADERS_H}")

# Common Switch link options: GNU Build ID + libdeko3d 0.5.0 --wrap guards + Citron MME compat + strong thread_detach
set(FR3_SWITCH_COMMON_LINK_OPTIONS
    "-Wl,--build-id=sha1"
    "-Wl,--defsym=fr3_switch_build_id_begin=ADDR(.note.gnu.build-id)"
    "-Wl,-u,__syscall_thread_detach"
    "-Wl,-u,__wrap_dkCmdBufBindStorageBuffers"
    "-Wl,-u,__wrap_nvIoctl"
    "-Wl,-u,__wrap_nvIoctl2"
    "-Wl,--wrap=nvGpuChannelGetErrorNotification"
    "-Wl,--wrap=dkCmdBufBindStorageBuffers"
    "-Wl,--wrap=dkCmdBufBindBlendStates"
    "-Wl,--wrap=nvIoctl"
    "-Wl,--wrap=nvIoctl2"
)

function(fr3_add_switch_nro target_name app_title app_author app_version)
    set_target_properties(${target_name} PROPERTIES SUFFIX ".elf")
    target_link_options(${target_name} PRIVATE ${FR3_SWITCH_COMMON_LINK_OPTIONS})

    set(_nacp "${CMAKE_CURRENT_BINARY_DIR}/${target_name}.nacp")
    set(_nro "${CMAKE_CURRENT_BINARY_DIR}/${target_name}.nro")
    set(_nro_tmp "${CMAKE_CURRENT_BINARY_DIR}/${target_name}.nro.tmp")

    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND "${NX_NACPTOOL_EXE}" --create "${app_title}" "${app_author}" "${app_version}" "${_nacp}"
        COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:${target_name}>" "${_nro_tmp}" "--icon=${NX_DEFAULT_ICON}" "--nacp=${_nacp}"
        COMMAND "${CMAKE_COMMAND}" -E rename "${_nro_tmp}" "${_nro}"
        COMMENT "Packaging ${target_name}.nro"
        VERBATIM
    )
endfunction()

# 2. Phase 1 deko3d smoke-test target
add_executable(fr3_deko_smoke
    switch/src/smoke_main.cpp
    switch/src/switch_runtime_core.cpp
    switch/src/deko3d/deko3d_wraps.cpp
    switch/src/deko3d/fr3_mme_compat.cpp
    "${FR3_EMBEDDED_SHADERS_H}"
)
add_dependencies(fr3_deko_smoke fr3_shaders)
target_include_directories(fr3_deko_smoke PRIVATE "${FR3_GEN_DIR}")
fr3_add_switch_nro(fr3_deko_smoke "Ford Racing 3 Smoke" "FR3-SWITCH" "0.1.0")

# 3. Full Ford Racing 3 Game Core Library (596 sanitized LP64 C files from upstream/fr3-re)
set(FR3_SRC_DIR "${CMAKE_CURRENT_BINARY_DIR}/fr3_src")
file(GLOB_RECURSE FR3_GAME_C_SOURCES CONFIGURE_DEPENDS "${FR3_SRC_DIR}/*.c")
# Exclude PC-only files replaced by native Switch implementations
list(FILTER FR3_GAME_C_SOURCES EXCLUDE REGEX "/modules5/sound/pc/a_stream\\.c$")
list(FILTER FR3_GAME_C_SOURCES EXCLUDE REGEX "/modules5/sound/pc/wma\\.c$")
list(FILTER FR3_GAME_C_SOURCES EXCLUDE REGEX "/modules5/graphics/pc/playmov\\.c$")
list(FILTER FR3_GAME_C_SOURCES EXCLUDE REGEX "/unnamed/fpu\\.c$")
list(FILTER FR3_GAME_C_SOURCES EXCLUDE REGEX "/unnamed/memstat\\.c$")
list(FILTER FR3_GAME_C_SOURCES EXCLUDE REGEX "/zlib/[^/]+\\.c$")

if(FR3_GAME_C_SOURCES)
    add_library(fr3_game STATIC ${FR3_GAME_C_SOURCES})
    target_include_directories(fr3_game PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/switch/include_compat"
        "${CMAKE_CURRENT_SOURCE_DIR}/switch/src/platform"
        "${FR3_SRC_DIR}/include"
        "${DEVKITPRO}/portlibs/switch/include"
    )
    target_compile_definitions(fr3_game PRIVATE
        __stdcall=
        __cdecl=
        "__int64=long long"
        _WINDOWS
        WIN32
    )
    target_compile_options(fr3_game PRIVATE
        -std=gnu11
        -fshort-wchar
        -include "${CMAKE_CURRENT_SOURCE_DIR}/switch/include_compat/fr3_crt_compat.h"
        -Werror=implicit-function-declaration
        -Werror=int-conversion
        -Wno-incompatible-pointer-types
        -Wno-discarded-qualifiers
        -Wno-pointer-sign
        -Wno-unused-variable
        -Wno-unused-but-set-variable
        -Wno-unused-function
        -Wno-parentheses
        -Wno-switch
        -Wno-format
        -Wno-char-subscripts
        -Wno-missing-braces
        -Wno-sequence-point
        -Wno-address
        -Wno-array-bounds
        -Wno-stringop-overflow
        -Wno-stringop-truncation
        -Wno-restrict
        -Wno-dangling-pointer
    )

    # 4. Decompiled missing-file C implementations (exact same LP64/short-wchar flags as fr3_game)
    file(GLOB FR3_MISSING_DECOMPILED_C CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/switch/src/missing/*.c"
    )
    list(FILTER FR3_MISSING_DECOMPILED_C EXCLUDE REGEX "/fr3_todo_stubs\\.c$")

    set(FR3_MISSING_OBJ_TARGET "")
    if(FR3_MISSING_DECOMPILED_C)
        add_library(fr3_missing_objs OBJECT ${FR3_MISSING_DECOMPILED_C})
        target_include_directories(fr3_missing_objs PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/switch/include_compat"
            "${CMAKE_CURRENT_SOURCE_DIR}/switch/src/platform"
            "${FR3_SRC_DIR}/include"
            "${FR3_SRC_DIR}/fr3/source/database"
            "${DEVKITPRO}/portlibs/switch/include"
        )
        target_compile_definitions(fr3_missing_objs PRIVATE
            __stdcall=
            __cdecl=
            "__int64=long long"
            _WINDOWS
            WIN32
        )
        target_compile_options(fr3_missing_objs PRIVATE
            -std=gnu11
            -fshort-wchar
            -include "${CMAKE_CURRENT_SOURCE_DIR}/switch/include_compat/fr3_crt_compat.h"
            -Werror=implicit-function-declaration
            -Werror=int-conversion
            -Wno-incompatible-pointer-types
            -Wno-discarded-qualifiers
            -Wno-pointer-sign
            -Wno-unused-variable
            -Wno-unused-but-set-variable
            -Wno-unused-function
            -Wno-parentheses
            -Wno-switch
            -Wno-format
            -Wno-char-subscripts
            -Wno-missing-braces
            -Wno-sequence-point
            -Wno-address
            -Wno-array-bounds
            -Wno-stringop-overflow
            -Wno-stringop-truncation
            -Wno-restrict
            -Wno-dangling-pointer
        )
        set(FR3_MISSING_OBJ_TARGET $<TARGET_OBJECTS:fr3_missing_objs>)
    endif()

    # 5. Native Switch platform + deko3d executable
    add_executable(fr3_switch
        switch/src/fr3_switch_main.cpp
        switch/src/switch_runtime_core.cpp
        switch/src/deko3d/deko3d_wraps.cpp
        switch/src/deko3d/fr3_mme_compat.cpp
        switch/src/deko3d/fr3_d3d9_deko.cpp
        switch/src/deko3d/fr3_dirdraw.cpp
        switch/src/platform/fr3_crt_compat.c
        switch/src/platform/fr3_rodata_tables.c
        switch/src/platform/fr3_playmov_switch.c
        switch/src/platform/fr3_tlate_zh_data.c
        switch/src/platform/fr3_switch_cfg.cpp
        switch/src/platform/fr3_cjk_font.cpp
        switch/src/platform/fr3_switch_overlay.cpp
        switch/src/platform/fr3_win32_shim.cpp
        switch/src/platform/fr3_audio_switch.cpp
        switch/src/platform/fr3_input_switch.cpp
        switch/src/missing/fr3_todo_stubs.c
        ${FR3_MISSING_OBJ_TARGET}
        "${FR3_EMBEDDED_SHADERS_H}"
    )
    add_dependencies(fr3_switch fr3_shaders)
    target_include_directories(fr3_switch PRIVATE
        "${FR3_GEN_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/switch/src/deko3d"
        "${CMAKE_CURRENT_SOURCE_DIR}/switch/src/platform"
        "${CMAKE_CURRENT_SOURCE_DIR}/switch/include_compat"
        "${DEVKITPRO}/portlibs/switch/include"
        "${DEVKITPRO}/portlibs/switch/include/freetype2"
    )
    target_link_directories(fr3_switch PRIVATE
        "${DEVKITPRO}/portlibs/switch/lib"
    )
    target_link_libraries(fr3_switch PRIVATE
        fr3_game
        freetype harfbuzz freetype png16 bz2 z
        m
    )
    fr3_add_switch_nro(fr3_switch "Ford Racing 3" "FR3-SWITCH" "0.3.0")
endif()
