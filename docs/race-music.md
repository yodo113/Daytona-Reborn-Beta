# Local race playlist

The desktop player is opt-in. Existing profiles keep their soundtrack.
Run `python scripts/setup.py` before configuring an existing checkout to fetch
the pinned dr_libs headers. No external playback program or codec service is needed.

## Choose the music

In **Settings → Sound**, choose a folder. This enables **My playlist**.
The folder is local to this profile. If unset, the existing CD music directory
is used, or `musiques-locales` beside the executable. The CD and Dreamcast
directories are left alone. Use **Refresh** after adding files.

The player scans just the selected directory, skips subdirectories, symlinks
and unplayable files, and plays WAV, MP3 and FLAC files.
It accepts mono and stereo at 8–192 kHz. Tracks with an unknown duration still
show elapsed time. The cassette label reads local metadata. The other player
styles continue to show the filename without its extension.

Selecting circuit music or an Atelier track on the Windows home screen
disables the playlist. Selecting **My playlist** again preserves the previous
choice as a fallback if the directory is missing or contains no playable files.

## In the race

| Default | Action |
| --- | --- |
| F5 | Previous track |
| F6 | Pause or resume the music |
| F7 | Next track |
| F9 / F10 | Reduce or raise music volume by five percentage points |
| R | Cycle Repeat all → Repeat one → Shuffle → Repeat all |

The playback button in **Settings → Sound** and the in-race shortcut cycle
through the same modes. The symbol shows the current choice. Changing modes
keeps the current track and playhead. The profile remembers the mode.

- **Repeat all** starts at the first filename and wraps after the last one.
  This is the default for existing playlists.
- **Repeat one** replays the current track. Previous and Next still work,
  and the new selection repeats until the mode changes.
- **Shuffle** plays each file once per pass, with no immediate repetition
  across passes when there is more than one file. Switching to Shuffle
  counts the current track as the first selection. Previous retraces recent
  selections. The random cassette style is a separate visual choice.

Select a shortcut in Sound and press the new key. Escape cancels.
Driving bindings take priority. F8 and F11 remain reserved. If an existing
shortcut already uses R, keep that binding and assign another key to
**Playback mode**. The music controls do not pause the race.

To hear your playlist without the player on screen, leave **My playlist**
enabled and uncheck **Show in HUD** in **Settings → Sound**. The shortcuts
keep working. The player stays hidden even when the track changes. This
setting is separate from temporarily hiding a cassette after five seconds.

Under **Display and HUD**, enable **Show player in race** and choose a
**Player style**. Select Music, drag the panel on the track picture and
adjust its size from 75% to 160%. The profile stores the style, size and
position relative to the visible picture, including letterboxed races.

- **Compact** keeps the original footprint and abbreviates long filenames.
- **Green stereo** and **Amber stereo** show a volume dial, a scrolling
  dot-matrix display and a twelve-band spectrum. The six preset markers
  highlight tracks 1–6. Use the music shortcuts to control playback.
- **Modern** uses a scrolling title and a two-colour waveform-style meter.
- **Cassette tape** writes the artist and track title on a paper label.
  The stripes change colour between tracks. The reels follow playback time,
  including pauses. The left reel empties as the right one
  fills. For unknown durations both keep turning at their initial speeds.
  Long titles wrap to two lines, then turn a page every five seconds if
  needed. The label uses an installed handwriting font when available, with
  the interface font as a fallback for unsupported scripts. No fonts ship
  with the player.
- **Gold cassette** and **Silver cassette** have clear shells, three openings
  in each metal reel and a handwritten title strip. Both use the same
  transport and hiding options as **Cassette tape**.
- **Random cassette** shuffles Gold, Silver and Cassette tape locally.
  Each set of three uses every model once, with no immediate repeat at the
  boundary. A replay counts as a new track. Pausing, changing volume or
  bringing back the same hidden tape preserves its model. The editor cycles
  through examples independently of the race.

Both reels advance on the presentation clock, with small speed corrections
based on the decoded playback position. Pausing freezes them. If audio
stalls, they can coast for at most 75 ms beyond the last reported position.
The music stream, driving and network timing are unchanged.

### Handwritten labels

All cassette models read the same fields when a song opens. The player uses
MP3 ID3v2 text frames (TPE1 and TIT2, or TP1 and TT2) with ID3v1 fallback,
FLAC Vorbis comments (ARTIST and TITLE), and WAV RIFF INFO (IART and INAM)
or embedded ID3v2. It reads plain text, skips unsupported frames and ignores
blank fields. No network lookup or write to the music files is involved.

| Available fields | Label |
| --- | --- |
| Artist and title | Artist above the title when both fit, otherwise wrapped text |
| Title only | Title |
| Artist only | Artist and filename without its extension |
| Neither | Filename without its extension |

The label changes with the incoming tape. The old tape keeps its own label
during ejection. Filenames still determine playback order.

### Tape mechanism

The tray and all tape models take up 35% less width and height than the
original deck at the same size setting. The size slider and saved anchor
still apply. Switching to a non-cassette style keeps its original scale.

The cassette slides into a tray and a transparent lid closes over it.
Select **Hide after 5 s** next to the cassette style to show it briefly at
the start of the race and whenever the track, volume or pause state changes.
The lid opens, the tape ejects and the tray retracts. Playback continues
while hidden and the music shortcuts still work. Leave the option unchecked
for a persistent player. The placement image stays visible while editing.
Existing profiles keep the persistent setting.

All three cassette styles play a short insertion, latch and ejection sound
at the corresponding points in their travel. The sounds follow the master
and effects sliders and mute. They are independent of the music volume.
Set effects to zero to silence them along with the other sound effects.
The HUD editor is silent. The clips are synthesized locally once, with
no extra assets or network requests.

The editor animates an example without playing audio. In the race, the stereo
and modern styles scroll long titles with playback time. Pausing stops
the title and clears the meter. Titles that need other characters use the regular UI font. The
display follows only the local playlist, independently of engine sounds.

The visualizer reads decoded mono or stereo samples before gain, without
altering audio. Twelve band-pass filters cover 63 Hz to 10 kHz where the
sample rate permits. Per-channel energies are combined at about 60 Hz.
The worker uses queued frames to look up the current reading in a short
history. Muting clears the bars. Each track starts with new filter state.

## Implementation and tests

A worker probes headers and reads a first sample before adding each track.
During playback the worker owns the decoder and a separate SDL logical audio
device. The queue target is 150 ms, plus at most one 2,048-frame block.
A music pause stops only this stream. No filename, audio data, pause action
or volume change is added to network packets or emulated input.

Build and run the CTest targets `app_config`, `local_music`, `folder_player`,
`music_hud`, `app_controls`, `home_menu_navigation`, `net_cabinet`,
`background_motion` and `pose_interp` on Windows. The HUD test synthesizes
mouse drags and reloads a temporary profile for all eight styles at 16:9,
32:9 and 48:9. Audio tests cover tagged and untagged tracks, Unicode, partial
metadata, anti-phase stereo, low sample rates, mute, pause and release to
silence. The HUD tests also check the reel
radii and speeds, word wrapping and paging at five scales. The mechanism
is exercised at simulated presentation rates of 30, 60 and 120 Hz, including
consecutive skips, automatic hiding and waking while paused. It checks cue
order and counts at each rate, as well as peak levels and finite samples.
