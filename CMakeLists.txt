cmake_minimum_required(VERSION 3.20)

project(simulator LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(PROJECT_SHARED_DIR ${CMAKE_SOURCE_DIR}/slave_shared)
file(MAKE_DIRECTORY ${PROJECT_SHARED_DIR})

add_subdirectory(src/tools/map_generator)
add_subdirectory(external/FTXUI)

add_executable(simulator
    src/main.cpp
    src/adapters/virt_hal.cpp
    src/adapters/virt_i2c.cpp
    src/debug/debug_io.cpp
    src/debug/slavedebugger.cpp
    src/simulator/simcore.cpp
    src/simulator/simrunner.cpp
    src/simulator/simdisplay.cpp
    src/slave/engine.cpp
    src/slave/vram.cpp
    src/slave/firmware.cpp
    src/slave/ram.cpp
    src/slave/request.cpp
    src/slave/response.cpp
    src/slave/slave_runtime.cpp
    src/slave/transport.cpp
    src/ui/ftxuidashboard.cpp
)

target_include_directories(simulator PRIVATE
    ${CMAKE_SOURCE_DIR}/include/adapters
    ${CMAKE_SOURCE_DIR}/include/debug
    ${CMAKE_SOURCE_DIR}/include/slave
    ${CMAKE_SOURCE_DIR}/include/slave_shared
    ${CMAKE_SOURCE_DIR}/include/simulator
    ${CMAKE_SOURCE_DIR}/include/ui
)

target_link_libraries(simulator PRIVATE
    ftxui::component
    ftxui::dom
    ftxui::screen
)

if(MSVC)
    target_compile_options(simulator PRIVATE /W4)
else()
    target_compile_options(simulator PRIVATE -Wall -Wextra -Wuninitialized -Wmaybe-uninitialized)
endif()

add_dependencies(simulator generate_shared_map)

add_executable(test_i2c
    scratch/test_i2c.cpp
    src/adapters/virt_hal.cpp
    src/adapters/virt_i2c.cpp
    src/debug/debug_io.cpp
    src/debug/slavedebugger.cpp
    src/simulator/simcore.cpp
    src/simulator/simdisplay.cpp
    src/slave/engine.cpp
    src/slave/vram.cpp
    src/slave/firmware.cpp
    src/slave/ram.cpp
    src/slave/request.cpp
    src/slave/response.cpp
    src/slave/slave_runtime.cpp
    src/slave/transport.cpp
)

target_include_directories(test_i2c PRIVATE
    ${CMAKE_SOURCE_DIR}/include/adapters
    ${CMAKE_SOURCE_DIR}/include/debug
    ${CMAKE_SOURCE_DIR}/include/slave
    ${CMAKE_SOURCE_DIR}/include/slave_shared
    ${CMAKE_SOURCE_DIR}/include/simulator
    ${CMAKE_SOURCE_DIR}/include/ui
)

if(MSVC)
    target_compile_options(test_i2c PRIVATE /W4)
else()
    target_compile_options(test_i2c PRIVATE -Wall -Wextra -Wuninitialized -Wmaybe-uninitialized)
endif()

add_dependencies(test_i2c generate_shared_map)