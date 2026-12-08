#include "SceneDB.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

namespace dir
{
	std::string SceneDB::Lower(std::string s)
	{
		for (auto& c : s) {
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		}
		return s;
	}

	std::size_t SceneDB::AddRoot(const std::filesystem::path& a_root)
	{
		std::error_code ec;
		std::size_t n = 0;
		if (!std::filesystem::is_directory(a_root, ec)) {
			return 0;
		}
		for (auto it = std::filesystem::recursive_directory_iterator(a_root, std::filesystem::directory_options::skip_permission_denied, ec);
			 !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
			if (!it->is_regular_file(ec)) {
				continue;
			}
			const auto& p = it->path();
			if (Lower(p.extension().string()) != ".json") {
				continue;
			}
			_paths[Lower(p.stem().string())] = p;
			++n;
		}
		_cache.clear();
		return n;
	}

	const SceneInfo* SceneDB::Get(const std::string& a_id)
	{
		const auto key = Lower(a_id);
		if (auto c = _cache.find(key); c != _cache.end()) {
			return c->second.ok ? &c->second : nullptr;
		}
		auto& info = _cache[key];
		const auto path = _paths.find(key);
		if (path == _paths.end()) {
			return nullptr;
		}
		std::ifstream f(path->second, std::ios::binary);
		std::stringstream ss;
		ss << f.rdbuf();
		auto text = ss.str();
		if (text.starts_with("\xEF\xBB\xBF")) {
			text.erase(0, 3);
		}
		const auto j = nlohmann::json::parse(text, nullptr, false, true);
		if (j.is_discarded() || !j.is_object()) {
			if (log) {
				log("scene file not readable: " + path->second.string());
			}
			return nullptr;
		}
		info.id = path->second.stem().string();
		info.name = j.value("name", info.id);
		if (j.contains("speeds") && j["speeds"].is_array()) {
			info.nSpeeds = std::max<int>(1, static_cast<int>(j["speeds"].size()));
		}
		if (j.contains("length") && j["length"].is_number()) {
			info.length = j["length"].get<double>();
		}
		if (j.contains("actors") && j["actors"].is_array()) {
			info.nActors = static_cast<int>(j["actors"].size());
		}
		if (j.contains("destination") && j["destination"].is_string()) {
			info.transition = true;
			info.destination = j["destination"].get<std::string>();
		}
		if (j.contains("navigations") && j["navigations"].is_array()) {
			for (const auto& n : j["navigations"]) {
				if (!n.is_object() || !n.contains("destination") || !n["destination"].is_string()) {
					continue;
				}
				const auto dest = n["destination"].get<std::string>();
				const auto desc = Lower(n.value("description", std::string{}));
				const bool climax = desc.find("climax") != std::string::npos;
				if (info.next.empty() && (desc.starts_with("next") || desc == "climax")) {
					info.next = dest;
					info.nextIsClimax = climax;
				} else if (info.back.empty() && desc.starts_with("back")) {
					info.back = dest;
				}
			}
		}
		info.ok = true;
		return &info;
	}

	std::vector<std::string> SceneDB::Chain(const std::string& a_id)
	{
		std::vector<std::string> out;
		const auto* start = Get(a_id);
		if (!start) {
			return out;
		}
		// Walk back to the first part.
		std::string first = start->id;
		for (int guard = 0; guard < 64; ++guard) {
			const auto* s = Get(first);
			std::string prev = s ? s->back : "";
			if (prev.empty() && s && s->transition) {
				// A climax goes back to the part that leads into it.
				if (const auto* d = Get(s->destination); d && Lower(d->next) == Lower(s->id)) {
					prev = d->id;
				}
			}
			const auto* ps = prev.empty() ? nullptr : Get(prev);
			if (!ps || Lower(ps->next) != Lower(first)) {
				break;
			}
			first = ps->id;
		}
		// Walk forward.
		std::string cur = first;
		for (int guard = 0; guard < 64 && !cur.empty(); ++guard) {
			const auto* s = Get(cur);
			if (!s) {
				break;
			}
			if (std::ranges::any_of(out, [&](const auto& x) { return Lower(x) == Lower(s->id); })) {
				break;
			}
			out.push_back(s->id);
			cur = s->next;
		}
		return out;
	}

	bool SceneDB::IsClimax(const std::string& a_id)
	{
		const auto chain = Chain(a_id);
		if (chain.size() < 2 || Lower(chain.back()) != Lower(a_id)) {
			return false;
		}
		const auto* prev = Get(chain[chain.size() - 2]);
		const auto* self = Get(a_id);
		return (prev && prev->nextIsClimax) || (self && self->transition);
	}
}
