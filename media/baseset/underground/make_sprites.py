#!/usr/bin/env python3
"""
Makes ../underground.grf: the graphics of rock, tunnels, viaducts and metro stations.

Everything is drawn by this script; no artwork is copied. Run it from any folder after a change:
    python make_sprites.py [preview.png]
It needs numpy, and Pillow for the preview. The order of the sprites has to match the constants
SPR_UG_* in src/table/sprites.h.
"""
import pathlib
import re
import struct
import sys

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[2]
TILE = 16
rng = np.random.default_rng(7)

# ---- Palette -------------------------------------------------------------------------------------
text = (ROOT / 'src/table/palettes.h').read_text(encoding='utf-8')
triples = re.findall(r'M\(\s*(\d+),\s*(\d+),\s*(\d+)\)', text)[:214]
PAL = np.zeros((256, 3))
PAL[1:215] = np.array(triples, dtype=float)  # Index 0 is see-through; the animated colours are not used.
usable = np.array([i for i in range(1, 215) if not 198 <= i <= 205])  # No company or animated colours.
COMPANY = range(198, 206)


def nearest(rgb, among=usable):
	"""Palette index of the closest colours."""
	d = ((rgb[..., None, :] - PAL[among]) ** 2 * np.array([.30, .59, .11])).sum(-1)
	return among[d.argmin(-1)]


# Earth in browns only and rock in greys only: else dark earth turns green, and dark rock purple.
R, G, B = PAL[usable].T
BROWNS = usable[(R - G >= 14) & (R - G <= 48) & (G - B >= 10) & (G - B <= 48)]
GREYS = usable[np.maximum(np.maximum(abs(R - G), abs(G - B)), abs(R - B)) <= 6]
SLATES = np.concatenate([GREYS, np.arange(16, 24)])
ROCK_COLOURS = [BROWNS, GREYS, SLATES]


def noise(shape, scale, amount):
	"""Smooth noise that repeats, so tiles join."""
	h, w = shape
	gh, gw = max(1, h // scale), max(1, w // scale)
	g = rng.normal(0, 1, (gh, gw))
	y = np.arange(h) / h * gh
	x = np.arange(w) / w * gw
	y0, x0 = y.astype(int), x.astype(int)
	fy, fx = (y - y0)[:, None], (x - x0)[None]
	a = g[y0 % gh][:, x0 % gw]
	b = g[y0 % gh][:, (x0 + 1) % gw]
	c = g[(y0 + 1) % gh][:, x0 % gw]
	d = g[(y0 + 1) % gh][:, (x0 + 1) % gw]
	return ((a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy) * amount


# ---- Drawing: 3D faces, seen like the game does ---------------------------------------------------
class Canvas:
	"""Picture around the northern corner of a tile. 0 is see-through."""
	W, H, OX, OY = 160, 160, 80, 90

	def __init__(self):
		self.idx = np.zeros((self.H, self.W), np.uint8)

	def face(self, p, u, v, fn):
		"""Paint the parallelogram p + s*u + t*v, with 0 <= s, t < 1. fn(s, t) gives RGB or indices."""
		def proj(q):
			return np.array([(q[1] - q[0]) * 2.0, q[0] + q[1] - q[2]])
		p, u, v = proj(np.array(p, float)), proj(np.array(u, float)), proj(np.array(v, float))
		det = u[0] * v[1] - u[1] * v[0]
		if abs(det) < 1e-9:
			return
		ys, xs = np.mgrid[0:self.H, 0:self.W]
		dx, dy = xs + .5 - self.OX - p[0], ys + .5 - self.OY - p[1]
		s = (dx * v[1] - dy * v[0]) / det
		t = (dy * u[0] - dx * u[1]) / det
		m = (s >= 0) & (s < 1) & (t >= 0) & (t < 1)
		if not m.any():
			return
		c = fn(s[m], t[m])
		self.idx[m] = nearest(c) if c.ndim == 2 else c

	def crop(self):
		"""Sprite data: width, height, offsets, pixels."""
		ys, xs = np.nonzero(self.idx)
		if len(ys) == 0:
			return 1, 1, 0, 0, np.zeros((1, 1), np.uint8)
		t, b, l, r = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
		return r - l, b - t, l - self.OX, t - self.OY, self.idx[t:b, l:r]


def flat(rgb, grain=5, shade=1.0):
	"""One colour with a little grain."""
	base = np.array(rgb, float) * shade
	return lambda s, t: np.clip(base + rng.normal(0, grain, s.shape)[:, None], 0, 255)


def index(i):
	return lambda s, t: np.full(s.shape, i, np.uint8)


def box(c, x0, y0, z0, x1, y1, z1, rgb, grain=4):
	"""The three visible faces of a box."""
	c.face((x0, y0, z1), (x1 - x0, 0, 0), (0, y1 - y0, 0), flat(rgb, grain, 1.1))
	c.face((x1, y0, z0), (0, y1 - y0, 0), (0, 0, z1 - z0), flat(rgb, grain, .62))  # Faces SW.
	c.face((x0, y1, z0), (x1 - x0, 0, 0), (0, 0, z1 - z0), flat(rgb, grain, .82))  # Faces SE.


def tile_mask():
	"""The pixels of a flat ground tile of the game: 64x31."""
	m = np.zeros((31, 64), bool)
	for r in range(31):
		half = 2 * (r + 1) if r < 16 else 2 * (31 - r)
		m[r, 32 - half:32 + half] = True
	return m


MASK = tile_mask()


def ground(tex, among=usable):
	"""A flat ground tile from a texture function of (x, y) in 0..16."""
	ys, xs = np.mgrid[0:31, 0:64]
	sx, sy = xs - 31.5, ys + .5
	x, y = np.clip((sy - sx / 2) / 2, 0, 15.99), np.clip((sy + sx / 2) / 2, 0, 15.99)
	out = tex(x, y)
	if out.ndim == 3:
		out = nearest(out, among)
	return 64, 31, -31, 0, np.where(MASK, out, 0).astype(np.uint8)


sprites = []


def add(s):
	sprites.append(s.crop() if isinstance(s, Canvas) else s)


names = {}


def group(name):
	names[name] = len(sprites)


# ---- Rock ----------------------------------------------------------------------------------------
STRATA = [np.array([114, 92, 66.]), np.array([112, 112, 114.]), np.array([78, 80, 88.])]  # Earth, rock, deep stone.
LIGHT = [.60, .75, .90, 1.10]
SIZE = 64
rock_tex = noise((SIZE, SIZE), 16, 7) + noise((SIZE, SIZE), 6, 8) + noise((SIZE, SIZE), 2, 6)
cracks = np.abs(noise((SIZE, SIZE), 9, 1))
rock_tex -= np.where(cracks < .05, 16, 0)


def sample(tex, x, y):
	return tex[(y / TILE * SIZE).astype(int) % SIZE, (x / TILE * SIZE).astype(int) % SIZE]


group('ROCK')
for base, colours in zip(STRATA, ROCK_COLOURS):
	for light in LIGHT:
		add(ground(lambda x, y: np.clip((base + sample(rock_tex, x, y)[..., None]) * light, 0, 255), colours))

group('CAVERN')  # The floor of what was dug out: flat and swept.
for base, colours in zip(STRATA, ROCK_COLOURS):
	add(ground(lambda x, y: np.clip(base * .45 + 62 + rng.normal(0, 4, x.shape)[..., None], 0, 255), colours))

group('FOOTPRINT')  # Dark stripes over rock with something on the surface above it.
add(ground(lambda x, y: np.where(((x + y) % 4) < 1.0, 1, 0)))

group('DEPOSIT')
for lump, shine in (((26, 26, 30), (92, 92, 104)), ((150, 74, 34), (222, 142, 84))):
	c = Canvas()
	r2 = np.random.default_rng(11)
	for _ in range(17):
		x, y = r2.uniform(1, 13, 2)
		w, d, h = r2.uniform(1.2, 2.6), r2.uniform(1.2, 2.6), r2.uniform(.8, 2.2)
		box(c, x, y, 0, x + w, y + d, h, lump, 6)
		c.face((x + .3, y + .3, h), (.7, 0, 0), (0, .7, 0), flat(shine, 4))
	c.idx[:c.OY] = 0
	add(c)

# Walls stand behind what was dug out; in front there is only the edge of the rock.
WALL = 13


def rock_face(base, height, shade):
	def fn(s, t):
		h = t * height
		c = base * shade * (.62 + .5 * t)[:, None] + (sample(rock_tex, s * TILE, h) * .9)[:, None]
		c[h > height - 1.2] = base * 1.35
		return np.clip(c, 0, 255)
	return fn


group('WALL_NE')
for base in STRATA:
	c = Canvas()
	c.face((0, 0, 0), (0, TILE, 0), (0, 0, WALL), rock_face(base, WALL, .78))
	add(c)
group('WALL_NW')
for base in STRATA:
	c = Canvas()
	c.face((0, 0, 0), (TILE, 0, 0), (0, 0, WALL), rock_face(base, WALL, 1.0))
	add(c)
group('LIP_SW')
for base in STRATA:
	c = Canvas()
	box(c, 15.2, 0, 0, 16, TILE, 2, base * 1.1)
	add(c)
group('LIP_SE')
for base in STRATA:
	c = Canvas()
	box(c, 0, 15.2, 0, TILE, 16, 2, base * 1.1)
	add(c)

group('LAMP_NE')
c = Canvas()
box(c, 0, 7, 8.5, .8, 9, 10.5, (252, 240, 150), 0)
c.face((.8, 6.4, 6), (0, 3.2, 0), (0, 0, 2.4), flat((200, 176, 110), 10))
add(c)
group('LAMP_NW')
c = Canvas()
box(c, 7, 0, 8.5, 9, .8, 10.5, (252, 240, 150), 0)
c.face((6.4, .8, 6), (3.2, 0, 0), (0, 0, 2.4), flat((210, 186, 118), 10))
add(c)

# ---- Shadows: for every slope the whole tile, its half to the SE, and its half to the NW ------------
group('SHADOW')


def corner_heights(sprite):
	"""Heights of the corners W, S, E, N for the ground sprites, in the order of SlopeToSpriteOffset()."""
	if sprite < 15:
		return [8 * bool(sprite & bit) for bit in (1, 2, 4, 8)]
	low = {15: 1, 16: 3, 17: 2, 18: 0}[sprite]  # Steep: which corner is lowest.
	h = [8, 8, 8, 8]
	h[(low + 2) % 4] = 16
	h[low] = 0
	return h


def shadow(heights, x0, x1, y0, y1):
	w, s, e, n = heights  # W: x=16,y=0. S: x=16,y=16. E: x=0,y=16. N: x=0,y=0.
	c = Canvas()
	ys, xs = np.mgrid[0:8 * TILE, 0:8 * TILE] / 8.0 + 1 / 16
	m = (xs >= x0) & (xs < x1) & (ys >= y0) & (ys < y1)
	fx, fy = xs / TILE, ys / TILE
	z = n * (1 - fx) * (1 - fy) + w * fx * (1 - fy) + e * (1 - fx) * fy + s * fx * fy
	px = np.floor((ys - xs) * 2 + c.OX).astype(int)
	py = np.floor(xs + ys - z + c.OY).astype(int)
	c.idx[py[m], px[m]] = 1
	# Single holes from rounding.
	f = c.idx
	f[1:-1, 1:-1] |= ((f[1:-1, :-2] & f[1:-1, 2:]) | (f[:-2, 1:-1] & f[2:, 1:-1]))
	return c


for sprite in range(19):
	h = corner_heights(sprite)
	for region in ((0, 16, 0, 16), (0, 16, 8, 16), (0, 16, 0, 8)):
		add(shadow(h, *region))

# ---- Viaducts ------------------------------------------------------------------------------------
CONCRETE, STEEL, BRICK = np.array([176, 176, 170.]), np.array([96, 112, 128.]), np.array([164, 84, 60.])
STYLES = [CONCRETE, STEEL, BRICK]
FASCIA = 5  # How thick the deck is.


def deck_tex(style):
	def fn(x, y):
		g = rng.normal(0, 4, x.shape)[..., None]
		if style == 0:
			c = np.full(x.shape + (3,), 1.) * CONCRETE * .84 + g
			c = np.where(((x % 8) < .4)[..., None] | ((y % 8) < .4)[..., None], c * .86, c)
		elif style == 1:
			c = np.full(x.shape + (3,), 1.) * STEEL * .82 + g
			c = np.where(((x % 2) < .5)[..., None] ^ ((y % 2) < .5)[..., None], c * 1.25, c)
		else:
			c = np.full(x.shape + (3,), 1.) * np.array([150, 132, 112.]) + g * 2
		return np.clip(c, 0, 255)
	return fn


def side_tex(style, length, height, shade):
	"""The side of a deck or a ramp; t goes up."""
	def fn(s, t):
		x, h = s * length, t * height
		c = np.ones(s.shape + (3,)) * STYLES[style] * shade + rng.normal(0, 3, s.shape)[:, None]
		if style == 1:  # A truss: beams with dark between them.
			k = height if height < 7 else 6
			beam = (h < 1.1) | (h > height - 1.1) | (np.abs((x % 8) / 4 - 1 - ((h % k) / k)) < .22) | (np.abs(1 - (x % 8) / 4 - ((h % k) / k)) < .22)
			c = np.where(beam[:, None], c * 1.15, c * .42)
		elif style == 2:  # Bricks.
			row = np.floor(h / 1.6)
			joint = (h % 1.6 < .5) | ((x + row * 1.5) % 3 < .4)
			c = np.where(joint[:, None], c * .72, c)
			c[h > height - 1.2] = np.array([196, 188, 172.]) * shade
		else:
			c[h > height - 1.1] *= 1.14
			c[h < 1] *= .8
		return np.clip(c, 0, 255)
	return fn


group('DECK')
for style in range(3):
	add(ground(deck_tex(style)))


def rail(c, style, a, b, z0, z1, shade):
	"""A parapet from a to b, both (x, y), whose foot goes from z0 to z1."""
	d = (b[0] - a[0], b[1] - a[1], z1 - z0)
	if style == 1:
		c.face((*a, z0 + 2.6), d, (0, 0, 1.2), flat(STEEL, 3, shade * 1.5))
		for i in range(5):
			f = (i + .1) / 5
			c.face((a[0] + d[0] * f, a[1] + d[1] * f, z0 + d[2] * f), (d[0] * .05, d[1] * .05, d[2] * .05), (0, 0, 3), flat(STEEL, 3, shade * 1.3))
	else:
		top = np.array([206, 198, 182.]) if style == 2 else CONCRETE * 1.15
		c.face((*a, z0), d, (0, 0, 3), flat(STYLES[style], 4, shade))
		c.face((*a, z0 + 2.5), d, (0, 0, 1.1), flat(top, 3, shade * 1.1))


group('EDGE_NE')
for style in range(3):
	c = Canvas()
	rail(c, style, (0, 0), (0, 16), 0, 0, .72)
	add(c)
group('EDGE_NW')
for style in range(3):
	c = Canvas()
	rail(c, style, (0, 0), (16, 0), 0, 0, .92)
	add(c)
group('EDGE_SW')
for style in range(3):
	c = Canvas()
	c.face((16, 0, -FASCIA), (0, 16, 0), (0, 0, FASCIA), side_tex(style, 16, FASCIA, .66))
	rail(c, style, (16, 0), (16, 16), 0, 0, .74)
	add(c)
group('EDGE_SE')
for style in range(3):
	c = Canvas()
	c.face((0, 16, -FASCIA), (16, 0, 0), (0, 0, FASCIA), side_tex(style, 16, FASCIA, .86))
	rail(c, style, (0, 16), (16, 16), 0, 0, .96)
	add(c)

# Ramps rise 8 pixels in the direction NE, SE, SW, NW.
RISE = 8


def ramp_z(direction, x, y):
	return {0: (16 - x), 1: y, 2: x, 3: (16 - y)}[direction] / 16 * RISE


group('RAMP')  # Surface with the parapet behind it.
for style in range(3):
	for d in range(4):
		c = Canvas()
		z = [ramp_z(d, *q) for q in ((0, 0), (16, 0), (0, 16))]
		tex = deck_tex(style)
		if d % 2 == 0:
			rail(c, style, (0, 0), (16, 0), z[0], z[1], .92)
		else:
			rail(c, style, (0, 0), (0, 16), z[0], z[2], .72)
		c.face((0, 0, z[0]), (16, 0, z[1] - z[0]), (0, 16, z[2] - z[0]), lambda s, t: tex(s * 16, t * 16))
		add(c)

group('RAMP_FRONT')  # The solid side, and the parapet on it.
for style in range(3):
	for d in range(4):
		c = Canvas()
		full = Canvas()
		if d % 2 == 0:  # Along X: the side at y = 16.
			a, b = (0, 16), (16, 16)
			full.face((0, 16, 0), (16, 0, 0), (0, 0, RISE), side_tex(style, 16, RISE, .86))
			shade = .96
		else:
			a, b = (16, 0), (16, 16)
			full.face((16, 0, 0), (0, 16, 0), (0, 0, RISE), side_tex(style, 16, RISE, .66))
			shade = .74
		za, zb = ramp_z(d, *a), ramp_z(d, *b)
		# Keep what is below the slope and above the foot.
		ys, xs = np.mgrid[0:c.H, 0:c.W]
		sx, sy = xs + .5 - c.OX, ys + .5 - c.OY
		f = (32 - sx) / 32 if d % 2 == 0 else (sx + 32) / 32
		foot = a[0] + a[1] + 16 * f
		height = foot - sy
		full.idx[(height > za + (zb - za) * f) | (height < 0)] = 0
		c.idx = full.idx
		if d == 2:  # The high end faces the viewer.
			c.face((16, 0, 0), (0, 16, 0), (0, 0, RISE), side_tex(style, 16, RISE, .66))
		if d == 1:
			c.face((0, 16, 0), (16, 0, 0), (0, 0, RISE), side_tex(style, 16, RISE, .86))
		rail(c, style, a, b, za, zb, shade)
		add(c)

group('PILLAR')  # One height level each, 1 to 8 pixels: a pillar is stacked from these.
for style in range(3):
	for h in range(1, 9):
		c = Canvas()
		if style == 0:
			box(c, 0, 0, 0, 4, 3, h, CONCRETE * .92)
		elif style == 1:
			box(c, 0, 0, 0, 3, 3, h, STEEL * .7)
			c.face((3, 0, 0), (0, 3, 0), (0, 0, min(h, 1.2)), flat(STEEL, 2, 1.35))
			c.face((0, 3, 0), (3, 0, 0), (0, 0, min(h, 1.2)), flat(STEEL, 2, 1.5))
			c.face((1.2, 3, 0), (.7, 0, 0), (0, 0, h), flat(STEEL, 2, 1.4))
		else:
			box(c, 0, 0, 0, 5, 4, h, BRICK)
			for r in range(0, h, 2):
				c.face((5, 0, r), (0, 4, 0), (0, 0, .6), flat(BRICK, 3, .45))
				c.face((0, 4, r), (5, 0, 0), (0, 0, .6), flat(BRICK, 3, .6))
		add(c)

# ---- Metro stations: platform at the back with a tiled wall, the same with stairs, platform in front --
CREAM, PLATFORM = np.array([222, 216, 196.]), np.array([150, 148, 144.])
MWALL = 14


def tiled(length, shade):
	def fn(s, t):
		x, h = s * length, t * MWALL
		c = CREAM * shade + rng.normal(0, 3, s.shape)[:, None]
		joint = (h % 2.6 < .5) | (x % 4 < .35)
		c = np.where(joint[:, None], c * .86, c)
		out = nearest(np.clip(c, 0, 255))
		out[(h > 8) & (h <= 11)] = 202 if shade > .9 else 200
		out[h > MWALL - 1.2] = nearest(np.array([[70, 70, 74.]]))[0]
		sign = (np.abs(x - length / 2) < 2.6) & (h > 7.6) & (h < 11.4)
		out[sign] = nearest(np.array([[252, 252, 252.]]))[0]
		out[(np.abs(x - length / 2) < 1.8) & (h > 8.8) & (h < 10.2)] = nearest(np.array([[24, 24, 40.]]))[0]
		return out
	return fn


def platform(c, axis, y0, y1, edge_front):
	"""A platform along an axis between two lines, with a yellow line where the train stops."""
	def put(x0, a, z0, x1, b, z1, rgb, grain=4):
		if axis == 'X':
			box(c, x0, a, z0, x1, b, z1, rgb, grain)
		else:
			box(c, a, x0, z0, b, x1, z1, rgb, grain)
	put(0, y0, 0, 16, y1, 3, PLATFORM)
	line = (y1 - .9, y1 - .3) if edge_front else (y0 + .3, y0 + .9)
	if axis == 'X':
		c.face((0, line[0], 3), (16, 0, 0), (0, line[1] - line[0], 0), flat((240, 204, 60), 0))
	else:
		c.face((line[0], 0, 3), (0, 16, 0), (line[1] - line[0], 0, 0), flat((240, 204, 60), 0))
	return put


CLOTHES = [(168, 44, 40), (44, 76, 160), (228, 224, 214), (52, 52, 60), (212, 160, 40), (60, 124, 72), (120, 70, 130), (96, 150, 190)]
SKINS = [(236, 188, 148), (196, 140, 100), (132, 88, 60)]
CROWDS = [2, 5, 10, 18]  # People on a tile, by how full it is.


def people(c, axis, front, count):
	"""People waiting on a platform."""
	places = [(along, across) for along in np.arange(.9, 16, 1.7) for across in ((12.4, 14.6) if front else (1.4, 3.3))]
	chosen = [places[i] for i in rng.permutation(len(places))[:count]]
	for along, across in sorted(chosen, key=sum):
		x, y = (along, across) if axis == 'X' else (across, along)
		px, py = int((y - x) * 2 + c.OX), int(x + y - 3 + c.OY)
		c.idx[py - 6:py - 4, px:px + 2] = nearest(np.array([SKINS[rng.integers(len(SKINS))]], float))[0]
		c.idx[py - 4:py - 1, px:px + 2] = nearest(np.array([CLOTHES[rng.integers(len(CLOTHES))]], float))[0]
		c.idx[py - 1:py + 1, px:px + 2] = nearest(np.array([[40, 40, 48.]]))[0]


group('METRO')  # For X, then Y: back, back with stairs, front, back without wall.
for axis in 'XY':
	for kind in range(4):
		c = Canvas()
		if kind != 2:
			if kind == 3:
				pass
			elif axis == 'X':
				c.face((0, 0, 0), (16, 0, 0), (0, 0, MWALL), tiled(16, 1.0))
			else:
				c.face((0, 0, 0), (0, 16, 0), (0, 0, MWALL), tiled(16, .84))
			put = platform(c, axis, 0, 4.6, True)
			if kind == 1:
				for i in range(6):  # Steps going up and out through the wall.
					put(4 + i * 1.3, .2, 3, 5.3 + i * 1.3, 2.8, 4.2 + i * 1.5, (178, 176, 172), 2)
			else:
				put(1.5, 1.2, 3, 5.0, 2.4, 4.6, (132, 84, 48), 3)  # A bench.
		else:
			put = platform(c, axis, 11.4, 16, False)
			put(7.3, 14, 3, 8.7, 15.2, 14, (188, 186, 180), 3)  # A column.
			put(6.6, 13.4, 13.2, 9.4, 15.8, 14.4, (92, 92, 98), 2)
		add(c)



# ---- Light ---------------------------------------------------------------------------------------
group('BEAM')  # On the ground before a train, for the eight directions, N first. Colour does not matter.
VEC = [(-1, -1), (-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1), (0, -1)]
for vx, vy in VEC:
	n = np.hypot(vx, vy)
	ux, uy = vx / n, vy / n
	c = Canvas()
	ys, xs = np.mgrid[0:c.H, 0:c.W]
	sx, sy = xs + .5 - c.OX, ys + .5 - c.OY
	x, y = (sy - sx / 2) / 2, (sy + sx / 2) / 2
	along, across = x * ux + y * uy, np.abs(-x * uy + y * ux)
	m = (along > 3) & (along < 27) & (across < 1.2 + along * .17)
	c.idx[m] = 1
	add(c)

group('RECOLOUR_LIGHT')
light = nearest(np.clip(PAL * np.array([1.38, 1.34, 1.12]) + np.array([26, 24, 6.]), 0, 255)).astype(np.uint8)
light[0] = 0
sprites.append(light)

# ---- Later additions, at the end so the others keep their numbers ----------------------------------
group('DECK_HALF')  # Half a deck below a diagonal rail, with its parapet: N, S, W, E for every style.
for style in range(3):
	w, h, ox, oy, full = ground(deck_tex(style))
	ys, xs = np.mgrid[0:h, 0:w]
	sx, sy = xs + ox + .5, ys + oy + .5
	for mask in (sy < 16, sy >= 15, sx < 0, sx >= 0):
		c = Canvas()
		c.idx[c.OY + oy:c.OY + oy + h, c.OX + ox:c.OX + ox + w] = np.where(mask, full, 0)
		n = len(sprites) - names['DECK_HALF'] - style * 4
		if n == 0:  # Its front faces the viewer.
			c.face((16, 0, -FASCIA), (-16, 16, 0), (0, 0, FASCIA), side_tex(style, 22, FASCIA, .76))
		if n < 2:
			rail(c, style, (16, 0), (0, 16), 0, 0, .86)
		else:  # Seen along the parapet: only its top.
			top = STEEL * 1.4 if style == 1 else np.array([206, 198, 182.]) if style == 2 else CONCRETE * 1.15
			side = .8 if n == 2 else -.8
			c.face((0, 0, 3), (16, 16, 0), (side, -side, 0), flat(top, 3))
		add(c)

group('METRO_CROWD')  # More and more people; for each amount: X back, X front, Y back, Y front.
for crowd in CROWDS:
	for axis in 'XY':
		for front in (False, True):
			c = Canvas()
			people(c, axis, front, crowd)
			add(c)

group('ICON_NETWORK')  # Toolbar button: a small map of lines.
ICON = """
....................
nnnnnnnnnnnnnnnnnnnn
nnnrrrnnnnnnnnnnnnnn
nnrwwwrnnnnnnnbbbnnn
nnrwwwrnnnnnnbwwwbnn
nnrwwwrrnnnnnbwwwbnn
nnnrrrrrnnnnbbwwwbnn
nnnnnrrrrnnbbbbbbnnn
nnnnnnrrrwwbbbbnnnnn
nnnnnnnrwwwwbbnnnnnn
yyyyyyywwwwwwyyyyyyy
yyyyyyywwwwwwyyyyyyy
nnnnnnbbwwwwrnnnnnnn
nnnnnbbbbwwrrrnnnnnn
nnnnbbbbnnnnrrrrnnnn
nnnbbbnnnnnnnrrrrnnn
nnnbbbnnnnnnnnrrrnnn
nnnbbbnnnnnnnnrrrnnn
nnnnnnnnnnnnnnnnnnnn
....................
"""
ink = {k: nearest(np.array([v], float))[0] for k, v in {
	'r': (228, 60, 44), 'b': (84, 148, 244), 'y': (236, 176, 24), 'w': (248, 248, 248), 'n': (24, 32, 60)}.items()}
icon = np.array([[ink.get(ch, 0) for ch in row] for row in ICON.split()], np.uint8)
sprites.append((icon.shape[1], icon.shape[0], 0, 0, icon))

group('CAR')  # Private cars in the colours of a company: a car, then a van, for the eight directions, N first.
for van in (False, True):
	for vx, vy in VEC:
		n = np.hypot(vx, vy)
		ux, uy = vx / n, vy / n  # Forwards.
		wx, wy = -uy, ux  # Sideways.
		c = Canvas()

		def block(a0, a1, half, z0, z1, top, front, side):
			"""A box along the car: its two or three visible faces, from the back to the front."""
			def at(a, b, z):
				return (ux * a + wx * b, uy * a + wy * b, z)
			length, height = a1 - a0, (0, 0, z1 - z0)
			for sign in (-1, 1):
				if (ux + uy) * sign > 1e-6:  # The front or the back of the car.
					c.face(at(a1 if sign > 0 else a0, -half, z0), (wx * 2 * half, wy * 2 * half, 0), height, front[sign > 0])
				if (wx + wy) * sign > 1e-6:
					c.face(at(a0, half * sign, z0), (ux * length, uy * length, 0), height, side)
			c.face(at(a0, -half, z1), (ux * length, uy * length, 0), (wx * 2 * half, wy * 2 * half, 0), top)

		glass = flat((58, 74, 96), 2)
		dark = flat((34, 34, 38), 2)
		body = index(201 if vx > vy else 202)
		ends = (index(200), index(203))
		block(-2.7, 2.7, 1.25, 0, .6, dark, (dark, dark), dark)
		if van:
			block(-2.7, 2.7, 1.35, .6, 2.2, index(204), ends, body)
			block(-2.7, 1.7, 1.3, 2.2, 3.8, index(205), (index(201), glass), body)
			block(.5, 1.7, 1.32, 2.4, 3.4, index(205), (index(201), glass), glass)
		else:
			block(-2.7, 2.7, 1.3, .6, 1.9, index(204), ends, body)
			block(-1.9, 1.0, 1.15, 1.9, 3.1, index(205), (glass, glass), glass)
		# Lights.
		lamp = flat((252, 240, 170), 0) if ux + uy > 1e-6 else flat((196, 36, 28), 0)
		if abs(ux + uy) > 1e-6:
			a = 2.72 if ux + uy > 0 else -2.72
			for b in (-1.25, .65):
				c.face((ux * a + wx * b, uy * a + wy * b, 1.0), (wx * .6, wy * .6, 0), (0, 0, .7), lamp)
		add(c)

# ---- Tall buildings of the bigger towns ------------------------------------------------------------
group('TOWER')  # For each building, for each of its tiles (N, then +y, +x, both): three stages of construction, and finished.


class TallCanvas(Canvas):
	"""Room for a building of 200 pixels."""
	W, H, OX, OY = 160, 256, 80, 212


FLOOR = 5  # Pixels from one floor to the next.


def wall(frame, glass, column=2.0, open_=.68, band=3, lit=.10, grain=4):
	"""Windows between frames: fn(a, z, shade) gives RGB, a along the wall in units, z in pixels."""
	frame, glass = np.array(frame, float), np.array(glass, float)

	def fn(a, z, shade):
		col, row = np.floor(a / column).astype(int), np.floor(z / FLOOR).astype(int)
		window = ((a % column) / column < open_) & (z % FLOOR < band)
		h = (col * 7919 + row * 104729 + col * row * 31) % 997 / 997  # The same windows are lit on every tile.
		pane = glass * (.82 + .36 * h)[:, None]
		pane = np.where((h < lit)[:, None], np.array([246, 224, 150.]) / shade * .9, pane)
		return np.where(window[:, None], pane, frame + rng.normal(0, grain, a.shape)[:, None]) * shade
	return fn


def curtain(glass, line, column=1.5):
	"""A wall of glass that reflects the sky, lighter to the top."""
	glass, line = np.array(glass, float), np.array(line, float)

	def fn(a, z, shade):
		sky = .72 + .5 * (z / 200) + .10 * np.sin(z / 17 + a / 5)
		joint = (z % FLOOR < 1) | ((a % column) < column * .22)
		return np.where(joint[:, None], line, glass * sky[:, None]) * shade
	return fn


def skeleton(a, z, shade):
	"""Floors and columns, without walls yet."""
	solid = (z % FLOOR < 1.5) | (a % 4 < .9)
	return np.where(solid[:, None], np.array([176, 170, 158.]), np.array([52, 48, 46.])) * shade


def block3(c, tile, x0, y0, z0, x1, y1, z1, tex, roof):
	"""The part of a box on one tile; the walls continue on the next tile."""
	tx, ty = tile
	ax0, ay0, ax1, ay1 = max(x0, tx), max(y0, ty), min(x1, tx + 16), min(y1, ty + 16)
	if ax0 >= ax1 or ay0 >= ay1 or z1 <= z0:
		return
	px0, py0, px1, py1 = ax0 - tx, ay0 - ty, ax1 - tx, ay1 - ty
	w, d, h = ax1 - ax0, ay1 - ay0, z1 - z0
	c.face((px0, py0, z1), (w, 0, 0), (0, d, 0), flat(roof, 3))
	c.face((px1, py0, z0), (0, d, 0), (0, 0, h), lambda s, t: np.clip(tex(ay0 + s * d - y0, z0 + t * h, .66), 0, 255))
	c.face((px0, py1, z0), (w, 0, 0), (0, 0, h), lambda s, t: np.clip(tex(ax0 + s * w - x0, z0 + t * h, .94), 0, 255))
	# A bright edge around the roof.
	edge = flat(np.array(roof, float) * 1.18, 2)
	if x1 <= tx + 16:
		c.face((px1 - .5, py0, z1), (.5, 0, 0), (0, d, 0), edge)
	if y1 <= ty + 16:
		c.face((px0, py1 - .5, z1), (w, 0, 0), (0, .5, 0), edge)


plain = lambda rgb: lambda a, z, shade: np.tile(np.array(rgb, float) * shade, (len(a), 1))
BEIGE, BRICK, WHITE, STONE = (206, 190, 158), (164, 92, 66), (226, 224, 216), (196, 180, 148)
GREY_ROOF, DARK_ROOF = (136, 134, 130), (84, 86, 92)
mast = plain((190, 194, 200))

TOWERS = [
	# Offices of a city.
	(1, [(1, 1, 0, 15, 15, 92, wall(BEIGE, (70, 92, 116), 14, .96), GREY_ROOF),
		(4, 4, 92, 11, 11, 99, plain((168, 160, 146)), GREY_ROOF)]),
	# Apartments: brick, with white balconies.
	(1, [(1, 1, 0, 15, 15, 14, wall(WHITE, (92, 112, 128), 3.5), GREY_ROOF),
		(2, 2, 14, 14, 14, 128, wall(BRICK, (150, 172, 188), 3, .6, 3, .16), DARK_ROOF),
		(5, 5, 128, 12, 12, 138, plain((206, 200, 190)), GREY_ROOF)]),
	# Offices of blue glass.
	(1, [(1, 1, 0, 15, 15, 10, wall(WHITE, (60, 84, 110), 3.5), GREY_ROOF),
		(1.5, 1.5, 10, 14.5, 14.5, 138, curtain((96, 148, 196), (196, 212, 226)), GREY_ROOF),
		(4, 4, 138, 12, 12, 156, curtain((96, 148, 196), (196, 212, 226)), DARK_ROOF),
		(7.5, 7.5, 156, 8.5, 8.5, 178, mast, WHITE)]),
	# A slender lookout tower.
	(1, [(1, 1, 0, 15, 15, 24, wall(STONE, (74, 78, 88), 2.8), GREY_ROOF),
		(3, 3, 24, 13, 13, 150, curtain((78, 128, 122), (54, 74, 78), 1.25), DARK_ROOF),
		(1.5, 1.5, 150, 14.5, 14.5, 162, wall(WHITE, (108, 150, 176), 13, .97, 4, 0), GREY_ROOF),
		(5, 5, 162, 11, 11, 172, curtain((78, 128, 122), (54, 74, 78)), GREY_ROOF),
		(7.5, 7.5, 172, 8.5, 8.5, 197, mast, WHITE)]),
	# Skyscraper in steps, of stone.
	(4, [(1, 1, 0, 31, 31, 46, wall(STONE, (76, 80, 92), 2.5, .55, 3.5), GREY_ROOF),
		(5, 5, 46, 27, 27, 104, wall(STONE, (76, 80, 92), 2.5, .55, 3.5), GREY_ROOF),
		(9, 9, 104, 23, 23, 150, wall(STONE, (76, 80, 92), 2.5, .55, 3.5), GREY_ROOF),
		(12, 12, 150, 20, 20, 168, wall((178, 190, 176), (76, 80, 92), 2.5, .5, 4), (104, 148, 124)),
		(14.5, 14.5, 168, 17.5, 17.5, 180, plain((116, 162, 136)), (128, 176, 148)),
		(15.6, 15.6, 180, 16.4, 16.4, 198, mast, WHITE)]),
	# Financial centre: two towers of glass on one base.
	(4, [(1, 1, 0, 31, 31, 18, wall(WHITE, (66, 88, 112), 3.75), GREY_ROOF),
		(3, 3, 18, 16, 16, 186, curtain((112, 164, 206), (214, 224, 234)), GREY_ROOF),
		(6, 6, 186, 13, 13, 196, plain((180, 184, 190)), DARK_ROOF),
		(16.5, 16.5, 18, 29, 29, 150, curtain((88, 132, 176), (186, 200, 216)), GREY_ROOF),
		(20, 20, 150, 26, 26, 158, plain((180, 184, 190)), DARK_ROOF)]),
]


def crane(c, height, tile):
	"""A yellow crane at the back of the site."""
	yellow = lambda a, z, shade: np.where((((z + a * 3) % 5) < 2)[:, None], np.array([120, 90, 20.]), np.array([240, 190, 40.])) * shade
	block3(c, tile, 1, 1, 0, 2.4, 2.4, height, yellow, (240, 190, 40))
	block3(c, tile, 1.3, 0, height - 4, 2.1, 14, height - 2, yellow, (240, 190, 40))


for tiles, parts in TOWERS:
	top = max(p[5] for p in parts if p[3] - p[0] > 4)
	for tile in [(0, 0), (0, 16), (16, 0), (16, 16)][:tiles]:
		for stage in range(4):
			c = TallCanvas()
			if stage == 0:
				size = 32 if tiles == 4 else 16
				block3(c, tile, 1, 1, 0, size - 1, size - 1, 3, plain((150, 144, 134)), (166, 158, 146))
				for x in range(3, size - 2, 4):
					for y in range(3, size - 2, 4):
						block3(c, tile, x, y, 3, x + .8, y + .8, 8, plain((176, 170, 158)), (196, 190, 178))
				if tile == (0, 0):
					crane(c, 40, tile)
			elif stage < 3:
				limit = top * (.36 if stage == 1 else .74) // FLOOR * FLOOR
				if tile == (0, 0):
					crane(c, min(limit + 30, 196), tile)
				for x0, y0, z0, x1, y1, z1, tex, roof in parts:
					if x1 - x0 <= 4 or z0 >= limit:
						continue
					# The lower floors get their walls first.
					walls = min(z1, limit * .55 // FLOOR * FLOOR) if stage == 2 else 0
					if walls > z0:
						block3(c, tile, x0, y0, z0, x1, y1, walls, tex, roof)
					block3(c, tile, x0, y0, max(z0, walls), x1, y1, min(z1, limit), skeleton, (166, 158, 146))
			else:
				for x0, y0, z0, x1, y1, z1, tex, roof in parts:
					block3(c, tile, x0, y0, z0, x1, y1, z1, tex, roof)
			add(c)

# ---- Output: a container version 1 GRF ------------------------------------------------------------
out = bytearray()
for s in sprites:
	if isinstance(s, np.ndarray):
		out += struct.pack('<HB', 257, 0xFF) + b'\x00' + s.tobytes()
		continue
	w, h, ox, oy, data = s
	raw = data.astype(np.uint8).tobytes()
	assert h < 256
	packed = bytearray()
	for i in range(0, len(raw), 127):
		part = raw[i:i + 127]
		packed.append(len(part))
		packed += part
	out += struct.pack('<HBBHhh', len(raw) + 8, 0x01, h, w, ox, oy) + packed
out += b'\x00\x00'
(HERE.parent / 'underground.grf').write_bytes(out)
print(len(sprites), 'sprites,', len(out), 'bytes')
for name, first in names.items():
	print(f'{name:16} {first}')

if len(sys.argv) > 1:
	from PIL import Image
	sheet = Image.new('RGB', (1280, 1500), (60, 110, 40))
	x = y = 4
	for s in sprites:
		if isinstance(s, np.ndarray):
			continue
		w, h, ox, oy, data = s
		im = Image.fromarray(PAL[data].astype(np.uint8)).resize((w * 2, h * 2), 0)
		mask = Image.fromarray(((data != 0) * 255).astype(np.uint8)).resize((w * 2, h * 2), 0)
		if x + w * 2 > 1276:
			x, y = 4, y + 100
		sheet.paste(im, (x, y), mask)
		x += w * 2 + 6
	sheet.save(sys.argv[1])
