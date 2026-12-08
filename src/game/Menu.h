#pragma once
// The Director overlay menu: always open, draws the Director window and the strip with Scaleform,
// and runs Director each frame.

namespace Menu
{
	constexpr std::string_view kName = "OStimDirectorMenu";
	void Register();         // at data loaded
	void Show();             // after a game load
	void EnsureShown(const char* why);  // opens the overlay again if something closed it
	void LoadVideos();       // once, after the first game load
	void OnPreLoad();        // a load is starting: stop a preview without touching the camera
}
