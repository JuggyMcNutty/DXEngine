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

// A session as the owner played it (bugs.md ENG.69): the island toured
// for Stay seconds, a quick save, the quick load, toured again, then
// UNATCO HQ opened and held for HQStay seconds, the memory over it all
var config bool Session;
var config float HQStay;
var int SessionStep;
var float SessionTime;

var LevelInfo LastLevel;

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

function SessionTick(PlayerPawn P, float Delta)
{
	local SaveHelper S;

	SessionTime += Delta;
	if (SessionStep == 0 && StepTime > 1.0)
	{
		Log("DXPLAYMEM: session: the quick save");
		S = P.Spawn(class'SaveHelper', P);
		S.Slot = -1;
		S.Description = DeusExPlayer(P).QuickSaveGameTitle;
		SessionStep = 1;
		StepTime = 0;
	}
	else if (SessionStep == 1 && StepTime > 6.0)
	{
		Log("DXPLAYMEM: session: LoadGame -1");
		SessionStep = 2;
		StepTime = 0;
		P.ConsoleCommand("LoadGame -1");
	}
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
	// A load of the same map is a new level: its clock started again
	if (MapOf(P) != CurrentMap || P.Level != LastLevel)
	{
		LastLevel = P.Level;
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

	if (Phase == 3)
	{
		SessionTick(P, Delta);
		// The load gives the island again from its start
		if (SessionStep == 2 && CurrentMap ~= "01_NYC_UNATCOIsland" && MapTime > 3.0 && MapTime < 6.0)
		{
			Log("DXPLAYMEM: session: loaded, touring again");
			SessionStep = 3;
			Next = None;
			Visited = 0;
			Steps = 0;
			Phase = 2;
		}
		return;
	}
	if (Phase == 4)
	{
		if (CurrentMap ~= "01_NYC_UNATCOHQ" && MapTime > HQStay)
		{
			Log("DXPLAYMEM: session: HQ held " $ MapTime $ " s, exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
		}
		return;
	}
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
				Log("DXPLAYMEM: toured " $ Visited $ " nodes, done at " $ MapTime);
				if (Session && SessionStep >= 3)
				{
					Log("DXPLAYMEM: session: opening 01_NYC_UNATCOHQ");
					P.ConsoleCommand("open 01_NYC_UNATCOHQ");
					Phase = 4;
					return;
				}
				if (Session)
				{
					Phase = 3;
					StepTime = 0;
					return;
				}
				Log("DXPLAYMEM: exiting");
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
	HQStay=240.0
}
