//=============================================================================
// CommandsConsole: console commands and their answers, in both engines
// (docs/DEVELOPMENT.md, scripted runs): 3 s in, each of Commands, apart by
// '#' its blanks written '_' and its double quotes
// '~', run as the player's and its answer logged
// with "DXCOMMANDS:" in front; then an exit.
//=============================================================================
class CommandsConsole extends Console;

var config string Commands;
var float RunTime;
var int Phase;

event Tick(float Delta)
{
	local string C, Left_, Answer;
	local int I;

	Super.Tick(Delta);
	if (Phase == 9 || Viewport == None || Viewport.Actor == None)
		return;
	RunTime += Delta;
	if (RunTime < 3.0)
		return;
	Phase = 9;
	Left_ = Commands;
	while (Left_ != "")
	{
		I = InStr(Left_, "#");
		if (I < 0)
		{
			C = Left_;
			Left_ = "";
		}
		else
		{
			C = Left(Left_, I);
			Left_ = Mid(Left_, I + 1);
		}
		I = InStr(C, "_");
		while (I >= 0)
		{
			C = Left(C, I) $ " " $ Mid(C, I + 1);
			I = InStr(C, "_");
		}
		I = InStr(C, "~");
		while (I >= 0)
		{
			C = Left(C, I) $ Chr(34) $ Mid(C, I + 1);
			I = InStr(C, "~");
		}
		Answer = Viewport.Actor.ConsoleCommand(C);
		Log("DXCOMMANDS: " $ C);
		while (Len(Answer) > 0)
		{
			Log("DXCOMMANDS:   " $ Left(Answer, 200));
			Answer = Mid(Answer, 200);
		}
	}
	Viewport.Actor.ConsoleCommand("exit");
}
