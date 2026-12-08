#pragma once
// OStim scene files: the part chain of an animation, speeds, actor count.

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace dir
{
	struct SceneInfo
	{
		std::string id;    // as in the file name
		std::string name;  // "Leito Doggy 2"
		int nSpeeds{ 1 };
		double length{ 0 };
		int nActors{ 0 };
		bool transition{ false };   // has a top-level destination: OStim leaves it by itself
		std::string destination;    // top-level destination
		std::string next;           // "Next" / "Next(climax)" link
		bool nextIsClimax{ false };
		std::string back;           // "Back" link
		bool ok{ false };
	};

	class SceneDB
	{
	public:
		// Adds every *.json below a scenes folder. A later root wins on a duplicate id.
		std::size_t AddRoot(const std::filesystem::path& a_root);
		std::size_t Count() const { return _paths.size(); }
		const SceneInfo* Get(const std::string& a_id);
		// All parts of the animation that a_id belongs to, in order. Empty if a_id is unknown.
		std::vector<std::string> Chain(const std::string& a_id);
		// True if the scene is the climax of its chain.
		bool IsClimax(const std::string& a_id);
		std::function<void(const std::string&)> log;

		static std::string Lower(std::string s);

	private:
		std::map<std::string, std::filesystem::path> _paths;  // lower id -> file
		std::map<std::string, SceneInfo> _cache;
	};
}
