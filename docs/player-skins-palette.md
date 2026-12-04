# Player skins: palette analysis

Groundwork for deathmatch skins (guard, SS, officer, mutant) recoloured per
player. Measured from `VSWAP.WL6` with `tools/sprite_palette.py`:

    tools/sprite_palette.py path/to/VSWAP.WL6 --sheets out/ \
        --highlight "SSWV=140-159+227-228+232,OFFI=15-28"

prints per-family palette counts (and which other families share each entry)
and writes PNG sheets with the given entries painted magenta.

## Frames

Stand and the 4 walk frames have 8 rotations. Shoot, pain and death frames
are front-only, so a player firing at you sideways turns to face you, as
enemies do.

| Skin    | Sprite | Stand | Walk | Shoot        | Pain | Death       |
|---------|--------|-------|------|--------------|------|-------------|
| Guard   | GARD   | A     | B-E  | F-H          | I-J  | K-N         |
| Officer | OFFI   | A     | B-E  | F-H          | I-J  | K-O         |
| SS      | SSWV   | W     | A-D  | E-G          | H-I  | J-M         |
| Mutant  | MTNT   | A     | B-E  | F-I (2 guns) | J-K  | L-P         |

## Uniform remap ranges (Wolf3D palette)

| Skin    | Entries                          | Result |
|---------|----------------------------------|--------|
| SS      | 140-159, 227, 228, 232           | Clean: tunic, trousers, cap. Face, gun and boots untouched. |
| Officer | 15-28                            | Clean: whole white uniform. Face, cap, boots and buttons untouched. 29-31 left out (outlines). |
| Mutant  | 107-111, 160, 233, 237, 238      | Clean: green and dark-grey halves. Grey skin (15-28) untouched; 30/31 folds stay as shading. |
| Guard   | 199-223, minus a head mask       | Not separable by palette alone, see below. |

The ranges only matter inside their own skin's frames. Each skin gets its own
remap table, so for example the guard's helmet greys (19-31) are not affected
by the officer's range.

## The guard problem

The guard's brown uniform and its face come from the same skin-to-brown ramp.
The face in GARDA1 uses 198-221 and the uniform uses 199-223. Neck pixels
(211, 217) connect the two, so no palette range can recolour one without the
other.

The fix is a head mask per guard texture (`GuardHeadMask` in
`r_sprites.cpp`): the whole ramp (199-223) is remapped except the pixels in
the mask. Pixels are classed by colour (ramp, dark, helmet grey, blond hair),
not index, and the mask is found like this:

1. The helmet is the grey in the sprite's top 7 rows.
2. In each helmet column (plus one either side), scan down from the
   helmet's lowest pixel: ramp pixels are head until the first dark pixel
   (outline, collar) or 7 rows. The helmet's dark rim (and gaps in it) is
   skipped as long as it ends by the row under the helmet's lowest pixel;
   in the 45 degree views the far cheek sits under a thicker rim. Grey in a
   collar row (one that's at least 3/4 not skin) also ends the scan, so the
   back views don't run through the collar into the tunic.
3. Grow that head by two pixels into neighbouring ramp pixels, no lower
   than its lowest row. This catches the nose in side views, which sticks
   out past the brim with a transparent gap above it, plus the chin and
   cheek edges in the 45 degree views and the back of the neck. Growing
   further leaks into the uniform on the back view and the corpse.
4. If step 2 finds fewer than 6 pixels, the helmet has been shot off (dying
   frames). Do the same scan, 5 rows deep, under the blond hair (no
   growing), except in lit frames, where yellow is the muzzle flash.

Masks are cached per texture and lit flag. Checked on every guard frame
(`tools/sprite_palette.py`-style sheets) and in game on the stand, walk,
rotations, pain, aim, fire and death frames.

## Implementation

`r_sprites.cpp` (`Skins[]`) holds the frame maps and ranges above. Skins
only change the picture: every player still runs BJPlayer's states, and
the renderer swaps each PLAY frame for the skin sprite's frame, then
applies that skin's remap. The mutant gets a 140% brightness gain because
its outfit is dark and colours came out muddy without it. Players pick a
skin on the join screen (SKIN row, saved as `P<n>_Skin`). Skins whose
sprites the current game lacks are skipped and drawn as the guard.

Net games: each machine has one player, who wears the skin chosen for P1
on that machine's join screen (`P1_Skin`). It is sent in the new game
packet (`NewGamePacket::skin`) and read back with `Net::PlayerSkin`.
Colours in net games still come from the player number (player N gets
colour N), as before.
