cmake_minimum_required(VERSION 3.28...3.30)

find_package(Qt6 REQUIRED Widgets Network)

add_library(stream-companion MODULE)
add_library(OBS::stream-companion ALIAS stream-companion)

target_sources(
  stream-companion
  PRIVATE
    src/alert-renderer.cpp
    src/alert-renderer.hpp
    src/alerts-source.cpp
    src/alerts-source.hpp
    src/chat-commands.cpp
    src/chat-commands.hpp
    src/chat-dock.cpp
    src/chat-dock.hpp
    src/companion-config.cpp
    src/companion-config.hpp
    src/companion-types.hpp
    src/settings-dialog.cpp
    src/settings-dialog.hpp
    src/stream-companion.cpp
    src/stream-companion.hpp
    src/twitch-chat-client.cpp
    src/twitch-chat-client.hpp
)

target_link_libraries(stream-companion PRIVATE OBS::frontend-api OBS::libobs Qt::Widgets Qt::Network)

if(OS_WINDOWS)
  configure_file(cmake/windows/obs-module.rc.in stream-companion.rc)
  target_sources(stream-companion PRIVATE stream-companion.rc)
endif()

set_target_properties_obs(stream-companion PROPERTIES FOLDER plugins PREFIX "" AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
