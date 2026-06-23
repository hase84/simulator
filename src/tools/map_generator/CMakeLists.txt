cmake_minimum_required(VERSION 3.20)

project(map_generator C)

add_executable(map_generator
    generate_map.c
)

target_include_directories(map_generator PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

set(MAP_CSV ${CMAKE_CURRENT_SOURCE_DIR}/map.csv)
set(SHARED_INCLUDE_DIR ${CMAKE_SOURCE_DIR}/include/slave_shared)
set(ARCHIVE_TAG old)

file(MAKE_DIRECTORY ${SHARED_INCLUDE_DIR})

set(GENERATED_SHARED_FILES
    ${SHARED_INCLUDE_DIR}/memory_map.h
    ${SHARED_INCLUDE_DIR}/views.h
    ${SHARED_INCLUDE_DIR}/labels.h
    ${SHARED_INCLUDE_DIR}/generated_map.csv
)

add_custom_command(
    OUTPUT ${GENERATED_SHARED_FILES}
    COMMAND $<TARGET_FILE:map_generator> ${MAP_CSV} ${SHARED_INCLUDE_DIR} ${ARCHIVE_TAG}
    DEPENDS map_generator ${MAP_CSV}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Generating shared map files"
    VERBATIM
)

add_custom_target(generate_shared_map
    DEPENDS ${GENERATED_SHARED_FILES}
)