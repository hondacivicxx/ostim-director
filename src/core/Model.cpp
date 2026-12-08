#include "Model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

namespace dir
{
	std::uint32_t NewId()
	{
		static std::uint32_t next = 1;
		return next++;
	}

	double Snap(double x) { return std::round(x * 2) / 2; }

	std::string Fmt(double s)
	{
		const auto r = static_cast<long long>(std::max(0.0, std::round(s)));
		char buf[32];
		std::snprintf(buf, sizeof buf, "%lld:%02lld", r / 60, r % 60);
		return buf;
	}

	std::string Sec(double s)
	{
		char buf[32];
		std::snprintf(buf, sizeof buf, "%.1f s", s);
		return buf;
	}

	std::string PartName(const Animation& a, std::size_t pi)
	{
		if (pi < a.parts.size() && a.parts[pi].climax) {
			return "Climax";
		}
		return "Part " + std::to_string(pi + 1);
	}

	std::string PartNameLower(const Animation& a, std::size_t pi)
	{
		auto n = PartName(a, pi);
		n[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(n[0])));
		return n;
	}

	double PartLen(const Part& p)
	{
		if (p.cameras.empty()) {
			return p.seconds;
		}
		double s = 0;
		for (const auto& c : p.cameras) {
			s += c.seconds;
		}
		return s;
	}

	double AnimLen(const Animation& a)
	{
		double s = 0;
		for (const auto& p : a.parts) {
			if (p.on) {
				s += PartLen(p);
			}
		}
		return s;
	}

	double VideoLen(const Video& v)
	{
		double s = 0;
		for (const auto& a : v.animations) {
			s += AnimLen(a);
		}
		return s;
	}

	std::vector<double> CutTimes(const Part& p)
	{
		std::vector<double> out;
		double t = 0;
		for (const auto& c : p.cameras) {
			out.push_back(t);
			t += c.seconds;
		}
		return out;
	}

	Span CamSpan(const Part& p, std::size_t i)
	{
		const auto cuts = CutTimes(p);
		if (i >= cuts.size()) {
			return { 0, 0 };
		}
		return { cuts[i], cuts[i] + p.cameras[i].seconds };
	}

	SpeedChange* FindChange(Part& p, std::uint32_t id)
	{
		for (auto& c : p.changes) {
			if (c.id == id) {
				return &c;
			}
		}
		return nullptr;
	}

	const SpeedChange* FindChange(const Part& p, std::uint32_t id)
	{
		return FindChange(const_cast<Part&>(p), id);
	}

	void SortChanges(Part& p)
	{
		std::stable_sort(p.changes.begin(), p.changes.end(), [](const auto& x, const auto& y) { return x.at < y.at; });
	}

	bool TimeUsed(const Part& p, double x, std::uint32_t except)
	{
		return std::ranges::any_of(p.changes, [&](const auto& o) { return o.id != except && Eq(o.at, x); });
	}

	int ClampSpeed(const Part& p, int s) { return std::clamp(s, 0, std::max(0, p.nSpeeds - 1)); }

	std::optional<double> FreeTime(const Part& p, double lo, double hi)
	{
		lo = std::max(0.5, lo);
		hi = std::min(PartLen(p) - 0.5, hi);
		const double mid = std::round(lo + hi) / 2;
		for (int k = 0; k <= 400; ++k) {
			for (const double x : { mid + k * 0.5, mid - k * 0.5 }) {
				if (x >= lo - 1e-9 && x <= hi + 1e-9 && !TimeUsed(p, x)) {
					return x;
				}
			}
		}
		return std::nullopt;
	}

	bool MoveChange(Part& p, std::uint32_t id, int d, double lo, double hi)
	{
		auto* ch = FindChange(p, id);
		if (!ch || d == 0) {
			return false;
		}
		lo = std::max(0.5, lo);
		hi = std::min(PartLen(p) - 0.5, hi);
		double x = ch->at;
		int guard = 0;
		do {
			x += d * 0.5;
		} while (TimeUsed(p, x, id) && ++guard < 2000);
		if (x >= lo - 1e-9 && x <= hi + 1e-9) {
			ch->at = x;
			SortChanges(p);
			return true;
		}
		return false;
	}

	void FitChanges(Part& p)
	{
		std::stable_sort(p.changes.begin(), p.changes.end(), [](const auto& x, const auto& y) { return x.at > y.at; });
		const double max = PartLen(p) - 0.5;
		std::vector<double> seen;
		auto has = [&](double x) { return std::ranges::any_of(seen, [&](double s) { return Eq(s, x); }); };
		std::vector<SpeedChange> kept;
		for (auto ch : p.changes) {
			ch.at = std::min(ch.at, max);
			while (has(ch.at) && ch.at > 0.5) {
				ch.at -= 0.5;
			}
			if (has(ch.at) || ch.at < 0.5 - 1e-9) {
				continue;
			}
			seen.push_back(ch.at);
			kept.push_back(ch);
		}
		p.changes = std::move(kept);
		SortChanges(p);
	}

	void KeepCuts(Part& p, const std::function<void()>& fn)
	{
		const auto before = CutTimes(p);
		std::vector<std::uint32_t> camIds;
		for (const auto& c : p.cameras) {
			camIds.push_back(c.id);
		}
		// change id -> camera id whose cut it sits on (not camera 1)
		std::vector<std::pair<std::uint32_t, std::uint32_t>> tied;
		for (const auto& ch : p.changes) {
			for (std::size_t j = 1; j < before.size(); ++j) {
				if (Eq(before[j], ch.at)) {
					tied.emplace_back(ch.id, camIds[j]);
					break;
				}
			}
		}
		fn();
		const auto after = CutTimes(p);
		for (const auto& [chId, camId] : tied) {
			auto* ch = FindChange(p, chId);
			for (std::size_t j = 1; ch && j < p.cameras.size(); ++j) {
				if (p.cameras[j].id == camId) {
					ch->at = after[j];
				}
			}
		}
		FitChanges(p);
	}

	void AddCamera(Part& p, Camera c)
	{
		if (p.cameras.empty()) {
			c.seconds = p.seconds;
		}
		KeepCuts(p, [&] { p.cameras.push_back(c); });
	}

	std::optional<std::uint32_t> AddChange(Part& p, double lo, double hi)
	{
		const auto at = FreeTime(p, lo, hi);
		if (!at) {
			return std::nullopt;
		}
		SpeedChange ch;
		ch.at = *at;
		ch.speed = p.nSpeeds > 0 ? (SpeedAt(p, *at) + 1) % p.nSpeeds : 0;
		const auto id = ch.id;
		p.changes.push_back(ch);
		SortChanges(p);
		return id;
	}

	SpeedChange* CutChange(Part& p, std::size_t cam)
	{
		if (cam == 0 || cam >= p.cameras.size()) {
			return nullptr;
		}
		const auto at = CamSpan(p, cam).first;
		for (auto& ch : p.changes) {
			if (Eq(ch.at, at)) {
				return &ch;
			}
		}
		return nullptr;
	}

	void SetCutSpeed(Part& p, std::size_t cam, int d)
	{
		if (cam == 0 || cam >= p.cameras.size()) {
			return;
		}
		const auto at = CamSpan(p, cam).first;
		auto* k = CutChange(p, cam);
		int x = k ? k->speed : -1;
		x = std::clamp(x + d, -1, p.nSpeeds - 1);
		if (x < 0) {
			if (k) {
				const auto id = k->id;
				std::erase_if(p.changes, [&](const auto& c) { return c.id == id; });
			}
		} else if (k) {
			k->speed = x;
		} else {
			SpeedChange ch;
			ch.at = at;
			ch.speed = x;
			p.changes.push_back(ch);
			SortChanges(p);
		}
	}

	bool MoveCut(Part& p, std::size_t cam, int d)
	{
		if (cam == 0 || cam >= p.cameras.size() || d == 0) {
			return false;
		}
		const double a = p.cameras[cam - 1].seconds + d * 0.5;
		const double b = p.cameras[cam].seconds - d * 0.5;
		if (a < 0.5 - 1e-9 || b < 0.5 - 1e-9) {
			return false;
		}
		KeepCuts(p, [&] {
			p.cameras[cam - 1].seconds = a;
			p.cameras[cam].seconds = b;
		});
		return true;
	}

	bool SetCamLength(Part& p, std::size_t cam, int d)
	{
		if (cam >= p.cameras.size()) {
			return false;
		}
		const double x = std::clamp(p.cameras[cam].seconds + d * 0.5, 0.5, 60.0);
		if (Eq(x, p.cameras[cam].seconds)) {
			return false;
		}
		KeepCuts(p, [&] { p.cameras[cam].seconds = x; });
		return true;
	}

	bool MoveCamera(Part& p, std::size_t cam, int d)
	{
		bool moved = false;
		KeepCuts(p, [&] { moved = MoveIn(p.cameras, cam, d); });
		return moved;
	}

	void DeleteCamera(Part& p, std::size_t cam)
	{
		if (cam >= p.cameras.size()) {
			return;
		}
		KeepCuts(p, [&] { p.cameras.erase(p.cameras.begin() + static_cast<long>(cam)); });
	}

	void SetPartSeconds(Part& p, int d)
	{
		p.seconds = std::clamp(p.seconds + d, 1.0, 300.0);
		FitChanges(p);
	}

	int SpeedAt(const Part& p, double local)
	{
		int s = p.speed;
		for (const auto& ch : p.changes) {  // sorted
			if (ch.at <= local + 1e-9) {
				s = ch.speed;
			}
		}
		return ClampSpeed(p, s);
	}

	std::string WhereIs(const Part& p, const SpeedChange& ch)
	{
		const auto cuts = CutTimes(p);
		for (std::size_t i = 1; i < cuts.size(); ++i) {
			if (Eq(cuts[i], ch.at)) {
				return "Cam " + std::to_string(i + 1) + " starts,";
			}
		}
		if (cuts.empty()) {
			return "";
		}
		std::size_t n = 0;
		for (std::size_t k = 0; k < cuts.size(); ++k) {
			if (ch.at >= cuts[k]) {
				n = k;
			}
		}
		return "in Cam " + std::to_string(n + 1) + ",";
	}

	Spans MakeSpans(const Video& v)
	{
		Spans out;
		double t = 0;
		for (std::size_t ai = 0; ai < v.animations.size(); ++ai) {
			const auto& a = v.animations[ai];
			const double a0 = t;
			out.parts.emplace_back(a.parts.size());
			out.cams.emplace_back(a.parts.size());
			for (std::size_t pi = 0; pi < a.parts.size(); ++pi) {
				const auto& p = a.parts[pi];
				if (!p.on) {
					continue;
				}
				const double p0 = t;
				double c0 = t;
				for (const auto& c : p.cameras) {
					out.cams[ai][pi].emplace_back(c0, c0 + c.seconds);
					c0 += c.seconds;
				}
				t += PartLen(p);
				out.parts[ai][pi] = Span{ p0, t };
				out.list.push_back({ ai, pi, p0, t });
			}
			out.anims.emplace_back(a0, t);
		}
		out.total = t;
		return out;
	}

	namespace
	{
		struct FxInfo
		{
			Fx fx;
			const char* key;
			const char* name;
		};
		constexpr FxInfo kFx[] = {
			{ Fx::Cut, "cut", "Cut" },
			{ Fx::Fade, "fade", "Fade to black" },
			{ Fx::White, "white", "Fade to white" },
			{ Fx::Whip, "whip", "Whip" },
			{ Fx::Blur, "blur", "Blur" },
			{ Fx::Haze, "haze", "Haze" },
			{ Fx::Dream, "dream", "Dream" },
		};
	}

	const char* FxKey(Fx f) { return kFx[static_cast<int>(f)].key; }
	const char* FxName(Fx f) { return kFx[static_cast<int>(f)].name; }

	Fx FxFromKey(const std::string& k)
	{
		for (const auto& x : kFx) {
			if (k == x.key) {
				return x.fx;
			}
		}
		return Fx::Cut;
	}

	FxNow FxAt(const Video& v, const Spans& s, double t)
	{
		FxNow best;
		bool havePrev = false;
		double prevStart = 0;
		for (const auto& seg : s.list) {
			const auto& p = v.animations[seg.ai].parts[seg.pi];
			const auto& spans = s.cams[seg.ai][seg.pi];
			for (std::size_t i = 0; i < p.cameras.size() && i < spans.size(); ++i) {
				const auto& c = p.cameras[i];
				const auto [start, end] = spans[i];
				if (c.fx != Fx::Cut) {
					// Half before the cut, half after; never longer than half of the cameras on either side.
					double h = std::min(c.fxSeconds / 2, (end - start) / 2);
					if (havePrev) {
						h = std::min(h, (start - prevStart) / 2);
					}
					// Fades can stay full after the cut (hold), then fade in. Hold + fade in fit in this camera.
					const double hold = FxIsFade(c.fx) ? std::clamp(c.fxHold, 0.0, std::max(0.0, end - start - h)) : 0.0;
					double amount = 0;
					if (t >= start && t <= start + hold) {
						amount = 1;
					} else {
						const double d = t < start ? start - t : t - start - hold;
						if (h > 1e-6 && d < h) {
							amount = 1 - d / h;
						}
					}
					amount *= FxHasStrength(c.fx) ? c.fxStrength : 1.0;
					if (amount > best.amount) {
						best = { c.fx, amount };
					}
				}
				havePrev = true;
				prevStart = start;
			}
			if (p.cameras.empty()) {
				havePrev = true;  // OStim's camera covers this part: a cut into the next part may use all of it
				prevStart = seg.start;
			}
		}
		return best;
	}

	Camera CamAt(const Camera& c, double f)
	{
		if (!c.moving) {
			return c;
		}
		f = std::clamp(f, 0.0, 1.0);
		const double e = c.smooth ? f * f * (3 - 2 * f) : f;
		auto mix = [e](double a, double b) { return a + (b - a) * e; };
		Camera out = c;
		for (std::size_t i = 0; i < 3; ++i) {
			out.pos[i] = mix(c.pos[i], c.endPos[i]);
		}
		// free cam: turn the short way round (170 -> -170 is 20 degrees, not 340)
		double dy = c.endYaw - c.yaw;
		if (!c.firstPerson) {
			dy = std::fmod(dy + 540.0, 360.0) - 180.0;
		}
		out.yaw = c.yaw + dy * e;
		if (!c.firstPerson) {
			out.yaw = std::fmod(out.yaw + 540.0, 360.0) - 180.0;
		}
		if (c.firstPerson) {
			out.pitch = mix(c.pitch, c.endPitch);
		} else {
			// the short way too: a tilt saved as 350 is -10, not a full spin
			const double sp = WrapDeg(c.pitch);
			out.pitch = sp + WrapDeg(c.endPitch - sp) * e;
		}
		out.fov = mix(c.fov, c.endFov);
		return out;
	}

	double WrapDeg(double a)
	{
		a = std::fmod(a + 180.0, 360.0);
		if (a < 0) {
			a += 360.0;
		}
		return a - 180.0;
	}

	void SetEndToStart(Camera& c)
	{
		c.endPos = c.pos;
		c.endYaw = c.yaw;
		c.endPitch = c.pitch;
		c.endFov = c.fov;
		c.endSet = true;
	}

	FxNow EdgeFxAt(const Video& v, double from, double to, double t, bool in, bool out)
	{
		FxNow best;
		const double len = to - from;
		auto one = [&](const EdgeFade& f, double d) {
			const double sec = std::min(f.seconds, len);
			if (sec > 1e-6 && d < sec) {
				const double amount = 1 - std::max(0.0, d) / sec;
				if (amount > best.amount) {
					best = { f.white ? Fx::White : Fx::Fade, amount };
				}
			}
		};
		if (in) {
			one(v.fadeIn, t - from);
		}
		if (out) {
			one(v.fadeOut, to - t);
		}
		return best;
	}
}
