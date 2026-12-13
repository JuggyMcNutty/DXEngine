//=============================================================================
// NavMPConsole: the game's multiplayer screens under DXController's pad --
// bugs.md ENG.73's six, each opened as its nav attaches, walked with the
// pad's D-pad and buttons through the root's VirtualKeyPressed (the path
// DXController's pad handling takes), the root's top window, DXController's
// activeNav and the engine's focus logged at each stop, a shot with each.
// The package names none of DXController's classes, reading activeNav by
// name; the screens' own state (the Join browser's list and address field,
// Player Setup's name) by the stock classes' variables. Run with
// DXController's packages first in the paths (DXCAP_PATHS) and its root
// window (DXCAP_INI), bNavDebugLog on for the nav's own region and index
// lines. The screens, in order: MenuMPMain (its buttons walked, no A --
// the screens behind it are opened directly), the Join Internet and LAN
// browsers (the column walked, left into the server list where it has
// rows, the address field's keyboard opened with Y and closed with B,
// Refresh with X; no A on a row, which would join), the Host screens (the
// choices walked and one cycled; up from the first choice into the action
// bar, which should land on Start Game, BEGINHOST, wherever the bar puts it
// -- and no A there, which would begin the hosting), and Player Setup (the
// name field's keyboard with A, the choices walked in the screen's visual
// order, the class cycled, back up to the field). Logged with "DXNAVMP:", then an exit.
//=============================================================================
class NavMPConsole extends Console;

var float RunTime;
var int Phase;

function Say(string S)
{
	Log("DXNAVMP: " $ S);
}

function Probe(DeusExPlayer P, string Label)
{
	local DeusExRootWindow Root;
	local Window Top;
	local MenuScreenJoinGame J;
	local MenuScreenPlayerSetup S;
	local int Rows;
	local string Address, PlayerName;
	local bool bJoin;

	Root = DeusExRootWindow(P.rootWindow);
	Top = Root.GetTopWindow();
	if (Top == None)
	{
		Say(Label $ ": top None");
		return;
	}
	Say(Label $ ": top " $ Top $ " (" $ Top.Class.Name $ ") focus " $ Root.GetFocusWindow()
		$ " activeNav " $ Root.GetPropertyText("activeNav"));

	J = MenuScreenJoinGame(Top);
	if (J != None)
	{
		Rows = -1;
		if (J.ServerList != None)
			Rows = J.ServerList.GetNumRows();
		Address = "?";
		if (J.IPWindow != None)
			Address = J.IPWindow.GetText();
		bJoin = J.JoinButton != None && J.JoinButton.IsSensitive();
		Say(Label $ ": join rows " $ Rows $ " address '" $ Address $ "' join sensitive " $ bJoin);
	}
	S = MenuScreenPlayerSetup(Top);
	if (S != None)
	{
		PlayerName = "?";
		if (S.PlayerNameEditor != None)
			PlayerName = S.PlayerNameEditor.GetText();
		Say(Label $ ": name '" $ PlayerName $ "'");
	}
}

event Tick(float Delta)
{
	local DeusExPlayer P;
	local DeusExRootWindow Root;

	Super.Tick(Delta);
	if (Viewport == None || DeusExPlayer(Viewport.Actor) == None)
		return;
	P = DeusExPlayer(Viewport.Actor);
	Root = DeusExRootWindow(P.rootWindow);
	RunTime += Delta;

	// 0: the main menu's Multiplayer screen, opened as a player's button
	//    would; its buttons walked (MenuMainNavController), no A pressed.
	if (Phase == 0 && RunTime > 3.0)
	{
		P.ShowMainMenu();
		Root.InvokeMenuScreen(class'MenuMPMain');
		Phase = 1;
	}
	// 1-3: MenuMPMain's buttons, down and back up.
	else if (Phase == 1 && RunTime > 4.0)
	{
		Probe(P, "mpmain");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);        // D-pad down
		Phase = 2;
	}
	else if (Phase == 2 && RunTime > 5.0)
	{
		Probe(P, "mpmain down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovUp, false);        // D-pad up, back
		Phase = 3;
	}
	else if (Phase == 3 && RunTime > 6.0)
	{
		Probe(P, "mpmain up");
		P.ConsoleCommand("shot");
		Root.PopWindow();
		Root.InvokeMenuScreen(class'MenuScreenJoinInternet');
		Phase = 4;
	}
	// 4-11: Join Internet. The column (Host, Join, Refresh, the address
	//    field, the three filters) walked down, the list when it has rows
	//    stepped with the D-pad's right, the field's keyboard with Y and
	//    B, Refresh with X.
	else if (Phase == 4 && RunTime > 7.0)
	{
		Probe(P, "joininternet");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 5;
	}
	else if (Phase == 5 && RunTime > 8.0)
	{
		Probe(P, "join down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 6;
	}
	else if (Phase == 6 && RunTime > 9.0)
	{
		Probe(P, "join down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovLeft, false);        // D-pad left: the list, when it has rows
		Phase = 7;
	}
	else if (Phase == 7 && RunTime > 10.0)
	{
		Probe(P, "join left");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 8;
	}
	else if (Phase == 8 && RunTime > 11.0)
	{
		Probe(P, "join list down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_Joy4, false);        // Y: the address field's keyboard
		Phase = 9;
	}
	else if (Phase == 9 && RunTime > 12.0)
	{
		Probe(P, "join kbd");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_Joy2, false);        // B: the keyboard closes
		Phase = 10;
	}
	else if (Phase == 10 && RunTime > 13.0)
	{
		Probe(P, "join kbd closed");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_Joy3, false);        // X: Refresh
		Phase = 11;
	}
	else if (Phase == 11 && RunTime > 14.0)
	{
		Probe(P, "join refresh");
		P.ConsoleCommand("shot");
		Root.PopWindow();
		Root.InvokeMenuScreen(class'MenuScreenJoinLan');
		Phase = 12;
	}
	// 12-16: Join LAN, the browser's other half, walked in short.
	else if (Phase == 12 && RunTime > 15.0)
	{
		Probe(P, "joinlan");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 13;
	}
	else if (Phase == 13 && RunTime > 16.0)
	{
		Probe(P, "joinlan down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovLeft, false);        // no rows: stays in the column
		Phase = 14;
	}
	else if (Phase == 14 && RunTime > 17.0)
	{
		Probe(P, "joinlan left");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_Joy4, false);        // Y: the keyboard
		Phase = 15;
	}
	else if (Phase == 15 && RunTime > 18.0)
	{
		Probe(P, "joinlan kbd");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_Joy2, false);        // B
		Phase = 16;
	}
	else if (Phase == 16 && RunTime > 19.0)
	{
		Probe(P, "joinlan kbd closed");
		P.ConsoleCommand("shot");
		Root.PopWindow();
		Root.InvokeMenuScreen(class'MenuScreenHostNet');
		Phase = 17;
	}
	// 17-24: Host Internet. The choices walked, one cycled with the
	//    D-pad's right, then down into the action bar -- and no further:
	//    A there begins the hosting.
	else if (Phase == 17 && RunTime > 20.0)
	{
		Probe(P, "hostnet");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 18;
	}
	else if (Phase == 18 && RunTime > 21.0)
	{
		Probe(P, "host down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 19;
	}
	else if (Phase == 19 && RunTime > 22.0)
	{
		Probe(P, "host down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovRight, false);        // D-pad right: cycle the focused choice
		Phase = 20;
	}
	else if (Phase == 20 && RunTime > 23.0)
	{
		Probe(P, "host cycled");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 21;
	}
	else if (Phase == 21 && RunTime > 24.0)
	{
		Probe(P, "host down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 22;
	}
	else if (Phase == 22 && RunTime > 25.0)
	{
		Probe(P, "host down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 23;
	}
	else if (Phase == 23 && RunTime > 26.0)
	{
		Probe(P, "host down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 24;
	}
	else if (Phase == 24 && RunTime > 27.0)
	{
		Probe(P, "host down");
		P.ConsoleCommand("shot");
		Root.PopWindow();
		Root.InvokeMenuScreen(class'MenuScreenHostLan');
		Phase = 25;
	}
	// 25-26: Host LAN, in short.
	else if (Phase == 25 && RunTime > 28.0)
	{
		Probe(P, "hostlan");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovUp, false);        // up from the first choice: the action bar, at BEGINHOST
		Phase = 26;
	}
	else if (Phase == 26 && RunTime > 29.0)
	{
		Probe(P, "hostlan bar");
		P.ConsoleCommand("shot");
		Root.PopWindow();
		Root.InvokeMenuScreen(class'MenuScreenPlayerSetup');
		Phase = 27;
	}
	// 27-35: Player Setup. The name field first (A opens its keyboard,
	//    B closes it), then the choices down, the class cycled, and up
	//    again to the field.
	else if (Phase == 27 && RunTime > 30.0)
	{
		Probe(P, "playersetup");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_Joy1, false);        // A: the name field's keyboard
		Phase = 28;
	}
	else if (Phase == 28 && RunTime > 31.0)
	{
		Probe(P, "ps kbd");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_Joy2, false);        // B
		Phase = 29;
	}
	else if (Phase == 29 && RunTime > 32.0)
	{
		Probe(P, "ps kbd closed");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);        // D-pad down: the first choice
		Phase = 30;
	}
	else if (Phase == 30 && RunTime > 33.0)
	{
		Probe(P, "ps down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 31;
	}
	else if (Phase == 31 && RunTime > 34.0)
	{
		Probe(P, "ps down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovDown, false);
		Phase = 32;
	}
	else if (Phase == 32 && RunTime > 35.0)
	{
		Probe(P, "ps down");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovRight, false);        // D-pad right: cycle the class
		Phase = 33;
	}
	else if (Phase == 33 && RunTime > 36.0)
	{
		Probe(P, "ps cycled");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovUp, false);        // D-pad up, back toward the field
		Phase = 34;
	}
	else if (Phase == 34 && RunTime > 37.0)
	{
		Probe(P, "ps up");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovUp, false);
		Phase = 35;
	}
	else if (Phase == 35 && RunTime > 38.0)
	{
		Probe(P, "ps up");
		P.ConsoleCommand("shot");
		Root.VirtualKeyPressed(IK_JoyPovUp, false);        // up from the first choice: the name field
		Phase = 36;
	}
	else if (Phase == 36 && RunTime > 39.0)
	{
		Probe(P, "ps up to name");
		P.ConsoleCommand("shot");
		Say("done, exiting");
		P.ConsoleCommand("exit");
		Phase = 99;
	}
}
