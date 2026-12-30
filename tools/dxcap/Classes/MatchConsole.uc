//=============================================================================
// MatchConsole: both ends of a net game of any game type, in either engine
// (docs/DEVELOPMENT.md, scripted runs): one class, since a mod's server may
// drop a client whose console is not of its own class (Revision's
// RevMPGame.CheckPlayerConsole). With Serve, 3 s in it hosts Map with the
// game GameType as the Host screen does, a listen server; without, it opens
// 127.0.0.1:7790; PlayerClass is the player's, as Player Setup sets it. In
// the game each side logs every 3 s, with "DXMATCH:" in
// front, the players it sees with their class, place, health and scores. The
// client, by its time in the game: walks at 4 s, fires at 8 s, logs its
// actors by class at 12 s, kills itself at 15 s and asks to restart at 20 s;
// a shot at 11 s and at 26 s; it exits at 28 s. The host exits when the
// client that was there has gone, or after 150 s.
//=============================================================================
class MatchConsole extends TourConsole;

var config bool Serve;
var config string Map, GameType, PlayerClass;

var float RunTime, GameTime, NextLog, GoneTime;
var int Step, Shots;
var bool bSeen;

function LogPlayers(PlayerPawn P)
{
	local Pawn Q;
	local GameReplicationInfo G;
	local int N;

	foreach P.AllActors(class'GameReplicationInfo', G)
		Log("DXMATCH: t " $ int(GameTime) $ " game " $ G.Class.Name $ " '" $ G.GameName $ "' " $ G.GameClass $ ", teams " $ G.bTeamGame);
	foreach P.AllActors(class'Pawn', Q)
	{
		if (Q.PlayerReplicationInfo == None || PlayerPawn(Q) == None)
			continue;
		N++;
		Log("DXMATCH: t " $ int(GameTime) $ " player " $ Q.PlayerReplicationInfo.PlayerName $ " " $ Q.Class.Name $ " at " $ Q.Location
			$ ", health " $ Q.Health $ ", state " $ Q.GetStateName() $ ", weapon " $ Q.Weapon $ ", score " $ Q.PlayerReplicationInfo.Score
			$ ", deaths " $ Q.PlayerReplicationInfo.Deaths $ ", team " $ Q.PlayerReplicationInfo.Team $ ", role " $ Q.Role);
	}
	if (N > 1)
		bSeen = true;
	else if (bSeen && GoneTime == 0)
		GoneTime = RunTime;
}

function Quit(PlayerPawn P, string Why)
{
	Log("DXMATCH: " $ Why $ ", exiting");
	P.ConsoleCommand("exit");
	Step = 99;
}

function Mark(PlayerPawn P)
{
	Log("DXCAP: shot " $ Shots);
	P.ConsoleCommand("shot");
	Shots++;
	bMarking = false;
}

event Tick(float Delta)
{
	local PlayerPawn P;

	Super(Console).Tick(Delta);
	if (Step == 99 || Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	RunTime += Delta;
	if (Step == 0)
	{
		if (RunTime < 3)
			return;
		Step = 1;
		if (PlayerClass != "")
			P.UpdateURL("Class", PlayerClass, false);
		if (Serve)
			P.ConsoleCommand("start " $ Map $ "?game=" $ GameType $ "?listen");
		else
			P.ConsoleCommand("open 127.0.0.1:7790");
		return;
	}
	if (P.Level.NetMode == NM_Standalone)
	{
		if (GameTime > 0 || RunTime > 60)
			Quit(P, "no net game after " $ GameTime $ " s of one");
		return;
	}
	GameTime += Delta;
	if (GameTime >= NextLog)
	{
		NextLog = GameTime + 3;
		LogPlayers(P);
	}
	if (Serve)
	{
		P.ReducedDamageType = 'All';
		if ((GoneTime > 0 && RunTime > GoneTime + 5) || RunTime > 150)
			Quit(P, "done");
		return;
	}
	P.aBaseY = 0;
	if (GameTime > 4 && GameTime < 6)
		P.aBaseY = 300;
	if (Step == 1 && GameTime > 8)
	{
		Step = 2;
		P.Fire(0);
	}
	else if (Step == 2 && GameTime > 10.6)
	{
		MarkShot = Shots;
		bMarking = true;
		Step = 3;
	}
	else if (Step == 3 && GameTime > 11)
	{
		Mark(P);
		Step = 4;
	}
	else if (Step == 4 && GameTime > 12)
	{
		Opened = string(P.Level.Outer.Name);
		Count(P);
		Step = 5;
	}
	else if (Step == 5 && GameTime > 15)
	{
		P.ConsoleCommand("suicide");
		Step = 6;
	}
	else if (Step == 6 && GameTime > 20)
	{
		P.Fire(0);
		Step = 7;
	}
	else if (Step == 7 && GameTime > 25.6)
	{
		MarkShot = Shots;
		bMarking = true;
		Step = 8;
	}
	else if (Step == 8 && GameTime > 26)
	{
		Mark(P);
		Step = 9;
	}
	else if (Step == 9 && GameTime > 28)
		Quit(P, "done");
}
