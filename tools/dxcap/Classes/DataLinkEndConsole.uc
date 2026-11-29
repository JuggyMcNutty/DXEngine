//=============================================================================
// DataLinkEndConsole: an InfoLink ended a second time, and the statue's
// augmentation canister picked up (bugs.md DX.11, DX.12), the game's own
// paths. On Liberty Island, from wherever the run starts: 1 s in, as the
// map's DL_StartGame plays, the player set by AugmentationCannister0 at the
// statue's top and the canister frobbed as the player frobs it, whether it
// reached the inventory logged, then the player set on DL_StartGame's
// trigger (DataLinkTrigger0, off the dock), which plays it.
// The DataLink's state logged as it changes (its conversation, its current
// event, bStartTransmission, bEndTransmission); in its END TRANSMISSION
// blink -- the DataLink ended, its conversation None -- the player set by
// Paul Denton and MeetPaul started by name, a third-person conversation,
// which aborts the DataLink playing (DeusExPlayer.StartConversation,
// DataLinkPlay.AbortAndSaveHistory). 3 s on, the DataLink's state and the
// conversation's logged, and an exit. The script's warnings are each
// engine's log's own. Logged with "DXDLEND:". Run in both engines.
//=============================================================================
class DataLinkEndConsole extends Console;

var float MapTime;
var float StepTime;
var string CurrentMap;
var int Phase;
var vector Start;
var rotator StartRot;
var string LastState;

function Say(string S)
{
	Log("DXDLEND: " $ S);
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

// The DataLink's state in one line, "none" with no DataLinkPlay.
function string DLState(DeusExPlayer P)
{
	local DataLinkPlay D;
	local string S;

	D = P.dataLinkPlay;
	if (D == None)
		return "none";
	S = "con " $ D.con $ " event " $ D.currentEvent $ " state " $ D.GetStateName();
	S = S $ " start " $ D.bStartTransmission $ " end " $ D.bEndTransmission;
	S = S $ " window " $ (D.datalink != None);
	return S;
}

// A place 90 units from Other, the player turned to it, as SkipConsole's.
function bool StandBy(PlayerPawn P, Actor Other)
{
	local int i, j;
	local vector Dir, Cand;

	for (j = 0; j < 3; j++)
	{
		for (i = 0; i < 16; i++)
		{
			Dir.X = cos(i * 0.392699);
			Dir.Y = sin(i * 0.392699);
			Dir.Z = 0.15;
			Dir = Normal(Dir);
			Cand = Other.Location + Dir * 90 * (1.0 - 0.3 * j);
			if (!P.FastTrace(Other.Location, Cand) || !P.FastTrace(Cand + Dir * 40, Cand))
				continue;
			P.SetLocation(Cand);
			P.SetRotation(rotator(Other.Location - Cand));
			P.ViewRotation = rotator(Other.Location - Cand);
			return true;
		}
	}
	return false;
}

function Canister(DeusExPlayer P)
{
	local AugmentationCannister Can, Found;

	foreach P.AllActors(class'AugmentationCannister', Can)
	{
		if (Can.Name == 'AugmentationCannister0')
			Found = Can;
	}
	if (Found == None)
	{
		Say("no AugmentationCannister0");
		return;
	}
	if (!StandBy(P, Found))
	{
		Say("nowhere to stand by " $ Found.Name);
		return;
	}
	Say("frobbing " $ Found.Name $ " in state " $ Found.GetStateName());
	Found.Frob(P, None);
	Can = AugmentationCannister(P.FindInventoryType(class'AugmentationCannister'));
	Say("after the frob: in the inventory " $ (Can != None) $ ", the same actor " $ (Can == Found) $ ", its owner " $ Found.Owner $ ", its state " $ Found.GetStateName());
}

// The player put on the trigger that plays DL_StartGame.
function StartTrigger(DeusExPlayer P)
{
	local DataLinkTrigger T;

	foreach P.AllActors(class'DataLinkTrigger', T)
	{
		if (T.datalinkTag == 'DL_StartGame')
		{
			P.SetLocation(T.Location);
			P.ViewRotation = StartRot;
			Say("on " $ T.Name $ " at " $ P.Location);
			return;
		}
	}
	Say("no trigger for DL_StartGame");
}

function bool StartMeetPaul(DeusExPlayer P)
{
	local PaulDenton Paul;
	local ConListItem Item;

	foreach P.AllActors(class'PaulDenton', Paul)
		break;
	if (Paul == None)
	{
		Say("no PaulDenton");
		return false;
	}
	for (Item = ConListItem(Paul.ConListItems); Item != None; Item = Item.next)
	{
		if (Item.con != None && Item.con.conName == 'MeetPaul')
			Say("MeetPaul first-person " $ Item.con.bFirstPerson);
	}
	if (!StandBy(P, Paul))
	{
		Say("nowhere to stand by " $ Paul.Name);
		return false;
	}
	Say("starting MeetPaul with " $ Paul.Name $ " in state " $ Paul.GetStateName());
	return P.StartConversationByName('MeetPaul', Paul, False, False);
}

event Tick(float Delta)
{
	local DeusExPlayer P;
	local string S;

	Super.Tick(Delta);
	if (Viewport == None || DeusExPlayer(Viewport.Actor) == None)
		return;
	P = DeusExPlayer(Viewport.Actor);
	if (MapOf(P) != CurrentMap)
	{
		CurrentMap = MapOf(P);
		MapTime = 0;
		StepTime = 0;
		Say("now in " $ CurrentMap);
	}
	MapTime += Delta;
	StepTime += Delta;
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

	if (Phase >= 1 && Phase < 9)
	{
		S = DLState(P);
		if (S != LastState)
		{
			Say("at " $ MapTime $ " datalink: " $ S);
			LastState = S;
		}
	}

	if (Phase == 1)
	{
		Start = P.Location;
		StartRot = P.ViewRotation;
		Phase = 2;
	}
	else if (Phase == 2 && MapTime > 1.0)
	{
		Canister(P);
		StartTrigger(P);
		StepTime = 0;
		Phase = 3;
	}
	else if (Phase == 3)
	{
		if (P.dataLinkPlay != None && P.dataLinkPlay.bEndTransmission)
		{
			Say("END TRANSMISSION at " $ MapTime);
			if (StartMeetPaul(P))
				Say("MeetPaul started, conPlay " $ P.conPlay $ ", datalink: " $ DLState(P));
			else
				Say("MeetPaul did not start, datalink: " $ DLState(P));
			StepTime = 0;
			Phase = 4;
		}
		else if (StepTime > 60.0)
		{
			Say("no END TRANSMISSION in 60 s, exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
		}
	}
	else if (Phase == 4 && StepTime > 3.0)
	{
		S = "None";
		if (P.conPlay != None && P.conPlay.con != None)
			S = string(P.conPlay.con.conName);
		Say("3 s on: conversation " $ S $ ", player state " $ P.GetStateName() $ ", datalink: " $ DLState(P));
		Say("DL_StartGame_Played " $ P.flagBase.GetBool('DL_StartGame_Played') $ ", MeetPaul_Played " $ P.flagBase.GetBool('MeetPaul_Played'));
		Say("done, exiting");
		P.ConsoleCommand("exit");
		Phase = 9;
	}
}
