// Test-only stand-ins for the functions of audio.cc that configuration.cc calls. The real ones pull in
// dependencies (audio/graphics stack) that aren't needed to test song parsing and configuration loading.
// Only writeConfig() and the audio/backend item use them, so a test that gets here is a mistake.
#include "audio.hh"

#include <stdexcept>

int PaHostApiNameToHostApiTypeId(const std::string&) { throw std::logic_error("PaHostApiNameToHostApiTypeId is not available in tests"); }
ConfigItem& Audio::backendConfig() { throw std::logic_error("Audio::backendConfig is not available in tests"); }
void Audio::restart() { throw std::logic_error("Audio::restart is not available in tests"); }
void Audio::playMusic(Game&, fs::path const&, bool, double, double) { throw std::logic_error("Audio::playMusic is not available in tests"); }
