// lockstep.dll: the original engine held to DXEngine's lockstep
// (docs/DEVELOPMENT.md, lockstep), put into its process by lockrun.exe.
//
// - The clock: each frame of the game engine is LOCKSTEP_STEP of a second
//   (1/64), the first after a map's load 0.4 s; every reader of the time in
//   the engine reads that clock (GTimestamp off, appSecondsSlow ours).
// - The random numbers: appRand and appFrand are the C library's sequence,
//   begun again at each level tick and at each actor's tick from the tick's
//   number and the actor's name, so an engine that draws one number more or
//   fewer differs in that actor's tick alone. Fire.dll and Render.dll, and what is
//   drawn outside a level's tick, draw from sequences of their own.
// - The dump (LOCKSTEP_OUT): after each tick of the game's level, every
//   property of every dynamic actor that has changed since the tick before.
//
// Core.dll and Engine.dll call their functions through jump thunks, which
// are what is rewritten. The addresses are the game's 1.112fm files'.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define F(o, off, type) (*(type*)((char*)(o) + (off)))
typedef void* Obj;

static FILE* Out;
static double Step = 1.0 / 64, Clock = 1000.0;
static int Loaded, LevelTick, InLevelTick;
static unsigned int Main = 1, Draw = 1;
static int Tracing;

// ---- names and objects

static struct { void*** Data; } *Names;   // FName::Names: TArray<FNameEntry*>

static const char* NameOf(int index)
{
	static char buf[8][128];
	static int at;
	char* out = buf[at = (at + 1) & 7];
	void** data = *(void***)Names;
	void* entry = data ? data[index] : 0;
	if (!entry) return "None";
	const wchar_t* w = (const wchar_t*)((char*)entry + 12);
	int i = 0;
	for (; w[i] && i < 127; i++) out[i] = (char)w[i];
	out[i] = 0;
	return out;
}
static const char* ObjName(Obj o) { return o ? NameOf(F(o, 0x20, int)) : "None"; }

// ---- the random numbers

static int Next(unsigned int* s) { *s = *s * 214013u + 2531011u; return (*s >> 16) & 0x7fff; }
static unsigned int Hash(const char* name)
{
	unsigned int h = 2166136261u;
	for (; *name; name++)
	{
		char c = *name;
		if (c >= 'A' && c <= 'Z') c += 32;
		h = (h ^ (unsigned char)c) * 16777619u;
	}
	return h;
}
static unsigned int SeedOf(const char* name) { return Hash(name) + (unsigned int)LevelTick * 2654435761u; }

static int Draws;
static int __cdecl AppRand(void) { Draws++; return Next(&Main); }
static float __cdecl AppFrand(void) { Draws++; return Next(&Main) / 32767.0f; }
static int __cdecl DrawRand(void) { return Next(&Draw); }
static float __cdecl DrawFrand(void) { return Next(&Draw) / 32767.0f; }
static double __cdecl Seconds(void) { return Clock; }
// One noon, 1 January 2026, a Thursday (appSystemTime)
static void __cdecl SystemTime(int* y, int* mo, int* dow, int* d, int* h, int* mi, int* s, int* ms)
{
	*y = 2026; *mo = 1; *dow = 4; *d = 1; *h = 12; *mi = *s = *ms = 0;
}
static float __fastcall NoTickRate(Obj engine) { return 0; }

// ---- the dump

typedef struct Member { char Name[80]; char Kind; int Off, Size; unsigned Mask; struct Member* Next; } Member;
typedef struct Layout { Obj Class; Member* First; int Size; struct Layout* Next; } Layout;
static Layout* Layouts[1024];

enum { SUPER = 0x28, NEXT = 0x2c };
static int CHILDREN, PROPSIZE, ARRAYDIM, ELEMSIZE, OFFSET, BITMASK;

static void AddProps(Obj strct, const char* prefix, int base, Member*** tail)
{
	for (Obj s = strct; s; s = F(s, SUPER, Obj))
	{
		for (Obj p = F(s, CHILDREN, Obj); p; p = F(p, NEXT, Obj))
		{
			const char* cls = ObjName(F(p, 0x24, Obj));
			char kind = 0;
			if (!strcmp(cls, "ByteProperty")) kind = 'Y';
			else if (!strcmp(cls, "IntProperty")) kind = 'I';
			else if (!strcmp(cls, "BoolProperty")) kind = 'B';
			else if (!strcmp(cls, "FloatProperty")) kind = 'F';
			else if (!strcmp(cls, "ObjectProperty") || !strcmp(cls, "ClassProperty")) kind = 'O';
			else if (!strcmp(cls, "NameProperty")) kind = 'N';
			else if (!strcmp(cls, "StrProperty")) kind = 'S';
			else if (!strcmp(cls, "StructProperty")) kind = 'T';
			// The engine's own words, most of a file's length
			if (!strcmp(ObjName(p), "ObjectInternal") || !strcmp(ObjName(p), "bTicked") || !strcmp(ObjName(p), "CollisionTag")) continue;
			if (!kind) continue;
			int dim = F(p, ARRAYDIM, int), size = F(p, ELEMSIZE, int), off = F(p, OFFSET, int);
			for (int i = 0; i < dim; i++)
			{
				char name[80];
				if (dim > 1) snprintf(name, 80, "%s%s[%d]", prefix, ObjName(p), i);
				else snprintf(name, 80, "%s%s", prefix, ObjName(p));
				if (kind == 'T')
				{
					char sub[80];
					snprintf(sub, 80, "%s.", name);
					AddProps(F(p, BITMASK, Obj), sub, base + off + i * size, tail);
					continue;
				}
				Member* m = calloc(1, sizeof *m);
				strcpy(m->Name, name);
				m->Kind = kind;
				m->Off = base + off + i * size;
				m->Size = size;
				m->Mask = kind == 'B' ? F(p, BITMASK, unsigned) : 0;
				**tail = m;
				*tail = &m->Next;
			}
		}
	}
}

// A name a class and a super of it both declare: the super's marked ~1 on,
// the class's own coming first
static void Tell(Layout* l)
{
	for (Member* m = l->First; m; m = m->Next)
	{
		int n = 0;
		for (Member* k = m->Next; k; k = k->Next)
			if (!_stricmp(k->Name, m->Name)) { int e = strlen(k->Name); if (e < 76) snprintf(k->Name + e, 80 - e, "~%d", ++n); }
	}
}

static Layout* LayoutOf(Obj cls)
{
	unsigned h = ((unsigned)(uintptr_t)cls >> 4) & 1023;
	for (Layout* l = Layouts[h]; l; l = l->Next)
		if (l->Class == cls) return l;
	Layout* l = calloc(1, sizeof *l);
	l->Class = cls;
	Member** tail = &l->First;
	AddProps(cls, "", 0, &tail);
	Tell(l);
	l->Size = F(cls, PROPSIZE, int);
	l->Next = Layouts[h];
	return Layouts[h] = l;
}

// What an object held at its last dump: its bytes, and its strings' hashes
// (a string's bytes are its pointer)
typedef struct Shadow { Obj O; Obj Class; int Name; int Size; char* Bytes; int Seen; unsigned* Strs; struct Shadow* Next; } Shadow;
static Shadow* Shadows[8192];

static unsigned StrHash(char* o, Member* m)
{
	const wchar_t* w = *(const wchar_t**)(o + m->Off);
	int n = *(int*)(o + m->Off + 4);
	unsigned h = 2166136261u;
	for (int i = 0; w && i < n && w[i]; i++) h = (h ^ w[i]) * 16777619u;
	return h;
}

static void Value(char* o, Member* m)
{
	void* at = o + m->Off;
	switch (m->Kind)
	{
	case 'Y': fprintf(Out, "%d", *(unsigned char*)at); break;
	case 'I': fprintf(Out, "%d", *(int*)at); break;
	case 'B': fprintf(Out, "%d", (*(unsigned*)at & m->Mask) != 0); break;
	case 'F': fprintf(Out, "%08x", *(unsigned*)at); break;
	case 'O': fputs(ObjName(*(Obj*)at), Out); break;
	case 'N': fputs(NameOf(*(int*)at), Out); break;
	case 'S':
	{
		const wchar_t* w = *(const wchar_t**)at;
		int n = *(int*)((char*)at + 4);
		for (int i = 0; w && i < n && w[i]; i++)
			if (w[i] < 32 || w[i] > 126 || w[i] == '\\') fprintf(Out, "\\%x;", w[i]); else fputc(w[i], Out);
		break;
	}
	}
}

static const char* StateOf(Obj o)
{
	Obj frame = F(o, 0x0c, Obj);
	Obj node = frame ? F(frame, 4, Obj) : 0;
	return node && node != F(o, 0x24, Obj) ? ObjName(node) : "-";
}

static int DumpNo;
static void DumpObject(Obj o)
{
	Obj cls = F(o, 0x24, Obj);
	Layout* l = LayoutOf(cls);
	unsigned h = ((unsigned)(uintptr_t)o >> 4) & 8191;
	Shadow* s = Shadows[h];
	while (s && s->O != o) s = s->Next;
	int fresh = 0;
	if (!s) { s = calloc(1, sizeof *s); s->O = o; s->Next = Shadows[h]; Shadows[h] = s; fresh = 1; }
	if (fresh || s->Class != cls || s->Name != F(o, 0x20, int) || s->Seen != DumpNo - 1)
	{
		free(s->Bytes); free(s->Strs);
		s->Class = cls; s->Name = F(o, 0x20, int); s->Size = l->Size;
		s->Bytes = malloc(l->Size);
		int n = 0;
		for (Member* m = l->First; m; m = m->Next) n += m->Kind == 'S';
		s->Strs = calloc(n + 1, sizeof(unsigned));
		fresh = 1;
	}
	s->Seen = DumpNo;
	int head = 0, str = 0;
#define HEAD() do { if (!head) { fprintf(Out, "%c %s %s\n", fresh ? '+' : '=', ObjName(o), ObjName(cls)); head = 1; } } while (0)
	if (fresh) HEAD();
	// The state's node, kept in the shadow's first word (the vtable's)
	Obj frame = F(o, 0x0c, Obj);
	Obj node = frame ? F(frame, 4, Obj) : 0;
	if (fresh || *(Obj*)s->Bytes != node) { HEAD(); fprintf(Out, " :State %s\n", StateOf(o)); }
	for (Member* m = l->First; m; m = m->Next)
	{
		int changed;
		if (m->Kind == 'S') { unsigned v = StrHash(o, m); changed = s->Strs[str] != v; s->Strs[str++] = v; }
		else if (m->Kind == 'B') changed = ((*(unsigned*)((char*)o + m->Off) ^ *(unsigned*)(s->Bytes + m->Off)) & m->Mask) != 0;
		else changed = memcmp((char*)o + m->Off, s->Bytes + m->Off, m->Kind == 'Y' ? 1 : 4) != 0;
		if (!fresh && !changed) continue;
		HEAD();
		fprintf(Out, " %s ", m->Name);
		Value(o, m);
		fputc('\n', Out);
	}
	memcpy(s->Bytes, o, l->Size);
	*(Obj*)s->Bytes = node;
}

static Obj** GObjects;
static void Dump(Obj level)
{
	DumpNo++;
	Obj* actors = F(level, 0x2c, Obj*);
	int count = F(level, 0x30, int);
	fprintf(Out, "T %d %d %d\n", LevelTick, count, F(level, 0x110, int));
	fprintf(Out, "@ %s\n", count ? NameOf(F(F(actors[0], 0x18, Obj), 0x20, int)) : "-");
	DumpObject(actors[0]);
	// With LOCKSTEP_DRAWN, when each zone was last seen, as it changes
	if (getenv("LOCKSTEP_DRAWN"))
	{
		static float seen[64];
		Obj model = F(level, 152, Obj);
		for (int z = 0; model && z < 64; z++)
			if (seen[z] != F(model, 264 + 24 * z, float))
				fprintf(Out, "D zone %d seen %.6f\n", z, seen[z] = F(model, 264 + 24 * z, float));
	}
	for (int i = F(level, 0x110, int); i < count; i++)
		if (actors[i]) DumpObject(actors[i]);
	// The player's goals, notes and history
	Obj* objects = GObjects[0];
	int n = ((int*)GObjects)[1];
	for (int i = 0; i < n; i++)
	{
		Obj o = objects[i];
		if (!o) continue;
		const char* c = ObjName(F(o, 0x24, Obj));
		if (c[0] == 'D' && (!strcmp(c, "DeusExGoal") || !strcmp(c, "DeusExNote"))) DumpObject(o);
	}
}

// ---- the hooks

typedef int (__thiscall* ActorTickFn)(Obj, float, int);
typedef void (__thiscall* LevelTickFn)(Obj, int, float);
typedef void (__thiscall* GameTickFn)(Obj, float);
typedef Obj (__thiscall* LoadMapFn)(Obj, void*, void*, void*, void*);
typedef void (__thiscall* EventFn)(Obj, Obj, void*, void*);
static ActorTickFn ActorTick;
static LevelTickFn LevelTickOld;
static LevelTickFn ModLevelTick; // HX.dll's or RF.dll's, the engine's never called
static GameTickFn GameTickOld;
static LoadMapFn LoadMapOld;
// A mod's engine's own, called in its place; the game's within it is passed on
static GameTickFn ModTick;
static LoadMapFn ModLoad;
static int InTick, InLoad;
static EventFn ActorEventOld;
static int* GTimestampP;
static Obj GameLevel;

typedef int (__thiscall* ProbingFn)(Obj, int);
static ProbingFn IsProbing;

// An event the engine sends and its ProcessEvent then drops, its probe off
// or its actor's level not begun, is none
static void Trace(Obj o, Obj fn)
{
	const char* f = ObjName(fn);
	if (!IsProbing(o, F(fn, 0x20, int)) || (F(o, 0x28, unsigned) & 0x80)) return;
	if (strcmp(f, "Tick") && strcmp(f, "PlayerTick")) {
		fprintf(Out, "E %s %s\n", ObjName(o), f);
		// LOCKSTEP_DRAWS: the numbers a map's load had drawn by each event
		static int draws = -1;
		if (draws < 0) draws = getenv("LOCKSTEP_DRAWS") != 0;
		if (draws && InLoad) fprintf(Out, "V %s after %d\n", ObjName(o), Draws);
		// Where and how fast, for what physics sends
		if (!strcmp(f, "HitWall") || !strcmp(f, "Landed") || !strcmp(f, "BumpWall") || !strcmp(f, "FootZoneChange") || !strcmp(f, "Bump"))
			fprintf(Out, "V %s %s at %.6f,%.6f,%.6f going %.6f,%.6f,%.6f\n", ObjName(o), f, F(o, 0x114, float), F(o, 0x118, float), F(o, 0x11c, float), F(o, 0x144, float), F(o, 0x148, float), F(o, 0x14c, float));
	}
}
static void __fastcall ActorEvent(Obj o, int edx, Obj fn, void* parms, void* result)
{
	if (Tracing && InLevelTick)
	{
		Trace(o, fn);
		if (parms && !strcmp(ObjName(fn), "SupportActor"))
		{
			fprintf(Out, "V %s supports", ObjName(o));
			fprintf(Out, " %s\n", ((Obj*)parms)[0] ? ObjName(((Obj*)parms)[0]) : "None");
		}
		if (parms && !strcmp(ObjName(fn), "EncroachedBy"))
		{
			fprintf(Out, "V %s encroached by", ObjName(o));
			fprintf(Out, " %s\n", ((Obj*)parms)[0] ? ObjName(((Obj*)parms)[0]) : "None");
		}
		if (parms && !strcmp(ObjName(fn), "ClientHearSound"))
		{
			Obj from = ((Obj*)parms)[0], sound = ((Obj*)parms)[2];
			fprintf(Out, "V %s hears %s", ObjName(o), sound ? ObjName(sound) : "None");
			fprintf(Out, " from %s\n", from ? ObjName(from) : "None");
		}
	}
	ActorEventOld(o, fn, parms, result);
}

// What a pawn's reach tests found, each step of a walk among them
typedef int (__thiscall* WalkMoveFn)(Obj, float, float, float, float*, Obj, float, int);
typedef int (__thiscall* PointReachableFn)(Obj, float, float, float, int);
static WalkMoveFn WalkMoveOld;
static PointReachableFn PointReachableOld;
static int __fastcall OnWalkMove(Obj o, int edx, float x, float y, float z, float* hit, Obj goal, float threshold, int adjust)
{
	int r = WalkMoveOld(o, x, y, z, hit, goal, threshold, adjust);
	if (InLevelTick) fprintf(Out, "V %s walkMove %.4f,%.4f gives %d at %.4f,%.4f,%.4f hit %s %.6f normal %.4f\n", ObjName(o), x, y, r, F(o, 0x114, float), F(o, 0x118, float), F(o, 0x11c, float), hit[9] < 1 && ((Obj*)hit)[1] && strcmp(ObjName(F(((Obj*)hit)[1], 0x24, Obj)), "LevelInfo") ? ObjName(((Obj*)hit)[1]) : "-", hit[9], hit[7]);
	return r;
}
static int __fastcall OnPointReachable(Obj o, int edx, float x, float y, float z, int known)
{
	int r = PointReachableOld(o, x, y, z, known);
	if (InLevelTick) fprintf(Out, "V %s pointReachable %.4f,%.4f,%.4f gives %d\n", ObjName(o), x, y, z, r != 0);
	return r;
}

// LOCKSTEP_TRACE's actor: every hit of every line and box its tick traces
static Obj Ticking;
static const char* TraceName;
typedef float* (__thiscall* MultiLineFn)(Obj, void*, float, float, float, float, float, float, float, float, float, int, Obj, int);
static MultiLineFn MultiLineOld;
static float* __fastcall OnMultiLine(Obj o, int edx, void* mem, float ex, float ey, float ez, float sx, float sy, float sz, float x, float y, float z, int actors, Obj level, int flags)
{
	float* r = MultiLineOld(o, mem, ex, ey, ez, sx, sy, sz, x, y, z, actors, level, flags);
	const char* who = Ticking ? ObjName(Ticking) : "console";
	if (Out && TraceName && (InLevelTick || !Ticking) && !_stricmp(who, TraceName))
	{
		fprintf(Out, "V %s trace %.6f,%.6f,%.6f to %.6f,%.6f,%.6f size %.3f,%.3f actors %d level %d:", who, sx, sy, sz, ex, ey, ez, x, z, actors, level != 0);
		for (float* h = r; h; h = *(float**)h)
			fprintf(Out, " [%s %.7f n %.9g,%.9g,%.9g]", ObjName(((Obj*)h)[1]), h[9], h[5], h[6], h[7]);
		fputc('\n', Out);
	}
	return r;
}

// The mouth's next shape, which the audio writes by the real time its voice has
// played: one of the tick's and the pawn's own instead, held six ticks, in both
// engines
static void Mouth(Obj o)
{
	static Obj known;
	static int at;
	if (!known || !at)
	{
		for (Obj c = F(o, 0x24, Obj); c; c = F(c, SUPER, Obj))
			if (!strcmp(ObjName(c), "Pawn"))
			{
				known = c;
				for (Obj p = F(c, CHILDREN, Obj); p; p = F(p, NEXT, Obj))
					if (!strcmp(ObjName(p), "nextPhoneme")) at = F(p, OFFSET, int);
				break;
			}
		if (!at) return;
	}
	for (Obj c = F(o, 0x24, Obj); c; c = F(c, SUPER, Obj))
		if (c == known)
		{
			wchar_t shape[2] = { L"AEFMOTUX"[(Hash(ObjName(o)) + LevelTick / 6 * 2654435761u) >> 29], 0 };
			typedef void* (__thiscall* AssignFn)(void*, const wchar_t*);
			((AssignFn)((char*)GetModuleHandleA("Core.dll") + 0x33e1))((char*)o + at, shape);
			return;
		}
}

// LOCKSTEP_FILED's actors ("a,b"): each time one is filed in the collision hash,
// where: of two hits at one time the order is the hash's, the last filed first
static const char* FiledNames;
typedef void (__thiscall* AddActorFn)(Obj, Obj);
static AddActorFn AddActorOld;
static void __fastcall OnAddActor(Obj hash, int edx, Obj o)
{
	char key[160], names[512];
	if (Out && InLevelTick)
	{
		snprintf(key, sizeof key, ",%s,", ObjName(o));
		snprintf(names, sizeof names, ",%s,", FiledNames);
		_strlwr(key); _strlwr(names);
		if (strstr(names, key)) fprintf(Out, "V %s filed at %.6f,%.6f,%.6f\n", ObjName(o), F(o, 0x114, float), F(o, 0x118, float), F(o, 0x11c, float));
	}
	AddActorOld(hash, o);
}

static ActorTickFn PawnTick;
static int TickSeeded(ActorTickFn tick, Obj o, float dt, int type)
{
	// The AActor's tick within a ScriptedPawn's own goes on with its numbers
	if (Ticking == o) return tick(o, dt, type);
	Obj ticked = Ticking;
	Ticking = o;
	unsigned int kept = Main;
	int was = Draws;
	Draws = 0;
	Main = SeedOf(ObjName(o));
	if (InLevelTick) Mouth(o);
	int r = tick(o, dt, type);
	Ticking = ticked;
	Main = kept;
	if (Draws && InLevelTick && Out) fprintf(Out, "R %s %d\n", ObjName(o), Draws);
	Draws = was;
	return r;
}

static int __fastcall OnActorTick(Obj o, int edx, float dt, int type) { return TickSeeded(ActorTick, o, dt, type); }
// AScriptedPawn::Tick (DeusEx.dll 0x100195a0), which bleeds before its AActor's
static int __fastcall OnPawnTick(Obj o, int edx, float dt, int type) { return TickSeeded(PawnTick, o, dt, type); }

// HX.dll's own ticks, each of which draws before its AActor's
static ActorTickFn HXTicks[4];
static int __fastcall OnHX0(Obj o, int edx, float dt, int type) { return TickSeeded(HXTicks[0], o, dt, type); }
static int __fastcall OnHX1(Obj o, int edx, float dt, int type) { return TickSeeded(HXTicks[1], o, dt, type); }
static int __fastcall OnHX2(Obj o, int edx, float dt, int type) { return TickSeeded(HXTicks[2], o, dt, type); }
static int __fastcall OnHX3(Obj o, int edx, float dt, int type) { return TickSeeded(HXTicks[3], o, dt, type); }

static void __fastcall OnLevelTick(Obj level, int edx, int type, float dt)
{
	int isGame = GameLevel && F(GameLevel, 0, Obj) == level;
	if (isGame) LevelTick++;
	Main = SeedOf("level");
	InLevelTick = isGame;
	(ModLevelTick ? ModLevelTick : LevelTickOld)(level, type, dt);
	InLevelTick = 0;
	Main = SeedOf("draw");
	Draw = SeedOf("render");
	if (isGame && Out) Dump(level);
}

// LOCKSTEP_DRAWN's actor: each piece of its occlusion proxy that comes to a
// leaf, its rows and what of each its zone's span buffer leaves free
// (Render.dll 0x10b24740)
static const char* DrawnName;
typedef void (__thiscall* PieceFn)(Obj, int, Obj, int*, int, void*);
static PieceFn PieceOld;
static void __fastcall OnPiece(Obj piece, int edx, int leaf, Obj frame, int* spans, int before, void* list)
{
	Obj sprite = F(piece, 16, Obj);
	Obj actor = sprite ? F(sprite, 148, Obj) : 0;
	if (Out && actor && !_stricmp(ObjName(actor), DrawnName))
	{
		int* rows = F(piece, 12, int*);
		fprintf(Out, "D %s piece rows %d to %d\n", ObjName(actor), rows[0], rows[1]);
		for (int y = rows[0]; y < rows[1]; y++)
		{
			int* row = rows + 2 + 2 * (y - rows[0]);
			fprintf(Out, "D  %d: %d to %d, free", y, row[0], row[1]);
			if (y >= spans[0] && y < spans[1])
				for (int* s = ((int**)spans[3])[y - spans[0]]; s; s = (int*)s[2])
					fprintf(Out, " %d-%d", s[0], s[1]);
			fputc('\n', Out);
		}
	}
	PieceOld(piece, leaf, frame, spans, before, list);
}

// ... and each node its pieces come to on the way (0x10b23e30)
typedef int (__thiscall* FilterFn)(Obj, int, Obj, int, int);
static FilterFn FilterOld;
static int __fastcall OnFilter(Obj piece, int edx, int view, Obj frame, int node, int outside)
{
	Obj sprite = F(piece, 16, Obj);
	Obj actor = sprite ? F(sprite, 148, Obj) : 0;
	// The frame's size and view, told as they change
	static float eye[12];
	static int size[4];
	if (Out && (memcmp(size, (char*)frame + 168, sizeof size) || memcmp(eye, (char*)frame + 52, sizeof eye)))
	{
		memcpy(size, (char*)frame + 168, sizeof size);
		memcpy(eye, (char*)frame + 52, sizeof eye);
		fprintf(Out, "D frame %d by %d at %d,%d from %.6f,%.6f,%.6f along %.6f,%.6f,%.6f\n", size[0], size[1], size[2], size[3], eye[0], eye[1], eye[2], eye[9], eye[10], eye[11]);
	}
	if (Out && actor && !_stricmp(ObjName(actor), DrawnName))
	{
		int* rows = F(piece, 12, int*);
		fprintf(Out, "D %s node %d rows %d to %d\n", ObjName(actor), node, rows[0], rows[1]);
	}
	return FilterOld(piece, view, frame, node, outside);
}

// ... and its rectangle, or that it has none (0x10b23910)
typedef int (__thiscall* SetupFn)(Obj, Obj);
static SetupFn SetupOld;
static int __fastcall OnSetup(Obj sprite, int edx, Obj frame)
{
	int r = SetupOld(sprite, frame);
	Obj actor = F(sprite, 148, Obj);
	if (Out && actor && !_stricmp(ObjName(actor), DrawnName))
	{
		float* at = &F(actor, 0x114, float);
		float* eye = &F(frame, 52, float);
		fprintf(Out, "D %s at %.6f,%.6f,%.6f in frame %d by %d at %d,%d from %.6f,%.6f,%.6f along %.6f,%.6f,%.6f sides %.6f,%.6f,%.6f,%.6f\n", ObjName(actor), at[0], at[1], at[2],
			F(frame, 168, int), F(frame, 172, int), F(frame, 176, int), F(frame, 180, int), eye[0], eye[1], eye[2], eye[9], eye[10], eye[11], F(frame, 0xec, float), F(frame, 0xf0, float), F(frame, 0xf4, float), F(frame, 0xf8, float));
		fprintf(Out, "D %s %s %d,%d to %d,%d depth %.6f\n", ObjName(actor), r ? "rectangle" : "none", F(sprite, 152, int), F(sprite, 156, int), F(sprite, 160, int), F(sprite, 164, int), F(sprite, 8, float));
	}
	return r;
}

// LOCKSTEP_ROW's row of the frame on the tick LOCKSTEP_ROWTICK: each
// surface's span of it as the walk takes it from its zone's span buffer
// (FSpanBuffer::CopyFromRaster and CopyFromRasterUpdate), its node before it
static int RowOf = -1, RowTick = -1;
typedef int (__thiscall* ClipSurfFn)(Obj, int, void*);
static ClipSurfFn ClipSurfOld;
static int RowNode;
static int __fastcall OnClipSurf(Obj render, int edx, int node, void* out) 
{
	RowNode = node;
	int n = ClipSurfOld(render, node, out);
	if (Out && LevelTick == RowTick)
	{
		// The view (the frame at Render.dll's 0x10b5a66c), as it changes, and
		// the points clipped: each in the view and on the frame
		static float eye[12];
		char* frame = F(GetModuleHandleA("Render.dll"), 0x5a66c, char*);
		if (memcmp(eye, frame + 52, sizeof eye))
		{
			memcpy(eye, frame + 52, sizeof eye);
			fprintf(Out, "D view");
			for (int i = 0; i < 12; i++) fprintf(Out, " %.9g", eye[i]);
			fputc('\n', Out);
		}
		float** points = n ? *(float***)out : 0;
		fprintf(Out, "D points of %d", node);
		for (int i = 0; i < n; i++) fprintf(Out, " %.9g,%.9g,%.9g:%.9g,%.9g", points[i][0], points[i][1], points[i][2], points[i][4], points[i][5]);
		fputc('\n', Out);
	}
	return n;
}
typedef int (__thiscall* CopyFn)(int*, int*, int, int, int*);
static CopyFn CopyOld, UpdateOld;
static int Copied(CopyFn old, const char* solid, int* to, int* from, int top, int bottom, int* raster)
{
	if (Out && LevelTick == RowTick && RowOf >= top && RowOf < bottom)
	{
		fprintf(Out, "D row %d to %d%s, free", raster[2 * (RowOf - top)], raster[2 * (RowOf - top) + 1], solid);
		if (RowOf >= from[0] && RowOf < from[1])
			for (int* s = ((int**)from[3])[RowOf - from[0]]; s; s = (int*)s[2])
				fprintf(Out, " %d-%d", s[0], s[1]);
		fprintf(Out, " node %d\n", RowNode);
	}
	return old(to, from, top, bottom, raster);
}
static int __fastcall OnCopy(int* to, int edx, int* from, int top, int bottom, int* raster) { return Copied(CopyOld, "", to, from, top, bottom, raster); }
static int __fastcall OnUpdate(int* to, int edx, int* from, int top, int bottom, int* raster) { return Copied(UpdateOld, " solid", to, from, top, bottom, raster); }

// ... and each node's box the walk tests on that tick, by its place among the
// model's: whether BoundVisible has it on the frame and a zone's spans show it
typedef int (__thiscall* BoundFn)(Obj, Obj, float*, Obj, float*);
typedef int (__thiscall* BoxFn)(int*, int, int, int, int);
static BoundFn BoundOld;
static BoxFn BoxOld;
static int BoxOf = -1;
static float BoxAt[4];
static void BoxTell(const char* how) { if (BoxOf >= 0) fprintf(Out, "D box %d %s at %.0f,%.0f to %.0f,%.0f\n", BoxOf, how, BoxAt[0], BoxAt[1], BoxAt[2], BoxAt[3]); BoxOf = -1; }
static void BoxEnd(void) { BoxTell("hides"); }
static int __fastcall OnBound(Obj render, int edx, Obj frame, float* box, Obj spans, float* bounds)
{
	int r = BoundOld(render, frame, box, spans, bounds);
	if (Out && LevelTick == RowTick)
	{
		BoxEnd();
		Obj model = F(F(frame, 4, Obj), 152, Obj);
		char* first = F(model, 192, char*);
		int n = (int)((char*)box - first) / 28;
		if ((char*)box >= first && n < F(model, 196, int)) { BoxOf = n; memcpy(BoxAt, bounds, sizeof BoxAt); if (!r) BoxEnd(); }
	}
	return r;
}
static int __fastcall OnBox(int* spans, int edx, int x0, int y0, int x1, int y1)
{
	int r = BoxOld(spans, x0, y0, x1, y1);
	// A polygon's own rectangle is tested so too: the box's alone is told
	if (r && BoxOf >= 0 && x0 == (int)BoxAt[0] && y0 == (int)BoxAt[1] && x1 == (int)BoxAt[2] && y1 == (int)BoxAt[3])
	{
		// The first row that shows it
		char how[64] = "shows";
		for (int y = y0 > spans[0] ? y0 : spans[0]; y < y1 && y < spans[1] && !how[5]; y++)
			for (int* s = ((int**)spans[3])[y - spans[0]]; s; s = (int*)s[2])
				if (x1 > s[0] && x0 < s[1]) { snprintf(how, sizeof how, "shows row %d by %d-%d", y, s[0], s[1]); break; }
		BoxTell(how);
	}
	return r;
}

// LOCKSTEP_DRAWN's pawn's mesh drawn: whether its weapon triangle was in view
// and where it holds, in the view (the coords at Render.dll's 0x10b4ea08)
typedef void (__thiscall* LodFn)(Obj, Obj, Obj, Obj, void*, Obj, void*, void*, void*, unsigned);
static LodFn LodOld;
static void __fastcall OnLod(Obj render, int edx, Obj frame, Obj actor, Obj light, void* spans, Obj zone, void* coords, void* vol, void* links, unsigned flags)
{
	LodOld(render, frame, actor, light, spans, zone, coords, vol, links, flags);
	if (Out && !_stricmp(ObjName(actor), DrawnName))
	{
		char* r = (char*)GetModuleHandleA("Render.dll");
		float* c = (float*)(r + 0x4ea08);
		fprintf(Out, "D %s drawn, holds %d at %.6f,%.6f,%.6f sides %.6f %.6f %.6f %.6f\n", ObjName(actor), F(r, 0x4eb10, int), c[0], c[1], c[2], F(frame, 236, float), F(frame, 244, float), F(frame, 240, float), F(frame, 248, float));
	}
}

// LockstepConsole's marked frame (its Marking), on the window since the last
// draw: held there for grab.py, which reads the window five times a second
static void HoldMark(void)
{
	static Obj console;
	static int at, looked;
	if (!looked)
	{
		for (int i = 0; i < ((int*)GObjects)[1] && !console; i++)
		{
			Obj o = GObjects[0][i];
			Obj c = o ? F(o, 0x24, Obj) : 0;
			if (!c || strcmp(ObjName(c), "LockstepConsole")) continue;
			for (Obj p = F(c, CHILDREN, Obj); p; p = F(p, NEXT, Obj))
				if (!strcmp(ObjName(p), "Marking")) { console = o; at = F(p, OFFSET, int); }
		}
		looked = console != 0;
	}
	if (console && F(console, at, int)) Sleep(900);
}

static void Install(void);
static int GLEVEL;
static void __fastcall OnGameTick(Obj engine, int edx, float dt)
{
	if (InTick) { GameTickOld(engine, dt); return; }
	// Not in Init: Render.dll loaded there hangs the game
	static int begun;
	if (!begun) { begun = 1; Install(); }
	HoldMark();
	*GTimestampP = 0;
	GameLevel = (Obj)((char*)engine + GLEVEL);
	float step = Loaded ? 0.4f : (float)Step;
	Loaded = 0;
	InTick = 1;
	(ModTick ? ModTick : GameTickOld)(engine, step);
	InTick = 0;
	Clock += Step;
}

static Obj __fastcall OnLoadMap(Obj engine, int edx, void* url, void* pending, void* travel, void* error)
{
	if (InLoad) return LoadMapOld(engine, url, pending, travel, error);
	*GTimestampP = 0;
	if (Out) fprintf(Out, "L\n");
	// A class may go with its map, another take its place
	memset(Layouts, 0, sizeof Layouts);
	memset(Shadows, 0, sizeof Shadows);
	Main = Hash("load"); Draw = Hash("render");
	// Each class's count its objects are named by (ClassUnique) begun again,
	// so that both engines name what a map spawns alike: a script's class
	// the original unloaded with its last map has begun again by itself
	for (int i = 0; i < ((int*)GObjects)[1]; i++)
	{
		Obj c = GObjects[0][i];
		if (c && !strcmp(ObjName(F(c, 0x24, Obj)), "Class")) F(c, 1160, int) = 0;
	}
	// The worlds drawn (DrawWorld 0x10b1cbed), by which a walk picks the nodes
	// whose boxes it tests
	HMODULE render = GetModuleHandleA("Render.dll");
	if (render && ((IMAGE_NT_HEADERS*)((char*)render + ((IMAGE_DOS_HEADER*)render)->e_lfanew))->FileHeader.TimeDateStamp == 0x3ab162e9) F(render, 0x5a700, int) = 0;
	LevelTick = 0;
	Draws = 0;
	InLevelTick = 1;
	InLoad = 1;
	Obj r = (ModLoad ? ModLoad : LoadMapOld)(engine, url, pending, travel, error);
	InLoad = 0;
	InLevelTick = 0;
	if (Out) fprintf(Out, "R load %d\n", Draws);
	memset(Layouts, 0, sizeof Layouts);
	memset(Shadows, 0, sizeof Shadows);
	Loaded = 1;
	return r;
}

// A jump thunk's target, and the thunk made to go to ours
static void* Rethunk(void* thunk, void* to)
{
	unsigned char* p = thunk;
	DWORD old;
	if (*p != 0xe9) { fprintf(stderr, "lockstep: %p is no thunk\n", thunk); return 0; }
	void* was = p + 5 + *(int*)(p + 1);
	VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
	*(int*)(p + 1) = (int)((char*)to - (char*)p - 5);
	VirtualProtect(p, 5, old, &old);
	return was;
}

// A module's import of a Core function made ours
static void Import(HMODULE mod, void* from, void* to)
{
	if (!mod) return;
	char* b = (char*)mod;
	IMAGE_NT_HEADERS* nt = (void*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
	IMAGE_IMPORT_DESCRIPTOR* d = (void*)(b + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
	for (; d->Name; d++)
		for (void** t = (void**)(b + d->FirstThunk); *t; t++)
			if (*t == from) { DWORD old; VirtualProtect(t, 4, PAGE_READWRITE, &old); *t = to; VirtualProtect(t, 4, old, &old); }
}

static HMODULE Core, Engine;
static void* RandThunk, *FrandThunk;

// A function called straight, made to go to ours: its first five bytes, whole
// instructions and none an address, moved to a stub that goes on after them
static void* Detour(void* at, void* to)
{
	unsigned char* p = at;
	unsigned char* stub = VirtualAlloc(0, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	DWORD old;
	memcpy(stub, p, 5);
	stub[5] = 0xe9;
	*(int*)(stub + 6) = (int)((p + 5) - (stub + 10));
	VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
	p[0] = 0xe9;
	*(int*)(p + 1) = (int)((char*)to - (char*)p - 5);
	VirtualProtect(p, 5, old, &old);
	return stub;
}

static void Install(void)
{
	// push ebp; mov ebp, esp; push -1: the game's own DeusEx.dll, no mod's
	static const unsigned char begins[] = { 0x55, 0x8b, 0xec, 0x6a, 0xff };
	HMODULE game = GetModuleHandleA("DeusEx.dll");
	if (game && !memcmp((char*)game + 0x195a0, begins, 5)) PawnTick = Detour((char*)game + 0x195a0, OnPawnTick);
	// The Nameless Mod's Render.dll, built again: its sprites' setup alone
	// (sub esp, 44h; push ebx; push ebp)
	static const unsigned char tnm[] = { 0x83, 0xec, 0x44, 0x53, 0x55 };
	int rebuilt = 0;
	const char* mods[] = { "Fire.dll", "Render.dll", "RenderExt.dll" };
	for (int i = 0; i < 3; i++)
	{
		HMODULE m = GetModuleHandleA(mods[i]);
		if (!m && i < 2) m = LoadLibraryA(mods[i]);
		Import(m, RandThunk, DrawRand);
		Import(m, FrandThunk, DrawFrand);
		if (i == 1 && m) rebuilt = !memcmp((char*)m + 0x1bcb0, tnm, 5);
		if (i == 1 && m && DrawnName && rebuilt) SetupOld = Detour((char*)m + 0x1bcb0, OnSetup);
		if (i == 1 && m && DrawnName && !rebuilt) { PieceOld = Rethunk((char*)m + 0x1104, OnPiece); FilterOld = Rethunk((char*)m + 0x114a, OnFilter); SetupOld = Rethunk((char*)m + 0x10e6, OnSetup); LodOld = Rethunk((char*)m + 0x10a5, OnLod); }
		if (i == 1 && m && RowOf >= 0 && !rebuilt) { ClipSurfOld = Rethunk((char*)m + 0x11fe, OnClipSurf); CopyOld = Rethunk((char*)m + 0x107d, OnCopy); UpdateOld = Rethunk((char*)m + 0x116d, OnUpdate); BoundOld = Rethunk((char*)m + 0x1041, OnBound); BoxOld = Rethunk((char*)m + 0x11ef, OnBox); }
	}
}

// A mod's game engine with a tick or a map load of its own, in its DLL by the
// time its Init calls UEngine's: HX's both, RF.dll's (Revision's) load, whose
// frame rate, held to 200, would wait on the clock for ever
typedef void (__thiscall* InitFn)(Obj);
static InitFn InitOld;
static void __fastcall OnInit(Obj engine, int edx)
{
	static int done;
	if (!done)
	{
		done = 1;
		HMODULE hx = GetModuleHandleA("HX.dll"), rf = GetModuleHandleA("RF.dll");
		if (hx)
		{
			HXTicks[0] = Detour((char*)hx + 0x1e6f0, OnHX0); // AHXDecoration
			HXTicks[1] = Detour((char*)hx + 0x1c890, OnHX1); // AHXEffects
			HXTicks[2] = Detour((char*)hx + 0x20080, OnHX2); // AHXPlayerPawn
			HXTicks[3] = Detour((char*)hx + 0x22880, OnHX3); // AHXScriptedPawn
		}
		if (hx) { ModLevelTick = Detour((char*)hx + 0x49620, OnLevelTick); ModTick = Detour((char*)hx + 0x3c3b0, OnGameTick); ModLoad = Detour((char*)hx + 0x3f3d0, OnLoadMap); }
		if (rf) { ModLevelTick = Detour((char*)rf + 0x4fd0, OnLevelTick); Detour((char*)rf + 0x6520, NoTickRate); ModLoad = Detour((char*)rf + 0x7b00, OnLoadMap); }
	}
	InitOld(engine);
}

static int Env(const char* name, int def) { const char* v = getenv(name); return v && *v ? strtol(v, 0, 0) : def; }


BOOL WINAPI DllMain(HINSTANCE self, DWORD why, void* p)
{
	if (why != DLL_PROCESS_ATTACH) return TRUE;
	Core = LoadLibraryA("Core.dll");
	Engine = LoadLibraryA("Engine.dll");
	if (!Core || !Engine) return FALSE;
	const char* out = getenv("LOCKSTEP_OUT");
	if (out && *out) { Out = fopen(out, "wb"); if (Out) setvbuf(Out, 0, _IOFBF, 1 << 20); }
	Tracing = Env("LOCKSTEP_EVENTS", 1);
	CHILDREN = Env("LS_CHILDREN", 0x38); PROPSIZE = Env("LS_PROPSIZE", 0x3c);
	ARRAYDIM = Env("LS_ARRAYDIM", 0x34); ELEMSIZE = Env("LS_ELEMSIZE", 0x38);
	OFFSET = Env("LS_OFFSET", 0x48); BITMASK = Env("LS_BITMASK", 0x5c); GLEVEL = Env("LS_GLEVEL", 0x68);
	Names = (void*)((char*)Core + 0x1961f0);
	GObjects = (void*)((char*)Core + 0x19e628);
	GTimestampP = (int*)((char*)Core + 0xe5590);
	RandThunk = (char*)Core + 0x32ec; FrandThunk = (char*)Core + 0x1ebf;
	Rethunk(RandThunk, AppRand);
	Rethunk(FrandThunk, AppFrand);
	Rethunk((char*)Core + 0x1c08, Seconds);
	Rethunk((char*)Core + 0x33be, SystemTime);
	InitOld = Rethunk(GetProcAddress(Engine, "?Init@UEngine@@UAEXXZ"), OnInit);
	IsProbing = (ProbingFn)((char*)Core + 0x258b);
	ActorEventOld = Rethunk((char*)Engine + 0x2d74, ActorEvent);
	WalkMoveOld = Rethunk((char*)Engine + 0x254a, OnWalkMove);
	PointReachableOld = Rethunk((char*)Engine + 0x2bcb, OnPointReachable);
	TraceName = getenv("LOCKSTEP_TRACE");
	if (TraceName && !*TraceName) TraceName = 0;
	RowOf = Env("LOCKSTEP_ROW", -1); RowTick = Env("LOCKSTEP_ROWTICK", -1);
	DrawnName = getenv("LOCKSTEP_DRAWN");
	if (DrawnName && !*DrawnName) DrawnName = 0;
	FiledNames = getenv("LOCKSTEP_FILED");
	if (FiledNames && *FiledNames) AddActorOld = Rethunk((char*)Engine + 0x2027, OnAddActor);
	if (TraceName) MultiLineOld = Rethunk((char*)Engine + 0x2aa9, OnMultiLine);
	ActorTick = Rethunk((char*)Engine + 0x3daa, OnActorTick);
	LevelTickOld = Rethunk((char*)Engine + 0x1104, OnLevelTick);
	GameTickOld = Rethunk((char*)Engine + 0x379c, OnGameTick);
	LoadMapOld = Rethunk((char*)Engine + 0x33a5, OnLoadMap);
	return TRUE;
}
