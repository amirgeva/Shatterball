cmake_minimum_required(VERSION 3.16)

project(Shatterball VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(SHATTER_BUILD_GAME "Build the SDL2 game" ON)
option(SHATTER_BUILD_TESTS "Build the simulation tests" ON)
option(SHATTER_FETCH_SDL "Download and build SDL2 when it is not installed" ON)

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  add_compile_options(-Wall -Wextra)
endif()

# ---------------------------------------------------------------- core (no SDL)
# Levels, ball physics, power-ups, scoring and the autopilot.
add_library(shatter_core STATIC
  src/core/levels.cpp
  src/core/world.cpp
  src/core/autopilot.cpp
)
target_include_directories(shatter_core PUBLIC src)

# ---------------------------------------------------------------- art (no SDL)
add_library(shatter_art STATIC
  src/gfx/canvas.cpp
  src/gfx/art.cpp
  src/gfx/font.cpp
)
target_include_directories(shatter_art PUBLIC src)

# ---------------------------------------------------------------- tests
if(SHATTER_BUILD_TESTS)
  enable_testing()
  add_executable(shatter_tests tests/test_core.cpp)
  target_link_libraries(shatter_tests PRIVATE shatter_core)
  add_test(NAME core COMMAND shatter_tests)
endif()

# ---------------------------------------------------------------- game
if(SHATTER_BUILD_GAME)
  # SDL2 from the system / vcpkg / Homebrew if available, otherwise built from source.
  find_package(SDL2 CONFIG QUIET)
  if(NOT SDL2_FOUND)
    if(NOT SHATTER_FETCH_SDL)
      message(FATAL_ERROR "SDL2 not found. Install it (e.g. libsdl2-dev, brew install sdl2, vcpkg) "
                          "or configure with -DSHATTER_FETCH_SDL=ON.")
    endif()
    message(STATUS "SDL2 not found - downloading and building it")
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL2
      URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-2.30.9.tar.gz)
    FetchContent_MakeAvailable(SDL2)
  endif()

  if(TARGET SDL2::SDL2)
    set(SHATTER_SDL_TARGET SDL2::SDL2)
  elseif(TARGET SDL2::SDL2-static)
    set(SHATTER_SDL_TARGET SDL2::SDL2-static)
  elseif(DEFINED SDL2_LIBRARIES)
    # Very old sdl2-config.cmake files only provide variables.
    add_library(shatter_sdl2 INTERFACE)
    target_include_directories(shatter_sdl2 INTERFACE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(shatter_sdl2 INTERFACE ${SDL2_LIBRARIES})
    set(SHATTER_SDL_TARGET shatter_sdl2)
  else()
    message(FATAL_ERROR "Found SDL2 but no usable CMake target")
  endif()

  set(GAME_SOURCES
    src/app/main.cpp
    src/app/game.cpp
    src/app/audio.cpp
    src/app/save.cpp
  )

  if(WIN32 AND NOT CMAKE_CROSSCOMPILING)
    # Embed the procedurally drawn icon in the .exe.
    add_executable(shatter_icongen tools/icongen.cpp)
    target_link_libraries(shatter_icongen PRIVATE shatter_art)
    set(ICON_FILE ${CMAKE_CURRENT_BINARY_DIR}/shatterball.ico)
    add_custom_command(
      OUTPUT ${ICON_FILE}
      COMMAND shatter_icongen ${ICON_FILE}
      DEPENDS shatter_icongen
      COMMENT "Drawing application icon")
    set(RC_FILE ${CMAKE_CURRENT_BINARY_DIR}/shatterball.rc)
    file(WRITE ${RC_FILE} "IDI_ICON1 ICON \"${ICON_FILE}\"\n")
    set_source_files_properties(${RC_FILE} PROPERTIES OBJECT_DEPENDS ${ICON_FILE})
    list(APPEND GAME_SOURCES ${RC_FILE} ${ICON_FILE})
  endif()

  add_executable(shatterball WIN32 ${GAME_SOURCES})
  target_compile_definitions(shatterball PRIVATE SHATTER_VERSION="${PROJECT_VERSION}")
  target_link_libraries(shatterball PRIVATE shatter_core shatter_art)
  if(TARGET SDL2::SDL2main)
    target_link_libraries(shatterball PRIVATE SDL2::SDL2main)
  endif()
  target_link_libraries(shatterball PRIVATE ${SHATTER_SDL_TARGET})

  # Put SDL2.dll next to the game on Windows.
  if(WIN32 AND TARGET ${SHATTER_SDL_TARGET})
    get_target_property(_sdl_type ${SHATTER_SDL_TARGET} TYPE)
    if(_sdl_type STREQUAL "SHARED_LIBRARY")
      add_custom_command(TARGET shatterball POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${SHATTER_SDL_TARGET}> $<TARGET_FILE_DIR:shatterball>)
    endif()
  endif()

  install(TARGETS shatterball RUNTIME DESTINATION bin)
endif()
