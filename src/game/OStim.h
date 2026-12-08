#pragma once
// Talks to OStim: scene events, Papyrus calls on the player thread, OStim's key globals, its menus.

namespace OStim
{
	bool Init();            // after data is loaded
	void RegisterEvents();
	void Reset();           // on game load

	bool PlayerInScene();
	bool TakeSceneEnded();  // true once after ostim_end
	bool TakeSceneChanged();  // true once after ostim_scenechanged
	std::string CurrentScene();
	void SetCurrentScene(const std::string& id);
	void Refresh();         // asks OStim for the thread id, scene and actors

	// Actors of the player thread, actor 0 first. Empty until OStim answered.
	std::vector<RE::ActorHandle> Actors();

	void WarpTo(const std::string& scene);
	void SetSpeed(int speed);
	void StopAutoMode();
	void Notify(const std::string& text);

	// OStim's own key codes (keyboard), except free cam and hide UI: blocked while Director owns the keys.
	std::vector<std::uint32_t> KeyboardKeysToBlock();

	// OStim's menus: hidden during a preview, dimmed while Director is open.
	void HideMenus(bool hide);
	void DimSceneMenu(bool dim);

}
