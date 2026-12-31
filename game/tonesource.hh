#pragma once

#include "vocalengine.hh"

#include <optional>
#include <string>

class Analyzer;

/// What a singer sings: a microphone in the game, or a script in the tests
class ToneSource {
  public:
	virtual ~ToneSource() = default;
	/// Identifies the source: the color name of a microphone
	virtual std::string const& getId() const = 0;
	/// Process what was heard so far. Called at least once before every sung().
	virtual void prepare() = 0;
	/// The tone being sung now, none in silence
	virtual std::optional<VocalEngine::Sung> sung() = 0;
};

/// The tones that a microphone's analyzer hears. The analyzer must outlive it.
class AnalyzerToneSource: public ToneSource {
  public:
	explicit AnalyzerToneSource(Analyzer& analyzer): m_analyzer(analyzer) {}
	std::string const& getId() const override;
	void prepare() override;
	std::optional<VocalEngine::Sung> sung() override;

  private:
	Analyzer& m_analyzer;
};
