cmake_minimum_required(VERSION 3.22)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/build")
file(REAL_PATH "${CMAKE_CURRENT_BINARY_DIR}/build" build_dir)
string(RANDOM suffix)
set(output "${build_dir}/radio preview ${suffix}")
execute_process(
    COMMAND node pipeline.cjs examples/radio.json "${output}" --png
    COMMAND_ERROR_IS_FATAL ANY
)

file(READ "${output}/preview.png" header LIMIT 24 HEX)
# PNG signature and IHDR with a 900 x 900 image.
if(NOT header STREQUAL "89504e470d0a1a0a0000000d494844520000038400000384")
    message(FATAL_ERROR "Unexpected preview header: ${header}")
endif()
file(GLOB leftovers "${output}/*.mesh" "${output}/render-*")
if(leftovers OR NOT EXISTS "${output}/model.glb")
    message(FATAL_ERROR "Unexpected output in ${output}")
endif()
file(REAL_PATH "${output}" resolved)
if(NOT resolved STREQUAL output)
    message(FATAL_ERROR "Unexpected preview directory: ${resolved}")
endif()
execute_process(
    COMMAND node tests/visibility.cjs "${output}"
    COMMAND_ERROR_IS_FATAL ANY
)
file(REMOVE_RECURSE "${output}")
