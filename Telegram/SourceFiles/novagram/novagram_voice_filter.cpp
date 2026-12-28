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
constexpr int kRate = 48000;
constexpr int kWin = 1536;

std::atomic<int> gActiveMode{-1};

const std::array<float, kWin> &HannTable() {
	static const std::array<float, kWin> table = [] {
		std::array<float, kWin> arr{};
		for (int i = 0; i < kWin; ++i) {
			arr[i] = float(0.5 * (1.0 - std::cos(2.0 * kPi * i / kWin)));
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
	return int16_t(std::lround(v));
}

// Unity small-signal gain limiter: never boosts quiet background noise.
[[nodiscard]] float SoftLimitUnity(float x, float ceiling) {
	return float(std::tanh(double(x) / double(ceiling)) * double(ceiling));
}

} // namespace

void Processor::Biquad::reset() {
	x1 = x2 = y1 = y2 = 0.0f;
}

void Processor::Biquad::setHighPass(float freqHz, float q) {
	const double w0 = 2.0 * kPi * double(freqHz) / kRate;
	const double cosw = std::cos(w0);
	const double sinw = std::sin(w0);
	const double alpha = sinw / (2.0 * double(q));
	const double a0 = 1.0 + alpha;
	b0 = float(((1.0 + cosw) * 0.5) / a0);
	b1 = float((-(1.0 + cosw)) / a0);
	b2 = b0;
	a1 = float((-2.0 * cosw) / a0);
	a2 = float((1.0 - alpha) / a0);
}

void Processor::Biquad::setLowPass(float freqHz, float q) {
	const double w0 = 2.0 * kPi * double(freqHz) / kRate;
	const double cosw = std::cos(w0);
	const double sinw = std::sin(w0);
	const double alpha = sinw / (2.0 * double(q));
	const double a0 = 1.0 + alpha;
	b0 = float(((1.0 - cosw) * 0.5) / a0);
	b1 = float((1.0 - cosw) / a0);
	b2 = b0;
	a1 = float((-2.0 * cosw) / a0);
	a2 = float((1.0 - alpha) / a0);
}

void Processor::Biquad::setPeaking(float freqHz, float gainDb, float q) {
	const double A = std::pow(10.0, double(gainDb) / 40.0);
	const double w0 = 2.0 * kPi * double(freqHz) / kRate;
	const double cosw = std::cos(w0);
	const double sinw = std::sin(w0);
	const double alpha = sinw / (2.0 * double(q));
	const double a0 = 1.0 + alpha / A;
	b0 = float((1.0 + alpha * A) / a0);
	b1 = float((-2.0 * cosw) / a0);
	b2 = float((1.0 - alpha * A) / a0);
	a1 = float((-2.0 * cosw) / a0);
	a2 = float((1.0 - alpha / A) / a0);
}

float Processor::Biquad::tick(float x) {
	const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
	x2 = x1;
	x1 = x;
	y2 = y1;
	y1 = y;
	return y;
}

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
	_inRing.fill(0.0f);
	_olaBuf.fill(0.0f);
	_prevTail.fill(0.0f);
	_pitchWritePos = 0;
	_olaPos = 0;
	_hasPrevTail = false;
	_driftPhase1 = 0.0;
	_driftPhase2 = 0.0;
	_modPhase = 0.0;
	_echoBuf.fill(0.0f);
	_echoPos = 0;
	_echoLp = 0.0f;
	_combBuf.fill(0.0f);
	_combPos = 0;
	_ap1Buf.fill(0.0f);
	_ap1Pos = 0;
	_ap2Buf.fill(0.0f);
	_ap2Pos = 0;
	_gateEnv = 0.0f;
	_gateGain = 0.08f;
	_inHp.reset();
	_eqLow.reset();
	_eqMid.reset();
	_postLp.reset();
	_lastMode = Normal;
}

void Processor::configureMode(int mode) {
	switch (mode) {
	case Anonymous:
		_inHp.setHighPass(110.0f);
		_eqLow.setPeaking(250.0f, 3.0f, 0.9f);
		_eqMid.setPeaking(1650.0f, -4.0f, 1.1f);
		_postLp.setLowPass(4800.0f);
		break;
	case DirtyAnon:
		_inHp.setHighPass(125.0f);
		_eqLow.setPeaking(230.0f, 4.0f, 0.85f);
		_eqMid.setPeaking(1550.0f, -5.0f, 1.0f);
		_postLp.setLowPass(3900.0f);
		break;
	case Chipmunk:
		_inHp.setHighPass(130.0f);
		_postLp.setLowPass(6800.0f);
		break;
	case Bass:
		_inHp.setHighPass(80.0f);
		_eqLow.setPeaking(180.0f, 2.5f, 0.9f);
		_postLp.setLowPass(4500.0f);
		break;
	case Robot:
		_inHp.setHighPass(110.0f);
		_postLp.setLowPass(4600.0f);
		break;
	case Echo:
		_inHp.setHighPass(90.0f);
		break;
	case Telephone:
		_inHp.setHighPass(340.0f);
		_postLp.setLowPass(3200.0f);
		break;
	case Studio:
		_inHp.setHighPass(85.0f);
		_eqLow.setPeaking(190.0f, 1.8f, 0.9f);
		_eqMid.setPeaking(3000.0f, 1.4f, 1.0f);
		_postLp.setLowPass(7500.0f);
		break;
	case Radio:
		_inHp.setHighPass(460.0f);
		_postLp.setLowPass(2650.0f);
		break;
	default:
		break;
	}
}

// Smooth downward expander: suppresses room hiss/hum below ~-42 dBFS without clipping words.
float Processor::applyNoiseGate(float x) {
	const float mag = std::fabs(x);
	const float envCoeff = (mag > _gateEnv) ? 0.008f : 0.00018f;
	_gateEnv += envCoeff * (mag - _gateEnv);

	constexpr float kOpen = 620.0f;  // ~ -34 dBFS: full level
	constexpr float kThresh = 260.0f; // ~ -42 dBFS: starts attenuating
	constexpr float kFloor = 0.06f;  // ~ -24 dB quiet attenuation
	float target = 1.0f;
	if (_gateEnv < kOpen) {
		if (_gateEnv <= kThresh * 0.25f) {
			target = kFloor;
		} else {
			const float t = std::clamp((_gateEnv - kThresh * 0.25f) / (kOpen - kThresh * 0.25f), 0.0f, 1.0f);
			target = kFloor + (1.0f - kFloor) * (t * t);
		}
	}
	const float gainCoeff = (target > _gateGain) ? 0.006f : 0.00035f;
	_gateGain += gainCoeff * (target - _gateGain);
	return x * _gateGain;
}

// Two cascaded Schroeder all-pass stages: flat magnitude (no hiss/echo), scrambles phase fingerprint.
float Processor::applyAllPass(float x, float g) {
	const float d1 = _ap1Buf[_ap1Pos];
	const float v1 = x + g * d1;
	_ap1Buf[_ap1Pos] = v1;
	if (++_ap1Pos >= kAp1Delay) _ap1Pos = 0;
	const float y1 = d1 - g * v1;

	const float d2 = _ap2Buf[_ap2Pos];
	const float v2 = y1 + g * d2;
	_ap2Buf[_ap2Pos] = v2;
	if (++_ap2Pos >= kAp2Delay) _ap2Pos = 0;
	return d2 - g * v2;
}

float Processor::readRingLinear(double absPos) const {
	while (absPos < 0.0) absPos += kPitchBufSize;
	const int i0 = int(absPos) & kPitchMask;
	const int i1 = (i0 + 1) & kPitchMask;
	const float frac = float(absPos - std::floor(absPos));
	return _inRing[i0] * (1.0f - frac) + _inRing[i1] * frac;
}

// Catmull-Rom 4-point cubic interpolation avoids resampling hiss/aliasing on pitch shifts.
float Processor::readRingCubic(double absPos) const {
	while (absPos < 0.0) absPos += kPitchBufSize;
	const int i1 = int(absPos) & kPitchMask;
	const int i0 = (i1 - 1) & kPitchMask;
	const int i2 = (i1 + 1) & kPitchMask;
	const int i3 = (i1 + 2) & kPitchMask;
	const float t = float(absPos - std::floor(absPos));
	const float y0 = _inRing[i0];
	const float y1 = _inRing[i1];
	const float y2 = _inRing[i2];
	const float y3 = _inRing[i3];
	const float c1 = 0.5f * (y2 - y0);
	const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
	const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
	return ((c3 * t + c2) * t + c1) * t + y1;
}

void Processor::synthesizeGrain(double ratio) {
	const double nomStart = double(_pitchWritePos - kGrainLag);
	int bestOffset = 0;

	if (_hasPrevTail) {
		float prevEnergy = 0.0f;
		for (int k = 0; k < kHop; k += 16) {
			const float p = _prevTail[k];
			prevEnergy += p * p;
		}
		// Only search when there is meaningful speech energy (avoids jumping on silence).
		if (prevEnergy > 1.0e5f) {
			float bestScore = -1.0f;
			auto evalOffset = [&](int offset) {
				const double base = nomStart + offset;
				float dot = 0.0f;
				float candEnergy = 0.0f;
				for (int k = 0; k < kHop; k += 16) {
					const float p = _prevTail[k];
					const float c = readRingLinear(base + k * ratio);
					dot += p * c;
					candEnergy += c * c;
				}
				const float denom = std::sqrt(prevEnergy * candEnergy) + 1.0e-3f;
				const float penalty = 1.0f - 0.00018f * float(std::abs(offset));
				return (dot / denom) * penalty;
			};
			for (int off = -kSearchRange; off <= kSearchRange; off += 4) {
				const float score = evalOffset(off);
				if (score > bestScore) {
					bestScore = score;
					bestOffset = off;
				}
			}
			const int coarse = bestOffset;
			for (int off = std::max(-kSearchRange, coarse - 3);
				off <= std::min(kSearchRange, coarse + 3);
				++off) {
				if (off == coarse) continue;
				const float score = evalOffset(off);
				if (score > bestScore) {
					bestScore = score;
					bestOffset = off;
				}
			}
		}
	}

	const double start = nomStart + bestOffset;
	const auto &hann = HannTable();
	for (int k = 0; k < kWinLen; ++k) {
		const float s = readRingCubic(start + k * ratio);
		_olaBuf[k] += s * hann[k];
		if (k >= kHop) {
			_prevTail[k - kHop] = s;
		}
	}
	_hasPrevTail = true;
}

float Processor::processWsola(float x, double ratio) {
	_inRing[_pitchWritePos] = x;
	_pitchWritePos = (_pitchWritePos + 1) & kPitchMask;

	if (_olaPos == 0) {
		synthesizeGrain(ratio);
	}
	const float out = _olaBuf[_olaPos];
	_olaPos++;
	if (_olaPos >= kHop) {
		std::copy(_olaBuf.begin() + kHop, _olaBuf.end(), _olaBuf.begin());
		std::fill(_olaBuf.begin() + kHop, _olaBuf.end(), 0.0f);
		_olaPos = 0;
	}
	return out;
}

void Processor::process(int16_t *samples, int sampleCount, int mode) {
	if (!samples || sampleCount <= 0 || mode == Normal) {
		return;
	}
	mode = ClampMode(mode);
	if (mode != _lastMode) {
		reset();
		configureMode(mode);
		_lastMode = mode;
	}
	for (int i = 0; i < sampleCount; ++i) {
		const float s = float(samples[i]);
		float out = s;
		switch (mode) {
		case Anonymous:
			out = processAnonymous(s);
			break;
		case DirtyAnon:
			out = processDirtyAnonymous(s);
			break;
		case Chipmunk: {
			const float clean = applyNoiseGate(_inHp.tick(s));
			const float shifted = processWsola(clean, 1.38);
			out = SoftLimitUnity(_postLp.tick(shifted), 26000.0f);
			break;
		}
		case Bass: {
			const float clean = applyNoiseGate(_inHp.tick(s));
			const float shifted = processWsola(clean, 0.76);
			out = SoftLimitUnity(_postLp.tick(_eqLow.tick(shifted)), 26000.0f);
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
		samples[i] = ClampSample(out);
	}
}

float Processor::processAnonymous(float x) {
	// Clean non-invertible anonymization: HPF + noise gate -> WSOLA pitch shift with slow
	// dual-sine drift -> formant-warping EQ -> 2-pole LPF -> flat Schroeder phase diffusion.
	const float clean = applyNoiseGate(_inHp.tick(x));
	const double drift = 0.022 * std::sin(_driftPhase1) + 0.013 * std::sin(_driftPhase2);
	_driftPhase1 += 2.0 * kPi * 0.55 / kSampleRate;
	_driftPhase2 += 2.0 * kPi * 1.31 / kSampleRate;
	if (_driftPhase1 >= 2.0 * kPi) _driftPhase1 -= 2.0 * kPi;
	if (_driftPhase2 >= 2.0 * kPi) _driftPhase2 -= 2.0 * kPi;

	const float shifted = processWsola(clean, 0.74 + drift);
	const float shaped = _postLp.tick(_eqMid.tick(_eqLow.tick(shifted)));
	const float diffused = applyAllPass(shaped, 0.35f);
	return SoftLimitUnity(diffused, 25000.0f);
}

float Processor::processDirtyAnonymous(float x) {
	// Deep heavy anonymization without hiss/crackle: stronger pitch drop + drift + formant warp.
	const float clean = applyNoiseGate(_inHp.tick(x));
	const double drift = 0.032 * std::sin(_driftPhase1) + 0.018 * std::sin(_driftPhase2);
	_driftPhase1 += 2.0 * kPi * 0.73 / kSampleRate;
	_driftPhase2 += 2.0 * kPi * 1.79 / kSampleRate;
	if (_driftPhase1 >= 2.0 * kPi) _driftPhase1 -= 2.0 * kPi;
	if (_driftPhase2 >= 2.0 * kPi) _driftPhase2 -= 2.0 * kPi;

	const float shifted = processWsola(clean, 0.66 + drift);
	const float shaped = _postLp.tick(_eqMid.tick(_eqLow.tick(shifted)));
	const float diffused = applyAllPass(shaped, 0.45f);
	return SoftLimitUnity(diffused, 22000.0f);
}

float Processor::processRobot(float x) {
	const float clean = applyNoiseGate(_inHp.tick(x));
	const double mod = std::sin(_modPhase);
	_modPhase += 2.0 * kPi * 110.0 / kSampleRate;
	if (_modPhase >= 2.0 * kPi) _modPhase -= 2.0 * kPi;
	const float ring = float(clean * (0.28 + 0.72 * mod));
	const float delayed = _combBuf[_combPos];
	const float comb = SoftLimitUnity(ring + delayed * 0.42f, 26000.0f);
	_combBuf[_combPos] = comb;
	if (++_combPos >= kCombDelay) _combPos = 0;
	return _postLp.tick(comb * 1.35f);
}

float Processor::processEcho(float x) {
	const float clean = applyNoiseGate(_inHp.tick(x));
	const float delayed = _echoBuf[_echoPos];
	_echoLp += 0.34f * (delayed - _echoLp);
	const float out = SoftLimitUnity(clean + _echoLp * 0.46f, 29000.0f);
	_echoBuf[_echoPos] = SoftLimitUnity(clean + _echoLp * 0.40f, 27000.0f);
	if (++_echoPos >= kEchoDelay) _echoPos = 0;
	return out;
}

float Processor::processTelephone(float x) {
	const float clean = applyNoiseGate(_inHp.tick(x));
	return SoftLimitUnity(_postLp.tick(clean) * 1.5f, 23000.0f);
}

float Processor::processStudio(float x) {
	const float clean = applyNoiseGate(_inHp.tick(x));
	const float shaped = _postLp.tick(_eqMid.tick(_eqLow.tick(clean)));
	return SoftLimitUnity(shaped, 26000.0f);
}

float Processor::processRadio(float x) {
	const float clean = applyNoiseGate(_inHp.tick(x));
	return SoftLimitUnity(_postLp.tick(clean) * 1.8f, 21000.0f);
}

} // namespace Novagram::VoiceFilter
