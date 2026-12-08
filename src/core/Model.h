#pragma once
// The video data and the timing rules. Pure C++: it builds into the plugin and into the native tests.

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dir
{
	std::uint32_t NewId();

	// The transition into a camera. Cut = none. Fade and White are screen fades; Whip, Blur, Haze and Dream are game blur effects.
	enum class Fx
	{
		Cut,
		Fade,   // to black
		White,  // to white
		Whip,
		Blur,
		Haze,
		Dream
	};
	inline constexpr int kFxCount = 7;
	const char* FxKey(Fx f);   // save key: "cut", "fade", ...
	const char* FxName(Fx f);  // menu word: "Cut", "Fade to black", ...
	inline bool FxIsFade(Fx f) { return f == Fx::Fade || f == Fx::White; }
	inline bool FxHasStrength(Fx f) { return f != Fx::Cut && !FxIsFade(f); }
	Fx FxFromKey(const std::string& k);

	struct Camera
	{
		double seconds{ 3 };
		bool firstPerson{ false };              // the player's eyes (Improved Camera); pos is not used
		std::array<double, 3> pos{ 0, 0, 0 };  // side, forward, height, in actor 0's frame
		double yaw{ 0 };                        // degrees, relative to actor 0's heading (first person: to the player's body)
		double pitch{ 0 };
		double fov{ 70 };
		Fx fx{ Fx::Cut };        // transition into this camera
		double fxSeconds{ 1 };   // whole transition length, centred on the cut
		double fxStrength{ 1 };  // 0.1-1: how strong a blur effect gets (not used by Cut and the fades)
		double fxHold{ 0 };      // fades only: seconds the screen stays fully black / white after the cut (0-5)
		// Movement: a moving camera glides from its view (above) to the end view over its length.
		// First person: only the look (yaw, pitch) and zoom move.
		bool moving{ false };
		bool smooth{ true };  // true: slow start and stop; false: steady, the same speed all the way
		std::array<double, 3> endPos{ 0, 0, 0 };
		double endYaw{ 0 }, endPitch{ 0 }, endFov{ 70 };
		bool endSet{ false };  // not saved: the end view was set once (turning movement off and on keeps it)
		std::uint32_t id{ NewId() };  // runtime identity, not saved
	};
	// The view of camera c at f (0 = its start, 1 = its end). A still camera gives its own view.
	Camera CamAt(const Camera& c, double f);
	double WrapDeg(double a);  // an angle in -180..180 (350 -> -10)
	void SetEndToStart(Camera& c);  // the end view = the start view (movement just turned on)
	inline constexpr double kFirstPersonLook = 40;  // Improved Camera's look limit in scenes (fScripted, fScriptedPitch)

	struct SpeedChange
	{
		double at{ 0 };  // seconds into the part
		int speed{ 0 };  // 0-based
		std::uint32_t id{ NewId() };
	};

	struct Part
	{
		std::string scene;
		bool on{ true };
		double seconds{ 20 };  // used when the part has no cameras
		int speed{ 0 };        // start speed, 0-based
		bool tng{ true };
		std::vector<Camera> cameras;
		std::vector<SpeedChange> changes;  // kept sorted by time
		// From the scene file, not saved.
		int nSpeeds{ 1 };
		bool climax{ false };
	};

	struct Animation
	{
		std::string name;
		std::vector<Part> parts;
		std::uint32_t id{ NewId() };
	};

	// A fade in at the start or out at the end of the whole video. seconds 0 = off.
	struct EdgeFade
	{
		double seconds{ 0 };
		bool white{ false };
	};
	inline constexpr double kEdgeFadeMax = 5;

	struct Video
	{
		std::string name;
		std::vector<Animation> animations;
		EdgeFade fadeIn, fadeOut;
		std::string file;  // file name in the videos folder
		std::uint32_t id{ NewId() };
	};

	// The values new cameras start with. The user sets them on the Defaults page; saved in defaults.json.
	struct Defaults
	{
		double camSeconds{ 3 };  // a new camera's length (the first camera of a part takes the part's length)
		double fov{ 0 };         // zoom; 0 = the game's zoom when the camera is made
		Fx fx{ Fx::Cut };
		double fxSeconds{ 1 };
		double fxStrength{ 1 };
		double fxHold{ 0 };
		bool smooth{ true };  // movement feel
	};
	inline constexpr double kHoldMax = 5;

	using Span = std::pair<double, double>;

	inline bool Eq(double a, double b) { return a - b < 1e-6 && b - a < 1e-6; }
	double Snap(double x);  // to 0.5 s steps
	std::string Fmt(double s);  // m:ss
	std::string Sec(double s);  // "4.0 s"
	std::string PartName(const Animation& a, std::size_t pi);  // "Part 2" or "Climax"
	std::string PartNameLower(const Animation& a, std::size_t pi);  // "part 2" or "climax"

	double PartLen(const Part& p);
	double AnimLen(const Animation& a);
	double VideoLen(const Video& v);
	std::vector<double> CutTimes(const Part& p);
	Span CamSpan(const Part& p, std::size_t i);

	SpeedChange* FindChange(Part& p, std::uint32_t id);
	const SpeedChange* FindChange(const Part& p, std::uint32_t id);
	void SortChanges(Part& p);
	bool TimeUsed(const Part& p, double x, std::uint32_t except = 0);
	std::optional<double> FreeTime(const Part& p, double lo, double hi);
	bool MoveChange(Part& p, std::uint32_t id, int d, double lo = 0.5, double hi = 1e9);
	void FitChanges(Part& p);
	void KeepCuts(Part& p, const std::function<void()>& fn);
	void AddCamera(Part& p, Camera c);  // the first one takes the part's length, others keep c.seconds
	std::optional<std::uint32_t> AddChange(Part& p, double lo = 0, double hi = 1e9);
	SpeedChange* CutChange(Part& p, std::size_t cam);
	void SetCutSpeed(Part& p, std::size_t cam, int d);
	bool MoveCut(Part& p, std::size_t cam, int d);  // cam >= 1: moves the cut before it
	bool SetCamLength(Part& p, std::size_t cam, int d);
	bool MoveCamera(Part& p, std::size_t cam, int d);
	void DeleteCamera(Part& p, std::size_t cam);
	void SetPartSeconds(Part& p, int d);
	int SpeedAt(const Part& p, double local);
	std::string WhereIs(const Part& p, const SpeedChange& ch);
	int ClampSpeed(const Part& p, int s);

	// Time spans of one video. Only parts that are on take time.
	struct Seg
	{
		std::size_t ai, pi;
		double start, end;
	};
	struct Spans
	{
		std::vector<Span> anims;
		std::vector<std::vector<std::optional<Span>>> parts;
		std::vector<std::vector<std::vector<Span>>> cams;
		std::vector<Seg> list;
		double total{ 0 };
	};
	Spans MakeSpans(const Video& v);

	// Transition strength at video time t: amount 0..1 (1 = at the cut) and which effect.
	struct FxNow
	{
		Fx fx{ Fx::Cut };
		double amount{ 0 };
	};
	FxNow FxAt(const Video& v, const Spans& s, double t);
	// The start / end fades of a play from..to. in / out: whether this play uses them.
	FxNow EdgeFxAt(const Video& v, double from, double to, double t, bool in, bool out);

	template <class T>
	bool MoveIn(std::vector<T>& v, std::size_t i, int d)
	{
		const auto j = static_cast<long long>(i) + d;
		if (i >= v.size() || j < 0 || j >= static_cast<long long>(v.size())) {
			return false;
		}
		std::swap(v[i], v[static_cast<std::size_t>(j)]);
		return true;
	}
}
