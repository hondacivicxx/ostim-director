#pragma once
// The vanilla free camera: read the view, set a view (hard cut), give the camera back.
// Camera values are stored in actor 0's frame (its position and heading).

#include "Model.h"

namespace CameraTool
{
	// The free-cam view relative to actor 0. Turns free cam on (and returns empty) if it is off.
	std::optional<dir::Camera> Capture(std::string& why);
	// The player's first-person look (Improved Camera). Turns free cam off (and returns empty) if it is on.
	std::optional<dir::Camera> CaptureFirstPerson(std::string& why);
	// Hard cut to this view. Turns free cam on if needed (the view lands one or two frames later).
	void Apply(const dir::Camera& c);
	// A moving camera's view, every frame: like Apply, without log lines.
	void Move(const dir::Camera& c);
	// Gives the camera back to OStim: free cam off if Director turned it on, FOV back.
	void Release();
	// Call every frame: finishes a cut that waits for free cam to turn on.
	void Update();
	void Reset();
}
