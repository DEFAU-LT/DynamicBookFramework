cmake_minimum_required(VERSION 3.21)

project(DynamicBookFramework VERSION 2.1.2 LANGUAGES CXX)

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

#---------------------------------------------------------
# Core: pure C++ (no CommonLib, no Windows). Book model, pagination, text conversion.
# Unit tested by DBFTests and by g++ outside Windows.
#---------------------------------------------------------
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS "src/core/*.cpp" "src/core/*.h")
add_library(DBFCore STATIC ${CORE_SOURCES})
target_include_directories(DBFCore PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_compile_features(DBFCore PUBLIC cxx_std_23)

option(NEWMOD_TESTS "Build the core unit tests" ON)
if(NEWMOD_TESTS)
    file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "tests/*.cpp" "tests/*.h")
    add_executable(DBFTests ${TEST_SOURCES})
    target_link_libraries(DBFTests PRIVATE DBFCore)
endif()

# Build tool for the Flash side (used by swf/build-swf.ps1): splices our compiled BookMenu
# class into the vanilla book.swf.
add_executable(SwfSplice tools/swfsplice/main.cpp tools/swfsplice/Inflate.cpp tools/swfsplice/Inflate.h)

#---------------------------------------------------------
# Plugin: src/*.cpp + engine + api + features, on top of core.
#---------------------------------------------------------
file(GLOB PLUGIN_SOURCES CONFIGURE_DEPENDS "src/*.cpp" "src/engine/*.cpp" "src/api/*.cpp" "src/features/*.cpp")
file(GLOB PLUGIN_HEADERS CONFIGURE_DEPENDS "include/*.h" "src/engine/*.h" "src/api/*.h" "src/features/*.h")

add_commonlibsse_plugin(${PROJECT_NAME}
    AUTHOR "DEFAU-LT"
    SOURCES ${PLUGIN_SOURCES} ${PLUGIN_HEADERS} "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
)

target_include_directories(${PROJECT_NAME}
    PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}/include"
)
target_link_libraries(${PROJECT_NAME} PRIVATE DBFCore)

target_precompile_headers(${PROJECT_NAME} PRIVATE "include/PCH.h")
# includes <Windows.h> on its own; keep it out of the game headers' precompiled header
set_source_files_properties("src/engine/Clipboard.cpp" "src/engine/KeyboardLayout.cpp" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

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
    # data/: DynamicBookFramework.esp (tools/makeesp/make_esp.py) and the Open Animation Replacer
    # reading/writing configs (docs/Design.md 10n)
    add_custom_command(
        TARGET "${PROJECT_NAME}" POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/data" "${OUTPUT_FOLDER}"
        VERBATIM
    )
    # Our book.swf (built by swf/build-swf.ps1) replaces the vanilla one through the mod folder;
    # the BSA stays untouched.
    if(EXISTS "${PROJECT_SOURCE_DIR}/dist/Interface/book.swf")
        add_custom_command(
            TARGET "${PROJECT_NAME}" POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${OUTPUT_FOLDER}/Interface"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PROJECT_SOURCE_DIR}/dist/Interface/book.swf" "${OUTPUT_FOLDER}/Interface/book.swf"
            VERBATIM
        )
    endif()
endif()
