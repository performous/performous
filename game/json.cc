#include "json.hh"
#include "log.hh"
#include "fs.hh"

#include <iostream>
#include <fstream>
#include <system_error>
#include <cerrno>

nlohmann::json readJSON(fs::path const& filename) {
	nlohmann::json json = nlohmann::json::array();
	SpdLogger::debug(LogSystem::JSON, "Parsing JSON file, path={}", filename);
	try {
		std::ifstream file(filename);
		if (!file.is_open()) {
			throw fs::filesystem_error(
				"Can't open file for reading", filename, std::error_code(errno, std::generic_category())
				);
		}
		json = nlohmann::json::parse(file);
	} catch(nlohmann::json::exception const& e) {
		SpdLogger::error(LogSystem::JSON, "Error parsing file={}, exception={}", filename, e.what());
	} catch(fs::filesystem_error const& e) {
		SpdLogger::error(LogSystem::FILESYSTEM, "Cannot read JSON file={}, exception={}", filename, e.what());
	}
	return json;
}

void writeJSON(nlohmann::json const& json, fs::path const& filename) {
	// Written beside the old file and then moved over it, so a crash or full disk mid-write leaves the old file intact
	fs::path tmpFilename = filename;
	tmpFilename += ".tmp";
	try {
		{
			std::ofstream outFile(tmpFilename);
			if (!outFile.is_open()) {
				throw fs::filesystem_error(
					"Can't open file for writing", tmpFilename, std::error_code(errno, std::generic_category())
					);
			}
			const int spacesCount = 4;
			// Replace invalid UTF-8 (e.g. a file name in another encoding) rather than lose the whole file to it
			outFile << json.dump(spacesCount, ' ', false, nlohmann::json::error_handler_t::replace);
			outFile.close();
			if (!outFile) {
				throw fs::filesystem_error("Can't write file", tmpFilename, std::error_code(errno, std::generic_category()));
			}
		}
		fs::rename(tmpFilename, filename);
		SpdLogger::info(LogSystem::JSON, "Saved {} objects to JSON file path={}", json.size(), filename);
	} catch (nlohmann::json::exception const& e) {
		SpdLogger::error(LogSystem::JSON, "Cannot serialize JSON for file={}, exception={}", filename, e.what());
	} catch (fs::filesystem_error const& e) {
		SpdLogger::error(LogSystem::FILESYSTEM, "Cannot save JSON file={}, exception={}", filename, e.what());
	}
	std::error_code ec;
	fs::remove(tmpFilename, ec);  // Left over only if something failed
}
