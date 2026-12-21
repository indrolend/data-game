# Tips and Tricks

## Native development

- Entry point: Invoke-DataGame.ps1
- Build configuration: CMakeLists.txt
- Native application: desktop/main.cpp
- Simulation: game/Game.cpp and game/Game.hpp
- Renderer: desktop/DesktopRenderer.cpp

### Developer Mode

- Configure with `DB_ENABLE_DEVELOPER_CONSOLE=ON` and keep storefront builds at the default `OFF`.
- Hold C (controller right-stick click) to expose the character terminal.
  Arrow keys select and Enter executes once per press; controller D-pad and A
  perform the equivalent actions. Movement and vacuum continue while held.
  V/F2 (controller Back) switches the ordinary camera independently.
- Open the Developer Deck with the grave accent key. A developer mutation
  marks the run Test; permanent acquisition, spending and save writes are
  disabled during that run. Restart returns to Normal rules.
- `function sacrifice` installs one Sacrifice level in a Test run. Native
  agent replay can use `key grave press`, `codec function sacrifice`,
  `codec soul spawn`, and `key escape press` to exercise this in a fixture.
- `lighting show` reports lighting-control overrides; `lighting input time <seconds>` freezes time and `lighting input time live` releases it.
- Isolate sterile fixtures with `lighting lights isolate <0..2>`, restore them with `lighting lights all`, toggle one with `lighting light <0..2> on|off`, and sweep its contribution with `lighting light <0..2> intensity <0..4>`.
- `shadow show` reports requested/effective shadow paths and mapped readiness.
- Isolate paths with `shadow mode off|low|normal|pretty|auto`.
- Tune mapped shadows with `shadow strength <0..3>`, `shadow resolution 0|256|512|1024|2048|4096`, `shadow bias <factor> <units>`, and `shadow coverage <0.25..4>`.
- Inspect the depth texture with `shadow depth-map on` and caster geometry with `shadow geometry on`; use the corresponding `off` commands to return to gameplay.
- `shadow reset` restores renderer-owned defaults without changing authoritative gameplay state.
- Deterministic captures can apply the same controls before the first frame with repeatable `--shadow-command "shadow ..."` arguments.
- Inspect or load deterministic rooms with `environment show`, `environment catalog`, `environment premise <name|0..7>`, and `environment seed <seed> [room]`; `environment next` and `environment reroll` use the existing room debug controls.

## Verification

- Inspect Git status before changing files.
- Prefer existing native tests and performance traces.
- Compare identical fixtures when measuring performance.
- Distinguish simulation failures from rendering performance.
- Preserve generated evidence under ignored artifact directories.
- Prefer the native hidden-capture path over desktop input for visual checks:
  `DigitalBreakdown.exe --capture-frame <path.ppm> <fixture> --capture-hide-hud`.
  Capture and agent-playtest modes set the GLFW window invisible, so they can
  run without taking focus from the active desktop. Useful deterministic
  fixtures include `--slope-lab`, `--room-inspector`, and `--tv-room-enter`.
  Record the build identity printed by the executable with every capture.
- Use interactive window control only for subjective input feel. Convert the
  resulting issue into a checked-in command stream or native fixture before
  claiming a fix, then replay the identical fixture for before/after evidence.
- Compare native schema 4 `state_digest` sequences before comparing screenshots. The
  first digest mismatch is an authoritative gameplay divergence; matching
  digests with different frames or transforms isolates presentation behavior.
  Solo digests now include function ownership, function drop serial, flower RNG,
  and active flower type; network wire hashes retain their existing layout.
- `AGENT_TERMINAL` exposes held state, selection, execution count, Sacrifice
  level, camera, Test eligibility and vacuum power. Non-tick key/codec actions
  advance the frame receipt revision so before/after captures survive.
- Prepared material comparisons should set `DB_DISABLE_PBR=1` in both arms.
  Native startup reports `MATERIAL_PATH`. Windows currently uses prepared
  textures; the GLSL implementation is macOS-only. Verify the actual frame
  and asset hash before assuming PBR is active.

## PowerShell

Copy concise diagnostic output while preserving terminal visibility:

    $out = <command> | Out-String
    $out | Set-Clipboard
    $out
    '✓ copied'

## Historical references
