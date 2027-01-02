#include "common.hh"

#include "game/graphic/image.hh"

#include <cstddef>

namespace {
	/// Each pixel holds its column, its row and 7; rows are word-aligned
	Bitmap picture(unsigned w, unsigned h, pix::Format format) {
		Bitmap b;
		b.fmt = format;
		b.resize(w, h);
		unsigned const bpp = (format == pix::Format::RGB ? 3 : 4);
		for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
			unsigned char* p = &b.buf[std::size_t{y} * ((w * bpp + 3) & ~3u) + std::size_t{x} * bpp];
			p[0] = static_cast<unsigned char>(x);
			p[1] = static_cast<unsigned char>(y);
			p[2] = 7;
		}
		return b;
	}
	void expectPixel(Bitmap const& b, unsigned x, unsigned y, int column, int row) {
		unsigned const bpp = (b.fmt == pix::Format::RGB ? 3 : 4);
		unsigned char const* p = b.data() + std::size_t{y} * ((b.width * bpp + 3) & ~3u) + std::size_t{x} * bpp;
		EXPECT_EQ(column, p[0]);
		EXPECT_EQ(row, p[1]);
		EXPECT_EQ(7, p[2]);
	}
}

TEST(Bitmap, CropsWidePicturesToTheMiddle) {
	for (auto const format : {pix::Format::RGB, pix::Format::CHAR_RGBA}) {
		Bitmap b = picture(151, 99, format);  // In RGB, rows are padded before and after cropping
		b.cropToSquare();
		EXPECT_EQ(99u, b.width);
		EXPECT_EQ(99u, b.height);
		EXPECT_FLOAT_EQ(1.0f, b.ar);
		expectPixel(b, 0, 0, 26, 0);
		expectPixel(b, 98, 98, 124, 98);
	}
}

TEST(Bitmap, CropsTallPicturesToTheMiddle) {
	Bitmap b = picture(99, 151, pix::Format::RGB);
	b.cropToSquare();
	EXPECT_EQ(99u, b.width);
	EXPECT_EQ(99u, b.height);
	expectPixel(b, 0, 0, 0, 26);
	expectPixel(b, 98, 98, 98, 124);
}

TEST(Bitmap, KeepsNearlySquareAndEmptyPictures) {
	Bitmap b = picture(100, 94, pix::Format::RGB);
	b.cropToSquare();
	EXPECT_EQ(100u, b.width);
	EXPECT_EQ(94u, b.height);
	Bitmap empty;
	empty.cropToSquare();
	EXPECT_EQ(0u, empty.width);
}
