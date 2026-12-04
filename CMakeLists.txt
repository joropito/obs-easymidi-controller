cmake_minimum_required(VERSION 3.16)
project(easymidi LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
find_package(nlohmann_json REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(RTMIDI REQUIRED IMPORTED_TARGET rtmidi)

# Núcleo sin dependencias de OBS (testeable solo)
add_library(easymidi_core STATIC src/device_profile.cpp src/midi_io.cpp src/mapping.cpp)
target_include_directories(easymidi_core PUBLIC src)
target_link_libraries(easymidi_core PUBLIC nlohmann_json::nlohmann_json PkgConfig::RTMIDI)

enable_testing()
add_executable(profile_test tests/profile_test.cpp)
target_link_libraries(profile_test easymidi_core)
add_test(NAME profile_test COMMAND profile_test ${CMAKE_SOURCE_DIR}/devices)

# Plugin OBS (solo si libobs + Qt6 están disponibles)
find_package(libobs QUIET)
find_package(obs-frontend-api QUIET)
find_package(Qt6 COMPONENTS Widgets QUIET)
if(libobs_FOUND AND obs-frontend-api_FOUND AND Qt6_FOUND)
  add_library(easymidi MODULE src/plugin-main.cpp)
  set_target_properties(easymidi PROPERTIES PREFIX "")
  target_link_libraries(easymidi PRIVATE easymidi_core OBS::libobs OBS::obs-frontend-api Qt6::Widgets)
  # Instalación de desarrollo: make install-dev
  set(DEV "$ENV{HOME}/.config/obs-studio/plugins/easymidi")
  add_custom_target(install-dev
    COMMAND ${CMAKE_COMMAND} -E make_directory ${DEV}/bin/64bit ${DEV}/data
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:easymidi> ${DEV}/bin/64bit/
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/devices ${DEV}/data/devices
    DEPENDS easymidi)
else()
  message(WARNING "libobs/obs-frontend-api/Qt6 no encontrados: solo se compila el núcleo")
endif()
