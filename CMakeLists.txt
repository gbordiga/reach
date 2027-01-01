cmake_minimum_required(VERSION 3.21)
project(uplink VERSION 0.9.25 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(CTest)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2)
if(UNIX AND NOT APPLE)
  find_package(Qt6 REQUIRED COMPONENTS DBus)
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(VNC_CLIENT REQUIRED IMPORTED_TARGET libvncclient)
pkg_check_modules(FREERDP3 REQUIRED IMPORTED_TARGET freerdp3 freerdp-client3 winpr3)
if(BUILD_TESTING)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  pkg_check_modules(VNC_SERVER REQUIRED IMPORTED_TARGET libvncserver)
  pkg_check_modules(FREERDP_SERVER3 REQUIRED IMPORTED_TARGET freerdp-server3)
endif()

# Everything in src/ except entry points, plus the active platform backend under
# src/platform/<os>/, shared by the app and the tests.
file(GLOB uplink_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM uplink_sources
  ${CMAKE_SOURCE_DIR}/src/main.cpp
  ${CMAKE_SOURCE_DIR}/src/cli_main.cpp)
set(uplink_platform_sources)
set(uplink_platform_libs)
if(UNIX AND NOT APPLE)
  list(APPEND uplink_platform_sources
    src/platform/linux/launcher_linux.cpp
    src/platform/linux/platform_linux.cpp
    src/platform/linux/portalfilepicker.cpp
    src/platform/linux/portalfilepicker.h
    src/platform/linux/secret_tool_keyring.cpp
    src/platform/linux/secret_tool_keyring.h)
  list(APPEND uplink_platform_libs Qt6::DBus)
elseif(WIN32)
  list(APPEND uplink_platform_sources
    src/platform/windows/launcher_windows.cpp
    src/platform/windows/platform_windows.cpp
    src/platform/windows/windows_filepicker.cpp
    src/platform/windows/windows_filepicker.h
    src/platform/windows/windows_keyring.cpp
    src/platform/windows/windows_keyring.h)
  list(APPEND uplink_platform_libs advapi32 dwmapi uxtheme ws2_32 iphlpapi ole32 shell32 uuid)
endif()
add_library(uplink_core STATIC ${uplink_sources} ${uplink_platform_sources} src/platform/platform.h)
target_include_directories(uplink_core PUBLIC src)
target_link_libraries(uplink_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2
  ${uplink_platform_libs}
  PkgConfig::VNC_CLIENT
  PkgConfig::FREERDP3)
if(MSVC)
  target_compile_options(uplink_core PUBLIC /W4)
else()
  target_compile_options(uplink_core PUBLIC -Wall -Wextra)
endif()
target_compile_definitions(uplink_core PUBLIC UPLINK_VERSION="${PROJECT_VERSION}")

add_executable(uplink src/main.cpp src/resources.qrc)
target_link_libraries(uplink PRIVATE uplink_core)
if(WIN32)
  set(UPLINK_WIN_ICON "" CACHE FILEPATH "Optional .ico file embedded into uplink.exe")
  if(UPLINK_WIN_ICON AND EXISTS "${UPLINK_WIN_ICON}")
    file(TO_CMAKE_PATH "${UPLINK_WIN_ICON}" _uplink_icon_cmake)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/uplink.rc" "IDI_ICON1 ICON \"${_uplink_icon_cmake}\"\n")
    target_sources(uplink PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/uplink.rc")
  endif()
  set_target_properties(uplink PROPERTIES WIN32_EXECUTABLE TRUE)
  add_executable(uplink-cli src/cli_main.cpp)
  target_link_libraries(uplink-cli PRIVATE uplink_core)
endif()

# The tests load the real Main.qml, so they carry the resources too.
if(BUILD_TESTING)
  foreach(suite workspace_cli ui viewer)
    add_executable(uplink_${suite}_tests tests/${suite}_tests.cpp tests/test_helpers.h src/resources.qrc)
    target_link_libraries(uplink_${suite}_tests PRIVATE uplink_core Qt6::Test PkgConfig::VNC_SERVER PkgConfig::FREERDP_SERVER3)
    add_test(NAME ${suite}_tests COMMAND uplink_${suite}_tests)
    set_tests_properties(${suite}_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
  endforeach()
endif()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
if(WIN32)
  install(TARGETS uplink uplink-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/uplink)
else()
  install(TARGETS uplink RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES share/uplink.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  # Don't clobber a working symlink placed by Omarchy's icon theme during a local
  # install, but replace dangling symlinks so the app icon is never lost.
  install(CODE "
    set(_uplink_icon \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_DATADIR}/icons/hicolor/scalable/apps/uplink.svg\")
    if(NOT IS_SYMLINK \"\${_uplink_icon}\" OR NOT EXISTS \"\${_uplink_icon}\")
      file(INSTALL \"${CMAKE_SOURCE_DIR}/share/uplink.svg\"
           DESTINATION \"${CMAKE_INSTALL_FULL_DATADIR}/icons/hicolor/scalable/apps\")
    else()
      message(STATUS \"Preserving symlink: \${_uplink_icon}\")
    endif()
    if(\"\$ENV{DESTDIR}\" STREQUAL \"\")
      set(_uplink_hicolor \"${CMAKE_INSTALL_FULL_DATADIR}/icons/hicolor\")
      if(EXISTS \"\${_uplink_hicolor}/index.theme\")
        find_program(_gtk_icon_cache gtk-update-icon-cache)
        if(_gtk_icon_cache)
          execute_process(COMMAND \"\${_gtk_icon_cache}\" -q -t -f \"\${_uplink_hicolor}\")
        endif()
      endif()
      find_program(_update_desktop update-desktop-database)
      if(_update_desktop)
        execute_process(COMMAND \"\${_update_desktop}\" -q \"${CMAKE_INSTALL_FULL_DATADIR}/applications\")
      endif()
      if(NOT \"${CMAKE_INSTALL_PREFIX}\" STREQUAL \"/usr\")
        message(STATUS \"Note: for local Omarchy icon sets, link ${CMAKE_INSTALL_FULL_DATADIR}/omarchy/icons/{arcade,papercraft}/uplink.svg.tpl into ~/.config/omarchy/icons/{arcade,papercraft}/ and run omarchy-theme-set-icons.\")
      endif()
    endif()
  ")
  install(FILES share/icons/arcade/uplink.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/arcade)
  install(FILES share/icons/papercraft/uplink.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/papercraft)
  install(DIRECTORY share/omarchy-plugin/io.github.gbordiga.uplink-panel DESTINATION ${CMAKE_INSTALL_DATADIR}/uplink/omarchy-plugin)
  install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/uplink)
endif()
