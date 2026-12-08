#include "VideoIO.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

namespace dir
{
	using json = nlohmann::json;

	namespace
	{
		double Num(const json& j, const char* key, double def)
		{
			if (j.contains(key) && j[key].is_number()) {
				const double x = j[key].get<double>();
				return std::isfinite(x) ? x : def;
			}
			return def;
		}

		bool Bool(const json& j, const char* key, bool def)
		{
			if (j.contains(key) && j[key].is_boolean()) {
				return j[key].get<bool>();
			}
			return def;
		}

		double R1(double x) { return std::round(x * 10) / 10; }

		json EdgeJson(const EdgeFade& f) { return { { "seconds", f.seconds }, { "color", f.white ? "white" : "black" } }; }

		EdgeFade EdgeFrom(const json& j, const char* key)
		{
			EdgeFade f;
			if (j.contains(key) && j[key].is_object()) {
				const auto& x = j[key];
				f.seconds = std::clamp(Snap(Num(x, "seconds", 0)), 0.0, kEdgeFadeMax);
				f.white = x.contains("color") && x["color"].is_string() && x["color"].get<std::string>() == "white";
			}
			return f;
		}

		// The transition values of a camera, shared by video files and defaults.json.
		void FxToJson(json& j, Fx fx, double seconds, double strength, double hold)
		{
			j["transition"] = FxKey(fx);
			j["transitionSeconds"] = seconds;
			if (FxHasStrength(fx)) {
				j["transitionStrength"] = R1(strength);
			}
			if (FxIsFade(fx) && hold > 0) {
				j["holdSeconds"] = hold;
			}
		}

		double ClampFxSeconds(double x) { return std::clamp(Snap(x), 0.5, 4.0); }
		double ClampStrength(double x) { return std::clamp(std::round(x * 10) / 10, 0.1, 1.0); }
		double ClampHold(double x) { return std::clamp(Snap(x), 0.0, kHoldMax); }
	}

	std::string ToJson(const Video& v)
	{
		json j;
		j["name"] = v.name;
		if (v.fadeIn.seconds > 0) {
			j["fadeIn"] = EdgeJson(v.fadeIn);
		}
		if (v.fadeOut.seconds > 0) {
			j["fadeOut"] = EdgeJson(v.fadeOut);
		}
		j["animations"] = json::array();
		for (const auto& a : v.animations) {
			json ja;
			ja["name"] = a.name;
			ja["parts"] = json::array();
			for (const auto& p : a.parts) {
				json jp;
				jp["scene"] = p.scene;
				jp["on"] = p.on;
				jp["seconds"] = p.seconds;
				jp["speed"] = p.speed;
				jp["tngPhysics"] = p.tng;
				jp["cameras"] = json::array();
				for (const auto& c : p.cameras) {
					json jc = { { "seconds", c.seconds },
						{ "pos", { R1(c.pos[0]), R1(c.pos[1]), R1(c.pos[2]) } },
						{ "yaw", R1(c.yaw) }, { "pitch", R1(c.pitch) }, { "fov", R1(c.fov) } };
					if (c.firstPerson) {
						jc["type"] = "firstperson";
					}
					if (c.fx != Fx::Cut) {
						FxToJson(jc, c.fx, c.fxSeconds, c.fxStrength, c.fxHold);
					}
					if (c.moving) {
						jc["move"] = { { "pos", { R1(c.endPos[0]), R1(c.endPos[1]), R1(c.endPos[2]) } }, { "yaw", R1(c.endYaw) }, { "pitch", R1(c.endPitch) },
							{ "fov", R1(c.endFov) }, { "feel", c.smooth ? "smooth" : "steady" } };
					}
					jp["cameras"].push_back(jc);
				}
				if (!p.changes.empty()) {
					jp["speedChanges"] = json::array();
					for (const auto& ch : p.changes) {
						jp["speedChanges"].push_back({ { "at", ch.at }, { "speed", ch.speed } });
					}
				}
				ja["parts"].push_back(std::move(jp));
			}
			j["animations"].push_back(std::move(ja));
		}
		return j.dump(2);
	}

	bool FromJson(const std::string& text, Video& v, std::string& error)
	{
		const auto j = json::parse(text, nullptr, false, true);
		if (j.is_discarded() || !j.is_object()) {
			error = "not valid JSON";
			return false;
		}
		if (!j.contains("animations") || !j["animations"].is_array()) {
			error = "no \"animations\" list";
			return false;
		}
		v.name = j.value("name", std::string("Video"));
		v.fadeIn = EdgeFrom(j, "fadeIn");
		v.fadeOut = EdgeFrom(j, "fadeOut");
		v.animations.clear();
		for (const auto& ja : j["animations"]) {
			if (!ja.is_object()) {
				continue;
			}
			Animation a;
			a.name = ja.value("name", std::string("Animation"));
			if (ja.contains("parts") && ja["parts"].is_array()) {
				for (const auto& jp : ja["parts"]) {
					if (!jp.is_object() || !jp.contains("scene") || !jp["scene"].is_string()) {
						continue;
					}
					Part p;
					p.scene = jp["scene"].get<std::string>();
					p.on = Bool(jp, "on", true);
					p.seconds = std::clamp(std::round(Num(jp, "seconds", 20) * 2) / 2, 0.5, 300.0);
					p.speed = std::max(0, static_cast<int>(Num(jp, "speed", 0)));
					p.tng = Bool(jp, "tngPhysics", true);
					if (jp.contains("cameras") && jp["cameras"].is_array()) {
						for (const auto& jc : jp["cameras"]) {
							if (!jc.is_object()) {
								continue;
							}
							Camera c;
							c.seconds = std::clamp(Snap(Num(jc, "seconds", 3)), 0.5, 60.0);
							if (jc.contains("pos") && jc["pos"].is_array() && jc["pos"].size() == 3) {
								for (std::size_t i = 0; i < 3; ++i) {
									c.pos[i] = jc["pos"][i].is_number() ? jc["pos"][i].get<double>() : 0;
								}
							}
							c.yaw = Num(jc, "yaw", 0);
							c.pitch = WrapDeg(Num(jc, "pitch", 0));  // older captures saved -10 as 350
							c.fov = Num(jc, "fov", 70);
							c.firstPerson = jc.contains("type") && jc["type"].is_string() && jc["type"].get<std::string>() == "firstperson";
							if (jc.contains("transition") && jc["transition"].is_string()) {
								c.fx = FxFromKey(jc["transition"].get<std::string>());
							}
							c.fxSeconds = ClampFxSeconds(Num(jc, "transitionSeconds", 1));
							c.fxStrength = ClampStrength(Num(jc, "transitionStrength", 1));
							c.fxHold = ClampHold(Num(jc, "holdSeconds", 0));
							if (jc.contains("move") && jc["move"].is_object()) {
								const auto& m = jc["move"];
								c.moving = true;
								SetEndToStart(c);  // missing end values: no movement there
								if (m.contains("pos") && m["pos"].is_array() && m["pos"].size() == 3) {
									for (std::size_t i = 0; i < 3; ++i) {
										c.endPos[i] = m["pos"][i].is_number() ? m["pos"][i].get<double>() : c.pos[i];
									}
								}
								c.endYaw = Num(m, "yaw", c.yaw);
								c.endPitch = WrapDeg(Num(m, "pitch", c.pitch));
								c.endFov = Num(m, "fov", c.fov);
								c.smooth = !(m.contains("feel") && m["feel"].is_string() && m["feel"].get<std::string>() == "steady");
							}
							p.cameras.push_back(c);
						}
					}
					if (jp.contains("speedChanges") && jp["speedChanges"].is_array()) {
						for (const auto& jc : jp["speedChanges"]) {
							if (!jc.is_object()) {
								continue;
							}
							SpeedChange ch;
							ch.at = Snap(Num(jc, "at", 0.5));
							ch.speed = std::max(0, static_cast<int>(Num(jc, "speed", 0)));
							p.changes.push_back(ch);
						}
					}
					FitChanges(p);  // sorted, no shared times, inside the part
					a.parts.push_back(std::move(p));
				}
			}
			v.animations.push_back(std::move(a));
		}
		return true;
	}

	std::string FileNameFor(const std::string& videoName)
	{
		std::string out;
		for (const char c : videoName) {
			const auto u = static_cast<unsigned char>(c);
			if (std::isalnum(u) || c == ' ' || c == '-' || c == '_' || u >= 0x80) {
				out += c;
			} else {
				out += '_';
			}
		}
		if (out.empty()) {
			out = "Video";
		}
		return out + ".json";
	}

	bool SaveVideo(const std::filesystem::path& dir, Video& v, std::string& error)
	{
		std::error_code ec;
		std::filesystem::create_directories(dir, ec);
		if (v.file.empty()) {
			v.file = FileNameFor(v.name);
		}
		const auto path = dir / std::filesystem::u8path(v.file);
		auto tmp = path;
		tmp += ".tmp";
		{
			std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
			if (!f) {
				error = "cannot write " + tmp.string();
				return false;
			}
			f << ToJson(v) << "\n";
			if (!f) {
				error = "write failed " + tmp.string();
				return false;
			}
		}
		std::filesystem::rename(tmp, path, ec);
		if (ec) {
			error = "rename failed: " + ec.message();
			return false;
		}
		return true;
	}

	bool RemoveVideo(const std::filesystem::path& dir, const Video& v, std::string& error)
	{
		if (v.file.empty()) {
			return true;
		}
		std::error_code ec;
		std::filesystem::remove(dir / std::filesystem::u8path(v.file), ec);
		if (ec) {
			error = ec.message();
			return false;
		}
		return true;
	}

	std::vector<Video> LoadVideos(const std::filesystem::path& dir, std::vector<std::string>& errors)
	{
		std::vector<Video> out;
		std::error_code ec;
		if (!std::filesystem::is_directory(dir, ec)) {
			return out;
		}
		std::vector<std::filesystem::path> files;
		for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
			if (e.is_regular_file() && e.path().extension() == ".json") {
				files.push_back(e.path());
			}
		}
		std::ranges::sort(files);
		for (const auto& f : files) {
			std::ifstream in(f, std::ios::binary);
			std::stringstream ss;
			ss << in.rdbuf();
			Video v;
			std::string err;
			if (!FromJson(ss.str(), v, err)) {
				errors.push_back(f.filename().string() + ": " + err);
				continue;
			}
			const auto u8 = f.filename().u8string();
			v.file.assign(u8.begin(), u8.end());
			out.push_back(std::move(v));
		}
		return out;
	}

	std::string DefaultsToJson(const Defaults& d)
	{
		json j;
		j["cameraSeconds"] = d.camSeconds;
		j["fov"] = d.fov > 0 ? json(R1(d.fov)) : json("game");
		// all values, also the ones the chosen transition does not use: each one is a default of its own
		j["transition"] = FxKey(d.fx);
		j["transitionSeconds"] = d.fxSeconds;
		j["transitionStrength"] = R1(d.fxStrength);
		j["holdSeconds"] = d.fxHold;
		j["feel"] = d.smooth ? "smooth" : "steady";
		return j.dump(2);
	}

	Defaults DefaultsFromJson(const std::string& text)
	{
		Defaults d;
		const auto j = json::parse(text, nullptr, false, true);
		if (j.is_discarded() || !j.is_object()) {
			return d;
		}
		d.camSeconds = std::clamp(Snap(Num(j, "cameraSeconds", d.camSeconds)), 0.5, 60.0);
		d.fov = j.contains("fov") && j["fov"].is_number() ? std::clamp(Num(j, "fov", 0), 20.0, 110.0) : 0.0;
		if (j.contains("transition") && j["transition"].is_string()) {
			d.fx = FxFromKey(j["transition"].get<std::string>());
		}
		d.fxSeconds = ClampFxSeconds(Num(j, "transitionSeconds", d.fxSeconds));
		d.fxStrength = ClampStrength(Num(j, "transitionStrength", d.fxStrength));
		d.fxHold = ClampHold(Num(j, "holdSeconds", d.fxHold));
		d.smooth = !(j.contains("feel") && j["feel"].is_string() && j["feel"].get<std::string>() == "steady");
		return d;
	}

	bool SaveDefaults(const std::filesystem::path& file, const Defaults& d, std::string& error)
	{
		std::error_code ec;
		std::filesystem::create_directories(file.parent_path(), ec);
		auto tmp = file;
		tmp += ".tmp";
		{
			std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
			if (!f) {
				error = "cannot write " + tmp.string();
				return false;
			}
			f << DefaultsToJson(d) << "\n";
			if (!f) {
				error = "write failed " + tmp.string();
				return false;
			}
		}
		std::filesystem::rename(tmp, file, ec);
		if (ec) {
			error = "rename failed: " + ec.message();
			return false;
		}
		return true;
	}

	Defaults LoadDefaults(const std::filesystem::path& file)
	{
		std::ifstream in(file, std::ios::binary);
		if (!in) {
			return {};
		}
		std::stringstream ss;
		ss << in.rdbuf();
		return DefaultsFromJson(ss.str());
	}
}
