cmake_minimum_required(VERSION 3.20)
project(truman C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(taylor
  GIT_REPOSITORY https://github.com/ternary-club/taylor.git
  GIT_TAG v1.0.0)
FetchContent_Declare(terryc
  GIT_REPOSITORY https://github.com/ternary-club/terryc.git
  GIT_TAG v1.0.0)
FetchContent_MakeAvailable(taylor terryc)

if(NOT MSVC)
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

option(TRUMAN_WARNINGS_AS_ERRORS "Fail the build on compiler warnings in TRUMAN's own code" OFF)

add_library(truman src/lex.c src/parse.c src/gen.c src/truman.c)
target_include_directories(truman PUBLIC include PRIVATE src)
target_link_libraries(truman PUBLIC terry ternary)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "WASI" AND NOT EMSCRIPTEN)
  add_executable(truman_cli cli/truman.c)
  set_target_properties(truman_cli PROPERTIES OUTPUT_NAME truman)
  target_link_libraries(truman_cli PRIVATE truman)
  install(TARGETS truman_cli)
endif()

foreach(target truman truman_cli)
  if(TARGET ${target})
    set_target_properties(${target} PROPERTIES C_EXTENSIONS OFF)
    if(TRUMAN_WARNINGS_AS_ERRORS AND NOT MSVC)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endforeach()
