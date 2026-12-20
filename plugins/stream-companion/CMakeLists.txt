cmake_minimum_required(VERSION 3.28...3.30)

find_package(Qt6 REQUIRED Widgets Network)

# Identifiants des applications développeur (Twitch, YouTube/Google, Kick).
# Laisser vide pour les saisir dans Outils > Chat et alertes > Comptes.
set(STREAM_COMPANION_TWITCH_CLIENT_ID "" CACHE STRING "Twitch application Client ID (stream-companion)")
set(STREAM_COMPANION_YOUTUBE_CLIENT_ID "" CACHE STRING "Google OAuth desktop Client ID (stream-companion)")
set(STREAM_COMPANION_YOUTUBE_CLIENT_SECRET "" CACHE STRING "Google OAuth desktop Client secret (stream-companion)")
set(STREAM_COMPANION_KICK_CLIENT_ID "" CACHE STRING "Kick application Client ID (stream-companion)")
set(STREAM_COMPANION_KICK_CLIENT_SECRET "" CACHE STRING "Kick application Client secret (stream-companion)")
mark_as_advanced(
  STREAM_COMPANION_TWITCH_CLIENT_ID
  STREAM_COMPANION_YOUTUBE_CLIENT_ID
  STREAM_COMPANION_YOUTUBE_CLIENT_SECRET
  STREAM_COMPANION_KICK_CLIENT_ID
  STREAM_COMPANION_KICK_CLIENT_SECRET
)

add_library(stream-companion MODULE)
add_library(OBS::stream-companion ALIAS stream-companion)

configure_file(cmake/build-credentials.h.in build-credentials.h)

target_sources(
  stream-companion
  PRIVATE
    src/accounts.cpp
    src/accounts.hpp
    src/alert-renderer.cpp
    src/alert-renderer.hpp
    src/alerts-source.cpp
    src/alerts-source.hpp
    src/chat-commands.cpp
    src/chat-commands.hpp
    src/chat-dock.cpp
    src/chat-dock.hpp
    src/chat-platform.hpp
    src/companion-config.cpp
    src/companion-config.hpp
    src/companion-types.cpp
    src/companion-types.hpp
    src/http-util.cpp
    src/http-util.hpp
    src/kick-chat-client.cpp
    src/kick-chat-client.hpp
    src/settings-dialog.cpp
    src/settings-dialog.hpp
    src/stream-companion.cpp
    src/stream-companion.hpp
    src/twitch-chat-client.cpp
    src/twitch-chat-client.hpp
    src/websocket-client.cpp
    src/websocket-client.hpp
    src/youtube-chat-client.cpp
    src/youtube-chat-client.hpp
)

target_include_directories(stream-companion PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

target_link_libraries(stream-companion PRIVATE OBS::frontend-api OBS::libobs Qt::Widgets Qt::Network)

if(OS_WINDOWS)
  configure_file(cmake/windows/obs-module.rc.in stream-companion.rc)
  target_sources(stream-companion PRIVATE stream-companion.rc)
endif()

set_target_properties_obs(stream-companion PROPERTIES FOLDER plugins PREFIX "" AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
