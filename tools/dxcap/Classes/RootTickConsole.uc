//=============================================================================
// RootTickConsole: whether the root window's script Tick runs (bugs.md
// ENG.72): the root's bTickEnabled and its class's default logged 1 s and
// 3 s into the map the run starts on, then an exit. With DXController's
// root (DXCAP_PATHS, DXCAP_INI) its Tick logs "DXC-NAV TICK-TOP" as the
// top screen changes: the main menu is opened at 2 s to make one. Logged
// with "DXROOTTICK:". Run in both engines.
//=============================================================================
class RootTickConsole extends Console;

var float RunTime;
var int Phase;

function Say(string S)
{
	Log("DXROOTTICK: " $ S);
}

function Report(PlayerPawn P, string Label)
{
	local Window Root;

	Root = DeusExPlayer(P).rootWindow;
	Say(Label $ ": root " $ Root.Class.Name $ " bTickEnabled " $ Root.bTickEnabled $ " default "
		$ Root.Class.Default.bTickEnabled);
}

event Tick(float Delta)
{
	local PlayerPawn P;

	Super.Tick(Delta);
	if (Viewport == None || Viewport.Actor == None || DeusExPlayer(Viewport.Actor) == None)
		return;
	P = Viewport.Actor;
	RunTime += Delta;
	if (Phase == 0 && RunTime > 1.0)
	{
		Report(P, "1 s");
		Phase = 1;
	}
	else if (Phase == 1 && RunTime > 2.0)
	{
		DeusExPlayer(P).ShowMainMenu();
		Phase = 2;
	}
	else if (Phase == 2 && RunTime > 3.0)
	{
		Report(P, "3 s");
		Say("done, exiting");
		P.ConsoleCommand("exit");
		Phase = 9;
	}
}
