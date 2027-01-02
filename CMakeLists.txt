cmake_minimum_required(VERSION 3.25)
project(chess_bro CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-march=x86-64-v3 -Wall -Wextra -Wshadow -Werror)

# Headers are listed too, so that core has a source file before the first .cpp exists.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/*.cpp include/*.h)
list(REMOVE_ITEM CORE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
add_library(core STATIC ${CORE_SOURCES})
set_target_properties(core PROPERTIES LINKER_LANGUAGE CXX)
target_include_directories(core PUBLIC include)

# A new net file compiles this again. No link-time optimisation, so that the assembler reads the net right here.
set(NET_FILE ${CMAKE_CURRENT_SOURCE_DIR}/nets/net.bin)
set_source_files_properties(src/net_data.cpp PROPERTIES OBJECT_DEPENDS ${NET_FILE}
                            COMPILE_DEFINITIONS NET_FILE="${NET_FILE}" COMPILE_OPTIONS -fno-lto)

# The version is the short Git commit. `.git` is a folder, or a file in a worktree. Without it, this may be a plain copy
# inside some other repository, whose commit would be wrong.
set(COMMIT "")
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/.git)
  execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                  OUTPUT_VARIABLE COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  # Git adds a line to this file whenever HEAD moves, so the next build configures again and sees the new commit.
  execute_process(COMMAND git rev-parse --path-format=absolute --git-path logs/HEAD
                  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                  OUTPUT_VARIABLE HEAD_LOG OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(EXISTS "${HEAD_LOG}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${HEAD_LOG})
  endif()
endif()
if(NOT COMMIT)
  set(COMMIT unknown)
endif()
set_source_files_properties(src/uci.cpp PROPERTIES COMPILE_DEFINITIONS CHESS_BRO_VERSION="${COMMIT}")

add_executable(chess_bro src/main.cpp)
target_link_libraries(chess_bro PRIVATE core)

if(NOT WIN32)
  file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(tests ${TEST_SOURCES})
  target_link_libraries(tests PRIVATE core)
  target_compile_options(tests PRIVATE -Wno-cpp)  # doctest includes a header that warns under C++20

  set_source_files_properties(tests/test_nnue.cpp PROPERTIES
                              COMPILE_DEFINITIONS REFERENCE_FILE="${CMAKE_CURRENT_SOURCE_DIR}/nets/reference.txt")

  enable_testing()
  add_test(NAME unit COMMAND tests --test-suite-exclude=slow)
  add_test(NAME slow COMMAND tests --test-suite=slow)
endif()
