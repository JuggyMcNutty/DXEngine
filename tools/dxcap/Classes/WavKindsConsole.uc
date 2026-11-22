//=============================================================================
// WavKindsConsole: the sounds of kinds the game ships none of, heard (bugs.md
// AUD.29): the harness's 8-bit PCM, 24-bit PCM, A-law, mu-law and 32-bit
// float sounds (tools/dxcap/testsounds.py), each a tone of its own. From
// wherever the run starts, 3 s in: three beeps 0.5 s apart, then each sound in
// turn, played by the player at its own place, each logged with "DXWAVKINDS:"
// and the console's clock: Cap8Bit at 5.5 s, 2 s long, the rest 1 s long
// from 9 s, 2 s apart, so that each starts out of silence in the Xbox 360's
// capture too, which mixes slower than the clock starts the sounds; an exit
// 4 s after the last, the recording's last second or two never written (the
// desktop's parecord killed with them buffered). Read by
// tools/dxcap/wavkinds.py, the run recorded (DXCAP_RECORD=1; on the Xbox 360
// the port's consolecap.sh with DXCAP_SOUND=1).
//=============================================================================
class WavKindsConsole extends Console;

#exec AUDIO IMPORT FILE="Sounds\Cap24Bit.wav" NAME="Cap24Bit"
#exec AUDIO IMPORT FILE="Sounds\CapALaw.wav" NAME="CapALaw"
#exec AUDIO IMPORT FILE="Sounds\CapMuLaw.wav" NAME="CapMuLaw"
#exec AUDIO IMPORT FILE="Sounds\CapFloat.wav" NAME="CapFloat"

var float CapTime;
var int Step;

function Play(PlayerPawn P, Sound S, string What)
{
	Log("DXWAVKINDS: " $ What $ " at " $ CapTime);
	if (S == None)
		Log("DXWAVKINDS: no sound " $ What);
	else
		P.PlaySound(S, SLOT_None, 2.0, false, 4000, 1.0);
}

event Tick(float Delta)
{
	local PlayerPawn P;

	Super.Tick(Delta);
	if (Viewport == None || Viewport.Actor == None || Step >= 9)
		return;
	P = Viewport.Actor;
	CapTime += Delta;

	if (Step < 3 && CapTime >= 3.0 + 0.5 * Step)
	{
		Log("DXWAVKINDS: beep at " $ CapTime);
		P.PlaySound(Sound'DeusExSounds.Generic.Beep4', SLOT_None, 2.0, false, 4000, 1.0);
		Step++;
	}
	else if (Step == 3 && CapTime >= 5.5)
	{
		Play(P, Sound(DynamicLoadObject("DXCapture.Cap8Bit", class'Sound')), "Cap8Bit");
		Step++;
	}
	else if (Step == 4 && CapTime >= 9.0)
	{
		Play(P, Sound'Cap24Bit', "Cap24Bit");
		Step++;
	}
	else if (Step == 5 && CapTime >= 11.0)
	{
		Play(P, Sound'CapALaw', "CapALaw");
		Step++;
	}
	else if (Step == 6 && CapTime >= 13.0)
	{
		Play(P, Sound'CapMuLaw', "CapMuLaw");
		Step++;
	}
	else if (Step == 7 && CapTime >= 15.0)
	{
		Play(P, Sound'CapFloat', "CapFloat");
		Step++;
	}
	else if (Step == 8 && CapTime >= 19.0)
	{
		Log("DXWAVKINDS: done, exiting");
		P.ConsoleCommand("exit");
		Step++;
	}
}
