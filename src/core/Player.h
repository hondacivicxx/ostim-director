#pragma once
// Plays a time span of a video: parts in order, cameras, transitions, speeds.

#include "Model.h"

#include <string>

namespace dir
{
	// What the player needs from the game. The plugin implements it; the tests fake it.
	struct PlayerGame
	{
		virtual ~PlayerGame() = default;
		virtual std::string CurrentScene() = 0;
		// False if the actors in the scene cannot play this animation (wrong count or sex).
		virtual bool CanPlay(const Animation& a, std::string& why) = 0;
		virtual void WarpTo(const std::string& scene) = 0;
		virtual void SetSpeed(int speed) = 0;
		virtual void SetCamera(const Camera* cam) = 0;  // nullptr = OStim's own camera
		// A moving camera's view between cuts, every frame. No log: it would fill the log.
		virtual void MoveCamera(const Camera& view) = 0;
		// Transition effect strength, every frame it changes. amount 0 = off.
		virtual void SetFx(Fx fx, double amount) = 0;
		virtual void PlayBegin() = 0;  // auto mode off, OStim UI hidden
		virtual void PlayEnd() = 0;    // camera and OStim UI back
		virtual void Notice(const std::string& text) = 0;
		virtual void Log(const std::string& text) = 0;
	};

	class Player
	{
	public:
		// fadeIn / fadeOut: use the video's start / end fades (only for whole-video plays).
		bool Start(PlayerGame& g, const Video& v, double from, double to, const std::string& label, bool fadeIn = false, bool fadeOut = false);
		void Update(PlayerGame& g, double dt);
		void Stop(PlayerGame& g, const std::string& why);
		void TogglePause(PlayerGame& g);

		bool Active() const { return _active; }
		bool Paused() const { return _paused; }
		double Time() const { return _t; }
		double From() const { return _from; }
		double To() const { return _to; }
		const std::string& Label() const { return _label; }
		std::uint32_t VideoId() const { return _video.id; }
		// What plays now. Camera -1 = OStim's camera.
		std::string CameraName() const;
		int Speed() const { return _speed < 0 ? 0 : _speed; }
		int NSpeeds() const;
		std::string Where() const;  // "Leito Doggy 2 · Part 2"
		std::string lastStopReason;

	private:
		void Step(PlayerGame& g);
		const Part* CurPart() const;

		bool _active{ false };
		bool _paused{ false };
		double _t{ 0 }, _from{ 0 }, _to{ 0 };
		std::string _label;
		Video _video;  // a copy: edits are blocked while it plays
		Spans _spans;
		long _ai{ -1 }, _pi{ -1 };
		long _skippedAi{ -1 };
		int _cam{ -2 };
		int _speed{ -1 };
		FxNow _fx;
		bool _fadeIn{ false }, _fadeOut{ false };
		bool _clampLogged{ false };
	};
}
