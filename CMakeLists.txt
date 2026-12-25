cmake_minimum_required(VERSION 3.20)
project(handkerchief CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_compile_options(-Wall -Wextra -Wconversion)

# No SDL in the layers below.
add_library(formats STATIC src/formats/bytes.cpp src/formats/bmp.cpp src/formats/exe.cpp src/formats/level.cpp
            src/formats/save.cpp src/formats/wav.cpp)
target_include_directories(formats PUBLIC src)

add_executable(hdkcheck src/tools/hdkcheck.cpp)
target_link_libraries(hdkcheck PRIVATE formats)

add_library(game STATIC src/game/actor.cpp src/game/canvas.cpp src/game/control.cpp src/game/farce.cpp src/game/game.cpp src/game/hud.cpp src/game/item.cpp src/game/machine.cpp src/game/panel.cpp src/game/play.cpp
            src/game/carrier.cpp src/game/rain.cpp src/game/rock.cpp src/game/saves.cpp src/game/scene.cpp src/game/shot.cpp src/game/import.cpp src/game/snapshot.cpp src/game/sound.cpp src/game/switches.cpp src/game/text.cpp src/game/trap.cpp src/game/title.cpp src/game/trade.cpp)
target_link_libraries(game PUBLIC formats)

add_executable(hdktrace src/tools/hdktrace.cpp)
target_link_libraries(hdktrace PRIVATE game)

find_package(SDL3 REQUIRED CONFIG)
add_executable(hdkview src/tools/hdkview.cpp)
target_link_libraries(hdkview PRIVATE game SDL3::SDL3)

add_executable(hdk src/platform/main.cpp src/platform/mixer.cpp src/platform/platform.cpp src/platform/replay.cpp)
target_link_libraries(hdk PRIVATE game SDL3::SDL3)
