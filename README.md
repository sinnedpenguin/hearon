# HearOn

A free, lightweight Windows VST3 plugin that streams live audio from your DAW straight to your phone, tablet, iPad, or another device over Wi-Fi. No cloud, no accounts, and no internet needed.

Your mix stays untouched. HearOn only sends a copy of the audio when a device is connected and streaming is turned on.

## Screenshots
<table>
  <tr>
    <th align="center">VST3 Plugin</th>
    <th align="center">Device Monitor</th>
  </tr>
  <tr>
    <td align="center" valign="top">
      <img src="https://github.com/user-attachments/assets/bd4e165b-4828-4aee-b247-fea93294e196" width="370" alt="PocketMonitr VST3 Plugin" />
    </td>
    <td align="center" valign="top">
      <img src="https://github.com/user-attachments/assets/afb78339-0562-4890-a4b7-b2a1ccdc91df" width="320" alt="PocketMonitr Device Monitor" />
    </td>
  </tr>
</table>

## Who Is This For?
For anyone making music on a Windows DAW, whether you're mixing, recording, or doing covers, who wants to hear how it really sounds on a phone or tablet in real time without exporting and sending files over and over again.

## Features
- **Works in any Windows VST3 DAW** (REAPER, FL Studio, Ableton Live, Cubase, Studio One, etc.).
- **No app to install** - opens in any modern browser on your phone, tablet, iPad, or computer.
- **Controls on your device:** adjust your device's volume, streaming quality (`Auto` / `High` / `Medium` / `Low`), and `Stereo` / `Mono`.
- **Live info:** shows delay (latency) in the plugin window, plus audio quality/speed and connection status.
- **Easy setup:** automatically finds your local address, shows a QR code to scan, and includes a **Copy** button.

## Install
1. Go to the [Releases](../../releases) page and download **`HearOn-win64-vst3-v1.0.0.zip`**.
2. Unzip the file and copy **`HearOn.vst3`** into `C:\Program Files\Common Files\VST3`, or whichever folder your DAW uses for VST3 plugins.
3. Open your DAW, rescan your VST3 plugins, and add **HearOn** to the end of your **Master track** FX chain.
4. If Windows Firewall pops up, check **Private networks** and click **Allow** so your devices can connect over Wi-Fi.

## How to Use
1. Open the HearOn plugin window in your DAW.
2. Make sure your phone or tablet is on the **same Wi-Fi**, then scan the QR code with its camera, or click **Copy** and open the link in any browser.
  - *Tip:* If your camera only shows **Copy** instead of opening the page, scan with Google Lens, or paste the link once and add it to your Home Screen.
3. Tap the screen once to turn on sound (browsers require a tap first), then hit play in your DAW.
4. Keep your device screen on and the browser open while listening.

## Controls
- **On your computer (plugin window):** Max quality, sample rate, buffer size (`40–300 ms` - lower means less delay, higher means fewer dropouts), live delay (latency) readout, **Start / Stop**, **Disconnect all**, and **Copy** link.
- **On your device (browser):** Volume (that device only), quality (`Auto` lowers quality automatically if Wi-Fi gets shaky), `Stereo` / `Mono`, **Reconnect**, and **Disconnect**.

## Build from Source
Push to GitHub (or run manually in the **Actions** tab) to build automatically using `.github/workflows/build.yml`. To build on your own Windows PC, you'll need CMake 3.22+, Git, and Visual Studio C++ Build Tools:

```powershell
cmake -B build -A x64
cmake --build build --config Release
```

The version number is set in `CMakeLists.txt` (`project(HearOn VERSION ...)`).

## License
Licensed under the [MIT License](LICENSE).

## Donation

<a href="https://ko-fi.com/O4O1QRSMK" target="_blank" rel="noopener noreferrer">
  <img src="https://storage.ko-fi.com/cdn/kofi3.png?v=6" height="36" alt="Support me on Ko-fi" />
</a>
