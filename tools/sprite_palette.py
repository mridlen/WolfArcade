#!/usr/bin/env python3
"""
sprite_palette.py -- [WolfArcade] palette usage of Wolf3D sprite families.

Decodes the sprites in a VSWAP file, names them from a wadsrc lump map
(wl6map.txt etc.) and reports which palette entries each sprite family uses.
Used to pick the remap ranges for player skins: the entries a skin's uniform
uses, and which of those the other skins (and the guns, skin, hair) share.

  sprite_palette.py VSWAP.WL6 [--map wadsrc/static/wl6map.txt]
                    [--pal wadsrc/static/wolfpal.lmp]
                    [--families GARD,SSWV,OFFI,MTNT] [--sheets OUTDIR]
                    [--highlight GARD=205-223,OFFI=...]

--sheets writes a PNG per family (every frame, 4x) and, for families given
in --highlight, a copy with the given entries painted magenta so you can see
exactly which pixels a remap would touch.
"""

import argparse
import os
import re
import struct
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
WADSRC = os.path.join(HERE, '..', 'wadsrc', 'static')


def read_vswap(path):
	data = open(path, 'rb').read()
	chunks, spritestart, soundstart = struct.unpack_from('<3H', data, 0)
	offsets = struct.unpack_from('<%dI' % chunks, data, 6)
	lengths = struct.unpack_from('<%dH' % chunks, data, 6 + 4*chunks)
	sprites = []
	for i in range(spritestart, soundstart):
		sprites.append(data[offsets[i]:offsets[i]+lengths[i]] if offsets[i] else b'')
	return sprites


def decode_sprite(raw):
	"""64x64 grid of palette indices, None for transparent."""
	img = [[None]*64 for _ in range(64)]
	if len(raw) < 4:
		return img
	left, right = struct.unpack_from('<2H', raw, 0)
	colofs = struct.unpack_from('<%dH' % (right-left+1), raw, 4)
	for x, ofs in zip(range(left, right+1), colofs):
		while True:
			end, = struct.unpack_from('<h', raw, ofs)
			if end == 0:
				break
			src, start = struct.unpack_from('<2h', raw, ofs+2)
			for y in range(start//2, end//2):
				img[y][x] = raw[src + y]
			ofs += 6
	return img


def sprite_names(mappath):
	text = open(mappath).read()
	block = re.search(r'^sprites\s*\{(.*?)^\}', text, re.S | re.M).group(1)
	block = re.sub(r'/\*.*?\*/|//[^\n]*', '', block, flags=re.S)
	return re.findall(r'"([^"]+)"', block)


def parse_ranges(spec):
	out = set()
	for part in spec.split('+'):
		a, _, b = part.partition('-')
		out.update(range(int(a), int(b or a)+1))
	return out


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('vswap')
	ap.add_argument('--map', default=os.path.join(WADSRC, 'wl6map.txt'))
	ap.add_argument('--pal', default=os.path.join(WADSRC, 'wolfpal.lmp'))
	ap.add_argument('--families', default='GARD,SSWV,OFFI,MTNT')
	ap.add_argument('--sheets')
	ap.add_argument('--highlight', default='',
		help='FAM=a-b+c-d,... entries to paint magenta on the sheets')
	args = ap.parse_args()

	pal = open(args.pal, 'rb').read()
	rgb = [tuple(pal[i*3:i*3+3]) for i in range(256)]
	raws = read_vswap(args.vswap)
	names = sprite_names(args.map)
	if len(names) != len(raws):
		print('warning: %d names for %d sprites' % (len(names), len(raws)), file=sys.stderr)

	families = args.families.split(',')
	frames = {f: [] for f in families}
	counts = {f: Counter() for f in families}
	for name, raw in zip(names, raws):
		fam = name[:4]
		if fam in frames:
			img = decode_sprite(raw)
			frames[fam].append((name, img))
			counts[fam].update(p for row in img for p in row if p is not None)

	used_by = {}
	for f in families:
		for idx in counts[f]:
			used_by.setdefault(idx, []).append(f)

	for f in families:
		total = sum(counts[f].values())
		print('\n== %s: %d frames, %d pixels, %d distinct entries ==' % (f, len(frames[f]), total, len(counts[f])))
		print(' idx   count   %%     r   g   b   also in')
		for idx in sorted(counts[f]):
			r, g, b = rgb[idx]
			others = ','.join(o for o in used_by[idx] if o != f)
			print('%4d %7d %5.1f  %3d %3d %3d   %s' % (idx, counts[f][idx], 100.0*counts[f][idx]/total, r, g, b, others))

	if args.sheets:
		from PIL import Image
		os.makedirs(args.sheets, exist_ok=True)
		hl = {}
		for item in filter(None, args.highlight.split(',')):
			fam, _, spec = item.partition('=')
			hl[fam] = parse_ranges(spec)
		for f in families:
			for tag, mark in [('', set())] + ([('_hl', hl[f])] if f in hl else []):
				cols = 8
				rows = (len(frames[f]) + cols - 1)//cols
				sheet = Image.new('RGB', (cols*64, rows*64), (0, 96, 96))
				px = sheet.load()
				for n, (_, img) in enumerate(frames[f]):
					ox, oy = (n % cols)*64, (n//cols)*64
					for y in range(64):
						for x in range(64):
							p = img[y][x]
							if p is not None:
								px[ox+x, oy+y] = (255, 0, 255) if p in mark else rgb[p]
				sheet = sheet.resize((sheet.width*4, sheet.height*4), Image.NEAREST)
				sheet.save(os.path.join(args.sheets, '%s%s.png' % (f, tag)))


if __name__ == '__main__':
	main()
