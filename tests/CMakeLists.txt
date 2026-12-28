# Programs that test the port with the original game's files; see README.md here. run.py builds and runs them.
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# The title's squad decides with random numbers taken at a moment the port does not know,
# so its test compiles a copy of play.cpp that takes them from the recording.
set(DEMO_PLAY ${CMAKE_CURRENT_BINARY_DIR}/demo_play.cpp)
add_custom_command(OUTPUT ${DEMO_PLAY}
    COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/programs/make_demo_play.py ${PROJECT_SOURCE_DIR}/src/game/play.cpp ${DEMO_PLAY}
    DEPENDS programs/make_demo_play.py ${PROJECT_SOURCE_DIR}/src/game/play.cpp)

foreach(name scene squad whole menus snap roam rides exits pause pauseloops keyscreen ending loops fuzz)
    add_executable(test_${name} programs/${name}.cpp)
    list(APPEND programs test_${name})
endforeach()
add_executable(test_demo programs/demo.cpp ${DEMO_PLAY})
set_source_files_properties(${DEMO_PLAY} PROPERTIES HEADER_FILE_ONLY ON)
target_include_directories(test_demo PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_executable(test_padtest programs/padtest.cpp ${PROJECT_SOURCE_DIR}/src/platform/platform.cpp ${PROJECT_SOURCE_DIR}/src/platform/mixer.cpp)
target_link_libraries(test_padtest PRIVATE SDL3::SDL3)
target_sources(test_pauseloops PRIVATE ${PROJECT_SOURCE_DIR}/src/platform/mixer.cpp)
foreach(name ${programs} test_demo test_padtest)
    target_link_libraries(${name} PRIVATE game)
    target_compile_options(${name} PRIVATE -w)
endforeach()
