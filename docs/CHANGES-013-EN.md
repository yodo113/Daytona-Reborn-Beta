## Beta 0.13 changes

- **Native HDR10 on Windows.** The launcher lets you change HDR10 output. The bottom-right indicator in the game menu shows the active output. If the display stays in SDR, check the status next to the setting for the reason.
- **Animated Beginner billboard.** Look for the Retro Upgrade Atelier logo before Sonic. Its animation takes 0.96 seconds per cycle. Profiles without a saved preference select the animated sign. It requires hardware Direct3D 12 and the included rua-96.bin file. To restore the arcade artwork, open **Settings → Game → Beginner billboard** and select **Original eyes**. The game applies the saved choice at the next launch.
- **Shadows and frame pacing.** The experimental renderer warms up the DXR driver during loading. Vehicle ground shadows account for the geometry receiving the light. The 120 fps smoothing option remains available. Actual frame rate depends on hardware, resolution and settings.
- **Dinosaur Canyon.** With the Direct3D 12 hardware renderer, enable experimental sun shadows to see these effects. Sun shadows are off by default. Fixed scenery casts shadows and shelters the air from sunlight. Tunnel openings can light the painted bodywork of both your car and opponents. The game calculates light probes from your ROM and caches them in your profile.
- **Local music.** Music selection now follows the selected course.
- **Known issues.** On Beginner, the wall, fence and some trees can still change shade as you approach.

### Watching and playing in HDR

1. Enable HDR on your monitor if required. In Windows 11, open **Settings → System → Display**, select the screen running the game, open **HDR** and turn on **Use HDR**. To use a compatible high-refresh display, choose **120 Hz** or higher under **Advanced display**. [Microsoft HDR settings](https://support.microsoft.com/en-us/windows/hardware/display-graphics/hdr-settings-in-windows)
2. In the launcher, choose hardware rendering and enable HDR10. Select Direct3D 12 or leave the API on automatic. Check for **HDR10** in the lower-right corner of the game menu. Enable 120 fps smoothing separately.
3. Retro Upgrade Atelier’s HDR demonstrations were recorded with the game outputting **HDR10** and the **dynamic setting** enabled on the capture setup. That setting can affect contrast and colour in the videos. NVIDIA filters are optional when playing in native HDR10. NVIDIA’s **RTX HDR** feature converts SDR games to HDR. [NVIDIA App features](https://www.nvidia.com/en-eu/geforce/news/nvidia-app-download-and-features/)
4. On YouTube, open **Quality** and look for **HDR** next to the resolution. On SDR devices YouTube provides an SDR conversion. A 60 fps HDR video can show gameplay that ran at 120 fps. [YouTube HDR playback](https://support.google.com/youtube/answer/7126552?hl=en)
