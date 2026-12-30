
#include "Precomp.h"
#include "UDXOgg.h"
#include "Engine.h"
#include "Audio/OggStream.h"
#include "Package/PackageManager.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Subsystems/UDXEngineAudioDevice.h"
#include "Utils/File.h"
#include "Utils/Logger.h"
#include "Utils/StrTools.h"
#include <algorithm>
#include <optional>

namespace
{
	struct Playing
	{
		std::shared_ptr<OggStream> Stream;
		std::string Loop;
		float Volume = 1.0f;
		float Fade = 1.0f;
	};

	struct State
	{
		std::optional<Playing> Current, Previous;
		std::string Intro, Loop;    // the next's, or the last set
		int Position = 0;
		float Volume = 1.0f;
		float FadeIn = 0.0f;        // seconds
		float FadeOut = 0.0f;
		bool Pending = false;
		std::optional<float> MusicVolume;   // 0-1
	} state;

	AudioDevice* Device()
	{
		return !engine->LaunchInfo.dedicatedServer && engine->audiodev ? engine->audiodev->GetDevice() : nullptr;
	}

	// The gain as the DLL gives DirectSound it: nothing under -80 dB
	void SetGain(Playing& playing)
	{
		if (!state.MusicVolume)
			state.MusicVolume = engine->audiodev->MusicVolume / 255.0f;
		float gain = std::clamp(playing.Fade * *state.MusicVolume * playing.Volume, 0.0f, 1.0f);
		playing.Stream->SetGain(gain > 0.0001f ? gain : 0.0f);
	}

	// Every call, for a device made again since
	void HandOver()
	{
		if (AudioDevice* device = Device())
		{
			std::vector<std::shared_ptr<AudioStream>> streams;
			for (const std::optional<Playing>* playing : { &state.Current, &state.Previous })
			{
				if (*playing)
					streams.push_back((*playing)->Stream);
			}
			device->SetStreams(std::move(streams));
		}
	}

	// A file of [Core.System]'s OggPath, which the DLL reads once as it
	// loads, relative to System
	std::string OggFile(const std::string& name)
	{
		static const std::string folder = []() {
			std::string path = engine->packages->GetIniValue("system", "Core.System", "OggPath", "");
			return path.empty() ? std::string("..\\Music\\Ogg\\") : path;
		}();
		std::filesystem::path file = std::filesystem::path(convert_path_separators(folder)) / convert_path_separators(name);
		return Directory::resolveCase((engine->packages->GetSystemFolderPath() / file).lexically_normal()).string();
	}
}

void UDXOgg::Tick(float elapsed)
{
	UActor::Tick(elapsed);
	DXOggPlayer::Tick(elapsed);
}

bool DXOggPlayer::CheckFile(const std::string& name)
{
	std::error_code ec;
	const std::string file = OggFile(name);
	if (std::filesystem::is_regular_file(file, ec))
		return true;
	LogMessage("DXOgg: Error - Either could not find or could not open Ogg File: '" + file + "'");
	return false;
}

const std::string& DXOggPlayer::NextIntro() { return state.Intro; }
const std::string& DXOggPlayer::NextLoop() { return state.Loop; }

// ADXOgg::SetCurrentOgg (DXOgg.dll 0x10007600)
void DXOggPlayer::SetCurrentOgg(const std::string& intro, const std::string& loop, int position, uint8_t transition, float volume)
{
	if (state.Current && StrTools::equals_ignore_case(state.Current->Loop, loop))
		return;
	if (!CheckFile(loop) || (!intro.empty() && !CheckFile(intro)))
		return;

	// An intro that is the loop is none
	state.Intro = StrTools::equals_ignore_case(intro, loop) ? std::string() : intro;
	state.Loop = loop;
	state.Position = position;
	state.Volume = volume;

	if (!state.Current)
		transition = 1;
	state.Previous = std::move(state.Current);
	state.Current.reset();
	HandOver();

	// EMusicTransition's; MTRAN_None keeps the last one's times
	switch (transition)
	{
	case 1: state.FadeOut = 0.0f; state.FadeIn = 0.0f; break;   // MTRAN_Instant
	case 2: state.FadeOut = 2.0f; state.FadeIn = 2.0f; break;   // MTRAN_Segue
	case 3: state.FadeOut = 2.0f; state.FadeIn = 0.0f; break;   // MTRAN_Fade
	case 4: state.FadeOut = 1.0f; state.FadeIn = 0.0f; break;   // MTRAN_FastFade
	case 5: state.FadeOut = 3.0f; state.FadeIn = 0.0f; break;   // MTRAN_SlowFade
	}
	state.Pending = true;
}

void DXOggPlayer::StopPlayback()
{
	state.Current.reset();
	state.Previous.reset();
	HandOver();
}

bool DXOggPlayer::GetPosition(float& seconds)
{
	if (!state.Current)
		return false;
	seconds = state.Current->Stream->Position();
	return true;
}

// ADXOgg::Tick (DXOgg.dll 0x100079d0)
void DXOggPlayer::Tick(float elapsed)
{
	if (!Device())
		return;

	if (state.Previous)
	{
		state.Previous->Fade -= state.FadeOut > 0.0f ? elapsed / state.FadeOut : 1.0f;
		if (state.Previous->Fade > 0.0f)
			SetGain(*state.Previous);
		else
			state.Previous.reset();
	}

	if (state.Pending)
	{
		state.Pending = false;
		try
		{
			Playing playing;
			playing.Stream = std::make_shared<OggStream>(state.Intro.empty() ? std::string() : OggFile(state.Intro), OggFile(state.Loop), state.Position);
			playing.Loop = state.Loop;
			playing.Volume = state.Volume;
			playing.Fade = state.FadeIn > 0.0f ? 0.0f : 1.0f;
			SetGain(playing);
			state.Current = std::move(playing);
		}
		catch (const std::exception& e)
		{
			// Fatal in the original
			state.Current.reset();
			LogMessage(std::string("DXOgg: ") + e.what());
		}
	}

	if (state.Current && state.FadeIn > 0.0f)
	{
		state.Current->Fade += elapsed / state.FadeIn;
		if (state.Current->Fade >= 1.0f)
			state.FadeIn = 0.0f;
		SetGain(*state.Current);
	}

	HandOver();
}

void DXOggPlayer::SetMusicVolume(uint8_t volume)
{
	state.MusicVolume = volume / 255.0f;
	for (std::optional<Playing>* playing : { &state.Current, &state.Previous })
	{
		if (*playing)
			SetGain(**playing);
	}
}

void DXOggPlayer::LevelLoaded()
{
	if (!state.Current && !state.Previous)
		return;
	for (ULevel* level : { engine->EntryLevel, engine->Level })
	{
		if (!level)
			continue;
		for (UActor* actor : level->Actors)
		{
			if (UObject::TryCast<UDXOgg>(actor))
				return;
		}
	}
	StopPlayback();
}
