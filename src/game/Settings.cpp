#include "Settings.h"

#include <map>

namespace Settings
{
	namespace
	{
		using PadKey = RE::BSWin32GamepadDevice::Key;
		constexpr auto kPath = "Data/SKSE/Plugins/OStimDirector.ini";
		std::map<std::string, std::string> s_ini;  // "section.key" lower case -> value

		struct PadButton
		{
			std::string_view name;
			std::uint32_t mask;
		};
		constexpr std::array<PadButton, 14> kPad{ {
			{ "DpadUp", PadKey::kUp },
			{ "DpadDown", PadKey::kDown },
			{ "DpadLeft", PadKey::kLeft },
			{ "DpadRight", PadKey::kRight },
			{ "Start", PadKey::kStart },
			{ "Back", PadKey::kBack },
			{ "L3", PadKey::kLeftThumb },
			{ "R3", PadKey::kRightThumb },
			{ "LB", PadKey::kLeftShoulder },
			{ "RB", PadKey::kRightShoulder },
			{ "A", PadKey::kA },
			{ "B", PadKey::kB },
			{ "X", PadKey::kX },
			{ "Y", PadKey::kY },
		} };

		struct Def
		{
			dir::Cmd cmd;
			const char* name;
			const char* pad;
			const char* keys;
		};
		// Defaults: PLAN.md "Gamepad and keyboard".
		constexpr std::array<Def, 16> kDefs{ {
			{ dir::Cmd::Up, "Up", "DpadUp", "200" },
			{ dir::Cmd::Down, "Down", "DpadDown", "208" },
			{ dir::Cmd::Left, "Left", "DpadLeft", "203" },
			{ dir::Cmd::Right, "Right", "DpadRight", "205" },
			{ dir::Cmd::AltLeft, "AltLeft", "", "" },
			{ dir::Cmd::AltRight, "AltRight", "", "" },
			{ dir::Cmd::Accept, "Accept", "A", "28,156" },
			{ dir::Cmd::Back, "Back", "B", "14,1" },
			{ dir::Cmd::PrevPage, "PrevPage", "LB", "16" },
			{ dir::Cmd::NextPage, "NextPage", "RB", "18" },
			{ dir::Cmd::Play, "Play", "X", "57" },
			{ dir::Cmd::Strip, "Strip", "Y", "15" },
			{ dir::Cmd::Close, "Close", "Start", "199" },
			{ dir::Cmd::Delete, "Delete", "", "211" },
			{ dir::Cmd::Undo, "Undo", "Back", "" },  // keyboard: Ctrl + [Keyboard] UndoWithCtrl
			{ dir::Cmd::Redo, "Redo", "", "" },      // pad: hold [Pad] RedoHold + Undo; keyboard: Ctrl + RedoWithCtrl
		} };

		bool s_enabled{ true };
		bool s_logInput{ true };
		bool s_padHints{ true };
		double s_scale{ 1.0 };
		std::string s_font{ "$EverywhereMediumFont" };
		int s_depth{ 3 };
		double s_repeatDelay{ 0.35 };
		double s_repeatRate{ 0.08 };
		double s_charWidth{ 0.5 };
		bool s_scaleWithActor{ true };
		std::vector<Binding> s_bindings;
		std::vector<std::uint32_t> s_blocked;
		std::vector<std::uint32_t> s_shift{ 42, 54 };
		std::vector<std::uint32_t> s_ctrl{ 29, 157 };
		std::vector<std::uint32_t> s_undoKeys{ 44 };
		std::vector<std::uint32_t> s_redoKeys{ 21 };
		std::vector<std::uint32_t> s_redoHold;

		std::string Lower(std::string s)
		{
			for (auto& c : s) {
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			}
			return s;
		}

		std::string Trim(std::string s)
		{
			while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
				s.pop_back();
			}
			while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
				s.erase(0, 1);
			}
			return s;
		}

		void ReadFile()
		{
			s_ini.clear();
			std::ifstream f(kPath);
			if (!f) {
				logger::warn("ini: {} not found, using the defaults", kPath);
				return;
			}
			std::string line, section;
			while (std::getline(f, line)) {
				line = Trim(line);
				if (line.empty() || line[0] == ';' || line[0] == '#') {
					continue;
				}
				if (line.front() == '[' && line.back() == ']') {
					section = Lower(line.substr(1, line.size() - 2));
					continue;
				}
				const auto eq = line.find('=');
				if (eq == std::string::npos) {
					continue;
				}
				std::string value = line.substr(eq + 1);
				if (const auto c = value.find(';'); c != std::string::npos) {
					value.erase(c);
				}
				s_ini[section + "." + Lower(Trim(line.substr(0, eq)))] = Trim(value);
			}
			logger::info("ini: read {} settings from {}", s_ini.size(), kPath);
		}

		std::string Get(const char* section, const char* key, const char* def)
		{
			const auto it = s_ini.find(Lower(section) + "." + Lower(key));
			return it != s_ini.end() ? it->second : std::string(def);
		}

		double GetD(const char* section, const char* key, double def)
		{
			const auto s = Get(section, key, "");
			if (s.empty()) {
				return def;
			}
			try {
				return std::stod(s);
			} catch (...) {
				logger::warn("ini: [{}] {}=\"{}\" is not a number, using {}", section, key, s, def);
				return def;
			}
		}

		std::vector<std::string> Split(const std::string& s, char sep)
		{
			std::vector<std::string> out;
			std::string cur;
			for (const char c : s + sep) {
				if (c == sep || c == '+') {
					while (!cur.empty() && cur.front() == ' ') {
						cur.erase(0, 1);
					}
					while (!cur.empty() && cur.back() == ' ') {
						cur.pop_back();
					}
					if (!cur.empty()) {
						out.push_back(cur);
					}
					cur.clear();
				} else {
					cur += c;
				}
			}
			return out;
		}

		std::vector<std::uint32_t> PadList(const std::string& s, const char* key)
		{
			std::vector<std::uint32_t> out;
			for (const auto& n : Split(s, ',')) {
				bool found = false;
				for (const auto& b : kPad) {
					if (_stricmp(std::string(b.name).c_str(), n.c_str()) == 0) {
						out.push_back(b.mask);
						found = true;
					}
				}
				if (!found) {
					logger::warn("ini: [Pad] {}: unknown button \"{}\"", key, n);
				}
			}
			return out;
		}

		std::vector<std::uint32_t> KeyList(const std::string& s, const char* key)
		{
			std::vector<std::uint32_t> out;
			for (const auto& n : Split(s, ',')) {
				try {
					out.push_back(static_cast<std::uint32_t>(std::stoul(n)));
				} catch (...) {
					logger::warn("ini: [Keyboard] {}: \"{}\" is not a key code", key, n);
				}
			}
			return out;
		}
	}

	void Load()
	{
		ReadFile();
		s_enabled = GetD("General", "Enabled", 1) != 0;
		s_logInput = GetD("General", "LogInput", 1) != 0;
		s_padHints = GetD("Window", "PadHints", 1) != 0;
		s_scale = std::clamp(GetD("Window", "Scale", 1.0), 0.5, 2.5);
		s_font = Get("Window", "Font", "$EverywhereMediumFont");
		s_depth = static_cast<int>(GetD("Window", "DepthPriority", 3));
		s_charWidth = GetD("Window", "CharWidth", 0.5);
		s_scaleWithActor = GetD("Camera", "ScaleWithActor", 1) != 0;
		s_repeatDelay = GetD("Input", "RepeatDelayMs", 350) / 1000.0;
		s_repeatRate = std::max(0.02, GetD("Input", "RepeatRateMs", 80) / 1000.0);
		s_bindings.clear();
		for (const auto& d : kDefs) {
			Binding b{ d.cmd, PadList(Get("Pad", d.name, d.pad), d.name), KeyList(Get("Keyboard", d.name, d.keys), d.name) };
			s_bindings.push_back(std::move(b));
		}
		s_blocked = PadList(Get("Pad", "Blocked", "Back"), "Blocked");
		s_shift = KeyList(Get("Keyboard", "Shift", "42,54"), "Shift");
		s_ctrl = KeyList(Get("Keyboard", "Ctrl", "29,157"), "Ctrl");
		s_undoKeys = KeyList(Get("Keyboard", "UndoWithCtrl", "44"), "UndoWithCtrl");
		s_redoKeys = KeyList(Get("Keyboard", "RedoWithCtrl", "21"), "RedoWithCtrl");
		s_redoHold = PadList(Get("Pad", "RedoHold", "LB"), "RedoHold");
		logger::info("ini: enabled {}, scale {}, font {}, log input {}, camera scales with actor {}, {} bindings", s_enabled, s_scale, s_font, s_logInput, s_scaleWithActor, s_bindings.size());
		for (const auto& b : s_bindings) {
			std::string pads, keys;
			for (auto m : b.pad) {
				pads += std::string(PadName(m)) + " ";
			}
			for (auto k : b.keys) {
				keys += std::to_string(k) + " ";
			}
			logger::info("ini: {} = pad [{}] keys [{}]", dir::CmdName(b.cmd), pads, keys);
		}
	}

	bool Enabled() { return s_enabled; }
	bool LogInput() { return s_logInput; }
	const std::vector<Binding>& Bindings() { return s_bindings; }
	const std::vector<std::uint32_t>& PadBlocked() { return s_blocked; }
	const std::vector<std::uint32_t>& ShiftKeys() { return s_shift; }
	const std::vector<std::uint32_t>& CtrlKeys() { return s_ctrl; }
	const std::vector<std::uint32_t>& UndoKeys() { return s_undoKeys; }
	const std::vector<std::uint32_t>& RedoKeys() { return s_redoKeys; }
	const std::vector<std::uint32_t>& RedoHold() { return s_redoHold; }
	bool PadHints() { return s_padHints; }
	double Scale() { return s_scale; }
	std::string Font() { return s_font; }
	int DepthPriority() { return s_depth; }
	double RepeatDelay() { return s_repeatDelay; }
	double RepeatRate() { return s_repeatRate; }
	double CharWidth() { return s_charWidth; }
	bool ScaleWithActor() { return s_scaleWithActor; }

	std::string_view PadName(std::uint32_t mask)
	{
		for (const auto& b : kPad) {
			if (b.mask == mask) {
				return b.name;
			}
		}
		return "?";
	}

	std::string CloseKeyName()
	{
		for (const auto& b : s_bindings) {
			if (b.cmd == dir::Cmd::Close && !b.keys.empty()) {
				return b.keys[0] == 199 ? "Home" : "key " + std::to_string(b.keys[0]);
			}
		}
		return "hotkey";
	}
}
