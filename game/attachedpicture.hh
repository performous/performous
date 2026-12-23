#pragma once

#include "fs.hh"

/// Is this an audio file, going by its extension? Such a file has no video, but often does have a picture in it.
bool isAudioFile(fs::path const& file);

/// Does this audio file have a picture in it? False if it can't be read.
bool hasAttachedPicture(fs::path const& file);

/// Reads the picture (cover art) inside an audio file, still encoded (usually JPEG or PNG).
/// Throws std::runtime_error if the file can't be read or has no picture.
BinaryBuffer readAttachedPicture(fs::path const& file);
