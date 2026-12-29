cmake_minimum_required(VERSION 3.20)
project(handkerchief DESCRIPTION "Native version of the game Handkerchief" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_compile_options(-Wall -Wextra -Wconversion)

option(HDK_TESTS "Build the test programs, which need the original game's files to run" OFF)
option(HDK_SANITIZE "Check memory use and undefined behaviour while running" OFF)
if(HDK_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# No SDL in the layers below.
add_library(formats STATIC src/formats/bytes.cpp src/formats/bmp.cpp src/formats/exe.cpp src/formats/gamedata.cpp src/formats/level.cpp
            src/formats/save.cpp src/formats/wav.cpp)
target_include_directories(formats PUBLIC src)

add_executable(hdkcheck src/tools/hdkcheck.cpp)
target_link_libraries(hdkcheck PRIVATE formats)

add_library(game STATIC src/game/actor.cpp src/game/canvas.cpp src/game/control.cpp src/game/controls.cpp src/game/farce.cpp src/game/game.cpp src/game/hud.cpp src/game/item.cpp src/game/machine.cpp src/game/panel.cpp src/game/play.cpp
            src/game/carrier.cpp src/game/rain.cpp src/game/rock.cpp src/game/saves.cpp src/game/scene.cpp src/game/shot.cpp src/game/import.cpp src/game/snapshot.cpp src/game/sound.cpp src/game/switches.cpp src/game/text.cpp src/game/trap.cpp src/game/title.cpp src/game/trade.cpp)
target_link_libraries(game PUBLIC formats)

add_executable(hdktrace src/tools/hdktrace.cpp)
target_link_libraries(hdktrace PRIVATE game)

find_package(SDL3 REQUIRED CONFIG)
add_executable(hdkview src/tools/hdkview.cpp)
target_link_libraries(hdkview PRIVATE game SDL3::SDL3)

add_executable(hdk src/platform/main.cpp src/platform/mixer.cpp src/platform/platform.cpp src/platform/replay.cpp)
target_link_libraries(hdk PRIVATE game SDL3::SDL3)

if(HDK_TESTS)
  add_subdirectory(tests)
endif()

# Installing and packing. None of the original game's files may ever get in here.
include(GNUInstallDirs)
install(TARGETS hdk RUNTIME)
install(FILES packaging/handkerchief.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES packaging/handkerchief.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})

set(CPACK_GENERATOR TGZ)
set(CPACK_PACKAGE_NAME handkerchief)
set(CPACK_STRIP_FILES ON)
# The version is the date and the hash of the commit, such as 2026.12.29-40f79fe.
execute_process(COMMAND git log -1 --abbrev=7 --date=format:%Y.%m.%d --format=%cd-%h WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                OUTPUT_VARIABLE CPACK_PACKAGE_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT CPACK_PACKAGE_VERSION)
  set(CPACK_PACKAGE_VERSION unknown)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/.git/logs/HEAD)  # a new commit: look again
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/.git/logs/HEAD)
endif()
set(CPACK_PACKAGE_FILE_NAME handkerchief-${CPACK_PACKAGE_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR})
include(CPack)
