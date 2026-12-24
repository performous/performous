#include "configuration.hh"

#include "audio.hh"
#include "fs.hh"
#include "game.hh"
#include "i18n.hh"
#include "log.hh"
#include "screen_intro.hh"
#include "util.hh"
#include "xml.hh"

#include <fmt/format.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <future>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>


class ConfigItemXMLLoader {
public:
	void update(ConfigItem&, tinyxml2::XMLElement const& elem, unsigned mode); ///< Load XML config file, elem = Entry, mode = 0 for schema, 1 for system config and 2 for user config
	bool clamped() const { return m_clamped; } ///< update() clamped the value to the schema range

private:
	template <typename T> void updateNumeric(ConfigItem& item, tinyxml2::XMLElement const& elem, unsigned mode); ///< Used internally for loading XML
	template <typename T, typename V> V clampToRange(ConfigItem const& item, V value, unsigned mode); ///< Clamp a value from a config file to the schema range, if there is one
	void verifyType(std::string const& t) const; ///< throws std::logic_error if t != type

	bool m_clamped = false;
};

namespace {
	std::string getText(tinyxml2::XMLElement const& elem) {
		return xml::getFirstChildText(elem).value_or(std::string());
	}

	std::string getText(tinyxml2::XMLElement const& elem, std::string const& childName) {
		auto const child = xml::firstChildElement(elem, childName);
		return child ? getText(child->get()) : std::string();
	}

	template <typename T, typename V> void setLimits(tinyxml2::XMLElement const& e, V& min, V& max, V& step) {
		if (auto const a = xml::findAttribute(e, "min")) min = sconv<T>(*a);
		if (auto const a = xml::findAttribute(e, "max")) max = sconv<T>(*a);
		if (auto const a = xml::findAttribute(e, "step")) step = sconv<T>(*a);
	}
	template <typename T> void setLimits(tinyxml2::XMLElement const& e, ConfigItem& item) {
		setLimits<T>(e, item.m_min, item.m_max, item.m_step);
	}

	/// True if only whitespace follows pos in s
	bool onlySpaceAfter(std::string const& s, std::size_t pos) {
		return std::all_of(s.begin() + static_cast<std::ptrdiff_t>(pos), s.end(), [](unsigned char c) { return std::isspace(c); });
	}

	/// Parse a whole string as an int: unlike std::stoi, "12abc" is an error rather than 12
	int parseInt(std::string const& value_string) {
		std::size_t pos = 0;
		int value = 0;
		try {
			value = std::stoi(value_string, &pos);
		}
		catch (std::exception&) {
			pos = 0;
		}
		if (pos == 0 || !onlySpaceAfter(value_string, pos))
			throw std::runtime_error("Invalid integer value '" + value_string + "'");
		return value;
	}

	/// Parse a whole string as a finite float, like sconv<float> (locale independent, ',' accepted as
	/// the decimal separator), but "3xyz" is an error rather than 3
	float parseFloat(std::string const& value_string) {
		std::string s = value_string;
		std::replace(s.begin(), s.end(), ',', '.');
		std::istringstream iss(s);
		iss.imbue(std::locale::classic());
		float value = 0.0f;
		if (!(iss >> value) || !std::isfinite(value) || !(iss >> std::ws).eof())
			throw std::runtime_error("Invalid float value '" + value_string + "'");
		return value;
	}

	/// Keep a copy of a bad config file, because the next save would overwrite it with only the good items
	void backupBadConfig(fs::path const& file, unsigned mode) {
		fs::path backup = file;
		backup += ".bad";
		std::error_code ec;
		fs::copy_file(file, backup, fs::copy_options::overwrite_existing, ec);
		if (!ec)
			SpdLogger::notice(LogSystem::CONFIG, "Saved a copy of the bad configuration file as {}", backup);
		else if (mode == 1) // Normal for the system config: its folder is usually read-only for the user
			SpdLogger::notice(LogSystem::CONFIG, "Did not save a copy of the bad system configuration file as {} ({})", backup, ec.message());
		else
			SpdLogger::error(LogSystem::CONFIG, "Could not save a copy of the bad configuration file as {} ({})", backup, ec.message());
	}
}

template <typename T> void ConfigItemXMLLoader::updateNumeric(ConfigItem& item, tinyxml2::XMLElement const& elem, unsigned mode) {
	// Limits and display settings come only from the schema. writeConfig() never writes them, and
	// reading them from a config file would let it widen the range, or give a min greater than max.
	if (mode != 0)
		return;
	auto const limitsOpt = xml::firstChildElement(elem, "limits");
	if (!limitsOpt)
		throw xml::XMLError(elem, "child element limits missing");
	auto const& limits = limitsOpt->get();
	// A missing min or max means no limit. It must still hold a T, because incdec() reads it as one.
	// An enum item already has its limits, from the number of options.
	if (item.getEnum().empty()) {
		item.m_min = std::numeric_limits<T>::lowest();
		item.m_max = std::numeric_limits<T>::max();
	}
	setLimits<T>(limits, item);
	item.m_hasRange = xml::hasAttribute(limits, "min") && xml::hasAttribute(limits, "max");
	if (item.m_hasRange && std::get<T>(item.m_min) > std::get<T>(item.m_max))
		throw xml::XMLError(limits, "min is greater than max");
	// Default values
	item.m_unit = {};
	item.m_multiplier = static_cast<T>(1);
	if (auto const uiOpt = xml::firstChildElement(elem, "ui")) {
		auto const& ui = uiOpt->get();
		if (auto const unit = xml::findAttribute(ui, "unit"))
			item.m_unit = *unit;
		if (auto const mult = xml::findAttribute(ui, "multiplier")) {
			try {
				item.m_multiplier = sconv<T>(*mult);
			}
			catch (std::exception&) {
				throw xml::XMLError(ui, "attribute multiplier='" + *mult + "' value invalid");
			}
		}
	}
}

template <typename T, typename V> V ConfigItemXMLLoader::clampToRange(ConfigItem const& item, V value, unsigned mode) {
	if (mode == 0 || !item.m_hasRange)
		return value;
	auto const min = static_cast<V>(std::get<T>(item.m_min));
	auto const max = static_cast<V>(std::get<T>(item.m_max));
	if (value >= min && value <= max)
		return value;
	auto const clamped = std::clamp(value, min, max);
	m_clamped = true;
	SpdLogger::error(LogSystem::CONFIG, "Bad configuration item for \"{}\", {} is outside the range {} to {}, using {}", item.getName(), value, min, max, clamped);
	return clamped;
}

void ConfigItemXMLLoader::update(ConfigItem& item, tinyxml2::XMLElement const& elem, unsigned mode) {
	try {
		bool fromBool = false;  // Saved as bool by an older version, now a uint enum (false = 0, true = 1)
		if (mode == 0) {
			item.setName(xml::getAttribute(elem, "name"));
			item.setType(xml::getAttribute(elem, "type"));
			if (item.getType().empty())
				throw std::runtime_error("Entry type attribute is missing");
			// Menu text
			item.setDescription(getText(elem, "short"));
			item.setLongDescription(getText(elem, "long"));
		}
		else {
			// The type attribute is optional in config files: the schema gives the type
			std::string type = xml::findAttribute(elem, "type").value_or(std::string());
			if (item.getType() == "uint" && type == "int") {
				type = "uint"; // Convert old config values.
				SpdLogger::info(LogSystem::CONFIG, "Converting config value: {} to type uint.", item.getName());
			}
			else if (item.getType() == "uint" && type == "bool") {
				type = "uint"; // Convert old config values.
				fromBool = true;
				SpdLogger::info(LogSystem::CONFIG, "Converting config value: {} from type bool to type uint.", item.getName());
			}
			if (!type.empty() && type != item.getType())
				throw std::runtime_error("Entry type mismatch: " + item.getName() + ": schema type = " + item.getType() + ", config type = " + type);
		}
		if (item.getType() == "bool") {
			const auto value_string = xml::getAttribute(elem, "value");
			if (value_string == "true")
				item.setValue(true);
			else if (value_string == "false")
				item.setValue(false);
			else
				throw std::runtime_error("Invalid boolean value '" + value_string + "'");
		}
		else if (item.getType() == "int") {
			const auto value_string = xml::getAttribute(elem, "value");
			updateNumeric<int>(item, elem, mode);
			if (!value_string.empty())
				item.setValue(clampToRange<int>(item, parseInt(value_string), mode));
		} else if (item.getType() == "uint") {
			std::string value_string = xml::getAttribute(elem, "value");
			if (fromBool) {
				if (value_string == "true")
					value_string = "1";
				else if (value_string == "false")
					value_string = "0";
				else
					throw std::runtime_error("Invalid boolean value '" + value_string + "'");
			}
			// Enum handling
			if (mode == 0) {
				bool hasEnum = false;
				for (auto const& limits : xml::childElements(elem, "limits")) {
					for (auto const& enumElem : xml::childElements(limits.get(), "enum")) {
						hasEnum = true;
						if (auto text = getText(enumElem.get()); !text.empty()) item.getEnum().push_back(std::move(text));
					}
				}
				if (hasEnum) {
					item.m_min = static_cast<unsigned short>(0);
					item.m_max = static_cast<unsigned short>(item.getEnum().size() - 1);
					item.m_step = static_cast<unsigned short>(1);
				}
			}
			updateNumeric<unsigned short>(item, elem, mode);
			if (!value_string.empty()) {
				// Clamp as int, so that a value too big for unsigned short does not wrap around first
				const int value = clampToRange<unsigned short>(item, parseInt(value_string), mode);
				if (value < 0 || value > std::numeric_limits<unsigned short>::max())
					throw std::runtime_error("Invalid unsigned integer value '" + value_string + "'");
				item.setValue(static_cast<unsigned short>(value));
			}
		}
		else if (item.getType() == "float") {
			std::string value_string = xml::getAttribute(elem, "value");
			updateNumeric<float>(item, elem, mode);
			if (!value_string.empty())
				item.setValue(clampToRange<float>(item, parseFloat(value_string), mode));
		}
		else if (item.getType() == "string") {
			item.setValue(getText(elem, "stringvalue"));
		}
		else if (item.getType() == "string_list" || item.getType() == "option_list") {
			//TODO: Option list should also update selection (from attribute?)
			std::vector<std::string> value;
			for (auto const& valElem : xml::childElements(elem, "stringvalue")) {
				value.push_back(getText(valElem.get()));
			}
			// A saved option list is the list as it was when saved, the selected option first. Add the options the schema
			// has gained since, so that they can be chosen too. Options the schema no longer has are kept: they may be the
			// player's own, added to the file by hand.
			if (item.getType() == "option_list" && mode > 0) {
				for (auto const& option: std::get<ConfigItem::OptionList>(item.value())) {
					if (std::find(value.begin(), value.end(), option) == value.end()) value.push_back(option);
				}
			}
			item.setValue(value);
		}
		else if (!item.getType().empty())
			throw std::runtime_error("Invalid value type in config schema: " + item.getType());
		// Schema sets all defaults, system config sets the system default
		if (mode < 1) item.setFactoryDefaultValue(item.value());
		if (mode < 2) item.setDefaultValue(item.value());
	}
	catch (std::exception& e) {
		const auto line = elem.GetLineNum();
		throw std::runtime_error(std::to_string(line) + ": Error while reading entry: " + e.what());
	}
}

// These are set in readConfig, once the paths have been bootstrapped.
fs::path systemConfFile;
fs::path userConfFile;

namespace {
	/// The date format as the menu shows it: the codes, then an example of the result for a time three days ago,
	/// e.g. "%~ (%Y-%m-%d) → 3 days ago (2026-12-16)". A format that cannot be used shows "Invalid Code" instead of the example.
	std::string getValue_datetime_format(ConfigItem const& item) {
		auto const& format = std::get<ConfigItem::OptionList>(item.value()).at(item.getSelection());
		auto const now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
		// On the quarter hour, so that the seconds in e.g. "%c" do not tick while the menu is open
		auto const time = now - now % std::chrono::minutes(15) - std::chrono::hours(3 * 24);
		std::string example;
		try {
			example = timeFormat(time, format);
		} catch (std::exception const&) {
			// The player's own format, added to the config file by hand: fmt does not know one of its codes
			// TRANSLATORS: shown in the menu in place of the example date, when a date format has a code like %! that does not exist
			example = _("Invalid Code");
		}
		// Escaped bytes of UTF-8 must be used here for compatibility with Windows (MSVC, mingw)
		return format + " \xe2\x86\x92 " + example;  // →
	}
	std::string getValue_language(ConfigItem const& item) {
		unsigned short autoLanguageType = 1337;
		unsigned short val = LanguageToLanguageId(item.getEnumName()); // In the case of the language, val is the real value while m_value is the enum case for its cosmetic name.
		std::string languageName = (val != autoLanguageType) ? item.getEnumName() : "Auto";
		return languageName;
	}
	std::string getValue_highscore_maximum_stored_scores(ConfigItem const& item) {
		auto const value = item.ui();
		return value == 0 ? _("Unlimited") : std::to_string(value);
	}
	std::string getValue_audio_backend(ConfigItem const& item) {
		if (item.getName() != "audio/backend")
			throw std::logic_error("getValue_audio_backend: item must be 'audio/backend' but is '" + item.getName() + "'");

		static int val = std::get<unsigned short>(item.value());
		if (val != std::get<unsigned short>(item.value()))
			val = PaHostApiNameToHostApiTypeId(item.getEnumName()); // In the case of the audio backend, val is the real value while m_value is the enum case for its cosmetic name.
		int hostApi = Pa_HostApiTypeIdToHostApiIndex(PaHostApiTypeId(val));
		std::string bendInfo{"Trying the selected Portaudio backend..."};
		if (val != portaudio::AutoBackendType) {
			fmt::format_to(std::back_inserter(bendInfo), " found at index: {}", hostApi);
		}
		else {
			bendInfo.append(" not found; but this is normal if 'Auto' is selected."); // Auto is not a real PaHostApiTypeId, so it will always return paHostApiNotFound
		}
		SpdLogger::info(LogSystem::AUDIO, bendInfo);
		PaHostApiInfo const* hostApiInfo = Pa_GetHostApiInfo(hostApi); // nullptr for Auto, or if the index is not valid
		if (hostApiInfo || (val == portaudio::AutoBackendType)) {
			std::string backendName = hostApiInfo ? hostApiInfo->name : "Auto";
			SpdLogger::info(LogSystem::AUDIO, "Currently selected audio backend is: {}", backendName);
			return backendName;
		}
		else {
			SpdLogger::warn(LogSystem::AUDIO, "Currently selected audio backend is unavailable on this system, will default to Auto.");
			return "Auto";
		}
	}
}

void writeConfig(Game& game, bool system) {
	tinyxml2::XMLDocument doc;
	auto& nodeRoot = xml::createRootElement(doc, "performous");
	auto dirty = false;
	for (auto& elem : config) {
		ConfigItem& item = elem.second;
		auto const name = elem.first;
		auto const type = item.getType();

		if (item.isDefault(system) && name != "audio/backend" && name != "graphic/stereo3d") {
			continue; // No need to save settings with default values
		}

		dirty = true;
		auto& entryNode = xml::addChildElement(nodeRoot, "entry");

		xml::setAttribute(entryNode, "type", type);
		xml::setAttribute(entryNode, "name", name);
		if (name == "audio/backend") {
			std::string currentBackEnd = Audio::backendConfig().getOldValue();
			int oldValue = PaHostApiNameToHostApiTypeId(currentBackEnd);
			int newValue = PaHostApiNameToHostApiTypeId(item.getEnumName());
			if (currentBackEnd != item.getEnumName() && !currentBackEnd.empty()) {
				xml::setAttribute(entryNode, "value", std::to_string(newValue));
				SpdLogger::info(LogSystem::AUDIO, "Audio backend changed; will now restart audio subsystem.");
				Audio::backendConfig().selectEnum(item.getEnumName());

				auto& audio = game.getAudio();

				audio.restart();
				audio.playMusic(game, findFile("menu.ogg"), true); // Start music again
			}
			else {
				xml::setAttribute(entryNode, "value", std::to_string(oldValue));
			}
		}
		else if (name == "game/language") {
			auto currentLanguageStr = TranslationEngine::getCurrentLanguage().second;
			auto newLanguagestr = item.getEnumName();
			auto currentLanguageId = LanguageToLanguageId(currentLanguageStr);
			auto newLanguageId = LanguageToLanguageId(newLanguagestr);
			if ((newLanguagestr == "Auto" || currentLanguageId != newLanguageId) && !config["game/language"].getOldValue().empty()) {
				xml::setAttribute(entryNode, "value", std::to_string(newLanguageId));
				config["game/language"].selectEnum(newLanguagestr);
				TranslationEngine::setLanguage(newLanguagestr, true);
			}
			else {
				xml::setAttribute(entryNode, "value", std::to_string(currentLanguageId));
			}
		}
		else if (type == "int") xml::setAttribute(entryNode, "value", std::to_string(item.i()));
		else if (type == "uint") xml::setAttribute(entryNode, "value", std::to_string(item.ui()));
		else if (type == "bool") xml::setAttribute(entryNode, "value", item.b() ? "true" : "false");
		else if (type == "float") xml::setAttribute(entryNode, "value", fmt::format("{:f}", item.f()));  // fmt is locale-independent, std::to_string is not
		else if (type == "string") xml::setText(xml::addChildElement(entryNode, "stringvalue"), item.s());
		else if (type == "string_list") {
			for (auto const& str : item.sl()) {
				xml::setText(xml::addChildElement(entryNode, "stringvalue"), str);
			}
		}
		else if (type == "option_list") {
			//TODO: Write selected also (as attribute?)
			auto const selectedValue = item.so();
			xml::setText(xml::addChildElement(entryNode, "stringvalue"), selectedValue);

			for (auto const& str : item.ol()) {
				if (str != selectedValue)
					xml::setText(xml::addChildElement(entryNode, "stringvalue"), str);
			}
		}
	}
	fs::path const& conf = system ? systemConfFile : userConfFile;
	std::string tmp = conf.string() + "tmp";
	try {
		create_directories(conf.parent_path());
		if (dirty && xml::saveFile(doc, tmp) != tinyxml2::XML_SUCCESS)
			throw std::runtime_error(xml::errorStr(doc));
		if (exists(conf)) remove(conf);
		if (dirty) {
			rename(tmp, conf);
			SpdLogger::notice(LogSystem::CONFIG, "Configuration saved to file.");
			SpdLogger::info(LogSystem::CONFIG, "Configuration file path={}.", conf);
		}
		else {
			SpdLogger::notice(LogSystem::CONFIG, "Using default settings, no configuration file needed.");
		}
	}
	catch (...) {
		SpdLogger::error(LogSystem::CONFIG, "Configuration failed to save to path={}", conf);
		throw std::runtime_error("Unable to save " + conf.string());
	}
	if (!system) return;
	// Tell the items that we have changed the system default
	for (auto& elem : config) elem.second.makeSystem();
	// User config is no longer needed
	if (exists(userConfFile)) remove(userConfFile);
}

ConfigMenu configMenu;

void readMenuXML(tinyxml2::XMLElement const& elem) {
	MenuEntry me;
	me.name = xml::getAttribute(elem, "name");
	me.shortDesc = getText(elem, "short");
	me.longDesc = getText(elem, "long");
	configMenu.push_back(me);
}

void readConfigXML(fs::path const& file, unsigned mode) {
	if (!fs::exists(file)) {
		SpdLogger::info(LogSystem::CONFIG, "File not found={}, skipping.", file);
		return;
	}
	SpdLogger::info(LogSystem::CONFIG, "Parsing file={}", file);
	tinyxml2::XMLDocument doc;
	if (xml::loadFile(doc, file.string()) != tinyxml2::XML_SUCCESS) {
		std::string reason = xml::errorStr(doc);
		if (mode == 0)
			throw std::runtime_error(file.string() + ": " + reason);
		// A system or user config that is not valid XML is not fatal: every item keeps its default.
		std::replace(reason.begin(), reason.end(), '\n', ' ');
		while (!reason.empty() && std::isspace(static_cast<unsigned char>(reason.back())))
			reason.pop_back();
		SpdLogger::error(LogSystem::CONFIG, "Bad configuration file {}, using defaults for all of its items ({})", file, reason);
		backupBadConfig(file, mode);
		return;
	}
	bool bad = false; // A bad item was found in a system or user config
	try {
		auto const rootOpt = xml::firstChildElement(doc, "performous");
		if (!rootOpt)
			return;
		auto const& root = rootOpt->get();
		xml::ElementSet menuEntries;
		for (auto const& menu : xml::childElements(root, "menu")) {
			auto entries = xml::childElements(menu.get(), "entry");
			menuEntries.insert(menuEntries.end(), entries.begin(), entries.end());
		}
		if (!menuEntries.empty()) {
			configMenu.clear();
			for (auto const& entry : menuEntries) readMenuXML(entry.get());
		}
		for (auto const& elemRef : xml::childElements(root, "entry")) {
			auto const& elem = elemRef.get();
			std::string const name = xml::findAttribute(elem, "name").value_or(std::string());
			if (name.empty()) {
				if (mode == 0)
					throw std::runtime_error(std::to_string(elem.GetLineNum()) + ": element entry missing name attribute");
				SpdLogger::error(LogSystem::CONFIG, "Bad configuration item with no name, ignoring it ({}:{})", file, elem.GetLineNum());
				bad = true;
				continue;
			}
			auto it = config.find(name);
			if (mode == 0) { // Schema
				if (it != config.end())
					throw std::runtime_error("Configuration schema contains the same value twice: " + name);
				auto& item = config[name];
				ConfigItemXMLLoader().update(item, elem, 0);
				// Add the item to menu, if not hidden
				bool const hidden = (xml::findAttribute(elem, "hidden") == "true");
				if (!hidden) {
					for (auto& menuEntry : configMenu) {
						const auto prefix = menuEntry.name + '/';
						if (name.substr(0, prefix.size()) == prefix) {
							menuEntry.items.push_back(name);
							break;
						}
					}
				}
				if (item.getName() == "game/language")
					item.setGetValueFunction(getValue_language);
				else if (item.getName() == "audio/backend")
					item.setGetValueFunction(getValue_audio_backend);
				else if (item.getName() == "game/highscore_maximum_stored_scores")
					item.setGetValueFunction(getValue_highscore_maximum_stored_scores);
				else if (item.getName() == "game/datetime_format")
					item.setGetValueFunction(getValue_datetime_format);
			}
			else {
				if (it == config.end()) {
					SpdLogger::warn(LogSystem::CONFIG, "Ignored entry={}; does not exist in config schema.", name);
					continue;
				}
				// A bad entry in the system or user config is not fatal: log it and keep the default.
				// reset() gives the system default for the user config, and the factory default for the
				// system config, because update() only sets the default after a value parses.
				std::string reason;
				ConfigItemXMLLoader loader;
				try {
					loader.update(it->second, elem, mode);
				}
				catch (xml::XMLError& e) {
					reason = fmt::format("{}:{}: {}", file, e.elem.GetLineNum(), e.message);
				}
				catch (std::exception& e) {
					reason = fmt::format("{}:{}", file, e.what());
				}
				if (!reason.empty()) {
					it->second.reset();
					SpdLogger::error(LogSystem::CONFIG, "Bad configuration item for \"{}\", using default of {} ({})", name, it->second.getValue(), reason);
				}
				if (!reason.empty() || loader.clamped())
					bad = true;
			}
		}
		if (bad)
			backupBadConfig(file, mode);
	}
	catch (xml::XMLError& e) {
		int line = e.elem.GetLineNum();
		std::string name = xml::name(e.elem);
		throw std::runtime_error(file.string() + ":" + std::to_string(line) + " element " + name + " " + e.message);
	}
	catch (std::exception& e) {
		throw std::runtime_error(file.string() + ":" + e.what());
	}
}

unsigned short LanguageToLanguageId(const std::string& name) {
	if (name == "Asturian") return 1;
	if (name == "Danish") return 2;
	if (name == "German") return 3;
	if (name == "English") return 4;
	if (name == "Spanish") return 5;
	if (name == "Persian") return 6;
	if (name == "Finnish") return 7;
	if (name == "French") return 8;
	if (name == "Hungarian") return 9;
	if (name == "Italian") return 10;
	if (name == "Japanese") return 11;
	if (name == "Dutch") return 12;
	if (name == "Polish") return 13;
	if (name == "Portuguese") return 14;
	if (name == "Slovak") return 15;
	if (name == "Swedish") return 16;
	if (name == "Chinese") return 17;

	return 1337; // if no name matched return "Auto" which translates to computer language OR English.
}

void readConfig() {
	// Find config schema
	fs::path schemaFile = PathCache::getSchemaFilename();
	systemConfFile = PathCache::getSysConfigDir() / "config.xml";
	userConfFile = PathCache::getConfigDir() / "config.xml";
	readConfigXML(schemaFile, 0);  // Read schema and defaults
	readConfigXML(systemConfFile, 1);  // Update defaults with system config
	readConfigXML(userConfFile, 2);  // Read user settings
	PathCache::pathInit();
	// Populate themes
	ConfigItem& ci = config["game/theme"];
	for (auto const& theme : getThemes())
		ci.addEnum(theme);
	if (ci.ui() == 1337)
		ci.selectEnum("default");  // Select the default theme if nothing is selected
}

void populateBackends(const std::list<std::string>& backendList) {
	ConfigItem& backendConfig = config["audio/backend"];
	for (std::string const& backend : backendList) backendConfig.addEnum(backend);
	static std::string selectedBackend = std::string();
	selectedBackend = backendConfig.getValue();
	backendConfig.selectEnum(selectedBackend);
	backendConfig.setOldValue(backendConfig.getEnumName());
}

void populateLanguages(const std::map<std::string, std::string>& languages) {
	ConfigItem& languageConfig = config["game/language"];
	for (auto const& language : languages) {
		languageConfig.addEnum(language.second);
	}
	languageConfig.selectEnum(languageConfig.getValue());
	languageConfig.setOldValue(languageConfig.getEnumName());
}
