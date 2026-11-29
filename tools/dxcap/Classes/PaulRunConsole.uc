//=============================================================================
// PaulRunConsole: Paul Denton's run to the player on Liberty Island's dock
// and MeetPaul's start (bugs.md AI.25). From wherever the run starts, on
// the island 1 s in: the player set on DL_StartGame's trigger
// (DataLinkTrigger0, off the dock) and left there, still; the DataLink
// plays and its end sends Paul running to the player (OrdersTrigger2,
// RunningTo). Every 0.1 s of the level's time from the DataLink's end:
// Paul's state, his place, velocity and acceleration, his distance
// from the player along the ground, his MoveTarget, and the conversation
// playing; each change of state logged as it comes. Until MeetPaul has
// played 4 s, or 60 s, then an exit. With Walk ([DXCapture.PaulRunConsole]
// Walk=True), once Paul is within 900 units the player walks toward him
// each tick at the player's GroundSpeed (MoveSmooth, colliding as a walk
// does), as a player meets him on the dock, until the conversation starts.
// Logged with "DXPAUL:". Run in both engines.
//=============================================================================
class PaulRunConsole extends Console;

var config bool Walk;

var float MapTime;
var float LogTime;
var float EndTime;
var float ConTime;
var string CurrentMap;
var int Phase;
var PaulDenton Paul;
var name LastState;
var string LastCon;
var rotator StartRot;

function Say(string S)
{
	Log("DXPAUL: " $ S);
}

function string MapOf(PlayerPawn P)
{
	local string U;
	local int i;

	U = P.Level.GetLocalURL();
	i = InStr(U, "/");
	while (i >= 0)
	{
		U = Mid(U, i + 1);
		i = InStr(U, "/");
	}
	i = InStr(U, ".");
	if (i >= 0)
		U = Left(U, i);
	i = InStr(U, "?");
	if (i >= 0)
		U = Left(U, i);
	return U;
}

function string V(vector X)
{
	return int(X.X) $ "," $ int(X.Y) $ "," $ int(X.Z);
}

function string ConName(DeusExPlayer P)
{
	if (P.conPlay != None && P.conPlay.con != None)
		return string(P.conPlay.con.conName);
	return "None";
}

function Line(DeusExPlayer P, string Why)
{
	local vector D;
	local string T;

	D = Paul.Location - P.Location;
	D.Z = 0;
	T = "None";
	if (Paul.MoveTarget != None)
		T = string(Paul.MoveTarget.Name);
	Say(Why $ " t " $ P.Level.TimeSeconds $ " state " $ Paul.GetStateName()
		$ " at " $ V(Paul.Location) $ " vel " $ V(Paul.Velocity) $ " acc " $ V(Paul.Acceleration)
		$ " dist " $ int(VSize(D)) $ " target " $ T $ " con " $ ConName(P)
		$ " player " $ V(P.Location) $ " " $ P.GetStateName());
}

// The player a step toward Paul along the ground, once he is near.
function WalkTo(DeusExPlayer P, float Delta)
{
	local vector D;

	D = Paul.Location - P.Location;
	D.Z = 0;
	if (VSize(D) > 900 || VSize(D) < 40)
		return;
	P.MoveSmooth(Normal(D) * P.GroundSpeed * Delta);
}

event Tick(float Delta)
{
	local DeusExPlayer P;
	local DataLinkTrigger T;
	local string C;

	Super.Tick(Delta);
	if (Viewport == None || DeusExPlayer(Viewport.Actor) == None)
		return;
	P = DeusExPlayer(Viewport.Actor);
	if (MapOf(P) != CurrentMap)
	{
		CurrentMap = MapOf(P);
		MapTime = 0;
		Say("now in " $ CurrentMap);
	}
	MapTime += Delta;
	P.ReducedDamageType = 'All';

	if (Phase == 0)
	{
		if (!(CurrentMap ~= "01_NYC_UNATCOIsland"))
		{
			if (MapTime > 3.0)
			{
				Say("opening 01_NYC_UNATCOIsland");
				P.ConsoleCommand("open 01_NYC_UNATCOIsland");
				Phase = -1;
			}
			return;
		}
		Phase = 1;
	}
	if (Phase == -1)
	{
		if (CurrentMap ~= "01_NYC_UNATCOIsland")
			Phase = 1;
		return;
	}

	if (Phase == 1 && MapTime > 1.0)
	{
		foreach P.AllActors(class'PaulDenton', Paul)
			break;
		if (Paul == None)
		{
			Say("no PaulDenton, exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
			return;
		}
		StartRot = P.ViewRotation;
		foreach P.AllActors(class'DataLinkTrigger', T)
		{
			if (T.datalinkTag == 'DL_StartGame')
			{
				P.SetLocation(T.Location);
				Say("player on " $ T.Name $ " at " $ V(P.Location));
			}
		}
		Line(P, "start");
		LastState = Paul.GetStateName();
		Phase = 2;
	}
	else if (Phase == 2)
	{
		if (Paul.GetStateName() != LastState)
		{
			Line(P, "state");
			LastState = Paul.GetStateName();
		}
		if (P.dataLinkPlay != None && P.dataLinkPlay.bEndTransmission)
		{
			Line(P, "datalink ended");
			LogTime = 0;
			EndTime = 0;
			Phase = 3;
		}
		else if (MapTime > 60.0)
		{
			Say("no END TRANSMISSION in 60 s, exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
		}
	}
	else if (Phase == 3)
	{
		LogTime += Delta;
		EndTime += Delta;
		C = ConName(P);
		if (Walk && C == "None")
			WalkTo(P, Delta);
		if (Paul.GetStateName() != LastState || C != LastCon)
		{
			Line(P, "change");
			LastState = Paul.GetStateName();
			LastCon = C;
		}
		else if (LogTime >= 0.1)
		{
			Line(P, "tick");
			LogTime = 0;
		}
		if (C == "MeetPaul")
			ConTime += Delta;
		if (ConTime > 4.0 || EndTime > 60.0)
		{
			Line(P, "end");
			Say("done, exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
		}
	}
}
