/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "base/unique_qptr.h"

#include <QtCore/QString>
#include <array>
#include <cstdint>

namespace Ui {
class PopupMenu;
class RpWidget;
} // namespace Ui

namespace Novagram::VoiceFilter {

enum Mode : int {
	Normal = 0,
	Anonymous = 1,
	DirtyAnon = 2,
	Chipmunk = 3,
	Bass = 4,
	Robot = 5,
	Echo = 6,
	Telephone = 7,
	Studio = 8,
	Radio = 9,
	ModeCount = 10,
};

[[nodiscard]] int ActiveMode();
void SetActiveMode(int mode);
void ResetActiveMode();
[[nodiscard]] QString ModeName(int mode, bool ru);
[[nodiscard]] QString ShortModeName(int mode, bool ru);
void ShowPopupMenu(
	not_null<Ui::RpWidget*> parent,
	base::unique_qptr<Ui::PopupMenu> &holder,
	Fn<void(int)> onSelected = nullptr);

/**
 * 48 kHz mono 16-bit PCM voice-changer DSP processor.
 */
class Processor {
public:
	Processor();
	void reset();
	void process(int16_t *samples, int sampleCount, int mode);

private:
	struct Biquad {
		float b0 = 1.0f;
		float b1 = 0.0f;
		float b2 = 0.0f;
		float a1 = 0.0f;
		float a2 = 0.0f;
		float x1 = 0.0f;
		float x2 = 0.0f;
		float y1 = 0.0f;
		float y2 = 0.0f;

		void reset();
		void setHighPass(float freqHz, float q = 0.70710678f);
		void setLowPass(float freqHz, float q = 0.70710678f);
		void setPeaking(float freqHz, float gainDb, float q);
		float tick(float x);
	};

	static constexpr int kSampleRate = 48000;
	static constexpr int kPitchBufSize = 8192;
	static constexpr int kPitchMask = kPitchBufSize - 1;
	static constexpr int kWinLen = 1536; // 32 ms @ 48 kHz
	static constexpr int kHop = kWinLen / 2; // 16 ms @ 48 kHz
	static constexpr int kSearchRange = 288; // +/- 6 ms correlation search (down to ~83 Hz)
	static constexpr int kGrainLag = 2600; // safe margin for ratio <= 1.45
	static constexpr int kEchoDelay = 8880; // 185 ms @ 48 kHz
	static constexpr int kCombDelay = 360; // 7.5 ms metallic comb @ 48 kHz
	static constexpr int kAp1Delay = 113; // ~2.35 ms phase diffuser
	static constexpr int kAp2Delay = 179; // ~3.73 ms phase diffuser

	void configureMode(int mode);
	float applyNoiseGate(float x);
	float applyAllPass(float x, float g);
	float processWsola(float x, double ratio);
	float readRingCubic(double absPos) const;
	float readRingLinear(double absPos) const;
	void synthesizeGrain(double ratio);

	float processAnonymous(float x);
	float processDirtyAnonymous(float x);
	float processRobot(float x);
	float processEcho(float x);
	float processTelephone(float x);
	float processStudio(float x);
	float processRadio(float x);

	std::array<float, kPitchBufSize> _inRing{};
	std::array<float, kWinLen> _olaBuf{};
	std::array<float, kHop> _prevTail{};
	int _pitchWritePos = 0;
	int _olaPos = 0;
	bool _hasPrevTail = false;

	double _driftPhase1 = 0.0;
	double _driftPhase2 = 0.0;
	double _modPhase = 0.0;

	std::array<float, kEchoDelay> _echoBuf{};
	int _echoPos = 0;
	float _echoLp = 0.0f;

	std::array<float, kCombDelay> _combBuf{};
	int _combPos = 0;

	std::array<float, kAp1Delay> _ap1Buf{};
	int _ap1Pos = 0;
	std::array<float, kAp2Delay> _ap2Buf{};
	int _ap2Pos = 0;

	float _gateEnv = 0.0f;
	float _gateGain = 1.0f;

	Biquad _inHp;
	Biquad _eqLow;
	Biquad _eqMid;
	Biquad _postLp;
	int _lastMode = Normal;
};

} // namespace Novagram::VoiceFilter
