
#include "Precomp.h"
#include "NDXOgg.h"
#include "VM/NativeFunc.h"
#include "Packages/DXOgg/UDXOgg.h"

void NDXOgg::RegisterFunctions()
{
	RegisterVMNativeFunc_4("DXOgg", "SetCurrentOgg", &NDXOgg::SetCurrentOgg, 0);
	RegisterVMNativeFunc_5("DXOgg", "SetCurrentOggWithVolume", &NDXOgg::SetCurrentOggWithVolume, 0);
	RegisterVMNativeFunc_1("DXOgg", "GetCurrentSongPosition", &NDXOgg::GetCurrentSongPosition, 0);
	RegisterVMNativeFunc_0("DXOgg", "StopPlayback", &NDXOgg::StopPlayback, 0);
	RegisterVMNativeFunc_3("DXOgg", "CheckFiles", &NDXOgg::CheckFiles, 0);
	RegisterVMNativeFunc_1("DXOgg", "GetNextOggFileIntro", &NDXOgg::GetNextOggFileIntro, 0);
	RegisterVMNativeFunc_1("DXOgg", "GetNextOggFileLoop", &NDXOgg::GetNextOggFileLoop, 0);
}

void NDXOgg::SetCurrentOgg(UObject* Self, const std::string& oggFileIntro, const std::string& oggFileLoop, int playPos, uint8_t transition)
{
	DXOggPlayer::SetCurrentOgg(oggFileIntro, oggFileLoop, playPos, transition, 1.0f);
}

void NDXOgg::SetCurrentOggWithVolume(UObject* Self, const std::string& oggFileIntro, const std::string& oggFileLoop, int playPos, uint8_t transition, float volume)
{
	DXOggPlayer::SetCurrentOgg(oggFileIntro, oggFileLoop, playPos, transition, volume);
}

void NDXOgg::GetCurrentSongPosition(UObject* Self, float& ReturnValue)
{
	DXOggPlayer::GetPosition(ReturnValue);
}

void NDXOgg::StopPlayback(UObject* Self)
{
	DXOggPlayer::StopPlayback();
}

void NDXOgg::CheckFiles(UObject* Self, const std::string& oggFileIntro, const std::string& oggFileLoop, BitfieldBool& ReturnValue)
{
	ReturnValue = DXOggPlayer::CheckFile(oggFileLoop) && (oggFileIntro.empty() || DXOggPlayer::CheckFile(oggFileIntro));
}

void NDXOgg::GetNextOggFileIntro(UObject* Self, std::string& ReturnValue)
{
	ReturnValue = DXOggPlayer::NextIntro();
}

void NDXOgg::GetNextOggFileLoop(UObject* Self, std::string& ReturnValue)
{
	ReturnValue = DXOggPlayer::NextLoop();
}
