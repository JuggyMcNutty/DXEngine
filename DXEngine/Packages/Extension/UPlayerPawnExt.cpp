
#include "Precomp.h"
#include "UPlayerPawnExt.h"
#include "Engine.h"
#include "Packages/Engine/UViewport.h"
#include "Utils/Logger.h"
#include "Package/PackageManager.h"
#include "Packages/Extension/Windows/TabGroup/URootWindow.h"
#include "Render/RenderSubsystem.h"
#include "Packages/Extension/Flags/UFlagBase.h"
#include "Packages/Core/UClass.h"

// The original's constructor (APlayerPawnExt, Extension.dll 0x10037ba0): a
// flag base of the pawn's own when it holds none, the pawn its outer and its
// name the class's count, at a spawn and at a load alike. A load's saved base
// then takes its place, so a pawn saved with none, pruned into Current, keeps
// this one; a travel makes another for the flags it brings. The class found
// by the pawn's own package's manager, which an object of the class read
// with no engine there has too (NativesAudit.h).
void UPlayerPawnExt::InitNativeDefaults()
{
	if (FlagBase())
		return;
	UClass* cls = package->GetPackageManager()->FindClass("Extension.FlagBase");
	if (!cls)
		return;
	cls->LoadNow();
	auto flagBase = UObject::Cast<UFlagBase>(package->NewObject(package->MakeUniqueObjectName(cls), cls, ObjectFlags::NoFlags));
	flagBase->Outer() = this;
	FlagBase() = flagBase;
}

void UPlayerPawnExt::InitRootWindow()
{
	// A root per pawn, made only when it has none, as the original's
	// InitRootWindow (Extension.dll 0x10037e0b) makes it; the engine draws,
	// ticks and feeds the viewport's own player's. Every Possess once made a
	// new one and stored it as the engine's whatever pawn called, so a client
	// joining a listen server took the host's root until the next map load.
	bool local = engine->viewport && engine->viewport->Actor() == this;
	if (RootWindow())
	{
		if (local)
			engine->dxRootWindow = RootWindow();
		return;
	}

	auto dxIni = engine->packages->GetIniFile("System");
	NameString dxRootClassName = dxIni->GetValue("Engine.Engine", "Root", "");
	UClass* cls = engine->packages->FindClass(dxRootClassName);
	if (cls)
	{
		// Named after its class and a number, and made in the pawn, as the
		// original's ConstructRootWindow constructs it (Extension.dll
		// 0x10037e70; bugs.md EXT.38)
		Package* transient = engine->packages->GetTransientPackage();
		URootWindow* root = UObject::Cast<URootWindow>(transient->NewObject(transient->MakeUniqueObjectName(cls), cls, ObjectFlags::Transient));
		root->Outer() = this;
		RootWindow() = root;
		if (local)
			engine->dxRootWindow = root;
		LogMessage(std::string("Root window made for ") + Name.ToString() + (local ? " (the engine's)" : " (the pawn's own)"));
		root->parentPawn() = this;
		root->bIsVisible() = true;
		root->bIsSensitive() = true;
		// The root's own window type, as XRootWindow::Init sets it: 3, the
		// root -- the anchor GetTabGroupWindow walks up to.
		root->windowType() = 3;
		// A root starts with the world drawn, as the original's init sets it;
		// only the snapshot and black backgrounds and the credits turn it off.
		root->bRender() = true;
		// And with its pointer shown, as the original's init sets it
		// (XRootWindow::Init): a window may hide it (ShowCursor).
		root->bCursorVisible() = true;
		// And with positional sound on, as the original's init sets it: a
		// window's sound turned by its place across the screen (PlaySound).
		root->bPositionalSound() = true;
		// And with its script's Tick on (XRootWindow::Init sets bTickEnabled,
		// 0x10039050): a root class's Tick runs each frame -- DXController's
		// finds the screen on top and gives it its pad navigation there
		// (bugs.md ENG.72).
		root->bTickEnabled() = true;
		root->InitWindow();
	}
}

void UPlayerPawnExt::PreRenderWindows(UCanvas* canvas)
{
	engine->render->PreRenderWindows(canvas);
}

void UPlayerPawnExt::PostRenderWindows(UCanvas* canvas)
{
	engine->render->PostRenderWindows(canvas);
}
