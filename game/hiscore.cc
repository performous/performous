#include "hiscore.hh"

#include "configuration.hh"
#include "xml.hh"


#include <algorithm>
#include <sstream>
#include <stdexcept>

const unsigned Hiscore::MaximumScorePoints = 10000;

bool Hiscore::reachedHiscore(unsigned score, SongId songid, unsigned short level, std::string const& track) const {
	if (score > MaximumScorePoints) {
		throw std::logic_error("Invalid score value, maximum is " + std::to_string(MaximumScorePoints) + " but got " + std::to_string(score));
	}
	if (score < config["game/highscore_minimum"].ui() ) {
		return false; // come on, did you even try to sing?
	}

	auto const maximumStoredScores = config["game/highscore_maximum_stored_scores"].ui();
	if (maximumStoredScores == 0) {
		return true; // no limit: every score above the minimum is kept
	}
	unsigned position = 0;
	for (auto const& elem: m_hiscore) {
		if (elem.songid != songid) continue;
		if (elem.track != track) continue;
		if (elem.level != level) continue;
		if (score > elem.score) return true;
		if (++position >= maximumStoredScores) return false;
	}
	return true; // nothing found for that song -> true
}

void Hiscore::addHiscore(unsigned score, const PlayerId& playerid, SongId songid, unsigned short level, std::string const& track) {
	addHiscore({score, playerid, songid, level, track});
}

void Hiscore::addHiscore(HiscoreItem&& item) {
	if (item.track.empty())
		throw std::runtime_error("No track given");
	if (!reachedHiscore(item.score, item.songid, item.level, item.track))
		return;
	m_hiscore.insert(std::move(item));
}

Hiscore::HiscoreVector Hiscore::queryHiscore(std::optional<PlayerId> playerid, std::optional<SongId> songid, std::string const& track, std::optional<unsigned> max) const {
	HiscoreVector hv;
	for (auto const& h: m_hiscore) {
		if (playerid && playerid.value() != h.playerid) continue;
		if (songid && songid.value() != h.songid) continue;
		if (currentLevel() != h.level) continue;
		if (!track.empty() && track != h.track) continue;
		if (max && hv.size() >= *max) break;
		hv.push_back(h);
	}
	return hv;
}

void Hiscore::moveScores(SongId from, SongId to) {
	hiscore_t moved;
	for (auto it = m_hiscore.begin(); it != m_hiscore.end();) {
		if (it->songid != from) {
			++it;
			continue;
		}
		auto node = m_hiscore.extract(it++);
		node.value().songid = to;
		moved.insert(std::move(node));
	}
	m_hiscore.merge(moved);
}

bool Hiscore::hasHiscore(const SongId& songid) const {
	return std::any_of(m_hiscore.begin(),m_hiscore.end(), [&songid, level = currentLevel()](auto const& h) {
		return songid == h.songid && level == h.level;
	});
}

unsigned Hiscore::getHiscore(SongId songid) const {
	for (auto const& score: m_hiscore) {
		if (songid == score.songid && currentLevel() == score.level) {
			return score.score;
		}
	}

	return 0;
}

std::vector<HiscoreItem> Hiscore::getHiscores(SongId songid) const {
	auto scores = std::vector<HiscoreItem>{};

	std::copy_if(m_hiscore.begin(), m_hiscore.end(), std::back_inserter(scores),
		[&](auto const& score){return songid == score.songid && currentLevel() == score.level;});

	return scores;
}

void Hiscore::load(xml::ElementSet const& nodes) {
	for (auto const& elemRef: nodes) {
		auto const& element = elemRef.get();
		auto const a_playerid = xml::findAttribute(element, "playerid");
		if (!a_playerid) {
			throw std::runtime_error("Attribute playerid not found");
		}
		auto const a_songid = xml::findAttribute(element, "songid");
		if (!a_songid) {
			throw std::runtime_error("Attribute songid not found");
		}
		auto const a_track = xml::findAttribute(element, "track");
		auto const a_level = xml::findAttribute(element, "level");
		auto const a_time = xml::findAttribute(element, "unixtime");

		PlayerId playerid = stou(*a_playerid);
		SongId songid = stou(*a_songid);
		unsigned short level = 0;
		if (a_level) {
			level = static_cast<unsigned short>(stou(*a_level));
		}

		auto const tn = xml::getFirstChildText(element);
		if (!tn) {
			throw std::runtime_error("Score not found");
		}

		unsigned score = stou(*tn);
		auto unixtime = std::chrono::seconds{};

		if (a_time) {
			unixtime = std::chrono::seconds(stou(*a_time));
		}

		if (score > MaximumScorePoints) {
			throw std::runtime_error("Invalid score value, maximum is " + std::to_string(MaximumScorePoints) + " but got " + std::to_string(score));
		}
		// Keep every saved score, even one below a minimum that was raised since: addHiscore() would drop it for good
		m_hiscore.insert({score, playerid, songid, level, a_track.value_or("vocals"), unixtime});
	}
}

void Hiscore::save(tinyxml2::XMLElement& hiscores) {
	for (auto const& h: m_hiscore) {
		auto& hiscore = xml::addChildElement(hiscores, "hiscore");
		xml::setAttribute(hiscore, "playerid", std::to_string(h.playerid));
		xml::setAttribute(hiscore, "songid", std::to_string(h.songid));
		xml::setAttribute(hiscore, "track", h.track);
		xml::setAttribute(hiscore, "level", std::to_string(h.level));
		xml::setAttribute(hiscore, "unixtime", std::to_string(h.unixtime.count()));
		xml::setText(hiscore, std::to_string(h.score));
	}
}

unsigned short Hiscore::currentLevel() const {
	return config["game/difficulty"].ui();
}
