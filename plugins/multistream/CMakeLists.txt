cmake_minimum_required(VERSION 3.28...3.30)

find_package(Qt6 REQUIRED Widgets Network)

add_library(multistream MODULE)
add_library(OBS::multistream ALIAS multistream)

target_sources(
  multistream
  PRIVATE
    src/account-bridge.cpp
    src/account-bridge.hpp
    src/destination-dialog.cpp
    src/destination-dialog.hpp
    src/multistream-config.cpp
    src/multistream-config.hpp
    src/multistream-dock.cpp
    src/multistream-dock.hpp
    src/multistream-manager.cpp
    src/multistream-manager.hpp
    src/multistream-plugin.cpp
    src/platforms.cpp
    src/platforms.hpp
)

target_link_libraries(multistream PRIVATE OBS::frontend-api OBS::libobs Qt::Widgets Qt::Network)

if(OS_WINDOWS)
  configure_file(cmake/windows/obs-module.rc.in multistream.rc)
  target_sources(multistream PRIVATE multistream.rc)
endif()

set_target_properties_obs(multistream PROPERTIES FOLDER plugins PREFIX "" AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
