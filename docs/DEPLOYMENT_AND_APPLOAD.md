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

## 2. Installing the Official `ferrari` Yocto SDK

Download the matching Paper Pro (`ferrari`) toolchain installer from <https://developer.remarkable.com/documentation/sdk> onto an `x86_64` Linux host (or an `x86_64` OrbStack / Docker Linux container on Apple Silicon macOS):

```bash
chmod +x remarkable-production-image-*-ferrari-public-x86_64-toolchain.sh
./remarkable-production-image-*-ferrari-public-x86_64-toolchain.sh -d /opt/codex/ferrari/sdk -y
```

> **macOS with OrbStack / Docker:** Because the official SDK is an `x86_64` Linux self-extracting archive, you can run it seamlessly on Apple Silicon inside a Rosetta-accelerated container:
> ```bash
> docker run --rm -it --platform linux/amd64 \
>   -v "$PWD":/work -w /work ubuntu:24.04 bash
> ```

---

## 3. One-Command Cross-Compile & Standalone Deployment (`deploy.sh`)

From your Linux host (with the Paper Pro connected at `10.11.99.1` or `REMARKABLE_HOST=<ip>`):

```bash
./deploy.sh
```

What `deploy.sh` does:
1. Automatically locates and `source`s `environment-setup-cortexa53-crypto-remarkable-linux` (or uses `$SDK_ENV`).
2. Configures CMake (`-DCMAKE_BUILD_TYPE=Release -DFAB_DEVICE=ON`) and compiles `fabcad` + `fabcad-evdev-probe`.
3. Creates `/home/root/fabcad/projects/` and `/home/root/fabcad/exports/` on the Paper Pro.
4. Stops `xochitl` (`systemctl stop xochitl`), copies the binaries via `scp` to `/home/root/fabcad/`, and launches FabCAD with `QT_QPA_PLATFORM=epaper`.
5. Automatically restarts `xochitl` when you exit (`Ctrl+C`).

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
