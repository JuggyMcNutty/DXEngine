//=============================================================================
// PadShiftConsole: a stickless layout's pad as the console's KeyEvent sees
// it, the pad's DXController mode on (Settings.json's Gamepad.DXController)
// with DXEngine's [DXEngine.GamepadShift] (DXCAP_INI) and the layout's
// bindings (DXCAP_USERINI), beside tools/dxcap/timelines/pad-shift.txt's
// virtual pad, without the mod's packages. Every KeyEvent of a pad's key, or
// of F13 to F24 (a shifted button's), logged with "DXPADSHIFT:", its name,
// its number, the action and the value, and the seconds since the run
// began; JoyU's and JoyV's axis events only where the value changes. Each
// tenth of a second in which the view turned, its yaw and pitch turned, so a
// held key's ramp (an Axis line's RAMP=) shows. An exit after Seconds (25).
//=============================================================================
class PadShiftConsole extends Console;

var config float Seconds;
var float RunTime, WindowStart, LastU, LastV;
var int LastYaw, LastPitch, WindowYaw, WindowPitch;
var bool bStarted, bExited;

function bool IsPadKey(byte K)
{
	return (K >= 200 && K <= 215) || (K >= 224 && K <= 227) || (K >= 240 && K <= 243);
}

function Say(EInputKey Key, EInputAction Action, FLOAT Delta)
{
	local byte K;

	K = Key;
	Log("DXPADSHIFT: key " $ GetEnum(enum'EInputKey', Key) $ " (" $ K $ ") " $ GetEnum(enum'EInputAction', Action) $ " " $ Delta $ " at " $ RunTime);
}

event bool KeyEvent(EInputKey Key, EInputAction Action, FLOAT Delta)
{
	local byte K;

	K = Key;
	if (K == 232 && Action == IST_Axis)
	{
		if (Delta != LastU)
			Say(Key, Action, Delta);
		LastU = Delta;
	}
	else if (K == 233 && Action == IST_Axis)
	{
		if (Delta != LastV)
			Say(Key, Action, Delta);
		LastV = Delta;
	}
	else if (IsPadKey(K) || K == 232 || K == 233 || (K >= 124 && K <= 135) || (K >= 216 && K <= 245 && Action == IST_Axis))
		Say(Key, Action, Delta);
	return Super.KeyEvent(Key, Action, Delta);
}

event Tick(float Delta)
{
	local PlayerPawn P;
	local int Yaw, Pitch, Step;

	Super.Tick(Delta);
	RunTime += Delta;
	if (Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;

	// The view's turn, each tick's step taken the short way round, summed a
	// tenth of a second at a time
	Yaw = P.ViewRotation.Yaw & 65535;
	Pitch = P.ViewRotation.Pitch & 65535;
	if (bStarted)
	{
		Step = (Yaw - LastYaw) & 65535;
		if (Step > 32768)
			Step -= 65536;
		WindowYaw += Step;
		Step = (Pitch - LastPitch) & 65535;
		if (Step > 32768)
			Step -= 65536;
		WindowPitch += Step;
	}
	else
		WindowStart = RunTime;
	bStarted = true;
	LastYaw = Yaw;
	LastPitch = Pitch;
	if (RunTime - WindowStart >= 0.1)
	{
		if (WindowYaw != 0 || WindowPitch != 0)
			Log("DXPADSHIFT: turned yaw " $ WindowYaw $ " pitch " $ WindowPitch $ " over " $ (RunTime - WindowStart) $ " s to " $ RunTime);
		WindowYaw = 0;
		WindowPitch = 0;
		WindowStart = RunTime;
	}

	if (!bExited && RunTime > Seconds)
	{
		Log("DXPADSHIFT: exiting at " $ RunTime);
		P.ConsoleCommand("exit");
		bExited = true;
	}
}

defaultproperties
{
	Seconds=25.0
}
