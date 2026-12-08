#pragma once
// Video JSON files: one file per video.

#include "Model.h"

#include <filesystem>
#include <string>
#include <vector>

namespace dir
{
	std::string ToJson(const Video& v);
	// Fills v from JSON text. Returns false and an error text if it is not a video.
	bool FromJson(const std::string& text, Video& v, std::string& error);

	std::string FileNameFor(const std::string& videoName);  // "Evening.json"
	bool SaveVideo(const std::filesystem::path& dir, Video& v, std::string& error);
	bool RemoveVideo(const std::filesystem::path& dir, const Video& v, std::string& error);
	// Every *.json in the folder, sorted by name. Bad files are skipped and named in errors.
	std::vector<Video> LoadVideos(const std::filesystem::path& dir, std::vector<std::string>& errors);

	// defaults.json: the values new cameras start with. A missing or bad file gives the built-in values.
	std::string DefaultsToJson(const Defaults& d);
	Defaults DefaultsFromJson(const std::string& text);
	bool SaveDefaults(const std::filesystem::path& file, const Defaults& d, std::string& error);
	Defaults LoadDefaults(const std::filesystem::path& file);
}
