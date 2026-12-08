#include "CameraTool.h"

#include "Settings.h"

#include "OStim.h"

#include <cmath>
#include <numbers>

namespace CameraTool
{
	namespace
	{
		constexpr double kDeg = 180.0 / std::numbers::pi;

		std::optional<bool> s_startFree;  // free cam on/off before Director first changed it
		std::optional<float> s_savedFov;
		std::optional<dir::Camera> s_fp;  // the first-person look held every frame
		bool s_fpLogged{ false };
		std::optional<dir::Camera> s_pending;
		int s_pendingFrames{ 0 };

		struct Frame
		{
			RE::NiPoint3 pos;
			float heading{ 0 };
			double scale{ 1 };  // actor 0's size (race height x NPC height x ref scale); camera offsets are stored for size 1
			std::string who;
		};

		Frame Actor0()
		{
			Frame f;
			RE::Actor* a = nullptr;
			RE::NiPointer<RE::Actor> keep;
			const auto actors = OStim::Actors();
			if (!actors.empty()) {
				keep = actors[0].get();
				a = keep.get();
			}
			if (!a) {
				a = RE::PlayerCharacter::GetSingleton();
				f.who = "player (OStim gave no actors yet)";
			} else {
				f.who = a->GetName();
			}
			f.pos = a->GetPosition();
			f.heading = a->GetAngleZ();
			if (Settings::ScaleWithActor()) {
				if (auto* root = a->Get3D(); root && root->world.scale > 0.1F && root->world.scale < 10.0F) {
					f.scale = root->world.scale;
				}
			}
			return f;
		}

		RE::FreeCameraState* FreeCam()
		{
			auto* cam = RE::PlayerCamera::GetSingleton();
			if (!cam || !cam->IsInFreeCameraMode()) {
				return nullptr;
			}
			return static_cast<RE::FreeCameraState*>(cam->currentState.get());
		}

		void SetFree(bool on)
		{
			auto* cam = RE::PlayerCamera::GetSingleton();
			if (!cam || cam->IsInFreeCameraMode() == on) {
				return;
			}
			if (!s_startFree) {
				s_startFree = !on;
			}
			cam->ToggleFreeCameraMode(false);
			logger::info("camera: free cam turned {} by Director", on ? "on" : "off");
		}

		void TurnOn() { SetFree(true); }

		std::uint32_t StateId()
		{
			auto* cam = RE::PlayerCamera::GetSingleton();
			return cam && cam->currentState ? static_cast<std::uint32_t>(cam->currentState->id) : 999;
		}

		void SetFov(double fov)
		{
			auto* cam = RE::PlayerCamera::GetSingleton();
			if (!s_savedFov) {
				s_savedFov = cam->GetRuntimeData2().worldFOV;
			}
			cam->GetRuntimeData2().worldFOV = static_cast<float>(fov);
		}

		// Guess, to check in the first test: in an OStim scene with Improved Camera the game camera is in the third-person
		// state (Improved Camera draws it from the head), and the look is ThirdPersonState::freeRotation (x yaw, y pitch).
		// In the real first-person state only the pitch can be set without turning the body.
		void SetLook(const dir::Camera& c, bool log)
		{
			auto* cam = RE::PlayerCamera::GetSingleton();
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!cam || !cam->currentState || !pc) {
				return;
			}
			const auto id = StateId();
			const float yaw = static_cast<float>(c.yaw / kDeg), pitch = static_cast<float>(c.pitch / kDeg);
			if (id == RE::CameraState::kThirdPerson) {
				auto* tp = static_cast<RE::ThirdPersonState*>(cam->currentState.get());
				tp->freeRotationEnabled = true;
				tp->freeRotation.x = yaw;
				tp->freeRotation.y = pitch;
				if (log) {
					logger::info("camera: first-person look set in third-person state: freeRotation {:.3f} {:.3f}", yaw, pitch);
				}
			} else if (id == RE::CameraState::kFirstPerson) {
				pc->data.angle.x = pitch;
				if (log) {
					logger::info("camera: first-person look set in first-person state: pitch {:.3f} (yaw {:.0f} not used here)", pitch, c.yaw);
				}
			} else if (log) {
				logger::warn("camera: first-person look: camera state {} is not handled, look not set", id);
			}
		}

		void Set(RE::FreeCameraState* st, const dir::Camera& c, bool log = true)
		{
			const auto f = Actor0();
			const double h = f.heading;
			const double k = f.scale;
			const double side = c.pos[0] * k, fwd = c.pos[1] * k;
			// heading h: forward = (sin h, cos h), right = (cos h, -sin h)
			st->translation.x = f.pos.x + static_cast<float>(side * std::cos(h) + fwd * std::sin(h));
			st->translation.y = f.pos.y + static_cast<float>(-side * std::sin(h) + fwd * std::cos(h));
			st->translation.z = f.pos.z + static_cast<float>(c.pos[2] * k);
			st->rotation.y = static_cast<float>(h + c.yaw / kDeg);
			st->rotation.x = static_cast<float>(c.pitch / kDeg);
			SetFov(c.fov);
			if (!log) {
				return;
			}
			logger::info("camera: set view (actor 0 = {} at {:.0f} {:.0f} {:.0f} heading {:.1f} size {:.3f}): world {:.0f} {:.0f} {:.0f} rot x {:.3f} y {:.3f} fov {:.0f}",
				f.who, f.pos.x, f.pos.y, f.pos.z, h * kDeg, k, st->translation.x, st->translation.y, st->translation.z, st->rotation.x, st->rotation.y, c.fov);
		}
	}

	std::optional<dir::Camera> Capture(std::string& why)
	{
		auto* st = FreeCam();
		if (!st) {
			TurnOn();
			why = "Free cam is now on. Find your view, then press again.";
			logger::info("camera: capture asked, free cam was off");
			return std::nullopt;
		}
		const auto f = Actor0();
		const double h = f.heading;
		const double dx = st->translation.x - f.pos.x, dy = st->translation.y - f.pos.y;
		dir::Camera c;
		const double k = f.scale;
		c.pos[0] = std::round((dx * std::cos(h) - dy * std::sin(h)) / k);
		c.pos[1] = std::round((dx * std::sin(h) + dy * std::cos(h)) / k);
		c.pos[2] = std::round((st->translation.z - f.pos.z) / k);
		double yaw = std::fmod((st->rotation.y - h) * kDeg + 540.0, 360.0) - 180.0;
		c.yaw = std::round(yaw);
		c.pitch = dir::WrapDeg(std::round(st->rotation.x * kDeg));  // rotation.x can be 0..2 pi: 350 = -10
		c.fov = std::round(RE::PlayerCamera::GetSingleton()->GetRuntimeData2().worldFOV);
		logger::info("camera: capture: free cam {:.0f} {:.0f} {:.0f} rot x {:.3f} y {:.3f}; actor 0 = {} at {:.0f} {:.0f} {:.0f} heading {:.1f} size {:.3f} "
					 "-> side {:.0f} forward {:.0f} height {:.0f} yaw {:.0f} pitch {:.0f} fov {:.0f}",
			st->translation.x, st->translation.y, st->translation.z, st->rotation.x, st->rotation.y, f.who, f.pos.x, f.pos.y, f.pos.z, h * kDeg, k, c.pos[0], c.pos[1],
			c.pos[2], c.yaw, c.pitch, c.fov);
		return c;
	}

	std::optional<dir::Camera> CaptureFirstPerson(std::string& why)
	{
		if (!OStim::PlayerInScene()) {
			why = "First person needs the player in the scene.";
			return std::nullopt;
		}
		if (FreeCam()) {
			s_fp.reset();
			SetFree(false);
			why = "First person is now on. Look where you want, then press again.";
			logger::info("camera: first-person capture asked, free cam was on");
			return std::nullopt;
		}
		auto* cam = RE::PlayerCamera::GetSingleton();
		auto* pc = RE::PlayerCharacter::GetSingleton();
		dir::Camera c;
		c.firstPerson = true;
		c.fov = std::round(cam->GetRuntimeData2().worldFOV);
		const auto id = StateId();
		float fx = 0, fy = 0;
		bool fe = false;
		if (id == RE::CameraState::kThirdPerson) {
			auto* tp = static_cast<RE::ThirdPersonState*>(cam->currentState.get());
			fx = tp->freeRotation.x;
			fy = tp->freeRotation.y;
			fe = tp->freeRotationEnabled;
			c.yaw = std::round(fx * kDeg);
			c.pitch = std::round(fy * kDeg);
		} else if (id == RE::CameraState::kFirstPerson) {
			c.pitch = std::round(pc->data.angle.x * kDeg);
		}
		c.yaw = std::clamp(c.yaw, -dir::kFirstPersonLook, dir::kFirstPersonLook);
		c.pitch = std::clamp(c.pitch, -dir::kFirstPersonLook, dir::kFirstPersonLook);
		const auto& root = cam->cameraRoot;
		logger::info("camera: first-person capture: state {} freeRotation {:.3f} {:.3f} enabled {} player angle x {:.3f} z {:.3f} root {:.0f} {:.0f} {:.0f} fov {:.0f} "
					 "-> look {:.0f} pitch {:.0f}",
			id, fx, fy, fe, pc->data.angle.x, pc->data.angle.z, root ? root->world.translate.x : 0.0F, root ? root->world.translate.y : 0.0F,
			root ? root->world.translate.z : 0.0F, c.fov, c.yaw, c.pitch);
		return c;
	}

	void Apply(const dir::Camera& c)
	{
		if (c.firstPerson) {
			s_pending.reset();
			SetFree(false);
			SetFov(c.fov);
			s_fp = c;
			s_fpLogged = false;
			logger::info("camera: first person (state {}), look {:.0f} pitch {:.0f} fov {:.0f}", StateId(), c.yaw, c.pitch, c.fov);
			return;
		}
		s_fp.reset();
		if (auto* st = FreeCam()) {
			s_pending.reset();
			Set(st, c);
			return;
		}
		TurnOn();
		s_pending = c;
		s_pendingFrames = 0;
		logger::info("camera: waiting for free cam to start");
	}

	void Move(const dir::Camera& c)
	{
		if (c.firstPerson) {
			if (!s_fp) {
				Apply(c);  // the cut did not take first person yet
				return;
			}
			s_fp = c;  // Update sets the look from it this frame
			SetFov(c.fov);
			return;
		}
		if (s_pending) {
			s_pending = c;  // free cam is still starting: land on the newest view
			return;
		}
		if (auto* st = FreeCam()) {
			Set(st, c, false);
		} else {
			Apply(c);
		}
	}

	void Update()
	{
		if (s_fp && !FreeCam()) {
			SetLook(*s_fp, !s_fpLogged);  // every frame: the head moves, the angle stays
			s_fpLogged = true;
		}
		if (!s_pending) {
			return;
		}
		if (auto* st = FreeCam()) {
			Set(st, *s_pending);
			logger::info("camera: free cam ready after {} frames", s_pendingFrames);
			s_pending.reset();
		} else if (++s_pendingFrames > 60) {
			logger::warn("camera: free cam did not start in 60 frames, cut skipped");
			s_pending.reset();
		}
	}

	void Release()
	{
		s_pending.reset();
		s_fp.reset();
		auto* cam = RE::PlayerCamera::GetSingleton();
		if (!cam) {
			return;
		}
		if (s_savedFov) {
			cam->GetRuntimeData2().worldFOV = *s_savedFov;
			logger::info("camera: fov back to {:.0f}", *s_savedFov);
			s_savedFov.reset();
		}
		if (s_startFree && cam->IsInFreeCameraMode() != *s_startFree) {
			cam->ToggleFreeCameraMode(false);
			logger::info("camera: free cam back {} (as before Director changed it)", *s_startFree ? "on" : "off");
		}
		s_startFree.reset();
	}

	void Reset()
	{
		s_pending.reset();
		s_fp.reset();
		s_startFree.reset();
		s_savedFov.reset();
	}
}
