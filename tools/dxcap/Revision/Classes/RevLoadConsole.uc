//=============================================================================
// RevLoadConsole: Revision's own console with its loading screens shot
// (docs/DEVELOPMENT.md, a mod's runs; tools/dxcap/mods.sh revcap compiles
// it). From the menu's map each of Opens is opened in turn, 3 s apart; each
// frame its PaintProgress draws mid-load is logged with "DXREVLOAD:" and
// shot. Then an exit.
//=============================================================================
class RevLoadConsole extends RevConsole;

var config string Opens;

var float RunTime;
var int ShotCount;
var bool bDone, bShotDue;

event PaintProgress(Canvas C)
{
	local int i;

	Super.PaintProgress(C);
	Log("DXREVLOAD: shot " $ ShotCount $ ", action " $ Viewport.Actor.Level.LevelAction $ ", screen " $ ProgressScreen
		$ ", fog " $ ProgressFlashFog $ ", scale " $ ProgressFlashScale $ ", frame " $ C.SizeX $ "x" $ C.SizeY);
	C.Style = 1;
	C.SetPos(0, 0);
	C.DrawColor.R = 255;
	C.DrawColor.G = 0;
	C.DrawColor.B = 255;
	C.DrawRect(Texture'Extension.Solid', 12, 12);
	for (i = 0; i < 8; i++)
	{
		C.DrawColor.R = 0;
		if ((ShotCount & (1 << i)) != 0)
			C.DrawColor.R = 255;
		C.DrawColor.G = C.DrawColor.R;
		C.DrawColor.B = C.DrawColor.R;
		C.SetPos(12 + 12 * i, 0);
		C.DrawRect(Texture'Extension.Solid', 12, 12);
	}
	bShotDue = true;
}

event Tick(float Delta)
{
	local int I;
	local string W;

	Super.Tick(Delta);
	if (bDone || Viewport == None || Viewport.Actor == None)
		return;
	// the frame drawn, as the tick after it finds it
	if (bShotDue)
	{
		Log("DXCAP: shot " $ ShotCount);
		Viewport.Actor.ConsoleCommand("shot");
		ShotCount++;
		bShotDue = false;
	}
	RunTime += FMin(Delta, 0.1);
	if (RunTime < 3)
		return;
	RunTime = 0;
	if (Opens == "")
	{
		Log("DXREVLOAD: done, exiting");
		Viewport.Actor.ConsoleCommand("exit");
		bDone = true;
		return;
	}
	I = InStr(Opens, ",");
	if (I < 0)
	{
		W = Opens;
		Opens = "";
	}
	else
	{
		W = Left(Opens, I);
		Opens = Mid(Opens, I + 1);
	}
	Log("DXREVLOAD: opening " $ W);
	Viewport.Actor.ConsoleCommand("open " $ W);
}
