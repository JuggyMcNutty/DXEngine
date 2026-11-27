//=============================================================================
// PlayMemConsole: a new game as the menus make it -- ShowIntro(True) from the
// menu map to 00_Intro, PostIntro to Liberty Island -- then the island
// played on its own for Stay seconds, its opening InfoLink and Paul's lines
// with it, the player walked forward a few seconds at a time and turned, so
// that the level's conversations, barks and AI go on as in a play: the
// memory a new game holds through its first minutes (WatchIntro: the
// intro played to its end) (bugs.md ENG.62), the
// engine's own MEMLOG lines beside it. Then an exit. Logged with "DXPLAYMEM:".
//=============================================================================
class PlayMemConsole extends Console;

var config float Stay;
// The intro played to its own end, as a player who watches it, not left 3 s in
var config bool WatchIntro;
// The island toured: the player set at every Every-th path node in turn, a
// node each TourStep seconds, turned a quarter at each, so that the whole
// level's textures, meshes, light maps and sounds come in as they would to
// a player who explores it
var config bool Tour;
var config int Every;
var config float TourStep;

// Each Shots-th node shot, the HUD hidden: two builds' tours compared
var config int Shots;

var NavigationPoint Next;
var int Visited;
var bool bShotDue;

var float MapTime;
var float StepTime;
var int Phase;
var int Steps;
var string CurrentMap;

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

event Tick(float Delta)
{
	local PlayerPawn P;
	local DeusExPlayer DXP;

	Super.Tick(Delta);
	if (Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	DXP = DeusExPlayer(P);
	if (MapOf(P) != CurrentMap)
	{
		CurrentMap = MapOf(P);
		MapTime = 0;
		StepTime = 0;
		Log("DXPLAYMEM: map " $ CurrentMap);
	}
	MapTime += Delta;
	StepTime += Delta;
	P.ReducedDamageType = 'All';
	if (DXP == None)
		return;

	if (Phase == 0 && MapTime > 3.0)
	{
		Log("DXPLAYMEM: ShowIntro(True)");
		DXP.ShowIntro(True);
		Phase = 1;
	}
	else if (Phase == 1 && CurrentMap ~= "00_Intro" && WatchIntro)
		Phase = 2;
	else if (Phase == 1 && CurrentMap ~= "00_Intro" && MapTime > 3.0)
	{
		Log("DXPLAYMEM: PostIntro, start map " $ DXP.strStartMap);
		DXP.PostIntro();
		Phase = 2;
	}
	else if (Phase == 2 && CurrentMap ~= "01_NYC_UNATCOIsland" && Tour && MapTime > 20.0)
	{
		if (bShotDue && StepTime > TourStep * 0.7)
		{
			bShotDue = false;
			if (DeusExRootWindow(DXP.rootWindow) != None)
				DeusExRootWindow(DXP.rootWindow).ShowHud(False);
			P.ConsoleCommand("shot");
			Log("DXPLAYMEM: shot at node " $ Visited);
		}
		if (StepTime > TourStep)
		{
			StepTime = 0;
			if (Next == None && Visited == 0)
				Next = P.Level.NavigationPointList;
			while (Next != None && (PathNode(Next) == None || ++Steps % Every != 0))
				Next = Next.nextNavigationPoint;
			if (Next == None || MapTime > Stay)
			{
				Log("DXPLAYMEM: toured " $ Visited $ " nodes, done at " $ MapTime $ ", exiting");
				P.ConsoleCommand("exit");
				Phase = 9;
				return;
			}
			P.SetLocation(Next.Location);
			P.ViewRotation.Yaw += 16384;
			P.SetRotation(P.ViewRotation);
			Visited++;
			Log("DXPLAYMEM: node " $ Visited $ " " $ Next.Name $ " at " $ MapTime $ " at " $ Next.Location);
			if (Shots > 0 && Visited % Shots == 0)
				bShotDue = true;
			Next = Next.nextNavigationPoint;
		}
	}
	else if (Phase == 2 && CurrentMap ~= "01_NYC_UNATCOIsland")
	{
		// Forward a few seconds, then a turn, again and again
		if (StepTime > 4.0)
		{
			StepTime = 0;
			Steps++;
			P.ViewRotation.Yaw += 9000;
			P.SetRotation(P.ViewRotation);
			Log("DXPLAYMEM: step " $ Steps $ " at " $ MapTime $ " at " $ P.Location);
		}
		P.Velocity = vector(P.Rotation) * 200;
		P.Velocity.Z = 0;
		if (MapTime > Stay)
		{
			Log("DXPLAYMEM: done at " $ MapTime $ ", exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
		}
	}
}

defaultproperties
{
	Stay=90.0
	Every=4
	TourStep=1.5
}
