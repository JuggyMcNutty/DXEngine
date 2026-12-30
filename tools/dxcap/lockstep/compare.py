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
 AIProfile.*|cycleIndex|BodyIndex|EventManager|Transition|Player|playingSoundId|SongSection|BlendAnim(Frame|Sequence|Rate|TweenRate|MinRate)\[0\]|lastPhoneme|nextPhoneme|AvgPhysicsTime|SpecialCostPtr|nextNavigationPoint|FrameRate)$''', re.X)


def path(p):
    return os.path.join(p, 'lockstep.txt') if os.path.isdir(p) else p


def maps(p):
    """Each map's ticks: a list of (name, [tick])."""
    out = []
    tick = None
    name = None
    obj = None
    pending = []; draws = []; moves = []
    with open(path(p), encoding='latin-1') as f:
        for line in f:
            c = line[0]
            line = line.rstrip('\n')
            if c == ' ':
                k, _, v = line[1:].partition(' ')
                obj[k] = v
            elif c in '=+':
                _, n, cls = line.split(' ')
                obj = {}
                tick['objs'].append((n, cls, c == '+', obj))
            elif c == 'E':
                pending.append(line[2:])
            elif c == 'V':
                moves.append(line[2:])
            elif c == 'R':
                draws.append(line[2:].lower())
            elif c == 'T':
                tick = {'n': int(line.split()[1]), 'count': int(line.split()[2]), 'objs': [], 'events': pending, 'draws': draws, 'moves': moves,
                        'first': int(line.split()[3])}
                pending = []; draws = []; moves = []
            elif c == '@':
                n = line[2:]
                if tick['n'] == 1 or not out or out[-1][0].lower() != n.lower():
                    out.append((n, []))
                out[-1][1].append(tick)
            elif c == 'L':
                pending = []; draws = []
    return out


def alias(ta, tb):
    """dxe's names made the original's: what each makes at one tick, by class
    and in the order of the level's list, is the same thing by another number
    (a class the original unloads between maps counts from 0 again)."""
    names = {}
    have = [set(), set()]
    for ka, kb in zip(ta, tb):
        new = []
        for i, k in enumerate((ka, kb)):
            now = {n.lower(): c for n, c, fresh, p in k['objs'] if fresh}
            new.append([(n, c) for n, c in now.items() if n not in have[i]])
            have[i] |= set(now)
        by = [collections.OrderedDict() for _ in new]
        for i, l in enumerate(new):
            for n, c in l:
                by[i].setdefault(c.lower(), []).append(n)
        for c, l in by[1].items():
            m = by[0].get(c, [])
            if l != m and len(l) == len(m):
                names.update((x, y) for x, y in zip(l, m) if x != y)
    if not names:
        return
    for k in tb:
        k['objs'] = [(names.get(n.lower(), n), c, f, {p: names.get(v.lower(), v) for p, v in d.items()}) for n, c, f, d in k['objs']]
        for w in ('events', 'draws', 'moves'):
            k[w] = [' '.join([names.get(l.split(' ', 1)[0].lower(), l.split(' ', 1)[0])] + l.split(' ', 1)[1:]) for l in k[w]]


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
    ap.add_argument('--each', action='store_true', help='every map of the run but the menu\'s')
    ap.add_argument('--actor'); ap.add_argument('--from', dest='frm', type=int, default=0)
    ap.add_argument('--to', type=int, default=10**9); ap.add_argument('--all', action='store_true')
    o = ap.parse_args()
    A, B = maps(o.a), maps(o.b)
    print('maps:', [(n, len(t)) for n, t in A], [(n, len(t)) for n, t in B])
    if o.map:
        A = [m for m in A if m[0].lower() == o.map.lower()]
        B = [m for m in B if m[0].lower() == o.map.lower()]
    if o.actor:
        alias(A[-1][1], B[-1][1])
        return actor(o, A[-1][1], B[-1][1])
    for (na, ta), (nb, tb) in list(zip(A, B))[-1:] if not o.each else zip(A, B):
        if na.lower() != nb.lower():
            print('the maps part: %s / %s' % (na, nb))
            break
        if na.lower() == 'dx':
            continue
        print('== ' + na)
        compare(o, ta, tb)


def compare(o, ta, tb):
    alias(ta, tb)
    sa, sb = {}, {}
    parted = {}           # actor -> (tick, class, {prop: (a, b)})
    evdiff = []
    rolled = {}
    groups = collections.OrderedDict()
    for ka, kb in zip(ta, tb):
        t = ka['n']
        if t > o.ticks:
            break
        dirty = {}
        for st, k in ((sa, ka), (sb, kb)):
            seen = set()
            for n, cls, fresh, props in k['objs']:
                n = n.lower()
                if fresh:
                    old = st.get(n)
                    st[n] = {'class': cls, 'p': dict(props)}
                    for p in props: dirty.setdefault(n, set()).add(p)
                    if old: 
                        for p in old['p']: dirty.setdefault(n, set()).add(p)
                else:
                    st[n]['p'].update(props)
                    for p in props: dirty.setdefault(n, set()).add(p)
        for n, props in dirty.items():
            if n in parted:
                continue
            a, b = sa.get(n), sb.get(n)
            if a is None or b is None:
                parted[n] = (t, (a or b)['class'], {'(only the %s has it)' % ('original' if a else 'dxe'): (None, None)})
            else:
                d = {}
                for p in props:
                    if IGNORE.match(p): continue
                    if p not in a['p'] or p not in b['p']:
                        continue
                    if not same(a['p'][p], b['p'][p], o.eps):
                        d[p] = (a['p'][p], b['p'][p])
                if not d: continue
                parted[n] = (t, a['class'], d)
        da, db = dict(d.split() for d in ka['draws']), dict(d.split() for d in kb['draws'])
        for n in list(da) + [n for n in db if n not in da]:
            if da.get(n) != db.get(n) and n not in rolled:
                rolled[n] = (t, da.get(n, '0'), db.get(n, '0'))
        ea, eb = ka['events'], kb['events']
        if [e.lower() for e in ea] != [e.lower() for e in eb]:
            evdiff.append(t)
    for n, (t, cls, d) in sorted(parted.items(), key=lambda x: x[1][0]):
        key = (cls, tuple(sorted({re.sub(r'\[\d+\]|\.[XYZ]$|\.(Pitch|Yaw|Roll)$', '', p) for p in d})))
        groups.setdefault(key, []).append((t, n, d))
    print('%d ticks; %d actors in the original, %d in dxe; %d parted; events apart in %d ticks, first %s' % (
        min(len(ta), len(tb)), len(sa), len(sb), len(parted), len(evdiff), evdiff[:5]))
    kinds = collections.OrderedDict()
    for ka, kb in zip(ta, tb):
        ea, eb = [collections.Counter(re.sub(r'\d+ ', ' ', e.lower()) for e in k['events']) for k in (ka, kb)]
        for e in sorted((ea - eb) | (eb - ea)):
            kinds.setdefault(('-' if (ea - eb)[e] else '+') + e, []).append(ka['n'])
    print('events the original alone (-) or dxe alone (+) sends: ' + '; '.join('%s x%d t%d' % (e, len(v), v[0]) for e, v in list(kinds.items())[:60]))
    print('first tick each drew other counts of random numbers: ' + '; '.join('%s t%d %s/%s' % (n, *v) for n, v in sorted(rolled.items(), key=lambda x: x[1][0])[:14]))
    print('actors at tick 1: %d from %d / %d from %d' % (ta[0]['count'], ta[0]['first'], tb[0]['count'], tb[0]['first']))
    for (cls, props), rows in list(groups.items())[:10**9 if o.all else o.top]:
        t, n, d = rows[0]
        some = '; '.join('%s %s / %s' % (p, show(a), show(b)) for p, (a, b) in list(sorted(d.items()))[:6])
        print('t%-4d %3dx %-24s %s: %s' % (t, len(rows), cls, n, some))


def actor(o, ta, tb):
    n = o.actor.lower()
    for ka, kb in zip(ta, tb):
        t = ka['n']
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
