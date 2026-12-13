# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED SOURCE_ROOT)
    message(FATAL_ERROR "Pass -DSOURCE_ROOT=<repository root>")
endif()
get_filename_component(SOURCE_ROOT "${SOURCE_ROOT}" ABSOLUTE)
set(launcher "${SOURCE_ROOT}/launcher")
if(NOT EXISTS "${launcher}/CMakeLists.txt" OR NOT EXISTS "${SOURCE_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "Not a launcher source tree: ${SOURCE_ROOT}")
endif()

file(GLOB obsolete LIST_DIRECTORIES false
    "${launcher}/minecraft/auth/steps/*"
    "${launcher}/minecraft/auth/AuthFlow.*"
    "${launcher}/minecraft/auth/AuthStep.*"
    "${launcher}/minecraft/auth/Parsers.*"
    "${launcher}/minecraft/auth/OAuth2ServerInfo.*"
    "${launcher}/minecraft/launch/ApplyAuthPatch.*"
    "${launcher}/ui/dialogs/MSALoginDialog.*"
    "${launcher}/ui/dialogs/ElybyLoginDialog.*"
    "${launcher}/ui/dialogs/CustomLoginDialog.*"
    "${launcher}/ui/dialogs/ProfileSetupDialog.*"
    "${launcher}/ui/dialogs/skins/SkinManageDialog.*")
if(obsolete)
    message(FATAL_ERROR "Removed remote-account modules returned: ${obsolete}")
endif()

foreach(build_file IN ITEMS "${SOURCE_ROOT}/CMakeLists.txt" "${launcher}/CMakeLists.txt")
    file(READ "${build_file}" content)
    if(content MATCHES "NetworkAuth|Launcher_MSA_CLIENT_ID|Launcher_ELYBY_CLIENT_ID|Launcher_LOGIN_CALLBACK_URL")
        message(FATAL_ERROR "Obsolete authentication dependency in ${build_file}")
    endif()
endforeach()

# Validate literal launcher source entries; generated files and expressions are intentionally excluded.
file(STRINGS "${launcher}/CMakeLists.txt" entries)
foreach(entry IN LISTS entries)
    string(STRIP "${entry}" entry)
    if(entry MATCHES "^[A-Za-z0-9_./-]+[.](cpp|h|ui|qrc)$")
        if(NOT EXISTS "${launcher}/${entry}" AND NOT EXISTS "${SOURCE_ROOT}/${entry}")
            message(FATAL_ERROR "Missing CMake source: ${entry}")
        endif()
    endif()
endforeach()
message(STATUS "LocalProfileSourceGuard passed (source structure only)")
