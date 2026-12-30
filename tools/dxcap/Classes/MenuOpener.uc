//=============================================================================
// MenuOpener: WindowsConsole's helper: opens a menu, a screen or a window of
// the root's by its class's name, on the actors' tick, as a player's key
// does; the console's own tick runs inside a draw in the original, where
// RF.dll's root window asserts that no window is made.
//=============================================================================
class MenuOpener extends Info;

var string OpenClass;
var bool bClose;

function Tick(float Delta)
{
	local DeusExPlayer P;
	local DeusExRootWindow Root;
	local class<DeusExBaseWindow> W;

	P = DeusExPlayer(Owner);
	if (P == None)
		return;
	Root = DeusExRootWindow(P.rootWindow);
	if (Root == None)
		return;
	if (bClose)
	{
		Root.ClearWindowStack();
		bClose = False;
	}
	if (OpenClass != "")
	{
		W = class<DeusExBaseWindow>(DynamicLoadObject(OpenClass, class'Class'));
		if (ClassIsChildOf(W, class'MenuUIMenuWindow'))
			Root.InvokeMenu(W);
		else if (ClassIsChildOf(W, class'MenuUIScreenWindow'))
			Root.InvokeMenuScreen(W);
		else if (W != None)
			Root.InvokeUIScreen(W);
		else
			Log("DXWINDOWS: no window class " $ OpenClass);
		OpenClass = "";
	}
}

defaultproperties
{
	bAlwaysTick=True
}
