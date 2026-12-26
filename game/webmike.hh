#pragma once

// Phones as microphones, in their web browsers: as many as audio/net_mikes asks for. Performous serves them a page
// on HTTPS (browsers give the microphone only to secure pages; the certificate is its own, so each phone is asked
// once to accept it) that finds the pitch sung and sends it back on a WebSocket. Each phone has a microphone here:
// an Analyzer whose tones come from it, at the end of audio.analyzers().
//
// The setting is only changed from the main menu, so only the main menu calls updateMicrophones(): never while a
// song or the practice screen is using the microphones. That is what makes it safe to add and remove microphones
// there.

#include <optional>
#include <string>

class Audio;

namespace webmike {

/// Starts, resizes or stops the server to match audio/net_mikes, and keeps one microphone per slot at the end of
/// audio.analyzers(), including after an audio restart. Cheap when nothing has changed: call it every frame while
/// the main menu is shown.
void updateMicrophones(Audio& audio);

/// Shows each microphone in its colour while a phone is connected to it, grey without one. Not while someone sings
/// (Audio::isSinging()): that waits until the song is over. Never adds or removes microphones. Cheap when nothing has
/// changed: call it every frame, on every screen.
void updateColours(Audio& audio);

/// Stops the server. Call once, at exit.
void shutdown();

struct MenuNotice {
	std::string address;  ///< What a phone opens: https://ip:port/#code
	bool reachable;       ///< Whether other devices could reach it (this computer has a network address)
};
/// What the main menu shows while the server runs; nothing while it is off.
std::optional<MenuNotice> menuNotice();

}  // namespace webmike
