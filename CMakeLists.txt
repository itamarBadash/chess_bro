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

add_executable(chess_bro src/main.cpp)
target_link_libraries(chess_bro PRIVATE core)

if(NOT WIN32)
  file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(tests ${TEST_SOURCES})
  target_link_libraries(tests PRIVATE core)
  target_compile_options(tests PRIVATE -Wno-cpp)  # doctest includes a header that warns under C++20

  enable_testing()
  add_test(NAME unit COMMAND tests --test-suite-exclude=slow)
  add_test(NAME slow COMMAND tests --test-suite=slow)
endif()
