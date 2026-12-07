# F8 Tracker Firmware Build Guide

## Quick Start

The F8 Tracker firmware requires the JieLi toolchain and SDK to build for the FM-1 hardware.

### Prerequisites

1. **Linux x86_64 or macOS** (the toolchain runs in Docker on macOS)
2. **Docker Desktop** (required for running the toolchain in a container on macOS)
3. **Python 3** with required packages

### Setup

#### 1. Install Toolchain

Run this command to download and install the JieLi toolchain:

```bash
mkdir -p ~/.jieli
curl -fL --retry 3 https://pkgman.jieliapp.com/s/linux-toolchain | tar -xJ -C ~/.jieli
TC="$(ls -d ~/.jieli/jieli-linux-toolchains-* | sort | tail -1)"
ln -sfn "$(basename "$TC")" ~/.jieli/toolchain
```

The toolchain will be installed at `~/.jieli/toolchain`.

#### 2. Install SDK (Optional)

The SDK files are vendored in `ChoralRootFM1/tools/sdk/` but the build prefers an external checkout:

```bash
git clone --depth 1 --branch AC79NN_SDK_V1.2.1_2023-12-13 \
    https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git ~/fw-AC79_AIoT_SDK
```

Or copy from ChoralRootFM1:
```bash
mkdir -p ~/fw-AC79_AIoT_SDK/cpu/wl82/tools
cp -r ChoralRootFM1/tools/sdk/cpu/wl82/tools/* ~/fw-AC79_AIoT_SDK/cpu/wl82/tools/
```

#### 3. Create Conda Environment (Optional)

For Python build dependencies:

```bash
conda env create -f environment.yml
conda activate fm8-build
```

### Build

```bash
cd fw
./build.sh              # dev build: ../build/fw/f8tracker.fwsc
./build.sh --release    # release build: ../dist/firmware/f8tracker.fwsc
./build.sh --debug      # debug build: ../dist/debug/f8tracker-debug.fwsc
```

## Battery Meter Implementation

The battery meter has been added to the UI. It displays:

- **Icon**: 7x10 pixel battery at top-right of screen (pixel position 232, 2)
- **Bars**: 3 bars showing battery level
  - ≥67%: 3 green bars
  - ≥34%: 2 yellow bars  
  - ≥10%: 1 yellow bar
  - <10%: 0 bars (red shell)
- **Charging**: Light blue bars when USB power detected (fills one at a time every 500ms)
- **Level thresholds**: 67% (3 bars), 34% (2 bars), 10% (1 bar)

The implementation is in `fw/core/ui/ui.c`:

```c
battery(232);  // Draw battery at pixel position (232, 2)
```

## Files Modified

- `fw/core/ui/ui.c` - Added battery drawing function and call

## Troubleshooting

### "no toolchain in ~/.jieli/toolchain"
Download the toolchain using the command above. The download may take a few minutes.

### "no JieLi AC79 SDK"
The SDK files are vendored in ChoralRootFM1/tools/sdk/, or you can clone from Gitee as shown above.

### Docker errors on macOS
Make sure Docker Desktop is running and has access to the source directory.

## Cross-Compilation Notes

The build uses Docker by default (JIELI_DOCKER=1) to run the toolchain in a container.
Set `JIELI_DOCKER=0` to run natively on Linux x86_64.

## Emulator

To build the browser emulator (no toolchain required):

```bash
python3 -I emulator/build.py
```

Then open `emulator/index.html?dev` in Chrome.

## License

GPL-3.0-only. See LICENSE file.