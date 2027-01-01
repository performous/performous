#include "qrcode.hh"

#include "graphic/image.hh"
#include "log.hh"
#include "graphic/texture.hh"

#include <qrcodegen.hpp>

QrCodeImage::QrCodeImage() = default;
QrCodeImage::~QrCodeImage() = default;

void QrCodeImage::reset() {
	m_text.clear();
	m_texture.reset();
}

namespace {
	/// One pixel per module, dark on white, with the four-module quiet zone around it that scanners need.
	Bitmap qrBitmap(std::string const& text) {
		auto const qr = qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
		constexpr int quiet = 4;
		int const modules = qr.getSize();
		unsigned const side = static_cast<unsigned>(modules + 2 * quiet);
		Bitmap bitmap(nullptr, true);
		bitmap.fmt = pix::Format::CHAR_RGBA;
		bitmap.resize(side, side);
		bitmap.renderScale = 1.0f;
		auto* pixel = bitmap.data();
		for (int y = -quiet; y < modules + quiet; ++y) {
			for (int x = -quiet; x < modules + quiet; ++x) {
				unsigned char const value = qr.getModule(x, y) ? 0 : 255;  // getModule is false outside the code
				*pixel++ = value;
				*pixel++ = value;
				*pixel++ = value;
				*pixel++ = 255;
			}
		}
		return bitmap;
	}
}

bool QrCodeImage::draw(Window& window, std::string const& text, XScreenPos x, YScreenPos bottom, XScreenPos size) {
	if (text.empty()) {
		reset();
		return false;
	}
	if (text != m_text) {
		m_text = text;
		m_texture.reset();
		try {
			auto texture = std::make_unique<Texture>();
			// As text: nearest-neighbour magnification keeps the modules sharp when scaled up
			texture->load(qrBitmap(text));
			m_texture = std::move(texture);
		} catch (std::exception const& e) {
			SpdLogger::error(LogSystem::IMAGE, "QR code for \"{}\" failed, exception={}", text, e.what());
		}
	}
	if (!m_texture) return false;
	m_texture->dimensions.fixedWidth(size).middle(x).bottom(bottom);
	m_texture->draw(window);
	return true;
}

