#!/bin/bash
# FM-8 firmware build setup script
# This script sets up the build environment and toolchain

set -e

echo "=== FM-8 Firmware Build Setup ==="

# Check if we're on Linux
if [[ "$(uname)" != "Linux" ]]; then
    echo "WARNING: JieLi toolchain requires Linux x86_64"
    echo "You are running: $(uname -s) $(uname -m)"
    echo ""
fi

# Default paths
JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"

echo ""
echo "Checking toolchain location..."
if [ -d "$JIELI_TOOLCHAIN" ]; then
    echo "  Found JieLi toolchain at: $JIELI_TOOLCHAIN"
    if [ -f "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ]; then
        echo "  ✓ clang found"
    else
        echo "  ✗ clang not found at pi32v2/bin/"
    fi
else
    echo "  JieLi toolchain not found at: $JIELI_TOOLCHAIN"
    echo ""
    echo "  To install the toolchain:"
    echo "  1. Download JieLi Linux toolchain from their website"
    echo "  2. Extract to: $JIELI_TOOLCHAIN"
    echo "  3. The toolchain should have pi32v2/ and common/ directories"
fi

echo ""
echo "Checking AC79 SDK location..."
if [ -d "$AC79_SDK" ]; then
    echo "  Found AC79 SDK at: $AC79_SDK"
    if [ -f "$AC79_SDK/cpu/wl82/tools/uboot.boot" ]; then
        echo "  ✓ uboot.boot found"
    else
        echo "  ✗ uboot.boot not found"
    fi
else
    echo "  AC79 SDK not found at: $AC79_SDK"
    echo ""
    echo "  To install the SDK:"
    echo "  1. Download AC79NN_SDK_V1.2.1_2023-12-13 from JieLi"
    echo "  2. Extract to: $AC79_SDK"
fi

echo ""
echo "Conda environment setup..."
if command -v conda &> /dev/null; then
    echo "  Conda found: $(conda --version)"
    echo ""
    echo "  To create the build environment:"
    echo "    cd $(pwd)"
    echo "    conda env create -f environment.yml"
    echo "    conda activate fm8-build"
else
    echo "  Conda not found. Install Miniconda or Mambaforge from https://conda.io/"
fi

echo ""
echo "=== Build Commands ==="
echo ""
echo "After setting up the toolchain and SDK:"
echo "  cd $(pwd)/fw"
echo "  ./build.sh              # dev build"
echo "  ./build.sh --release    # release build"
echo ""
echo "To use the build environment:"
echo "  conda activate fm8-build"
echo ""