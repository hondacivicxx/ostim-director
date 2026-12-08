#include "Transition.h"

namespace Transition
{
	namespace
	{
		// Vanilla image-space effects from Skyrim.esm, chosen because their blur is full at time 0 and they carry
		// (almost) no colour change. Director keeps them at time 0 and sets the strength every frame.
		RE::FormID FormFor(dir::Fx fx)
		{
			switch (fx) {
			case dir::Fx::Whip: return 0x0010AB4D;   // DA02ResurrectBlur: radial blur only
			case dir::Fx::Blur: return 0x0010C761;   // QuickReflexesImod: blur + some radial blur
			case dir::Fx::Haze: return 0x000B97F7;   // ISMDinCloudBlurStatic: blur + grey haze
			case dir::Fx::Dream: return 0x000201D3;  // DA16DreamState: blur, radial blur, warm tint
			default: return 0;
			}
		}

		dir::Fx s_fx{ dir::Fx::Cut };
		double s_amount{ 0 };
		RE::TESImageSpaceModifier* s_imod{ nullptr };
		RE::NiPointer<RE::ImageSpaceModifierInstanceForm> s_inst;

		void StopBlur()
		{
			if (s_imod) {
				RE::ImageSpaceModifierInstanceForm::Stop(s_imod);
				logger::info("fx: blur effect {:08X} stopped", s_imod->GetFormID());
			}
			s_imod = nullptr;
			s_inst.reset();
		}
	}

	void Set(dir::Fx fx, double amount)
	{
		amount = std::clamp(amount, 0.0, 1.0);
		const auto id = amount > 0 ? FormFor(fx) : 0;
		if (s_imod && (!id || s_imod->GetFormID() != id)) {
			StopBlur();
		}
		if (id && !s_imod) {
			s_imod = RE::TESForm::LookupByID<RE::TESImageSpaceModifier>(id);
			if (!s_imod) {
				logger::warn("fx: image-space effect {:08X} not found, no blur", id);
			} else {
				s_inst.reset(RE::ImageSpaceModifierInstanceForm::Trigger(s_imod, static_cast<float>(amount), nullptr));
				logger::info("fx: blur effect {:08X} {} started ({})", id, dir::FxKey(fx), s_inst ? "running" : "the game gave no instance");
			}
		}
		s_fx = fx;
		s_amount = amount;
		Update();
	}

	void Update()
	{
		if (s_inst && s_amount > 0) {
			s_inst->strength = static_cast<float>(s_amount);
			s_inst->age = 0;  // stay at the effect's start, where its blur is full
		}
	}

	double FadeAmount() { return dir::FxIsFade(s_fx) ? s_amount : 0.0; }
	bool FadeWhite() { return s_fx == dir::Fx::White; }

	void Reset()
	{
		s_imod = nullptr;
		s_inst.reset();
		s_fx = dir::Fx::Cut;
		s_amount = 0;
	}
}
