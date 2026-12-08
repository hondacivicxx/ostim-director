#pragma once
// Transition effects at camera cuts: fade to black or white (drawn by the overlay menu) and game blur effects (IMADs).

#include "Model.h"

namespace Transition
{
	// Called by the player every frame the strength changes. amount 0 = off.
	void Set(dir::Fx fx, double amount);
	// Call every frame: holds the blur effect at the strength the player asked for.
	void Update();
	// How strong the overlay must be, 0..1, and its colour.
	double FadeAmount();
	bool FadeWhite();
	void Reset();  // game load: drop everything
}
