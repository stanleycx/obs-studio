#include "multistream-dock.hpp"
#include "multistream-manager.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QMainWindow>
#include <QPointer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("multistream", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Diffusion simultanée vers YouTube, Twitch, Kick, TikTok et serveurs RTMP";
}

namespace {
QPointer<MultistreamManager> manager;
QPointer<MultistreamDock> dock;
constexpr const char *kDockId = "multistream-dock";

void frontendEvent(enum obs_frontend_event event, void *)
{
	if (!manager) {
		return;
	}
	switch (event) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		manager->onStreamingStarted();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		manager->onStreamingStopping();
		break;
	case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
		/* Le service principal a pu changer : rafraîchir le résumé du dock. */
		emit manager->statusChanged();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		manager->shutdown();
		break;
	default:
		break;
	}
}
} // namespace

bool obs_module_load(void)
{
	auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	manager = new MultistreamManager(mainWindow);

	dock = new MultistreamDock(manager, mainWindow);
	obs_frontend_add_dock_by_id(kDockId, obs_module_text("Multistream.Dock.Title"), dock);

	obs_frontend_add_tools_menu_item(
		obs_module_text("Multistream.Menu.Add"),
		[](void *) {
			if (dock) {
				dock->addDestination();
			}
		},
		nullptr);

	obs_frontend_add_event_callback(frontendEvent, nullptr);

	if (obs_frontend_streaming_active()) {
		manager->onStreamingStarted();
	}

	blog(LOG_INFO, "[multistream] chargé (%d destination(s), multistream %s)",
	     (int)manager->config().destinations.size(), manager->config().enabled ? "activé" : "désactivé");
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(frontendEvent, nullptr);
}
