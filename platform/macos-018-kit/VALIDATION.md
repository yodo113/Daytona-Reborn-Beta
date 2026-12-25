# Mac 0.18 M1-R2: validation source (not a player release)
 
Reference: 0.18-beta, commit bfd31f2aebe26cef4942da0a7adaab5bca7c1a67.
The previous 0.16.5 Mac test remains available historically. The installer uses a verified local source folder; it refuses to overwrite an existing version and never sends or copies a ROM to the application. Personal music files remain local.

The 0.18 core is retained. The Mac candidate adds a personal-file music selector, native architecture checks and isolated preferences, with direct LAN (same 0.18 game version) still awaiting testing. Automatic router mapping and Internet relay are disabled. Windows-only HDR10/DXR, Nightona and local multi-process helper are outside this candidate.

Preliminary host checks (Linux x86_64, not macOS): nine targeted CTest checks, eleven assembly tests, three simulated desktop selection journeys passed using digital silence. The candidate itself has no audio files, ROM or game binary. No Apple hardware, native build or real race is certified.

The branch's CI is strictly a ROM-free developer probe on standard public macOS ARM64 and Intel runners. It links inert entry points, verifies a temporary bundle and deletes it. A genuine game build is local to the player using their own ROM. No release or player download is advertised from this branch. Real macOS hardware tests, Metal, audio, fullscreen, controls and cross-platform LAN remain necessary.
