# OBS Send for Ableton Live 12
Version 1.0.0, for Windows 10 and 11, 64-bit.

**Download:** [OBS-Send-for-Ableton.zip](https://github.com/BlindRyan/OBS-Send-for-Ableton/raw/main/downloads/OBS-Send-for-Ableton.zip) (the plugins, installer and this guide). Extract it, run `install.bat`, then follow the steps below.

## What this is

This package does the same job ReaRoute does for REAPER. It gets your Ableton Live mix into OBS Studio, so you can stream it to Twitch. Ableton keeps using your normal audio interface. You do not need a virtual cable or an extra driver.

It has two parts.
1. OBS Send is a VST3 effect that you put on Ableton's Master track. Ableton hears the audio exactly as before. A copy goes to OBS.
2. Ableton Send is an OBS plugin. It adds an audio source to OBS called "Ableton Live (OBS Send)".

Neither part has a custom graphical screen. OBS Send has three parameters, and Ableton Live 12 shows them in its own device panel, which works with NVDA and JAWS. The OBS side is a normal OBS source with one setting.


## Part 1. Install

1. Close Ableton Live and OBS Studio.
2. Open the folder you extracted, then run install.bat by pressing Enter on it.
3. Windows asks for administrator permission. Answer Yes, or press Alt+Y.
4. The window reads out each step. When it says "Installation finished", press any key to close it.

**The installer copies:**
- the OBS Send.vst3 folder into `C:\Program Files\Common Files\VST3`
- ableton-send.dll into `C:\Program Files\obs-studio\obs-plugins\64bit`

If Windows SmartScreen warns that install.bat is from an unknown publisher, choose More info, then Run anyway. The plugins are not code-signed.


## Part 2. Set up Ableton Live 12

1. Open Ableton Live. Open Settings with Ctrl+comma, then go to the Plug-ins tab.
2. Turn on "Use VST3 Plug-in System Folders". If it is already on, activate the Rescan button. Close Settings.
3. Move to the Master track to select it.
4. Open the Browser search with Ctrl+F, type OBS Send, then press Enter. The plugin loads onto the Master track.
5. Leave its three parameters at their defaults:
   - Send to OBS: On
   - OBS Slot: 1
   - OBS Level: 0.0 dB. This changes only the level going to OBS. What you hear in Ableton stays the same.

Put OBS Send last on the Master track, after any limiter, so OBS gets exactly the mix you hear.

Your microphones and instruments: set each audio track's input to your audio interface input, and set Monitor to In (or arm the track with Monitor on Auto). Anything you can hear through Ableton's Master track goes to OBS.


## Part 3. Set up OBS Studio

1. Open OBS Studio. In the OBS log, Help then Log Files then View Current Log, you should see the line "[ableton-send] loaded".
2. Move to the Sources list. Open the context menu with Shift+F10 or the Applications key, choose Add, then choose "Ableton Live (OBS Send)".
3. Give it a name, for example Ableton, then press Enter.
4. The properties window has one setting, "OBS Slot". Leave it at 1, then press Enter for OK.
5. The new source appears in the Audio Mixer. When Ableton plays, it should show signal there.

**Avoid echo or doubled audio:**
- Leave Audio Monitoring for this source set to "Monitor Off". You can find it in Edit, then Advanced Audio Properties. You already hear the mix through Ableton.
- If Ableton uses ASIO, which is normal, Desktop Audio in OBS will not pick up Ableton. If Ableton uses a Windows driver type like MME/DirectX instead, mute Desktop Audio in OBS so you do not get Ableton twice.
- If your voice is out of sync with your webcam, set a Sync Offset on the webcam or on this source in Advanced Audio Properties.

You can check everything with a local OBS recording before you go live on Twitch.


## Status and troubleshooting

**OBS writes these lines to its log:**
- "[ableton-send] slot 1: receiving audio from Ableton" means everything is connected.
- "[ableton-send] slot 1: no audio from Ableton" means OBS Send is not running. It may be off, Ableton may be closed, or Ableton's audio engine may be stopped.

**If OBS gets no audio:**
- Check that Send to OBS is On and that OBS Slot is the same number in Ableton and OBS.
- Make sure only one OBS Send uses a given slot. If two do, the first one keeps the slot and the second one is ignored.
- Ableton and OBS must run as the same Windows user. Do not run only one of them as administrator.

You can use more than one send. Put a second OBS Send on another track, set it to OBS Slot 2, and add a second "Ableton Live (OBS Send)" source in OBS with slot 2. That gives you separate volume control in OBS. Slots 1 to 8 are available.


## Uninstall

Run uninstall.bat and answer Yes to the administrator prompt.


## Technical notes

- Audio is passed through shared memory on your PC (`Local\AbletonOBSSend_SlotN`). The format is stereo 32-bit float at Ableton's sample rate, and OBS resamples it if needed. The added delay is about 2 to 10 milliseconds on top of Ableton's own buffer.
- The OBS plugin is built against the OBS 30 API, so it loads in OBS 30 and every newer version.
- This is a clean-room design. No REAPER or ReaRoute code was used.
- Source code is in the source folder, along with the build scripts. They use MinGW-w64, the MIT-licensed Steinberg VST3 SDK, and OBS's libobs headers.

## Repository layout

- `downloads/OBS-Send-for-Ableton.zip`: the ready-to-install package (plugins, `install.bat`, `uninstall.bat`, README).
- `source/`: source code and build scripts (`build_vst3.sh`, `build_obs.sh`), plus tests that run the code on Linux with stand-ins for Ableton and OBS.
- `install.bat`, `uninstall.bat`: the installer scripts that are also in the package.

## License

OBS Send for Ableton is free software, released under the GNU General Public License, version 2 or (at your
option) any later version. See [LICENSE](LICENSE). The OBS plugin uses OBS Studio's libobs, which is also GPL.
The VST3 plugin is built with Steinberg's VST3 SDK, which is MIT-licensed.
