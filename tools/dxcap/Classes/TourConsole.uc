//=============================================================================
// TourConsole: a campaign's maps opened one after another, in both engines
// (docs/DEVELOPMENT.md, scripted runs). Each map of Maps, then More's, then
// Rest's ("01_NYC_UNATCOIsland,..."), a new game's way in; First s on its
// own clock (3 by default) its actors counted by class, logged with
// "DXTOUR:" in front, and a shot. Then an exit. The player takes no damage.
// The map open is known by NotifyLevelChange, and a map that hands over to
// another in that time is counted where it lands. With Travel the maps after
// the first are travelled to as a teleporter sends the player (SendPlayer),
// what he carries with him, Gives' items among it, listed at each: a round
// trip's levels come back from Current as they were left, the first with a
// crate left in it. IntFlags ("Rando_seed=5,...") are set on the first map,
// so what a mod keeps there, the Randomizer's seed, is one in both engines.
// Where names a class whose actors' places are logged at each map.
//=============================================================================
class TourConsole extends Console;

var config string Maps, More, Rest;
var config float First;
var config bool Travel;
var config string Gives, IntFlags, Where;

var int Phase, ShotCount, MarkShot, NumClasses;
var float MapTime, OpenTime;
var bool bMarking, bOpening;
var string Opened;
var class<Actor> Classes[1024];
var int Live[1024];

event NotifyLevelChange()
{
	Super.NotifyLevelChange();
	bOpening = false;
	MapTime = 0;
}

function string NextMap()
{
	local int I;
	local string W;

	if (Maps == "")
	{
		Maps = More;
		More = Rest;
		Rest = "";
	}
	I = InStr(Maps, ",");
	if (I < 0)
	{
		W = Maps;
		Maps = "";
	}
	else
	{
		W = Left(Maps, I);
		Maps = Mid(Maps, I + 1);
	}
	return W;
}

// none on a client
function string GameName(PlayerPawn P)
{
	if (P.Level.Game == None)
		return "None";
	return string(P.Level.Game.Class.Name);
}

// What the player carries, by class and count, and a crate for the way back
function Carried(PlayerPawn P)
{
	local Inventory Item;
	local Actor A;
	local string Line, W;
	local class<Inventory> C;
	local int I, N;

	if (Gives != "")
	{
		while (Gives != "")
		{
			I = InStr(Gives, ",");
			if (I < 0)
			{
				W = Gives;
				Gives = "";
			}
			else
			{
				W = Left(Gives, I);
				Gives = Mid(Gives, I + 1);
			}
			C = class<Inventory>(DynamicLoadObject(W, class'Class'));
			Item = P.Spawn(C);
			Item.Frob(P, None);
			if (DeusExPlayer(P) != None && Item != None && Item.Owner != P)
				Item.GiveTo(P);
		}
		A = P.Spawn(class'CrateUnbreakableSmall', None, 'TourMark', P.Location + 60 * vector(P.Rotation));
	}
	foreach P.AllActors(class'Actor', A, 'TourMark')
		N++;
	Log("DXTOUR: carried at " $ Opened $ ": health " $ P.Health $ ", energy " $ DeusExPlayer(P).Energy $ ", credits " $ DeusExPlayer(P).Credits
		$ ", skill points " $ DeusExPlayer(P).SkillPointsAvail $ ", crates of ours " $ N);
	for (Item = P.Inventory; Item != None; Item = Item.Inventory)
	{
		Line = Line $ " " $ Item.Class.Name;
		if (Ammo(Item) != None)
			Line = Line $ ":" $ Ammo(Item).AmmoAmount;
		if (Len(Line) > 300)
		{
			Log("DXTOUR: carries" $ Line);
			Line = "";
		}
	}
	Log("DXTOUR: carries" $ Line);
}

function SetIntFlags(DeusExPlayer P)
{
	local int I;
	local string W;

	while (IntFlags != "")
	{
		I = InStr(IntFlags, ",");
		if (I < 0)
		{
			W = IntFlags;
			IntFlags = "";
		}
		else
		{
			W = Left(IntFlags, I);
			IntFlags = Mid(IntFlags, I + 1);
		}
		I = InStr(W, "=");
		P.flagBase.SetInt(P.rootWindow.StringToName(Left(W, I)), int(Mid(W, I + 1)), true, 999);
		Log("DXTOUR: flag " $ Left(W, I) $ " is " $ P.flagBase.GetInt(P.rootWindow.StringToName(Left(W, I))));
	}
}

function Count(PlayerPawn P)
{
	local Actor A;
	local int I, N, OnLine;
	local string Line;

	for (I = 0; I < NumClasses; I++)
		Live[I] = 0;
	NumClasses = 0;
	foreach P.AllActors(class'Actor', A)
	{
		N++;
		for (I = 0; I < NumClasses; I++)
			if (Classes[I] == A.Class)
				break;
		if (I == NumClasses)
		{
			if (NumClasses == ArrayCount(Classes))
				continue;
			Classes[I] = A.Class;
			NumClasses++;
		}
		Live[I]++;
	}
	if (Where != "")
		foreach P.AllActors(class'Actor', A)
			if (A.IsA(DeusExPlayer(P).rootWindow.StringToName(Where)))
				Log("DXTOUR: where " $ A.Name $ " at " $ A.Location $ ", physics " $ A.Physics $ ", base " $ A.Base $ ", world " $ A.bCollideWorld $ ", its default " $ A.Class.Default.bCollideWorld);
	Log("DXTOUR: map " $ Opened $ " is " $ P.Level.Outer.Name $ ", " $ N $ " actors, player " $ P.Class.Name $ " at "
		$ P.Location $ ", state " $ P.GetStateName() $ ", game " $ GameName(P));
	for (I = 0; I < NumClasses; I++)
	{
		Line = Line $ " " $ Classes[I].Name $ "=" $ Live[I];
		Classes[I] = None;
		OnLine++;
		if (OnLine == 8 || I == NumClasses - 1)
		{
			Log("DXTOUR: " $ Opened $ Line);
			Line = "";
			OnLine = 0;
		}
	}
}

event Tick(float Delta)
{
	local PlayerPawn P;

	Super.Tick(Delta);
	if (Phase == 99 || Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	P.ReducedDamageType = 'All';
	if (First == 0)
		First = 3;
	if (bOpening)
	{
		OpenTime += FMin(Delta, 0.1);
		if (OpenTime < 20)
			return;
		Log("DXTOUR: map " $ Opened $ " did not open");
		bOpening = false;
		Phase = 2;
	}
	// a slow map's first frame carries its loading in Delta
	MapTime += FMin(Delta, 0.1);
	if (MapTime < First)
	{
		// the original's grabber's mark up before the shot
		if (Phase == 1 && MapTime > First - 0.4)
		{
			MarkShot = ShotCount;
			bMarking = true;
		}
		return;
	}
	if (Phase == 1)
	{
		Count(P);
		if (Travel)
			Carried(P);
		if (IntFlags != "" && DeusExPlayer(P) != None)
			SetIntFlags(DeusExPlayer(P));
		Log("DXCAP: shot " $ ShotCount);
		P.ConsoleCommand("shot");
		ShotCount++;
		bMarking = false;
	}
	Phase = 1;
	Opened = NextMap();
	if (Opened == "")
	{
		Log("DXTOUR: done, exiting");
		P.ConsoleCommand("exit");
		Phase = 99;
		return;
	}
	bOpening = true;
	OpenTime = 0;
	if (Travel && ShotCount > 0)
		P.Level.Game.SendPlayer(P, Opened);
	else
		P.ConsoleCommand("open " $ Opened);
}

// The mark for the original's screen grabber, as CaptureConsole's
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
		C.DrawColor.R = 0;
		if ((MarkShot & (1 << i)) != 0)
			C.DrawColor.R = 255;
		C.DrawColor.G = C.DrawColor.R;
		C.DrawColor.B = C.DrawColor.R;
		C.SetPos(12 + 12 * i, 0);
		C.DrawRect(Texture'Solid', 12, 12);
	}
}
