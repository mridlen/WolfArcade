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
| Guard   | 199-223 (uniform)                | **Not separable by palette**, see below. |

The ranges only matter inside their own skin's frames. Each skin gets its own
remap table, so for example the guard's helmet greys (19-31) are not affected
by the officer's range.

## The guard problem

The guard's brown uniform and its face come from the same skin-to-brown ramp.
The face in GARDA1 uses 198-221 and the uniform uses 199-223. Neck pixels
(211, 217) connect the two. The current remap (`r_sprites.cpp`,
`BuildPlayerTranslations`, entries 205-223):

- recolours the guard's face along with the uniform, and
- leaves the uniform's brightest folds (199-204) brown.

A palette remap alone can't fix this. The fix needs a spatial rule (e.g.
skip the head region of each frame when remapping), so the guard skin
needs extra work beyond the other three.

## Implementation

`r_sprites.cpp` (`Skins[]`) holds the frame maps and ranges above. Skins
only change the picture: every player still runs BJPlayer's states, and
the renderer swaps each PLAY frame for the skin sprite's frame, then
applies that skin's remap. The mutant gets a 140% brightness gain because
its outfit is dark and colours came out muddy without it. Players pick a
skin on the join screen (SKIN row, saved as `P<n>_Skin`). Skins whose
sprites the current game lacks are skipped and drawn as the guard.

Not done yet:
- The guard's face/uniform split (see above).
- Net games: everyone is drawn as the guard, because skins aren't sent
  over the network yet.
