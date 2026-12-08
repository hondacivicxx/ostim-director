#include "Input.h"

#include "Menu.h"
#include "OStim.h"
#include "Settings.h"

namespace Input
{
	namespace
	{
		using dir::Cmd;

		std::atomic_bool s_owned{ false };
		std::atomic_bool s_text{ false };
		std::mutex s_lock;
		std::vector<Cmd> s_queue;
		std::string s_typed;

		// What happens to one press, decided when it goes down and kept until it goes up.
		struct Route
		{
			bool director{ false };  // Director handles it: nobody else sees it
			bool hasCmd{ false };
			Cmd cmd{ Cmd::Up };
			int repeats{ 0 };
			bool onRelease{ false };  // a Redo-hold button: its command goes on release, unless it made a Redo
			bool chordUsed{ false };
		};
		std::array<Route, 16> s_pad{};     // by bit index of the mask
		std::array<Route, 256> s_keys{};   // by scan code
		bool s_shift{ false };
		bool s_ctrl{ false };

		bool In(const std::vector<std::uint32_t>& list, std::uint32_t v) { return std::ranges::find(list, v) != list.end(); }

		// DirectInput scan code -> text on the Rename page (US layout). 0: not a text key.
		char TextChar(std::uint32_t code, bool shift)
		{
			static constexpr const char* kRow1 = "1234567890";  // 2..11
			static constexpr const char* kRow2 = "qwertyuiop";  // 16..25
			static constexpr const char* kRow3 = "asdfghjkl";   // 30..38
			static constexpr const char* kRow4 = "zxcvbnm";     // 44..50
			char c = 0;
			if (code >= 2 && code <= 11) {
				return kRow1[code - 2];
			} else if (code >= 16 && code <= 25) {
				c = kRow2[code - 16];
			} else if (code >= 30 && code <= 38) {
				c = kRow3[code - 30];
			} else if (code >= 44 && code <= 50) {
				c = kRow4[code - 44];
			} else if (code == 57) {
				return ' ';
			} else if (code == 12) {
				return shift ? '_' : '-';
			} else if (code == 40) {
				return '\'';
			} else if (code == 14) {
				return '\b';
			} else if (code == 1) {
				return '\x1b';  // Esc: cancel
			} else if (code == 28 || code == 156) {
				return '\n';
			}
			return c && shift ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
		}

		// A Redo-hold button (LB) that is down now and belongs to Director.
		Route* HeldRedoButton()
		{
			for (const auto mask : Settings::RedoHold()) {
				for (int i = 0; i < 16; ++i) {
					if (mask == (1u << i) && s_pad[static_cast<std::size_t>(i)].director && s_pad[static_cast<std::size_t>(i)].onRelease) {
						return &s_pad[static_cast<std::size_t>(i)];
					}
				}
			}
			return nullptr;
		}

		int Bit(std::uint32_t mask)
		{
			for (int i = 0; i < 16; ++i) {
				if (mask == (1u << i)) {
					return i;
				}
			}
			return -1;
		}

		void Push(Cmd c)
		{
			std::scoped_lock l(s_lock);
			s_queue.push_back(c);
		}

		bool GameplayInput()
		{
			auto* ui = RE::UI::GetSingleton();
			return ui && !ui->GameIsPaused() && ui->IsCursorHiddenWhenTopmost();
		}

		std::optional<Cmd> CmdForPad(std::uint32_t mask)
		{
			for (const auto& b : Settings::Bindings()) {
				if (std::ranges::find(b.pad, mask) != b.pad.end()) {
					return b.cmd;
				}
			}
			return std::nullopt;
		}

		std::optional<Cmd> CmdForKey(std::uint32_t code)
		{
			for (const auto& b : Settings::Bindings()) {
				if (std::ranges::find(b.keys, code) != b.keys.end()) {
					return b.cmd;
				}
			}
			return std::nullopt;
		}

		bool Repeats(Cmd c)
		{
			return c == Cmd::Up || c == Cmd::Down || c == Cmd::Left || c == Cmd::Right || c == Cmd::AltLeft || c == Cmd::AltRight;
		}

		Cmd WithShift(Cmd c)
		{
			if (s_shift && c == Cmd::Left) {
				return Cmd::AltLeft;
			}
			if (s_shift && c == Cmd::Right) {
				return Cmd::AltRight;
			}
			return c;
		}

		// Returns true if the event is dropped.
		bool Handle(RE::ButtonEvent& e, Route& r, std::optional<Cmd> cmd, bool blockedWhenOwned, const std::string& name, bool gameplay, bool redoHold = false)
		{
			if (e.IsDown()) {
				r = Route{};
				const bool owned = s_owned.load();
				const bool inScene = gameplay && OStim::PlayerInScene();
				if (gameplay && owned && (cmd || blockedWhenOwned)) {
					r.director = true;
					if (cmd) {
						r.hasCmd = true;
						r.cmd = WithShift(*cmd);
					}
				} else if (gameplay && !owned && inScene && cmd == Cmd::Close) {
					r.director = true;  // opens Director
					r.hasCmd = true;
					r.cmd = Cmd::Close;
					Menu::EnsureShown("Start pressed");
				}
				r.onRelease = r.director && redoHold;
				if (Settings::LogInput() && (cmd || blockedWhenOwned)) {
					logger::info("input: {} down -> {}{}{}", name,
						r.director ? (r.hasCmd ? dir::CmdName(r.cmd) : "blocked") : "passed",
						r.director ? "" : (!gameplay ? " (a menu is open)" : !inScene ? " (not in a scene)" : " (Director closed)"),
						r.onRelease ? " on release" : "");
				}
				if (r.hasCmd && !r.onRelease) {
					Push(r.cmd);
				}
				return r.director;
			}
			if (!r.director) {
				return false;
			}
			if (e.IsUp()) {
				if (r.onRelease && r.hasCmd && !r.chordUsed) {
					Push(r.cmd);
				}
				r = Route{};
				return true;
			}
			// held: repeat arrows
			if (r.hasCmd && Repeats(r.cmd)) {
				const double held = e.HeldDuration();
				const double delay = Settings::RepeatDelay();
				if (held >= delay) {
					const int n = 1 + static_cast<int>((held - delay) / Settings::RepeatRate());
					while (r.repeats < n && r.repeats < 1000) {
						++r.repeats;
						Push(r.cmd);
					}
				}
			}
			return true;
		}

		RE::InputEvent* Filter(RE::InputEvent* a_events)
		{
			const bool gameplay = GameplayInput();
			const bool owned = s_owned.load();
			std::vector<std::uint32_t> ostimKeys;
			if (owned) {
				ostimKeys = OStim::KeyboardKeysToBlock();
			}
			RE::InputEvent* kept = nullptr;
			RE::InputEvent** tail = &kept;
			for (auto* event = a_events; event;) {
				auto* next = event->next;
				bool drop = false;
				if (event->GetEventType() == RE::INPUT_EVENT_TYPE::kButton) {
					auto& e = *event->AsButtonEvent();
					const auto code = e.GetIDCode();
					if (e.GetDevice() == RE::INPUT_DEVICE::kGamepad) {
						const int bit = Bit(code);
						if (bit >= 0) {
							const auto& blocked = Settings::PadBlocked();
							auto cmd = CmdForPad(code);
							if (e.IsDown() && cmd == Cmd::Undo) {
								if (auto* hold = HeldRedoButton()) {
									cmd = Cmd::Redo;  // LB held + Back
									hold->chordUsed = true;
								}
							}
							drop = Handle(e, s_pad[static_cast<std::size_t>(bit)], cmd, In(blocked, code), "pad " + std::string(Settings::PadName(code)), gameplay,
								In(Settings::RedoHold(), code));
						}
					} else if (e.GetDevice() == RE::INPUT_DEVICE::kKeyboard && code < 256) {
						if (In(Settings::ShiftKeys(), code)) {
							s_shift = e.IsPressed();
						} else if (In(Settings::CtrlKeys(), code)) {
							s_ctrl = e.IsPressed();  // passes to the game, like Shift
						} else {
							const char ch = (s_text.load() && owned && gameplay && !s_ctrl) ? TextChar(code, s_shift) : 0;
							if (ch) {
								auto& r = s_keys[code];
								if (e.IsDown()) {
									r = Route{};
									r.director = true;
									std::scoped_lock l(s_lock);
									s_typed += ch;
								} else if (e.IsUp()) {
									r = Route{};
								}
								drop = true;  // typing: the game and the free cam do not get it
							}
							const bool ostimKey = In(ostimKeys, code);
							auto cmd = CmdForKey(code);
							if (e.IsDown() && s_ctrl && In(Settings::UndoKeys(), code)) {
								cmd = Cmd::Undo;
							} else if (e.IsDown() && s_ctrl && In(Settings::RedoKeys(), code)) {
								cmd = Cmd::Redo;
							}
							if (!ch) {
								drop = Handle(e, s_keys[code], cmd, ostimKey, "key " + std::to_string(code), gameplay);
							}
						}
					}
				}
				if (!drop) {
					*tail = event;
					tail = &event->next;
				}
				event = next;
			}
			*tail = nullptr;
			return kept;
		}

		struct InputDispatchHook
		{
			// BSInputDeviceManager::PollInputDevices sends the frame's events at this call (SE 1.5.97).
			static void Thunk(RE::BSTEventSource<RE::InputEvent*>* a_source, RE::InputEvent* const* a_events)
			{
				if (!a_events || !*a_events) {
					_original(a_source, a_events);
					return;
				}
				RE::InputEvent* events = Filter(*a_events);
				_original(a_source, &events);
			}
			static inline REL::Relocation<decltype(Thunk)> _original;
		};
	}

	bool Install()
	{
		REL::Relocation<std::uintptr_t> site{ REL::ID(67315), 0x7B };
		const auto* bytes = reinterpret_cast<const std::uint8_t*>(site.address());
		if (*bytes != 0xE8) {
			logger::error("input: dispatch call not found at 67315+0x7B, Director gets no input");
			return false;
		}
		const auto rel = *reinterpret_cast<const std::int32_t*>(bytes + 1);
		const auto target = site.address() + 5 + rel;
		const auto base = REL::Module::get().base();
		const bool inGame = target >= base && target < base + REL::Module::get().segment(REL::Segment::textx).offset() + REL::Module::get().segment(REL::Segment::textx).size();
		InputDispatchHook::_original = SKSE::GetTrampoline().write_call<5>(site.address(), InputDispatchHook::Thunk);
		logger::info("input: hook installed; the call went to {:X} ({}), Director now sees input first", target,
			inGame ? "the game: no other plugin hooks it" : "another plugin's hook, e.g. OStim Pad: it now gets Director's leftovers");
		return true;
	}

	void Reset()
	{
		s_pad.fill(Route{});
		s_keys.fill(Route{});
		s_shift = false;
		s_ctrl = false;
		std::scoped_lock l(s_lock);
		s_queue.clear();
		s_typed.clear();
	}

	std::vector<Cmd> TakeCommands()
	{
		std::scoped_lock l(s_lock);
		std::vector<Cmd> out;
		out.swap(s_queue);
		return out;
	}

	void SetTextMode(bool on)
	{
		if (s_text.exchange(on) != on) {
			logger::info("input: keyboard typing {}", on ? "on (Rename page)" : "off");
		}
	}

	std::string TakeText()
	{
		std::scoped_lock l(s_lock);
		std::string out;
		out.swap(s_typed);
		return out;
	}

	void SetOwned(bool owned)
	{
		if (s_owned.exchange(owned) != owned) {
			logger::info("input: Director {} the pad", owned ? "owns" : "gives back");
		}
	}
}
