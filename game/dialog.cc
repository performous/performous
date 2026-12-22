#include "dialog.hh"
#include "graphic/text_renderer.hh"

Dialog::Dialog(std::string const& text) :
	m_text(text),
	m_dialog(findFile("warning.svg")),
	m_svgText(findFile("dialog_txt.svg"), config["graphic/text_lod"].f())
	{
		m_dialog.dimensions.screenTop(-0.07f);
		m_animationVal.setValue(1.0);
		m_state = State::SLIDEIN;
	}

void Dialog::draw(Window& window) {
	float verticaloffset = 1.0;
	switch(m_state) {
	case State::IDLE:
		verticaloffset = 0.0;
		if(almostEqual(m_animationVal.get(), 0.0)) {
			m_state = State::SLIDEOUT;
			m_animationVal.setValue(1.0);
		}
		break;
		case State::SLIDEIN :
		verticaloffset = static_cast<float>(1.0 - 1.0 * (1.0-m_animationVal.get())); //TODO animate dialog
		if(almostEqual(m_animationVal.get(), 0.0)) {
			m_state = State::IDLE;
			m_animationVal.setValue(6.0);
		}
		break;
		case State::SLIDEOUT:
			verticaloffset = static_cast<float>(1.0 - 1.0 * m_animationVal.get());
		break;
	}
	m_svgText.measure(m_text, true); 
	m_dialog.dimensions.screenRight(-0.1f).screenTop(YScreenPos(0.087f) - verticaloffset).stretch(m_svgText.dimensions.w() + 0.0625f, m_svgText.dimensions.h() + 0.0625f);
	m_dialog.draw(window);
	
	m_svgText.dimensions.middle(m_dialog.dimensions.xc()).center(m_dialog.dimensions.yc());
	m_svgText.draw(window, m_text);
}
