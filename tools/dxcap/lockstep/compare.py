#!/usr/bin/env python3
"""Two lockstep files, the original's and DXEngine's, compared tick by tick
(docs/DEVELOPMENT.md, lockstep).

  compare.py <original run or lockstep.txt> <dxe run or lockstep.txt>
             [--map NAME] [--each] [--ticks N] [--top N] [--all] [--actor NAME [--from T] [--to T]]

For each actor, the first tick any of its properties parts, a float by more
than --eps of its size; grouped by that first tick's class and properties,
the earliest first. --actor prints one actor's changes, both engines' side
by side, with its events. Object names of the engine's own and the
properties only one engine keeps are passed over (IGNORE).
"""
import argparse, collections, os, re, struct, sys

IGNORE = re.compile(r'''^(ColLocation\.[XYZ]|LightDataPtr|MeshDataPtr|NetTag|OtherTag|ActorCollisionTag|ActorTag|FootRegion\.iLeaf|
 HeadRegion\.iLeaf|Region\.iLeaf|LatentActor|CollisionTag|LightingTag|ExtraTag|SpecialTag|XLevel|RenderInterface|
 RenderIteratorClass|ObjectInternal.*|StateFrame|Class|Name|Outer|ObjectFlags|bTicked|bLightChanged|bDynamicLight|
 LODBias|Touching.*ZZ|TimeStamp|Millisecond|Second|Minute|Hour|Day|DayOfWeek|Month|Year|EngineVersion|MinNetVersion|
 AIProfile.*|cycleIndex|BodyIndex|EventManager|Transition|Player|(currentBarks\[\d\]\.)?playingSoundId|bFirstFrame|LastRenderedTime|actorList.*|ConActorsBound.*|FoodIndex|mpPickupAmmoCount|SongSection|BlendAnim(Frame|Sequence|Rate|TweenRate|MinRate)\[0\]|lastPhoneme|nextPhoneme|AvgPhysicsTime|SpecialCostPtr|nextNavigationPoint|FrameRate)$''', re.X)


def path(p):
    return os.path.join(p, 'lockstep.txt') if os.path.isdir(p) else p


def ticks(p):
    """The file's ticks one at a time, each with its map's name: a run's file
    is gigabytes, never held whole."""
    intern = sys.intern
    tick = obj = None
    events, draws, moves = [], [], []
    with open(path(p), encoding='latin-1') as f:
        for line in f:
            c = line[0]
            if c == ' ':
                if obj is not None and line[-1] == '\n':
                    k, _, v = line[1:-1].partition(' ')
                    obj[intern(k)] = v
                continue
            line = line.rstrip('\n')
            if c in '=+':
                _, n, cls = line.split(' ')
                obj = {}
                tick['objs'].append((intern(n), intern(cls), c == '+', obj))
            elif c == 'E':
                events.append(line[2:])
            elif c == 'V':
                moves.append(line[2:])
            elif c == 'R':
                draws.append(line[2:].lower())
            elif c == 'T':
                if tick is not None:
                    yield tick
                w = line.split()
                tick = {'n': int(w[1]), 'count': int(w[2]), 'first': int(w[3]), 'map': '', 'objs': [],
                        'events': events, 'draws': draws, 'moves': moves}
                events, draws, moves = [], [], []
            elif c == '@':
                tick['map'] = line[2:]
            elif c == 'L':
                if tick is not None:
                    yield tick
                    tick = None
                events, draws, moves = [], [], []
    if tick is not None:
        yield tick


def pairs(a, b):
    """The two files' ticks side by side, map by map: (map, [the pairs'
    iterator]); a map one engine ticks longer has its last ticks passed over."""
    A, B = ticks(a), ticks(b)
    na, nb = next(A, None), next(B, None)
    while na is not None and nb is not None:
        name = na['map']
        if name.lower() != nb['map'].lower():
            print('the maps part: %s / %s' % (name, nb['map']))
            return
        state = {}

        def walk():
            nonlocal na, nb
            last = 0
            while na is not None and nb is not None and na['n'] == nb['n'] and na['n'] > last:
                last = na['n']
                x, y = na, nb
                na, nb = next(A, None), next(B, None)
                yield x, y
            for it, get in ((A, 0), (B, 1)):
                t = nb if get else na
                while t is not None and t['n'] > last:
                    last_n = t['n']
                    t = next(it, None)
                    if t is not None and t['n'] <= last_n:
                        break
                if get: nb = t
                else: na = t

        w = walk()
        yield name, w
        for _ in w:
            pass


class Alias:
    """dxe's names made the original's: what each makes at one tick, by class
    and in the order of the level's list, is the same thing by another number
    (a class the original unloads between maps counts from 0 again)."""

    def __init__(self):
        self.names = {}
        self.have = [set(), set()]

    def tick(self, ka, kb):
        by = []
        for i, k in enumerate((ka, kb)):
            now, says = {}, {}
            for n, c, fresh, p in k['objs']:
                if fresh and n.lower() not in self.have[i]:
                    now[n.lower()] = c
                    # A goal's or a note's by what it says: the object
                    # table's order is each engine's own
                    says[n.lower()] = p.get('goalName', '') + p.get('Text', p.get('text', '')) if c in ('DeusExGoal', 'DeusExNote') else ''
            self.have[i] |= set(now)
            d = collections.OrderedDict()
            for n in sorted(now, key=lambda x: says[x]):
                d.setdefault(now[n].lower(), []).append(n)
            by.append(d)
        for c, l in by[1].items():
            m = by[0].get(c, [])
            if len(l) == len(m):
                for x, y in zip(l, m):
                    if x != y: self.names[x] = y
                    else: self.names.pop(x, None)
        names = self.names
        if not names:
            return
        kb['objs'] = [(names.get(n.lower(), n), c, f, {p: names.get(v.lower(), v) for p, v in d.items()}) for n, c, f, d in kb['objs']]
        for w in ('events', 'draws', 'moves'):
            out = []
            for l in kb[w]:
                n, _, rest = l.partition(' ')
                out.append(names.get(n.lower(), n) + ' ' + rest)
            kb[w] = out


TEXT = re.compile(r'(Description|Label|[Mm]sg\w*|ItemName|ItemArticle|DragToUpgrade|CanOnlyBeOne\w*|FamiliarName|UnfamiliarName|Title\w*|Text|\w*[Mm]essage\w*|\w*String|\w*Label\w*|\w*Str|\w*Name)(\[\d+\])?(~\d+)?$')


def flt(v):
    return struct.unpack('>f', bytes.fromhex(v))[0]


HEX = re.compile(r'^[0-9a-f]{8}$')


def same(a, b, eps):
    if a == b:
        return True
    if a is None or b is None:
        return False
    if a.lower() == b.lower():
        return True
    if HEX.match(a) and HEX.match(b):
        x, y = flt(a), flt(b)
        return abs(x - y) <= eps * max(1.0, abs(x), abs(y))
    return False


def show(v):
    if v is not None and HEX.match(v):
        return '%.6g' % flt(v)
    return str(v)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('a'); ap.add_argument('b')
    ap.add_argument('--map'); ap.add_argument('--ticks', type=int, default=10**9)
    ap.add_argument('--top', type=int, default=40); ap.add_argument('--eps', type=float, default=1e-4)
    ap.add_argument('--each', action='store_true', help='every map (as without it)')
    ap.add_argument('--no-text', dest='text', action='store_false', help='the names, labels and descriptions passed over (a mod\'s own .int files)')
    ap.add_argument('--memory', type=int, default=4, help='GB it may take, 0 for no limit')
    ap.add_argument('--actor'); ap.add_argument('--from', dest='frm', type=int, default=0)
    ap.add_argument('--to', type=int, default=10**9); ap.add_argument('--all', action='store_true')
    o = ap.parse_args()
    if o.memory:
        import resource
        resource.setrlimit(resource.RLIMIT_AS, (o.memory << 30, o.memory << 30))
    for name, walk in pairs(o.a, o.b):
        if name.lower() == 'dx' or (o.map and name.lower() != o.map.lower()):
            continue
        print('== ' + name)
        (actor if o.actor else compare)(o, walk)
        sys.stdout.flush()


def compare(o, walk):
    alias = Alias()
    sa, sb = {}, {}
    parted = {}           # actor -> (tick, class, {prop: (a, b)})
    evdiff, rolled, kinds = [], {}, collections.OrderedDict()
    groups = collections.OrderedDict()
    count = 0
    heads = ''
    for ka, kb in walk:
        t = ka['n']
        if t > o.ticks:
            break
        count += 1
        if count == 1:
            heads = 'actors at tick 1: %d from %d / %d from %d' % (ka['count'], ka['first'], kb['count'], kb['first'])
        alias.tick(ka, kb)
        dirty = {}
        for st, k in ((sa, ka), (sb, kb)):
            for n, cls, fresh, props in k['objs']:
                n = n.lower()
                if fresh:
                    old = st.get(n)
                    st[n] = {'class': cls, 'p': props}
                    dirty.setdefault(n, set()).update(props)
                    if old:
                        dirty[n].update(old['p'])
                else:
                    if n not in st:
                        st[n] = {'class': cls, 'p': {}}
                    st[n]['p'].update(props)
                    dirty.setdefault(n, set()).update(props)
        for n, props in dirty.items():
            if n in parted:
                continue
            a, b = sa.get(n), sb.get(n)
            if a is None or b is None:
                parted[n] = (t, (a or b)['class'], {'(only the %s has it)' % ('original' if a else 'dxe'): (None, None)})
                continue
            # The beam's and the smoke's drawing cursor
            if a['class'] in ('LaserProxy', 'ParticleProxy'):
                continue
            pa, pb = a['p'], b['p']
            d = {}
            for p in props:
                x, y = pa.get(p), pb.get(p)
                if x is None or y is None or x == y or IGNORE.match(p) or (not o.text and TEXT.match(p)):
                    continue
                # What a pawn holds loses its turn in the original as it is
                # first drawn in its hands
                if p.startswith('Rotation.') and pa.get('bFirstFrame') != pb.get('bFirstFrame'):
                    continue
                if not same(x, y, o.eps):
                    d[p] = (x, y)
            if d:
                parted[n] = (t, a['class'], d)
        da, db = dict(d.split() for d in ka['draws']), dict(d.split() for d in kb['draws'])
        for n in list(da) + [n for n in db if n not in da]:
            if da.get(n) != db.get(n) and n not in rolled:
                rolled[n] = (t, da.get(n, '0'), db.get(n, '0'))
        ea, eb = [e.lower() for e in ka['events']], [e.lower() for e in kb['events']]
        if t > 1 and ea != eb:
            evdiff.append(t)
            ca, cb = [collections.Counter(re.sub(r'\d+ ', ' ', e) for e in l) for l in (ea, eb)]
            for e in sorted((ca - cb) | (cb - ca)):
                k = kinds.setdefault(('-' if (ca - cb)[e] else '+') + e, [0, t])
                k[0] += 1
    for n, (t, cls, d) in sorted(parted.items(), key=lambda x: x[1][0]):
        key = (cls, tuple(sorted({re.sub(r'\[\d+\]|\.[XYZ]$|\.(Pitch|Yaw|Roll)$', '', p) for p in d})))
        groups.setdefault(key, []).append((t, n, d))
    print('%d ticks; %d actors in the original, %d in dxe; %d parted; events apart in %d ticks, first %s' % (
        count, len(sa), len(sb), len(parted), len(evdiff), evdiff[:5]))
    print('events the original alone (-) or dxe alone (+) sends: ' + '; '.join('%s x%d t%d' % (e, n, t) for e, (n, t) in list(kinds.items())[:60]))
    print('first tick each drew other counts of random numbers: ' + '; '.join('%s t%d %s/%s' % (n, *v) for n, v in sorted(rolled.items(), key=lambda x: x[1][0])[:14]))
    print(heads)
    for (cls, props), rows in list(groups.items())[:10**9 if o.all else o.top]:
        t, n, d = rows[0]
        some = '; '.join('%s %s / %s' % (p, show(a), show(b)) for p, (a, b) in list(sorted(d.items()))[:6])
        print('t%-4d %3dx %-24s %s: %s' % (t, len(rows), cls, n, some))


def actor(o, walk):
    n = o.actor.lower()
    alias = Alias()
    for ka, kb in walk:
        t = ka['n']
        alias.tick(ka, kb)
        if t < o.frm or t > o.to:
            continue
        pa = {}; pb = {}
        for st, k in ((pa, ka), (pb, kb)):
            for m, cls, fresh, props in k['objs']:
                if m.lower() == n: st.update(props)
        ea = [e.split(' ', 1)[1] for e in ka['events'] if e.lower().startswith(n + ' ')]
        eb = [e.split(' ', 1)[1] for e in kb['events'] if e.lower().startswith(n + ' ')]
        if ea or eb:
            print('t%d %s events %s / %s' % (t, '  ' if ea == eb else '**', ea, eb))
        for who, k in (('original', ka), ('dxe', kb)):
            for m in k['moves']:
                if m.lower().startswith(n + ' '): print('t%d    %s: %s' % (t, who, m.split(' ', 1)[1]))
        for p in sorted(set(pa) | set(pb)):
            if IGNORE.match(p): continue
            a, b = pa.get(p), pb.get(p)
            print('t%d %s %s %s / %s' % (t, '  ' if a is not None and b is not None and same(a, b, o.eps) else '**', p, show(a) if a is not None else '=', show(b) if b is not None else '='))


main()
