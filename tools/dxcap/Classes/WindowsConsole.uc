//=============================================================================
// WindowsConsole: a list of windows opened one after another and shot, in
// both engines (docs/DEVELOPMENT.md, scripted runs), a mod's own among them
// where its root window puts one of its own in a window's place. On the map
// the run starts in, or TargetMap where one is named, First s in (4 by
// default) each class of Windows ("DeusEx.MenuMain,..."), opened by a
// MenuOpener, shot 1.5 s later, its class and tree logged with "DXWINDOWS:"
// in front, then closed. Then an exit.
//=============================================================================
class WindowsConsole extends Console;

var config string TargetMap;
var config string Windows;
var config float First;

var int Phase, ShotCount, MarkShot;
var float RunTime, NextTime;
var bool bMarking;
var string Opened;
var MenuOpener Opener;

function string TakeWord()
{
	local int I;
	local string W;

	I = InStr(Windows, ",");
	if (I < 0)
	{
		W = Windows;
		Windows = "";
	}
	else
	{
		W = Left(Windows, I);
		Windows = Mid(Windows, I + 1);
	}
	return W;
}

function Dump(Window W, string Indent)
{
	local Window C;
	local string Text;

	if (MenuUIBorderButtonWindow(W) != None)
		Text = " '" $ MenuUIBorderButtonWindow(W).buttonText $ "'";
	else if (TextWindow(W) != None)
		Text = " '" $ Left(TextWindow(W).GetText(), 60) $ "'";
	Log("DXWINDOWS: " $ Indent $ W.Class.Name $ " " $ W.x $ "," $ W.y $ " " $ W.width $ "x" $ W.height $ Text);
	if (Len(Indent) >= 8)
		return;
	for (C = W.GetTopChild(); C != None; C = C.GetLowerSibling())
		Dump(C, Indent $ "  ");
}

event Tick(float Delta)
{
	local PlayerPawn P;
	local DeusExRootWindow Root;
	local Window Top;

	Super.Tick(Delta);
	if (Phase == 99 || Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	RunTime += Delta;
	if (First == 0)
		First = 4;
	if (TargetMap != "" && !(string(P.Level.Outer.Name) ~= TargetMap))
	{
		if (Phase == 0 && RunTime > 3.0)
		{
			Phase = 1;
			P.ConsoleCommand("open " $ TargetMap);
		}
		return;
	}
	if (Phase < 2)
	{
		Phase = 2;
		NextTime = RunTime + First;
		return;
	}
	if (RunTime < NextTime)
	{
		// the original's grabber's mark up before the shot
		if (Phase == 3 && RunTime > NextTime - 0.4)
		{
			MarkShot = ShotCount;
			bMarking = true;
		}
		return;
	}
	Root = DeusExRootWindow(DeusExPlayer(P).rootWindow);
	if (Phase == 2)
	{
		Opened = TakeWord();
		if (Opened == "")
		{
			Log("DXWINDOWS: done, exiting");
			P.ConsoleCommand("exit");
			Phase = 99;
			return;
		}
		if (Opener == None || Opener.bDeleteMe)
			Opener = P.Spawn(class'MenuOpener', P);
		Opener.OpenClass = Opened;
		Phase = 3;
		NextTime = RunTime + 1.5;
	}
	else if (Phase == 3)
	{
		Top = Root.GetTopWindow();
		if (Top == None)
			Log("DXWINDOWS: shot " $ ShotCount $ " = " $ Opened $ ": no window");
		else
		{
			Log("DXWINDOWS: shot " $ ShotCount $ " = " $ Opened $ ": " $ Top.Class);
			Dump(Top, "");
		}
		Log("DXCAP: shot " $ ShotCount);
		P.ConsoleCommand("shot");
		ShotCount++;
		bMarking = false;
		Opener.bClose = true;
		Phase = 2;
		NextTime = RunTime + 0.7;
	}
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
