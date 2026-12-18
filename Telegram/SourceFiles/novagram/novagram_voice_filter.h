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
	ModeCount = 8,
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
	static constexpr int kSampleRate = 48000;
	static constexpr int kPitchBufSize = 4096;
	static constexpr int kPitchMask = kPitchBufSize - 1;
	static constexpr int kWinLen = 1280;
	static constexpr int kHalfWin = kWinLen / 2;
	static constexpr int kSafetyLag = 64;
	static constexpr int kEchoDelay = 8640; // 180 ms @ 48 kHz

	int16_t processAnonymous(int16_t sample);
	int16_t processDirtyAnonymous(int16_t sample);
	int16_t processPitch(int16_t sample, double ratio);
	float readRing(double absPos) const;
	int16_t processRobot(int16_t sample);
	int16_t processEcho(int16_t sample);
	int16_t processTelephone(int16_t sample);

	std::array<int16_t, kPitchBufSize> _pitchRing{};
	int _pitchWritePos = 0;
	double _phase1 = 0.0;
	double _phase2 = kHalfWin;
	double _robotPhase = 0.0;

	std::array<int16_t, kEchoDelay> _echoBuf{};
	int _echoPos = 0;

	float _hpPrevIn = 0.0f;
	float _hpPrevOut = 0.0f;
	float _lpPrevOut = 0.0f;
	float _anonHpIn = 0.0f;
	float _anonHpOut = 0.0f;
	float _anonLpOut = 0.0f;
};

} // namespace Novagram::VoiceFilter
