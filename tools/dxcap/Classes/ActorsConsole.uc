//=============================================================================
// ActorsConsole: a class's actors in the level, in both engines
// (docs/DEVELOPMENT.md, scripted runs): for a class of a mod's own, which no
// console here can name at compile time. On the TargetMap, when one is
// named, the menu's map left for it 3 s in, or by Via's URL (?loadgame=9)
// from the menu's map; then, from First s of the level
// (5 by default), Counts times (4) Every s (1), how many actors there are of
// each class in ClassNames ("Package.Class,...") or a child of
// it, and of the first Shown of them (3) the values of Props ("Name,..."),
// the place, the velocity and the state, all with "DXACTORS:" in front. Then
// an exit.
//=============================================================================
class ActorsConsole extends Console;

var config string TargetMap;
var config string Via;
var config string ClassNames;
var config string Props;
var config float First;
var config float Every;
var config int Counts;
var config int Shown;

var int Phase, Done;
var float RunTime, MapTime, MapStart, NextCount;
var bool bStarted;

function string TakeWord(out string List)
{
	local int I;
	local string W;

	I = InStr(List, ",");
	if (I < 0)
	{
		W = List;
		List = "";
	}
	else
	{
		W = Left(List, I);
		List = Mid(List, I + 1);
	}
	return W;
}

function Report(PlayerPawn P)
{
	local string Names, Left, Line, Prop, ClassName;
	local class<Actor> C;
	local Actor A;
	local int N;

	Names = ClassNames;
	while (Names != "")
	{
		ClassName = TakeWord(Names);
		C = class<Actor>(DynamicLoadObject(ClassName, class'Class'));
		if (C == None)
		{
			Log("DXACTORS: no class " $ ClassName);
			continue;
		}
		N = 0;
		foreach P.AllActors(class'Actor', A)
		{
			if (!ClassIsChildOf(A.Class, C))
				continue;
			N++;
			if (N > Shown)
				continue;
			Line = "";
			Left = Props;
			while (Left != "")
			{
				Prop = TakeWord(Left);
				Line = Line $ ", " $ Prop $ " " $ A.GetPropertyText(Prop);
			}
			Log("DXACTORS: " $ A.Name $ " at " $ A.Location $ ", velocity " $ A.Velocity $ ", physics " $ A.Physics
				$ ", state " $ A.GetStateName() $ ", zone " $ A.Region.Zone.Name $ Line);
		}
		Log("DXACTORS: " $ N $ " of " $ ClassName $ " at " $ P.Level.TimeSeconds);
	}
}

event Tick(float Delta)
{
	local PlayerPawn P;

	Super.Tick(Delta);
	if (Phase == 99 || Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	RunTime += Delta;
	if (First == 0)
		First = 5;
	if (Every == 0)
		Every = 1;
	if (Counts == 0)
		Counts = 4;
	if (Shown == 0)
		Shown = 3;

	if (Via != "" && Phase == 0)
	{
		// a URL opened from the map the run starts on
		if (RunTime > 3.0)
		{
			Phase = 1;
			P.ConsoleCommand("open " $ Via);
		}
		return;
	}
	if (Via != "" && Phase == 1)
	{
		if (P.Level.Outer.Name == 'DX')
			return;
		Phase = 2;
	}
	if (TargetMap != "" && !(string(P.Level.Outer.Name) ~= TargetMap))
	{
		if (Phase == 0 && RunTime > 3.0)
		{
			Phase = 1;
			P.ConsoleCommand("open " $ TargetMap);
		}
		return;
	}
	// the first frame of a slow map carries its loading in Delta
	if (P.Level.TimeSeconds == MapTime)
		return;
	if (NextCount == 0 && !bStarted)
	{
		bStarted = True;
		MapStart = P.Level.TimeSeconds;
	}
	MapTime = P.Level.TimeSeconds;
	if (NextCount == 0)
		NextCount = First;
	if (MapTime - MapStart < NextCount)
		return;
	if (Done >= Counts)
	{
		Log("DXACTORS: done, exiting");
		P.ConsoleCommand("exit");
		Phase = 99;
		return;
	}
	Report(P);
	Done++;
	NextCount += Every;
}
