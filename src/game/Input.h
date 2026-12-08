#pragma once
// The input hook. Director's hook wraps OStim Pad's (it is installed after it), so Director sees each
// press first: while Director owns the pad, its buttons never reach OStim Pad, OStim or the game.

#include "Director.h"

namespace Input
{
	bool Install();
	void Reset();
	// Commands read by the menu each frame (main thread).
	std::vector<dir::Cmd> TakeCommands();
	// Set by the menu each frame: Director owns the pad and the Director keys.
	void SetOwned(bool owned);
	// Set by the menu each frame: the Rename page is open, so letter keys type text instead of moving the game.
	void SetTextMode(bool on);
	// Typed text since the last call ('\b' = Backspace, '\n' = Enter).
	std::string TakeText();
}
