# Photographic material sources

These deliberately literal real-world surfaces are from ambientCG and are
available under the CC0 1.0 license. Attribution is not required, but the
sources are retained here so the game's visual ingredients remain auditable.

| Runtime material | ambientCG asset | Source |
| --- | --- | --- |
| `photo-grass` | Grass001 | https://ambientcg.com/view?id=Grass001 |
| `photo-bark` | Bark014 | https://ambientcg.com/view?id=Bark014 |
| `photo-stone` | Rock064 | https://ambientcg.com/view?id=Rock064 |
| `photo-metal` | MetalWalkway014 | https://ambientcg.com/view?id=MetalWalkway014 |
| `photo-sand` | Ground054 | https://ambientcg.com/view?id=Ground054 |
| `photo-sterile-tile` | Tiles140 | https://ambientcg.com/view?id=Tiles140 |

The checked-in PNGs are 512 x 512 visual source references derived from each
asset's 1K JPG color map. The `.rgb` files (including the explicitly named
`*-runtime.rgb` copies) are vertically flipped, headerless 512 x 512 RGB
runtime data used by the native fixed-function renderer.

License: https://ambientcg.com/license

## Prepared compatibility materials

Run `python tools/prepare-native-materials.py` with Pillow installed to
regenerate the prepared assets. The original photographic maps above remain
available for the optional PBR renderer. The default compatibility renderer
uses the new baked maps: restrained color correction and ambient occlusion from
the existing ORM red channel, with all ten mip levels prepared offline. The
plaster map derives its fine detail from the retained CC0 stone map. No extra
texture sample or lighting pass is needed for these materials.

The generated glass environment is original analytical artwork, with baked
reflection and angle-dependent alpha. The soul uses one chamfered DBM2 surface,
44 triangles, and this same material throughout free, projectile and captured
states. No internal glyphs or aperture line geometry remain. The existing
purple lattice fades during the actual morph and the tether remains intact.

Files contain bottom-up, headerless RGB or RGBA, beginning at 512 x 512,
then each successive halved level through 1 x 1. The runtime uploads them
once; normal and ORM maps retain their original base-level representation.


## Tune without rebuilding

List actual preparation parameters, ranges, source inputs and runtime filenames:

    python tools/prepare-native-materials.py --describe

Bake one candidate into a fresh local directory:

    python tools/prepare-native-materials.py --material glass --set opacity=0.42 --set highlight=200 --output artifacts/preview-maps

Run a development executable with the candidate:

    DigitalBreakdown --material-preview-dir artifacts/preview-maps --capture-soul-lifecycle artifacts/preview-soul

The renderer loads only the known prepared filenames from this directory and
reports every override. Other maps come from the packaged asset directory.
Preview mode requires an isolated capture/replay and rejects storefront builds,
optional PBR mode, unknown files, and invalid texture data. No source or packaged
asset is overwritten. Use the data-game-tools material comparison script for
paired native evidence and pixel differences; use native agent commands to select
the camera, state and timing. Retain a chosen bake explicitly as a source asset.
