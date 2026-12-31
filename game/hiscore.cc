#include "hiscore.hh"

#include "configuration.hh"
#include "libxml++.hh"


#include <algorithm>
#include <sstream>
#include <stdexcept>

const unsigned Hiscore::MaximumScorePoints = 10000;

namespace {
	constexpr unsigned celebrationFullScore = 8000; ///< A score that experienced players hardly ever reach: more points add nothing
	constexpr unsigned celebrationTableSize = 16; ///< Only this many of the best scores count, however many are kept
	constexpr float celebrationScoreWeight = 0.2f;
	constexpr float celebrationBeatenWeight = 0.8f;
	constexpr float celebrationMinimum = 0.1f; ///< Anything smaller is not worth celebrating

	/// How many scores of a song are seen as a full list. The song browser shows no more than this many.
	unsigned celebratedScores() {
		auto const maximumStoredScores = config["game/highscore_maximum_stored_scores"].ui();
		return maximumStoredScores == 0 ? celebrationTableSize : std::min<unsigned>(maximumStoredScores, celebrationTableSize);
	}
}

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

float Hiscore::celebration(unsigned score, SongId songid, unsigned short level, std::string const& track) const {
	if (!reachedHiscore(score, songid, level, track)) return 0.0f;

	// The minimum can be set as high as the full score, and then every score that reaches it is a full one
	auto const minimumScore = config["game/highscore_minimum"].ui();
	float const quality = score >= celebrationFullScore ? 1.0f
	  : static_cast<float>(score - minimumScore) / static_cast<float>(celebrationFullScore - minimumScore);

	unsigned const tableSize = celebratedScores();
	unsigned position = 0;
	unsigned beaten = 0;
	for (auto const& elem: m_hiscore) { // best score first
		if (elem.songid != songid || elem.track != track || elem.level != level) continue;
		if (position++ >= tableSize) break;
		if (score > elem.score) ++beaten;
	}

	float const size = celebrationScoreWeight * quality
	  + celebrationBeatenWeight * static_cast<float>(beaten) / static_cast<float>(tableSize);
	return size < celebrationMinimum ? 0.0f : std::min(size, 1.0f);
}

Hiscore::Stars Hiscore::stars(unsigned score, SongId songid, unsigned short level, std::string const& track) const {
	if (!reachedHiscore(score, songid, level, track)) return Stars::NONE;
	unsigned count = 0;
	unsigned place = 1;
	unsigned topScore = 0;
	for (auto const& elem: m_hiscore) {
		if (elem.songid != songid || elem.track != track || elem.level != level) continue;
		++count;
		if (elem.score >= score) ++place;
		topScore = std::max(topScore, elem.score);
	}
	unsigned const tableSize = celebratedScores();
	if (2 * count <= tableSize) return Stars::NONE;
	if (score > topScore) return Stars::GOLD;
	// However many share the top score, one more of them is worth silver
	return score == topScore || 4 * place <= tableSize ? Stars::SILVER : Stars::NONE;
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

void Hiscore::load(xmlpp::NodeSet const& nodes) {
	for (auto const& n: nodes) {
		xmlpp::Element& element = dynamic_cast<xmlpp::Element&>(*n);
		xmlpp::Attribute* a_playerid = element.get_attribute("playerid");
		if (!a_playerid) {
			throw std::runtime_error("Attribute playerid not found");
		}
		xmlpp::Attribute* a_songid = element.get_attribute("songid");
		if (!a_songid) {
			throw std::runtime_error("Attribute songid not found");
		}
		xmlpp::Attribute* a_track = element.get_attribute("track");
		xmlpp::Attribute* a_level = element.get_attribute("level");
		xmlpp::Attribute* a_time = element.get_attribute("unixtime");

		PlayerId playerid = stou(a_playerid->get_value());
		SongId songid = stou(a_songid->get_value());
		unsigned short level = 0;
		if (a_level) {
			level = static_cast<unsigned short>(stou(a_level->get_value()));
		}

		auto tn = xmlpp::get_first_child_text(element);
		if (!tn) {
			throw std::runtime_error("Score not found");
		}

		unsigned score = stou(tn->get_content());
		auto unixtime = std::chrono::seconds{};

		if(a_time) {
			unixtime = std::chrono::seconds(stou(a_time->get_value()));
		}

		if (score > MaximumScorePoints) {
			throw std::runtime_error("Invalid score value, maximum is " + std::to_string(MaximumScorePoints) + " but got " + std::to_string(score));
		}
		// Keep every saved score, even one below a minimum that was raised since: addHiscore() would drop it for good
		m_hiscore.insert({score, playerid, songid, level, a_track ? a_track->get_value() : "vocals", unixtime});
	}
}

void Hiscore::save(xmlpp::Element *hiscores) {
	for (auto const& h: m_hiscore) {
		xmlpp::Element* hiscore = xmlpp::add_child_element(hiscores, "hiscore");
		hiscore->set_attribute("playerid", std::to_string(h.playerid));
		hiscore->set_attribute("songid", std::to_string(h.songid));
		hiscore->set_attribute("track", h.track);
		hiscore->set_attribute("level", std::to_string(h.level));
		hiscore->set_attribute("unixtime", std::to_string(h.unixtime.count()));
		hiscore->add_child_text(std::to_string(h.score));
	}
}

unsigned short Hiscore::currentLevel() const {
	return config["game/difficulty"].ui();
}
