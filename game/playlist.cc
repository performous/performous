#include "playlist.hh"
#include "song.hh"
#include <algorithm>
#include <random>

void PlayList::addSong(std::shared_ptr<Song> song) {
	std::lock_guard<std::mutex> l(m_mutex);
	m_list.push_back(song);
}

std::shared_ptr<Song> PlayList::getNext() {
	std::lock_guard<std::mutex> l(m_mutex);
	if (m_list.empty()) return std::shared_ptr<Song>();
	return takeAt(0);
}

PlayList::SongList PlayList::getList() const {
	std::lock_guard<std::mutex> l(m_mutex);
	return m_list;
}

std::size_t PlayList::size() const {
	std::lock_guard<std::mutex> l(m_mutex);
	return m_list.size();
}

bool PlayList::isEmpty() const {
	std::lock_guard<std::mutex> l(m_mutex);
	return m_list.empty();
}

void PlayList::shuffle() {
	std::lock_guard<std::mutex> l(m_mutex);
	std::shuffle(m_list.begin(), m_list.end(), std::mt19937(std::random_device()()));
}

void PlayList::clear() {
	std::lock_guard<std::mutex> l(m_mutex);
	m_list.clear();
}

bool PlayList::removeSong(unsigned index) {
	std::lock_guard<std::mutex> l(m_mutex);
	if (index >= m_list.size()) return false;
	m_list.erase(m_list.begin() + index);
	return true;
}
void PlayList::swap(unsigned index1, unsigned index2) {
	std::lock_guard<std::mutex> l(m_mutex);
	if (index1 >= m_list.size() || index2 >= m_list.size()) return;
	std::shared_ptr<Song> song1 = m_list[index1];
	m_list[index1] = m_list[index2];
	m_list[index2] = song1;
}
void PlayList::move(unsigned fromIndex, unsigned toIndex)
{
	std::lock_guard<std::mutex> l(m_mutex);
	if (fromIndex >= m_list.size() || toIndex >= m_list.size()) return;
	if (fromIndex > toIndex)
	{
		std::rotate(m_list.rend() - fromIndex - 1, m_list.rend() - fromIndex, m_list.rend() - toIndex);
	}
	else 
	{
		std::rotate(m_list.begin() + fromIndex, m_list.begin() + fromIndex + 1, m_list.begin() + toIndex + 1);
	}
}

std::shared_ptr<Song> PlayList::getSong(unsigned index) {
	std::lock_guard<std::mutex> l(m_mutex);
	if (index >= m_list.size()) return std::shared_ptr<Song>();
	return takeAt(index);
}

std::size_t PlayList::find(unsigned shownIndex, std::shared_ptr<Song> const& song) const {
	if (!song) return m_list.size();
	if (shownIndex < m_list.size() && m_list[shownIndex] == song) return shownIndex;
	return static_cast<std::size_t>(std::find(m_list.begin(), m_list.end(), song) - m_list.begin());
}

std::shared_ptr<Song> PlayList::takeAt(std::size_t index) {
	std::shared_ptr<Song> song = m_list[index];
	m_list.erase(m_list.begin() + static_cast<std::ptrdiff_t>(index));
	currentlyActive = song;
	return song;
}

bool PlayList::removeSong(unsigned shownIndex, std::shared_ptr<Song> const& song) {
	std::lock_guard<std::mutex> l(m_mutex);
	auto const index = find(shownIndex, song);
	if (index >= m_list.size()) return false;
	m_list.erase(m_list.begin() + static_cast<std::ptrdiff_t>(index));
	return true;
}

std::shared_ptr<Song> PlayList::getSong(unsigned shownIndex, std::shared_ptr<Song> const& song) {
	std::lock_guard<std::mutex> l(m_mutex);
	auto const index = find(shownIndex, song);
	if (index >= m_list.size()) return std::shared_ptr<Song>();
	return takeAt(index);
}

bool PlayList::moveBy(unsigned shownIndex, std::shared_ptr<Song> const& song, int offset) {
	std::lock_guard<std::mutex> l(m_mutex);
	auto const index = find(shownIndex, song);
	if (index >= m_list.size()) return false;
	auto const other = static_cast<std::ptrdiff_t>(index) + offset;
	if (other < 0 || other >= static_cast<std::ptrdiff_t>(m_list.size())) return false;
	std::swap(m_list[index], m_list[static_cast<std::size_t>(other)]);
	return true;
}
