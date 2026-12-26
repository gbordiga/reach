cmake_minimum_required(VERSION 3.21)
project(reach VERSION 0.9.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(VNC_CLIENT REQUIRED IMPORTED_TARGET libvncclient)
pkg_check_modules(VNC_SERVER REQUIRED IMPORTED_TARGET libvncserver)
pkg_check_modules(FREERDP3 REQUIRED IMPORTED_TARGET freerdp3 freerdp-client3 winpr3)
pkg_check_modules(FREERDP_SERVER3 REQUIRED IMPORTED_TARGET freerdp-server3)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB reach_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM reach_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(reach_core STATIC ${reach_sources})
target_include_directories(reach_core PUBLIC src)
target_link_libraries(reach_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus
  PkgConfig::VNC_CLIENT
  PkgConfig::FREERDP3)
target_compile_options(reach_core PUBLIC -Wall -Wextra)
target_compile_definitions(reach_core PUBLIC REACH_VERSION="${PROJECT_VERSION}")

add_executable(reach src/main.cpp src/resources.qrc)
target_link_libraries(reach PRIVATE reach_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(reach_tests tests/reach_tests.cpp src/resources.qrc)
target_link_libraries(reach_tests PRIVATE reach_core Qt6::Test PkgConfig::VNC_SERVER PkgConfig::FREERDP_SERVER3)
add_test(NAME reach_tests COMMAND reach_tests)
set_tests_properties(reach_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS reach RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/reach.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/reach.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES share/icons/arcade/reach.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/arcade)
install(FILES share/icons/papercraft/reach.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/papercraft)
install(DIRECTORY share/omarchy-plugin/io.github.gbordiga.reach-panel DESTINATION ${CMAKE_INSTALL_DATADIR}/reach/omarchy-plugin)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/reach)
