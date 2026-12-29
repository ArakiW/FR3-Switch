# Native Windows devkitPro toolchain for Nintendo Switch (FR3-SWITCH)
# Zero Docker/MSYS2 overhead; embeds DEVKITPRO via linker launcher for standalone Ninja rebuilds.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES FR3_SWITCH_SDK_ROOT)
list(REMOVE_DUPLICATES CMAKE_TRY_COMPILE_PLATFORM_VARIABLES)

if(NOT DEFINED FR3_SWITCH_SDK_ROOT OR "${FR3_SWITCH_SDK_ROOT}" STREQUAL "")
    if(DEFINED ENV{DEVKITPRO} AND IS_DIRECTORY "$ENV{DEVKITPRO}")
        set(FR3_SWITCH_SDK_ROOT "$ENV{DEVKITPRO}" CACHE PATH "Windows devkitPro SDK root")
    elseif(IS_DIRECTORY "E:/AI/RealRacing3-switch/.tools/devkitPro/msys64/opt/devkitpro")
        set(FR3_SWITCH_SDK_ROOT "E:/AI/RealRacing3-switch/.tools/devkitPro/msys64/opt/devkitpro" CACHE PATH "Windows devkitPro SDK root")
    elseif(IS_DIRECTORY "E:/AI/GT4/dkp/opt/devkitpro")
        set(FR3_SWITCH_SDK_ROOT "E:/AI/GT4/dkp/opt/devkitpro" CACHE PATH "Windows devkitPro SDK root")
    else()
        message(FATAL_ERROR "Set FR3_SWITCH_SDK_ROOT or DEVKITPRO to the Windows devkitPro SDK directory.")
    endif()
endif()

file(TO_CMAKE_PATH "${FR3_SWITCH_SDK_ROOT}" DEVKITPRO)
set(FR3_SWITCH_LOCAL_WINDOWS TRUE)

set(_fr3_a64_bin "${DEVKITPRO}/devkitA64/bin")
set(_fr3_nx "${DEVKITPRO}/libnx")
set(_fr3_tools "${DEVKITPRO}/tools/bin")

set(CMAKE_C_COMPILER "${_fr3_a64_bin}/aarch64-none-elf-gcc.exe")
set(CMAKE_CXX_COMPILER "${_fr3_a64_bin}/aarch64-none-elf-g++.exe")
set(CMAKE_ASM_COMPILER "${_fr3_a64_bin}/aarch64-none-elf-gcc.exe")
set(CMAKE_AR "${_fr3_a64_bin}/aarch64-none-elf-gcc-ar.exe")
set(CMAKE_RANLIB "${_fr3_a64_bin}/aarch64-none-elf-gcc-ranlib.exe")
set(CMAKE_READELF "${_fr3_a64_bin}/aarch64-none-elf-readelf.exe")
set(CMAKE_NM "${_fr3_a64_bin}/aarch64-none-elf-nm.exe")

set(NX_ELF2NRO_EXE "${_fr3_tools}/elf2nro.exe")
set(NX_ELF2NSO_EXE "${_fr3_tools}/elf2nso.exe")
set(NX_NACPTOOL_EXE "${_fr3_tools}/nacptool.exe")
set(NX_NPDMTOOL_EXE "${_fr3_tools}/npdmtool.exe")
set(NX_UAM_EXE "${_fr3_tools}/uam.exe")
set(NX_DEFAULT_ICON "${_fr3_nx}/default_icon.jpg")

foreach(_f IN ITEMS
    "${CMAKE_C_COMPILER}" "${CMAKE_CXX_COMPILER}" "${CMAKE_AR}" "${CMAKE_RANLIB}"
    "${_fr3_nx}/include/switch.h" "${_fr3_nx}/include/deko3d.h"
    "${_fr3_nx}/lib/libnx.a" "${_fr3_nx}/lib/libdeko3d.a"
    "${_fr3_nx}/switch.specs" "${_fr3_nx}/switch.ld"
    "${NX_ELF2NRO_EXE}" "${NX_ELF2NSO_EXE}" "${NX_NACPTOOL_EXE}" "${NX_UAM_EXE}")
    if(NOT EXISTS "${_f}" OR IS_DIRECTORY "${_f}")
        message(FATAL_ERROR "Missing Windows devkitPro SDK file: ${_f}")
    endif()
endforeach()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Golden Switch Cortex-A57 flags (NO -ffast-math; dual -fPIE; nopack-relative-relocs after switch.specs!)
set(_fr3_arch_flags "-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -ftls-model=local-exec -fPIE -ffunction-sections -fdata-sections -fno-math-errno -ffp-contract=off -D__SWITCH__")
set(CMAKE_C_FLAGS_INIT "${_fr3_arch_flags}")
set(CMAKE_CXX_FLAGS_INIT "${_fr3_arch_flags}")
set(CMAKE_ASM_FLAGS_INIT "-march=armv8-a+crc+crypto -mtune=cortex-a57 -fPIE -D__SWITCH__")

set(CMAKE_C_STANDARD_INCLUDE_DIRECTORIES "${_fr3_nx}/include")
set(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES "${_fr3_nx}/include")
set(CMAKE_C_STANDARD_LIBRARIES_INIT "-ldeko3d -lnx -lm")
set(CMAKE_CXX_STANDARD_LIBRARIES_INIT "-ldeko3d -lnx -lm")

# IMPORTANT: -Wl,-z,nopack-relative-relocs MUST come AFTER -specs=switch.specs!
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fPIE \"-specs=${_fr3_nx}/switch.specs\" -Wl,-z,nopack-relative-relocs -Wl,--gc-sections \"-L${_fr3_nx}/lib\"")

set(CMAKE_C_LINKER_LAUNCHER "${CMAKE_COMMAND};-E;env;DEVKITPRO=${DEVKITPRO}")
set(CMAKE_CXX_LINKER_LAUNCHER "${CMAKE_COMMAND};-E;env;DEVKITPRO=${DEVKITPRO}")
