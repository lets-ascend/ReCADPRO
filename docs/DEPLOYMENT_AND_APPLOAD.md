# Building, Deploying & AppLoad (`xovi`) Integration — reMarkable Paper Pro

FabCAD targets the **reMarkable Paper Pro** (codename `ferrari`, `aarch64`, 2160 × 1620 px, 229 PPI, 11.8" E Ink Gallery 3 color display) using C++20 and Qt 6 Quick (`Qt6::Core`, `Qt6::Gui`, `Qt6::Qml`, `Qt6::Quick`).

---

## 1. Device Prerequisites

1. **Enable Developer Mode** on your reMarkable Paper Pro:
   - Open **Settings -> General -> Software -> Advanced -> Developer mode**.
   - Follow the on-device prompt (note: enabling Developer Mode for the first time resets user storage, so sync to cloud first).
   - Connect the USB-C cable and find the root SSH password under **Settings -> General -> Help -> Copyrights and licenses** (SSH listens on `root@10.11.99.1` over USB-C, or over Wi-Fi if enabled).
2. **Set up passwordless SSH (recommended):**
   ```bash
   ssh-copy-id root@10.11.99.1
   ```

---

## 2. One-Time macOS Setup (`setup-paperpro-mac.sh`)

Because macOS uses a case-insensitive APFS filesystem by default (which breaks Linux Yocto sysroot header symlinks if extracted directly onto your Mac drive), FabCAD includes an automated **OrbStack / Docker** setup script that stores the extracted Yocto SDK inside a persistent `ext4` Docker volume (`fabcad-ferrari-sdk-vol`):

1. Download the Paper Pro (`ferrari`) toolchain matching your tablet's OS version from <https://developer.remarkable.com/documentation/sdk> into `~/Downloads`:
   - **Recommended (reMarkable OS 3.27+):** grab the **`aarch64`** host installer (`remarkable-production-image-*-ferrari-public-aarch64-toolchain.sh`) — it runs at **100% native Apple Silicon speed** in OrbStack!
   - *(Older firmware `< 3.27` `x86_64` installers are also auto-detected and run transparently via Rosetta.)*
2. Plug in your Paper Pro via USB-C (with Developer Mode enabled) and run:
   ```bash
   ./scripts/setup-paperpro-mac.sh
   ```
   This script:
   - Probes `root@10.11.99.1`, prints your Paper Pro's exact OS version, and installs your `~/.ssh/id_ed25519.pub` key for passwordless SSH.
   - Extracts the `ferrari` SDK installer from `~/Downloads` into the `fabcad-ferrari-sdk-vol` Docker volume.

*(On a native Linux workstation, simply run the `.sh` installer directly to `/opt/remarkable-sdk`.)*

---

## 3. One-Command Cross-Compile & Deploy (`deploy.sh`)

From **either macOS or Linux** (with your Paper Pro connected at `10.11.99.1` or `REMARKABLE_HOST=root@<wifi-ip>`):

```bash
./deploy.sh
```

What `deploy.sh` does:
1. On macOS, cross-compiles inside the `fabcad-ferrari-sdk` OrbStack container; on Linux, sources the SDK directly.
2. Builds Release `aarch64` binaries (`fabcad` + `fabcad-evdev-probe`).
3. Creates `/home/root/fabcad/projects/` and `/home/root/fabcad/exports/` on the Paper Pro and installs `/etc/systemd/system/fabcad.service` (which automatically stops `xochitl` on start and restarts `xochitl` on exit).
4. Launches FabCAD with `QT_QPA_PLATFORM=epaper`.

Useful flags:
```bash
./deploy.sh --build-only   # Cross-compile without connecting to a device
./deploy.sh --no-launch    # Deploy binary to /home/root/fabcad/ without launching
```

### Digitizer Calibration & Diagnostics (`fabcad-evdev-probe`)

If you ever want to inspect raw `/dev/input/event*` capabilities or customize digitizer calibration on firmware updates:

```bash
ssh root@10.11.99.1 /home/root/fabcad/fabcad-evdev-probe
```

Optional calibration overrides live in `/home/root/fabcad/calibration.json`:
```json
{
  "swapXY": false,
  "invertX": false,
  "invertY": false,
  "scaleX": 1.0,
  "scaleY": 1.0,
  "offsetX": 0.0,
  "offsetY": 0.0,
  "screenWidth": 2160,
  "screenHeight": 1620
}
```

---

## 4. Launching Directly from Stock `xochitl` via `AppLoad` (`xovi`)

To launch FabCAD directly from a tile inside the Paper Pro's native `xochitl` home screen (without stopping `xochitl` manually over SSH), install **XOVI** + **`rm-appload`** (`qtfb-shim`):

### Step 1: Install XOVI & AppLoad on Paper Pro
Follow the official [`xovi`](https://github.com/asivery/xovi) and [`rm-appload`](https://github.com/asivery/rm-appload) releases for `ferrari` (`aarch64`), verifying `/home/root/xovi/exthome/appload` exists and `qt-resource-rebuilder` has rebuilt the `xochitl` resource hash table for your OS version.

### Step 2: Register FabCAD in AppLoad
Run the included installer script from your host:

```bash
./appload/install-appload.sh
```

Or manually on the Paper Pro:
```bash
mkdir -p /home/root/xovi/exthome/appload/fabcad
cp /path/to/appload/manifest.json /home/root/xovi/exthome/appload/fabcad/manifest.json
cp /path/to/appload/launch-appload.sh /home/root/fabcad/launch-appload.sh
chmod +x /home/root/fabcad/launch-appload.sh /home/root/fabcad/fabcad
/home/root/xovi/start
```

### How It Works Under AppLoad
- `appload/manifest.json` registers `io.fabcad.paperpro` (`loadsBackend: false`, `canUnload: true`) pointing at `/home/root/fabcad/launch-appload.sh`.
- When launched via AppLoad / `qtfb`, `launch-appload.sh` preserves the injected `qtfb` framebuffer QPA environment so AppLoad manages window switching cleanly; when invoked standalone from SSH, it falls back to `QT_QPA_PLATFORM=epaper`.
- All `.fabcad` projects are saved to `/home/root/fabcad/projects/` and `.dxf` / `.svg` / `.pdf` / `.png` exports are written to `/home/root/fabcad/exports/`.
