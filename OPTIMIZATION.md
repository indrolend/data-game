# Optimization pass

Base: DATA-clean.zip. Original archive unchanged.

- Phone display advances time once per tick; post-gameplay refresh uses zero dt. Regression assertion enabled in Release.
- Required renderer assets report failed paths and stop startup. Removed alternate humanoid, phone, grass and foliage rendering. Retained intentional procedural geometry, graphics compatibility, and multiplayer. Other defensive renderer branches remain.
- Runtime model packaging excludes PNG authoring sources, JSON metadata and README. Source assets retained. Fresh staging: 47 files / 14,436,568 bytes to 25 files / 10,061,468 bytes. Existing build directories may contain stale assets; use a fresh build.

## Verification

10 passing native C++ tests: phone display, deterministic input soak, authoritative state digest, enemy locomotion, enemy embodiment, phone menu layout, menu navigation, material response, scene lighting response, render contracts. The 180,000-tick soak matches baseline hash 2559253419156026664, deaths/restarts 179/179. New phone timing assertion fails on baseline. Enemy evidence scenario fails identically on baseline and candidate (final recovery 0.439); not repaired in this pass.

Full desktop renderer compilation, GPU asset loading, visual behavior and macOS application build not verified in this environment. No demonstrated general performance improvement; single soak timings are noisy. Multiplayer removal, title redesign and further state consolidation deferred.
