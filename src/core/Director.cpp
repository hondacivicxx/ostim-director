#include "Director.h"
#include "VideoIO.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace dir
{
	namespace
	{
		constexpr const char* kDot = " \xC2\xB7 ";  // " · "

		std::string SpeedName(int n, const Part& p) { return std::to_string(n + 1) + " of " + std::to_string(p.nSpeeds); }

		std::string Num0(double x)
		{
			char b[32];
			std::snprintf(b, sizeof b, "%.0f", x);
			return b;
		}

		// Everything Undo must see change: the videos with their ids, not the file names (saving sets those).
		std::string Sig(const std::vector<Video>& vs)
		{
			std::string s;
			for (const auto& v : vs) {
				s += std::to_string(v.id);
				s += '\n';
				s += ToJson(v);
				s += '\n';
			}
			return s;
		}

		// The on-screen keyboard on the Rename page: four rows of keys, then a row of commands.
		constexpr std::array<const char*, 4> kKeyRows{ "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_'!" };
		constexpr std::array<const char*, 6> kKeyCmds{ "Space", "Delete", "Caps", "Clear", "Cancel", "Done" };
		char KeyChar(char c, bool caps) { return caps ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c; }

		std::string Replace(std::string s, const std::string& from, const std::string& to)
		{
			for (std::size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) {
				s.replace(at, from.size(), to);
			}
			return s;
		}
	}

	const char* CmdName(Cmd c)
	{
		switch (c) {
		case Cmd::Up: return "Up";
		case Cmd::Down: return "Down";
		case Cmd::Left: return "Left";
		case Cmd::Right: return "Right";
		case Cmd::AltLeft: return "AltLeft";
		case Cmd::AltRight: return "AltRight";
		case Cmd::Accept: return "Accept";
		case Cmd::Back: return "Back";
		case Cmd::PrevPage: return "PrevPage";
		case Cmd::NextPage: return "NextPage";
		case Cmd::Play: return "Play";
		case Cmd::Strip: return "Strip";
		case Cmd::Close: return "Close";
		case Cmd::Delete: return "Delete";
		case Cmd::Undo: return "Undo";
		case Cmd::Redo: return "Redo";
		}
		return "?";
	}

	// ---------- lookups ----------

	void Director::SetVideos(std::vector<Video> v)
	{
		_videos = std::move(v);
		_stack = { Page{} };
		_undo.clear();
		_redo.clear();
		_mergeKey.clear();
	}

	Video* Director::FindVideo(std::uint32_t id)
	{
		for (auto& v : _videos) {
			if (v.id == id) {
				return &v;
			}
		}
		return nullptr;
	}

	Animation* Director::FindAnim(Video* v, std::uint32_t id)
	{
		if (!v) {
			return nullptr;
		}
		for (auto& a : v->animations) {
			if (a.id == id) {
				return &a;
			}
		}
		return nullptr;
	}

	long Director::AnimIndex(const Video* v, std::uint32_t id) const
	{
		for (std::size_t i = 0; v && i < v->animations.size(); ++i) {
			if (v->animations[i].id == id) {
				return static_cast<long>(i);
			}
		}
		return -1;
	}

	long Director::CamIndex(const Part& p, std::uint32_t cid) const
	{
		for (std::size_t i = 0; i < p.cameras.size(); ++i) {
			if (p.cameras[i].id == cid) {
				return static_cast<long>(i);
			}
		}
		return -1;
	}

	Part* Director::PagePart(const Page& pg)
	{
		auto* a = FindAnim(FindVideo(pg.vid), pg.aid);
		if (!a || pg.pi >= a->parts.size()) {
			return nullptr;
		}
		return &a->parts[pg.pi];
	}

	Video* Director::PageVideo()
	{
		for (auto it = _stack.rbegin(); it != _stack.rend(); ++it) {
			if (it->vid) {
				if (auto* v = FindVideo(it->vid)) {
					return v;
				}
			}
		}
		return nullptr;
	}

	bool Director::Valid(const Page& pg)
	{
		switch (pg.type) {
		case PageType::Home:
		case PageType::PickVideo:
		case PageType::Defaults:
			return true;
		case PageType::Video:
		case PageType::PickPlace:
			return FindVideo(pg.vid) != nullptr;
		case PageType::Rename:
			return pg.aid ? FindAnim(FindVideo(pg.vid), pg.aid) != nullptr : FindVideo(pg.vid) != nullptr;
		case PageType::Anim:
			return FindAnim(FindVideo(pg.vid), pg.aid) != nullptr;
		case PageType::Part:
			return PagePart(pg) != nullptr;
		case PageType::Cam: {
			auto* p = PagePart(pg);
			return p && CamIndex(*p, pg.cid) >= 0;
		}
		case PageType::Change: {
			auto* p = PagePart(pg);
			return p && FindChange(*p, pg.chid);
		}
		}
		return false;
	}

	void Director::Validate()
	{
		while (_stack.size() > 1 && !Valid(_stack.back())) {
			_stack.pop_back();
		}
		if (_stack.empty()) {
			_stack.push_back(Page{});
		}
	}

	void Director::Push(Page p)
	{
		p.cur = 0;
		Log("menu: open page " + CrumbOf(p));
		_stack.push_back(p);
		_confirmDelete = false;
	}

	void Director::Pop()
	{
		if (_stack.size() > 1) {
			_stack.pop_back();
		}
		_confirmDelete = false;
	}

	void Director::GoBack()
	{
		if (_stack.size() < 2) {
			return;
		}
		const auto t = Top().type;
		if (t == PageType::PickVideo || t == PageType::PickPlace) {
			while (_stack.size() > 1 && (Top().type == PageType::PickVideo || Top().type == PageType::PickPlace)) {
				_stack.pop_back();
			}
			Log("menu: cancel adding, back to " + CrumbOf(Top()));
		} else {
			Pop();
			Log("menu: back to " + CrumbOf(Top()));
		}
		_confirmDelete = false;
	}

	std::string Director::CrumbOf(const Page& pg)
	{
		switch (pg.type) {
		case PageType::Home: return "Videos";
		case PageType::Video: {
			auto* v = FindVideo(pg.vid);
			return v ? v->name : "?";
		}
		case PageType::Anim: {
			auto* a = FindAnim(FindVideo(pg.vid), pg.aid);
			return a ? a->name : "?";
		}
		case PageType::Part: {
			auto* a = FindAnim(FindVideo(pg.vid), pg.aid);
			return a ? PartName(*a, pg.pi) : "?";
		}
		case PageType::Cam: {
			auto* p = PagePart(pg);
			return p ? "Camera " + std::to_string(CamIndex(*p, pg.cid) + 1) : "?";
		}
		case PageType::Change: {
			auto* p = PagePart(pg);
			auto* ch = p ? FindChange(*p, pg.chid) : nullptr;
			return ch ? "Speed change at " + Sec(ch->at) : "Speed change";
		}
		case PageType::PickVideo: return "Add: which video?";
		case PageType::PickPlace: return "Add: where?";
		case PageType::Defaults: return "Defaults for new cameras";
		case PageType::Rename: return "Rename";
		}
		return "?";
	}

	void Director::ShowToast(const std::string& t)
	{
		_toast = t;
		_toastLeft = 2.4;
		Log("toast: " + t);
	}

	void Director::Dirty(std::uint32_t vid)
	{
		if (vid) {
			_dirty.insert(vid);
			_saveIn = 0.5;
		}
	}

	void Director::Dirty()
	{
		if (auto* v = PageVideo()) {
			Dirty(v->id);
		}
	}

	void Director::FlushSaves()
	{
		for (const auto id : _dirty) {
			if (auto* v = FindVideo(id)) {
				_host.SaveVideo(*v);
			}
		}
		_dirty.clear();
	}

	std::string Director::CurrentAnimName()
	{
		const auto scene = _host.CurrentScene();
		if (scene.empty()) {
			return "";
		}
		const auto* s = _host.Scenes().Get(scene);
		return s ? s->name : "";
	}

	Video& Director::NewVideo()
	{
		int n = static_cast<int>(_videos.size()) + 1;
		auto taken = [&](const std::string& name) {
			return std::ranges::any_of(_videos, [&](const Video& v) { return v.name == name || v.file == FileNameFor(name); });
		};
		while (taken("Video " + std::to_string(n))) {
			++n;
		}
		Video v;
		v.name = "Video " + std::to_string(n);
		_videos.push_back(v);
		Dirty(_videos.back().id);
		Log("video: new \"" + v.name + "\"");
		return _videos.back();
	}

	void Director::AddAnim(Video& v, std::size_t idx)
	{
		const auto scene = _host.CurrentScene();
		auto& db = _host.Scenes();
		const auto chain = db.Chain(scene);
		if (chain.empty()) {
			ShowToast("No OStim scene found to add. Start a scene first.");
			Log("add: current scene \"" + scene + "\" not found in the scene files");
			return;
		}
		Animation a;
		a.name = db.Get(chain.front())->name;
		for (std::size_t i = 0; i < chain.size(); ++i) {
			const auto* s = db.Get(chain[i]);
			Part p;
			p.scene = s->id;
			p.nSpeeds = s->nSpeeds;
			p.climax = db.IsClimax(s->id);
			p.on = !p.climax;
			if (s->transition && s->length > 0) {
				// OStim leaves this part by itself after its length: move on before that.
				p.seconds = std::max(1.0, std::floor(s->length * 2) / 2);
			}
			a.parts.push_back(p);
		}
		if (a.parts.size() == 1) {
			a.parts[0].on = true;  // nothing to tick: the one part plays
		}
		idx = std::min(idx, v.animations.size());
		v.animations.insert(v.animations.begin() + static_cast<long>(idx), a);
		const auto aid = v.animations[idx].id;
		long vi = 0;
		for (std::size_t i = 0; i < _videos.size(); ++i) {
			if (_videos[i].id == v.id) {
				vi = static_cast<long>(i);
			}
		}
		_stack = { Page{ .type = PageType::Home, .cur = static_cast<int>(vi) }, Page{ .type = PageType::Video, .vid = v.id },
			Page{ .type = PageType::Anim, .vid = v.id, .aid = aid } };
		Dirty(v.id);
		int on = 0;
		for (const auto& p : a.parts) {
			on += p.on ? 1 : 0;
		}
		const bool hasClimax = !a.parts.empty() && a.parts.back().climax;
		Log("add: \"" + a.name + "\" (" + std::to_string(a.parts.size()) + " parts from " + scene + ") to \"" + v.name + "\" at " + std::to_string(idx));
		if (a.parts.size() == 1) {
			ShowToast("Added " + a.name + ". It has one part: set its speed and cameras here.");
		} else {
			ShowToast("Added " + a.name + ". Parts 1-" + std::to_string(on) + " on" + (hasClimax ? ", climax off" : "") + ". Tick what you want.");
		}
	}

	void Director::PlaySpan(Video& v, Span s, const std::string& label, bool fadeIn, bool fadeOut)
	{
		FlushSaves();
		_player.Start(_host, v, s.first, s.second, label, fadeIn, fadeOut);
		if (!_player.Active() && !_player.lastStopReason.empty() && _player.lastStopReason != "done") {
			ShowToast("Stopped: " + _player.lastStopReason);
		}
	}

	void Director::ApplyDefaults(Camera& c) const
	{
		c.seconds = _defaults.camSeconds;
		if (_defaults.fov > 0) {
			c.fov = _defaults.fov;
		}
		c.fx = _defaults.fx;
		c.fxSeconds = _defaults.fxSeconds;
		c.fxStrength = _defaults.fxStrength;
		c.fxHold = _defaults.fxHold;
		c.smooth = _defaults.smooth;  // used once the camera is set to moving
	}

	const Camera* Director::CameraBefore(const Video& v, std::size_t ai, std::size_t pi, std::string* where) const
	{
		for (long a = static_cast<long>(ai); a >= 0; --a) {
			const auto& an = v.animations[static_cast<std::size_t>(a)];
			const long from = a == static_cast<long>(ai) ? static_cast<long>(pi) - 1 : static_cast<long>(an.parts.size()) - 1;
			for (long k = from; k >= 0; --k) {
				const auto& p = an.parts[static_cast<std::size_t>(k)];
				if (!p.on || p.cameras.empty()) {
					continue;  // does not play, or plays with OStim's camera
				}
				if (where) {
					*where = (a == static_cast<long>(ai) ? std::string() : an.name + kDot) + PartName(an, static_cast<std::size_t>(k)) + kDot + "Camera " +
					         std::to_string(p.cameras.size());
				}
				return &p.cameras.back();
			}
		}
		return nullptr;
	}

	// ---------- rows ----------

	std::vector<Row> Director::Rows()
	{
		Validate();
		std::vector<Row> R;
		auto& pg = Top();
		auto sep = [&] { R.push_back(Row{ .kind = Row::Kind::Sep }); };
		auto info = [&](std::string t) { R.push_back(Row{ .kind = Row::Kind::Info, .label = std::move(t) }); };
		auto head = [&](std::string t) { R.push_back(Row{ .kind = Row::Kind::Head, .label = std::move(t) }); };
		auto item = [&](Icon icon, std::string label, std::string desc) -> Row& {
			R.push_back(Row{ .kind = Row::Kind::Item, .icon = icon, .label = std::move(label), .desc = std::move(desc) });
			return R.back();
		};
		// fadeIn / fadeOut: this play uses the video's start / end fades
		auto playRow = [&](Video* v, std::string label, Span span, std::string what, std::string desc, bool fadeIn = false, bool fadeOut = false) {
			auto& r = item(Icon::Play, label, std::move(desc));
			r.play = true;
			r.span = span;
			r.hint = "{A} play";
			r.enter = [this, v, span, what, fadeIn, fadeOut] { PlaySpan(*v, span, what, fadeIn, fadeOut); };
		};
		// The transition rows of a camera page and of the Defaults page. changed: runs after each change.
		auto fxRows = [&](Fx* fx, double* seconds, double* strength, double* hold, std::string sub, std::function<void()> changed) {
			{
				auto& r = item(Icon::Bolt, "Transition", "Left / Right: the effect into this camera. Cut = none. Whip, Blur, Haze and Dream are game blur effects.");
				r.val = FxName(*fx);
				r.sub = std::move(sub);
				r.hint = "{LR} pick";
				r.lr = [fx, changed](int d) {
					*fx = static_cast<Fx>((static_cast<int>(*fx) + d + kFxCount) % kFxCount);
					changed();
				};
			}
			if (*fx != Fx::Cut) {
				auto& r = item(Icon::Clock, "Transition length", "Left / Right: half-second steps. Half plays before the cut, half after.");
				r.val = Sec(*seconds);
				r.sub = "shorter if the cameras next to it are short";
				r.hint = "{LR} change";
				r.lr = [seconds, changed](int d) {
					*seconds = std::clamp(*seconds + d * 0.5, 0.5, 4.0);
					changed();
				};
			}
			if (FxIsFade(*fx)) {
				const std::string colour = *fx == Fx::White ? "white" : "black";
				auto& r = item(Icon::Clock, "Hold " + colour,
					"Left / Right: how long the screen stays fully " + colour + " after the cut, before it fades in. Hides OStim's jump between animations.");
				r.val = *hold > 0 ? Sec(*hold) : "off";
				r.sub = "comes out of this camera's time";
				r.hint = "{LR} change";
				r.lr = [hold, changed](int d) {
					*hold = std::clamp(*hold + d * 0.5, 0.0, kHoldMax);
					changed();
				};
			}
			if (FxHasStrength(*fx)) {
				auto& r = item(Icon::Bolt, "Effect strength", "Left / Right: how strong the blur gets at the cut, 10% steps.");
				r.val = std::to_string(static_cast<int>(std::lround(*strength * 100))) + "%";
				r.hint = "{LR} change";
				r.lr = [strength, changed](int d) {
					*strength = std::clamp(std::round(*strength * 10 + d) / 10, 0.1, 1.0);
					changed();
				};
			}
		};
		// The rows of one part. Used by the part page, and inline on the animation page when the animation has one part.
		auto partRows = [&](Video* v, Animation* a, std::size_t pi, bool inAnim) {
			auto* p = &a->parts[pi];
			const auto S = MakeSpans(*v);
			const auto ai = static_cast<std::size_t>(AnimIndex(v, a->id));
			const auto sp = S.parts[ai][pi];
			if (inAnim) {
				// one-part animation: the animation page already has the play rows
			} else if (sp) {
				playRow(v, "Play this part", *sp, a->name + kDot + PartName(*a, pi), "Plays this part with its cameras and speeds.");
			} else {
				info("This part is off. Tick it on the animation page to play it.");
			}

			head("SPEED");
			if (p->nSpeeds > 1) {
				auto& r = item(Icon::Speed, "Speed at the start", "Left / Right: the speed this part starts with.");
				r.val = SpeedName(p->speed, *p);
				r.hint = "{LR} change";
				r.lr = [p](int d) { p->speed = ClampSpeed(*p, p->speed + d); };
				for (const auto& ch : p->changes) {
					Row c{ .kind = Row::Kind::Change, .icon = Icon::Bolt,
						.desc = "Speed change. Left / Right: when (seconds into the part). A: open it to change the speed or delete." };
					c.pre = WhereIs(*p, ch);
					c.at = Sec(ch.at);
					c.speed = std::to_string(ch.speed + 1);
					c.opens = true;
					c.hint = "{LR} when  {A} open";
					const auto id = ch.id;
					c.lr = [p, id](int d) { MoveChange(*p, id, d); };
					c.alt = [p, id](int d) {
						if (auto* x = FindChange(*p, id)) {
							x->speed = ClampSpeed(*p, x->speed + d);
						}
					};
					c.del = [p, id] { std::erase_if(p->changes, [&](const SpeedChange& x) { return x.id == id; }); };
					c.enter = [this, v, a, pi, id] { Push(Page{ .type = PageType::Change, .vid = v->id, .aid = a->id, .pi = pi, .chid = id }); };
					R.push_back(std::move(c));
				}
				auto& add = item(Icon::Plus, "Add speed change", "Adds a speed change in the middle of the part. Move it with Left / Right.");
				add.sub = "no camera needed";
				add.enter = [this, p] {
					if (const auto id = AddChange(*p)) {
						ShowToast("Speed change added at " + Sec(FindChange(*p, *id)->at) + ".");
					} else {
						ShowToast("No free time left there. Make it longer first.");
					}
				};
			} else {
				info("This part has only one speed. Nothing to set.");
			}

			head("CAMERAS");
			const auto cuts = CutTimes(*p);
			for (std::size_t i = 0; i < p->cameras.size(); ++i) {
				const auto& c = p->cameras[i];
				auto& r = item(c.firstPerson ? Icon::Eye : Icon::Camera, "Camera " + std::to_string(i + 1),
					i == 0 ? "Camera 1 starts the part. A: open it." : "Left / Right: when this camera switches in (0.5 s). A: open it.");
				r.sub = Sec(c.seconds) + kDot + "starts at " + Sec(cuts[i]) + kDot +
				        (c.firstPerson ? "first person, look " + Num0(c.yaw) + "\xC2\xB0 / " + Num0(c.pitch) + "\xC2\xB0"
				                       : "side " + Num0(c.pos[0]) + ", forward " + Num0(c.pos[1]) + ", height " + Num0(c.pos[2])) +
				        (c.fx != Fx::Cut ? std::string(kDot) + FxName(c.fx) + " " + Sec(c.fxSeconds) +
				                               (FxHasStrength(c.fx) && c.fxStrength < 1 ? " " + std::to_string(static_cast<int>(std::lround(c.fxStrength * 100))) + "%" : std::string()) +
				                               (FxIsFade(c.fx) && c.fxHold > 0 ? ", hold " + Sec(c.fxHold) : std::string())
				                         : std::string()) +
				        (c.moving ? std::string(kDot) + "moving" : std::string());
				if (sp) {
					r.span = S.cams[ai][pi][i];
				}
				r.opens = true;
				const auto cid = c.id;
				r.enter = [this, v, a, pi, cid] { Push(Page{ .type = PageType::Cam, .vid = v->id, .aid = a->id, .pi = pi, .cid = cid }); };
				if (i > 0) {
					r.hint = "{LR} when it switches  {A} open";
					r.lr = [this, p, i](int d) {
						if (!MoveCut(*p, i, d)) {
							ShowToast("A camera is at least 0.5 s long.");
						}
					};
				} else {
					r.hint = "{A} open";
				}
			}
			if (p->cameras.empty()) {
				info("No cameras yet: OStim's own camera is used.");
			}
			{
				auto& r = item(Icon::Snap, "New camera from my view", "Go to free cam (R3), find a view, then press this.");
				r.enter = [this, p] {
					std::string why;
					auto cam = _host.CaptureView(why);
					if (cam) {
						cam->pitch = WrapDeg(cam->pitch);  // the free cam can say 350 for -10
					}
					if (!cam) {
						ShowToast(why);
						return;
					}
					ApplyDefaults(*cam);
					const bool first = p->cameras.empty();
					AddCamera(*p, *cam);
					Log("edit: new camera " + std::to_string(p->cameras.size()));
					ShowToast("Saved your view as Camera " + std::to_string(p->cameras.size()) +
							  (first ? " (" + Sec(p->seconds) + ", the part's length)" : ""));
				};
			}
			{
				auto& r = item(Icon::Eye, "New first-person camera", "Your own eyes. Go to first person (R3), look where you want, then press this.");
				r.sub = "the head moves, the angle stays";
				r.enter = [this, p] {
					std::string why;
					auto cam = _host.CaptureFirstPerson(why);
					if (!cam) {
						ShowToast(why);
						return;
					}
					cam->firstPerson = true;
					ApplyDefaults(*cam);
					const bool first = p->cameras.empty();
					AddCamera(*p, *cam);
					Log("edit: new first-person camera " + std::to_string(p->cameras.size()));
					ShowToast("Saved your first-person look as Camera " + std::to_string(p->cameras.size()) +
							  (first ? " (" + Sec(p->seconds) + ", the part's length)" : ""));
				};
			}
			{
				std::string where;
				const auto* before = CameraBefore(*v, ai, pi, &where);
				auto& r = item(Icon::Camera, "Copy the camera before",
					"Adds a copy of the last camera that plays before this part: same view, zoom, transition and length. "
					"A moving camera is copied as a still camera where its movement ends.");
				r.sub = before ? "from " + where + (before->moving ? " (where it ends)" : "") : "no camera before this part";
				r.enter = [this, v, ai, pi, p] {
					std::string where;
					const auto* src = CameraBefore(*v, ai, pi, &where);
					if (!src) {
						ShowToast("No camera before this part to copy.");
						return;
					}
					// a moving camera: the copy starts where the movement ends, and stands still
					Camera c = src->moving ? CamAt(*src, 1) : *src;
					if (src->moving) {
						c.moving = false;
						c.endSet = false;  // moving on again: the end starts at this view
					}
					c.id = NewId();
					const bool first = p->cameras.empty();
					AddCamera(*p, c);
					Log("edit: copied " + where + (src->moving ? " (its end view)" : "") + " as camera " + std::to_string(p->cameras.size()));
					ShowToast("Copied " + where + (src->moving ? " (where it ends)" : "") + " as Camera " + std::to_string(p->cameras.size()) +
							  (first ? " (" + Sec(p->seconds) + ", the part's length)" : ""));
				};
			}

			head("PART");
			{
				auto& r = item(Icon::Clock, "Length", p->cameras.empty() ? "Left / Right: how long the part plays." : "Change the camera lengths to change this.");
				r.val = Sec(PartLen(*p));
				if (p->cameras.empty()) {
					r.hint = "{LR} change";
					r.lr = [p](int d) { SetPartSeconds(*p, d); };
				} else {
					r.sub = "the cameras added up";
				}
			}
		};
		const auto now = CurrentAnimName();
		const std::string nowSub = now.empty() ? "no OStim scene found" : "now: " + now;

		switch (pg.type) {
		case PageType::Home: {
			for (auto& v : _videos) {
				const auto n = v.animations.size();
				auto& r = item(Icon::Film, v.name, "Open this video.");
				r.sub = std::to_string(n) + (n == 1 ? " animation" : " animations") + kDot + Fmt(VideoLen(v));
				r.showVideo = v.id;
				r.opens = true;
				r.hint = "{A} open  {X} play it";
				const auto id = v.id;
				r.enter = [this, id] { Push(Page{ .type = PageType::Video, .vid = id }); };
			}
			if (_videos.empty()) {
				info("No videos yet. Add the animation you are in.");
			}
			sep();
			{
				auto& r = item(Icon::Plus, "Add the animation I'm in", "Pick a video, then the place.");
				r.sub = nowSub;
				r.enter = [this, now] {
					if (now.empty()) {
						ShowToast("No OStim scene found to add.");
					} else {
						Push(Page{ .type = PageType::PickVideo });
					}
				};
			}
			{
				auto& r = item(Icon::New, "New video", "Makes an empty video.");
				r.enter = [this] { ShowToast("Made " + NewVideo().name); };
			}
			{
				auto& r = item(Icon::Pencil, "Defaults for new cameras", "The length, zoom and transition that new cameras start with.");
				r.sub = Sec(_defaults.camSeconds) + kDot + (_defaults.fov > 0 ? "zoom " + Num0(_defaults.fov) + "\xC2\xB0" : std::string("game's zoom")) + kDot +
				        FxName(_defaults.fx);
				r.opens = true;
				r.hint = "{A} open";
				r.enter = [this] { Push(Page{ .type = PageType::Defaults }); };
			}
			break;
		}

		case PageType::PickVideo: {
			for (auto& v : _videos) {
				auto& r = item(Icon::Film, v.name, "Add it to this video.");
				r.showVideo = v.id;
				Video* vp = &v;
				r.enter = [this, vp] {
					if (vp->animations.empty()) {
						AddAnim(*vp, 0);
					} else {
						Push(Page{ .type = PageType::PickPlace, .vid = vp->id });
					}
				};
			}
			auto& r = item(Icon::New, "New video", "Makes a new video with this animation.");
			r.enter = [this] { AddAnim(NewVideo(), 0); };
			break;
		}

		case PageType::PickPlace: {
			auto* v = FindVideo(pg.vid);
			const auto S = MakeSpans(*v);
			// The end of the video is the first row: adding at the end is the usual case.
			for (std::size_t i = v->animations.size(); i-- > 0;) {
				auto& r = item(Icon::Below, "After " + v->animations[i].name, i + 1 == v->animations.size() ? "Put it here, at the end." : "Put it here.");
				const auto e = S.anims[i].second;
				r.span = Span{ e, e };
				r.enter = [this, v, i] { AddAnim(*v, i + 1); };
			}
			auto& r0 = item(Icon::ToTop, "At the start", "Put it here.");
			r0.span = Span{ 0, 0 };
			r0.enter = [this, v] { AddAnim(*v, 0); };
			break;
		}

		case PageType::Video: {
			auto* v = FindVideo(pg.vid);
			const auto S = MakeSpans(*v);
			playRow(v, "Play the whole video", { 0, S.total }, v->name, "Plays everything, with all cameras and speeds, and the start and end fades.", true, true);
			{
				auto& r = item(Icon::Plus, "Add the animation I'm in", "Pick the place in this video.");
				r.sub = nowSub;
				r.enter = [this, v, now] {
					if (now.empty()) {
						ShowToast("No OStim scene found to add.");
					} else if (v->animations.empty()) {
						AddAnim(*v, 0);
					} else {
						Push(Page{ .type = PageType::PickPlace, .vid = v->id });
					}
				};
			}
			item(Icon::Pencil, "Rename", "Gives the video a new name. Its file gets the new name too.").enter = [this, v] {
				_renameBuf = v->name;
				Push(Page{ .type = PageType::Rename, .vid = v->id });
				Top().cur = 3;  // the first key row
				_kbCol = 0;
			};
			sep();
			for (std::size_t i = 0; i < v->animations.size(); ++i) {
				auto& a = v->animations[i];
				int on = 0;
				for (const auto& p : a.parts) {
					on += p.on ? 1 : 0;
				}
				auto& r = item(Icon::Diamond, a.name, "Open this animation: pick parts, then speeds and cameras.");
				r.sub = std::to_string(on) + " of " + std::to_string(a.parts.size()) + " parts" + kDot + Fmt(AnimLen(a));
				r.span = S.anims[i];
				r.opens = true;
				r.hint = "{A} open";
				const auto aid = a.id;
				r.enter = [this, v, aid] { Push(Page{ .type = PageType::Anim, .vid = v->id, .aid = aid }); };
			}
			if (v->animations.empty()) {
				info("Empty. Add the animation you are in.");
			}
			head("START AND END");
			auto edgeRows = [&](EdgeFade* f, const char* label, const char* colourLabel, const char* desc) {
				{
					auto& r = item(Icon::Clock, label, desc);
					r.val = f->seconds > 0 ? Sec(f->seconds) : "off";
					r.sub = "only when the whole video plays";
					r.hint = "{LR} change";
					r.lr = [f](int d) { f->seconds = std::clamp(f->seconds + d * 0.5, 0.0, kEdgeFadeMax); };
				}
				if (f->seconds > 0) {
					auto& r = item(Icon::Bolt, colourLabel, "Left / Right: black or white.");
					r.val = f->white ? "white" : "black";
					r.hint = "{LR} change";
					r.lr = [f](int) { f->white = !f->white; };
				}
			};
			edgeRows(&v->fadeIn, "Fade in at the start", "Fade in from", "Left / Right: the video starts on a black or white screen and fades in. Off = no fade.");
			edgeRows(&v->fadeOut, "Fade out at the end", "Fade out to", "Left / Right: the video fades out and ends there. Off = no fade.");
			sep();
			{
				auto& r = item(Icon::Cross, _confirmDelete ? "Press A again to delete" : "Delete video", "Deletes the video and its file. Asks first.");
				r.danger = _confirmDelete;
				r.enter = [this, v] {
					if (!_confirmDelete) {
						_confirmDelete = true;
						return;
					}
					_confirmDelete = false;
					const auto name = v->name;
					_host.RemoveVideo(*v);
					_dirty.erase(v->id);
					std::erase_if(_videos, [&](const Video& x) { return x.id == v->id; });
					Log("video: deleted \"" + name + "\"");
					Pop();
					ShowToast("Deleted " + name);
				};
			}
			break;
		}

		case PageType::Anim: {
			auto* v = FindVideo(pg.vid);
			auto* a = FindAnim(v, pg.aid);
			const auto S = MakeSpans(*v);
			const auto ai = static_cast<std::size_t>(AnimIndex(v, a->id));
			const auto sp = S.anims[ai];
			playRow(v, "Play this animation", sp, a->name, "Plays the parts that are ticked.");
			playRow(v, "Play from here to the end", { sp.first, S.total }, a->name + " to the end", "Plays this animation and all after it, with the end fade.", false, true);
			sep();
			const bool one = a->parts.size() == 1;
			if (!one) {
				info("Tick the parts you want. A on a part opens it.");
			}
			for (std::size_t pi = 0; pi < a->parts.size(); ++pi) {
				if (one && a->parts[pi].on) {
					break;  // one part, on: its rows come below, no tick row needed
				}
				auto& p = a->parts[pi];
				Row r{ .kind = Row::Kind::Check, .label = PartName(*a, pi), .desc = "Tick: on / off (Left / Right). A: open the part." };
				r.checked = p.on;
				r.off = !p.on;
				r.sub = (p.on ? Fmt(PartLen(p)) : std::string("off")) + kDot +
				        (p.cameras.empty() ? std::string("no cameras") : std::to_string(p.cameras.size()) + (p.cameras.size() == 1 ? " camera" : " cameras"));
				r.span = S.parts[ai][pi];
				r.opens = true;
				r.hint = "{LR} tick  {A} open";
				r.lr = [this, a, pi](int) {
					auto& p = a->parts[pi];
					const auto on = std::ranges::count_if(a->parts, [](const Part& x) { return x.on; });
					if (p.on && on == 1) {
						ShowToast("Keep one part on, or remove the animation.");
						return;
					}
					p.on = !p.on;
					Log("edit: " + a->name + " " + PartName(*a, pi) + (p.on ? " on" : " off"));
				};
				r.enter = [this, v, a, pi] { Push(Page{ .type = PageType::Part, .vid = v->id, .aid = a->id, .pi = pi }); };
				R.push_back(std::move(r));
			}
			if (one) {
				partRows(v, a, 0, true);
			}
			sep();
			item(Icon::Pencil, "Rename", "Gives the animation a new name in this video. The scenes stay the same.").enter = [this, v, a] {
				_renameBuf = Localize(a->name, translate);
				Push(Page{ .type = PageType::Rename, .vid = v->id, .aid = a->id });
				Top().cur = 3;  // the first key row
				_kbCol = 0;
			};
			item(Icon::Up, "Move earlier", "Moves the animation up.").enter = [this, v, a] {
				if (!MoveIn(v->animations, static_cast<std::size_t>(AnimIndex(v, a->id)), -1)) {
					ShowToast("Already first.");
				}
			};
			item(Icon::Down, "Move later", "Moves the animation down.").enter = [this, v, a] {
				if (!MoveIn(v->animations, static_cast<std::size_t>(AnimIndex(v, a->id)), 1)) {
					ShowToast("Already last.");
				}
			};
			item(Icon::Cross, "Remove from video", "Takes it out of the video.").enter = [this, v, a] {
				const auto name = a->name;
				const auto id = a->id;
				std::erase_if(v->animations, [&](const Animation& x) { return x.id == id; });
				Dirty(v->id);
				Pop();
				ShowToast("Removed " + name);
			};
			break;
		}

		case PageType::Part: {
			auto* v = FindVideo(pg.vid);
			partRows(v, FindAnim(v, pg.aid), pg.pi, false);
			break;
		}
		case PageType::Cam: {
			auto* v = FindVideo(pg.vid);
			auto* a = FindAnim(v, pg.aid);
			auto* p = &a->parts[pg.pi];
			const auto i = static_cast<std::size_t>(CamIndex(*p, pg.cid));
			auto* c = &p->cameras[i];
			const auto S = MakeSpans(*v);
			const auto ai = static_cast<std::size_t>(AnimIndex(v, a->id));
			if (S.parts[ai][pg.pi]) {
				playRow(v, "Play this camera", S.cams[ai][pg.pi][i], a->name + kDot + PartName(*a, pg.pi) + kDot + "Camera " + std::to_string(i + 1),
					"Plays this camera with its speed changes.");
			}

			// end: the row edits the end view of a moving camera, and the game camera shows the end view
			auto posRow = [&](const char* label, double* field, double step, double lo, double hi, bool wrap, const char* unit, const char* desc, bool end = false) {
				auto& r = item(Icon::Move, label, std::string(desc) + " The camera moves live while you change it.");
				r.val = Num0(*field) + unit;
				r.hint = "{LR} change";
				r.lr = [this, c, field, step, lo, hi, wrap, end](int d) {
					double x = *field + d * step;
					if (wrap) {
						x = std::fmod(x + 540.0, 360.0) - 180.0;
					} else {
						x = std::clamp(x, lo, hi);
					}
					*field = x;
					_host.ShowCamera(end ? CamAt(*c, 1) : *c);
				};
			};
			if (c->firstPerson) {
				head("FIRST PERSON");
				{
					auto& r = item(Icon::Snap, "Take from my first-person look", "Go to first person (R3), look where you want, then press this.");
					r.enter = [this, p, i] {
						std::string why;
						auto cam = _host.CaptureFirstPerson(why);
						if (!cam) {
							ShowToast(why);
							return;
						}
						auto& c = p->cameras[i];
						c.yaw = cam->yaw;
						c.pitch = cam->pitch;
						c.fov = cam->fov;
						ShowToast("Camera " + std::to_string(i + 1) + " now uses your first-person look.");
					};
				}
				posRow("Look left / right", &c->yaw, 5, -kFirstPersonLook, kFirstPersonLook, false, "\xC2\xB0", "Left / Right: turn your look. Improved Camera allows 40\xC2\xB0.");
				posRow("Look up / down", &c->pitch, 5, -kFirstPersonLook, kFirstPersonLook, false, "\xC2\xB0", "Left / Right: tilt your look down or up.");
				posRow("Zoom", &c->fov, 5, 20, 110, false, "\xC2\xB0", "Left / Right: field of view. Smaller = closer.");
			} else {
				head("POSITION");
				{
					auto& r = item(Icon::Snap, "Take from my free cam", "Go to free cam (R3), find a view, then press this.");
					r.enter = [this, p, pg, i] {
						std::string why;
						auto cam = _host.CaptureView(why);
						if (cam) {
							cam->pitch = WrapDeg(cam->pitch);  // the free cam can say 350 for -10
						}
						if (!cam) {
							ShowToast(why);
							return;
						}
						auto& c = p->cameras[i];
						c.pos = cam->pos;
						c.yaw = cam->yaw;
						c.pitch = cam->pitch;
						c.fov = cam->fov;
						ShowToast("Camera " + std::to_string(i + 1) + " now uses your free-cam view.");
					};
				}
				posRow("Side", &c->pos[0], 5, -300, 300, false, "", "Left / Right: move the camera left or right.");
				posRow("Forward", &c->pos[1], 5, -300, 300, false, "", "Left / Right: move the camera back or forward.");
				posRow("Height", &c->pos[2], 5, -100, 300, false, "", "Left / Right: move the camera down or up.");
				posRow("Turn", &c->yaw, 5, -180, 180, true, "\xC2\xB0", "Left / Right: turn the camera left or right.");
				posRow("Tilt", &c->pitch, 5, -80, 80, false, "\xC2\xB0", "Left / Right: tilt the camera down or up.");
				posRow("Zoom", &c->fov, 5, 20, 110, false, "\xC2\xB0", "Left / Right: field of view. Smaller = closer.");
			}
			{
				auto& r = item(Icon::Eye, "Look", "Jumps the game camera here so you can check it.");
				r.sub = "camera only, no timer";
				r.enter = [this, c, i] {
					_host.ShowCamera(*c);
					ShowToast("Game camera jumps to Camera " + std::to_string(i + 1) + (c->moving ? " (its start)." : "."));
				};
			}

			head("MOVEMENT");
			{
				auto& r = item(Icon::Move, "Movement", "Left / Right: still, or moving from this view to an end view over the camera's length.");
				r.val = c->moving ? "moving" : "still";
				r.hint = "{LR} change";
				r.lr = [c](int) {
					c->moving = !c->moving;
					if (c->moving && !c->endSet) {
						SetEndToStart(*c);  // start = end until the user sets the end
					}
				};
			}
			if (c->moving) {
				if (c->firstPerson) {
					auto& r = item(Icon::Snap, "Take end from my first-person look", "Go to first person (R3), look where the camera should end, then press this.");
					r.enter = [this, p, i] {
						std::string why;
						auto cam = _host.CaptureFirstPerson(why);
						if (!cam) {
							ShowToast(why);
							return;
						}
						auto& c = p->cameras[i];
						c.endYaw = cam->yaw;
						c.endPitch = cam->pitch;
						c.endFov = cam->fov;
						c.endSet = true;
						ShowToast("Camera " + std::to_string(i + 1) + " now ends on your first-person look.");
					};
				} else {
					auto& r = item(Icon::Snap, "Take end from my free cam", "Go to free cam (R3), find the view where the camera should end, then press this.");
					r.enter = [this, p, i] {
						std::string why;
						auto cam = _host.CaptureView(why);
						if (cam) {
							cam->pitch = WrapDeg(cam->pitch);  // the free cam can say 350 for -10
						}
						if (!cam) {
							ShowToast(why);
							return;
						}
						auto& c = p->cameras[i];
						c.endPos = cam->pos;
						c.endYaw = cam->yaw;
						c.endPitch = cam->pitch;
						c.endFov = cam->fov;
						c.endSet = true;
						ShowToast("Camera " + std::to_string(i + 1) + " now ends on your free-cam view.");
					};
				}
				{
					auto& r = item(Icon::Eye, "Look at end", "Jumps the game camera to the end view so you can check it.");
					r.sub = "camera only, no timer";
					r.enter = [this, c, i] {
						_host.ShowCamera(CamAt(*c, 1));
						ShowToast("Game camera jumps to the end of Camera " + std::to_string(i + 1) + ".");
					};
				}
				{
					auto& r = item(Icon::Move, "Feel", "Left / Right: Smooth starts and stops slowly. Steady keeps the same speed all the way.");
					r.val = c->smooth ? "smooth" : "steady";
					r.hint = "{LR} change";
					r.lr = [c](int) { c->smooth = !c->smooth; };
				}
				if (c->firstPerson) {
					posRow("End look left / right", &c->endYaw, 5, -kFirstPersonLook, kFirstPersonLook, false, "\xC2\xB0", "Left / Right: where the look ends.", true);
					posRow("End look up / down", &c->endPitch, 5, -kFirstPersonLook, kFirstPersonLook, false, "\xC2\xB0", "Left / Right: where the look ends.", true);
					posRow("End zoom", &c->endFov, 5, 20, 110, false, "\xC2\xB0", "Left / Right: the zoom at the end. Smaller = closer.", true);
				} else {
					posRow("End side", &c->endPos[0], 5, -300, 300, false, "", "Left / Right: the end view, left or right.", true);
					posRow("End forward", &c->endPos[1], 5, -300, 300, false, "", "Left / Right: the end view, back or forward.", true);
					posRow("End height", &c->endPos[2], 5, -100, 300, false, "", "Left / Right: the end view, down or up.", true);
					posRow("End turn", &c->endYaw, 5, -180, 180, true, "\xC2\xB0", "Left / Right: the end view, turn left or right.", true);
					posRow("End tilt", &c->endPitch, 5, -80, 80, false, "\xC2\xB0", "Left / Right: the end view, tilt down or up.", true);
					posRow("End zoom", &c->endFov, 5, 20, 110, false, "\xC2\xB0", "Left / Right: the zoom at the end. Smaller = closer.", true);
				}
			}

			head("TRANSITION");
			fxRows(&c->fx, &c->fxSeconds, &c->fxStrength, &c->fxHold, i == 0 ? "into the part" : "from Camera " + std::to_string(i), [] {});

			head("TIME");
			const auto span = CamSpan(*p, i);
			if (i > 0) {
				auto& r = item(Icon::Clock, "Switches at", "Left / Right: moves the cut from Camera " + std::to_string(i) + " to this one. The part length stays.");
				r.val = Sec(span.first);
				r.sub = "seconds into the part";
				r.hint = "{LR} move the cut";
				r.lr = [this, p, i](int d) {
					if (!MoveCut(*p, i, d)) {
						ShowToast("A camera is at least 0.5 s long.");
					}
				};
			}
			{
				auto& r = item(Icon::Clock, "Length", "Left / Right: half-second steps.");
				r.val = Sec(c->seconds);
				r.hint = "{LR} change";
				r.lr = [p, i](int d) { SetCamLength(*p, i, d); };
			}

			head("SPEED");
			if (p->nSpeeds > 1) {
				if (i == 0) {
					auto& r = item(Icon::Speed, "Speed at the start", "Left / Right: the speed the part starts with.");
					r.sub = "of the part (Camera 1 starts it)";
					r.val = SpeedName(p->speed, *p);
					r.hint = "{LR} change";
					r.lr = [p](int d) { p->speed = ClampSpeed(*p, p->speed + d); };
				} else {
					auto* k = CutChange(*p, i);
					auto& r = item(Icon::Speed, "Speed at this cut", "Left / Right: change the speed when this camera starts, or no change.");
					r.val = k ? SpeedName(k->speed, *p) : "no change";
					r.hint = "{LR} change";
					r.lr = [p, i](int d) { SetCutSpeed(*p, i, d); };
				}
				for (const auto& ch : p->changes) {
					if (!(ch.at > span.first + 1e-9 && ch.at < span.second - 1e-9)) {
						continue;
					}
					Row r{ .kind = Row::Kind::Change, .icon = Icon::Bolt,
						.desc = "Speed change during this camera. Times are seconds into the part. Left / Right: when. A: open it." };
					r.pre = "in this camera,";
					r.at = Sec(ch.at);
					r.speed = std::to_string(ch.speed + 1);
					r.opens = true;
					r.hint = "{LR} when  {A} open";
					const auto id = ch.id;
					const double lo = span.first + 0.5, hi = span.second - 0.5;
					r.lr = [p, id, lo, hi](int d) { MoveChange(*p, id, d, lo, hi); };
					r.alt = [p, id](int d) {
						if (auto* x = FindChange(*p, id)) {
							x->speed = ClampSpeed(*p, x->speed + d);
						}
					};
					r.del = [p, id] { std::erase_if(p->changes, [&](const SpeedChange& x) { return x.id == id; }); };
					r.enter = [this, v, a, pg, id] { Push(Page{ .type = PageType::Change, .vid = v->id, .aid = a->id, .pi = pg.pi, .chid = id }); };
					R.push_back(std::move(r));
				}
				{
					auto& r = item(Icon::Plus, "Add speed change in this camera", "Adds a speed change in the middle of this camera.");
					const double lo = span.first + 0.5, hi = span.second - 0.5;
					r.enter = [this, p, lo, hi] {
						if (const auto id = AddChange(*p, lo, hi)) {
							ShowToast("Speed change added at " + Sec(FindChange(*p, *id)->at) + " (in this camera).");
						} else {
							ShowToast("No free time left there. Make it longer first.");
						}
					};
				}
				info("All speed changes of the part are also on the Part page.");
			} else {
				info("This part has only one speed. Nothing to set.");
			}

			head("ORDER");
			item(Icon::Up, "Move earlier", "Moves the camera up.").enter = [this, p, pg] {
				if (!MoveCamera(*p, static_cast<std::size_t>(CamIndex(*p, pg.cid)), -1)) {
					ShowToast("Already first.");
				}
			};
			item(Icon::Down, "Move later", "Moves the camera down.").enter = [this, p, pg] {
				if (!MoveCamera(*p, static_cast<std::size_t>(CamIndex(*p, pg.cid)), 1)) {
					ShowToast("Already last.");
				}
			};
			item(Icon::Cross, "Delete camera", "Deletes this camera.").enter = [this, p, pg] {
				DeleteCamera(*p, static_cast<std::size_t>(CamIndex(*p, pg.cid)));
				Dirty();
				Pop();
				ShowToast("Camera deleted");
			};
			break;
		}

		case PageType::Change: {
			auto* v = FindVideo(pg.vid);
			auto* a = FindAnim(v, pg.aid);
			auto* p = &a->parts[pg.pi];
			auto* ch = FindChange(*p, pg.chid);
			const auto S = MakeSpans(*v);
			const auto ai = static_cast<std::size_t>(AnimIndex(v, a->id));
			if (const auto sp = S.parts[ai][pg.pi]) {
				playRow(v, "Play this part", *sp, a->name + kDot + PartName(*a, pg.pi), "Plays this part with its cameras and speeds.");
			}
			head("SPEED CHANGE");
			{
				const auto where = WhereIs(*p, *ch);
				info((where.empty() ? std::string("In ") : where.substr(0, where.size() - 1) + kDot) + PartName(*a, pg.pi) + " of " + a->name + ".");
			}
			const auto id = ch->id;
			{
				auto& r = item(Icon::Clock, "When", "Left / Right: seconds into the part (0.5 s). Skips times that are used.");
				r.val = Sec(ch->at);
				r.sub = "seconds into the part";
				r.hint = "{LR} move";
				r.lr = [p, id](int d) { MoveChange(*p, id, d); };
			}
			{
				auto& r = item(Icon::Speed, "Speed", "Left / Right: the speed from this time on.");
				r.val = SpeedName(ch->speed, *p);
				r.hint = "{LR} change";
				r.lr = [p, id](int d) {
					if (auto* x = FindChange(*p, id)) {
						x->speed = ClampSpeed(*p, x->speed + d);
					}
				};
			}
			item(Icon::Cross, "Delete speed change", "Deletes this speed change.").enter = [this, p, id] {
				std::erase_if(p->changes, [&](const SpeedChange& x) { return x.id == id; });
				Dirty();
				Pop();
				ShowToast("Speed change deleted");
			};
			info("All speed changes of the part are also on the Part page.");
			break;
		}

		case PageType::Rename: {
			auto* v = FindVideo(pg.vid);
			head("NEW NAME");
			info(_renameBuf + "|");
			R.back().big = true;
			head(_caps ? "KEYBOARD (CAPITALS)" : "KEYBOARD");
			const std::string keyHint = padHints ? "D-pad: key  A: type  B: delete  Y: caps  X: save" : "Type the name. Backspace: delete  Enter: save  Esc: cancel";
			auto keyRow = [&](const std::vector<std::string>& keys, std::function<void(int)> press) {
				const int n = static_cast<int>(keys.size());
				const bool here = pg.cur == static_cast<int>(R.size());
				const int col = std::min(_kbCol, n - 1);
				std::string label;  // for the log and the tests: the selected key in brackets
				for (int i = 0; i < n; ++i) {
					label += (i ? "   " : "") + (here && i == col ? "[" + keys[static_cast<std::size_t>(i)] + "]" : keys[static_cast<std::size_t>(i)]);
				}
				auto& r = item(Icon::None, label, "On a keyboard you can just type: Enter saves, Esc cancels.");
				r.keys = keys;
				r.keySel = here ? col : -1;
				r.hint = keyHint;
				r.lr = [this, n](int d) { _kbCol = std::clamp(std::min(_kbCol, n - 1) + d, 0, n - 1); };
				r.enter = [this, n, press] { press(std::min(_kbCol, n - 1)); };
			};
			for (const char* row : kKeyRows) {
				std::vector<std::string> keys;
				for (const char* c = row; *c; ++c) {
					keys.emplace_back(1, KeyChar(*c, _caps));
				}
				keyRow(keys, [this, keys](int i) { TypeText(keys[static_cast<std::size_t>(i)]); });
			}
			keyRow(std::vector<std::string>(kKeyCmds.begin(), kKeyCmds.end()), [this](int i) {
				switch (i) {
				case 0: TypeText(" "); break;
				case 1: TypeText("\b"); break;
				case 2: _caps = !_caps; break;
				case 3: _renameBuf.clear(); break;
				case 4: TypeText("\x1b"); break;
				default: SaveRename(); break;
				}
			});
			if (pg.aid) {
				auto* a = FindAnim(v, pg.aid);
				const auto* s = a && !a->parts.empty() ? _host.Scenes().Get(a->parts.front().scene) : nullptr;
				if (s) {
					auto& r = item(Icon::Snap, "Use OStim's name", "Puts the name back to OStim's name for this animation.");
					r.sub = Localize(s->name, translate);
					r.enter = [this, s] { _renameBuf = Localize(s->name, translate); };
				}
			}
			break;
		}

		case PageType::Defaults: {
			auto* d = &_defaults;
			auto save = [this] {
				_host.SaveDefaults(_defaults);
				Log("defaults: saved");
			};
			info("New cameras start with these values. Cameras you made before keep theirs.");
			head("NEW CAMERAS");
			{
				auto& r = item(Icon::Clock, "Length", "Left / Right: half-second steps. The first camera of a part takes the part's length.");
				r.val = Sec(d->camSeconds);
				r.hint = "{LR} change";
				r.lr = [d, save](int k) {
					d->camSeconds = std::clamp(d->camSeconds + k * 0.5, 0.5, 60.0);
					save();
				};
			}
			{
				auto& r = item(Icon::Move, "Zoom", "Left / Right: field of view, smaller = closer. \"Game's zoom\" keeps the zoom you have when you make the camera.");
				r.val = d->fov > 0 ? Num0(d->fov) + "\xC2\xB0" : "game's zoom";
				r.hint = "{LR} change";
				r.lr = [d, save](int k) {
					// "game's zoom" sits below 20; Right from it jumps to 70, a usual zoom
					if (d->fov <= 0) {
						d->fov = k > 0 ? 70 : 0;
					} else if (k < 0 && d->fov <= 20) {
						d->fov = 0;
					} else {
						d->fov = std::clamp(d->fov + k * 5, 20.0, 110.0);
					}
					save();
				};
			}
			head("TRANSITION");
			fxRows(&d->fx, &d->fxSeconds, &d->fxStrength, &d->fxHold, "into a new camera", save);
			head("MOVEMENT");
			{
				auto& r = item(Icon::Move, "Feel",
					"Left / Right: the feel a new camera gets when you set it to moving. Smooth starts and stops slowly. Steady keeps the same speed all the way.");
				r.val = d->smooth ? "smooth" : "steady";
				r.hint = "{LR} change";
				r.lr = [d, save](int) {
					d->smooth = !d->smooth;
					save();
				};
			}
			break;
		}
		}
		// keep the cursor on a row that can be selected
		std::vector<int> sel;
		for (std::size_t i = 0; i < R.size(); ++i) {
			if (R[i].Selectable()) {
				sel.push_back(static_cast<int>(i));
			}
		}
		if (!sel.empty() && std::ranges::find(sel, pg.cur) == sel.end()) {
			auto it = std::ranges::find_if(sel, [&](int i) { return i >= pg.cur; });
			pg.cur = it != sel.end() ? *it : sel.back();
		}
		return R;
	}

	// ---------- same-kind pages (LB / RB) ----------

	void Director::Sibling(int d, std::string* prevName, std::string* nextName, bool apply)
	{
		auto& pg = Top();
		auto* v = FindVideo(pg.vid);
		auto* a = FindAnim(v, pg.aid);
		auto* p = PagePart(pg);
		auto name = [&](int k) -> std::string {
			switch (pg.type) {
			case PageType::Video: return _videos[static_cast<std::size_t>(k)].name;
			case PageType::Anim: return v->animations[static_cast<std::size_t>(k)].name;
			case PageType::Part: return PartName(*a, static_cast<std::size_t>(k));
			case PageType::Cam: return "Camera " + std::to_string(k + 1);
			case PageType::Change: return "Change at " + Sec(p->changes[static_cast<std::size_t>(k)].at);
			default: return "";
			}
		};
		long idx = -1, count = 0;
		switch (pg.type) {
		case PageType::Video:
			count = static_cast<long>(_videos.size());
			for (long i = 0; i < count; ++i) {
				if (_videos[static_cast<std::size_t>(i)].id == pg.vid) {
					idx = i;
				}
			}
			break;
		case PageType::Anim:
			count = static_cast<long>(v->animations.size());
			idx = AnimIndex(v, pg.aid);
			break;
		case PageType::Part:
			count = static_cast<long>(a->parts.size());
			idx = static_cast<long>(pg.pi);
			break;
		case PageType::Cam:
			count = static_cast<long>(p->cameras.size());
			idx = CamIndex(*p, pg.cid);
			break;
		case PageType::Change:
			count = static_cast<long>(p->changes.size());
			for (long i = 0; i < count; ++i) {
				if (p->changes[static_cast<std::size_t>(i)].id == pg.chid) {
					idx = i;
				}
			}
			break;
		default:
			return;
		}
		if (idx < 0) {
			return;
		}
		if (prevName && idx > 0) {
			*prevName = name(static_cast<int>(idx - 1));
		}
		if (nextName && idx + 1 < count) {
			*nextName = name(static_cast<int>(idx + 1));
		}
		if (!apply) {
			return;
		}
		const long j = idx + d;
		if (j < 0 || j >= count) {
			ShowToast(d < 0 ? "This is the first one." : "This is the last one.");
			return;
		}
		const auto k = static_cast<std::size_t>(j);
		switch (pg.type) {
		case PageType::Video: pg.vid = _videos[k].id; break;
		case PageType::Anim: pg.aid = v->animations[k].id; break;
		case PageType::Part: pg.pi = k; break;
		case PageType::Cam: pg.cid = p->cameras[k].id; break;
		case PageType::Change: pg.chid = p->changes[k].id; break;
		default: break;
		}
		_confirmDelete = false;
		Log("menu: same-kind page " + CrumbOf(pg));
	}

	// ---------- commands ----------

	void Director::Open()
	{
		if (_open) {
			return;
		}
		_open = true;
		Validate();
		Log("director: open");
	}

	void Director::Close()
	{
		if (!_open) {
			return;
		}
		_open = false;
		_stripFocus = false;
		_confirmDelete = false;
		FlushSaves();
		Log("director: close");
	}

	void Director::SceneEnded()
	{
		if (_player.Active()) {
			_player.Stop(_host, "scene ended");
		}
		Close();
	}

	void Director::Command(Cmd c)
	{
		Log(std::string("input: ") + CmdName(c) + (_player.Active() ? " (playing)" : _stripFocus ? " (strip)" : " (menu)"));
		if (_player.Active()) {
			switch (c) {
			case Cmd::Play:
				_player.TogglePause(_host);
				break;
			case Cmd::Back:
				_player.Stop(_host, "stopped by the user");
				ShowToast("Stopped.");
				break;
			case Cmd::Close:
				_open = !_open;
				Log(std::string("director: window ") + (_open ? "shown" : "hidden") + " while playing");
				break;
			default:
				Log("input: ignored while playing");
				break;
			}
			return;
		}
		if (!_open) {
			if (c == Cmd::Close) {
				Open();
			}
			return;
		}
		if (c == Cmd::Close) {
			Close();
			return;
		}
		if (c == Cmd::Undo || c == Cmd::Redo) {
			UndoRedo(c == Cmd::Undo);
			return;
		}
		auto before = _videos;
		const auto sig = Sig(_videos);
		const auto ui = Ui();
		const auto key = EditKey(c);
		const auto what = EditName();
		if (_stripFocus) {
			StripCommand(c);
		} else {
			MenuCommand(c);
		}
		const bool changed = Sig(_videos) != sig;
		if (changed) {
			Dirty();
		}
		Track(std::move(before), ui, key, what, changed);
	}

	// ---------- rename ----------

	bool Director::WantsText() const
	{
		return _open && !_player.Active() && !_stripFocus && _stack.back().type == PageType::Rename;
	}

	void Director::TypeText(const std::string& s)
	{
		if (_stack.back().type != PageType::Rename) {
			return;
		}
		for (const char c : s) {
			if (c == '\b') {
				// one whole letter, also a two-byte one
				while (!_renameBuf.empty() && (static_cast<unsigned char>(_renameBuf.back()) & 0xC0) == 0x80) {
					_renameBuf.pop_back();
				}
				if (!_renameBuf.empty()) {
					_renameBuf.pop_back();
				}
			} else if (c == '\n') {
				SaveRename();
				return;
			} else if (c == '\x1b') {
				GoBack();
				Log("menu: rename cancelled");
				return;
			} else if (_renameBuf.size() < kNameMax) {
				_renameBuf += c;
			}
		}
	}

	void Director::SaveRename()
	{
		auto* v = FindVideo(Top().vid);
		if (!v) {
			return;
		}
		auto name = _renameBuf;
		while (!name.empty() && name.back() == ' ') {
			name.pop_back();
		}
		while (!name.empty() && name.front() == ' ') {
			name.erase(0, 1);
		}
		if (name.empty()) {
			ShowToast("Type a name first.");
			return;
		}
		if (Top().aid) {
			auto* a = FindAnim(v, Top().aid);
			if (!a) {
				return;
			}
			const auto old = a->name;
			if (name != Localize(old, translate)) {
				a->name = name;
				Dirty(v->id);
				Log("edit: animation \"" + old + "\" renamed to \"" + name + "\" in \"" + v->name + "\"");
			}
			Pop();
			ShowToast(name == Localize(old, translate) ? "Name kept." : "Renamed to " + name);
			return;
		}
		if (name == v->name) {
			Pop();
			ShowToast("Name kept.");
			return;
		}
		auto low = [](std::string s) {
			for (auto& c : s) {
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			}
			return s;
		};
		const auto file = FileNameFor(name);
		for (const auto& o : _videos) {
			if (o.id != v->id && (low(o.name) == low(name) || low(o.file) == low(file) || low(FileNameFor(o.name)) == low(file))) {
				ShowToast("Another video is called that. Pick another name.");
				return;
			}
		}
		const auto old = *v;
		v->name = name;
		const bool newFile = !old.file.empty() && low(old.file) != low(file);
		if (newFile) {
			v->file.clear();  // saved under the new name, then the old file goes
		}
		Dirty(v->id);
		FlushSaves();
		if (newFile) {
			_host.RemoveVideo(old);
		}
		Log("video: renamed \"" + old.name + "\" to \"" + name + "\" (file " + (v->file.empty() ? file : v->file) + ")");
		Pop();
		ShowToast("Renamed to " + name);
	}

	// ---------- translation keys ----------

	std::string Localize(const std::string& s, const Translator& tr)
	{
		if (s.find('$') == std::string::npos || !tr) {
			return s;
		}
		auto keyChar = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
		std::string out;
		for (std::size_t i = 0; i < s.size();) {
			if (s[i] == '$' && i + 1 < s.size() && keyChar(s[i + 1])) {
				std::size_t j = i + 1;
				while (j < s.size() && keyChar(s[j])) {
					++j;
				}
				const auto key = s.substr(i, j - i);
				std::string t;
				out += tr(key, t) && !t.empty() ? t : key;
				i = j;
			} else {
				out += s[i++];
			}
		}
		return out;
	}

	void LocalizeView(View& v, const Translator& tr)
	{
		auto L = [&](std::string& s) { s = Localize(s, tr); };
		for (auto& c : v.crumb) {
			L(c);
		}
		L(v.back);
		L(v.prevName);
		L(v.nextName);
		for (auto& r : v.rows) {
			L(r.label);
			L(r.sub);
			L(r.val);
		}
		L(v.desc);
		L(v.toast);
		L(v.playLabel);
		L(v.stripTitle);
		for (auto& n : v.names) {
			L(n.text);
		}
	}

	// ---------- undo ----------

	Director::UiState Director::Ui() const
	{
		return UiState{ .stack = _stack, .stripFocus = _stripFocus, .stripLevel = _stripLevel, .stripIdx = _stripIdx, .stripVid = _stripVid };
	}

	std::string Director::EditKey(Cmd c) const
	{
		if (_stripFocus) {
			if (c != Cmd::PrevPage && c != Cmd::NextPage) {
				return "";
			}
			return "strip " + std::to_string(_stripVid) + " " + std::to_string(_stripLevel);
		}
		if (c != Cmd::Left && c != Cmd::Right && c != Cmd::AltLeft && c != Cmd::AltRight) {
			return "";
		}
		std::string k = (c == Cmd::AltLeft || c == Cmd::AltRight) ? "alt" : "lr";
		for (const auto& pg : _stack) {
			k += " " + std::to_string(static_cast<int>(pg.type)) + "." + std::to_string(pg.vid) + "." + std::to_string(pg.aid) + "." +
			     std::to_string(pg.pi) + "." + std::to_string(pg.cid) + "." + std::to_string(pg.chid);
		}
		return k + " row " + std::to_string(_stack.back().cur);
	}

	std::string Director::EditName()
	{
		const auto& pg = Top();
		if (_stripFocus) {
			auto* v = FindVideo(_stripVid);
			if (!v) {
				return "strip";
			}
			const auto items = StripItems(*v, _stripLevel);
			if (_stripIdx >= 0 && _stripIdx < static_cast<int>(items.size())) {
				return "move " + items[static_cast<std::size_t>(_stripIdx)].label + " (strip)";
			}
			return "strip";
		}
		if (pg.type == PageType::PickVideo || pg.type == PageType::PickPlace) {
			return "Add the animation";
		}
		const auto R = Rows();
		if (pg.cur >= 0 && pg.cur < static_cast<int>(R.size())) {
			auto label = R[static_cast<std::size_t>(pg.cur)].label;
			if (label == "Press A again to delete") {
				label = "Delete video";
			}
			return label + " (" + CrumbOf(pg) + ")";
		}
		return CrumbOf(pg);
	}

	void Director::Track(std::vector<Video>&& before, const UiState& ui, const std::string& key, const std::string& what, bool changed)
	{
		if (!changed) {
			if (key != _mergeKey) {
				_mergeKey.clear();
			}
			return;
		}
		if (!key.empty() && key == _mergeKey && !_undo.empty()) {
			// the same row again: one step
			auto& st = _undo.back();
			st.after = _videos;
			st.uiAfter = Ui();
			if (Sig(st.before) == Sig(st.after)) {
				Log("undo: \"" + st.what + "\" is back where it was, step dropped");
				_undo.pop_back();
				_mergeKey.clear();
			}
			return;
		}
		_undo.push_back(UndoStep{ .before = std::move(before), .after = _videos, .uiBefore = ui, .uiAfter = Ui(), .what = what });
		if (_undo.size() > kUndoMax) {
			_undo.erase(_undo.begin());
		}
		_redo.clear();
		_mergeKey = key;
		Log("undo: step \"" + what + "\" (" + std::to_string(_undo.size()) + " to undo)");
	}

	void Director::UndoRedo(bool undo)
	{
		auto& from = undo ? _undo : _redo;
		auto& to = undo ? _redo : _undo;
		_mergeKey.clear();
		if (from.empty()) {
			ShowToast(undo ? "Nothing to undo." : "Nothing to redo.");
			return;
		}
		auto st = std::move(from.back());
		from.pop_back();
		Restore(undo ? st.before : st.after, undo ? st.uiBefore : st.uiAfter);
		Log(std::string(undo ? "undo: " : "redo: ") + "\"" + st.what + "\" (" + std::to_string(_undo.size()) + " to undo, " +
			std::to_string(_redo.size() + 1) + " to redo)");
		ShowToast((undo ? "Undo: " : "Redo: ") + st.what);
		to.push_back(std::move(st));
	}

	void Director::Restore(const std::vector<Video>& to, const UiState& ui)
	{
		auto inTo = [&](std::uint32_t id) { return std::ranges::any_of(to, [&](const Video& x) { return x.id == id; }); };
		for (const auto& cur : _videos) {
			if (!inTo(cur.id)) {  // made after this point: its file goes too
				_host.RemoveVideo(cur);
				_dirty.erase(cur.id);
				Log("undo: video \"" + cur.name + "\" removed");
			}
		}
		std::vector<Video> next = to;
		std::vector<std::uint32_t> changed;
		std::vector<Video> oldFiles;  // renamed back: the file of the other name goes after the save
		for (auto& v : next) {
			const auto* cur = FindVideo(v.id);
			if (cur && !cur->file.empty()) {
				v.file = cur->file;  // the copy may be older than the first save
				if (cur->name != v.name && FileNameFor(v.name) != cur->file) {
					oldFiles.push_back(*cur);
					v.file.clear();
				}
			}
			if (!cur || ToJson(*cur) != ToJson(v)) {
				changed.push_back(v.id);
			}
		}
		_videos = std::move(next);
		for (const auto id : changed) {
			Dirty(id);
		}
		if (!oldFiles.empty()) {
			FlushSaves();
			for (const auto& o : oldFiles) {
				_host.RemoveVideo(o);
			}
		}
		_stack = ui.stack.empty() ? std::vector<Page>{ Page{} } : ui.stack;
		Validate();
		_stripFocus = ui.stripFocus && FindVideo(ui.stripVid);
		_stripLevel = ui.stripLevel;
		_stripIdx = ui.stripIdx;
		_stripVid = ui.stripVid;
		_confirmDelete = false;
		if (_stack.back().type == PageType::Rename) {
			auto* v = FindVideo(_stack.back().vid);
			auto* an = FindAnim(v, _stack.back().aid);
			if (an) {
				_renameBuf = Localize(an->name, translate);
			} else if (v) {
				_renameBuf = v->name;
			}
		}
	}

	void Director::PlayPage()
	{
		auto& pg = Top();
		auto R = Rows();
		if (pg.type == PageType::Home) {
			if (pg.cur >= 0 && pg.cur < static_cast<int>(R.size()) && R[static_cast<std::size_t>(pg.cur)].showVideo) {
				if (auto* v = FindVideo(R[static_cast<std::size_t>(pg.cur)].showVideo)) {
					PlaySpan(*v, { 0, VideoLen(*v) }, v->name, true, true);
					return;
				}
			}
			ShowToast("Select a video to play it.");
			return;
		}
		// the page's own play row (the first play row)
		for (auto& r : R) {
			if (r.play && r.enter) {
				r.enter();
				return;
			}
		}
		ShowToast("Nothing to play on this page.");
	}

	void Director::MenuCommand(Cmd c)
	{
		auto R = Rows();
		auto& pg = Top();
		std::vector<int> sel;
		for (std::size_t i = 0; i < R.size(); ++i) {
			if (R[i].Selectable()) {
				sel.push_back(static_cast<int>(i));
			}
		}
		Row* r = (pg.cur >= 0 && pg.cur < static_cast<int>(R.size())) ? &R[static_cast<std::size_t>(pg.cur)] : nullptr;
		const long pos = static_cast<long>(std::ranges::find(sel, pg.cur) - sel.begin());
		bool edited = false;
		if (pg.type == PageType::Rename) {  // B deletes, X saves, Y capitals
			if (c == Cmd::Back) {
				TypeText("\b");
				return;
			}
			if (c == Cmd::Play) {
				SaveRename();
				return;
			}
			if (c == Cmd::Strip) {
				_caps = !_caps;
				return;
			}
		}
		switch (c) {
		case Cmd::Up:
		case Cmd::Down:
			if (!sel.empty()) {
				const long np = std::clamp(pos + (c == Cmd::Up ? -1L : 1L), 0L, static_cast<long>(sel.size()) - 1);
				pg.cur = sel[static_cast<std::size_t>(np)];
			}
			_confirmDelete = false;
			break;
		case Cmd::Left:
		case Cmd::Right:
		case Cmd::AltLeft:
		case Cmd::AltRight: {
			const int d = (c == Cmd::Left || c == Cmd::AltLeft) ? -1 : 1;
			const bool alt = c == Cmd::AltLeft || c == Cmd::AltRight;
			if (r && alt && r->alt) {
				r->alt(d);
				edited = true;
			} else if (r && r->lr) {
				r->lr(d);
				edited = true;
			}
			break;
		}
		case Cmd::Accept:
			if (r && r->enter) {
				const bool wasConfirm = _confirmDelete;
				r->enter();
				edited = true;
				if (wasConfirm) {
					_confirmDelete = false;
				}
			}
			break;
		case Cmd::Delete:
			if (r && r->del) {
				r->del();
				edited = true;
			}
			break;
		case Cmd::Back:
			GoBack();
			break;
		case Cmd::PrevPage:
		case Cmd::NextPage:
			Sibling(c == Cmd::PrevPage ? -1 : 1, nullptr, nullptr, true);
			break;
		case Cmd::Play:
			PlayPage();
			break;
		case Cmd::Strip:
			EnterStrip();
			break;
		default:
			break;
		}
		(void)edited;  // Command saves the page's video when the videos changed
	}

	// ---------- strip ----------

	Video* Director::StripVideo(const std::vector<Row>& rows)
	{
		const auto& pg = _stack.back();
		if (pg.cur >= 0 && pg.cur < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(pg.cur)].showVideo) {
			return FindVideo(rows[static_cast<std::size_t>(pg.cur)].showVideo);
		}
		return PageVideo();
	}

	std::vector<Director::StripItem> Director::StripItems(Video& v, int level)
	{
		std::vector<StripItem> out;
		const auto S = MakeSpans(v);
		for (std::size_t ai = 0; ai < v.animations.size(); ++ai) {
			const auto& a = v.animations[ai];
			if (level == 0) {
				out.push_back({ S.anims[ai], ai, -1, -1, 0, a.name + kDot + Fmt(AnimLen(a)) });
				continue;
			}
			for (std::size_t pi = 0; pi < a.parts.size(); ++pi) {
				const auto& sp = S.parts[ai][pi];
				if (!sp) {
					continue;
				}
				const auto& p = a.parts[pi];
				if (level == 1) {
					out.push_back({ *sp, ai, static_cast<long>(pi), -1, 0, PartName(a, pi) + " of " + a.name + kDot + Sec(PartLen(p)) });
				} else if (level == 2) {
					const auto cuts = CutTimes(p);
					for (std::size_t ci = 0; ci < p.cameras.size(); ++ci) {
						out.push_back({ S.cams[ai][pi][ci], ai, static_cast<long>(pi), static_cast<long>(ci), 0,
							"Camera " + std::to_string(ci + 1) + " of " + PartName(a, pi) + kDot +
								(ci == 0 ? std::string("starts the part") : "switches at " + Sec(cuts[ci])) });
					}
				} else {
					for (const auto& ch : p.changes) {
						const double t = sp->first + ch.at;
						out.push_back({ { t, t }, ai, static_cast<long>(pi), -1, ch.id,
							"Speed change in " + PartName(a, pi) + " at " + Sec(ch.at) + kDot + "speed " + std::to_string(ch.speed + 1) });
					}
				}
			}
		}
		return out;
	}

	void Director::EnterStrip()
	{
		auto R = Rows();
		auto* v = StripVideo(R);
		if (!v) {
			ShowToast("Open a video first.");
			return;
		}
		if (v->animations.empty()) {
			ShowToast("This video is empty.");
			return;
		}
		_stripFocus = true;
		_stripVid = v->id;
		const auto& pg = Top();
		_stripLevel = pg.type == PageType::Cam ? 2 : pg.type == PageType::Change ? 3 : pg.type == PageType::Part ? 1 : pg.type == PageType::Anim ? 0 : 1;
		_stripIdx = 0;
		const auto items = StripItems(*v, _stripLevel);
		for (std::size_t i = 0; i < items.size(); ++i) {
			const auto& it = items[i];
			const bool match = (pg.type == PageType::Anim && it.ai == static_cast<std::size_t>(AnimIndex(v, pg.aid))) ||
			                   (pg.type == PageType::Part && it.ai == static_cast<std::size_t>(AnimIndex(v, pg.aid)) && it.pi == static_cast<long>(pg.pi)) ||
			                   (pg.type == PageType::Cam && it.ci >= 0 && v->animations[it.ai].id == pg.aid && it.pi == static_cast<long>(pg.pi) &&
									   v->animations[it.ai].parts[static_cast<std::size_t>(it.pi)].cameras[static_cast<std::size_t>(it.ci)].id == pg.cid) ||
			                   (pg.type == PageType::Change && it.chid == pg.chid);
			if (match) {
				_stripIdx = static_cast<int>(i);
			}
		}
		Log("strip: focus, level " + std::to_string(_stripLevel) + " item " + std::to_string(_stripIdx));
	}

	void Director::OpenItem(Video& v, const StripItem& it)
	{
		long vi = 0;
		for (std::size_t i = 0; i < _videos.size(); ++i) {
			if (_videos[i].id == v.id) {
				vi = static_cast<long>(i);
			}
		}
		const auto aid = v.animations[it.ai].id;
		_stack = { Page{ .type = PageType::Home, .cur = static_cast<int>(vi) }, Page{ .type = PageType::Video, .vid = v.id },
			Page{ .type = PageType::Anim, .vid = v.id, .aid = aid } };
		if (it.pi >= 0) {
			if (v.animations[it.ai].parts.size() > 1) {  // a one-part animation shows its part on the animation page
				_stack.push_back(Page{ .type = PageType::Part, .vid = v.id, .aid = aid, .pi = static_cast<std::size_t>(it.pi) });
			}
			if (it.ci >= 0) {
				const auto cid = v.animations[it.ai].parts[static_cast<std::size_t>(it.pi)].cameras[static_cast<std::size_t>(it.ci)].id;
				_stack.push_back(Page{ .type = PageType::Cam, .vid = v.id, .aid = aid, .pi = static_cast<std::size_t>(it.pi), .cid = cid });
			} else if (it.chid) {
				_stack.push_back(Page{ .type = PageType::Change, .vid = v.id, .aid = aid, .pi = static_cast<std::size_t>(it.pi), .chid = it.chid });
			}
		}
		_stripFocus = false;
		Log("strip: open " + it.label);
	}

	void Director::StripCommand(Cmd c)
	{
		auto* v = FindVideo(_stripVid);
		if (!v) {
			_stripFocus = false;
			return;
		}
		auto items = StripItems(*v, _stripLevel);
		const int n = static_cast<int>(items.size());
		_stripIdx = n ? std::clamp(_stripIdx, 0, n - 1) : 0;
		switch (c) {
		case Cmd::Left:
		case Cmd::Right:
		case Cmd::AltLeft:
		case Cmd::AltRight:
			if (n) {
				_stripIdx = std::clamp(_stripIdx + ((c == Cmd::Left || c == Cmd::AltLeft) ? -1 : 1), 0, n - 1);
			}
			break;
		case Cmd::Up:
		case Cmd::Down: {
			const double t = n ? items[static_cast<std::size_t>(_stripIdx)].span.first : 0;
			_stripLevel = std::clamp(_stripLevel + (c == Cmd::Up ? -1 : 1), 0, 3);
			items = StripItems(*v, _stripLevel);
			// the item at the same time, or the nearest one
			_stripIdx = 0;
			double best = 1e18;
			for (std::size_t i = 0; i < items.size(); ++i) {
				const auto& s = items[i].span;
				const double dist = (t >= s.first && t < std::max(s.second, s.first + 1e-6)) ? 0 : std::min(std::abs(s.first - t), std::abs(s.second - t));
				if (dist < best - 1e-9) {
					best = dist;
					_stripIdx = static_cast<int>(i);
				}
			}
			break;
		}
		case Cmd::PrevPage:
		case Cmd::NextPage: {
			if (!n) {
				break;
			}
			const int d = c == Cmd::PrevPage ? -1 : 1;
			const auto it = items[static_cast<std::size_t>(_stripIdx)];
			auto& a = v->animations[it.ai];
			if (_stripLevel == 0) {
				if (MoveIn(v->animations, it.ai, d)) {
					_stripIdx += d;
					Dirty(v->id);
					Log("strip: moved animation " + a.name);
				} else {
					ShowToast(d < 0 ? "Already first." : "Already last.");
				}
			} else if (_stripLevel == 1) {
				ShowToast("Parts keep their order. Tick them on the animation page.");
			} else if (_stripLevel == 2) {
				auto& p = a.parts[static_cast<std::size_t>(it.pi)];
				if (it.ci == 0) {
					ShowToast("Camera 1 starts the part. Select Camera 2 or later.");
				} else if (MoveCut(p, static_cast<std::size_t>(it.ci), d)) {
					Dirty(v->id);
					Log("strip: moved cut of Camera " + std::to_string(it.ci + 1) + " to " + Sec(CamSpan(p, static_cast<std::size_t>(it.ci)).first));
				} else {
					ShowToast("A camera is at least 0.5 s long.");
				}
			} else {
				auto& p = a.parts[static_cast<std::size_t>(it.pi)];
				if (MoveChange(p, it.chid, d)) {
					Dirty(v->id);
					// keep the same change selected: its index can change after sorting
					items = StripItems(*v, _stripLevel);
					for (std::size_t i = 0; i < items.size(); ++i) {
						if (items[i].chid == it.chid) {
							_stripIdx = static_cast<int>(i);
						}
					}
					Log("strip: moved speed change to " + Sec(FindChange(p, it.chid)->at));
				} else {
					ShowToast("It cannot move further.");
				}
			}
			break;
		}
		case Cmd::Accept:
			if (n) {
				OpenItem(*v, items[static_cast<std::size_t>(_stripIdx)]);
			}
			break;
		case Cmd::Play:
			if (n) {
				const auto& it = items[static_cast<std::size_t>(_stripIdx)];
				auto span = it.span;
				if (it.chid) {  // a speed change: play its part
					const auto S = MakeSpans(*v);
					span = *S.parts[it.ai][static_cast<std::size_t>(it.pi)];
				}
				PlaySpan(*v, span, it.label);
			}
			break;
		case Cmd::Strip:
		case Cmd::Back:
			_stripFocus = false;
			Log("strip: back to the menu");
			break;
		default:
			break;
		}
	}

	// ---------- per frame ----------

	void Director::Update(double dt)
	{
		if (_player.Active()) {
			_player.Update(_host, dt);
			if (!_player.Active() && _player.lastStopReason == "done") {
				ShowToast("Done.");
			}
		}
		if (_toastLeft > 0) {
			_toastLeft -= dt;
			if (_toastLeft <= 0) {
				_toast.clear();
			}
		}
		if (!_dirty.empty()) {
			_saveIn -= dt;
			if (_saveIn <= 0) {
				FlushSaves();
			}
		}
	}

	// ---------- view ----------

	std::string Director::Keys(std::string s) const
	{
		if (padHints) {
			s = Replace(s, "{A}", "A:");
			s = Replace(s, "{B}", "B:");
			s = Replace(s, "{X}", "X:");
			s = Replace(s, "{Y}", "Y:");
			s = Replace(s, "{LR}", "Left/Right:");
			s = Replace(s, "{UD}", "Up/Down:");
			s = Replace(s, "{LBRB}", "LB/RB:");
			s = Replace(s, "{START}", "Start:");
		} else {
			s = Replace(s, "{A}", "Enter:");
			s = Replace(s, "{B}", "Backspace:");
			s = Replace(s, "{X}", "Space:");
			s = Replace(s, "{Y}", "Tab:");
			s = Replace(s, "{LR}", "Left/Right:");
			s = Replace(s, "{UD}", "Up/Down:");
			s = Replace(s, "{LBRB}", "Q/E:");
			s = Replace(s, "{START}", closeKeyName + ":");
		}
		return s;
	}

	std::string Director::Hint(const Row* r)
	{
		if (_player.Active()) {
			return Keys("{X} pause / resume   {B} stop   {START} hide / show the window");
		}
		if (_stripFocus) {
			return Keys("{LR} select   {UD} level   {LBRB} move in time   {A} open   {X} play   {Y} menu");
		}
		if (Top().type == PageType::Rename) {
			return r && !r->hint.empty() ? r->hint : "";
		}
		std::string h = r && !r->hint.empty() ? r->hint : (r && r->enter ? "{A} press" : "");
		std::string s = h;
		if (Top().type != PageType::Home && Top().type != PageType::PickVideo && Top().type != PageType::PickPlace) {
			s += "   {X} play";
		}
		s += "   {Y} strip";
		if (_stack.size() > 1) {
			s += "   {B} back";
		}
		return Keys(s);
	}

	View Director::BuildView()
	{
		View vw;
		auto R = Rows();
		auto& pg = Top();
		vw.window = _open;
		vw.menuFocus = !_stripFocus;
		vw.busy = _player.Active();
		vw.toast = _toast;
		for (const auto& p : _stack) {
			vw.crumb.push_back(CrumbOf(p));
		}
		if (_stack.size() > 1 && !vw.busy) {
			const bool picking = pg.type == PageType::PickVideo || pg.type == PageType::PickPlace;
			vw.backIsCancel = picking || pg.type == PageType::Rename;
			vw.back = picking ? "Cancel adding" : pg.type == PageType::Rename ? "Cancel renaming" : "Back to " + CrumbOf(_stack[_stack.size() - 2]);
			if (pg.type == PageType::Rename) {
				vw.backKeys = "Cancel key / Esc";
			}
		}
		if (!vw.busy) {
			Sibling(0, &vw.prevName, &vw.nextName, false);
		}
		for (std::size_t i = 0; i < R.size(); ++i) {
			const auto& r = R[i];
			vw.rows.push_back({ r.kind, r.icon, r.label, r.sub, r.val, r.pre, r.at, r.speed, r.opens, r.play, r.off, r.checked,
				static_cast<int>(i) == pg.cur, static_cast<bool>(r.lr), r.danger, r.keys, r.keySel, r.big });
		}
		vw.sel = pg.cur;
		const Row* cur = (pg.cur >= 0 && pg.cur < static_cast<int>(R.size())) ? &R[static_cast<std::size_t>(pg.cur)] : nullptr;
		vw.desc = cur ? cur->desc : "";
		if (_stripFocus) {
			vw.desc = "";
		}
		vw.hint = Hint(cur);

		if (_player.Active()) {
			vw.playing = true;
			vw.paused = _player.Paused();
			vw.playLabel = _player.Label();
			vw.playCam = _player.CameraName();
			vw.speed = _player.Speed();
			vw.nSpeeds = _player.NSpeeds();
			vw.playTime = Fmt(_player.Time() - _player.From()) + " / " + Fmt(_player.To() - _player.From());
		}

		// strip
		Video* v = _player.Active() ? FindVideo(_player.VideoId()) : (_stripFocus ? FindVideo(_stripVid) : StripVideo(R));
		if (!v || !_open) {
			return vw;
		}
		const auto S = MakeSpans(*v);
		vw.strip = true;
		vw.stripFocus = _stripFocus;
		vw.total = std::max(S.total, 1.0);
		vw.stripTitle = v->name + kDot + Fmt(S.total);
		Span hi{ 0, S.total };
		if (_stripFocus) {
			const auto items = StripItems(*v, _stripLevel);
			static const char* levels[] = { "Animation", "Part", "Camera", "Speed change" };
			if (items.empty()) {
				vw.stripLevel = std::string(levels[_stripLevel]) + ": none in this video";
				hi = { 0, 0 };
			} else {
				const auto& it = items[static_cast<std::size_t>(std::clamp(_stripIdx, 0, static_cast<int>(items.size()) - 1))];
				vw.stripLevel = _stripLevel == 0 ? "Animation: " + it.label : it.label;
				hi = it.span;
				vw.selPoint = _stripLevel == 3;
			}
		} else if (cur && cur->showVideo) {
			hi = { 0, S.total };
		} else if (cur && cur->span) {
			hi = *cur->span;
		} else {
			auto* a = FindAnim(v, pg.aid);
			const long ai = AnimIndex(v, pg.aid);
			if (pg.type == PageType::Anim && ai >= 0) {
				hi = S.anims[static_cast<std::size_t>(ai)];
			} else if ((pg.type == PageType::Part || pg.type == PageType::Change) && ai >= 0 && S.parts[static_cast<std::size_t>(ai)][pg.pi]) {
				hi = *S.parts[static_cast<std::size_t>(ai)][pg.pi];
			} else if (pg.type == PageType::Cam && a && ai >= 0 && S.parts[static_cast<std::size_t>(ai)][pg.pi]) {
				const auto ci = CamIndex(a->parts[pg.pi], pg.cid);
				if (ci >= 0) {
					hi = S.cams[static_cast<std::size_t>(ai)][pg.pi][static_cast<std::size_t>(ci)];
				}
			}
		}
		vw.selSpan = hi;
		for (std::size_t ai = 0; ai < v->animations.size(); ++ai) {
			const auto sp = S.anims[ai];
			if (sp.second > sp.first) {
				vw.names.push_back({ v->animations[ai].name, sp.first, sp.second, true });
			}
		}
		for (const auto& seg : S.list) {
			const auto& a = v->animations[seg.ai];
			const auto& p = a.parts[seg.pi];
			vw.segs.push_back({ seg.start, seg.end, static_cast<int>(seg.ai % 2), seg.start < hi.second + 1e-9 && seg.end > hi.first - 1e-9 });
			if (!Eq(S.anims[seg.ai].first, seg.start)) {
				vw.names.push_back({ PartNameLower(a, seg.pi), seg.start, seg.end, false });
			}
			const auto cuts = CutTimes(p);
			for (std::size_t i = 1; i < cuts.size(); ++i) {
				vw.cuts.push_back(seg.start + cuts[i]);
			}
			for (const auto& ch : p.changes) {
				vw.markers.push_back(seg.start + ch.at);
			}
			// speed line: one piece per stretch of the same speed
			double x0 = 0;
			int s0 = SpeedAt(p, 0);
			const double len = seg.end - seg.start;
			auto frac = [&](int s) { return p.nSpeeds <= 1 ? 0.0 : static_cast<double>(s) / (p.nSpeeds - 1); };
			for (double x = 0.5; x < len - 1e-9; x += 0.5) {
				const int s = SpeedAt(p, x);
				if (s != s0) {
					vw.speeds.push_back({ seg.start + x0, seg.start + x, frac(s0) });
					x0 = x;
					s0 = s;
				}
			}
			vw.speeds.push_back({ seg.start + x0, seg.end, frac(s0) });
		}
		if (_player.Active()) {
			vw.head = _player.Time();
		}
		return vw;
	}
}
