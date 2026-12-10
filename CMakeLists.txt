cmake_minimum_required(VERSION 3.21)

project(NewMod VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Generate Version.h and version.rc from templates.
configure_file(cmake/Version.h.in "${CMAKE_CURRENT_BINARY_DIR}/include/Version.h" @ONLY)
configure_file(cmake/version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)

#---------------------------------------------------------
# Deployment target (optional)
#   SKYRIM_MODS_FOLDER = MO2 "mods" folder  -> <folder>/<ProjectName>/SKSE/Plugins
#   SKYRIM_FOLDER      = game folder        -> <folder>/Data/SKSE/Plugins
#---------------------------------------------------------
if(DEFINED ENV{SKYRIM_MODS_FOLDER} AND IS_DIRECTORY "$ENV{SKYRIM_MODS_FOLDER}")
    set(OUTPUT_FOLDER "$ENV{SKYRIM_MODS_FOLDER}/${PROJECT_NAME}")
elseif(DEFINED ENV{SKYRIM_FOLDER} AND IS_DIRECTORY "$ENV{SKYRIM_FOLDER}/Data")
    set(OUTPUT_FOLDER "$ENV{SKYRIM_FOLDER}/Data")
endif()

#---------------------------------------------------------
# CommonLibSSE-NG (alandtse fork, release v20.0.0, shared between mods)
#   One DLL for SE 1.5.97, AE 1.6.x / 1.7.x and VR by default.
#   Turn runtimes off with -DENABLE_SKYRIM_VR=OFF etc. (note: the prebuilt
#   CommonLib bundle only matches the default all-on configuration).
#---------------------------------------------------------
# Shared copy used by every mod (Repos/Shared/CommonLibSSE-NG). Override with the
# COMMONLIB_SSE_FOLDER environment variable or -DCOMMONLIB_SSE_FOLDER=...
set(COMMONLIB_SSE_FOLDER "$ENV{COMMONLIB_SSE_FOLDER}" CACHE PATH "CommonLibSSE-NG source folder")
if(NOT COMMONLIB_SSE_FOLDER)
    set(COMMONLIB_SSE_FOLDER "${CMAKE_CURRENT_SOURCE_DIR}/../Shared/CommonLibSSE-NG" CACHE PATH "" FORCE)
endif()
if(NOT EXISTS "${COMMONLIB_SSE_FOLDER}/CMakeLists.txt")
    message(FATAL_ERROR "CommonLibSSE-NG not found at ${COMMONLIB_SSE_FOLDER}")
endif()
# Release links the shared prebuilt bundle (set in CMakePresets.json), so CommonLib is never
# recompiled. Debug builds it from source into this project's build folder.
message(STATUS "CommonLibSSE-NG: ${COMMONLIB_SSE_FOLDER}")
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMONLIB_SSE_FOLDER}" "${CMAKE_CURRENT_BINARY_DIR}/CommonLibSSE-NG" EXCLUDE_FROM_ALL)
include("${COMMONLIB_SSE_FOLDER}/cmake/CommonLibSSE.cmake")

file(GLOB_RECURSE PLUGIN_SOURCES CONFIGURE_DEPENDS "src/*.cpp")
file(GLOB_RECURSE PLUGIN_HEADERS CONFIGURE_DEPENDS "include/*.h")

add_commonlibsse_plugin(${PROJECT_NAME}
    AUTHOR "DEFAU-LT"
    SOURCES ${PLUGIN_SOURCES} ${PLUGIN_HEADERS} "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
)

target_include_directories(${PROJECT_NAME}
    PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_BINARY_DIR}/include"
)

target_precompile_headers(${PROJECT_NAME} PRIVATE "include/PCH.h")

#---------------------------------------------------------
# Post-build copy
#---------------------------------------------------------
if(DEFINED OUTPUT_FOLDER)
    set(DLL_FOLDER "${OUTPUT_FOLDER}/SKSE/Plugins")
    message(STATUS "SKSE plugin output folder: ${DLL_FOLDER}")
    add_custom_command(
        TARGET "${PROJECT_NAME}" POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DLL_FOLDER}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${DLL_FOLDER}/$<TARGET_FILE_NAME:${PROJECT_NAME}>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_PDB_FILE:${PROJECT_NAME}>" "${DLL_FOLDER}/$<TARGET_PDB_FILE_NAME:${PROJECT_NAME}>"
        VERBATIM
    )
endif()
