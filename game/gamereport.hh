#pragma once

#include "fs.hh"

#include <nlohmann/json_fwd.hpp>

class Game;

/// A game report (see GameRecorder and VocalRecorder) with what does not depend on the players, for the song in notesFile
nlohmann::json gameReportBase(fs::path const& notesFile);

/// Save a game report and tell the player where
void writeGameReport(Game& game, nlohmann::json const& report);
