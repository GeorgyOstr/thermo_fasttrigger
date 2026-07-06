# thermo_fasttrigger

Thermal-event-triggered high-speed video capture.

An **Optris PI 640** thermal camera continuously watches the scene. A **XIMEA MC050MG** high-speed camera continuously records into a RAM ring buffer. When the thermal camera detects a trigger condition (e.g. any pixel exceeding a temperature threshold), the software freezes the ring buffer and writes out a short high-speed clip covering **±1 second around the trigger at 1000 fps** (~2000 frames).

```
 ┌───────────────┐   temperature      ┌──────────────────────────────┐
 │ Optris PI 640 │ ─── frames ──────► │  trigger logic               │
 │ (thermal)     │    (32 Hz)         │  any pixel > threshold?      │
 └───────────────┘                    └──────────────┬───────────────┘
                                                     │ trigger
 ┌───────────────┐   1000 fps         ┌──────────────▼───────────────┐
 │ XIMEA MC050MG │ ─── frames ──────► │  RAM ring buffer (≥ 2 s)     │
 │ (high-speed)  │                    │  on trigger: dump ±1 s clip  │
 └───────────────┘                    └──────────────┬───────────────┘
                                                     │
                                              recordings/  (raw / video)
```

## How it works

1. **Continuous acquisition.** The XIMEA camera free-runs at the configured frame rate. Every frame is copied into a preallocated ring buffer in RAM sized to hold at least `pre_seconds + post_seconds` of video (default 2 s → 2000 frames at 1000 fps).
2. **Thermal monitoring.** The Optris PI 640 streams radiometric frames (640×480 @ 32 Hz). Each frame is checked against the trigger condition.
3. **Trigger.** The default condition is simple: *any pixel above an absolute temperature threshold* (e.g. 100 °C). A relative mode (*any pixel rises more than Δ °C above the rolling scene baseline*) is also available.
4. **Capture.** On trigger, the ring buffer already contains the last `pre_seconds` of video. Acquisition continues for `post_seconds` more, then the whole ±1 s window is written to disk together with the triggering thermal frame and a metadata JSON (timestamps, trigger pixel, temperature).
5. **Re-arm.** After a configurable cooldown, the system re-arms and waits for the next event.

### Frame-rate / bandwidth note

The MC050MG (CMV2000-based, USB3) does **not** reach 1000 fps at full 2464×2056 resolution. High frame rates require reducing the ROI height and/or enabling higher-speed readout. Typical working point for 1000 fps is an ROI in the ballpark of 640×200–300 px @ 8 bit. The software prints the achievable maximum frame rate for the configured ROI on start and refuses to run if the requested rate is not reachable.

Memory budget example: 640×240 @ 8 bit × 2000 frames ≈ **300 MB** — comfortably in RAM. Full-width ROIs need proportionally more; the buffer size is printed on start.

## Requirements

- Linux x86_64 (tested on Ubuntu 22.04/24.04)
- USB3 ports for both cameras (separate host controllers recommended)
- ≥ 4 GB free RAM (depends on ROI, see above)
- Fast disk (NVMe recommended) for clip dumps
- C++17 compiler, CMake ≥ 3.16
- **XIMEA xiAPI** SDK
- **Optris OTC SDK** (Optris Thermal Camera SDK)

## Installation

### Quick install (scripts)

Two helper scripts install the SDKs, apply the required USB tuning and verify
the cameras are visible. Both auto-detect ARM systems (e.g. NVIDIA Jetson) and
download the matching packages:

```bash
./scripts/install_ximea.sh      # xiAPI + usbfs tuning + camera detection
./scripts/install_optris.sh     # OTC SDK (or legacy libirimager on old Ubuntu) + detection
```

Useful flags: `--detect` (skip install, only check the camera is connected),
`install_optris.sh --legacy` (force the legacy libirimager SDK). Then continue
with [building the software](#3-build-this-software).

The manual steps below do the same thing.

### 1. Install the XIMEA SDK (xiAPI)

```bash
sudo apt install -y build-essential linux-headers-"$(uname -r)"
# x86_64 — on ARM (Jetson) use ximea_linux_arm_sp.tgz instead
curl -fLO https://updates.ximea.com/public/ximea_linux_sp.tgz
tar xzf ximea_linux_sp.tgz
cd package
sudo ./install          # add -pcie for PCIe cameras
# allow high USB memory usage (required for high-fps streaming)
sudo tee /etc/rc.local >/dev/null <<'EOF'
#!/bin/sh
echo 0 > /sys/module/usbcore/parameters/usbfs_memory_mb
exit 0
EOF
echo 0 | sudo tee /sys/module/usbcore/parameters/usbfs_memory_mb
# add yourself to the plugdev group used by the udev rules
sudo usermod -aG plugdev "$USER"
```

Log out/in (or reboot) so the group change takes effect.

### 2. Install the Optris OTC SDK

The [Optris Thermal Camera SDK](https://github.com/Optris/otcsdk_downloads) is
Optris's current SDK for the PI/Xi series (successor of the legacy
Evocortex `libirimager` / IRImagerDirect SDK). Packages are published as
GitHub releases for Ubuntu 22.04 and 24.04:

```bash
OTC_VER=11.3.0
curl -fLO "https://github.com/Optris/otcsdk_downloads/releases/download/v${OTC_VER}/otcsdk-${OTC_VER}-ubuntu-$(lsb_release -rs)-$(dpkg --print-architecture).deb"
sudo apt install -y ./otcsdk-${OTC_VER}-ubuntu-*.deb
```

Check the [releases page](https://github.com/Optris/otcsdk_downloads/releases)
for newer versions; API documentation lives at
<https://optris.github.io/otcsdk_downloads/>.

Then plug in the PI 640 and verify the SDK sees it:

```bash
otc_find_devices --exit --connection usb
```

Calibration files are handled automatically: on first connection the SDK
looks for them on the device, then the filesystem, then downloads them from
the internet — so make sure the first connect happens with internet access.
(`lsusb | grep -i 20b1` shows the raw USB device if `otc_find_devices` finds
nothing.)

The OTC SDK also ships `arm64` packages, so a Jetson on JetPack 6
(Ubuntu 22.04) can use the same commands — `dpkg --print-architecture`
resolves to `arm64` automatically.

#### Legacy alternative: libirimager (IRImagerDirect SDK)

For systems the OTC SDK has no package for — notably Jetsons on older
JetPack releases (Ubuntu 18.04/20.04) — fall back to the legacy Evocortex
SDK, still hosted at [sdk.optris.com](https://sdk.optris.com/downloads/)
(`amd64` and `arm64` builds, docs at
<https://sdk.optris.com/libirimager2/html/>):

```bash
sudo apt install -y libusb-1.0-0-dev
curl -fLO "https://sdk.optris.com/libirimager-8.9.3-$(dpkg --print-architecture).deb"
sudo dpkg -i libirimager-8.9.3-*.deb

sudo ir_download_calibration   # one-time calibration download (needs internet)
ir_find_serial                 # verify: prints the connected imager's serial
```

The legacy SDK exposes a different C++ API (`evo::IRImager`), so the build
selects the backend at configure time: `cmake -B build -DTHERMAL_SDK=otc`
(default) or `-DTHERMAL_SDK=libirimager`.

### 3. Build this software

```bash
sudo apt install -y build-essential cmake libyaml-cpp-dev
git clone <this-repo-url> thermo_fasttrigger
cd thermo_fasttrigger
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

The binary is `build/thermo_fasttrigger`.

### 4. Detect cameras and create a config

If `config.yaml` does not list camera serial numbers, run detection — it scans for XIMEA and Optris devices and writes what it finds into the config:

```bash
./build/thermo_fasttrigger --detect               # print detected cameras
./build/thermo_fasttrigger --detect --write-config config.yaml   # fill serials into config
```

### 5. Run

```bash
./build/thermo_fasttrigger --config config.yaml
```

On start the program:

1. prints the full effective configuration (file values + defaults),
2. connects to both cameras (auto-detecting them if serials are missing from the config, and telling you what it picked),
3. verifies the requested frame rate is achievable for the configured ROI,
4. allocates the ring buffer and reports its size,
5. arms and waits for triggers. `Ctrl-C` shuts down cleanly.

Example startup output:

```
=== thermo_fasttrigger ===
config file        : config.yaml
thermal camera     : Optris PI 640  serial 21054321  32 Hz  T-range -20..900 °C
high-speed camera  : XIMEA MC050MG  serial 12345678  ROI 640x240 @ (912,908)  1000 fps  8 bit
ring buffer        : 2000 frames (1.0 s pre + 1.0 s post)  ~300 MB
trigger            : any pixel > 100.0 °C   cooldown 5 s
output             : ./recordings   format: raw + mkv
ARMED — waiting for thermal trigger...
```

## Configuration

Everything lives in one YAML file, `config.yaml`:

```yaml
# ---- thermal camera (trigger source) -------------------------------
thermal:
  serial: 0            # 0 = auto-detect first Optris device
  # temperature measurement range of the PI 640; must match a range
  # supported by the calibration files: [-20,100], [0,250], [150,900]
  temp_range: [0, 250]
  framerate: 32        # PI 640 native: 32 Hz (VGA) or 125 Hz (640x120)
  emissivity: 0.95
  transmissivity: 1.0

# ---- high-speed camera (recorder) ----------------------------------
ximea:
  serial: ""           # "" = auto-detect first XIMEA device
  framerate: 1000      # fps; checked against ROI limits on start
  exposure_us: 900     # must be < 1/framerate
  gain_db: 0.0
  bit_depth: 8         # 8 or 10/12 (raw)
  roi:                 # reduced ROI is required to reach 1000 fps
    width: 640
    height: 240
    offset_x: 912      # centered on the 2464x2056 sensor
    offset_y: 908

# ---- trigger --------------------------------------------------------
trigger:
  mode: absolute       # absolute | delta
  threshold_c: 100.0   # absolute: fire when any pixel > threshold_c
  delta_c: 100.0       # delta: fire when any pixel > baseline + delta_c
  min_pixels: 1        # how many pixels must exceed to count as a trigger
  cooldown_s: 5        # ignore triggers this long after an event

# ---- recording ------------------------------------------------------
recording:
  pre_seconds: 1.0     # video kept from before the trigger
  post_seconds: 1.0    # video recorded after the trigger
  output_dir: ./recordings
  format: raw          # raw (frame dump + index) | mkv (FFV1 lossless)
  save_thermal_frame: true   # save the triggering thermal frame as PNG + CSV
```

## Output

Each event creates a timestamped directory:

```
recordings/2026-07-05_14-32-11.482/
├── clip.raw            # 2000 frames, tightly packed, 8-bit mono
├── clip.idx            # per-frame hardware timestamps
├── clip.mkv            # (if format: mkv) lossless FFV1, playable anywhere
├── thermal.png         # thermal frame that fired the trigger
├── thermal.csv         # its raw temperature matrix (°C)
└── event.json          # trigger time, pixel coords, max temp, config snapshot
```

`clip.raw` can be converted later with ffmpeg:

```bash
ffmpeg -f rawvideo -pix_fmt gray -s 640x240 -r 1000 -i clip.raw -c:v ffv1 clip.mkv
```

## Project layout

```
src/
├── main.cpp            # CLI, config printing, arming loop
├── config.{h,cpp}      # YAML config load / validate / print
├── thermal_camera.*    # Optris PI 640 (OTC SDK or legacy libirimager backend)
├── ximea_camera.*      # MC050MG via xiAPI, acquisition thread
├── ring_buffer.*       # lock-free preallocated frame ring
├── trigger.*           # threshold / delta trigger evaluation
└── writer.*            # async clip + metadata dump
scripts/
├── install_optris.sh   # Optris SDK install + camera detection (x86/ARM aware)
└── install_ximea.sh    # xiAPI install + USB tuning + camera detection (x86/ARM aware)
config.yaml             # default configuration
CMakeLists.txt
```

## Troubleshooting

- **XIMEA frames drop at high fps** — make sure `usbfs_memory_mb` is `0` (unlimited), the camera is on a dedicated USB3 controller, and no USB hub is in between.
- **Thermal camera connects but no temperatures** — the serial-specific calibration files must be fetched once with internet access (automatic on first connect with the OTC SDK, `sudo ir_download_calibration` with the legacy SDK); afterwards it works offline.
- **Requested 1000 fps refused** — shrink the ROI height; the startup log prints the maximum achievable fps for the current ROI.
- **Trigger fires constantly** — your threshold is inside the ambient range; raise `threshold_c` or switch to `mode: delta`.
