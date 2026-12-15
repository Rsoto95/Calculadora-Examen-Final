"""(2026-12-15, owner: "una rockola que podas elegir la cancion de los ranked rooms") The jukebox's list of Smash songs,
made from the owner's own data.arc (13.0.5): every song of a stage playlist (runtime/hall_bgm.inc), with
  - the stream file's hash40 ("stream:/sound/bgm/bgm_<data_name0>.nus3audio"), the game's own id of the sound,
  - its title's message label number (msg_bgm "bgm_title_<name_id>": the game shows the title from the player's files),
  - its series' message label (msg_title, "tit_series_..."),
  - its length in ms (the OPUS header's sample count at 48 kHz).
Writes runtime/juke_songs.inc (the game) and tools/net/juke_songs.tsv (the lobby: id and length, to pick a song when
nobody asked for one). Numbers and labels only: no title, no sound of the game is copied.
  SSBU_ARC=<data.arc> python make_songs.py"""
import os, re, struct, sys, zlib
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'nro'))
import arc_extract, arc_stream

def h40(s): s = s.lower().encode(); return (len(s) << 32) | zlib.crc32(s)

def prc(d):
    assert d[:8] == b'paracobn'
    hs, rs = struct.unpack_from('<II', d, 8)
    hashes = [struct.unpack_from('<Q', d, 0x10 + i * 8)[0] for i in range(hs // 8)]
    rb = 0x10 + hs
    def val(o):
        t = d[o]
        fmt = {1: '<?', 2: '<b', 3: '<B', 4: '<h', 5: '<H', 6: '<i', 7: '<I', 8: '<f'}
        if t in fmt: return struct.unpack_from(fmt[t], d, o + 1)[0]
        if t == 9: return hashes[struct.unpack_from('<I', d, o + 1)[0]]
        if t == 10:
            so, = struct.unpack_from('<I', d, o + 1); e = d.index(b'\0', rb + so); return d[rb + so:e].decode('utf-8', 'replace')
        if t == 11:
            n, = struct.unpack_from('<I', d, o + 1)
            return [val(o + struct.unpack_from('<I', d, o + 5 + i * 4)[0]) for i in range(n)]
        if t == 12:
            n, ro = struct.unpack_from('<II', d, o + 1)
            out = {}
            for i in range(n):
                hi, off = struct.unpack_from('<II', d, rb + ro + i * 8)
                out[hashes[hi]] = val(o + off)
            return out
        raise ValueError(t)
    return val(rb + rs)

def msbt_labels(d):
    E = '<' if d[8:10] == b'\xff\xfe' else '>'
    nsec, = struct.unpack_from(E + 'H', d, 0x0e)
    p, names = 0x20, set()
    for _ in range(nsec):
        mg, size = d[p:p + 4], struct.unpack_from(E + 'I', d, p + 4)[0]
        b = p + 0x10
        if mg == b'LBL1':
            n, = struct.unpack_from(E + 'I', d, b)
            for i in range(n):
                cnt, off = struct.unpack_from(E + 'II', d, b + 4 + i * 8)
                q = b + off
                for _ in range(cnt):
                    l = d[q]; names.add(d[q + 1:q + 1 + l].decode('ascii')); q += 1 + l + 4
        p = (b + size + 15) & ~15
    return names

def main():
    arc = arc_extract.Arc()
    st = arc_stream.Streams(arc)
    sidx = {}
    for i in range(st.n):
        h, flags, size, off = st.entry(i)
        sidx[h] = (size, off)
    K = h40
    bgm = prc(arc.get('ui/param/database/ui_bgm_db.prc'))
    gt = {r[K('ui_gametitle_id')]: r for r in prc(arc.get('ui/param/database/ui_gametitle_db.prc'))[K('db_root')]}
    se = {r[K('ui_series_id')]: r[K('name_id')] for r in prc(arc.get('ui/param/database/ui_series_db.prc'))[K('db_root')]}
    sets = {r[K('stream_set_id')]: r for r in bgm[K('stream_set')]}
    infos = {r[K('info_id')]: r for r in bgm[K('assigned_info')]}
    props = {r[K('stream_id')]: r for r in bgm[K('stream_property')]}
    root = bgm[K('db_root')]
    titles = msbt_labels(arc.get('ui/message/msg_bgm.msbt', 2))
    stl = msbt_labels(arc.get('ui/message/msg_title.msbt', 2))
    inc = open(os.path.join(HERE, '..', '..', 'runtime', 'hall_bgm.inc'), encoding='utf-8').read()
    ids = [int(x, 16) for x in re.findall(r'0x([0-9a-f]{16})ull', inc)]
    series, songs, seen = [], [], set()
    def series_label(nid):
        for c in ('tit_series_' + nid, 'tit_series_snd_' + nid, 'tit_' + nid, 'tit_e_' + nid):
            if c in stl: return c
        return 'tit_series_snd_etc'
    skipped = 0
    for v in ids:
        r = root[(v >> 40) & 0xffff]
        assert r[K('ui_bgm_id')] == v & 0xffffffffff
        try:
            sset = sets[r[K('stream_set_id')]]; info = infos[sset[K('info0')]]; prop = props[info[K('stream_id')]]
        except KeyError:
            skipped += 1; continue
        name = prop[K('data_name0')]
        path = 'stream:/sound/bgm/bgm_%s.nus3audio' % name
        sh = K(path)
        lab = 'bgm_title_' + r[K('name_id')]
        if sh in seen or sh not in sidx or lab not in titles:
            skipped += 1; continue
        size, off = sidx[sh]
        arc.f.seek(off); head = arc.f.read(min(size, 4096))
        p = 8; pack = None
        while p + 8 <= len(head):            # NUS3 chunks: ADOF gives the sound's offset in the file
            m = head[p:p + 4]
            if m == b'NUS3': p += 8; continue
            if m == b'AUDI': n, = struct.unpack_from('<I', head, p + 8); p += 12 + n; continue
            sz, = struct.unpack_from('<I', head, p + 4)
            if m == b'ADOF': pack, = struct.unpack_from('<I', head, p + 8)
            if m == b'PACK': break
            p += 8 + sz
        if pack is None: skipped += 1; continue
        arc.f.seek(off + pack); o = arc.f.read(0x30)
        if o[:4] != b'OPUS': skipped += 1; continue
        samples, ch = struct.unpack_from('>II', o, 8)
        if ch not in (1, 2) or samples < 48000 * 10: skipped += 1; continue
        g = gt.get(r[K('ui_gametitle_id')])
        snid = se.get(g[K('ui_series_id')], 'etc') if g else 'etc'
        sl = series_label(snid)
        if sl not in series: series.append(sl)
        seen.add(sh)
        songs.append((sh, r[K('name_id')], series.index(sl), samples * 1000 // 48000))
    out = os.path.join(HERE, '..', '..', 'runtime', 'juke_songs.inc')
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('/* (2026-12-15, generated by tools/juke/make_songs.py from ui_bgm_db / ui_gametitle_db / ui_series_db, 13.0.5) the\n'
                ' * jukebox\'s Smash songs: stream file hash40, msg_bgm "bgm_title_<n>" number, series (k_juke_series: msg_title labels),\n'
                ' * length in ms. Numbers and labels only: titles and sound come from the player\'s own data.arc. %d songs. */\n' % len(songs))
        f.write('static const char *const k_juke_series[%d] = {\n' % len(series))
        for i in range(0, len(series), 4):
            f.write('    ' + ' '.join('"%s",' % s for s in series[i:i + 4]) + '\n')
        f.write('};\nstatic const struct { uint64_t stream; char title[8]; uint8_t series; uint32_t ms; } k_juke_songs[%d] = {\n' % len(songs))
        for s in songs:
            f.write('    {0x%010xull, "%s", %d, %d},\n' % s)
        f.write('};\n')
    with open(os.path.join(HERE, '..', 'net', 'juke_songs.tsv'), 'w', encoding='utf-8', newline='\n') as f:
        for s in songs:
            f.write('%010x\t%d\n' % (s[0], s[3]))
    print('%d songs, %d series, %d skipped' % (len(songs), len(series), skipped))

if __name__ == '__main__':
    main()
