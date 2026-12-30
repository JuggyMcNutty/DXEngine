//=============================================================================
// PlaceConsole: what a player's place sets off, in both engines
// (docs/DEVELOPMENT.md, scripted runs). On TargetMap, 3 s in, the player is
// set at each place of Places in turn ("x,y,z;x,y,z"), 1 s apart; how many
// actors of ClassName are left, those touching the player, his radius and
// place are logged with "DXPLACE:" in front, before and after each, falling
// from it with Fall. With Spawned a pawn of the player's class is spawned at each place instead.
//=============================================================================
class PlaceConsole extends Console;

var config string TargetMap, Places, ClassName;
var config bool Spawned, Fall;
var float RunTime, NextTime;
var int Phase;

function string Part(out string S, string By)
{
	local int I;
	local string W;

	I = InStr(S, By);
	if (I < 0)
	{
		W = S;
		S = "";
		return W;
	}
	W = Left(S, I);
	S = Mid(S, I + 1);
	return W;
}

function Report(PlayerPawn P, string When)
{
	local class<Actor> C;
	local Actor A;
	local int N;
	local string Names;

	C = class<Actor>(DynamicLoadObject(ClassName, class'Class'));
	foreach P.AllActors(class'Actor', A)
		if (ClassIsChildOf(A.Class, C))
			N++;
	foreach P.TouchingActors(class'Actor', A)
		Names = Names $ " " $ A.Name;
	Log("DXPLACE: " $ When $ ": " $ N $ " left; at " $ P.Location $ ", radius " $ P.CollisionRadius $ ", touching" $ Names);
}

event Tick(float Delta)
{
	local PlayerPawn P;
	local Pawn Other;
	local string S;
	local vector V;
	local bool bSet;

	Super.Tick(Delta);
	if (Phase == 99 || Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	RunTime += FMin(Delta, 0.1);
	if (!(string(P.Level.Outer.Name) ~= TargetMap))
	{
		if (Phase == 0 && RunTime > 3)
		{
			Phase = 1;
			P.ConsoleCommand("open " $ TargetMap);
		}
		NextTime = RunTime + 3;
		return;
	}
	if (RunTime < NextTime)
		return;
	NextTime = RunTime + 1;
	Report(P, "now");
	if (Places == "")
	{
		Log("DXPLACE: done, exiting");
		P.ConsoleCommand("exit");
		Phase = 99;
		return;
	}
	S = Part(Places, ";");
	V.X = float(Part(S, ","));
	V.Y = float(Part(S, ","));
	V.Z = float(S);
	if (Spawned)
	{
		Other = P.Spawn(P.Class, , , V);
		Report(P, "spawned " $ Other $ " at " $ V);
		if (Other != None)
			Other.Destroy();
		return;
	}
	bSet = P.SetLocation(V);
	if (Fall)
		P.SetPhysics(PHYS_Falling);
	Report(P, "set at " $ V $ " " $ bSet);
}
