cmake_minimum_required(VERSION 3.21)
project(omarec VERSION 0.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Concurrent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PipeWire REQUIRED IMPORTED_TARGET libpipewire-0.3>=0.3.65)
pkg_check_modules(Sndfile REQUIRED IMPORTED_TARGET sndfile>=1.0.29)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omarec_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omarec_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(omarec_core STATIC ${omarec_sources})
target_include_directories(omarec_core PUBLIC src)
target_link_libraries(omarec_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Concurrent
  PkgConfig::PipeWire PkgConfig::Sndfile)
target_compile_options(omarec_core PUBLIC -Wall -Wextra)

add_executable(omarec src/main.cpp src/resources.qrc)
target_link_libraries(omarec PRIVATE omarec_core)
target_compile_definitions(omarec PRIVATE OMAREC_VERSION="${PROJECT_VERSION}")

# The tests load the real Main.qml, so they carry the resources too.
include(CTest)
if(BUILD_TESTING)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)

  add_executable(audio_tests tests/audio_tests.cpp)
  target_link_libraries(audio_tests PRIVATE omarec_core Qt6::Test)
  add_test(NAME audio_tests COMMAND audio_tests)

  add_executable(omarec_tests tests/omarec_tests.cpp src/resources.qrc)
  target_link_libraries(omarec_tests PRIVATE omarec_core Qt6::Test)
  add_test(NAME omarec_tests COMMAND omarec_tests)
  set_tests_properties(omarec_tests PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_FORCE_STDERR_LOGGING=1")

  add_executable(virtual_mics tests/virtual_mics.cpp)
  target_link_libraries(virtual_mics PRIVATE PkgConfig::PipeWire)
  add_executable(pipewire_tests tests/pipewire_tests.cpp)
  target_link_libraries(pipewire_tests PRIVATE omarec_core Qt6::Test)
  add_dependencies(pipewire_tests virtual_mics)
  set(private_graph ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/isolated.py)
  add_test(NAME pipewire_tests COMMAND ${private_graph} $<TARGET_FILE:pipewire_tests>)
  add_test(NAME cli_tests COMMAND ${private_graph}
    ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_cli.py
    $<TARGET_FILE:omarec> $<TARGET_FILE:virtual_mics>)
  add_test(NAME install_tests COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_install.py)
  set_tests_properties(pipewire_tests cli_tests PROPERTIES TIMEOUT 60)
endif()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omarec RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omarec.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omarec.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(DIRECTORY share/icons/ DESTINATION ${CMAKE_INSTALL_DATADIR}/omarec/icons)
# In a per-user install the scalable slot belongs to Omarchy. Its launcher
# prefers the themed SVG over this fallback and uses the PNG in Original.
find_program(RSVG_CONVERT rsvg-convert)
if(RSVG_CONVERT)
  add_custom_command(OUTPUT omarec.png
    COMMAND ${RSVG_CONVERT} -o omarec.png ${CMAKE_SOURCE_DIR}/share/omarec.svg
    DEPENDS share/omarec.svg VERBATIM)
  add_custom_target(omarec_icon ALL DEPENDS omarec.png)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/omarec.png
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
endif()
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omarec)
