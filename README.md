<p align="center"><img src="docs/banner.png" alt="Mantis Simulators" width="420"></p>

# Mantis VR Motion Cancellation Tool

For sim racing and flight sim rigs with motion. It locks your virtual head position in PC VR, so the rig moving you no longer moves your viewpoint around the cockpit. Pitch, roll and yaw stay live. No reference tracker or controller mounted on the rig is needed.

![Home screen](docs/home.png)

## Read this first: what it does and does not cancel

This is a rotation-only (3DoF) mode, **not full motion compensation**.

| | |
| --- | --- |
| Surge, sway and heave of your head | Cancelled |
| Head movement caused by the rig tilting | Cancelled |
| The rig's pitch, roll and yaw rotating your view | **Not cancelled** |
| Leaning to look around a pillar or closer at a dial | Off while locked, unless you use hold-to-lean, a lean zone or a deadzone |

## Features

- Works with OpenXR, SteamVR and OpenVR, and picks the right method automatically
- Cancelling strength (50 to 100%)
- Optional lean zone (10 to 40 cm): locked inside it, the view follows if you lean further
- Optional deadzone (2 to 20 cm): normal tracking inside it, the view locks if your head goes further and resumes when you return. Lean zone and deadzone can't both be on
- Hold-to-lean button: head tracking from where you are while held, back to your driving position on release
- Seat up, down, forward and back on wheel buttons, remembered for each game
- Smooth switching, and a lock timer that waits until the headset is worn and beeps a countdown
- Games tab: on/off and separate settings for each game. Looks for games in Steam, Meta, Epic and installed programs
- Live graph of your head movement and what the game sees
- Install check, one-click diagnostics and update notification
- Natural neck movement, or a rigid lock
- Keyboard shortcuts: Ctrl+Alt+F8 (hold to lean), Ctrl+Alt+F9 (on/off), Ctrl+Alt+F10 (recentre)

## Requirements

- 64-bit Windows
- A PC VR headset. Tested on Meta Quest 3 with Virtual Desktop (OpenXR/VDXR, SteamVR and OpenVR). Other headsets are untested.
- Games using the old Oculus SDK are not supported. Use their OpenXR or SteamVR mode.

## Install

1. Download the zip from [Releases](../../releases). Do not use the green **Code** button, which downloads source only.
2. Close any VR games. The installer tries to start SteamVR itself if you use it. If the SteamVR driver does not install, start SteamVR and leave it running, then install again.
3. Extract the whole folder somewhere permanent, for example `C:\Mantis\MotionCancellation`.
4. Run `MantisVRMotionCancellation.exe`, open **Setup** and click **Install / repair**. Restart SteamVR when it asks.
5. Start your game and sit in your normal position. After the headset is worn, the lock is taken 10 seconds later, with three countdown beeps. Recentre if needed.

The app does not need to stay open while you play. It only needs to be open for the Live graph.

**Updating from an earlier version:** close VR games and SteamVR, replace the folder's contents, then run **Setup > Install / repair**.

## Wheel buttons

![Wheel buttons screen](docs/wheel-buttons.png)

Open **Wheel buttons**, click **Assign button** and press a button. **Choose buttons that are not already assigned in your game**: the game still receives every press. D-pads and hat switches can't be assigned.

A high beep means the lock is on, a low beep means it is off, and a short beep means recentred. Three medium beeps count down to the first lock, followed by a higher one.

## Switching without the view moving

Turning the lock off, or holding lean, leaves the view exactly where it is and tracks your head from there. Turning it back on locks at that same view. Releasing lean returns to your driving position. After switching off and on in different positions the view can sit off-centre: press recentre to reset it.

## Troubleshooting

| Problem | Try |
| --- | --- |
| Not sure it installed | **Setup > Check install**. To ask for help, click **Copy diagnostics** and paste the result. It includes logs, game names and folder paths, which may show your Windows user name, so check it before posting publicly. |
| SteamVR driver not installed | Start SteamVR, then click **Install / repair** again. |
| Checking the install in SteamVR | Settings > Startup/Shutdown > Manage Add-ons shows `mantis_ht`. Settings > OpenXR > Manage OpenXR API Layers shows Mantis VR Motion Cancellation Tool. |
| No effect in SteamVR games | SteamVR Settings > Startup/Shutdown > Manage Add-ons: switch `mantis_ht` on. Turn off other motion compensation add-ons. |
| Picture swims with SteamVR and Virtual Desktop | Add `/DisableRenderPose` to the end of the Virtual Desktop Streamer shortcut's Target. |
| Wrong head position | Sit normally and press recentre. |
| Windows warns about the download | The files are not code-signed. |

Logs: **Setup > Open logs**. SteamVR's log is `vrserver.txt` in Steam's `logs` folder.

## Privacy

With **Setup > Check for updates** on, the app asks GitHub for the latest version number when it opens. Turn it off to stop that. Diagnostics are only copied to your clipboard and are not sent anywhere.

## Safety and anti-cheat

Use seated, and stop if you feel discomfort. The tool works by loading code into the VR runtime and games, which anti-cheat systems may block or object to. Use it online at your own risk.

## Uninstall

Open **Setup > Uninstall**, then delete the folder.

## Building from source

Needs Python 3.

```
pip install ziglang pillow
python build.py
```

The result is in `build/`. To run the tests on Linux:

```
g++ -std=c++17 -Isrc -Isrc/include tests/test_openxr.cpp -o test_openxr && ./test_openxr
g++ -std=c++17 -Isrc tests/test_lock.cpp -o test_lock && ./test_lock
g++ -std=c++17 tests/test_games.cpp -o test_games && ./test_games
g++ -std=c++17 -Isrc -Isrc/openvr tests/test_steamvr.cpp -o test_steamvr && ./test_steamvr
```

## Licence

Free for personal use. Not for sale or modified redistribution. See [LICENSE](LICENSE) and [third-party notices](THIRD_PARTY.md).
