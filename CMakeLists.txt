cmake_minimum_required(VERSION 3.22)
project(AssetPipeline LANGUAGES CXX)

add_executable(preview renderer/main.cpp)
target_compile_features(preview PRIVATE cxx_std_20)
set_target_properties(preview PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin"
)
target_compile_options(preview PRIVATE -Wall -Wextra)

if(WIN32)
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpmachine
        OUTPUT_VARIABLE target OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT target STREQUAL "x86_64-w64-mingw32")
        message(FATAL_ERROR "Use the MinGW-w64 x64 toolchain for Windows.")
    endif()

    # Keep the ZIP independent of the MinGW runtime DLLs.
    target_compile_options(preview PRIVATE -fopenmp "-ffile-prefix-map=${PROJECT_SOURCE_DIR}=.")
    target_link_options(preview PRIVATE -static -municode -fopenmp -s -Wl,--no-insert-timestamp)
    target_link_libraries(preview PRIVATE z)

    get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(prefix "${compiler_dir}" DIRECTORY)
    set(LICENSE_DIR "${prefix}/share/licenses" CACHE PATH "MinGW runtime licenses")
    add_custom_target(package-win
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DLICENSE_DIR=${LICENSE_DIR}" -P "${PROJECT_SOURCE_DIR}/cmake/PackageWindows.cmake"
        DEPENDS preview
        VERBATIM
    )
else()
    find_package(ZLIB REQUIRED)
    target_link_libraries(preview PRIVATE ZLIB::ZLIB)
    find_package(OpenMP QUIET COMPONENTS CXX)
    if(OpenMP_CXX_FOUND)
        target_link_libraries(preview PRIVATE OpenMP::OpenMP_CXX)
    endif()
endif()
