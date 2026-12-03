#pragma once

#include <memory>
#include <string>

class Texture;
class Window;

/// A QR code drawn on screen. Only built with QR code support (ENABLE_QRCODE, which defines USE_QRCODE).
class QrCodeImage {
  public:
	QrCodeImage();
	~QrCodeImage();
	/// Draws a QR code holding text, size wide (screen units, like Dimensions), centred on x with its bottom edge at
	/// bottom. The image is only made again when text changes.
	void draw(Window& window, std::string const& text, float x, float bottom, float size);
	/// Drops the image (e.g. with the GL context it belongs to).
	void reset();

  private:
	std::string m_text;
	std::unique_ptr<Texture> m_texture;
};
