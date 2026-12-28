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

const std::array<float, 2048> &HannTable() {
	static const std::array<float, 2048> table = [] {
		std::array<float, 2048> arr{};
		for (int i = 0; i < 2048; ++i) {
			arr[i] = float(0.5 * (1.0 - std::cos(2.0 * kPi * i / 2048.0)));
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

[[nodiscard]] float SoftLimit(float x, float drive, float ceiling) {
	return float(std::tanh(double(x) / double(drive)) * double(ceiling));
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
	case Studio: return ru ? u"Студийный"_q : u"Studio"_q;
	case Radio: return ru ? u"Радио"_q : u"Radio"_q;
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
	case Studio: return ru ? u"Студия"_q : u"Studio"_q;
	case Radio: return ru ? u"Радио"_q : u"Radio"_q;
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
	_modPhase = 0.0;
	_echoBuf.fill(0.0f);
	_echoPos = 0;
	_echoLp = 0.0f;
	_combBuf.fill(0.0f);
	_combPos = 0;
	_hpPrevIn = 0.0f;
	_hpPrevOut = 0.0f;
	_lpPrevOut = 0.0f;
	_postLpOut = 0.0f;
	_lastMode = Normal;
}

float Processor::applyHp(float x, float coeff, float &prevIn, float &prevOut) const {
	const float hp = coeff * (prevOut + x - prevIn);
	prevIn = x;
	prevOut = hp;
	return hp;
}

void Processor::process(int16_t *samples, int sampleCount, int mode) {
	if (!samples || sampleCount <= 0 || mode == Normal) {
		return;
	}
	mode = ClampMode(mode);
	if (mode != _lastMode) {
		reset();
		_lastMode = mode;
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
			out = processPitch(
				ClampSample(applyHp(float(s), 0.984f, _hpPrevIn, _hpPrevOut)),
				1.42);
			break;
		case Bass: {
			const float pitched = float(processPitch(s, 0.74));
			_postLpOut += 0.51f * (pitched - _postLpOut);
			out = ClampSample(SoftLimit(_postLpOut * 1.12f, 24000.0f, 29000.0f));
			break;
		}
		case Robot:
			out = processRobot(s);
			break;
		case Echo:
			out = processEcho(s);
			break;
		case Telephone:
			out = processTelephone(s);
			break;
		case Studio:
			out = processStudio(s);
			break;
		case Radio:
			out = processRadio(s);
			break;
		default:
			break;
		}
		samples[i] = out;
	}
}

int16_t Processor::processAnonymous(int16_t sample) {
	// High-pass before pitch shift, low-pass after so intelligibility stays high (~4.6 kHz).
	const float hp = applyHp(float(sample), 0.988f, _hpPrevIn, _hpPrevOut);
	const float pitched = float(processPitch(ClampSample(hp), 0.69));
	_postLpOut += 0.45f * (pitched - _postLpOut);
	return ClampSample(SoftLimit(_postLpOut * 1.18f, 24000.0f, 29000.0f));
}

int16_t Processor::processDirtyAnonymous(int16_t sample) {
	const float hp = applyHp(float(sample), 0.986f, _hpPrevIn, _hpPrevOut);
	const float pitched = float(processPitch(ClampSample(hp), 0.63));
	const double growl = 0.84 + 0.16 * std::sin(_modPhase);
	_modPhase += 2.0 * kPi * 31.0 / kSampleRate;
	if (_modPhase >= 2.0 * kPi) {
		_modPhase -= 2.0 * kPi;
	}
	const float driven = SoftLimit(float(pitched * growl * 1.25), 13500.0f, 25500.0f);
	_postLpOut += 0.41f * (driven - _postLpOut);
	return ClampSample(_postLpOut);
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
	// Clean 110 Hz ring modulation + 7.5 ms metallic comb + symmetric quantization.
	const double mod = std::sin(_modPhase);
	_modPhase += 2.0 * kPi * 110.0 / kSampleRate;
	if (_modPhase >= 2.0 * kPi) {
		_modPhase -= 2.0 * kPi;
	}
	const float ring = float(sample * (0.25 + 0.75 * mod));
	const float delayed = _combBuf[_combPos];
	const float comb = SoftLimit(ring + delayed * 0.42f, 24000.0f, 30000.0f);
	_combBuf[_combPos] = comb;
	if (++_combPos >= kCombDelay) {
		_combPos = 0;
	}
	const float quantized = std::round(comb / 128.0f) * 128.0f;
	return ClampSample(quantized);
}

int16_t Processor::processEcho(int16_t sample) {
	// Damped feedback (~3.4 kHz LPF) keeps repeats warm and prevents harsh clipping.
	const float delayed = _echoBuf[_echoPos];
	_echoLp += 0.36f * (delayed - _echoLp);
	const float out = SoftLimit(float(sample) + _echoLp * 0.46f, 28000.0f, 31500.0f);
	_echoBuf[_echoPos] = SoftLimit(float(sample) + _echoLp * 0.42f, 26000.0f, 30000.0f);
	if (++_echoPos >= kEchoDelay) {
		_echoPos = 0;
	}
	return ClampSample(out);
}

int16_t Processor::processTelephone(int16_t sample) {
	// ~340 Hz .. ~3.2 kHz bandpass with gentle saturation.
	const float hp = applyHp(float(sample), 0.955f, _hpPrevIn, _hpPrevOut);
	_lpPrevOut += 0.34f * (hp - _lpPrevOut);
	return ClampSample(SoftLimit(_lpPrevOut * 1.45f, 17000.0f, 25000.0f));
}

int16_t Processor::processStudio(int16_t sample) {
	// Gentle 85 Hz rumble cut, subtle upper-mid presence, and soft loudness leveling.
	const float hp = applyHp(float(sample), 0.989f, _hpPrevIn, _hpPrevOut);
	_lpPrevOut += 0.21f * (hp - _lpPrevOut);
	const float presence = hp + 0.18f * (hp - _lpPrevOut);
	return ClampSample(SoftLimit(presence * 1.15f, 20000.0f, 28000.0f));
}

int16_t Processor::processRadio(int16_t sample) {
	// Tight ~480 Hz .. ~2.65 kHz walkie-talkie bandpass with crisp compression.
	const float hp = applyHp(float(sample), 0.939f, _hpPrevIn, _hpPrevOut);
	_lpPrevOut += 0.29f * (hp - _lpPrevOut);
	const float driven = SoftLimit(_lpPrevOut * 1.9f, 14000.0f, 24000.0f);
	_postLpOut += 0.38f * (driven - _postLpOut);
	return ClampSample(_postLpOut);
}

} // namespace Novagram::VoiceFilter
