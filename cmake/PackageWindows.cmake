cmake_minimum_required(VERSION 3.22)

file(READ "${SOURCE_DIR}/package.json" metadata)
string(JSON name GET "${metadata}" name)
string(JSON version GET "${metadata}" version)
set(root "${name}-${version}-windows-x64")
if(NOT root MATCHES "^[a-zA-Z0-9][a-zA-Z0-9._+-]*$")
    message(FATAL_ERROR "Invalid package name or version")
endif()

function(stage source destination)
    get_filename_component(directory "${root}/${destination}" DIRECTORY)
    file(MAKE_DIRECTORY "${directory}")
    file(COPY_FILE "${source}" "${root}/${destination}" ONLY_IF_DIFFERENT)
endfunction()

set(files
    LICENSE README.md docs/radio.png pipeline.cmd pipeline.cjs bin/preview.exe
    src/geometry.js src/glb.js src/limits.js src/off.js
    src/project.js src/openscad.js src/render.js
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

# Keep CommonJS resolution when extracted inside an ES module project.
set(keep name version private engines license type)
string(JSON count LENGTH "${metadata}")
math(EXPR last "${count} - 1")
foreach(index RANGE ${last} 0 -1)
    string(JSON key MEMBER "${metadata}" ${index})
    if(NOT key IN_LIST keep)
        string(JSON metadata REMOVE "${metadata}" "${key}")
    endif()
endforeach()
file(WRITE "${root}/package.json" "${metadata}\n")
list(APPEND files package.json)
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

# Exercise the actual ZIP with a space in the path and no MinGW DLLs on PATH.
set(check "${CMAKE_CURRENT_BINARY_DIR}/package test ${suffix}")
file(ARCHIVE_EXTRACT INPUT "${temp}" DESTINATION "${check}")
find_program(node NAMES node REQUIRED)
get_filename_component(node_dir "${node}" DIRECTORY)
set(ENV{PATH} "${node_dir};$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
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
