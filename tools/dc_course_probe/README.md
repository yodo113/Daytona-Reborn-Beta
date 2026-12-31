# Dreamcast course geometry probe

## Windows 0.17 private installer

Setup asks for the player's arcade Revision A ROM. Update can reuse the ROM
from a completed 0.15 through 0.16.5 installation. Both offer an optional
second step. Choose No for three tracks, or Yes to add five daytime solo
tracks from your own US MK-51037 V1.004 disc. Select a .cue with its raw
Track 3 beside it, or a .7z with the two filenames described below.
Keep the source available until setup finishes. The additional tools need
an internet connection and Python 3.12 or later with a compatible NumPy wheel.
Conversion happens locally. The installer checks the catalogue and all
25 region files. If the import fails, choose another source or continue with
the original three tracks. Each installation has a separate build directory.
Do not share build folders, disc files or generated data.

Private inspection of a user-supplied US MK-51037 V1.004 raw high-density track. This tool reads the ISO directory and the course data files. It never runs disc programs. Keep the disc and all generated files outside the repository. The HTML contains geometry and runs locally without a server.

```powershell
python -B tools/dc_course_probe/test_probe.py
python -B tools/dc_course_probe/probe.py "D:\private\Daytona USA (USA) (Track 3).bin" D:\private\atlas --obj
python -B tools/dc_course_probe/surface_check.py "D:\private\Daytona USA (USA) (Track 3).bin" D:\private\atlas\surfaces.csv
```

Choose an unused output directory. Open `Circuits.html`. Drag to rotate, Shift-drag to pan, scroll to zoom, and click the elevation graph to move the marker. The marker traverses a sample path at a constant visual rate. The preview uses the original coordinates. Colors, projection and outlines are diagnostic. OBJ output contains the 4-point surface records of each normal layout, including degenerate quads. No textures, scenery, colliders or gameplay are assigned.

## Findings for this revision

* Each of the eight base files has M, R and MR companions. Each layout has a corresponding POL and TEX file. Their presence is checked. Decoding those separate files is outside this probe.
* The course data include eight XYZ sample paths with a stride of 28 bytes. Eight repeated samples beyond the declared count are checked and excluded. The offsets can be permuted.
* One 164-byte record per section contains eight possible XYZ samples at 20-byte intervals after a four-byte prefix. The envelope connects the first and last occupied slots. It approximates a corridor. Surface boundaries, driveable width and the interpretation of individual paths still need runtime verification.
* A 64-byte block per surface begins with four XYZ tuples. The surface table on CS1 follows the references. The other courses place it before them. Traces and surfaces share the same coordinates.
* The independent geometry check looks up each path point in XZ, splits each surface along its 0–2 diagonal and compares Y to the nearest candidate. It counts potential vertically separated layers when the spread exceeds three game units. A hit checks projected coverage only. A runtime needs continuity across sections, material and wall semantics and an unambiguous deck at bridges.
* The US [selection-screen and memory mapping](https://github.com/ppeltriaux/daytona-usa-extended/blob/c81296097ad3ae24840a27b9318955024ffd8c57/docs/formats/dreamcast-disc.md#course-table-phase-1-task-9-names-phase-5-task-2) identifies CS1 as Expert, CS2 as Advanced, CS3 as Desert City and CS4 as National Park Speedway. The latter two are the Dreamcast adaptations of the Saturn courses. This corrects an earlier estimate based on lengths.

## Native road and height check

Build the optional target in an existing desktop Reborn build configured for `M2_ROMSET=daytona` with its locally generated sources. The main game and its installer do not depend on this target.

```powershell
cmake --build build --config Release --target dcgroundcheck
python -B tools/dc_course_probe/check_native.py "D:\private\Daytona USA (USA) (Track 3).bin" D:\private\daytona.zip build\dcgroundcheck.exe D:\private\new-results.csv
```

For a multi-configuration generator, use the executable from the Release subdirectory. Use an unused CSV name. The Python driver checks the disc and pipes only course data to the native process. The C++ reader converts surface coordinates and direction, checks winding, rebuilds the spatial index and calls the same statically compiled ground routine as Reborn. All data changes are in process memory. Never distribute the inputs, generated code, derived geometry or checker binary.

The stock checks compare corner and centre positions and heading for every road step of CS0–2 in normal mode. Off-road differences are counted separately. The first N road polygons are identified by the step count in H1, which differs from the number of trajectory samples. The ground test uses each trajectory's supplied Y to query the surface. A separate triangle lookup chooses the reference height nearest that Y. A missing hit or discrepancy above 0.01 world units fails the candidate. A wrong level counts a discrepancy above 3 where another layer is present more than 3 units away. The CS7 controls retain original elevations. Candidate CS7 queries translate the entire vertical frame by +48 and undo the translation on the result. This tests the below-zero overlap issue without changing slopes or changing the compiled routine. No physics, steering, AI or rendering is exercised.

Format references from Pascal Peltriaux's [Daytona USA Extended](https://github.com/ppeltriaux/daytona-usa-extended/tree/c81296097ad3ae24840a27b9318955024ffd8c57) include the [ground layout, lookup and tunnel issue](https://github.com/ppeltriaux/daytona-usa-extended/blob/c81296097ad3ae24840a27b9318955024ffd8c57/docs/formats/model2-tgp-ground.md), the disc mapping above and the [conversion notes](https://github.com/ppeltriaux/daytona-usa-extended/blob/c81296097ad3ae24840a27b9318955024ffd8c57/dtools/convert/ground.py). The [MIT license](https://github.com/ppeltriaux/daytona-usa-extended/blob/c81296097ad3ae24840a27b9318955024ffd8c57/LICENSE) covers that project's code and documentation only. The original notice accompanies the local reference copy. No upstream package, emulator or disc executable is required to run the check.

## Circuit Pixie driving experiment

Keep disc IDs separate from `rt::RaceCourse`. The experiment uses a private copy of slot 0 with CS5 (Circuit Pixie). The normal game, its course menu and its saves are untouched. CS7 (Mermaid Lake) remains a separate bridge test.

Use the external data tools from the commit linked above on Python's import path, with NumPy. The tested versions are Python 3.12 and NumPy 2.5.5. Use the extracted US cue sheet, the user's Revision A set and its own `m2import` output. Keep all generated files in a new private directory. Use only a trusted local copy of the converter.

```powershell
python -B tools/dc_course_probe/prepare_pixie.py $rom $cue $chips "$trial/model"
& $recompiler "$trial/model/program.bin" "$trial/gen" --seeds seeds/daytona.txt --hooks seeds/daytona_hooks.txt
```

Create the empty `gen` directory before invoking `m2recomp`. Use exactly the same compiler, seeds and hooks as the stock build. Compare both generated source trees. The only executable differences should be two lower bounds for reading scenery lists, from 0x0283fbb4 to 0x0265d120. Build a private copy of `m2run` using that generated game, its original compiled TGP and sound code. For incremental builds relink just the changed translation unit with the remaining stock objects into a new executable. Never replace the regular game's generated inputs. The original executable alone will skip drawing relocated scenery.

In a fresh working directory run the two passes with that private binary. Supply an absolute path in `$runner` and use the default driver's tuning. Keep the timer override disabled. The native tools write a large RAM trace during verification (about 281 MiB).

```powershell
$env:M2_AUTOPILOT_HOLD_TIMER = '0'
$env:M2_AUTOPILOT_TRACE = "$trial/controls.csv"
$env:M2_RAM_TRACE = "$trial/sampled.bin"
$env:M2_RAM_TRACE_EVERY = '20'
& $runner "$trial/model" 4500 --pc-solo 1 --transmission automatic --race-mode normal --autopilot -1
python -B "$probe/pixie_lap.py" controls "$trial/controls.csv" "$trial/inputs.txt"
$env:M2_RAM_TRACE = "$trial/full.bin"
$env:M2_RAM_TRACE_EVERY = '1'
& $runner "$trial/model" 4500 --pc-solo 1 --transmission automatic --race-mode normal --inputs "$trial/inputs.txt"
python -B "$probe/pixie_lap.py" verify "$trial/full.bin" "$trial/sampled.bin"
```

`$probe` is the absolute path to this tools directory. The verifier expects the tested solo start at 837, checks frame 838 onward, and uses readings from the first 64 KiB of work RAM. The first crossing starts the measured loop. Each subsequent crossing must follow all 130 segments in order and advance both the car's counter and the HUD. The comparison covers every twentieth snapshot of that RAM region. It does not establish vehicle tuning on a physical wheel, pit operation or the final race result.

## Private Reborn course selector

This separate desktop experiment uses the same input files and pinned converter as the Pixie experiment above. Keep the generated code, catalogue, and track files local. Never point the normal build, installer or player profile at them.

1. Run `python -B tools/dc_course_probe/pack_courses.py $rom $cue $chips "$trial/courses"` in the converter environment. Use a new destination directory. For a rebuild, pass `--expected-catalog PATH` with the original `reborn_courses.inc` so a different set of regions or lap counts cannot be installed by mistake.
   The input may also be a local US .7z containing `Daytona USA (USA).cue` and `Daytona USA (USA) (Track 3).bin` at its root. This path requires Windows tar or bsdtar. A loose cue must name its data track in the same directory. The importer checks the US disc header and volume first. It prepares the five layouts in a temporary directory alongside the destination, then renames the complete set in one step. Extraction and conversion failures leave existing installations untouched.
   Each of the cs3 through cs7 directories needs five replacement regions. The optional `--bench` switch also copies stock audio and lookup files for the headless tool. `--cache` expects a trusted untimed set of the five converted directories and skips the disc checks. Older caches that still use the arcade pit routes or crew positions must be regenerated from the source disc. Keep their original build and catalogue together. The cache key for a new import includes the catalogue revision.
2. Generate a **private** daytona code directory from the cs5 program as in the Pixie experiment. Check the two drawing bounds against the stock generated sources. Keep the matching stock sound and TGP generated directories. The native drawing code is shared by the eight choices.
3. Configure a new desktop build with `-DM2_ROMSET=daytona`, `-DM2_GEN_ROOT=$trial/gen` and `-DM2_EXTRA_COURSES=$trial/courses`. The last argument points at a trusted locally generated C++ include directory. It is empty by default. Build daytona, test_home_menu_navigation and test_extra_courses, then run both navigation tests. In the app directory place `courses/csN/{program,main_data,copro_data,polygons,textures}.bin` for each layout. The executable checks their sizes and CRCs before constructing the game.
4. Use `daytona.exe --profile private-courses --rom $rom --direct-solo` and the selector under Play. Menu numbers 01–03 preserve the arcade ordering. 04–08 are Desert City, National Park Speedway, Circuit Pixie, Rin Rin Rink and Mermaid Lake. The same numbers without the leading zero work with `--start-solo`. The regular build still accepts only 1–3.

These are normal-direction, daylight, solo trials. The imported layouts reuse the existing guest slot 0 in memory with new course data. Each has separate EEPROM and per-length backup files under the profile. The normal lap counts are 4, 4, 8, 6 and 6. Grand Prix and Endurance use the original arcade multipliers, with new timing tables sized by checkpoints and laps. Each layout carries its eight seven-point pit routes from the disc, with the same coordinate offset as its road. Crew placement uses the braking point, departure heading and ground height. The original service routine controls the repair and releases the car back to the driver. Solo tests cover a damaged car entering the service zone on all five layouts. Long races and full laps still need separate validation. The car's lap counter is at 0x5051ef. 0x5010e0 advances at **each timing gate**, so its value alone does not prove a full lap.
