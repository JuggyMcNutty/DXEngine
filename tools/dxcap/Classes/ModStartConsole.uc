//=============================================================================
// ModStartConsole: a mod's new game as its menu begins one, in both engines
// (docs/DEVELOPMENT.md, scripted runs; DXCAP_SOURCE_INI's runs of a mod). On
// the menu map 3 s in, the player's ShowIntro(True), as the main menu's New
// Game asks it; its intro left by PostIntro 3 s into the intro's map, or, a
// mod whose ShowIntro goes straight to its first map, none. On the first map
// that is no menu or intro map: First s in (5) a marked shot, then one every
// Every s (5), Shots of them (4), each with the map, the player's place,
// facing, health and the level's time, all with "DXMODSTART:" in front; then
// an exit, the HUD hidden for the shots. A map never reached by At s (90) is
// logged and the run exits.
//=============================================================================
class ModStartConsole extends Console;

var config float First;
var config float Every;
var config int Shots;
var config float At;
var int Phase;
var int Taken;
var float RunTime, MapTime, NextShot;
var int MarkShot;
var bool bMarking;
var string CurrentMap;

function string MapOf(PlayerPawn P)
{
	local string U;
	U = string(P.Level.Outer.Name);
	return U;
}

event Tick(float Delta)
{
	local PlayerPawn P;
	local DeusExPlayer DXP;
	local string M;

	Super.Tick(Delta);
	if (Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	DXP = DeusExPlayer(P);
	RunTime += Delta;
	if (First == 0)
		First = 5;
	if (Every == 0)
		Every = 5;
	if (Shots == 0)
		Shots = 4;
	if (At == 0)
		At = 90;

	M = MapOf(P);
	if (M != CurrentMap)
	{
		Log("DXMODSTART: map " $ M $ " at " $ RunTime $ ", player " $ P.Class $ ", game " $ P.Level.Game);
		CurrentMap = M;
		MapTime = 0;
	}
	MapTime += Delta;

	if (Phase == 0 && RunTime > 3.0)
	{
		if (DXP == None)
		{
			Log("DXMODSTART: the player is no DeusExPlayer, " $ P.Class $ ": exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
			return;
		}
		Log("DXMODSTART: ShowIntro(True), start map " $ DXP.strStartMap);
		DXP.ShowIntro(True);
		Phase = 1;
		return;
	}
	if (Phase == 1 && (M ~= "00_Intro" || InStr(Caps(M), "INTRO") >= 0) && MapTime > 3.0)
	{
		Log("DXMODSTART: PostIntro in " $ M);
		DXP.PostIntro();
		Phase = 2;
		return;
	}
	if (Phase >= 1 && Phase < 3 && !(M ~= "DX") && !(M ~= "Entry") && InStr(Caps(M), "INTRO") < 0 && MapTime > 0.5)
	{
		Phase = 3;
		NextShot = First;
		Log("DXMODSTART: in the first map, " $ M);
		// the HUD hidden, as CaptureConsole's shots have it: the grabber's
		// mark in the view's corner, under no HUD of the mod's
		if (DeusExRootWindow(DXP.rootWindow) != None)
			DeusExRootWindow(DXP.rootWindow).ShowHud(False);
	}
	// the original's grabber's mark up 0.3 s before the shot, through it
	if (Phase == 3 && !bMarking && MapTime >= NextShot - 0.3)
	{
		MarkShot = Taken;
		bMarking = true;
	}
	if (Phase == 3 && MapTime >= NextShot)
	{
		Log("DXMODSTART: shot " $ Taken $ " in " $ M $ " at " $ MapTime $ ": the player at " $ P.Location $ " facing "
			$ P.ViewRotation $ ", health " $ P.Health $ ", the level's time " $ P.Level.TimeSeconds);
		Log("DXCAP: shot " $ Taken);
		P.ConsoleCommand("shot");
		Taken++;
		NextShot += Every;
		bMarking = false;
		if (Taken >= Shots)
			Phase = 4;
		return;
	}
	if (Phase == 4 && MapTime > NextShot)
	{
		Log("DXMODSTART: done, exiting");
		P.ConsoleCommand("exit");
		Phase = 9;
		return;
	}
	if (Phase < 3 && RunTime > At)
	{
		Log("DXMODSTART: no first map by " $ At $ " s (in " $ M $ "), exiting");
		P.ConsoleCommand("exit");
		Phase = 9;
	}
}

// The mark for the original's screen grabber, as CaptureConsole's: a
// magenta block, then the shot's number in eight blocks
event PostRender(canvas C)
{
	local int i;

	Super.PostRender(C);
	if (!bMarking)
		return;
	C.Style = 1;
	C.SetPos(0, 0);
	C.DrawColor.R = 255;
	C.DrawColor.G = 0;
	C.DrawColor.B = 255;
	C.DrawRect(Texture'Solid', 12, 12);
	for (i = 0; i < 8; i++)
	{
		if ((MarkShot & (1 << i)) != 0)
		{
			C.DrawColor.R = 255;
			C.DrawColor.G = 255;
			C.DrawColor.B = 255;
		}
		else
		{
			C.DrawColor.R = 0;
			C.DrawColor.G = 0;
			C.DrawColor.B = 0;
		}
		C.SetPos(12 + 12 * i, 0);
		C.DrawRect(Texture'Solid', 12, 12);
	}
}

defaultproperties
{
	First=5
	Every=5
	Shots=4
	At=90
}
