#include "Menu.h"

#include "CameraTool.h"
#include "Director.h"
#include "Input.h"
#include "Layout.h"
#include "OStim.h"
#include "Settings.h"
#include "Transition.h"
#include "VideoIO.h"

namespace Menu
{
	namespace
	{
		std::filesystem::path VideosDir()
		{
			auto d = logger::log_directory();
			if (!d) {
				return "OStimDirector/videos";
			}
			return *d / "OStimDirector" / "videos";
		}

		// Next to the videos folder, not in it: every .json in there is read as a video.
		std::filesystem::path DefaultsFile() { return VideosDir().parent_path() / "defaults.json"; }

		// The game side of Director.
		class GameHost : public dir::Host
		{
		public:
			bool loading{ false };
			bool playing{ false };
			int speed{ -1 };

			std::string CurrentScene() override { return OStim::CurrentScene(); }

			bool CanPlay(const dir::Animation& a, std::string& why) override
			{
				if (a.parts.empty()) {
					why = "no parts";
					return false;
				}
				const auto* s = Scenes().Get(a.parts[0].scene);
				if (!s) {
					why = "scene " + a.parts[0].scene + " is not installed";
					return false;
				}
				const auto n = static_cast<int>(OStim::Actors().size());
				if (n == 0) {
					logger::info("play: actor count unknown, playing {} anyway", a.name);
					return true;
				}
				if (s->nActors != n) {
					why = "it is for " + std::to_string(s->nActors) + " actors, the scene has " + std::to_string(n);
					return false;
				}
				return true;
			}

			void WarpTo(const std::string& scene) override
			{
				if (!loading) {
					OStim::WarpTo(scene);
				}
			}

			void SetSpeed(int s) override
			{
				speed = s;
				if (!loading) {
					OStim::SetSpeed(s);
				}
			}

			void MoveCamera(const dir::Camera& c) override
			{
				if (loading || (c.firstPerson && !OStim::PlayerInScene())) {
					return;
				}
				CameraTool::Move(c);
			}

			void SetCamera(const dir::Camera* c) override
			{
				if (loading) {
					return;
				}
				if (c && c->firstPerson && !OStim::PlayerInScene()) {
					logger::warn("camera: first-person camera skipped, the player is not in the scene");
					OStim::Notify("First-person camera skipped: the player is not in this scene.");
					return;
				}
				if (c) {
					CameraTool::Apply(*c);
				} else {
					CameraTool::Release();
				}
			}

			void SetFx(dir::Fx fx, double amount) override
			{
				if (!loading) {
					Transition::Set(fx, amount);
				}
			}

			void PlayBegin() override
			{
				playing = true;
				speed = -1;
				if (loading) {
					return;
				}
				OStim::StopAutoMode();
				OStim::HideMenus(true);
			}

			void PlayEnd() override
			{
				playing = false;
				if (loading) {
					return;
				}
				OStim::HideMenus(false);
			}

			void Notice(const std::string& t) override
			{
				logger::info("notice: {}", t);
				if (!loading) {
					OStim::Notify(t);
				}
			}

			void Log(const std::string& t) override { logger::info("{}", t); }

			dir::SceneDB& Scenes() override
			{
				if (!_scanned) {
					_scanned = true;
					_db.log = [](const std::string& s) { logger::warn("{}", s); };
					const auto n = _db.AddRoot("Data/SKSE/Plugins/OStim/scenes");
					logger::info("scenes: {} scene files found in Data/SKSE/Plugins/OStim/scenes", n);
				}
				return _db;
			}

			std::optional<dir::Camera> CaptureView(std::string& why) override { return CameraTool::Capture(why); }
			std::optional<dir::Camera> CaptureFirstPerson(std::string& why) override { return CameraTool::CaptureFirstPerson(why); }
			void ShowCamera(const dir::Camera& c) override { CameraTool::Apply(c); }

			void SaveVideo(dir::Video& v) override
			{
				std::string err;
				if (dir::SaveVideo(VideosDir(), v, err)) {
					logger::info("file: saved \"{}\" to {}", v.name, v.file);
				} else {
					logger::error("file: could not save \"{}\": {}", v.name, err);
					OStim::Notify("Director could not save " + v.name);
				}
			}

			void SaveDefaults(const dir::Defaults& d) override
			{
				std::string err;
				if (!dir::SaveDefaults(DefaultsFile(), d, err)) {
					logger::error("file: could not save the defaults: {}", err);
				}
			}

			void RemoveVideo(const dir::Video& v) override
			{
				std::string err;
				if (dir::RemoveVideo(VideosDir(), v, err)) {
					logger::info("file: deleted {}", v.file);
				} else {
					logger::error("file: could not delete {}: {}", v.file, err);
				}
			}

		private:
			dir::SceneDB _db;
			bool _scanned{ false };
		};

		// The game's translation of a "$Key" (OStim scene names), remembered.
		bool Translate(const std::string& key, std::string& out)
		{
			static std::unordered_map<std::string, std::string> cache;
			if (const auto it = cache.find(key); it != cache.end()) {
				out = it->second;
				return !out.empty();
			}
			std::string t;
			if (!SKSE::Translation::Translate(key, t)) {
				t.clear();
			}
			logger::info("draw: translation {} -> \"{}\"", key, t.empty() ? "(none)" : t);
			cache[key] = t;
			out = t;
			return !t.empty();
		}

		GameHost s_host;
		dir::Director s_director{ s_host };
		dir::Layout s_layout;
		bool s_videosLoaded{ false };

		// Draws the layout's boxes, lines and text into one movie clip.
		class Gfx
		{
		public:
			// A black or white screen under Director's own boxes. Each colour is its own clip, made once; then only
			// its alpha changes.
			void Fade(RE::GFxMovieView* movie, double amount, bool white)
			{
				if (std::abs(amount - _fade) < 0.002 && white == _white) {
					return;
				}
				_fade = amount;
				_white = white;
				RE::GFxValue root;
				if (!movie->GetVariable(&root, "_root")) {
					return;
				}
				FadeClip(root, "dirFade", 5, 0x000000, white ? 0 : amount);
				FadeClip(root, "dirFadeW", 6, 0xFFFFFF, white ? amount : 0);
			}

			void FadeClip(RE::GFxValue& root, const char* name, int depth, std::uint32_t colour, double amount)
			{
				RE::GFxValue clip;
				if (!root.GetMember(name, &clip) || !clip.IsDisplayObject()) {
					if (amount <= 0.002) {
						return;  // not made yet and not needed
					}
					root.CreateEmptyMovieClip(&clip, name, depth);
					if (!clip.IsDisplayObject()) {
						logger::error("fx: could not make the fade layer {}", name);
						return;
					}
					dir::Prim p;
					p.t = dir::Prim::T::Rect;
					p.fill = colour;
					p.fillA = 1;
					Shape(clip, p, { { -4000, -4000 }, { 8000, -4000 }, { 8000, 8000 }, { -4000, 8000 } }, true);
					logger::info("fx: fade layer {} made", name);
				}
				clip.SetMember("_alpha", RE::GFxValue(amount * 100));
				clip.SetMember("_visible", RE::GFxValue(amount > 0.002));
			}

			void Draw(RE::GFxMovieView* movie, const std::vector<dir::Prim>& prims, double scale)
			{
				RE::GFxValue root;
				if (!movie->GetVariable(&root, "_root")) {
					return;
				}
				RE::GFxValue old;
				if (root.GetMember("dirLayer", &old) && old.IsDisplayObject()) {
					old.Invoke("removeMovieClip");
				}
				RE::GFxValue layer;
				root.CreateEmptyMovieClip(&layer, "dirLayer", 10);
				if (!layer.IsDisplayObject()) {
					if (!_warned) {
						logger::error("draw: could not make a movie clip in OStimDirector.swf");
						_warned = true;
					}
					return;
				}
				layer.SetMember("_xscale", RE::GFxValue(scale * 100));
				layer.SetMember("_yscale", RE::GFxValue(scale * 100));
				RE::GFxValue g;
				layer.CreateEmptyMovieClip(&g, "g", 1);
				RE::GFxValue fmt;
				movie->CreateObject(&fmt, "TextFormat");
				const auto font = Settings::Font();
				int depth = 2;
				for (const auto& p : prims) {
					switch (p.t) {
					case dir::Prim::T::Rect:
						Shape(g, p, { { p.x, p.y }, { p.x + p.w, p.y }, { p.x + p.w, p.y + p.h }, { p.x, p.y + p.h } }, true);
						break;
					case dir::Prim::T::Poly:
						Shape(g, p, p.pts, p.closed);
						break;
					case dir::Prim::T::Circle: {
						std::vector<std::pair<double, double>> pts;
						for (int i = 0; i < 20; ++i) {
							const double a = i * 6.283185307 / 20;
							pts.emplace_back(p.x + p.w * std::cos(a), p.y + p.w * std::sin(a));
						}
						Shape(g, p, pts, true);
						break;
					}
					case dir::Prim::T::Text:
						Text(layer, fmt, font, p, depth++);
						break;
					}
				}
			}

		private:
			static void Shape(RE::GFxValue& g, const dir::Prim& p, const std::vector<std::pair<double, double>>& pts, bool closed)
			{
				if (pts.size() < 2) {
					return;
				}
				if (p.strokeA > 0) {
					std::array<RE::GFxValue, 3> ls{ RE::GFxValue(p.strokeW), RE::GFxValue(static_cast<double>(p.stroke)), RE::GFxValue(p.strokeA * 100) };
					g.Invoke("lineStyle", ls);
				} else {
					g.Invoke("lineStyle");
				}
				const bool fill = p.fillA > 0 && closed;
				if (fill) {
					std::array<RE::GFxValue, 2> bf{ RE::GFxValue(static_cast<double>(p.fill)), RE::GFxValue(p.fillA * 100) };
					g.Invoke("beginFill", bf);
				}
				std::array<RE::GFxValue, 2> pt{ RE::GFxValue(pts[0].first), RE::GFxValue(pts[0].second) };
				g.Invoke("moveTo", pt);
				for (std::size_t i = 1; i < pts.size(); ++i) {
					pt = { RE::GFxValue(pts[i].first), RE::GFxValue(pts[i].second) };
					g.Invoke("lineTo", pt);
				}
				if (closed) {
					pt = { RE::GFxValue(pts[0].first), RE::GFxValue(pts[0].second) };
					g.Invoke("lineTo", pt);
				}
				if (fill) {
					g.Invoke("endFill");
				}
			}

			void Text(RE::GFxValue& layer, RE::GFxValue& fmt, const std::string& font, const dir::Prim& p, int depth)
			{
				const std::string name = "t" + std::to_string(depth);
				std::array<RE::GFxValue, 6> args{ RE::GFxValue(name.c_str()), RE::GFxValue(static_cast<double>(depth)), RE::GFxValue(p.x), RE::GFxValue(p.y - 2),
					RE::GFxValue(p.w), RE::GFxValue(p.h + 4) };
				layer.Invoke("createTextField", args);
				RE::GFxValue tf;
				if (!layer.GetMember(name.c_str(), &tf) || !tf.IsDisplayObject()) {
					if (!_warned) {
						logger::error("draw: createTextField failed");
						_warned = true;
					}
					return;
				}
				tf.SetMember("embedFonts", RE::GFxValue(true));
				tf.SetMember("selectable", RE::GFxValue(false));
				tf.SetMember("multiline", RE::GFxValue(p.wrap));
				tf.SetMember("wordWrap", RE::GFxValue(p.wrap));
				fmt.SetMember("font", RE::GFxValue(font.c_str()));
				fmt.SetMember("size", RE::GFxValue(p.size));
				fmt.SetMember("color", RE::GFxValue(static_cast<double>(p.fill)));
				fmt.SetMember("align", RE::GFxValue(p.align == 1 ? "center" : p.align == 2 ? "right" : "left"));
				fmt.SetMember("letterSpacing", RE::GFxValue(p.spacing));
				std::array<RE::GFxValue, 1> f{ fmt };
				tf.Invoke("setNewTextFormat", f);
				tf.SetMember("text", RE::GFxValue(p.text.c_str()));
				tf.Invoke("setTextFormat", f);
				tf.SetMember("_alpha", RE::GFxValue(p.fillA * 100));
				if (!_fontChecked) {
					_fontChecked = true;
					RE::GFxValue w;
					tf.GetMember("textWidth", &w);
					const double tw = w.IsNumber() ? w.GetNumber() : -1;
					if (tw <= 0) {
						logger::warn("draw: text \"{}\" has width {} with font {}: the font may be missing, try Font=$EverywhereFont in the ini", p.text, tw, font);
					} else {
						logger::info("draw: font {} works (text \"{}\" is {:.0f} px wide, layout guessed {:.0f})", font, p.text, tw, p.text.size() * p.size * Settings::CharWidth());
					}
				}
			}

			bool _warned{ false };
			bool _fontChecked{ false };
			double _fade{ -1 };
			bool _white{ false };
		};

		class DirectorMenu : public RE::IMenu
		{
		public:
			DirectorMenu()
			{
				depthPriority = static_cast<std::int8_t>(Settings::DepthPriority());
				menuFlags.set(RE::UI_MENU_FLAGS::kAlwaysOpen, RE::UI_MENU_FLAGS::kRequiresUpdate, RE::UI_MENU_FLAGS::kAllowSaving);
				inputContext = Context::kNone;
				auto* sf = RE::BSScaleformManager::GetSingleton();
				const bool ok = sf && sf->LoadMovieEx(this, "OStimDirector", RE::BSScaleformManager::ScaleModeType::kShowAll, 0.0F, [](RE::GFxMovieDef*) {});
				if (ok && uiMovie) {
					uiMovie->SetVisible(true);
					logger::info("menu: OStimDirector.swf loaded");
				} else {
					logger::error("menu: Interface/OStimDirector.swf did not load, nothing can be drawn");
				}
			}

			~DirectorMenu() override { logger::warn("menu: the overlay menu was closed (destroyed)"); }

			static RE::IMenu* Create() { return new DirectorMenu(); }

			RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& a_message) override
			{
				const auto t = a_message.type.get();
				if (t == RE::UI_MESSAGE_TYPE::kHide || t == RE::UI_MESSAGE_TYPE::kForceHide) {
					logger::warn("menu: the game sent {} to the overlay menu", t == RE::UI_MESSAGE_TYPE::kHide ? "Hide" : "ForceHide");
				}
				return RE::IMenu::ProcessMessage(a_message);
			}

			void AdvanceMovie(float a_interval, std::uint32_t a_currentTime) override
			{
				Frame(a_interval);
				RE::IMenu::AdvanceMovie(a_interval, a_currentTime);
			}

		private:
			void Frame(float dt)
			{
				auto* ui = RE::UI::GetSingleton();
				const bool paused = ui && ui->GameIsPaused();
				CameraTool::Update();

				if (OStim::TakeSceneEnded()) {
					logger::info("director: scene ended");
					s_director.SceneEnded();
					_dirty = true;
				}
				if (OStim::TakeSceneChanged() && s_host.playing && s_host.speed >= 0) {
					// A new scene starts at its own speed: send ours again.
					OStim::SetSpeed(s_host.speed);
				}
				for (const auto c : Input::TakeCommands()) {
					if (c == dir::Cmd::Close && !s_director.Owns()) {
						if (!OStim::PlayerInScene()) {
							logger::info("director: not opened, no OStim scene");
							continue;
						}
						OStim::Refresh();
					}
					s_director.Command(c);
					_dirty = true;
				}
				if (const auto typed = Input::TakeText(); !typed.empty()) {
					s_director.TypeText(typed);
					_dirty = true;
				}
				if (!paused) {
					s_director.Update(dt);
				}
				Transition::Update();
				if (uiMovie) {
					_gfx.Fade(uiMovie.get(), Transition::FadeAmount(), Transition::FadeWhite());
				}
				Input::SetOwned(s_director.Owns());
				Input::SetTextMode(s_director.WantsText());
				if (_wasOpen && !s_director.IsOpen() && !s_host.playing) {
					CameraTool::Release();  // Look / live edits may have turned free cam on
				}
				_wasOpen = s_director.IsOpen();
				OStim::DimSceneMenu(s_director.IsOpen() && !s_host.playing);

				// redraw: on a change, every 0.1 s while playing, when the toast ends
				_sincePlayDraw += dt;
				const bool wasToast = _hadToast;
				_hadToast = !s_director.Toast().empty();
				if (s_host.playing && _sincePlayDraw >= 0.1F) {
					_dirty = true;
				}
				if (wasToast != _hadToast) {
					_dirty = true;
				}
				const bool show = !paused;
				if (uiMovie && show != _shown) {
					uiMovie->SetVisible(show);
					_shown = show;
				}
				if (!_dirty || !uiMovie) {
					return;
				}
				_dirty = false;
				_sincePlayDraw = 0;
				s_director.padHints = Settings::PadHints();
				s_director.translate = Translate;
				s_director.closeKeyName = Settings::CloseKeyName();
				auto view = s_director.BuildView();
				dir::LocalizeView(view, Translate);
				const double scale = Settings::Scale();
				dir::LayoutOptions o;
				o.width = 1920 / scale;
				o.height = 1080 / scale;
				o.charWidth = Settings::CharWidth();
				const auto prims = s_layout.Build(view, o);
				_gfx.Draw(uiMovie.get(), prims, scale);
			}

			Gfx _gfx;
			bool _dirty{ true };
			bool _shown{ true };
			bool _hadToast{ false };
			bool _wasOpen{ false };
			float _sincePlayDraw{ 0 };
		};
	}

	void Register()
	{
		RE::UI::GetSingleton()->Register(kName, DirectorMenu::Create);
		logger::info("menu: registered {}", kName);
	}

	void Show()
	{
		s_host.loading = false;
		if (auto* q = RE::UIMessageQueue::GetSingleton()) {
			q->AddMessage(RE::BSFixedString(kName), RE::UI_MESSAGE_TYPE::kShow, nullptr);
			logger::info("menu: show requested");
		}
	}

	void EnsureShown(const char* why)
	{
		SKSE::GetTaskInterface()->AddTask([w = std::string(why)] {
			auto* ui = RE::UI::GetSingleton();
			if (s_host.loading || !ui || ui->IsMenuOpen(kName)) {
				return;
			}
			logger::warn("menu: the overlay menu is not open ({}), opening it again", w);
			Show();
		});
	}

	void LoadVideos()
	{
		if (s_videosLoaded) {
			return;
		}
		s_videosLoaded = true;
		std::vector<std::string> errors;
		auto videos = dir::LoadVideos(VideosDir(), errors);
		for (const auto& e : errors) {
			logger::error("file: skipped {}", e);
		}
		// fill speeds and climax flags from the scene files
		auto& db = s_host.Scenes();
		for (auto& v : videos) {
			for (auto& a : v.animations) {
				for (std::size_t i = 0; i < a.parts.size(); ++i) {
					auto& p = a.parts[i];
					if (const auto* s = db.Get(p.scene)) {
						p.nSpeeds = s->nSpeeds;
						p.climax = i + 1 == a.parts.size() && db.IsClimax(p.scene);
					} else {
						logger::warn("file: {} / {}: scene {} is not installed", v.name, a.name, p.scene);
					}
				}
			}
		}
		logger::info("file: {} videos loaded from {}", videos.size(), VideosDir().string());
		s_director.SetVideos(std::move(videos));
		const auto d = dir::LoadDefaults(DefaultsFile());
		s_director.SetDefaults(d);
		logger::info("file: defaults: camera {} s, zoom {}, transition {} {} s, strength {}, hold {} s, feel {}", d.camSeconds, d.fov > 0 ? std::to_string(static_cast<int>(d.fov)) : "game",
			dir::FxKey(d.fx), d.fxSeconds, d.fxStrength, d.fxHold, d.smooth ? "smooth" : "steady");
	}

	void OnPreLoad()
	{
		s_host.loading = true;
		s_director.SceneEnded();
		CameraTool::Reset();
		Transition::Reset();
		Input::Reset();
		Input::SetOwned(false);
		Input::SetTextMode(false);
	}
}
