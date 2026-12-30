cmake_minimum_required(VERSION 3.22)
project(AssetPipeline VERSION 0.3.0 LANGUAGES C CXX)
set(CMAKE_CXX_EXTENSIONS OFF)
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
set(JSON_Install OFF)
set(UTF8PROC_INSTALL OFF CACHE BOOL "Skip dependency install targets")
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
)
FetchContent_Declare(utf8proc
    URL https://github.com/JuliaStrings/utf8proc/releases/download/v2.10.0/utf8proc-2.10.0.tar.gz
    URL_HASH SHA256=276a37dc4d1dd24d7896826a579f4439d1e5fe33603add786bb083cab802e23e
)
FetchContent_MakeAvailable(json utf8proc)

add_library(asset_core STATIC core/geometry.cpp core/glb.cpp core/off.cpp core/project.cpp)
target_include_directories(asset_core PUBLIC core)
target_compile_features(asset_core PUBLIC cxx_std_20)
target_link_libraries(asset_core PUBLIC nlohmann_json::nlohmann_json PRIVATE utf8proc)

add_library(asset_cli STATIC cli/convert.cpp cli/openscad.cpp renderer/render.cpp)
target_include_directories(asset_cli PUBLIC cli)
target_link_libraries(asset_cli PUBLIC asset_core)
add_executable(asset-pipeline cli/main.cpp)
target_link_libraries(asset-pipeline PRIVATE asset_cli)
set_target_properties(asset-pipeline PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin")
foreach(target IN ITEMS asset_core asset_cli asset-pipeline)
    target_compile_options(${target} PRIVATE -Wall -Wextra -ffp-contract=off)
endforeach()

if(WIN32)
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpmachine
        OUTPUT_VARIABLE target OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT target STREQUAL "x86_64-w64-mingw32")
        message(FATAL_ERROR "Use the MinGW-w64 x64 toolchain for Windows.")
    endif()
    target_compile_options(asset_cli PRIVATE -fopenmp)
    target_link_options(asset_cli INTERFACE -static -fopenmp -s -Wl,--no-insert-timestamp)
    target_link_options(asset-pipeline PRIVATE -municode)
    target_link_libraries(asset_cli PUBLIC z)

    get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(prefix "${compiler_dir}" DIRECTORY)
    set(LICENSE_DIR "${prefix}/share/licenses" CACHE PATH "MinGW runtime licenses")
    add_custom_target(package-win
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DASSET_VERSION=${PROJECT_VERSION}"
            "-DLICENSE_DIR=${LICENSE_DIR}" "-DJSON_DIR=${json_SOURCE_DIR}"
            "-DUTF8PROC_DIR=${utf8proc_SOURCE_DIR}" -P "${PROJECT_SOURCE_DIR}/cmake/PackageWindows.cmake"
        DEPENDS asset-pipeline
        VERBATIM
    )
else()
    find_package(ZLIB REQUIRED)
    target_link_libraries(asset_cli PUBLIC ZLIB::ZLIB)
    find_package(OpenMP QUIET COMPONENTS CXX)
    if(OpenMP_CXX_FOUND)
        target_link_libraries(asset_cli PRIVATE OpenMP::OpenMP_CXX)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(asset_tests tests/main.cpp tests/geometry_test.cpp tests/glb_test.cpp
                   tests/off_test.cpp tests/cli_test.cpp)
    target_link_libraries(asset_tests PRIVATE asset_cli)
    target_compile_options(asset_tests PRIVATE -Wall -Wextra -ffp-contract=off)
    foreach(suite IN ITEMS geometry glb off project cli preview)
        add_test(NAME ${suite} COMMAND asset_tests ${suite} "${PROJECT_SOURCE_DIR}")
    endforeach()
    add_test(NAME help COMMAND asset-pipeline --help)
    set_tests_properties(help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: asset-pipeline")
    add_test(NAME missing_output COMMAND asset-pipeline missing.json --png)
    set_tests_properties(missing_output PROPERTIES WILL_FAIL TRUE)
    if(WIN32)
        add_executable(openscad_stub tests/openscad_stub.cpp)
        add_executable(console_test tests/console_test.cpp)
        foreach(target IN ITEMS openscad_stub console_test)
            target_compile_features(${target} PRIVATE cxx_std_20)
            target_compile_options(${target} PRIVATE -Wall -Wextra)
            target_link_options(${target} PRIVATE -static -municode)
        endforeach()
        add_test(NAME windows_cli COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:asset-pipeline>" "-DSTUB=$<TARGET_FILE:openscad_stub>"
            "-DCONSOLE=$<TARGET_FILE:console_test>" -P "${PROJECT_SOURCE_DIR}/tests/windows.cmake")
    endif()
    find_program(OPENSCAD_PROGRAM NAMES openscad.com openscad HINTS "$ENV{ProgramFiles}/OpenSCAD")
    if(OPENSCAD_PROGRAM OR DEFINED ENV{OPENSCAD})
        add_test(NAME openscad COMMAND asset_tests openscad)
        if(NOT DEFINED ENV{OPENSCAD})
            set_tests_properties(openscad PROPERTIES ENVIRONMENT "OPENSCAD=${OPENSCAD_PROGRAM}")
        endif()
    endif()
endif()
