#pragma once
// Starting multiplayer at launch: the configuration (net/config.h) from the launcher's
// environment or TenchuZ.ini, Steam when chosen (net/steam.h), then presence (net/presence.h).
#include <string>

namespace tz::host {
struct Settings;
}

namespace tz::net {
// Before the window and the title start. version: this build's, for presence.
void startMultiplayer(const host::Settings& settings, const std::string& version);
// A network game is running: the title's own game packets (UDP 11000) were seen in the last 3 s. Not just "multiplayer on".
bool playActive();
}
