# Native expression pass (2026-12-20)

Starting authority: origin/recover/developer-deck f8cfad63364e7841219796ed95e8b8bf19b9db91.
Windows x64 Release development, developer console ON, storefront OFF.
Local existing main-convergence checkout had unrelated changes; this pass used
a separate worktree. Build with Visual Studio 18 2026, MSVC 19.51.

## Observed and retained

- Missing compatibility GL constants prevented a Windows build. Commit 84c35c8f
  restores compilation. A start-screen capture using a regular file as an
  output parent returns status 1 and logs CAPTURE_FRAME_FAILED.
- Git branch ref and HEAD dependencies reconfigure the build identity on a
  commit. Asset-only mutation of phone.dbmesh rebuilt the target and copied
  the changed SHA-256; restoring it also copied the original. Source and
  packaged phone SHA-256 d338db8cc88f640627cd803fd4d9470f40d52d16a24aae5f6daa204fdc1e931e.
- Authored GLB material recovery: see models/phone-source.md. Independent
  reproduction matched the complete DBM3 and all geometry bytes exactly.
  Native front-facing city capture showed a subtle material change.
- Soul optics: DB_SOUL_OPTICS=0 (original), 1 (view-dependent shell),
  2 (nested aperture), 3 (composed, default). Four matched runs of the existing
  soul lifecycle fixture completed and yielded identical CSV state manifests
  (SHA-256 e1ca0427f52aacb573fbf300c02c42a3950be2382570ba6d29204c9e10631706).
  Each has 20 frames across two exposures, morphs, attraction, ingestion,
  capture, and respawn. At the free-soul frame, the composed aperture remains
  legible in the normal camera. This is a sampled temporal sequence.
- Ten-cycle render stress, same executable and settings, original vs composed:
  early capture average 6.426 vs 6.595 ms, late 7.323 vs 7.452 ms;
  early settled 3.694 vs 3.694 ms, late 5.575 vs 5.636 ms.
  Frozen snapshot early/late 6.020/5.978 vs 5.974/5.974 ms.
  Both stress runs passed. These are single-run renderer timings, not
  end-to-end frame-budget or high-crowd measurements.
- Release CTest 63/63 in 6.56 seconds after the final material change.
  Native smoke passed. Vertical slice passed eight checkpoint captures,
  including traversal, combat, attraction, storage, objective completion,
  room transition and resumed gameplay.

## Reproduce

Use the built DigitalBreakdown executable, a writable empty evidence directory,
and the existing commands:

- --build-identity-json
- --smoke-test
- --capture-soul-lifecycle <dir> --capture-width 960 --capture-height 540
- --combat-render-stress --capture-width 960 --capture-height 540
- --capture-phone-frame <file.ppm> --capture-width 960 --capture-height 540
- --evidence-scenario vertical-slice --evidence-output <dir>
- --capture-frame <file.ppm> --capture-room-index 2 --capture-room-seed <seed>
  (0 City, 1 Field, 3 Coastal, 5 Sterile; actual logged room premises matched)

Local raw evidence: artifacts/native-expression/ (ignored by Git).
The four native environment captures were inspected visually. Field and
coastal have sparse silhouettes, City has dark facades, Sterile has a
particularly dark floor. No environment-wide artistic change was made.

## Pipeline inventory

| Input | Transformation/state | Rendering consumer | Evidence/cost |
| --- | --- | --- | --- |
| Fixed input ticks, Game | Game.cpp authoritative game state | DesktopRenderer draw | vertical slice and deterministic soak executed |
| Room seed/index, RoomEnvironment | Room plan, grass/terrain/architecture | DesktopRenderer room geometry | four distinct room captures; separate environment cost unmeasured |
| Authored GLB / DBM3 | StaticModelData, compatibility material display list | phone geometry and phone screen texture | normals and material validated; visual difference subtle |
| SoulVisual and target lattice | existing morph, tether and shell with face-local parallax | sorted translucent pass | four matched lifecycle runs; stress timings above |
| Projectile/objective/donation state | existing progression and capture state | goal, goalpost, projectile and TV presentation | goal progression in vertical slice; independent TV visual behavior pending |
| Enemy movement and damage | native locomotion, embodiment and particles | human model, residue, reaction text | existing native tests and lifecycle frames; physical weight unjudged |
| Lighting state, semantic materials | RoomLighting, SceneLightingResponse, MaterialResponse | fixed-function and optional DB_PBR pass | native captures; PBR comparison pending |
| Room replacement, typography, phone UI | game state and transition renderer | framebuffer, world-space text, display | vertical slice snapshots and title capture; full temporal presentation pending |

Remaining: full authored phone view sweep and perceptual evaluation,
goal/goalpost optical composition, CRT playback/donation clips, digital blood
grammar, continuous datamosh/printing capture, environmental lighting passes,
crowd p95/p99 and human playability review. No gameplay economy changes.

## Material-first revision

The later material pass replaces the aperture experiment with the prepared
glass material and single convex chamfered mesh. Seven photographic materials
and the new plaster map are prepared offline with filtered mip chains. See
models/materials/README.md for the regeneration command and map provenance.

Final lifecycle manifests still match the original byte-for-byte. The vertical
slice and 90-frame cinematic capture both succeed. All 63 native tests pass
(6.54 seconds). One ten-cycle render stress sample on the same Windows host
measured early/late capture averages of 6.288/7.202 ms, versus 6.426/7.323 ms
for the earlier original-soul arm; this is a single-run comparison.
Local screenshots, animation and receipts: artifacts/native-expression/material-final/.
The ordinary renderer receives the prepared materials; optional PBR retains
its original maps to avoid applying AO twice.
