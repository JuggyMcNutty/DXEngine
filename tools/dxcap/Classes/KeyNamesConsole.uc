//=============================================================================
// KeyNamesConsole (bugs.md WIN.57): every key the console's KeyEvent sees, by
// its EInputKey name, in both engines -- the keys the original passes by
// their Windows codes among them, Henkan, Muhenkan, Hangul and Hanja, which
// no EInputKey names but by their numbers (Unknown1C ...). Each press and
// release logged with "DXKEYNAMES:", the key's name and number and the
// run's clock; an exit Seconds (24 by default) after the run began. Beside
// tools/dxcap/intlkeys.py, a uinput keyboard tapping those keys once the
// game's window has the focus.
//=============================================================================
class KeyNamesConsole extends Console;

var config float Seconds;
var float RunTime;
var bool bDone;

event bool KeyEvent(EInputKey Key, EInputAction Action, FLOAT Delta)
{
	if (Action == IST_Press || Action == IST_Release)
		Log("DXKEYNAMES: " $ GetEnum(enum'EInputKey', Key) $ " (" $ int(Key) $ ") " $ GetEnum(enum'EInputAction', Action) $ " at " $ RunTime);
	return Super.KeyEvent(Key, Action, Delta);
}

event Tick(float Delta)
{
	Super.Tick(Delta);
	RunTime += Delta;
	if (!bDone && Viewport != None && Viewport.Actor != None && RunTime >= Seconds)
	{
		bDone = true;
		Log("DXKEYNAMES: done, exiting");
		Viewport.Actor.ConsoleCommand("exit");
	}
}

defaultproperties
{
	Seconds=24.0
}
