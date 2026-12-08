#pragma once
// The Director window: pages, rows, the strip, commands from pad and keyboard.
// Pure C++. The plugin draws its View; the tests drive it with commands.

#include "Model.h"
#include "Player.h"
#include "SceneDB.h"

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace dir
{
	// One command, from the pad or the keyboard.
	enum class Cmd
	{
		Up,
		Down,
		Left,
		Right,
		AltLeft,   // keyboard Shift+Left: speed of a speed-change row
		AltRight,  // keyboard Shift+Right
		Accept,    // A / Enter
		Back,      // B / Backspace / Esc
		PrevPage,  // LB / Q
		NextPage,  // RB / E
		Play,      // X / Space
		Strip,     // Y / Tab
		Close,     // Start / hotkey: open or close
		Delete,    // keyboard Delete
		Undo,      // pad Back (-) / Ctrl+Z
		Redo,      // pad LB held + Back / Ctrl+Y
	};
	const char* CmdName(Cmd c);

	enum class Icon
	{
		None, Play, Film, Plus, New, Diamond, Pencil, Cross, Up, Down, Camera, Speed, Clock, Physics, Eye, Bolt, ToTop, Below, Move, Snap
	};

	struct Host : PlayerGame
	{
		virtual SceneDB& Scenes() = 0;
		// The free-cam view relative to actor 0. Empty: why says what to do.
		virtual std::optional<Camera> CaptureView(std::string& why) = 0;
		// The player's first-person look (yaw / pitch to the body, fov). Empty: why says what to do.
		virtual std::optional<Camera> CaptureFirstPerson(std::string& why) = 0;
		virtual void ShowCamera(const Camera& c) = 0;  // Look and live edits
		virtual void SaveVideo(Video& v) = 0;
		virtual void RemoveVideo(const Video& v) = 0;
		virtual void SaveDefaults(const Defaults& d) = 0;
	};

	struct Row
	{
		enum class Kind { Sep, Info, Head, Item, Check, Change } kind{ Kind::Item };
		Icon icon{ Icon::None };
		std::string label, sub, val, desc;
		bool opens{ false }, play{ false }, off{ false }, checked{ false }, danger{ false };
		std::optional<Span> span;
		std::uint32_t showVideo{ 0 };
		std::string pre, at, speed;  // change rows
		std::string hint;            // what the buttons do on this row (pad words)
		bool big{ false };           // Info row in large text
		std::vector<std::string> keys;  // a row of on-screen keyboard keys (drawn as boxes, no icon)
		int keySel{ -1 };               // the selected key, -1: none
		std::function<void()> enter;
		std::function<void(int)> lr;
		std::function<void(int)> alt;
		std::function<void()> del;
		bool Selectable() const { return kind == Kind::Item || kind == Kind::Check || kind == Kind::Change; }
	};

	enum class PageType { Home, Video, Anim, Part, Cam, Change, PickVideo, PickPlace, Defaults, Rename };

	struct Page
	{
		PageType type{ PageType::Home };
		std::uint32_t vid{ 0 }, aid{ 0 };
		std::size_t pi{ 0 };
		std::uint32_t cid{ 0 }, chid{ 0 };
		int cur{ 0 };
	};

	// Everything the window and the strip show. Built fresh for each draw.
	struct View
	{
		struct VRow
		{
			Row::Kind kind;
			Icon icon;
			std::string label, sub, val, pre, at, speed;
			bool opens, play, off, checked, sel, hasLR, danger;
			std::vector<std::string> keys{};
			int keySel{ -1 };
			bool big{ false };  // a large text line (the name being typed)
		};
		struct StripSeg { double start, end; int color; bool hi; };
		struct StripName { std::string text; double start, end; bool anim; };
		struct StripSpeed { double start, end, frac; };

		bool window{ false };   // the Director window is shown
		bool menuFocus{ true };
		bool busy{ false };     // a preview plays: list dimmed, back button hidden
		std::vector<std::string> crumb;
		std::string back;       // "Back to Evening" or "Cancel adding"; empty: none
		std::string backKeys{ "B / Backspace" };
		bool backIsCancel{ false };
		std::string prevName, nextName;  // same-kind bar
		std::vector<VRow> rows;
		int sel{ -1 };
		std::string desc, hint;
		std::string toast;
		// playing bar
		bool playing{ false }, paused{ false };
		std::string playLabel, playCam, playTime;
		int speed{ 0 }, nSpeeds{ 1 };
		// strip
		bool strip{ false }, stripFocus{ false };
		std::string stripTitle, stripLevel;
		double total{ 1 };
		std::vector<StripSeg> segs;
		std::vector<StripName> names;
		std::vector<double> cuts, markers;
		std::vector<StripSpeed> speeds;
		Span selSpan{ 0, 0 };
		bool selPoint{ false };
		double head{ -1 };
	};

	// OStim names some scenes with translation keys ("$OStim2PStandingApartHandjobMF"). Scaleform translates a text only
	// when the whole text is one key, so a key inside a longer text (crumb, toast) stays raw. These replace every
	// $Key in a text with tr's result; keys tr does not know stay as they are.
	using Translator = std::function<bool(const std::string& key, std::string& out)>;
	std::string Localize(const std::string& s, const Translator& tr);
	void LocalizeView(View& v, const Translator& tr);

	class Director
	{
	public:
		explicit Director(Host& host) : _host(host) {}

		void SetVideos(std::vector<Video> v);
		void SetDefaults(const Defaults& d) { _defaults = d; }
		const Defaults& GetDefaults() const { return _defaults; }
		std::vector<Video>& Videos() { return _videos; }
		const std::vector<Page>& Stack() const { return _stack; }

		bool IsOpen() const { return _open; }
		// Director owns the pad and the Director keys while it is open or a video plays.
		bool Owns() const { return _open || _player.Active(); }
		void Open();
		void Close();
		void Command(Cmd c);
		void Update(double dt);  // player time, toast time, saving
		void SceneEnded();       // stops a preview, closes the window
		// The Rename page is open: keyboard letters type into the name. '\b' deletes a letter, '\n' saves.
		bool WantsText() const;
		void TypeText(const std::string& s);
		static constexpr std::size_t kNameMax = 40;
		void FlushSaves();

		View BuildView();
		std::vector<Row> Rows();  // rows of the current page
		const Player& GetPlayer() const { return _player; }
		bool StripFocus() const { return _stripFocus; }
		int StripLevel() const { return _stripLevel; }
		int StripIndex() const { return _stripIdx; }
		const std::string& Toast() const { return _toast; }
		Translator translate;  // the game's "$Key" translations (unset in the tests)
		bool padHints{ true };
		std::string closeKeyName{ "Home" };

	private:
		struct StripItem
		{
			Span span;
			std::size_t ai{ 0 };
			long pi{ -1 }, ci{ -1 };
			std::uint32_t chid{ 0 };
			std::string label;
		};

		Page& Top() { return _stack.back(); }
		Video* FindVideo(std::uint32_t id);
		Animation* FindAnim(Video* v, std::uint32_t id);
		long AnimIndex(const Video* v, std::uint32_t id) const;
		long CamIndex(const Part& p, std::uint32_t cid) const;
		Part* PagePart(const Page& pg);
		Video* PageVideo();  // the video of the deepest page that has one
		Video* StripVideo(const std::vector<Row>& rows);
		bool Valid(const Page& pg);
		void Validate();
		void Push(Page p);
		void Pop();
		void GoBack();
		std::string CrumbOf(const Page& pg);
		void Sibling(int d, std::string* prevName, std::string* nextName, bool apply);
		void ShowToast(const std::string& t);
		void Dirty(std::uint32_t vid);
		void Dirty();
		std::string CurrentAnimName();
		void AddAnim(Video& v, std::size_t idx);
		Video& NewVideo();
		void PlaySpan(Video& v, Span s, const std::string& label, bool fadeIn = false, bool fadeOut = false);
		void ApplyDefaults(Camera& c) const;  // a new camera: length, zoom and transition from the defaults
		// The last camera that plays before part pi of animation ai (earlier parts that are on, then earlier animations).
		const Camera* CameraBefore(const Video& v, std::size_t ai, std::size_t pi, std::string* where) const;
		void PlayPage();
		void MenuCommand(Cmd c);
		void StripCommand(Cmd c);
		std::vector<StripItem> StripItems(Video& v, int level);
		void EnterStrip();
		void OpenItem(Video& v, const StripItem& it);
		std::string Hint(const Row* r);
		std::string Keys(std::string s) const;
		void Log(const std::string& s) { _host.Log(s); }

		Host& _host;
		std::vector<Video> _videos;
		std::vector<Page> _stack{ Page{} };
		bool _open{ false };
		bool _stripFocus{ false };
		int _stripLevel{ 1 };
		int _stripIdx{ 0 };
		std::uint32_t _stripVid{ 0 };
		Player _player;
		std::string _toast;
		double _toastLeft{ 0 };
		std::set<std::uint32_t> _dirty;
		double _saveIn{ 0 };
		bool _confirmDelete{ false };
		Defaults _defaults;

		// Undo / Redo: whole copies of the video list before and after each edit. Kept until the game closes.
		struct UiState
		{
			std::vector<Page> stack;
			bool stripFocus{ false };
			int stripLevel{ 1 }, stripIdx{ 0 };
			std::uint32_t stripVid{ 0 };
		};
		struct UndoStep
		{
			std::vector<Video> before, after;
			UiState uiBefore, uiAfter;
			std::string what;
		};
		UiState Ui() const;
		std::string EditKey(Cmd c) const;  // same key on back-to-back presses = one undo step
		std::string EditName();            // the row or strip item the next command works on
		void Track(std::vector<Video>&& before, const UiState& ui, const std::string& key, const std::string& what, bool changed);
		void UndoRedo(bool undo);
		void Restore(const std::vector<Video>& to, const UiState& ui);
		std::vector<UndoStep> _undo, _redo;
		std::string _mergeKey;     // empty: the next edit is a new step

		// Rename page
		std::string _renameBuf;
		int _kbCol{ 0 };  // the on-screen keyboard's column
		bool _caps{ true };
		void SaveRename();
	public:
		static constexpr std::size_t kUndoMax = 100;
		std::size_t UndoCount() const { return _undo.size(); }
		std::size_t RedoCount() const { return _redo.size(); }
	};
}
