#include "Player.h"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace dir
{
	namespace
	{
		std::string Lower(std::string s)
		{
			for (auto& c : s) {
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			}
			return s;
		}

		std::string T(double t)
		{
			char b[32];
			std::snprintf(b, sizeof b, "%.2f", t);
			return b;
		}
	}

	bool Player::Start(PlayerGame& g, const Video& v, double from, double to, const std::string& label, bool fadeIn, bool fadeOut)
	{
		if (_active) {
			Stop(g, "restart");
		}
		if (to <= from + 1e-6) {
			g.Notice("Nothing to play.");
			g.Log("play: nothing to play in " + T(from) + ".." + T(to));
			return false;
		}
		_video = v;
		_spans = MakeSpans(_video);
		_from = from;
		_to = to;
		_t = from;
		_label = label;
		_active = true;
		_paused = false;
		_ai = _pi = -1;
		_skippedAi = -1;
		_cam = -2;
		_speed = -1;
		_fx = {};
		_fadeIn = fadeIn && v.fadeIn.seconds > 0;
		_fadeOut = fadeOut && v.fadeOut.seconds > 0;
		lastStopReason.clear();
		g.Log("play: start \"" + label + "\" video \"" + v.name + "\" " + T(from) + " s to " + T(to) + " s" +
			  (_fadeIn ? ", fade in " + T(v.fadeIn.seconds) + " s" : "") + (_fadeOut ? ", fade out " + T(v.fadeOut.seconds) + " s" : ""));
		g.PlayBegin();
		Step(g);
		return _active;
	}

	void Player::Stop(PlayerGame& g, const std::string& why)
	{
		if (!_active) {
			return;
		}
		_active = false;
		lastStopReason = why;
		g.Log("play: stop at " + T(_t) + " s (" + why + ")");
		if (_fx.amount > 0) {
			_fx = {};
			g.SetFx(Fx::Cut, 0);
		}
		g.SetCamera(nullptr);
		g.PlayEnd();
	}

	void Player::TogglePause(PlayerGame& g)
	{
		if (!_active) {
			return;
		}
		_paused = !_paused;
		g.Log(std::string("play: ") + (_paused ? "paused" : "resumed") + " at " + T(_t) + " s");
	}

	void Player::Update(PlayerGame& g, double dt)
	{
		if (!_active) {
			return;
		}
		if (!_paused) {
			_t += dt;
		}
		Step(g);
	}

	const Part* Player::CurPart() const
	{
		if (_ai < 0 || _pi < 0) {
			return nullptr;
		}
		return &_video.animations[static_cast<std::size_t>(_ai)].parts[static_cast<std::size_t>(_pi)];
	}

	int Player::NSpeeds() const
	{
		const auto* p = CurPart();
		return p ? p->nSpeeds : 1;
	}

	std::string Player::CameraName() const
	{
		return _cam >= 0 ? "camera " + std::to_string(_cam + 1) : "OStim camera";
	}

	std::string Player::Where() const
	{
		if (_ai < 0 || _pi < 0) {
			return "";
		}
		const auto& a = _video.animations[static_cast<std::size_t>(_ai)];
		return a.name + " \xC2\xB7 " + PartName(a, static_cast<std::size_t>(_pi));
	}

	void Player::Step(PlayerGame& g)
	{
		for (int guard = 0; guard < 256; ++guard) {
			if (_t >= _to - 1e-9) {
				Stop(g, "done");
				return;
			}
			const Seg* seg = nullptr;
			for (const auto& s : _spans.list) {
				if (_t >= s.start - 1e-9 && _t < s.end - 1e-9) {
					seg = &s;
					break;
				}
			}
			if (!seg) {
				Stop(g, "no part at " + T(_t) + " s");
				return;
			}
			const auto& anim = _video.animations[seg->ai];
			const auto& part = anim.parts[seg->pi];

			// A new animation: can the actors play it?
			if (static_cast<long>(seg->ai) != _ai && static_cast<long>(seg->ai) != _skippedAi) {
				std::string why;
				if (!g.CanPlay(anim, why)) {
					g.Notice("Skipped " + anim.name + ": " + why);
					g.Log("play: skip animation \"" + anim.name + "\": " + why);
					_skippedAi = static_cast<long>(seg->ai);
					_t = _spans.anims[seg->ai].second;
					continue;
				}
			}
			if (static_cast<long>(seg->ai) == _skippedAi) {
				_t = _spans.anims[seg->ai].second;
				continue;
			}

			// A new part: go to its scene.
			if (static_cast<long>(seg->ai) != _ai || static_cast<long>(seg->pi) != _pi) {
				_ai = static_cast<long>(seg->ai);
				_pi = static_cast<long>(seg->pi);
				_cam = -2;
				_speed = -1;
				_clampLogged = false;
				g.Log("play: part start " + anim.name + " / " + PartName(anim, seg->pi) + " scene " + part.scene + " at " + T(_t) +
					  " s (part " + T(seg->start) + ".." + T(seg->end) + ")");
				const auto cur = g.CurrentScene();
				if (Lower(cur) != Lower(part.scene)) {
					g.Log("play: warp " + cur + " -> " + part.scene);
					g.WarpTo(part.scene);
				} else {
					g.Log("play: already in " + part.scene + ", no warp");
				}
			}

			const double local = _t - seg->start;
			int cam = -1;
			const auto cuts = CutTimes(part);
			for (std::size_t i = 0; i < cuts.size(); ++i) {
				if (local >= cuts[i] - 1e-9) {
					cam = static_cast<int>(i);
				}
			}
			// where a moving camera is now: 0 at its cut, 1 at its end
			auto camFrac = [&](int i) {
				const auto& c = part.cameras[static_cast<std::size_t>(i)];
				return c.seconds > 1e-6 ? (local - cuts[static_cast<std::size_t>(i)]) / c.seconds : 0.0;
			};
			if (cam != _cam) {
				_cam = cam;
				if (cam >= 0) {
					const auto& c = part.cameras[static_cast<std::size_t>(cam)];
					char b[224];
					if (c.firstPerson) {
						std::snprintf(b, sizeof b, "play: cut to Camera %d at %.2f s into the part (first person, look %.0f pitch %.0f fov %.0f, transition %s)", cam + 1,
							local, c.yaw, c.pitch, c.fov, FxKey(c.fx));
					} else {
						std::snprintf(b, sizeof b, "play: cut to Camera %d at %.2f s into the part (pos %.0f %.0f %.0f yaw %.0f pitch %.0f fov %.0f, transition %s)", cam + 1,
							local, c.pos[0], c.pos[1], c.pos[2], c.yaw, c.pitch, c.fov, FxKey(c.fx));
					}
					g.Log(b);
					if (c.moving) {
						if (c.firstPerson) {
							std::snprintf(b, sizeof b, "play: Camera %d moves (%s) to look %.0f pitch %.0f fov %.0f", cam + 1, c.smooth ? "smooth" : "steady", c.endYaw,
								c.endPitch, c.endFov);
						} else {
							std::snprintf(b, sizeof b, "play: Camera %d moves (%s) to pos %.0f %.0f %.0f yaw %.0f pitch %.0f fov %.0f", cam + 1, c.smooth ? "smooth" : "steady",
								c.endPos[0], c.endPos[1], c.endPos[2], c.endYaw, c.endPitch, c.endFov);
						}
						g.Log(b);
						const auto view = CamAt(c, camFrac(cam));
						g.SetCamera(&view);
					} else {
						g.SetCamera(&c);
					}
				} else {
					g.Log("play: OStim camera (part has no cameras)");
					g.SetCamera(nullptr);
				}
			} else if (cam >= 0 && part.cameras[static_cast<std::size_t>(cam)].moving) {
				g.MoveCamera(CamAt(part.cameras[static_cast<std::size_t>(cam)], camFrac(cam)));
			}

			auto fx = FxAt(_video, _spans, _t);
			if (_fadeIn || _fadeOut) {
				const auto edge = EdgeFxAt(_video, _from, _to, _t, _fadeIn, _fadeOut);
				if (edge.amount > fx.amount) {
					fx = edge;
				}
			}
			if (fx.fx != _fx.fx || std::abs(fx.amount - _fx.amount) > 1e-4) {
				if (_fx.amount <= 0 && fx.amount > 0) {
					g.Log(std::string("play: transition ") + FxKey(fx.fx) + " starts at " + T(_t) + " s");
				}
				_fx = fx;
				g.SetFx(fx.fx, fx.amount);
			}

			int want = part.speed;
			for (const auto& ch : part.changes) {
				if (ch.at <= local + 1e-9) {
					want = ch.speed;
				}
			}
			const int speed = SpeedAt(part, local);
			if (want != speed && !_clampLogged) {
				_clampLogged = true;
				g.Log("play: speed " + std::to_string(want + 1) + " is above this part's top speed " + std::to_string(part.nSpeeds) + ", clamped");
			}
			if (speed != _speed) {
				_speed = speed;
				g.Log("play: speed " + std::to_string(speed + 1) + " of " + std::to_string(part.nSpeeds) + " at " + T(local) + " s into the part");
				g.SetSpeed(speed);
			}
			return;
		}
		Stop(g, "too many skips");
	}
}
