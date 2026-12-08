#include "OStim.h"

#include "Menu.h"

#include "Settings.h"

namespace OStim
{
	namespace
	{
		constexpr auto kPlugin = "OStim.esp"sv;
		constexpr RE::FormID kActorCountFaction = 0xECA;

		struct KeyGlobal
		{
			RE::FormID formID;
			std::string_view editorID;
			bool block;
			RE::TESGlobal* global{ nullptr };
		};
		// Local FormIDs in OStim.esp 7.4.0.0a (same as OStim Pad).
		std::array<KeyGlobal, 16> s_keys{ {
			{ 0xE28, "OStimKeyUp"sv, true },
			{ 0xE29, "OStimKeyDown"sv, true },
			{ 0xE2A, "OStimKeyLeft"sv, true },
			{ 0xE2B, "OStimKeyRight"sv, true },
			{ 0xE2C, "OStimKeyYes"sv, true },
			{ 0xE2D, "OStimKeyEnd"sv, true },
			{ 0xE2E, "OStimKeyToggle"sv, true },
			{ 0xDE8, "OStimKeySpeedUp"sv, true },
			{ 0xDE9, "OStimKeySpeedDown"sv, true },
			{ 0xDEA, "OStimKeyPullOut"sv, true },
			{ 0xDEB, "OStimKeyAutoMode"sv, true },
			{ 0xDEC, "OStimKeyFreeCam"sv, false },
			{ 0xEE9, "OStimKeyHideUI"sv, false },
			{ 0xE41, "OStimKeySearch"sv, true },
			{ 0xDE2, "OStimKeyAlignment"sv, true },
			{ 0xDE7, "OStimKeySceneStart"sv, true },
		} };

		RE::TESFaction* s_faction{ nullptr };
		std::atomic_bool s_running{ false };
		std::atomic_bool s_ended{ false };
		std::atomic_bool s_changed{ false };
		std::atomic_int s_thread{ 0 };
		std::mutex s_lock;
		std::string s_scene;
		std::vector<RE::ActorHandle> s_actors;
		std::vector<std::pair<RE::GFxMovieView*, bool>> s_hidden;
		bool s_dimmed{ false };

		// A Papyrus callback that runs a function with the result.
		class Callback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit Callback(std::function<void(const RE::BSScript::Variable&)> a_fn) : _fn(std::move(a_fn)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				if (_fn) {
					_fn(a_result);
				}
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(const RE::BSScript::Variable&)> _fn;
		};

		template <class... Args>
		void Call(const char* a_class, const char* a_fn, std::function<void(const RE::BSScript::Variable&)> a_result, Args&&... a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) {
				logger::error("papyrus: no VM for {}.{}", a_class, a_fn);
				return;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			if (a_result) {
				cb.reset(new Callback(std::move(a_result)));
			}
			auto* args = RE::MakeFunctionArguments(std::forward<Args>(a_args)...);
			if (!vm->DispatchStaticCall(a_class, a_fn, args, cb)) {
				logger::error("papyrus: {}.{} could not be called", a_class, a_fn);
			}
		}

		class EventSink : public RE::BSTEventSink<SKSE::ModCallbackEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
			{
				if (!a_event) {
					return RE::BSEventNotifyControl::kContinue;
				}
				const std::string_view name = a_event->eventName.c_str();
				if (name == "ostim_start"sv) {
					s_running = true;
					s_ended = false;
					logger::info("ostim: player scene started");
					Refresh();
					Menu::EnsureShown("scene started");
				} else if (name == "ostim_end"sv) {
					s_running = false;
					s_ended = true;
					logger::info("ostim: player scene ended");
				} else if (name == "ostim_scenechanged"sv) {
					const std::string id = a_event->strArg.c_str() ? a_event->strArg.c_str() : "";
					{
						std::scoped_lock l(s_lock);
						s_scene = id;
					}
					s_changed = true;
					logger::info("ostim: scene changed to {}", id);
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		RE::GFxMovieView* MovieOf(std::string_view a_name)
		{
			auto* ui = RE::UI::GetSingleton();
			auto menu = ui ? ui->GetMenu(a_name) : nullptr;
			return menu ? menu->uiMovie.get() : nullptr;
		}
	}

	bool Init()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh || !dh->LookupModByName(kPlugin)) {
			logger::error("{} is not loaded, Director stays off", kPlugin);
			return false;
		}
		s_faction = dh->LookupForm<RE::TESFaction>(kActorCountFaction, kPlugin);
		if (!s_faction) {
			logger::error("OStimActorCountFaction 0x{:X} not found, Director stays off", kActorCountFaction);
			return false;
		}
		for (auto& k : s_keys) {
			k.global = dh->LookupForm<RE::TESGlobal>(k.formID, kPlugin);
			if (!k.global) {
				logger::warn("{} (0x{:X}) not found: that OStim key is not blocked while Director is open", k.editorID, k.formID);
			}
		}
		logger::info("ostim: found the actor faction and the key globals");
		return true;
	}

	void RegisterEvents()
	{
		static EventSink sink;
		SKSE::GetModCallbackEventSource()->AddEventSink(&sink);
	}

	void Reset()
	{
		s_running = false;
		s_ended = false;
		s_changed = false;
		std::scoped_lock l(s_lock);
		s_scene.clear();
		s_actors.clear();
		s_hidden.clear();
		s_dimmed = false;
	}

	bool PlayerInScene()
	{
		if (!s_running || !s_faction) {
			return false;
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		return player && player->IsInFaction(s_faction);
	}

	bool TakeSceneEnded() { return s_ended.exchange(false); }
	bool TakeSceneChanged() { return s_changed.exchange(false); }

	std::string CurrentScene()
	{
		std::scoped_lock l(s_lock);
		return s_scene;
	}

	void SetCurrentScene(const std::string& id)
	{
		std::scoped_lock l(s_lock);
		s_scene = id;
	}

	void Refresh()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return;
		}
		RE::Actor* actor = player;
		Call("OActor", "GetSceneID", [](const RE::BSScript::Variable& r) {
			const int tid = r.IsInt() ? r.GetSInt() : 0;
			s_thread = tid < 0 ? 0 : tid;
			logger::info("ostim: player thread id {}", tid);
			Call("OThread", "GetScene", [](const RE::BSScript::Variable& s) {
				if (s.IsString()) {
					const std::string id(s.GetString());
					SetCurrentScene(id);
					logger::info("ostim: current scene {}", id);
				}
			}, static_cast<std::int32_t>(s_thread.load()));
			Call("OThread", "GetActors", [](const RE::BSScript::Variable& a) {
				std::vector<RE::ActorHandle> out;
				if (a.IsArray()) {
					if (auto arr = a.GetArray()) {
						for (std::uint32_t i = 0; i < arr->size(); ++i) {
							if (auto* act = (*arr)[i].Unpack<RE::Actor*>()) {
								out.push_back(act->GetHandle());
								logger::info("ostim: actor {} = {} ({:08X})", i, act->GetName(), act->GetFormID());
							}
						}
					}
				}
				std::scoped_lock l(s_lock);
				s_actors = std::move(out);
			}, static_cast<std::int32_t>(s_thread.load()));
		}, std::move(actor));
	}

	std::vector<RE::ActorHandle> Actors()
	{
		std::scoped_lock l(s_lock);
		return s_actors;
	}

	void WarpTo(const std::string& scene)
	{
		logger::info("ostim: OThread.WarpTo({}, {})", s_thread.load(), scene);
		Call("OThread", "WarpTo", nullptr, static_cast<std::int32_t>(s_thread.load()), RE::BSFixedString(scene), false);
		SetCurrentScene(scene);
	}

	void SetSpeed(int speed)
	{
		logger::info("ostim: OThread.SetSpeed({}, {})", s_thread.load(), speed);
		Call("OThread", "SetSpeed", nullptr, static_cast<std::int32_t>(s_thread.load()), static_cast<std::int32_t>(speed));
	}

	void StopAutoMode()
	{
		logger::info("ostim: OThread.StopAutoMode({})", s_thread.load());
		Call("OThread", "StopAutoMode", nullptr, static_cast<std::int32_t>(s_thread.load()));
	}

	void Notify(const std::string& text)
	{
		Call("Debug", "Notification", nullptr, RE::BSFixedString(text));
	}

	std::vector<std::uint32_t> KeyboardKeysToBlock()
	{
		std::vector<std::uint32_t> out;
		for (const auto& k : s_keys) {
			if (k.block && k.global) {
				const auto code = static_cast<std::uint32_t>(k.global->value);
				if (code >= 2 && code < 256) {
					out.push_back(code);
				}
			}
		}
		return out;
	}

	void HideMenus(bool hide)
	{
		auto* ui = RE::UI::GetSingleton();
		if (!ui) {
			return;
		}
		if (hide) {
			s_hidden.clear();
			for (auto& [name, entry] : ui->menuMap) {
				std::string n = name.c_str();
				std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (!n.starts_with("ostim") || n == "ostimdirectormenu" || !entry.menu || !entry.menu->uiMovie) {
					continue;
				}
				auto* movie = entry.menu->uiMovie.get();
				const bool vis = movie->GetVisible();
				s_hidden.emplace_back(movie, vis);
				if (vis) {
					movie->SetVisible(false);
				}
				logger::info("ostim: hid menu {} (was {})", name.c_str(), vis ? "shown" : "hidden");
			}
		} else {
			for (auto& [movie, vis] : s_hidden) {
				if (vis) {
					movie->SetVisible(true);
				}
			}
			logger::info("ostim: {} menus shown again", s_hidden.size());
			s_hidden.clear();
		}
	}

	void DimSceneMenu(bool dim)
	{
		if (dim == s_dimmed) {
			return;
		}
		if (auto* movie = MovieOf("OstimSceneMenu"sv)) {
			RE::GFxValue alpha{ dim ? 35.0 : 100.0 };
			movie->SetVariable("_root._alpha", alpha);
			s_dimmed = dim;
			logger::info("ostim: scene menu {}", dim ? "dimmed" : "back to full");
		}
	}
}
