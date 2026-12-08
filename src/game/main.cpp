#include "Input.h"
#include "Menu.h"
#include "OStim.h"
#include "Settings.h"

namespace
{
	bool s_ready{ false };
	bool s_hookQueued{ false };

	void SetupLog()
	{
		auto dir = logger::log_directory();
		if (!dir) {
			return;
		}
		*dir /= "OStimDirector.log";
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(dir->string(), true);
		auto log = std::make_shared<spdlog::logger>("global", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%H:%M:%S.%e] %v");
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			if (!Settings::Enabled()) {
				logger::info("disabled in the ini");
				return;
			}
			if (!OStim::Init()) {
				return;
			}
			OStim::RegisterEvents();
			Menu::Register();
			s_ready = true;
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
			if (s_ready) {
				logger::info("game load starting");
				Menu::OnPreLoad();
				OStim::Reset();
			}
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			if (!s_ready) {
				break;
			}
			logger::info("game loaded");
			OStim::Reset();
			Menu::LoadVideos();
			Menu::Show();
			if (!s_hookQueued) {
				s_hookQueued = true;
				// After every plugin's own load handler: OStim Pad hooks the same call there,
				// so Director's hook wraps it and sees the presses first.
				SKSE::GetTaskInterface()->AddTask([] { Input::Install(); });
			}
			break;
		default:
			break;
		}
	}
}

extern "C" __declspec(dllexport) bool SKSEPlugin_Query(const SKSE::QueryInterface* a_skse, SKSE::PluginInfo* a_info)
{
	a_info->infoVersion = SKSE::PluginInfo::kVersion;
	a_info->name = "OStimDirector";
	a_info->version = 0x01000000;  // 1.0.0
	return !a_skse->IsEditor() && a_skse->RuntimeVersion() == SKSE::RUNTIME_SSE_1_5_97;
}

extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse, { .log = false, .trampoline = true, .trampolineSize = 64 });
	SetupLog();
	logger::info("OStimDirector {} loaded", PLUGIN_VERSION);
	Settings::Load();
	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
	return true;
}
