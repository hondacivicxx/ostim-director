#pragma once

#include "Director.h"

namespace Settings
{
	struct Binding
	{
		dir::Cmd cmd;
		std::vector<std::uint32_t> pad;   // pad button masks
		std::vector<std::uint32_t> keys;  // DirectInput scan codes
	};

	void Load();
	bool Enabled();
	bool LogInput();
	const std::vector<Binding>& Bindings();
	const std::vector<std::uint32_t>& PadBlocked();  // nobody gets these while Director owns the pad
	const std::vector<std::uint32_t>& ShiftKeys();
	const std::vector<std::uint32_t>& CtrlKeys();
	const std::vector<std::uint32_t>& UndoKeys();   // with Ctrl
	const std::vector<std::uint32_t>& RedoKeys();   // with Ctrl
	const std::vector<std::uint32_t>& RedoHold();   // pad: held, the Undo button does Redo; its own command waits for release
	std::string_view PadName(std::uint32_t mask);
	std::string CloseKeyName();
	bool PadHints();
	double Scale();
	std::string Font();
	int DepthPriority();
	double RepeatDelay();
	double RepeatRate();
	double CharWidth();
	bool ScaleWithActor();
}
