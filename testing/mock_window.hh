#pragma once

/// RAII guard for overriding mocked Window metrics in unit tests and restoring them on exit.
class ScopedMockWindow {
  public:
	ScopedMockWindow(float width, float height, float hiDPIScale = 1.0f);
	~ScopedMockWindow();

	ScopedMockWindow(ScopedMockWindow const&) = delete;
	ScopedMockWindow& operator=(ScopedMockWindow const&) = delete;

  private:
	float m_prevWidth;
	float m_prevHeight;
	float m_prevHiDPIScale;
};
