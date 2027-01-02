#pragma once

#include "VisibleNode.h"
#include "BspClipper.h"

class BspNode;
class USkyZoneInfo;
class UWarpZoneInfo;
class UMover;
struct Poly;

class VisiblePortal
{
public:
	Array<VisibleNode> Nodes;
	Array<PortalSpan> Spans;
	ScreenBounds Bounds; // the rectangle it shows in, a mirror's or a sky's
	USkyZoneInfo* SkyZone = nullptr;
	UWarpZoneInfo* WarpZone = nullptr;

	// A mover's mirror: its polygon, and its plane in the world
	UMover* Mover = nullptr;
	const Poly* MoverPoly = nullptr;
	vec3 MirrorPoint = vec3(0.0f);
	vec3 MirrorNormal = vec3(0.0f);
	bool Filed = false; // its spans the walk's (VisibleFrame::ProcessFiledSurface)
	int MirrorZone = -1; // the zone on the viewer's side, once the walk meets it
	bool Shared = false; // its spans another mirror's of its plane, whose frame shows it (VisibleFrame::ShareMirrorFrames)
};
