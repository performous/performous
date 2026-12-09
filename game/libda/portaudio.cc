#include "portaudio.hpp"

#include <regex>

namespace portaudio {

AudioDevices::AudioDevices(PaHostApiTypeId backend) {
	PaHostApiIndex backendIndex = Pa_HostApiTypeIdToHostApiIndex((backend == portaudio::AutoBackendType ? defaultBackEnd() : backend));
	if (backendIndex == paHostApiNotFound) backendIndex = Pa_HostApiTypeIdToHostApiIndex(defaultBackEnd());
	PaHostApiInfo const* hostApiInfo = Pa_GetHostApiInfo(backendIndex);
	if (!hostApiInfo) {
		SpdLogger::error(LogSystem::AUDIO, "Neither the selected nor the default audio backend is available in PortAudio; no audio devices found.");
		return;
	}
	for (int i = 0, end = hostApiInfo->deviceCount; i != end; ++i) {
		PaDeviceInfo const* info = Pa_GetDeviceInfo(Pa_HostApiDeviceIndexToDeviceIndex(backendIndex, i));
		if (!info) continue;
		std::string name = UnicodeUtil::convertToUTF8(info->name);
		/// Omit some useless legacy devices of PortAudio/ALSA from our list
		for (auto const& dev: { "front", "surround40", "surround41", "surround50", "surround51", "surround71", "iec958", "spdif", "dmix" }) {
			if (name.find(dev) != std::string::npos) name.clear();
		}
		if (name.empty()) continue;  // No acceptable device found
		// Verify that the name is unique (haven't seen duplicate names occur though)
		std::string n = name;
		while (true) {
			int num = 1;
			for (auto& dev: devices) if (dev.name == n) goto rename;  // FIXME: Possibly use std::find_if instead?
			break;
		rename:
			n = fmt::format("{} #{}", name, ++num);
		};
		devices.push_back(DeviceInfo(i, name, info->maxInputChannels, info->maxOutputChannels, Pa_HostApiDeviceIndexToDeviceIndex(backendIndex, i)));
	}
	for (auto& dev: devices) {
		// Array of regex - replacement pairs
		static char const* const replacements[][2] = {
			{ "\\(hw:\\d+,", "(hw:," },  // Remove ALSA device numbers
			{ " \\(.*\\)", "" },  // Remove the parenthesis part entirely
		};
		for (auto const& rep: replacements) {
			std::string flex = std::regex_replace(dev.flex, std::regex(rep[0]), rep[1]);
			if (flex == dev.flex) continue;  // Nothing changed
			// Verify that flex doesn't find any wrong devices
			bool fail = false;
			try {
				if (find(flex, false, 0).idx != dev.idx) fail = true;
			} catch (...) {}  // Failure to find anything is success
			if (!fail) dev.flex = flex;
		}
	}
}

}
