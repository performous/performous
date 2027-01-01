#include "ui/effect/sinus.hh"

#include <cmath>
#include <numbers>

Sinus::Sinus(float durationInSeconds, float min, float max)
: m_durationInSeconds(durationInSeconds), m_min(min), m_max(max) {
}

void Sinus::setConsumer(std::function<void(float, EffectContext& context)> consumer) {
	m_consumer = consumer;
}

void Sinus::process(EffectContext& context) {
	if(m_consumer) {
		auto const difference = m_max - m_min;
		auto const v = context.getSecondsSinceStart() * 2.f * std::numbers::pi_v<float> / m_durationInSeconds;

		m_consumer((0.5f + 0.5f * std::sin(v)) * difference + m_min, context);
	}
}
