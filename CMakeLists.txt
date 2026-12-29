cmake_minimum_required(VERSION 3.21)
project(uplink VERSION 0.9.19 LANGUAGES CXX)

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
file(GLOB uplink_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM uplink_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(uplink_core STATIC ${uplink_sources})
target_include_directories(uplink_core PUBLIC src)
target_link_libraries(uplink_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus
  PkgConfig::VNC_CLIENT
  PkgConfig::FREERDP3)
target_compile_options(uplink_core PUBLIC -Wall -Wextra)
target_compile_definitions(uplink_core PUBLIC UPLINK_VERSION="${PROJECT_VERSION}")

add_executable(uplink src/main.cpp src/resources.qrc)
target_link_libraries(uplink PRIVATE uplink_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
foreach(suite workspace_cli ui viewer)
  add_executable(uplink_${suite}_tests tests/${suite}_tests.cpp tests/test_helpers.h src/resources.qrc)
  target_link_libraries(uplink_${suite}_tests PRIVATE uplink_core Qt6::Test PkgConfig::VNC_SERVER PkgConfig::FREERDP_SERVER3)
  add_test(NAME ${suite}_tests COMMAND uplink_${suite}_tests)
  set_tests_properties(${suite}_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endforeach()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS uplink RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/uplink.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# Don't clobber a symlink placed by Omarchy's icon theme during a local install.
install(CODE "
  set(_uplink_icon \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_DATADIR}/icons/hicolor/scalable/apps/uplink.svg\")
  if(NOT IS_SYMLINK \"\${_uplink_icon}\")
    file(INSTALL \"${CMAKE_SOURCE_DIR}/share/uplink.svg\"
         DESTINATION \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_DATADIR}/icons/hicolor/scalable/apps\")
  else()
    message(STATUS \"Preserving symlink: \${_uplink_icon}\")
  endif()
")
install(FILES share/icons/arcade/uplink.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/arcade)
install(FILES share/icons/papercraft/uplink.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/papercraft)
install(DIRECTORY share/omarchy-plugin/io.github.gbordiga.uplink-panel DESTINATION ${CMAKE_INSTALL_DATADIR}/uplink/omarchy-plugin)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/uplink)
