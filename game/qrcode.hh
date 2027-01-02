#pragma once

#include "graphic/screenpos.hh"
#include "graphic/texture.hh"

#include <memory>
#include <string>

class Window;

/// A QR code drawn on screen. Only built with QR code support (ENABLE_QRCODE, which defines USE_QRCODE).
class QrCodeImage {
  public:
	QrCodeImage();
	~QrCodeImage();
	/// Draws a QR code holding text, size wide (screen units, like Dimensions), centred on x with its bottom edge at
	/// bottom. The image is only made again when text changes.
	bool draw(Window& window, std::string const& text, XScreenPos x, YScreenPos bottom, XScreenPos size);
	Dimensions& dimensions() { return m_texture->dimensions; }
	/// Drops the image (e.g. with the GL context it belongs to).
	void reset();

  private:
	std::string m_text;
	std::unique_ptr<Texture> m_texture;
};
