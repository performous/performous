
#pragma once

#include "song.hh"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

class PlayList
{
public:
	//needs function that returns the song properties in a list for display on screen

	typedef std::vector< std::shared_ptr<Song> > SongList;

	/// Adds a new song to the queue
	void addSong(std::shared_ptr<Song> song);
	/// Returns the next song and removes it from the queue
	std::shared_ptr<Song> getNext();
	/// Returns a copy of the queued songs: the web server changes the list from its own thread
	SongList getList() const;
	/// Returns the number of queued songs
	std::size_t size() const;
	/// Returns true if the queue is empty
	bool isEmpty() const;
	/// Randomizes the order of the playlist
	void shuffle();
	///clears list
	void clear();
	/// Removes a song; returns false (and does nothing) if the index is out of range
	bool removeSong(unsigned index);
	/// Swaps two songs (no-op if an index is out of range)
	void swap (unsigned index1, unsigned index2);
	/// Moves a song from an index to another index (no-op if an index is out of range)
	void move(unsigned fromIndex, unsigned toIndex);
	/// Gets a specific song and removes it from the queue (null if the index is out of range)
	std::shared_ptr<Song> getSong(unsigned index);

	// A screen that shows the list acts on the song it showed, which the web server may have moved or removed meanwhile.
	// shownIndex is where the screen showed it: the song is looked for there first (the same song may be queued twice),
	// then anywhere in the list. When the song is no longer queued, nothing changes.

	/// Removes the shown song; returns false if it is no longer queued
	bool removeSong(unsigned shownIndex, std::shared_ptr<Song> const& song);
	/// Gets the shown song and removes it from the queue (null if it is no longer queued)
	std::shared_ptr<Song> getSong(unsigned shownIndex, std::shared_ptr<Song> const& song);
	/// Swaps the shown song with the one offset places away; returns false if either is missing
	bool moveBy(unsigned shownIndex, std::shared_ptr<Song> const& song, int offset);
	/// this is for the webserver, to avoid crashing when adding the current playing song
	std::shared_ptr<Song> currentlyActive;
private:
	/// Where the shown song is now, or size() if it is no longer queued. Call with m_mutex locked.
	std::size_t find(unsigned shownIndex, std::shared_ptr<Song> const& song) const;
	std::shared_ptr<Song> takeAt(std::size_t index);  ///< Call with m_mutex locked.

	SongList m_list;
	mutable std::mutex m_mutex;
};

