cmake_minimum_required(VERSION 3.22)
string(RANDOM suffix)
set(root "${CMAKE_CURRENT_BINARY_DIR}/Windows CLI ${suffix}")
file(MAKE_DIRECTORY "${root}")
file(WRITE "${root}/input.json" [=[
{"version":1,"name":"Rádio ação","materials":{"M":{"color":"#abcdef"}},
 "parts":[{"name":"Test","material":"M","shape":"box","size":[1,1,1]}]}
]=])
execute_process(COMMAND "${CONSOLE}" "${CLI}" WORKING_DIRECTORY "${root}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CLI}" input.json saída WORKING_DIRECTORY "${root}"
    OUTPUT_FILE "${root}/out.txt" COMMAND_ERROR_IS_FATAL ANY)
file(READ "${root}/out.txt" actual)
string(STRIP "${actual}" actual)
if(NOT actual STREQUAL "Rádio ação | 12 triangles | saída")
    message(FATAL_ERROR "Expected redirected UTF-8 output, received '${actual}'")
endif()

file(WRITE "${root}/bad.scad" "cube([2,);")
function(expect_error program expected)
    set(ENV{OPENSCAD} "${program}")
    execute_process(COMMAND "${CLI}" bad.scad nested/output WORKING_DIRECTORY "${root}"
        RESULT_VARIABLE status ERROR_VARIABLE error ERROR_STRIP_TRAILING_WHITESPACE
        ENCODING UTF-8 TIMEOUT 10)
    if(NOT status STREQUAL "1" OR NOT error STREQUAL expected OR EXISTS "${root}/nested")
        message(FATAL_ERROR "Unexpected result for ${program} (${status}): ${error}")
    endif()
endfunction()

file(COPY_FILE "${STUB}" "${root}/openscad.com")
file(COPY_FILE "${STUB}" "${root}/openscad.exe")
file(COPY_FILE "${STUB}" "${root}/local.exe")
set(ENV{PATH} "${root}")
expect_error("${root}/local.exe" "OpenSCAD failed: Rádio ação.scad, line 1")
expect_error(openscad "OpenSCAD failed: syntax error on line 1")
expect_error("${root}/openscad.com\" --version \"" "Invalid OPENSCAD path. Specify the executable without quotes or arguments.")
expect_error("${root}/missing.exe" "OpenSCAD not found. Install it or set OPENSCAD to the executable path.")
expect_error("${root}/input.json" "Cannot start OpenSCAD. Windows error 193.")
file(REMOVE "${root}/openscad.com")
string(REPEAT "á日" 600 detail)
expect_error(openscad "OpenSCAD failed: ${detail}")
file(REMOVE_RECURSE "${root}")
