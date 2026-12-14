# Night rendering experiments

These opt-in controls affect the hardware renderer. Leave them unset for the reference path. Restart between variants. None is saved to player settings.

| Environment variable | Value | Effect |
| --- | --- | --- |
| M2_REUSE_FIXTURES | 1 | Keep scratch capacity on the renderer between frames. Rebuild every fixture from the current camera. |
| M2_PACKED_ORDER | 1 | Sort a compact key for each polygon, then restore the draw indices. |
| M2_PACKED_ORDER | check | Compare both complete orders before drawing. A mismatch logs the index and terminates this diagnostic process. |
| M2_REPLAY_LIGHT_CLOCK | 1 | During scripted input playback only, derive moving lights from the board frame instead of elapsed wall time. Use the same game ticks and disable pose interpolation for image comparisons. |
| M2_LIGHT_HOUSINGS | 1 | Add five non-emissive faces to each of the six extra lighting masts on the Beginner bank at night. |
| M2_GLOW_RELIEF | 1 | Compress intense halos and star rays together in the quarter-resolution flare pass. |
| M2_GLOW_RELIEF | 2 | Also soften bright emissive surfaces near the camera. |

## Night glare

The relief variants are opt-in for the Windows DXIL night path. With the variable unset or set to 0, the original embedded bytecode is used. The existing glow and star controls still set their own gains. With both gains at zero the flare pass is skipped. Mode 2 still adjusts lamp surfaces.

The flare curve preserves linear luma up to 0.018. Above that point, an excess x contributes 0.10x / (0.10 + x). A single RGB multiplier keeps the hue. This costs no extra pass or texture fetch. The lamp shader uses the emission fraction already computed by the night renderer. Its attenuation fades between depths 32 and 100, with an upper limit of 16 percent on the saturated source level. Cars and HUD geometry are excluded by the existing emission mask. A halo can still extend across a foreground object.

Run `python scripts/build_glow_shaders.py --relief-only --dxc PATH` with DXC 1.8.2505.32 to rebuild the two trial headers. The standard shaders remain Shader Model 6.0. The lamp variant is compiled with M2_SOFT_LAMPS and the same bindings as ps_poly. Neither variant requires an Agility SDK runtime or a driver change.

Check the five overhead lamps on Expert against the next row, the starting board on Beginner and the tunnel lamps in Canyon. Keep the input replay, lighting clock and frame numbers fixed. Measure code values in matched regions, separately from HDR display measurements. Repeat the timing runs without image capture and with smoothing enabled.

The design document's [Geometry (TGP) and rendering](daytona-usa-recomp-design.md#geometry-tgp-and-rendering) section separates the display list from the graphics backend. The experiments are downstream of game logic. They leave all light directions and emitter positions unchanged.

## Order invariant

The highest used bit (56) separates deferred blossoms. The next eight bits store the inverted window, followed by the 16-bit depth and the inverted 32-bit input index. This preserves the original descending window, ascending depth and newest-first tie break. Larger lists use the reference comparator. The temporary key array costs eight bytes per polygon at peak capacity.

## Verification

Replay the same driving inputs with the same display and rendering settings. First use check mode on each track, including an Expert run with deferred blossoms. Compare reference, repeated reference and variant captures at matching game frames. Separate image collection from frame-time measurements. For performance, disable check mode, keep the same executable, compare an off run with each optimization and both together, and record display cadence, CPU and GPU timing separately. Run the simulation at its original clock throughout.
