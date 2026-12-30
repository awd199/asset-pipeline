cmake_minimum_required(VERSION 3.22)

if(NOT ASSET_VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
    message(FATAL_ERROR "Expected the project version from CMake.")
endif()
set(root "asset-pipeline-${ASSET_VERSION}-windows-x64")

function(stage source destination)
    get_filename_component(directory "${root}/${destination}" DIRECTORY)
    file(MAKE_DIRECTORY "${directory}")
    file(COPY_FILE "${source}" "${root}/${destination}" ONLY_IF_DIFFERENT)
endfunction()

set(files
    LICENSE README.md docs/radio.png pipeline.cmd bin/asset-pipeline.exe
    examples/stool.json examples/radio.json examples/robot.json
    examples/star.json examples/star.scad
)
foreach(path IN LISTS files)
    stage("${SOURCE_DIR}/${path}" "${path}")
endforeach()

set(notices
    crt/COPYING crt/COPYING.MinGW-w64-runtime.txt crt/COPYING.MinGW-w64.txt
    libwinpthread/COPYING zlib/LICENSE
)
# MSYS2 ships the runtime notices either together or under each library.
if(EXISTS "${LICENSE_DIR}/gcc-libs/COPYING3")
    list(APPEND notices gcc-libs/README gcc-libs/COPYING3 gcc-libs/COPYING.RUNTIME gcc-libs/COPYING.LIB)
else()
    foreach(lib IN ITEMS libgcc libstdc++ libgomp)
        list(APPEND notices "${lib}/COPYING3" "${lib}/COPYING.RUNTIME")
    endforeach()
endif()
foreach(path IN LISTS notices)
    stage("${LICENSE_DIR}/${path}" "licenses/${path}")
    list(APPEND files "licenses/${path}")
endforeach()

stage("${JSON_DIR}/LICENSE.MIT" "licenses/nlohmann-json/LICENSE.MIT")
stage("${UTF8PROC_DIR}/LICENSE.md" "licenses/utf8proc/LICENSE.md")
list(APPEND files licenses/nlohmann-json/LICENSE.MIT licenses/utf8proc/LICENSE.md)
list(TRANSFORM files PREPEND "${root}/")

# CMake's ZIP writer retains access times even with a fixed MTIME.
find_program(SEVEN_ZIP NAMES 7z 7zz HINTS "$ENV{ProgramFiles}/7-Zip" REQUIRED)
file(MAKE_DIRECTORY "${SOURCE_DIR}/dist")
set(target "${SOURCE_DIR}/dist/${root}.zip")
string(RANDOM suffix)
set(temp "${target}.${suffix}.tmp")
execute_process(
    COMMAND "${SEVEN_ZIP}" a -tzip -mtm=off -mtc=off -mta=off "${temp}" ${files}
    RESULT_VARIABLE status OUTPUT_QUIET
)
if(NOT status STREQUAL "0")
    file(REMOVE "${temp}")
    message(FATAL_ERROR "7-Zip failed: ${status}")
endif()

# Exercise the actual ZIP with a space in the path and no Node.js or MinGW DLLs on PATH.
set(check "${CMAKE_CURRENT_BINARY_DIR}/package test ${suffix}")
file(ARCHIVE_EXTRACT INPUT "${temp}" DESTINATION "${check}")
set(ENV{PATH} "$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
execute_process(
    COMMAND cmd.exe /d /c pipeline.cmd examples/stool.json output --png
    WORKING_DIRECTORY "${check}/${root}"
    RESULT_VARIABLE status
)
if(NOT status STREQUAL "0" OR NOT EXISTS "${check}/${root}/output/model.glb"
   OR NOT EXISTS "${check}/${root}/output/preview.png")
    file(REMOVE "${temp}")
    message(FATAL_ERROR "Extracted package failed its smoke test in ${check}")
endif()
file(REMOVE_RECURSE "${check}")
file(RENAME "${temp}" "${target}")
message(STATUS "Created ${target}")
