#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "color.hh"
#include "musicalscale.hh"

/// stores duration of a note
struct Duration {
	double begin; ///< beginning timestamp in seconds
	double end;   ///< ending timestamp in seconds
	Duration();
	/// create a new Duration object and initialize begin and end
	Duration(double b, double e): begin(b), end(e) {}
	/// compares begin timestamps of two Duration structs
	static bool ltBegin(Duration const& a, Duration const& b) { return a.begin < b.begin; }
	/// compares end timestamps of two Duration structs
	static bool ltEnd(Duration const& a, Duration const& b) { return a.end < b.end; }
};

typedef std::vector<Duration> Durations;
typedef std::map<unsigned, Durations> NoteMap;

/// Sort by instrument track name
struct CompInstrumentTrack {
	bool operator()(std::string const& l, std::string const& r) const {
		// TODO: Sort other guitar tracks (coop / rhythm) properly
		return l > r;
	}
};

struct InstrumentTrack {
	// TODO: name should not be needed here (contained into the map)
	InstrumentTrack(std::string n): name(n) {}
	std::string name;
	NoteMap nm;
};

// keep these ones
typedef std::map<std::string, InstrumentTrack, CompInstrumentTrack> InstrumentTracks;
typedef std::map<std::string, InstrumentTrack const*, CompInstrumentTrack> InstrumentTracksConstPtr; // this one really needed ? can't we save only the map key for comparison ?

static inline bool isTrackInside(InstrumentTracks const& track_map, std::string const& name) {
	return track_map.find(name) != track_map.end();
}

/// The colors of the players who sang a note well, one star each.
/// The singing engine thread adds them while the drawing reads them: a fixed array and an atomic count,
/// so that adding never moves the stars being drawn (a std::vector would reallocate under the reader).
class NoteStars {
  public:
	static constexpr std::size_t CAPACITY = 16; ///< Stars kept per note; more players than that get none
	NoteStars() = default;
	NoteStars(NoteStars const& other) { *this = other; }
	NoteStars& operator=(NoteStars const& other);
	/// Add a star; only one thread may add at a time. Returns false (and adds nothing) when full.
	bool add(Color const& color);
	/// Remove all stars; not while a thread is adding.
	void clear() { m_count.store(0, std::memory_order_release); }
	/// The stars added so far, each complete
	std::size_t size() const { return m_count.load(std::memory_order_acquire); }
	bool empty() const { return size() == 0; }
	Color const& operator[](std::size_t i) const { return m_colors[i]; }
	Color const* begin() const { return m_colors.data(); }
	Color const* end() const { return m_colors.data() + size(); }

  private:
	std::array<Color, CAPACITY> m_colors;
	std::atomic<std::size_t> m_count{0};
};

/// How well a note is being hit right now, which makes it glow.
/// The singing engine thread writes it while the drawing reads it, so it is atomic (each value is whole; no ordering is needed).
class NotePower {
  public:
	NotePower(float value = 0.0f): m_value(value) {}
	NotePower(NotePower const& other): m_value(other.get()) {}
	NotePower& operator=(NotePower const& other) { return *this = other.get(); }
	NotePower& operator=(float value) { m_value.store(value, std::memory_order_relaxed); return *this; }
	float get() const { return m_value.load(std::memory_order_relaxed); }
	operator float() const { return get(); }

  private:
	std::atomic<float> m_value;
};

/// The key a song is played in, in semitones from the original.
/// Changed while singing, when the singing engine thread and the drawing read it, so it is atomic (see NotePower).
class SongKey {
  public:
	SongKey(int value = 0): m_value(value) {}
	SongKey(SongKey const& other): m_value(other.get()) {}
	SongKey& operator=(SongKey const& other) { return *this = other.get(); }
	SongKey& operator=(int value) { m_value.store(value, std::memory_order_relaxed); return *this; }
	int get() const { return m_value.load(std::memory_order_relaxed); }

  private:
	std::atomic<int> m_value;
};

// TODO: Make Note use Duration

/// note read from songfile
struct Note {
	Note();
	double begin; ///< begin time
	double end; ///< end time
	double phase; /// Position within a measure, [0, 1)
	// FIXME: Remove gameplay variables from here (Note should be immutable).
	/// power of note (how well it is being hit right now)
	mutable NotePower power;
	/// which players sung well
	mutable NoteStars stars;
	/// note type
	enum class Type { FREESTYLE = 'F', NORMAL = ':', GOLDEN = '*', GOLDENRAP = 'G', SLIDE = '+', SLEEP = '-', RAP = 'R',
	  TAP = '1', HOLDBEGIN = '2', HOLDEND = '3', ROLL = '4', MINE = 'M', LIFT = 'L'} type;
	float note; ///< MIDI pitch of the note (at the end for slide notes)
	float notePrev; ///< MIDI pitch of the previous note (should be same as note for everything but SLIDE)
	/// lyrics syllable for that note
	std::string syllable;
	/// Difference of n from note
	double diff(double n) const { return diff(note, n); }
	/// Difference of n from note, so that note + diff(note, n) is n (mod 12)
	static double diff(double note, double n);
	/// Maximum score
	double maxScore() const;
	/// The length of the time period [a,b] that falls within the note in seconds
	double clampDuration(double b, double e) const;
	/// Score when singing over time period (a, b), which needs not to be entirely within the note
	double score(double freq, double b, double e) const;
	/// Same, with the thresholds given instead of read from the configuration
	double score(double freq, double b, double e, double thresholdFull, double thresholdNonzero) const;
	/// How precisely the note is hit (always 1.0 for freestyle, 0..1 for others)
	float powerFactor(double pitch) const;
	/// Same, with the thresholds given instead of read from the configuration
	float powerFactor(double pitch, double thresholdFull, double thresholdNonzero) const;
	/// Compares begin of two notes
	static bool ltBegin(Note const& a, Note const& b) {
		if (a.begin == b.begin) {
			if (a.type == b.type) return false;
			if (a.type == Note::Type::SLEEP) return true;
			if (b.type == Note::Type::SLEEP) return false;
		}
		return a.begin < b.begin;
	}
	/// Compares end of two notes
	static bool ltEnd(Note const& a, Note const& b) { return a.end < b.end; }
	/// Compare equality of two notes, used for deleting duplicates when programatically creating the duet track.
	static bool equal(Note const& a, Note const& b) {
		if (a.type == Note::Type::SLEEP) return (a.type == b.type);
		return (a.begin == b.begin && a.end == b.end && a.note == b.note && a.type == b.type);
	}
	/// Check if two notes overlap
	static bool overlapping(Note const& a, Note const& b) { return (a.end > b.begin && a.type != Note::Type::SLEEP && b.type != Note::Type::SLEEP); }
  private:
	double scoreMultiplier() const;
};


double thresholdForFullScore(); /// Threshold to award perfect score for a note
double thresholdForNonzeroScore(); /// Threshold to award nonzero score for a note


typedef std::vector<Note> Notes;

class VocalTrack {
public:
	VocalTrack(std::string name);
	void reload();
	/// Find lineBegins from the notes: a lyrics line begins with the first note or after a sleep note, as LyricRow cuts them
	void findLineBegins();
	/// The begin of the first lyrics line that begins at from or later (NaN when no line is left)
	double nextLineBegin(double from) const;
	std::string name;
	Notes notes;
	float noteMin, noteMax; ///< lowest and highest note
	double beginTime, endTime; ///< the period where there are notes
	std::vector<double> lineBegins; ///< when each lyrics line begins, found once the notes are loaded
	double m_scoreFactor; ///< normalization factor for the scoring system
	MusicalScale scale; ///< scale in which song is sung
	SongKey key; ///< key change of the music; the notes here stay as written
	/// What a sung frequency would be in the original key, to compare it with the notes
	double originalFreq(double freq) const { return freq * std::pow(2.0, -key.get() / 12.0); }
};

typedef std::map<std::string, VocalTrack> VocalTracks;

struct DanceTrack {
	DanceTrack(std::string& description, Notes& notes);
	//track description
	std::string description;
	//container for the actual note data
	Notes notes;
};

enum class GameDifficulty {
	NORMAL,
	HARD,
	PERFECT
};

enum class DanceDifficulty : int {
	BEGINNER,
	EASY,
	MEDIUM,
	HARD,
	CHALLENGE,
	COUNT
};

typedef std::map<DanceDifficulty, DanceTrack> DanceDifficultyMap;
typedef std::map<std::string, DanceDifficultyMap> DanceTracks;
