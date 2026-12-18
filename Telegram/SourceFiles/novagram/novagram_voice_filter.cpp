/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_voice_filter.h"

#include "novagram/novagram_options.h"
#include "novagram/novagram_tags.h"
#include "core/application.h"
#include "lang/lang_instance.h"
#include "ui/widgets/popup_menu.h"

#include <QtGui/QCursor>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace Novagram::VoiceFilter {
namespace {

constexpr double kPi = 3.14159265358979323846;

std::atomic<int> gActiveMode{-1};

const std::array<float, 1280> &HannTable() {
	static const std::array<float, 1280> table = [] {
		std::array<float, 1280> arr{};
		for (int i = 0; i < 1280; ++i) {
			arr[i] = float(0.5 * (1.0 - std::cos(2.0 * kPi * i / 1280.0)));
		}
		return arr;
	}();
	return table;
}

[[nodiscard]] int ClampMode(int mode) {
	return (mode >= Normal && mode < ModeCount) ? mode : Normal;
}

[[nodiscard]] int16_t ClampSample(float v) {
	if (v > 32767.0f) return 32767;
	if (v < -32768.0f) return -32768;
	return int16_t(v);
}

} // namespace

int ActiveMode() {
	const int cur = gActiveMode.load(std::memory_order_acquire);
	if (cur >= Normal && cur < ModeCount) {
		return cur;
	}
	return ClampMode(OptionVoiceFilterMode.value());
}

void SetActiveMode(int mode) {
	gActiveMode.store(ClampMode(mode), std::memory_order_release);
}

void ResetActiveMode() {
	gActiveMode.store(ClampMode(OptionVoiceFilterMode.value()), std::memory_order_release);
}

QString ModeName(int mode, bool ru) {
	switch (mode) {
	case Anonymous: return ru ? u"Анонимный (чистый)"_q : u"Anonymous (Clean)"_q;
	case DirtyAnon: return ru ? u"Грязный аноним"_q : u"Dirty Anonymous"_q;
	case Chipmunk: return ru ? u"Бурундук (высокий)"_q : u"Chipmunk (High)"_q;
	case Bass: return ru ? u"Бас (низкий)"_q : u"Bass (Low)"_q;
	case Robot: return ru ? u"Робот"_q : u"Robot"_q;
	case Echo: return ru ? u"Эхо"_q : u"Echo"_q;
	case Telephone: return ru ? u"Телефон"_q : u"Telephone"_q;
	default: return ru ? u"Обычный"_q : u"Normal"_q;
	}
}

QString ShortModeName(int mode, bool ru) {
	switch (mode) {
	case Anonymous: return ru ? u"Аноним"_q : u"Anon"_q;
	case DirtyAnon: return ru ? u"Грязный"_q : u"Dirty"_q;
	case Chipmunk: return ru ? u"Бурундук"_q : u"High"_q;
	case Bass: return ru ? u"Бас"_q : u"Bass"_q;
	case Robot: return ru ? u"Робот"_q : u"Robot"_q;
	case Echo: return ru ? u"Эхо"_q : u"Echo"_q;
	case Telephone: return ru ? u"Телефон"_q : u"Phone"_q;
	default: return ru ? u"Фильтр"_q : u"Filter"_q;
	}
}

void ShowPopupMenu(
		not_null<Ui::RpWidget*> parent,
		base::unique_qptr<Ui::PopupMenu> &holder,
		Fn<void(int)> onSelected) {
	holder = base::make_unique_q<Ui::PopupMenu>(parent);
	const bool isRu = Lang::GetInstance().id().startsWith(u"ru"_q);
	const int cur = ActiveMode();
	for (int m = 0; m < ModeCount; ++m) {
		const QString title = (m == cur ? u"✓ "_q : QString()) + ModeName(m, isRu);
		holder->addAction(title, [=] {
			OptionVoiceFilterMode.set(m);
			SetActiveMode(m);
			Novagram::Tags::TouchSettingsTimestamp();
			Core::App().saveSettingsDelayed();
			if (onSelected) {
				onSelected(m);
			}
		});
	}
	holder->popup(QCursor::pos());
}

Processor::Processor() {
	reset();
}

void Processor::reset() {
	_pitchRing.fill(0);
	_pitchWritePos = 0;
	_phase1 = 0.0;
	_phase2 = kHalfWin;
	_robotPhase = 0.0;
	_echoBuf.fill(0);
	_echoPos = 0;
	_hpPrevIn = 0.0f;
	_hpPrevOut = 0.0f;
	_lpPrevOut = 0.0f;
	_anonHpIn = 0.0f;
	_anonHpOut = 0.0f;
	_anonLpOut = 0.0f;
}

void Processor::process(int16_t *samples, int sampleCount, int mode) {
	if (!samples || sampleCount <= 0 || mode == Normal) {
		return;
	}
	for (int i = 0; i < sampleCount; ++i) {
		const int16_t s = samples[i];
		int16_t out = s;
		switch (mode) {
		case Anonymous:
			out = processAnonymous(s);
			break;
		case DirtyAnon:
			out = processDirtyAnonymous(s);
			break;
		case Chipmunk:
			out = processPitch(s, 1.38);
			break;
		case Bass:
			out = processPitch(s, 0.72);
			break;
		case Robot:
			out = processRobot(s);
			break;
		case Echo:
			out = processEcho(s);
			break;
		case Telephone:
			out = processTelephone(s);
			break;
		default:
			break;
		}
		samples[i] = out;
	}
}

int16_t Processor::processAnonymous(int16_t sample) {
	const float x = float(sample);
	const float hp = 0.988f * (_anonHpOut + x - _anonHpIn);
	_anonHpIn = x;
	_anonHpOut = hp;
	const float lp = _anonLpOut + 0.38f * (hp - _anonLpOut);
	_anonLpOut = lp;
	return processPitch(ClampSample(lp * 1.15f), 0.68);
}

int16_t Processor::processDirtyAnonymous(int16_t sample) {
	const float x = float(sample);
	const float hp = 0.980f * (_anonHpOut + x - _anonHpIn);
	_anonHpIn = x;
	_anonHpOut = hp;
	const float lp = _anonLpOut + 0.34f * (hp - _anonLpOut);
	_anonLpOut = lp;
	const int16_t pitched = processPitch(ClampSample(lp * 1.25f), 0.64);
	const double growl = 0.80 + 0.20 * std::sin(_robotPhase);
	_robotPhase += 2.0 * kPi * 28.0 / kSampleRate;
	if (_robotPhase >= 2.0 * kPi) {
		_robotPhase -= 2.0 * kPi;
	}
	const double driven = (pitched * growl) / 9000.0;
	return ClampSample(float(std::tanh(driven) * 23000.0));
}

int16_t Processor::processPitch(int16_t sample, double ratio) {
	_pitchRing[_pitchWritePos] = sample;

	const double delta = ratio - 1.0;
	_phase1 += delta;
	_phase2 += delta;
	while (_phase1 >= kWinLen) _phase1 -= kWinLen;
	while (_phase1 < 0) _phase1 += kWinLen;
	while (_phase2 >= kWinLen) _phase2 -= kWinLen;
	while (_phase2 < 0) _phase2 += kWinLen;

	const float s1 = readRing(_pitchWritePos - kWinLen - kSafetyLag + _phase1);
	const float s2 = readRing(_pitchWritePos - kWinLen - kSafetyLag + _phase2);

	const int idx = std::clamp(int(_phase1), 0, kWinLen - 1);
	const float w1 = HannTable()[idx];
	const float w2 = 1.0f - w1;
	const float mixed = s1 * w1 + s2 * w2;

	_pitchWritePos = (_pitchWritePos + 1) & kPitchMask;
	return ClampSample(mixed);
}

float Processor::readRing(double absPos) const {
	while (absPos < 0) {
		absPos += kPitchBufSize;
	}
	const int i0 = int(absPos) & kPitchMask;
	const int i1 = (i0 + 1) & kPitchMask;
	const float frac = float(absPos - std::floor(absPos));
	return _pitchRing[i0] * (1.0f - frac) + _pitchRing[i1] * frac;
}

int16_t Processor::processRobot(int16_t sample) {
	const double mod = std::sin(_robotPhase);
	_robotPhase += 2.0 * kPi * 55.0 / kSampleRate;
	if (_robotPhase >= 2.0 * kPi) {
		_robotPhase -= 2.0 * kPi;
	}
	const float val = float(sample * (0.35 + 0.65 * mod));
	const int q = int(val) & ~0xFF;
	return ClampSample(float(q));
}

int16_t Processor::processEcho(int16_t sample) {
	const int16_t delayed = _echoBuf[_echoPos];
	const float mixed = sample + delayed * 0.45f;
	const int16_t out = ClampSample(mixed);
	_echoBuf[_echoPos] = out;
	if (++_echoPos >= kEchoDelay) {
		_echoPos = 0;
	}
	return out;
}

int16_t Processor::processTelephone(int16_t sample) {
	const float x = float(sample);
	const float hp = 0.955f * (_hpPrevOut + x - _hpPrevIn);
	_hpPrevIn = x;
	_hpPrevOut = hp;
	const float lp = _lpPrevOut + 0.30f * (hp - _lpPrevOut);
	_lpPrevOut = lp;
	const float boosted = lp * 1.6f;
	return ClampSample(float(std::tanh(boosted / 16000.0) * 24000.0));
}

} // namespace Novagram::VoiceFilter
