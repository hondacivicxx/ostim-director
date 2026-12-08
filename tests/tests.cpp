// Native tests of the Director core: timing rules, files, scene chains, player, and the
// acceptance checklist of PLAN.md driven by pad commands only.
// Build and run: tests/run-tests.sh

#include "Director.h"
#include "Layout.h"
#include "Model.h"
#include "Player.h"
#include "SceneDB.h"
#include "VideoIO.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace dir;
namespace fs = std::filesystem;

static int g_pass = 0, g_fail = 0;
static void ok(bool c, const std::string& name)
{
	std::printf("%s %s\n", c ? "PASS" : "FAIL", name.c_str());
	(c ? g_pass : g_fail)++;
}

static std::string Here() { return fs::path(__FILE__).parent_path().string(); }

// ---------- fake game ----------
struct FakeHost : Host
{
	SceneDB db;
	std::string scene = "TestAnim-2";
	int actors = 2;
	std::vector<std::string> events;
	fs::path dir;
	int captures = 0;
	bool freeCam = true;
	bool verbose = false;

	std::string CurrentScene() override { return scene; }
	bool CanPlay(const Animation& a, std::string& why) override
	{
		const auto* s = a.parts.empty() ? nullptr : db.Get(a.parts[0].scene);
		if (s && s->nActors != actors) {
			why = "needs " + std::to_string(s->nActors) + " actors";
			return false;
		}
		return true;
	}
	void WarpTo(const std::string& s) override { events.push_back("warp " + s); scene = s; }
	void SetSpeed(int s) override { events.push_back("speed " + std::to_string(s)); }
	void SetCamera(const Camera* c) override
	{
		events.push_back(c ? "cam " + std::to_string(static_cast<int>(c->pos[0])) : "cam none");
	}
	void SetFx(Fx f, double amount) override { fx.emplace_back(f, amount); }
	std::vector<Camera> moves;  // not in events: every frame
	void MoveCamera(const Camera& c) override { moves.push_back(c); }
	std::vector<std::pair<Fx, double>> fx;  // not in events: it changes every frame
	bool firstPerson = false;
	std::optional<Camera> CaptureFirstPerson(std::string& why) override
	{
		if (!firstPerson) {
			why = "First person is now on. Look where you want, then press again.";
			firstPerson = true;
			return std::nullopt;
		}
		Camera c;
		c.yaw = -15;
		c.pitch = 10;
		c.fov = 80;
		return c;
	}
	void PlayBegin() override { events.push_back("begin"); }
	void PlayEnd() override { events.push_back("end"); }
	void Notice(const std::string& t) override { events.push_back("notice " + t); }
	void Log(const std::string& t) override
	{
		if (verbose) {
			std::printf("  log: %s\n", t.c_str());
		}
	}
	SceneDB& Scenes() override { return db; }
	double capPitch = 0;  // what the free cam says its tilt is
	std::optional<Camera> CaptureView(std::string& why) override
	{
		if (!freeCam) {
			why = "Free cam is now on. Find your view, then press again.";
			freeCam = true;
			return std::nullopt;
		}
		Camera c;
		c.pos = { 10.0 * ++captures, 20, 30 };
		c.yaw = 45;
		c.pitch = capPitch;
		return c;
	}
	void ShowCamera(const Camera& c) override { events.push_back("show " + std::to_string(static_cast<int>(c.pos[0]))); }
	void SaveVideo(Video& v) override
	{
		std::string e;
		if (!dir::SaveVideo(dir, v, e)) {
			std::printf("  save error %s\n", e.c_str());
		}
	}
	void RemoveVideo(const Video& v) override
	{
		std::string e;
		dir::RemoveVideo(dir, v, e);
	}
	int defaultsSaved = 0;
	Defaults savedDefaults;
	void SaveDefaults(const Defaults& d) override
	{
		++defaultsSaved;
		savedDefaults = d;
	}
	bool Saw(const std::string& e) const
	{
		for (const auto& x : events) {
			if (x == e) {
				return true;
			}
		}
		return false;
	}
};

static Part MkPart(int nSpeeds, int speed, std::vector<double> cams, std::vector<std::pair<double, int>> changes = {})
{
	Part p;
	p.nSpeeds = nSpeeds;
	p.speed = speed;
	int k = 0;
	for (double s : cams) {
		Camera c;
		c.seconds = s;
		c.pos = { static_cast<double>(++k * 100), 0, 50 };
		p.cameras.push_back(c);
	}
	for (auto [at, sp] : changes) {
		p.changes.push_back({ at, sp });
	}
	SortChanges(p);
	return p;
}

// ---------- model ----------
static void TestModel()
{
	{
		auto p = MkPart(3, 0, { 3, 5, 4 }, { { 3, 1 } });
		ok(PartLen(p) == 12, "part length = sum of cameras");
		ok(CutTimes(p) == std::vector<double>({ 0, 3, 8 }), "cut times");
		ok(WhereIs(p, p.changes[0]) == "Cam 2 starts,", "where: on a cut");
		p.changes.push_back({ 4.5, 2 });
		SortChanges(p);
		ok(WhereIs(p, p.changes[1]) == "in Cam 2,", "where: inside a camera");
		ok(SpeedAt(p, 0) == 0 && SpeedAt(p, 3) == 1 && SpeedAt(p, 4.5) == 2 && SpeedAt(p, 11) == 2, "speed at time");
	}
	{
		// changes never share a time: moving skips a used time and stops at the part end
		auto p = MkPart(3, 0, {}, { { 5, 1 }, { 5.5, 2 } });
		p.seconds = 7;
		const auto id = p.changes[0].id;
		MoveChange(p, id, 1);
		ok(Eq(FindChange(p, id)->at, 6), "move skips a used time (5 -> 6)");
		MoveChange(p, id, 1);
		ok(Eq(FindChange(p, id)->at, 6.5), "move to 6.5 (= length - 0.5)");
		ok(!MoveChange(p, id, 1) && Eq(FindChange(p, id)->at, 6.5), "move stops at the part end");
		MoveChange(p, id, -1);
		MoveChange(p, id, -1);
		ok(Eq(FindChange(p, id)->at, 5), "move back skips 5.5");
	}
	{
		auto p = MkPart(3, 0, {});
		p.seconds = 20;
		const auto id = AddChange(p);
		ok(id && Eq(FindChange(p, *id)->at, 10), "add change: middle of a part with no cameras");
		ok(FindChange(p, *id)->speed == 1, "add change: next speed");
		const auto id2 = AddChange(p);
		ok(id2 && Eq(FindChange(p, *id2)->at, 10.5), "second add: next free time");
		SetPartSeconds(p, -11);  // 20 -> 9: changes pulled in
		ok(Eq(p.seconds, 9) && p.changes.size() == 2 && Eq(p.changes[1].at, 8.5) && Eq(p.changes[0].at, 8), "shorter part pulls changes in");
		p.seconds = 1;
		FitChanges(p);
		ok(p.changes.size() == 1 && Eq(p.changes[0].at, 0.5), "a shorter part drops changes that collide");
	}
	{
		// the first new camera takes the part length
		auto p = MkPart(3, 0, {});
		p.seconds = 20;
		p.changes.push_back({ 7, 2 });
		Camera c;
		c.seconds = 3;
		AddCamera(p, c);
		ok(p.cameras.size() == 1 && Eq(p.cameras[0].seconds, 20) && Eq(p.changes[0].at, 7), "first camera takes the part length, nothing moves");
		AddCamera(p, c);
		ok(Eq(PartLen(p), 23) && Eq(p.cameras[1].seconds, 3), "next camera 3 s");
	}
	{
		// a change on a cut moves with its camera
		auto p = MkPart(3, 0, { 3, 5, 4 }, { { 3, 1 }, { 4, 2 }, { 8, 0 } });
		SetCamLength(p, 0, 2);  // cam 1: 3 -> 4: cuts 4, 9
		ok(Eq(p.changes[0].at, 4) || Eq(p.changes[0].at, 3.5), "length: change on cut 2 follows");
		bool on9 = false;
		for (auto& ch : p.changes) {
			on9 |= Eq(ch.at, 9) && ch.speed == 0;
		}
		ok(on9, "length: change on cut 3 follows (8 -> 9)");
		ok(p.changes.size() == 3, "length: no change lost");
	}
	{
		auto p = MkPart(3, 0, { 3, 5, 4 }, { { 3, 1 }, { 8, 2 } });
		ok(MoveCut(p, 1, 1) && Eq(p.cameras[0].seconds, 3.5) && Eq(p.cameras[1].seconds, 4.5), "switches at: +0.5 moves one cut, part length stays");
		ok(Eq(PartLen(p), 12) && Eq(p.changes[0].at, 3.5) && Eq(p.changes[1].at, 8), "switches at: the cut's change moves with it, others stay");
		for (int i = 0; i < 20; ++i) {
			MoveCut(p, 1, -1);
		}
		ok(Eq(p.cameras[0].seconds, 0.5) && !MoveCut(p, 1, -1), "switches at: a camera keeps at least 0.5 s");
		ok(!MoveCut(p, 0, 1), "camera 1 has no cut to move");
	}
	{
		auto p = MkPart(3, 0, { 3, 5, 4 }, { { 3, 1 } });
		const auto c2 = p.cameras[1].id;
		MoveCamera(p, 1, 1);  // order 1, 3, 2: camera 2 now starts at 7
		ok(p.cameras[2].id == c2 && Eq(p.changes[0].at, 7), "move camera: its cut change follows");
		MoveCamera(p, 2, -1);
		MoveCamera(p, 1, -1);  // camera 2 is now first
		ok(p.cameras[0].id == c2 && Eq(p.changes[0].at, 3), "camera becomes Camera 1: change stays at its time");
	}
	{
		auto p = MkPart(3, 0, { 3, 5, 4 }, { { 3, 1 }, { 11, 2 } });
		DeleteCamera(p, 1);  // 3 + 4: cut at 3 is now camera 3's
		ok(Eq(PartLen(p), 7) && p.changes.size() == 2 && Eq(p.changes[1].at, 6.5), "delete camera: changes fit the shorter part");
	}
	{
		auto p = MkPart(3, 0, { 3, 5 });
		SetCutSpeed(p, 1, 1);
		ok(p.changes.size() == 1 && Eq(p.changes[0].at, 3) && p.changes[0].speed == 0, "speed at this cut: no change -> 1");
		SetCutSpeed(p, 1, 1);
		SetCutSpeed(p, 1, 1);
		SetCutSpeed(p, 1, 1);
		ok(p.changes[0].speed == 2, "speed at this cut: clamped at the top");
		for (int i = 0; i < 5; ++i) {
			SetCutSpeed(p, 1, -1);
		}
		ok(p.changes.empty(), "speed at this cut: down to no change");
	}
	{
		auto p = MkPart(3, 0, { 3, 5 });
		const auto [c0, c1] = CamSpan(p, 1);
		const auto id = AddChange(p, c0 + 0.5, c1 - 0.5);
		ok(id && FindChange(p, *id)->at > 3 && FindChange(p, *id)->at < 8, "add change in a camera: inside it");
		for (int i = 0; i < 30; ++i) {
			MoveChange(p, *id, 1, c0 + 0.5, c1 - 0.5);
		}
		ok(Eq(FindChange(p, *id)->at, 7.5), "change in a camera cannot leave the camera");
	}
	ok(Fmt(75) == "1:15" && Fmt(5.4) == "0:05", "time format");
}

// ---------- files ----------
static void TestTransitions()
{
	Video v;
	Animation a;
	a.parts.push_back(MkPart(1, 0, { 3, 4, 1 }));
	a.parts.push_back(MkPart(1, 0, { 5 }));
	auto& c = a.parts[0].cameras;
	c[1].fx = Fx::Fade;  // cut at 3, 1 s long
	c[2].fx = Fx::Blur;
	c[2].fxSeconds = 4;  // cut at 7, but Camera 3 is 1 s long: 0.5 s each side
	a.parts[1].cameras[0].fx = Fx::Whip;  // cut at 8 into the next part
	v.animations.push_back(a);
	const auto S = MakeSpans(v);
	ok(Eq(FxAt(v, S, 2.4).amount, 0) && Eq(FxAt(v, S, 3).amount, 1) && FxAt(v, S, 3).fx == Fx::Fade, "fade: full at the cut, off 0.5 s before");
	ok(Eq(FxAt(v, S, 2.75).amount, 0.5) && Eq(FxAt(v, S, 3.25).amount, 0.5), "fade: half way at 0.25 s each side");
	ok(Eq(FxAt(v, S, 6.75).amount, 0.5) && FxAt(v, S, 6.75).fx == Fx::Blur && Eq(FxAt(v, S, 6.4).amount, 0), "a short camera makes the transition shorter");
	ok(FxAt(v, S, 8).fx == Fx::Whip && Eq(FxAt(v, S, 8).amount, 1), "a transition into the next part");
	v.animations[0].parts[1].cameras[0].fxStrength = 0.4;
	v.animations[0].parts[0].cameras[1].fxStrength = 0.4;  // fade: strength is not used
	ok(Eq(FxAt(v, S, 8).amount, 0.4) && Eq(FxAt(v, S, 3).amount, 1), "effect strength scales blur, not fade");
	ok(Eq(FxAt(v, S, 0).amount, 0) && Eq(FxAt(v, S, 5).amount, 0), "no transition: nothing");
	ok(std::string(FxName(Fx::Fade)) == "Fade to black" && FxFromKey("dream") == Fx::Dream && FxFromKey("bad") == Fx::Cut, "transition names and keys");
	ok(std::string(FxName(Fx::White)) == "Fade to white" && FxFromKey("white") == Fx::White && FxIsFade(Fx::White) && !FxHasStrength(Fx::White),
		"fade to white: name, key, no strength");

	// hold: cut at 3, fade 1 s (0.5 each side), hold 1.5 s
	Video hv;
	Animation ha;
	ha.parts.push_back(MkPart(1, 0, { 3, 4 }));
	ha.parts[0].cameras[1].fx = Fx::White;
	ha.parts[0].cameras[1].fxHold = 1.5;
	hv.animations.push_back(ha);
	const auto HS = MakeSpans(hv);
	ok(Eq(FxAt(hv, HS, 2.75).amount, 0.5) && FxAt(hv, HS, 2.75).fx == Fx::White, "hold: fades out as before the cut");
	ok(Eq(FxAt(hv, HS, 3).amount, 1) && Eq(FxAt(hv, HS, 4).amount, 1) && Eq(FxAt(hv, HS, 4.5).amount, 1), "hold: full from the cut to cut + hold");
	ok(Eq(FxAt(hv, HS, 4.75).amount, 0.5) && Eq(FxAt(hv, HS, 5.01).amount, 0), "hold: then fades in over half the length");
	ok(Eq(VideoLen(hv), 7), "hold: the video length stays the same");
	hv.animations[0].parts[0].cameras[1].fxHold = 5;  // camera is 4 s: hold + fade in must fit in it
	ok(Eq(FxAt(hv, HS, 6.5).amount, 1) && Eq(FxAt(hv, HS, 6.75).amount, 0.5), "hold: cut short to fit in the camera");
	hv.animations[0].parts[0].cameras[1].fx = Fx::Blur;
	ok(Eq(FxAt(hv, HS, 4).amount, 0), "hold: only for the fades");

	// start and end fades
	Video ev;
	ev.animations.push_back(ha);  // 7 s
	ev.fadeIn = { 2, false };
	ev.fadeOut = { 1, true };
	ok(Eq(EdgeFxAt(ev, 0, 7, 0, true, true).amount, 1) && EdgeFxAt(ev, 0, 7, 0, true, true).fx == Fx::Fade, "start fade: black at the start");
	ok(Eq(EdgeFxAt(ev, 0, 7, 1, true, true).amount, 0.5) && Eq(EdgeFxAt(ev, 0, 7, 2, true, true).amount, 0), "start fade: gone after its length");
	ok(Eq(EdgeFxAt(ev, 0, 7, 6.5, true, true).amount, 0.5) && EdgeFxAt(ev, 0, 7, 6.5, true, true).fx == Fx::White, "end fade: white, half way 0.5 s before the end");
	ok(Eq(EdgeFxAt(ev, 0, 7, 7, true, true).amount, 1), "end fade: full at the end");
	ok(Eq(EdgeFxAt(ev, 0, 7, 0, false, true).amount, 0) && Eq(EdgeFxAt(ev, 3, 7, 3, false, true).amount, 0), "start fade: off when the play does not use it");
	ok(Eq(EdgeFxAt(ev, 3, 7, 6.5, false, true).amount, 0.5), "end fade: works from the middle (from here to the end)");
}

static void TestMovement()
{
	Camera c;
	c.pos = { 0, 100, 50 };
	c.yaw = 170;
	c.pitch = -10;
	c.fov = 70;
	ok(Eq(CamAt(c, 0.5).pos[1], 100), "still camera: CamAt gives its own view");
	c.moving = true;
	c.endPos = { 100, 0, 50 };
	c.endYaw = -170;
	c.endPitch = 10;
	c.endFov = 50;
	c.smooth = false;
	auto m = CamAt(c, 0.5);
	ok(Eq(m.pos[0], 50) && Eq(m.pos[1], 50) && Eq(m.pitch, 0) && Eq(m.fov, 60), "steady: half way at half time");
	ok(Eq(std::abs(m.yaw), 180), "free cam turns the short way round (170 -> -170 through 180)");
	ok(Eq(CamAt(c, 0.25).pos[0], 25), "steady: same speed all the way");
	c.smooth = true;
	ok(Eq(CamAt(c, 0.5).pos[0], 50) && CamAt(c, 0.25).pos[0] < 20 && CamAt(c, 0.75).pos[0] > 80, "smooth: slow start and stop, half way at half time");
	ok(Eq(CamAt(c, 0).pos[0], 0) && Eq(CamAt(c, 1).pos[0], 100) && Eq(CamAt(c, 2).pos[0], 100), "start and end views, clamped past the end");
	ok(Eq(WrapDeg(350), -10) && Eq(WrapDeg(-190), 170) && Eq(WrapDeg(10), 10) && Eq(WrapDeg(720), 0), "WrapDeg: angles into -180..180");
	{
		Camera t = c;
		t.smooth = false;
		t.yaw = t.endYaw = 0;
		t.pitch = 350;  // = -10, as an older capture saved it
		t.endPitch = 10;
		ok(Eq(CamAt(t, 0.5).pitch, 0) && Eq(CamAt(t, 0).pitch, -10) && Eq(CamAt(t, 1).pitch, 10), "tilt 350 -> 10 goes the short way (no full spin)");
	}
	Camera f;
	f.firstPerson = true;
	f.moving = true;
	f.yaw = -30;
	f.endYaw = 30;
	f.smooth = false;
	ok(Eq(CamAt(f, 0.5).yaw, 0), "first person: the look turns straight across");
}

static void TestFiles(const fs::path& tmp)
{
	Video v;
	v.name = "Evening";
	Animation a;
	a.name = "Leito Doggy 2";
	auto p = MkPart(3, 1, { 3, 6 }, { { 3, 2 }, { 6.5, 1 } });
	p.scene = "LeitoDoggy2-1";
	p.cameras[1].firstPerson = true;
	p.cameras[1].fx = Fx::Whip;
	p.cameras[1].fxSeconds = 1.5;
	p.cameras[1].fxStrength = 0.6;
	p.tng = false;
	a.parts.push_back(p);
	Part off;
	off.scene = "LeitoDoggy2-5";
	off.on = false;
	a.parts.push_back(off);
	v.animations.push_back(a);
	std::string err;
	ok(SaveVideo(tmp, v, err) && fs::exists(tmp / "Evening.json"), "save writes Evening.json");
	std::vector<std::string> errs;
	auto all = LoadVideos(tmp, errs);
	ok(all.size() == 1 && errs.empty(), "load finds it");
	const auto& w = all[0];
	ok(w.name == "Evening" && w.animations.size() == 1 && w.animations[0].parts.size() == 2, "round trip: names and counts");
	const auto& q = w.animations[0].parts[0];
	ok(q.scene == "LeitoDoggy2-1" && q.speed == 1 && !q.tng && q.cameras.size() == 2 && Eq(q.cameras[1].seconds, 6), "round trip: part fields");
	ok(q.changes.size() == 2 && Eq(q.changes[0].at, 3) && q.changes[0].speed == 2, "round trip: speed changes");
	ok(!w.animations[0].parts[1].on, "round trip: parts that are off are kept");
	ok(!q.cameras[0].firstPerson && q.cameras[0].fx == Fx::Cut && q.cameras[1].firstPerson && q.cameras[1].fx == Fx::Whip && Eq(q.cameras[1].fxSeconds, 1.5) && Eq(q.cameras[1].fxStrength, 0.6),
		"round trip: first person and transition");
	{
		Video f = v;
		f.name = "Fades";
		f.fadeIn = { 1.5, true };
		f.fadeOut = { 3, false };
		f.animations[0].parts[0].cameras[0].fx = Fx::Fade;
		f.animations[0].parts[0].cameras[0].fxHold = 2.5;
		Video g;
		ok(FromJson(ToJson(f), g, err) && Eq(g.fadeIn.seconds, 1.5) && g.fadeIn.white && Eq(g.fadeOut.seconds, 3) && !g.fadeOut.white,
			"round trip: start and end fades");
		ok(g.animations[0].parts[0].cameras[0].fx == Fx::Fade && Eq(g.animations[0].parts[0].cameras[0].fxHold, 2.5), "round trip: hold");
		Video old;
		ok(FromJson(ToJson(v), old, err) && Eq(old.fadeIn.seconds, 0) && Eq(old.fadeOut.seconds, 0) && Eq(old.animations[0].parts[0].cameras[1].fxHold, 0),
			"old files: no fades, no hold");
		f.animations[0].parts[0].cameras[0].moving = true;
		f.animations[0].parts[0].cameras[0].smooth = false;
		f.animations[0].parts[0].cameras[0].endPos = { -40, 55, 12 };
		f.animations[0].parts[0].cameras[0].endYaw = 33;
		f.animations[0].parts[0].cameras[0].endFov = 45;
		ok(FromJson(ToJson(f), g, err) && g.animations[0].parts[0].cameras[0].moving && !g.animations[0].parts[0].cameras[0].smooth &&
			   Eq(g.animations[0].parts[0].cameras[0].endPos[1], 55) && Eq(g.animations[0].parts[0].cameras[0].endYaw, 33) && Eq(g.animations[0].parts[0].cameras[0].endFov, 45),
			"round trip: movement");
		ok(!old.animations[0].parts[0].cameras[0].moving, "old files: cameras are still");
		f.animations[0].parts[0].cameras[1].fx = Fx::White;
		ok(FromJson(ToJson(f), g, err) && g.animations[0].parts[0].cameras[1].fx == Fx::White, "round trip: fade to white");
	}
	{
		Defaults d;
		d.camSeconds = 4.5;
		d.fov = 55;
		d.fx = Fx::White;
		d.fxSeconds = 2;
		d.fxStrength = 0.3;
		d.fxHold = 1;
		ok(SaveDefaults(tmp / "settings" / "defaults.json", d, err), "defaults: save");
		const auto e = LoadDefaults(tmp / "settings" / "defaults.json");
		ok(Eq(e.camSeconds, 4.5) && Eq(e.fov, 55) && e.fx == Fx::White && Eq(e.fxSeconds, 2) && Eq(e.fxStrength, 0.3) && Eq(e.fxHold, 1), "defaults: round trip");
		const auto none = LoadDefaults(tmp / "settings" / "missing.json");
		ok(Eq(none.camSeconds, 3) && Eq(none.fov, 0) && none.fx == Fx::Cut, "defaults: no file gives the built-in values");
		d.fov = 0;
		ok(Eq(DefaultsFromJson(DefaultsToJson(d)).fov, 0), "defaults: game's zoom round trip");
		d.smooth = false;
		ok(!DefaultsFromJson(DefaultsToJson(d)).smooth && DefaultsFromJson("{}").smooth, "defaults: feel round trip, smooth without a value");
	}
	// the example from PLAN.md
	const std::string plan = R"({"name":"Evening","animations":[{"name":"Leito Doggy 2","parts":[
		{"scene":"LeitoDoggy2-1","on":true,"seconds":20,"speed":0,"tngPhysics":true,
		 "cameras":[{"seconds":3,"pos":[40,-80,90],"yaw":63,"pitch":-12,"fov":70},{"seconds":6,"pos":[-60,10,60],"yaw":-23,"pitch":-6,"fov":60}],
		 "speedChanges":[{"at":3,"speed":2},{"at":6.5,"speed":1}]},
		{"scene":"LeitoDoggy2-5","on":false,"seconds":20,"speed":0,"tngPhysics":true,"cameras":[]}]}]})";
	Video e;
	ok(FromJson(plan, e, err) && e.animations[0].parts[0].cameras[0].pos[1] == -80 && e.animations[0].parts[0].cameras[1].fov == 60, "reads the PLAN.md example");
	ok(!e.animations[0].parts[0].cameras[0].firstPerson && e.animations[0].parts[0].cameras[0].fx == Fx::Cut, "old files: view cameras, hard cuts");
	Video bad;
	ok(!FromJson("{\"name\":1", bad, err), "bad JSON is refused");
	std::ofstream(tmp / "broken.json") << "{oops";
	errs.clear();
	all = LoadVideos(tmp, errs);
	ok(all.size() == 1 && errs.size() == 1, "a broken file is skipped and named");
	fs::remove(tmp / "broken.json");
	ok(FileNameFor("A/B: c?") == "A_B_ c_.json", "file name is safe");
}

// ---------- scenes ----------
static void TestScenes(FakeHost& h)
{
	auto chain = h.db.Chain("TestAnim-3");
	ok(chain.size() == 5 && chain.front() == "TestAnim-1" && chain.back() == "TestAnim-5", "chain from a middle part: 5 parts");
	ok(h.db.Chain("TestAnim-5").size() == 5, "chain from the climax");
	ok(h.db.IsClimax("TestAnim-5") && !h.db.IsClimax("TestAnim-4"), "climax found");
	ok(h.db.Get("TestAnim-2")->nSpeeds == 3 && h.db.Get("testanim-2"), "speeds, case-insensitive ids");
	ok(h.db.Chain("Solo-1").size() == 1, "an animation with one part");
	// real scene files, if OSTIM_DIRECTOR_LEITO_SCENES names the scenes folder of "Leito's animations for OStim Standalone"
	const char* leitoEnv = getenv("OSTIM_DIRECTOR_LEITO_SCENES");
	const fs::path leito = leitoEnv ? leitoEnv : "";
	if (leitoEnv && fs::exists(leito)) {
		SceneDB real;
		real.AddRoot(leito);
		auto c = real.Chain("LeitoDoggy2-3");
		ok(c.size() == 5 && c[0] == "LeitoDoggy2-1" && real.IsClimax("LeitoDoggy2-5"), "real files: Leito Doggy 2 has parts 1-4 + climax");
		ok(real.Get("LeitoDoggy2-1")->name == "Leito Doggy 2", "real files: animation name");
	}
}

// ---------- player ----------
static void TestPlayerFx(FakeHost& h)
{
	Video v;
	v.name = "Fx";
	Animation a;
	a.name = "Test Anim";
	auto p = MkPart(3, 0, { 2, 2 });
	p.scene = "TestAnim-1";
	p.cameras[1].fx = Fx::Fade;
	p.cameras[1].firstPerson = true;
	a.parts = { p };
	v.animations = { a };
	h.fx.clear();
	Player pl;
	pl.Start(h, v, 0, VideoLen(v), "fx");
	double top = 0;
	for (int i = 0; i < 40 && pl.Active(); ++i) {
		pl.Update(h, 0.1);
		for (const auto& [f, x] : h.fx) {
			if (f == Fx::Fade) {
				top = std::max(top, x);
			}
		}
	}
	ok(!pl.Active() && top > 0.95, "player: the fade reaches black at the cut");
	ok(!h.fx.empty() && Eq(h.fx.back().second, 0), "player: the effect is off after the transition");
	h.fx.clear();
	pl.Start(h, v, 1.6, VideoLen(v), "fx");
	pl.Update(h, 0.2);  // 1.8 s: in the fade
	pl.Stop(h, "test");
	ok(!h.fx.empty() && h.fx.back().first == Fx::Cut && Eq(h.fx.back().second, 0), "player: stop turns the effect off");

	{
		Video mv = v;
		auto& mc = mv.animations[0].parts[0].cameras[1];  // 2..4 s
		mc.fx = Fx::Cut;
		mc.firstPerson = false;
		mc.moving = true;
		mc.smooth = false;
		mc.endPos = { mc.pos[0] + 100, 0, 50 };
		h.moves.clear();
		h.events.clear();
		pl.Start(h, mv, 0, VideoLen(mv), "move");
		for (int i = 0; i < 45 && pl.Active(); ++i) {
			pl.Update(h, 0.1);
			if (std::abs(pl.Time() - 3) < 0.01) {
				ok(!h.moves.empty() && Eq(h.moves.back().pos[0], mc.pos[0] + 50), "player: a moving camera is half way at half its time");
			}
		}
		ok(h.Saw("cam " + std::to_string(static_cast<int>(mc.pos[0]))) && h.moves.size() >= 15, "player: the cut lands on the start, then the view moves every frame");
		ok(!h.moves.empty() && h.moves.back().pos[0] > mc.pos[0] + 90, "player: it ends near the end view");
		h.moves.clear();
		mv.animations[0].parts[0].cameras[1].moving = false;
		pl.Start(h, mv, 0, VideoLen(mv), "still");
		for (int i = 0; i < 45 && pl.Active(); ++i) {
			pl.Update(h, 0.1);
		}
		ok(h.moves.empty(), "player: still cameras send no moves");
	}

	v.fadeIn = { 1, false };
	v.fadeOut = { 1, true };
	h.fx.clear();
	pl.Start(h, v, 0, VideoLen(v), "whole", true, true);
	ok(!h.fx.empty() && h.fx.front().first == Fx::Fade && Eq(h.fx.front().second, 1), "player: the whole video starts black");
	double white = 0;
	for (int i = 0; i < 45 && pl.Active(); ++i) {
		pl.Update(h, 0.1);
		for (const auto& [f, x] : h.fx) {
			if (f == Fx::White) {
				white = std::max(white, x);
			}
		}
	}
	ok(!pl.Active() && white > 0.85, "player: the whole video ends faded to white");
	h.fx.clear();
	pl.Start(h, v, 0, 1.5, "part");
	ok(h.fx.empty(), "player: a short play has no start fade");
	pl.Stop(h, "test");
}

static void TestPlayer(FakeHost& h)
{
	Video v;
	v.name = "P";
	Animation a;
	a.name = "Test Anim";
	auto p1 = MkPart(3, 0, { 3, 5 }, { { 3, 2 }, { 6, 1 } });
	p1.scene = "TestAnim-1";
	auto p2 = MkPart(3, 1, {});
	p2.scene = "TestAnim-2";
	p2.seconds = 4;
	p2.tng = false;
	auto p3 = MkPart(3, 0, { 2 });
	p3.scene = "TestAnim-3";
	p3.on = false;
	a.parts = { p1, p2, p3 };
	Animation trio;
	trio.name = "Trio";
	Part t;
	t.scene = "Trio-1";
	t.seconds = 5;
	trio.parts = { t };
	Animation solo;
	solo.name = "Solo";
	Part s;
	s.scene = "Solo-1";
	s.seconds = 2;
	solo.parts = { s };
	v.animations = { a, trio, solo };
	ok(Eq(VideoLen(v), 19), "video length counts only parts that are on");

	h.events.clear();
	h.scene = "TestAnim-1";
	Player pl;
	pl.Start(h, v, 0, VideoLen(v), "all");
	ok(h.Saw("begin") && !h.Saw("warp TestAnim-1") && h.Saw("cam 100") && h.Saw("speed 0"), "start: no warp when already there, camera 1, start speed");
	for (int i = 0; i < 29; ++i) {
		pl.Update(h, 0.1);  // 2.9 s
	}
	ok(!h.Saw("cam 200"), "no cut before 3 s");
	pl.Update(h, 0.1);
	ok(h.Saw("cam 200") && h.Saw("speed 2"), "hard cut at 3 s with its speed change");
	h.events.clear();
	for (int i = 0; i < 31; ++i) {
		pl.Update(h, 0.1);  // 6.1 s
	}
	ok(h.Saw("speed 1") && !h.Saw("cam 100"), "speed change inside a camera at 6 s");
	h.events.clear();
	pl.TogglePause(h);
	for (int i = 0; i < 50; ++i) {
		pl.Update(h, 0.1);
	}
	ok(h.events.empty() && pl.Paused(), "paused: time stands still");
	pl.TogglePause(h);
	for (int i = 0; i < 20; ++i) {
		pl.Update(h, 0.1);  // 8.1 s
	}
	ok(h.Saw("warp TestAnim-2") && h.Saw("cam none") && h.Saw("speed 1") && !h.Saw("tng off"), "part 2: warp, OStim camera, start speed, TNG value ignored");
	h.events.clear();
	for (int i = 0; i < 41; ++i) {
		pl.Update(h, 0.1);  // 12.2 s: past part 2, part 3 is off, trio skipped
	}
	ok(!h.Saw("warp TestAnim-3"), "part that is off does not play");
	ok(h.Saw("notice Skipped Trio: needs 3 actors") && h.Saw("warp Solo-1"), "animation for 3 actors is skipped with a notice");
	for (int i = 0; i < 30; ++i) {
		pl.Update(h, 0.1);
	}
	ok(!pl.Active() && h.Saw("end") && pl.lastStopReason == "done", "stops at the end, restores");

	// a span inside a part: starts with the right camera and speed
	h.events.clear();
	h.scene = "TestAnim-2";
	pl.Start(h, v, 4, 8, "camera 2");
	ok(h.Saw("warp TestAnim-1") && h.Saw("cam 200") && h.Saw("speed 2"), "play a camera: warp, its camera, speed at that time");
	pl.Stop(h, "test");
	ok(!pl.Active() && h.Saw("cam none"), "stop gives the camera back");

	// speed above the top is clamped
	Video c;
	Animation ca;
	auto cp = MkPart(2, 5, {});
	cp.scene = "TestAnim-1";
	cp.seconds = 2;
	ca.parts = { cp };
	c.animations = { ca };
	h.events.clear();
	pl.Start(h, c, 0, 2, "clamp");
	ok(h.Saw("speed 1"), "speed above the top speed is clamped");
	pl.Stop(h, "test");
}

// ---------- Director, pad only ----------
struct Pad
{
	Director& d;
	void Press(Cmd c) { d.Command(c); }
	int Cur() { return d.Stack().back().cur; }
	Row CurRow()
	{
		auto R = d.Rows();
		return R[static_cast<std::size_t>(Cur())];
	}
	std::string Label() { return CurRow().label; }
	// Moves the cursor with Up / Down to the first row whose label starts with text.
	bool Go(const std::string& text)
	{
		for (int i = 0; i < 80; ++i) {
			Press(Cmd::Up);
		}
		for (int i = 0; i < 80; ++i) {
			auto r = CurRow();
			if (r.label.rfind(text, 0) == 0 || (r.kind == Row::Kind::Change && ("chg " + r.at).rfind(text, 0) == 0)) {
				return true;
			}
			const int before = Cur();
			Press(Cmd::Down);
			if (Cur() == before) {
				break;
			}
		}
		std::printf("  (row \"%s\" not found)\n", text.c_str());
		return false;
	}
	bool Open(const std::string& text)
	{
		if (!Go(text)) {
			return false;
		}
		Press(Cmd::Accept);
		return true;
	}
	PageType Page() { return d.Stack().back().type; }
	std::string Back() { return d.BuildView().back; }
	std::string Crumb()
	{
		std::string s;
		for (auto& c : d.BuildView().crumb) {
			s += (s.empty() ? "" : " > ") + c;
		}
		return s;
	}
	std::string Val(const std::string& row)
	{
		Go(row);
		return CurRow().val;
	}
};

static Video DemoVideo(SceneDB& db, const std::string& name)
{
	Video v;
	v.name = name;
	Animation a;
	a.name = "Test Anim";
	for (int i = 1; i <= 5; ++i) {
		Part p;
		p.scene = "TestAnim-" + std::to_string(i);
		p.nSpeeds = db.Get(p.scene)->nSpeeds;
		p.climax = i == 5;
		p.on = i != 5;
		a.parts.push_back(p);
	}
	a.parts[0].cameras = MkPart(3, 0, { 3, 5, 4 }).cameras;
	a.parts[1].cameras = MkPart(3, 0, { 4, 6 }).cameras;
	a.parts[1].changes = { { 4, 2 }, { 7.5, 1 } };
	v.animations.push_back(a);
	Animation b = a;
	b.name = "Second Anim";
	b.id = NewId();
	v.animations.push_back(b);
	return v;
}

static void TestDirector(FakeHost& h)
{
	Director d(h);
	d.SetVideos({ DemoVideo(h.db, "Evening"), DemoVideo(h.db, "Short one") });
	Pad pad{ d };
	ok(!d.Owns(), "closed: Director does not own the pad");
	pad.Press(Cmd::Close);
	ok(d.IsOpen() && d.Owns(), "Start opens Director");

	// navigation
	ok(pad.Page() == PageType::Home && pad.Back().empty(), "Videos page has no back button");
	pad.Open("Evening");
	ok(pad.Page() == PageType::Video && pad.Crumb() == "Videos > Evening", "open a video, path");
	ok(pad.Back() == "Back to Videos", "back button names Videos");
	pad.Open("Test Anim");
	ok(pad.Page() == PageType::Anim && pad.Back() == "Back to Evening", "open an animation");
	pad.Open("Part 2");
	ok(pad.Page() == PageType::Part && pad.Back() == "Back to Test Anim", "open a part (A on its row)");
	pad.Open("Camera 2");
	ok(pad.Page() == PageType::Cam && pad.Crumb().ends_with("Part 2 > Camera 2"), "open a camera");
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Part, "B: camera -> part");
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Anim, "B: part -> animation");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Home, "B back to Videos");
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Home && d.IsOpen(), "B on Videos does nothing");

	// add flow from Videos + cancel
	pad.Open("Add the animation I'm in");
	ok(pad.Page() == PageType::PickVideo && pad.Back() == "Cancel adding", "add from Videos: which video, Cancel shown");
	pad.Open("Evening");
	ok(pad.Page() == PageType::PickPlace && pad.Back() == "Cancel adding", "then where");
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Home, "B on 'where' cancels to Videos");
	pad.Open("Add the animation I'm in");
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Home, "B on 'which video' cancels to Videos");
	pad.Open("Add the animation I'm in");
	pad.Open("Evening");
	pad.Open("After Test Anim");
	ok(pad.Page() == PageType::Anim && d.Videos()[0].animations.size() == 3 && d.Videos()[0].animations[1].name == "Test Anim" &&
		   d.Videos()[0].animations[1].parts.size() == 5,
		"add inserts at the chosen place and opens it");
	{
		auto& np = d.Videos()[0].animations[1].parts;
		ok(np[0].on && np[1].on && np[2].on && np[3].on && !np[4].on && np[4].climax, "new animation: parts 1-4 on, climax off");
		ok(Eq(np[4].seconds, 2), "climax part length = its scene length (OStim leaves it by itself)");
	}
	ok(pad.Crumb() == "Videos > Evening > Test Anim", "after add: path is Videos > video > animation");
	// add from a video page + cancel
	pad.Press(Cmd::Back);
	pad.Open("Add the animation I'm in");
	ok(pad.Page() == PageType::PickPlace, "add from a video: where");
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Video, "cancel returns to the video");
	pad.Open("Add the animation I'm in");
	pad.Open("At the start");
	ok(d.Videos()[0].animations.size() == 4 && pad.Page() == PageType::Anim, "add at the start");

	// ticks: Left / Right; the last ticked part cannot be unticked
	pad.Go("Part 1");
	pad.Press(Cmd::Right);
	ok(!pad.CurRow().checked, "Right unticks Part 1");
	pad.Press(Cmd::Left);
	ok(pad.CurRow().checked, "Left ticks it again");
	for (const char* n : { "Part 1", "Part 2", "Part 3" }) {
		pad.Go(n);
		pad.Press(Cmd::Right);
	}
	pad.Go("Part 4");
	pad.Press(Cmd::Right);
	ok(pad.CurRow().checked && d.Toast().find("Keep one part on") != std::string::npos, "the last ticked part stays on");

	// remove from video goes back to the video page
	pad.Open("Remove from video");
	ok(pad.Page() == PageType::Video && d.Videos()[0].animations.size() == 3, "Remove goes back to the Video page");

	// add: the end of the video is the first row; a one-part animation shows its part on its own page
	h.scene = "Solo-1";
	pad.Open("Add the animation I'm in");
	ok(pad.Page() == PageType::PickPlace && pad.Label() == "After Second Anim", "where: the cursor starts on the end of the video");
	pad.Press(Cmd::Accept);
	{
		auto& va = d.Videos()[0].animations;
		ok(va.size() == 4 && va.back().name == "Solo" && va.back().parts.size() == 1 && va.back().parts[0].on, "A adds at the end; the one part is on");
	}
	ok(pad.Page() == PageType::Anim && pad.Go("New camera from my view") && pad.Go("Length") && !pad.Go("TNG physics"), "one part: its rows are on the animation page");
	ok(!pad.Go("Part 1") && pad.Go("Play this animation") && !pad.Go("Play this part"), "one part: no tick row, no second play row");
	pad.Open("Remove from video");
	ok(pad.Page() == PageType::Video && d.Videos()[0].animations.size() == 3, "remove the one-part animation");
	h.scene = "TestAnim-2";

	// first-person camera and transitions, on Second Anim's Part 1
	auto secondCams = [&]() -> std::vector<Camera>& {
		for (auto& x : d.Videos()[0].animations) {
			if (x.name == "Second Anim") {
				return x.parts[0].cameras;
			}
		}
		std::abort();
	};
	pad.Open("Second Anim");
	pad.Open("Part 1");
	h.firstPerson = false;
	pad.Open("New first-person camera");
	ok(d.Toast().find("First person is now on") != std::string::npos, "first person: first press turns it on");
	const auto nCams = secondCams().size();
	pad.Open("New first-person camera");
	{
		const auto& cs = secondCams();
		ok(cs.size() == nCams + 1 && cs.back().firstPerson && Eq(cs.back().yaw, -15) && Eq(cs.back().pitch, 10), "first person: second press saves the look");
	}
	pad.Open("Camera " + std::to_string(nCams + 1));
	ok(pad.Page() == PageType::Cam && pad.Go("Look left / right") && !pad.Go("Side"), "first-person camera page: look rows, no position rows");
	pad.Go("Look left / right");
	for (int k = 0; k < 10; ++k) {
		pad.Press(Cmd::Left);
	}
	ok(pad.Val("Look left / right") == "-40\xC2\xB0", "look is limited to 40 degrees");
	ok(pad.Val("Transition") == "Cut" && !pad.Go("Transition length"), "transition: Cut by default, no length row");
	pad.Go("Transition");
	pad.Press(Cmd::Right);
	ok(pad.Val("Transition") == "Fade to black" && pad.Val("Transition length") == "1.0 s", "Right picks Fade to black, length row shows");
	ok(!pad.Go("Effect strength"), "fade has no strength row");
	pad.Go("Transition");
	pad.Press(Cmd::Left);
	pad.Press(Cmd::Left);
	ok(pad.Val("Transition") == "Dream", "Left wraps round the list");
	pad.Go("Transition");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	ok(pad.Val("Transition") == "Fade to white" && pad.Val("Hold white") == "off" && !pad.Go("Effect strength"), "Fade to white: hold row, no strength row");
	pad.Go("Hold white");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	ok(pad.Val("Hold white") == "1.0 s" && Eq(secondCams().back().fxHold, 1), "hold: half-second steps");
	pad.Go("Transition");
	pad.Press(Cmd::Right);
	ok(secondCams().back().fx == Fx::Whip, "the camera keeps the transition");
	ok(!pad.Go("Hold"), "blur effects have no hold row");
	ok(pad.Val("Effect strength") == "100%", "blur effects have a strength row, 100% by default");
	pad.Go("Effect strength");
	for (int k = 0; k < 12; ++k) {
		pad.Press(Cmd::Left);
	}
	ok(pad.Val("Effect strength") == "10%" && Eq(secondCams().back().fxStrength, 0.1), "strength goes down to 10%");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Video, "back to the video");

	// animation order
	pad.Open("Second Anim");
	pad.Open("Move earlier");
	ok(d.Videos()[0].animations[1].name == "Second Anim", "Move earlier");
	pad.Open("Move later");
	ok(d.Videos()[0].animations[2].name == "Second Anim", "Move later");
	pad.Press(Cmd::Back);

	// Part page edits
	pad.Open("Test Anim");  // the added one at index 1 now? find the original with cameras
	pad.Press(Cmd::Back);
	{
		// open the demo animation (the one with cameras): it is the last "Test Anim"
		auto& v = d.Videos()[0];
		std::size_t idx = 0;
		for (std::size_t i = 0; i < v.animations.size(); ++i) {
			if (!v.animations[i].parts[0].cameras.empty() && v.animations[i].name == "Test Anim") {
				idx = i;
			}
		}
		pad.Go("Rename");  // the animations come right after Rename
		for (std::size_t i = 0; i <= idx; ++i) {
			pad.Press(Cmd::Down);
		}
		pad.Press(Cmd::Accept);
	}
	ok(pad.Page() == PageType::Anim && !d.Rows().empty(), "open the demo animation");
	pad.Open("Part 2");
	Part* part = nullptr;
	{
		auto& pg = d.Stack().back();
		for (auto& v : d.Videos()) {
			for (auto& a : v.animations) {
				if (a.id == pg.aid) {
					part = &a.parts[pg.pi];
				}
			}
		}
	}
	ok(part && part->cameras.size() == 2, "Part 2 has 2 cameras");
	ok(pad.Val("Speed at the start") == "1 of 3", "speed at the start shows 1-based");
	pad.Press(Cmd::Left);
	ok(pad.CurRow().val == "1 of 3", "speed at the start clamps at 1");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	ok(pad.CurRow().val == "3 of 3", "speed at the start clamps at N");
	ok(pad.Go("chg 4.0 s"), "change row on cut 2 shows 4.0 s");
	ok(pad.CurRow().pre == "Cam 2 starts,", "change row says where it is");
	pad.Press(Cmd::Right);
	ok(part->changes[0].at == 4.5, "Left/Right on a change row moves when it happens");
	pad.Press(Cmd::AltRight);
	ok(part->changes[0].speed == 2, "keyboard Shift+Right changes its speed (clamped at top)");
	pad.Press(Cmd::Accept);
	ok(pad.Page() == PageType::Change && pad.Crumb().ends_with("Speed change at 4.5 s"), "A opens the speed change page");
	ok(pad.Val("When") == "4.5 s", "speed change page: When");
	pad.Press(Cmd::Left);
	ok(part->changes[0].at == 4.0, "speed change page: When moves");
	pad.Go("Speed");
	pad.Press(Cmd::Left);
	ok(part->changes[0].speed == 1, "speed change page: Speed changes");
	{
		std::string prev, next;
		auto vw = d.BuildView();
		ok(vw.prevName.empty() && vw.nextName == "Change at 7.5 s", "same-kind bar on the speed change page");
	}
	pad.Press(Cmd::NextPage);
	ok(pad.Crumb().ends_with("Speed change at 7.5 s"), "RB: next speed change");
	pad.Open("Delete speed change");
	ok(pad.Page() == PageType::Part && part->changes.size() == 1, "Delete speed change goes back to the part");
	pad.Open("Add speed change");
	ok(part->changes.size() == 2, "Add speed change");
	pad.Go("Camera 2");
	pad.Press(Cmd::Right);
	ok(Eq(part->cameras[0].seconds, 4.5) && Eq(part->changes[0].at, 4.5), "Left/Right on a camera row moves when it switches, its change follows");
	pad.Press(Cmd::Left);
	pad.Go("Camera 1");
	pad.Press(Cmd::Right);
	ok(Eq(part->cameras[0].seconds, 4), "camera 1 has no switch to move");
	pad.Open("New camera from my view");
	ok(part->cameras.size() == 3 && Eq(part->cameras[2].seconds, 3), "New camera from my view");
	ok(!pad.Go("TNG physics"), "no TNG row (taken out for 1.0.0)");
	ok(pad.Val("Length") == Sec(PartLen(*part)) && pad.CurRow().sub == "the cameras added up", "length = cameras added up");

	// same-kind pages
	pad.Press(Cmd::NextPage);
	ok(pad.Crumb().ends_with("Part 3"), "RB: next part");
	pad.Press(Cmd::PrevPage);
	pad.Press(Cmd::PrevPage);
	ok(pad.Crumb().ends_with("Part 1"), "LB: previous part");
	pad.Press(Cmd::PrevPage);
	ok(pad.Crumb().ends_with("Part 1") && d.Toast().find("first") != std::string::npos, "LB on the first part: a notice");
	pad.Press(Cmd::NextPage);

	// a part with no cameras
	pad.Press(Cmd::NextPage);
	ok(pad.Crumb().ends_with("Part 3"), "Part 3");
	{
		auto& pg = d.Stack().back();
		Part* p3 = nullptr;
		for (auto& v : d.Videos()) {
			for (auto& a : v.animations) {
				if (a.id == pg.aid) {
					p3 = &a.parts[pg.pi];
				}
			}
		}
		ok(pad.Val("Length") == "20.0 s", "a part with no cameras has its own length");
		pad.Press(Cmd::Right);
		ok(Eq(p3->seconds, 21), "Left/Right changes it");
		pad.Open("Add speed change");
		ok(p3->changes.size() == 1, "speed change in a part with no cameras");
		pad.Open("New camera from my view");
		ok(p3->cameras.size() == 1 && Eq(p3->cameras[0].seconds, 21), "first camera takes the part's length");
	}
	pad.Press(Cmd::PrevPage);

	// Camera page
	pad.Open("Camera 2");
	ok(pad.Page() == PageType::Cam, "camera page");
	{
		Camera* cam = &part->cameras[1];
		pad.Go("Side");
		h.events.clear();
		pad.Press(Cmd::Right);
		ok(cam->pos[0] == 205 && h.Saw("show 205"), "Side +5, the game camera moves live");
		pad.Go("Turn");
		for (int i = 0; i < 40; ++i) {
			pad.Press(Cmd::Right);
		}
		ok(cam->yaw >= -180 && cam->yaw <= 180, "Turn wraps around");
		pad.Go("Tilt");
		for (int i = 0; i < 40; ++i) {
			pad.Press(Cmd::Left);
		}
		ok(cam->pitch == -80, "Tilt clamps");
		pad.Go("Zoom");
		pad.Press(Cmd::Left);
		ok(cam->fov == 65, "Zoom");
		pad.Open("Take from my free cam");
		ok(pad.Page() == PageType::Cam && cam->pos[1] == 20, "Take from my free cam stays on the page");
		ok(pad.Val("Switches at") == "4.0 s", "Switches at row on camera 2");
		pad.Press(Cmd::Right);
		ok(Eq(part->cameras[0].seconds, 4.5) && Eq(part->cameras[1].seconds, 5.5), "Switches at moves the cut, part length stays");
		pad.Press(Cmd::Left);
		ok(pad.Val("Speed at this cut") == "2 of 3", "Speed at this cut shows the change on the cut");
		pad.Press(Cmd::Left);
		pad.Press(Cmd::Left);
		ok(pad.CurRow().val == "no change", "Speed at this cut down to no change");
		pad.Press(Cmd::Right);
		ok(pad.CurRow().val == "1 of 3", "and back");
		const auto before = part->changes.size();
		pad.Open("Add speed change in this camera");
		ok(part->changes.size() == before + 1, "Add speed change in this camera");
		pad.Go("Length");
		pad.Press(Cmd::Right);
		ok(Eq(part->cameras[1].seconds, 6.5), "camera length +0.5");
		const auto camId = part->cameras[1].id;
		pad.Open("Move later");
		ok(part->cameras[2].id == camId, "Move later: camera moves, page follows it");
		ok(pad.Crumb().ends_with("Camera 3"), "page follows the moved camera");
		pad.Open("Move earlier");
		pad.Open("Delete camera");
		ok(pad.Page() == PageType::Part && part->cameras.size() == 2, "Delete camera goes back to the Part page");
	}
	pad.Open("Camera 1");
	ok(pad.Val("Speed at the start") != "", "camera 1 edits the part's start speed");
	pad.Go("Switches at");
	ok(pad.Label() != "Switches at", "camera 1 has no Switches at");
	pad.Press(Cmd::Back);

	// play
	h.events.clear();
	pad.Press(Cmd::Play);
	ok(d.GetPlayer().Active() && h.Saw("begin"), "X plays this page (the part)");
	{
		auto vw = d.BuildView();
		ok(vw.busy && vw.back.empty() && vw.playing && vw.head >= 0, "while playing: list dimmed, back hidden, playing bar, red line");
	}
	pad.Press(Cmd::Down);
	ok(d.GetPlayer().Active(), "D-pad does nothing while playing");
	pad.Press(Cmd::Play);
	ok(d.GetPlayer().Paused(), "X pauses");
	pad.Press(Cmd::Play);
	pad.Press(Cmd::Back);
	ok(!d.GetPlayer().Active() && pad.Page() == PageType::Part, "B stops, back on the same page");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);
	pad.Go("Play the whole video");
	pad.Press(Cmd::Accept);
	ok(d.GetPlayer().Active() && Eq(d.GetPlayer().To(), VideoLen(d.Videos()[0])), "Play the whole video covers the full length");
	pad.Press(Cmd::Close);
	ok(!d.IsOpen() && d.Owns(), "Start hides the window, the video keeps playing");
	pad.Press(Cmd::Close);
	pad.Press(Cmd::Back);
	ok(!d.GetPlayer().Active(), "stopped");

	// strip
	pad.Press(Cmd::Strip);
	ok(d.StripFocus() && d.BuildView().stripFocus, "Y: strip focus");
	{
		auto vw = d.BuildView();
		ok(!vw.menuFocus && !vw.stripLevel.empty(), "strip shows the level label");
	}
	pad.Press(Cmd::Down);
	pad.Press(Cmd::Down);
	ok(d.StripLevel() == 2 || d.StripLevel() == 3, "Down: finer level");
	while (d.StripLevel() != 2) {
		pad.Press(d.StripLevel() > 2 ? Cmd::Up : Cmd::Down);
	}
	ok(d.BuildView().stripLevel.rfind("Camera ", 0) == 0, "camera level");
	// select a camera 2 and move its switch
	for (int i = 0; i < 40 && d.BuildView().stripLevel.find("Camera 2 of Part 1") == std::string::npos; ++i) {
		pad.Press(Cmd::Right);
	}
	ok(d.BuildView().stripLevel.find("Camera 2 of Part 1") != std::string::npos, "Right selects the next camera");
	{
		auto sum = [&] {
			double t = 0;
			for (auto& a : d.Videos()[0].animations) {
				if (a.parts[0].cameras.size() > 1) {
					t += a.parts[0].cameras[0].seconds;
				}
			}
			return t;
		};
		const double before = sum();
		pad.Press(Cmd::NextPage);
		ok(Eq(sum(), before + 0.5) && d.BuildView().stripLevel.find("switches at") != std::string::npos, "RB moves the camera switch later");
	}
	pad.Press(Cmd::Down);
	ok(d.StripLevel() == 3, "speed change level");
	{
		const auto lbl = d.BuildView().stripLevel;
		pad.Press(Cmd::NextPage);
		ok(d.BuildView().stripLevel != lbl, "RB moves a speed change in time");
	}
	pad.Press(Cmd::Accept);
	ok(!d.StripFocus() && pad.Page() == PageType::Change, "A opens the item's page");
	pad.Press(Cmd::Strip);
	pad.Press(Cmd::Up);
	pad.Press(Cmd::Up);
	pad.Press(Cmd::Up);
	ok(d.StripLevel() == 0, "animation level");
	{
		const auto first = d.Videos()[0].animations[0].name;
		pad.Press(Cmd::NextPage);
		ok(d.Videos()[0].animations[1].name == first, "RB moves an animation later");
	}
	pad.Press(Cmd::Play);
	ok(d.GetPlayer().Active(), "X plays the selected item");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);
	ok(!d.StripFocus(), "B: back to the menu");

	// videos
	while (pad.Page() != PageType::Home) {
		pad.Press(Cmd::Back);
	}
	pad.Open("New video");
	ok(d.Videos().size() == 3 && d.Videos()[2].name == "Video 3", "New video");
	pad.Open("Video 3");
	pad.Open("Delete video");
	ok(d.Videos().size() == 3 && pad.Label() == "Press A again to delete", "Delete asks first");
	pad.Press(Cmd::Accept);
	ok(d.Videos().size() == 2 && pad.Page() == PageType::Home, "Delete video goes back to Videos");
	d.FlushSaves();
	ok(fs::exists(h.dir / "Evening.json") && !fs::exists(h.dir / "Video 3.json"), "saved to files, deleted file is gone");
	pad.Press(Cmd::Close);
	ok(!d.IsOpen() && !d.Owns(), "Start closes Director, the pad goes back to OStim");
}

// ---------- layout pictures ----------
static void Picture(Director& d, Layout& L, const fs::path& out, const char* name)
{
	auto prims = L.Build(d.BuildView(), {});
	std::ofstream f(out / (std::string(name) + ".svg"));
	f << "<svg xmlns='http://www.w3.org/2000/svg' width='1920' height='1080' font-family='Futura,Century Gothic,DejaVu Sans Condensed,sans-serif'>"
	  << "<defs><radialGradient id='bg' cx='40%' cy='70%'><stop offset='0' stop-color='#6a4a30'/><stop offset='1' stop-color='#120d0a'/></radialGradient></defs>"
	  << "<rect width='1920' height='1080' fill='url(#bg)'/>";
	auto col = [](std::uint32_t c) {
		char b[16];
		std::snprintf(b, sizeof b, "#%06X", c);
		return std::string(b);
	};
	auto esc = [](const std::string& s) {
		std::string o;
		for (char c : s) {
			o += c == '<' ? std::string("&lt;") : c == '&' ? std::string("&amp;") : c == '>' ? std::string("&gt;") : std::string(1, c);
		}
		return o;
	};
	for (const auto& p : prims) {
		switch (p.t) {
		case Prim::T::Rect:
			f << "<rect x='" << p.x << "' y='" << p.y << "' width='" << p.w << "' height='" << p.h << "' fill='" << col(p.fill) << "' fill-opacity='" << p.fillA
			  << "' stroke='" << col(p.stroke) << "' stroke-opacity='" << p.strokeA << "' stroke-width='" << p.strokeW << "'/>";
			break;
		case Prim::T::Circle:
			f << "<circle cx='" << p.x << "' cy='" << p.y << "' r='" << p.w << "' fill='" << col(p.fill) << "' fill-opacity='" << p.fillA << "' stroke='"
			  << col(p.stroke) << "' stroke-opacity='" << p.strokeA << "' stroke-width='" << p.strokeW << "'/>";
			break;
		case Prim::T::Poly: {
			f << "<" << (p.closed ? "polygon" : "polyline") << " points='";
			for (auto [x, y] : p.pts) {
				f << x << "," << y << " ";
			}
			f << "' fill='" << (p.fillA > 0 ? col(p.fill) : "none") << "' fill-opacity='" << p.fillA << "' stroke='" << col(p.stroke)
			  << "' stroke-opacity='" << p.strokeA << "' stroke-width='" << p.strokeW << "' stroke-linejoin='round' stroke-linecap='round'/>";
			break;
		}
		case Prim::T::Text: {
			const double tx = p.align == 1 ? p.w / 2 : p.align == 2 ? p.w : 0;
			f << "<svg x='" << p.x << "' y='" << p.y << "' width='" << p.w << "' height='" << p.h << "' overflow='hidden'><text x='" << tx << "' y='"
			  << p.size + 1 << "' font-size='" << p.size << "' letter-spacing='" << p.spacing << "' fill='" << col(p.fill) << "' fill-opacity='" << p.fillA
			  << "' text-anchor='" << (p.align == 1 ? "middle" : p.align == 2 ? "end" : "start") << "'>" << esc(p.text) << "</text></svg>";
			break;
		}
		}
	}
	f << "</svg>\n";
}

static void TestRename(FakeHost& h)
{
	Director d(h);
	d.SetVideos({ DemoVideo(h.db, "Rename Me"), DemoVideo(h.db, "Other") });
	Pad pad{ d };
	pad.Press(Cmd::Close);
	auto inDir = [&](const std::string& name) { fs::path f = h.dir; f.append(name); return f; };
	auto name = [&] { return d.Rows()[1].label; };
	pad.Open("Rename Me");
	h.SaveVideo(d.Videos()[0]);  // a loaded video has its file
	d.FlushSaves();
	const auto oldFile = inDir(d.Videos()[0].file);
	ok(fs::exists(oldFile), "rename: the video has its file");
	pad.Open("Rename");
	ok(pad.Page() == PageType::Rename && pad.Crumb() == "Videos > Rename Me > Rename" && d.WantsText() && name() == "Rename Me|",
		"rename: the page opens with the old name");
	ok(pad.Label().starts_with("[1]   2   3"), "rename: the cursor is on the first key");
	ok(d.BuildView().back == "Cancel renaming", "rename: the back button cancels");

	// the bottom row: Clear
	for (int k = 0; k < 4; ++k) {
		pad.Press(Cmd::Down);
	}
	ok(pad.Label() == "[Space]   Delete   Caps   Clear   Cancel   Done", "rename: the command row, cursor on Space");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	ok(pad.Label() == "Space   Delete   Caps   [Clear]   Cancel   Done", "rename: Right moves along the keys");
	pad.Press(Cmd::Accept);
	ok(name() == "|", "rename: Clear empties the name");

	// type "Bad Day" with the pad: B is row 4 (z x c v [b]), capitals on
	pad.Press(Cmd::Up);  // z row, column 3 -> v
	pad.Press(Cmd::Right);  // b
	ok(pad.Label() == "Z   X   C   V   [B]   N   M   _   '   !", "rename: capitals shown, the selected key in brackets");
	pad.Press(Cmd::Accept);
	pad.Press(Cmd::Strip);  // Y: small letters
	pad.Press(Cmd::Up);     // a row, column 4 -> g
	for (int k = 0; k < 4; ++k) {
		pad.Press(Cmd::Left);
	}
	pad.Press(Cmd::Accept);  // a
	d.TypeText("d Dax");     // keyboard typing
	pad.Press(Cmd::Back);    // B deletes the x
	d.TypeText("y");
	ok(name() == "Bad Day|", "rename: pad keys, keyboard typing and B build the name");
	pad.Press(Cmd::Play);  // X saves
	ok(pad.Page() == PageType::Video && d.Videos()[0].name == "Bad Day" && d.Toast() == "Renamed to Bad Day", "rename: X saves, back on the video page");
	ok(!fs::exists(oldFile) && fs::exists(inDir("Bad Day.json")) && d.Videos()[0].file == "Bad Day.json", "rename: the file has the new name, the old file is gone");
	ok(pad.Crumb() == "Videos > Bad Day", "rename: the crumb shows the new name");

	// a name another video has, an empty name, cancel
	pad.Open("Rename");
	d.TypeText(std::string(10, '\b'));
	d.TypeText("other\n");
	ok(pad.Page() == PageType::Rename && d.Toast() == "Another video is called that. Pick another name.", "rename: a taken name is refused");
	d.TypeText("\b\b\b\b\b   \n");
	ok(d.Toast() == "Type a name first.", "rename: an empty name is refused");
	d.TypeText("\x1b");
	ok(pad.Page() == PageType::Video && d.Videos()[0].name == "Bad Day", "rename: Esc cancels, the name stays");
	pad.Open("Rename");
	for (int k = 0; k < 4; ++k) {
		pad.Press(Cmd::Down);
	}
	for (int k = 0; k < 4; ++k) {
		pad.Press(Cmd::Right);
	}
	pad.Press(Cmd::Accept);  // Cancel key
	ok(pad.Page() == PageType::Video, "rename: the Cancel key cancels");

	// undo the rename: the old name and the old file come back
	pad.Press(Cmd::Undo);
	d.FlushSaves();
	ok(d.Videos()[0].name == "Rename Me" && fs::exists(oldFile) && !fs::exists(inDir("Bad Day.json")), "rename: undo brings the old name and file back");
	ok(pad.Page() == PageType::Rename && name() == "Rename Me|", "rename: undo opens the Rename page with the old name");
	d.TypeText("\x1b");
	ok(!d.WantsText(), "rename: no typing outside the Rename page");
	fs::remove(oldFile);
	fs::remove(inDir("Other.json"));
}

static void TestRenameAnim(FakeHost& h)
{
	Director d(h);
	d.SetVideos({ DemoVideo(h.db, "Anim Names") });
	Pad pad{ d };
	pad.Press(Cmd::Close);
	pad.Open("Anim Names");
	pad.Open("Test Anim");
	pad.Open("Rename");
	ok(pad.Page() == PageType::Rename && pad.Crumb() == "Videos > Anim Names > Test Anim > Rename" && d.Rows()[1].label == "Test Anim|",
		"anim rename: the page opens with the animation's name");
	d.TypeText(std::string(4, '\b'));
	d.TypeText("Kiss\n");
	auto& a = d.Videos()[0].animations[0];
	ok(pad.Page() == PageType::Anim && a.name == "Test Kiss" && pad.Crumb() == "Videos > Anim Names > Test Kiss" && d.Toast() == "Renamed to Test Kiss",
		"anim rename: saved, the crumb shows the new name");
	ok(a.parts[0].scene == DemoVideo(h.db, "x").animations[0].parts[0].scene, "anim rename: the scenes stay the same");
	pad.Open("Rename");
	const bool hasReset = pad.Go("Use OStim's name");
	const auto ostimName = pad.CurRow().sub;
	pad.Press(Cmd::Accept);
	pad.Press(Cmd::Play);
	ok(hasReset && !ostimName.empty() && d.Videos()[0].animations[0].name == ostimName, "anim rename: Use OStim's name puts the scene's name back");
	pad.Press(Cmd::Undo);
	ok(d.Videos()[0].animations[0].name == "Test Kiss", "anim rename: undo works");
	fs::path f = h.dir;
	f.append("Anim Names.json");
	fs::remove(f);
}

static void TestLocalize()
{
	const Translator tr = [](const std::string& k, std::string& out) {
		if (k == "$OStim2PStandingApartHandjobMF") {
			out = "Standing Apart Handjob";
			return true;
		}
		return false;
	};
	ok(Localize("Videos > Evening > $OStim2PStandingApartHandjobMF", tr) == "Videos > Evening > Standing Apart Handjob", "localize: a key inside a crumb");
	ok(Localize("Removed $OStim2PStandingApartHandjobMF.", tr) == "Removed Standing Apart Handjob.", "localize: a key before a full stop");
	ok(Localize("$Unknown key", tr) == "$Unknown key" && Localize("costs $ 5", tr) == "costs $ 5" && Localize("plain", tr) == "plain", "localize: unknown keys and lone $ stay");
	View v;
	v.crumb = { "Videos", "$OStim2PStandingApartHandjobMF" };
	v.toast = "Removed $OStim2PStandingApartHandjobMF";
	View::VRow r{};
	r.label = "$OStim2PStandingApartHandjobMF";
	v.rows.push_back(r);
	LocalizeView(v, tr);
	ok(v.crumb[1] == "Standing Apart Handjob" && v.toast == "Removed Standing Apart Handjob" && v.rows[0].label == "Standing Apart Handjob", "localize: the view's crumb, toast and rows");
}

static void TestUndo(FakeHost& h)
{
	Director d(h);
	d.SetVideos({ DemoVideo(h.db, "Undo Test") });
	Pad pad{ d };
	pad.Press(Cmd::Close);
	auto vid = [&]() -> Video& { return d.Videos()[0]; };
	auto inDir = [&](const std::string& name) { fs::path f = h.dir; f.append(name); return f; };
	pad.Press(Cmd::Undo);
	ok(d.Toast() == "Nothing to undo." && d.UndoCount() == 0, "undo: nothing to undo at the start");
	pad.Press(Cmd::Redo);
	ok(d.Toast() == "Nothing to redo.", "redo: nothing to redo at the start");

	// one row pressed many times = one step
	pad.Open("Undo Test");
	pad.Go("Fade in at the start");
	for (int k = 0; k < 4; ++k) {
		pad.Press(Cmd::Right);
	}
	ok(Eq(vid().fadeIn.seconds, 2) && d.UndoCount() == 1, "undo: four presses on one row are one step");
	pad.Go("Rename");
	pad.Press(Cmd::Undo);
	ok(Eq(vid().fadeIn.seconds, 0) && d.Toast() == "Undo: Fade in at the start (Undo Test)", "undo: the row goes back, toast names it");
	ok(pad.Label() == "Fade in at the start", "undo: the cursor goes back to the row");
	pad.Press(Cmd::Redo);
	ok(Eq(vid().fadeIn.seconds, 2) && d.Toast() == "Redo: Fade in at the start (Undo Test)" && d.UndoCount() == 1 && d.RedoCount() == 0,
		"redo: the edit comes back");

	// another press between = a new step
	pad.Go("Fade out at the end");
	pad.Press(Cmd::Right);
	pad.Go("Fade in at the start");
	pad.Press(Cmd::Right);
	ok(d.UndoCount() == 3, "undo: the same row after another press is a new step");
	pad.Press(Cmd::Undo);
	pad.Press(Cmd::Undo);
	ok(Eq(vid().fadeIn.seconds, 2) && Eq(vid().fadeOut.seconds, 0) && d.RedoCount() == 2, "undo: two steps back");
	pad.Go("Fade out at the end");
	pad.Press(Cmd::Right);
	ok(d.RedoCount() == 0 && d.UndoCount() == 2, "undo: a new edit clears redo");

	// an edit that goes back where it was is no step
	const auto n = d.UndoCount();
	pad.Go("Fade in from");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	ok(d.UndoCount() == n && !vid().fadeIn.white, "undo: white then black again leaves no step");

	// moving around is no step
	pad.Go("Rename");
	pad.Press(Cmd::Down);
	pad.Press(Cmd::Up);
	ok(d.UndoCount() == n, "undo: moving the cursor is no step");

	// remove an animation, undo brings it back on its page
	const auto anims = vid().animations.size();
	pad.Open("Test Anim");
	pad.Open("Remove from video");
	ok(vid().animations.size() == anims - 1 && pad.Page() == PageType::Video, "undo: animation removed");
	pad.Press(Cmd::Undo);
	ok(vid().animations.size() == anims && vid().animations[0].name == "Test Anim" && pad.Page() == PageType::Anim &&
		   d.Toast() == "Undo: Remove from video (Test Anim)",
		"undo: the animation is back and its page is open");

	// a camera edit deep in a part
	pad.Open("Part 1");
	const auto cams = vid().animations[0].parts[0].cameras.size();
	pad.Open("New camera from my view");
	ok(vid().animations[0].parts[0].cameras.size() == cams + 1, "undo: new camera made");
	pad.Press(Cmd::Undo);
	ok(vid().animations[0].parts[0].cameras.size() == cams, "undo: the new camera goes");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);

	// delete the video: the file goes; undo brings both back
	h.SaveVideo(d.Videos()[0]);  // a loaded video has its file
	d.FlushSaves();
	const auto file = inDir(vid().file);
	ok(fs::exists(file), "undo: video file saved");
	pad.Open("Delete video");
	pad.Press(Cmd::Accept);
	ok(d.Videos().empty() && !fs::exists(file) && pad.Page() == PageType::Home, "undo: video deleted with its file");
	pad.Press(Cmd::Undo);
	ok(d.Videos().size() == 1 && pad.Page() == PageType::Video && d.Toast() == "Undo: Delete video (Undo Test)", "undo: the deleted video is back");
	d.FlushSaves();
	ok(fs::exists(file) && vid().animations.size() == anims, "undo: its file is saved again");

	// a new video: undo removes it and its file
	pad.Press(Cmd::Back);
	pad.Open("New video");
	ok(d.Videos().size() == 2, "undo: new video made");
	d.FlushSaves();
	const auto file2 = inDir(d.Videos()[1].file);
	ok(fs::exists(file2), "undo: new video saved");
	pad.Press(Cmd::Undo);
	ok(d.Videos().size() == 1 && !fs::exists(file2), "undo: the new video and its file go");
	pad.Press(Cmd::Redo);
	d.FlushSaves();
	ok(d.Videos().size() == 2 && fs::exists(file2), "redo: the new video comes back");

	// the strip: moving an animation is a step
	pad.Press(Cmd::Undo);
	pad.Open("Undo Test");
	const auto first = vid().animations[0].name;
	pad.Press(Cmd::Strip);
	pad.Press(Cmd::Up);  // level: animations
	pad.Press(Cmd::NextPage);
	ok(vid().animations[0].name != first, "undo: strip moved the animation");
	pad.Press(Cmd::Undo);
	ok(vid().animations[0].name == first, "undo: strip move undone");
	pad.Press(Cmd::Back);

	// while playing, Undo does nothing
	pad.Open("Play the whole video");
	const auto before = d.UndoCount();
	pad.Press(Cmd::Undo);
	ok(d.GetPlayer().Active() && d.UndoCount() == before, "undo: ignored while a video plays");
	pad.Press(Cmd::Back);
	fs::remove(file);
}

static void TestNewFeatures(FakeHost& h)
{
	Director d(h);
	d.SetVideos({ DemoVideo(h.db, "Night") });
	Pad pad{ d };
	pad.Press(Cmd::Close);

	// video page order
	pad.Open("Night");
	{
		std::vector<std::string> labels;
		for (auto& r : d.Rows()) {
			if (r.Selectable()) {
				labels.push_back(r.label);
			}
		}
		ok(labels.size() >= 6 && labels[0] == "Play the whole video" && labels[1] == "Add the animation I'm in" && labels[2] == "Rename" &&
			   labels[3] == "Test Anim" && labels.back() == "Delete video",
			"video page: Play, Add, Rename at the top, animations, Delete video at the bottom");
	}

	// start and end fades on the video page
	ok(pad.Val("Fade in at the start") == "off" && !pad.Go("Fade in from"), "start fade: off by default, no colour row");
	pad.Go("Fade in at the start");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	ok(pad.Val("Fade in at the start") == "1.0 s" && pad.Val("Fade in from") == "black", "start fade: 1 s, black");
	pad.Go("Fade out at the end");
	pad.Press(Cmd::Right);
	pad.Go("Fade out to");
	pad.Press(Cmd::Right);
	ok(d.Videos()[0].fadeOut.white && Eq(d.Videos()[0].fadeOut.seconds, 0.5), "end fade: 0.5 s, white");
	h.fx.clear();
	pad.Open("Play the whole video");
	ok(d.GetPlayer().Active() && !h.fx.empty() && h.fx.front().first == Fx::Fade && Eq(h.fx.front().second, 1), "Play the whole video starts with the fade in");
	pad.Press(Cmd::Back);
	pad.Open("Second Anim");
	h.fx.clear();
	pad.Open("Play this animation");
	ok(d.GetPlayer().Active() && h.fx.empty(), "Play this animation: no start fade");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);

	// defaults page
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Home, "back on Videos");
	pad.Open("Defaults for new cameras");
	ok(pad.Page() == PageType::Defaults && pad.Crumb() == "Videos > Defaults for new cameras" && pad.Back() == "Back to Videos", "defaults page opens from Videos");
	ok(pad.Val("Length") == "3.0 s" && pad.Val("Zoom") == "game's zoom" && pad.Val("Transition") == "Cut", "defaults: built-in values");
	pad.Go("Length");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	pad.Go("Zoom");
	pad.Press(Cmd::Left);  // game's zoom stays
	ok(pad.Val("Zoom") == "game's zoom", "defaults: Left on game's zoom stays there");
	pad.Go("Zoom");
	pad.Press(Cmd::Right);  // -> 70
	pad.Press(Cmd::Left);   // 65
	pad.Go("Transition");
	pad.Press(Cmd::Right);  // Fade to black
	pad.Go("Hold black");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	pad.Go("Transition length");
	pad.Press(Cmd::Right);
	ok(pad.Val("Length") == "4.0 s" && pad.Val("Zoom") == "65\xC2\xB0" && pad.Val("Hold black") == "1.5 s" && pad.Val("Transition length") == "1.5 s",
		"defaults: values change with Left / Right");
	ok(h.defaultsSaved > 0 && Eq(h.savedDefaults.camSeconds, 4) && h.savedDefaults.fx == Fx::Fade && Eq(h.savedDefaults.fxHold, 1.5), "defaults: saved on each change");
	pad.Go("Zoom");
	for (int k = 0; k < 20; ++k) {
		pad.Press(Cmd::Left);
	}
	ok(pad.Val("Zoom") == "game's zoom", "defaults: Left past 20 goes back to the game's zoom");
	pad.Go("Zoom");
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);  // 70 -> 75
	ok(pad.Val("Feel") == "smooth", "defaults: movement feel smooth at first");
	pad.Go("Feel");
	pad.Press(Cmd::Right);
	ok(pad.Val("Feel") == "steady" && !h.savedDefaults.smooth, "defaults: feel steady, saved");
	pad.Go("Feel");
	pad.Press(Cmd::Left);
	ok(pad.Val("Feel") == "smooth" && h.savedDefaults.smooth, "defaults: feel back to smooth, saved");
	pad.Press(Cmd::Back);
	ok(pad.Page() == PageType::Home && d.Rows()[0].label == "Night", "B: back to Videos");

	// new cameras use the defaults
	pad.Open("Night");
	pad.Open("Second Anim");
	pad.Open("Part 2");
	auto part = [&](std::size_t ai, std::size_t pi) -> Part& { return d.Videos()[0].animations[ai].parts[pi]; };
	const auto n = part(1, 1).cameras.size();
	h.freeCam = true;
	h.capPitch = 350;  // the free cam reports a small upward tilt as 350
	pad.Open("New camera from my view");
	h.capPitch = 0;
	ok(Eq(part(1, 1).cameras.back().pitch, -10), "new camera: a captured tilt of 350 is saved as -10");
	{
		const auto& c = part(1, 1).cameras.back();
		ok(part(1, 1).cameras.size() == n + 1 && Eq(c.seconds, 4) && Eq(c.fov, 75) && c.fx == Fx::Fade && Eq(c.fxHold, 1.5) && Eq(c.fxSeconds, 1.5),
			"new camera: length, zoom, transition and hold from the defaults");
	}
	{
		auto dd = d.GetDefaults();
		ok(dd.smooth && part(1, 1).cameras.back().smooth, "new camera: feel smooth from the defaults");
		dd.smooth = false;
		d.SetDefaults(dd);
	}
	h.firstPerson = true;
	pad.Open("New first-person camera");
	ok(!part(1, 1).cameras.back().smooth, "new camera: feel steady from the defaults");
	{
		auto dd = d.GetDefaults();
		dd.smooth = true;
		d.SetDefaults(dd);
	}
	ok(part(1, 1).cameras.back().firstPerson && Eq(part(1, 1).cameras.back().fov, 75) && part(1, 1).cameras.back().fx == Fx::Fade,
		"new first-person camera: defaults too");

	// copy the camera before
	// movement on the new free-cam camera (Second Anim, Part 2)
	{
		const auto ci = part(1, 1).cameras.size() - 2;  // the free-cam one made above
		pad.Open("Camera " + std::to_string(ci + 1));
		auto& c = part(1, 1).cameras[ci];
		ok(pad.Val("Movement") == "still" && !pad.Go("Take end") && !pad.Go("Feel"), "movement: still by default, no end rows");
		pad.Go("Movement");
		pad.Press(Cmd::Right);
		ok(c.moving && pad.Val("Feel") == "smooth" && Eq(c.endPos[0], c.pos[0]) && Eq(c.endFov, c.fov), "movement on: end starts as the start view, smooth");
		ok(pad.Go("Take end from my free cam") && pad.Go("End side") && pad.Go("End zoom") && !pad.Go("End look"), "free cam: end position rows");
		h.freeCam = true;
		pad.Open("Take end from my free cam");
		ok(!Eq(c.endPos[0], c.pos[0]) && Eq(c.endPos[0], 10.0 * h.captures), "take end from my free cam");
		h.events.clear();
		pad.Go("End side");
		pad.Press(Cmd::Right);
		ok(Eq(c.endPos[0], 10.0 * h.captures + 5) && h.Saw("show " + std::to_string(static_cast<int>(c.endPos[0]))), "End side moves the end view and shows it");
		pad.Go("Feel");
		pad.Press(Cmd::Right);
		ok(!c.smooth && pad.Val("Feel") == "steady", "feel: steady");
		h.events.clear();
		pad.Open("Look at end");
		ok(h.Saw("show " + std::to_string(static_cast<int>(c.endPos[0]))), "Look at end shows the end view");
		const auto endX = c.endPos[0];
		pad.Go("Movement");
		pad.Press(Cmd::Right);
		pad.Press(Cmd::Right);
		ok(c.moving && Eq(c.endPos[0], endX), "movement off and on keeps the end view");
		pad.Press(Cmd::Back);
		ok(pad.Go("Camera " + std::to_string(ci + 1)) && pad.CurRow().sub.ends_with("moving"), "part page: the camera row says moving");
		pad.Open("Camera " + std::to_string(ci + 2));  // the first-person one
		pad.Go("Movement");
		pad.Press(Cmd::Right);
		ok(pad.Go("Take end from my first-person look") && pad.Go("End look left / right") && !pad.Go("End side"), "first person: end look rows");
		pad.Go("End look left / right");
		for (int k = 0; k < 20; ++k) {
			pad.Press(Cmd::Right);
		}
		ok(Eq(part(1, 1).cameras[ci + 1].endYaw, 40), "first person: end look limited to 40 degrees");
		pad.Press(Cmd::Back);
	}
	pad.Press(Cmd::Back);
	pad.Open("Part 1");
	ok(pad.Go("Copy the camera before") && pad.CurRow().sub == "from Test Anim \xC2\xB7 Part 2 \xC2\xB7 Camera 2", "copy: names the source (Part 3 and 4 of Test Anim have no cameras: skipped)");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);
	{
		// Part 3 gets a camera but is off: still Part 2's last camera
		auto& ta = d.Videos()[0].animations[0];
		ta.parts[2].on = false;
		ta.parts[2].cameras = MkPart(1, 0, { 2 }).cameras;
		ta.parts[1].cameras.back().pos = { 777, 1, 2 };
		ta.parts[1].cameras.back().fx = Fx::Haze;
	}
	pad.Open("Second Anim");
	pad.Open("Part 1");
	ok(pad.Go("Copy the camera before") && pad.CurRow().sub == "from Test Anim \xC2\xB7 Part 2 \xC2\xB7 Camera 2", "copy: skips parts that are off");
	const auto n1 = part(1, 0).cameras.size();
	pad.Press(Cmd::Accept);
	{
		const auto& c = part(1, 0).cameras.back();
		ok(part(1, 0).cameras.size() == n1 + 1 && Eq(c.pos[0], 777) && c.fx == Fx::Haze && c.id != part(0, 1).cameras.back().id, "copy: adds a copy with its own identity");
	}
	{
		auto& src = part(0, 1).cameras.back();
		src.moving = true;
		SetEndToStart(src);
		src.endPos[0] = 888;
		src.endYaw = 100;
		src.endPitch = 20;
		src.endFov = 40;
	}
	ok(pad.Go("Copy the camera before") && pad.CurRow().sub == "from Test Anim \xC2\xB7 Part 2 \xC2\xB7 Camera 2 (where it ends)", "copy: a moving source says where it ends");
	pad.Press(Cmd::Accept);
	{
		const auto& c = part(1, 0).cameras.back();
		ok(part(1, 0).cameras.size() == n1 + 2 && !c.moving && !c.endSet && Eq(c.pos[0], 888) && Eq(c.yaw, 100) && Eq(c.pitch, 20) && Eq(c.fov, 40) &&
			   c.fx == Fx::Haze,
			"copy of a moving camera: a still camera at its end view, transition kept");
		ok(d.Toast().find("(where it ends)") != std::string::npos, "copy of a moving camera: the toast says so");
	}
	part(0, 1).cameras.back().moving = false;
	pad.Press(Cmd::Back);
	pad.Open("Part 2");
	ok(pad.Go("Copy the camera before") && pad.CurRow().sub.starts_with("from Part 1 \xC2\xB7 Camera "), "copy: a part before in the same animation comes first");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Back);
	pad.Open("Test Anim");
	pad.Open("Part 1");
	ok(pad.Go("Copy the camera before") && pad.CurRow().sub == "no camera before this part", "copy: nothing before the first part");
	const auto n0 = part(0, 0).cameras.size();
	pad.Press(Cmd::Accept);
	ok(part(0, 0).cameras.size() == n0 && d.Toast() == "No camera before this part to copy.", "copy: toast when there is none");
}

static void TestPictures(FakeHost& h, const fs::path& out)
{
	Director d(h);
	d.SetVideos({ DemoVideo(h.db, "Evening"), DemoVideo(h.db, "Short one") });
	Layout L;
	Pad pad{ d };
	pad.Press(Cmd::Close);
	Picture(d, L, out, "1-videos");
	pad.Open("Evening");
	Picture(d, L, out, "2-video");
	pad.Open("Test Anim");
	pad.Go("Part 2");
	Picture(d, L, out, "3-animation");
	pad.Press(Cmd::Accept);
	pad.Go("chg 4.0 s");
	Picture(d, L, out, "4-part");
	pad.Open("Camera 2");
	pad.Go("Side");
	Picture(d, L, out, "5-camera");
	pad.Press(Cmd::Strip);
	pad.Press(Cmd::Down);
	Picture(d, L, out, "6-strip");
	pad.Press(Cmd::Back);
	pad.Press(Cmd::Play);
	for (int i = 0; i < 25; ++i) {
		d.Update(0.1);
	}
	Picture(d, L, out, "7-playing");
	pad.Press(Cmd::Back);
	while (pad.Page() != PageType::Home) {
		pad.Press(Cmd::Back);
	}
	pad.Open("Add the animation I'm in");
	Picture(d, L, out, "8-add");
	pad.Press(Cmd::Back);
	pad.Open("Defaults for new cameras");
	pad.Go("Transition");
	pad.Press(Cmd::Right);
	Picture(d, L, out, "9-defaults");
	pad.Press(Cmd::Back);
	pad.Open("Evening");
	pad.Open("Test Anim");
	pad.Open("Part 2");
	pad.Open("Camera 2");
	pad.Go("Movement");
	pad.Press(Cmd::Right);
	pad.Go("End side");
	Picture(d, L, out, "10-moving-camera");
	while (pad.Page() != PageType::Home) {
		pad.Press(Cmd::Back);
	}
	pad.Open("Evening");
	pad.Open("Rename");
	d.TypeText(std::string(7, '\b'));
	d.TypeText("Night at the Inn");
	pad.Press(Cmd::Down);
	pad.Press(Cmd::Right);
	pad.Press(Cmd::Right);
	Picture(d, L, out, "11-rename");
	ok(true, "pictures written to " + out.string());
}

int main(int argc, char** argv)
{
	const fs::path tmp = argc > 1 ? fs::path(argv[1]) : fs::temp_directory_path() / "ostim-director-tests";
	fs::remove_all(tmp);
	fs::create_directories(tmp / "videos");
	fs::create_directories(tmp / "pictures");
	FakeHost h;
	h.dir = tmp / "videos";
	h.db.AddRoot(Here() + "/scenes");
	h.verbose = getenv("VERBOSE") != nullptr;
	TestModel();
	TestTransitions();
	TestMovement();
	TestFiles(tmp / "files");
	TestScenes(h);
	TestPlayer(h);
	TestPlayerFx(h);
	h.scene = "TestAnim-2";
	TestDirector(h);
	h.scene = "TestAnim-2";
	TestNewFeatures(h);
	TestUndo(h);
	TestLocalize();
	TestRename(h);
	TestRenameAnim(h);
	TestPictures(h, tmp / "pictures");
	std::printf("---\nPASS %d  FAIL %d\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
