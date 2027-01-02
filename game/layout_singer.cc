#include "layout_singer.hh"

#include "configuration.hh"
#include "fs.hh"
#include "song.hh"
#include "database.hh"
#include "graphic/color_trans.hh"

#include <list>
#include <stdexcept>
#include <fmt/format.h>

namespace {
	NoteGraph::Position toNoteGraphPosition(LayoutSinger::PositionMode position) {
		switch (position) {
			case LayoutSinger::PositionMode::FULL: return NoteGraph::Position::FULLSCREEN;
			case LayoutSinger::PositionMode::TOP: return NoteGraph::Position::TOP;
			case LayoutSinger::PositionMode::BOTTOM: return NoteGraph::Position::BOTTOM;
			case LayoutSinger::PositionMode::LEFT:[[fallthrough]];
			case LayoutSinger::PositionMode::RIGHT: return NoteGraph::Position::LEFT;
		}
		throw std::logic_error("LayoutSinger: unknown PositionMode value");
	}
}

LayoutSinger::LayoutSinger(VocalTrack& vocal, Database& database, NoteGraphScalerPtr const& scaler, std::shared_ptr<ThemeSing> theme):
  m_vocal(vocal), m_noteGraph(vocal, scaler), m_lyricit(vocal.notes.begin()), m_lyrics(), m_database(database), m_theme(theme), m_hideLyrics() {
	m_score_text[0] = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_score_text[1] = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_score_text[2] = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_score_text[3] = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_line_rank_text[0] = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_line_rank_text[1] = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_line_rank_text[2] = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_line_rank_text[3] = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_player_icon = std::make_unique<Texture>(findFile("sing_pbox.svg"));
	m_player_icon->dimensions.ar(1.0f);
}

LayoutSinger::~LayoutSinger() {}

void LayoutSinger::reset() {
	m_lyricit = m_vocal.notes.begin();
	m_lyrics.clear();
}

void LayoutSinger::drawScore(Window& window, PositionMode position) {
	unsigned int i = 0;
	float j = 0.0f;
	m_noteGraph.updateDimensions(toNoteGraphPosition(position));
	constexpr YScreenPos scoreH(0.045f);
	for (std::list<Player>::const_iterator p = m_database.cur.begin(); p != m_database.cur.end(); ++p, ++i) {
		if (p->m_engine.vocal().name != m_vocal.name) continue;
		Color color(p->m_color.r, p->m_color.g, p->m_color.b, p->activity());
		if (color.a == 0.0f) continue;
		m_score_text[i % 4]->render(fmt::format("{:04d}", p->getScore()));
		auto& iconDim = m_player_icon->dimensions;
		auto& scoreDim = m_score_text[i % 4]->dimensions();
		switch (position) {
			case LayoutSinger::PositionMode::FULL:[[fallthrough]];
			case LayoutSinger::PositionMode::LEFT:[[fallthrough]];
			case LayoutSinger::PositionMode::RIGHT: {
				constexpr XScreenPos slotW(0.125f);
				XScreenPos const slotLeft = m_noteGraph.dimensions.x1() + 0.01f + slotW * j;
				YScreenPos const rowTop = m_noteGraph.dimensions.y1() - 0.14f;
				iconDim.fixedHeight(scoreH).left(slotLeft).top(rowTop);
				scoreDim.fixedHeight(scoreH).left(iconDim.x2() + 0.005f).center(iconDim.yc());
				break;
			}
			case LayoutSinger::PositionMode::TOP:[[fallthrough]];
			case LayoutSinger::PositionMode::BOTTOM: {
				YScreenPos const rowStep = scoreH + 0.005f;
				YScreenPos const baseY = (position == LayoutSinger::PositionMode::TOP)
					? (m_noteGraph.dimensions.y1() - scoreH - 0.01f)
					: (m_noteGraph.dimensions.y1() + 0.005f);
				scoreDim.fixedHeight(scoreH).right(m_noteGraph.dimensions.x2() - 0.02f).top(baseY + rowStep * j);
				iconDim.fixedHeight(scoreH).right(scoreDim.x1() - 0.008f).center(scoreDim.yc());
				break;
			}
		}
		{
			ColorTrans c(window, color);
			m_player_icon->draw(window);
			m_score_text[i%4]->draw(window);
		}
		// Give some feedback on how well the last lyrics row went
		double fact = p->m_feedbackFader.get();
		if (p->m_engine.prevLineScore() > 0.5 && fact > 0) {
			std::string prevLineRank;
			double fzoom = 3.0 / (2.0 + fact);
			if (p->m_engine.prevLineScore() > 0.95) prevLineRank = _("Perfect");
			else if (p->m_engine.prevLineScore() > 0.9) prevLineRank = _("Excellent");
			else if (p->m_engine.prevLineScore() > 0.8) prevLineRank = _("Great");
			else if (p->m_engine.prevLineScore() > 0.6) prevLineRank = _("Good");
			else if (p->m_engine.prevLineScore() > 0.4) prevLineRank = _("OK");
			m_line_rank_text[i%4]->render(prevLineRank);
			auto& rankDim = m_line_rank_text[i % 4]->dimensions();
			YScreenPos const rankH(static_cast<float>(scoreH.rawValue() * fzoom));
			switch (position) {
				case LayoutSinger::PositionMode::FULL:
				case LayoutSinger::PositionMode::LEFT:
				case LayoutSinger::PositionMode::RIGHT: {
					rankDim.fixedHeight(rankH)
						.middle(0.5f * (iconDim.x1() + scoreDim.x2()))
						.top(scoreDim.y2() + 0.005f);
					XScreenPos const minLeft = m_noteGraph.dimensions.x1() + 0.01f;
					if (rankDim.x1() < minLeft) {
						rankDim.left(minLeft);
					}
					break;
				}
				case LayoutSinger::PositionMode::TOP:
				case LayoutSinger::PositionMode::BOTTOM:
					rankDim.fixedHeight(rankH)
						.right(iconDim.x1() - 0.01f)
						.center(scoreDim.yc());
					break;
			}
			{
				color.a = static_cast<float>(clamp(fact*2.0));
				ColorTrans c(window, color);
				m_line_rank_text[i%4]->draw(window);
			}
		}
		++j;
	}
}

void LayoutSinger::draw(Window& window, double time, PositionMode position) {
	// Draw notes and pitch waves (only when not in karaoke mode)
	if (!config["game/karaoke_mode"].ui()) {
		m_noteGraph.draw(window, time, m_database, toNoteGraphPosition(position));
	}

	// Draw the lyrics
	if (!m_hideLyrics) {
		Dimensions pos;
		pos.fixedHeight(0.045f);
		YScreenPos linespacing = pos.h() * 1.05f;
		switch(position) {
			case LayoutSinger::PositionMode::FULL:
				if(config["game/karaoke_mode"].ui() >= 2) {
					pos.center(-0.1f);
				} else {
					pos.screenBottom(-0.15f);
				}
				break;
			case LayoutSinger::PositionMode::TOP:
				if (config["game/karaoke_mode"].ui() >= 1) {
					pos.center(-0.1f);
				}
				else {
					pos.top(m_noteGraph.dimensions.y2() - 0.03f);
				}
				break;
			case LayoutSinger::PositionMode::BOTTOM:
				if (config["game/karaoke_mode"].ui() >= 1) {
					pos.screenBottom(-0.15f);
				}
				else {
					pos.top(m_noteGraph.dimensions.y2() - 0.03f);
				}
				break;
			case LayoutSinger::PositionMode::LEFT:
			case LayoutSinger::PositionMode::RIGHT:
				pos.screenBottom(-0.3f);
				linespacing *= 1.2f;
				break;
		}
		bool dirty;
		do {
			dirty = false;
			if (!m_lyrics.empty() && m_lyrics[0].expired(time)) {
				// Add extra spacing to replace the removed row
				if (m_lyrics.size() > 1) m_lyrics[1].extraspacing.move(m_lyrics[0].extraspacing.get() + 1.0);
				m_lyrics.pop_front();
				dirty = true;
			}
			if (!dirty && m_lyricit != m_vocal.notes.end() && m_lyricit->begin < time + 4.0) {
				m_lyrics.push_back(LyricRow(m_lyricit, m_vocal.notes.end()));
				dirty = true;
			}
		} while (dirty);
		if (m_theme.get()) // if there is a theme, draw the lyrics with it
		{
			for (size_t i = 0; i < m_lyrics.size(); ++i, pos.move(0.0f, linespacing)) {
				pos.move(0.0f, static_cast<float>(m_lyrics[i].extraspacing.get() * linespacing.rawValue()));
				if (i == 0)
					m_lyrics[0].draw(window, m_theme->lyrics_now, time, pos);
				else if (i == 1)
					m_lyrics[1].draw(window, m_theme->lyrics_next, time, pos);
			}
		}
	}

	if (!config["game/karaoke_mode"].ui())
		drawScore(window, position); // draw score if not in karaoke mode
}

