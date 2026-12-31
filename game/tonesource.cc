#include "tonesource.hh"

#include "analyzer.hh"

std::string const& AnalyzerToneSource::getId() const { return m_analyzer.getId(); }

void AnalyzerToneSource::prepare() { m_analyzer.process(); }

std::optional<VocalEngine::Sung> AnalyzerToneSource::sung() {
	Tone const* t = m_analyzer.findTone();
	if (!t) return std::nullopt;
	return VocalEngine::Sung{t->freq, t->stabledb};
}
