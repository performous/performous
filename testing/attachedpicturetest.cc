#include "common.hh"

#include "attachedpicture.hh"
#include "game/graphic/image.hh"
#include "song.hh"
#include "songparserutil.hh"

#include <fstream>
#include <stdexcept>
#include <string>

namespace {
	/// 1x1 PNG
	BinaryBuffer const png{ 0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,0x00,0x00,0x00,0x0d,0x49,0x48,0x44,0x52,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,0x08,0x02,0x00,0x00,0x00,0x90,0x77,0x53,0xde,0x00,0x00,0x00,0x0c,0x49,0x44,0x41,0x54,0x08,0xd7,0x63,0x58,0xca,0xc0,0x00,0x00,0x01,0xf3,0x00,0xa6,0x8e,0x7e,0x59,0x91,0x00,0x00,0x00,0x00,0x49,0x45,0x4e,0x44,0xae,0x42,0x60,0x82 };

	/// Writes an MP3 file of silent frames, with the picture (if any) in an ID3v2.3 tag
	struct AttachedPictureTest : public testing::Test {
		fs::path file;

		void SetUp() override {
			file = fs::temp_directory_path() / (std::string("performous_") + testing::UnitTest::GetInstance()->current_test_info()->name() + ".mp3");
		}
		void TearDown() override { fs::remove(file); }

		void write(BinaryBuffer const& picture) const {
			std::string tag;
			if (!picture.empty()) {
				std::string const body = std::string("\0image/png\0\3\0", 13) + std::string(picture.begin(), picture.end());
				tag = "APIC" + bigEndian(body.size(), 8) + std::string(2, '\0') + body;
			}
			std::ofstream out(file, std::ios::binary);
			out << "ID3" << std::string("\3\0\0", 3) << bigEndian(tag.size(), 7) << tag;
			for (int i = 0; i < 20; ++i) out << "\xff\xfb\x90\x64" << std::string(413, '\0');  // 128 kbit/s, 44.1 kHz
		}
		static std::string bigEndian(std::size_t value, unsigned bitsPerByte) {
			std::string bytes;
			for (unsigned i = 4; i-- > 0;) bytes += static_cast<char>((value >> (i * bitsPerByte)) & ((1u << bitsPerByte) - 1));
			return bytes;
		}
	};
}

TEST(AttachedPicture, RecognisesAudioFiles) {
	EXPECT_TRUE(isAudioFile("song.mp3"));
	EXPECT_TRUE(isAudioFile("SONG.OPUS"));
	EXPECT_FALSE(isAudioFile("song.mp4"));
	EXPECT_FALSE(isAudioFile("cover.jpg"));
	EXPECT_FALSE(isAudioFile(""));
}

TEST_F(AttachedPictureTest, ReadsAndDecodesThePicture) {
	write(png);
	BinaryBuffer const picture = readAttachedPicture(file);
	EXPECT_EQ(png, picture);
	ASSERT_EQ(ImageType::PNG, getImageType(picture));
	Bitmap bitmap;
	loadPNG(bitmap, picture, "test");
	EXPECT_EQ(1u, bitmap.width);
	EXPECT_EQ(1u, bitmap.height);
}

TEST_F(AttachedPictureTest, ThrowsWithoutPicture) {
	write({});
	EXPECT_FALSE(hasAttachedPicture(file));
	EXPECT_THROW(readAttachedPicture(file), std::runtime_error);
}

TEST_F(AttachedPictureTest, ThrowsWithoutFile) {
	EXPECT_FALSE(hasAttachedPicture(file));
	EXPECT_THROW(readAttachedPicture(file), std::runtime_error);
}

TEST_F(AttachedPictureTest, IsTheCoverAndBackgroundOfASongWithoutImageFiles) {
	write(png);
	Song song;
	song.music[TrackName::BGMUSIC] = file;
	SongParserUtil::useAttachedPicture(song);
	EXPECT_EQ(file, song.cover);
	EXPECT_EQ(file, song.background);
}

TEST_F(AttachedPictureTest, DoesNotReplaceImageFiles) {
	write(png);
	fs::path const image = file.parent_path() / "performous_DoesNotReplaceImageFiles.png";
	std::ofstream(image, std::ios::binary) << "image";
	Song withCover;
	withCover.music[TrackName::BGMUSIC] = file;
	withCover.cover = image;
	SongParserUtil::useAttachedPicture(withCover);
	EXPECT_EQ(image, withCover.cover);
	EXPECT_TRUE(withCover.background.empty());

	Song withBackground;
	withBackground.music[TrackName::BGMUSIC] = file;
	withBackground.background = image;
	SongParserUtil::useAttachedPicture(withBackground);
	EXPECT_EQ(file, withBackground.cover);
	EXPECT_EQ(image, withBackground.background);
	fs::remove(image);
}

TEST_F(AttachedPictureTest, IsNotUsedIfThereIsNone) {
	write({});
	Song song;
	song.music[TrackName::BGMUSIC] = file;
	SongParserUtil::useAttachedPicture(song);
	EXPECT_TRUE(song.cover.empty());
	EXPECT_TRUE(song.background.empty());
}
