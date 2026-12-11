# Copyright © 2025 CCP ehf.

#[[
Defines our supported build configurations, also known as build flavors.

This compliments the use of toolchain files, as only Carbon components should be configured with these extra types.
Options placed in the toolchain files apply to both this top level project and it's dependencies, whether they be carbon-components or not.

While it is desierable for all dependencies to share the same build flags and other settings provided by the toolchain,
we do not want 3rd party dependencies to be configured with the settings provided by this file.
]]
# Every flavor a Carbon component is published in. The published package holds one build of each.
set(CCP_BUILD_FLAVORS Debug TrinityDev Internal Release)

# A build folder holds one flavor: the one its preset's vcpkg triplet installed dependencies for.
# This applies to multi-config generators too (Visual Studio, Xcode, Ninja Multi-Config): any other configuration
# would build against that flavor's dependencies.
if (NOT CMAKE_BUILD_TYPE IN_LIST CCP_BUILD_FLAVORS)
    message(FATAL_ERROR "CMAKE_BUILD_TYPE is '${CMAKE_BUILD_TYPE}', expected one of: ${CCP_BUILD_FLAVORS}. "
        "Configure with a preset, e.g. cmake --preset x64-windows-trinitydev")
endif()
set(CMAKE_BUILD_TYPE "${CMAKE_BUILD_TYPE}" CACHE STRING "Build flavor, one of: ${CCP_BUILD_FLAVORS}" FORCE)
message(STATUS "Building configuration ${CMAKE_BUILD_TYPE}")

set(CMAKE_CONFIGURATION_TYPES ${CMAKE_BUILD_TYPE} CACHE STRING "The build flavor only" FORCE)

# Create a new configuration based on an existing one
function(create_new_build_config config prototype)
    message(STATUS "Creating new build config '${config}' based on '${prototype}'")

    string(TOUPPER ${config} CONFIG)
    string(TOUPPER ${prototype} PROTOTYPE)

    # Copies the compiler flags of every language enabled so far: languages enabled after this
    # call get no flags for the new configuration.
    get_property(languages GLOBAL PROPERTY ENABLED_LANGUAGES)
    list(REMOVE_ITEM languages NONE)
    foreach(lang IN LISTS languages)
        set(CMAKE_${lang}_FLAGS_${CONFIG}
            "${CMAKE_${lang}_FLAGS_${PROTOTYPE}}" CACHE STRING
            "Flags used by the ${lang} compiler during ${config} builds."
            FORCE)
        mark_as_advanced(CMAKE_${lang}_FLAGS_${CONFIG})
    endforeach()
    set(CMAKE_EXE_LINKER_FLAGS_${CONFIG}
        ${CMAKE_EXE_LINKER_FLAGS_${PROTOTYPE}} CACHE STRING
        "Flags used for linking binaries during ${config} builds."
        FORCE)
    set(CMAKE_MODULE_LINKER_FLAGS_${CONFIG}
        ${CMAKE_MODULE_LINKER_FLAGS_${PROTOTYPE}} CACHE STRING
        "Flags used for linking modules during ${config} builds."
        FORCE)
    set(CMAKE_SHARED_LINKER_FLAGS_${CONFIG}
        ${CMAKE_SHARED_LINKER_FLAGS_${PROTOTYPE}} CACHE STRING
        "Flags used by the shared libraries linker during ${config} builds."
        FORCE)
    mark_as_advanced(
        CMAKE_EXE_LINKER_FLAGS_${CONFIG}
        CMAKE_SHARED_LINKER_FLAGS_${CONFIG})
endfunction()

create_new_build_config(Internal Release)
create_new_build_config(TrinityDev Internal)

function(add_trinity_dev_debug_flags target)
    if (MSVC)
        # Set debug options
        get_target_property(options ${target} COMPILE_OPTIONS)
        string(REGEX REPLACE "<CONFIG:TrinityDev>,/Zi,>" "<CONFIG:TrinityDev>,/ZI,>" options "${options}")
        string(REGEX REPLACE "<CONFIG:TrinityDev>,/O2,>" "<CONFIG:TrinityDev>,/Od,>" options "${options}")
        set_target_properties(${target} PROPERTIES COMPILE_OPTIONS "${options}")
        # Disable /GL and /LTCG for /ZI support
        set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_TRINITYDEV OFF)
        target_link_options(${target} PRIVATE "$<IF:$<CONFIG:TrinityDev>,/LTCG:OFF,>")
    elseif(APPLE)
        # No optimization, as /Od on MSVC, so that TrinityDev can be debugged
        target_compile_options(${target} PRIVATE "$<IF:$<CONFIG:TrinityDev>,-O0,>")
    endif()
endfunction()

if (MSVC)
    # https://docs.microsoft.com/en-us/cpp/build/reference/z7-zi-zi-debug-information-format?view=msvc-150
    add_compile_options($<IF:$<OR:$<CONFIG:Release>,$<CONFIG:Internal>>,/Zi,>)
    # Generate Debug Info
    add_link_options(/DEBUG:FULL)

    # Take manual control over these flags: https://gitlab.kitware.com/cmake/cmake/-/issues/19084
    set(CMAKE_CXX_FLAGS_DEBUG "")
    set(CMAKE_CXX_FLAGS_TRINITYDEV "")
    set(CMAKE_C_FLAGS_TRINITYDEV "")
    set(CMAKE_SHARED_LINKER_FLAGS_TRINITYDEV "")
    set(CMAKE_EXE_LINKER_FLAGS_TRINITYDEV "")

    add_compile_options($<IF:$<CONFIG:Debug>,/ZI,>)
    add_compile_options($<IF:$<CONFIG:Debug>,/Od,>)

    # Default flags which we can override
    add_compile_options($<IF:$<CONFIG:TrinityDev>,/Zi,>)
    add_compile_options($<IF:$<CONFIG:TrinityDev>,/O2,>)
endif()
