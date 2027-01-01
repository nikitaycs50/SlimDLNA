#!/bin/bash
# Build script for SlimDLNA

set -e

echo "========================================="
echo "  SlimDLNA Build Script"
echo "========================================="
echo ""

# Check for required tools
echo "Checking dependencies..."

# Check for CMake
if ! command -v cmake &> /dev/null; then
    echo "❌ CMake not found"
    echo "   Install with: brew install cmake"
    exit 1
else
    echo "✓ CMake found: $(cmake --version | head -n1)"
fi

# Check for FFmpeg
if ! command -v ffmpeg &> /dev/null; then
    echo "❌ FFmpeg not found"
    echo "   Install with: brew install ffmpeg"
    exit 1
else
    echo "✓ FFmpeg found: $(ffmpeg -version | head -n1)"
fi

# Check for pkg-config (required by CMake to find libraries)
if ! command -v pkg-config &> /dev/null; then
    echo "❌ pkg-config not found"
    echo "   Install with: brew install pkg-config"
    exit 1
else
    echo "✓ pkg-config found"
fi

# Check for libmicrohttpd
if ! pkg-config --exists libmicrohttpd; then
    echo "❌ libmicrohttpd not found"
    echo "   Install with: brew install libmicrohttpd"
    exit 1
else
    echo "✓ libmicrohttpd found: $(pkg-config --modversion libmicrohttpd)"
fi

echo ""
echo "All dependencies satisfied!"
echo ""

# Create build directory
echo "Creating build directory..."
mkdir -p build
cd build

# Run CMake
echo "Configuring with CMake..."
# The cache contains library paths that are wrong after a "brew upgrade"
rm -f CMakeCache.txt
cmake ..

echo ""
echo "Building..."
make -j$(sysctl -n hw.ncpu)

echo ""
echo "========================================="
echo "  Build completed successfully!"
echo "========================================="
echo ""
echo "Binary location: $(pwd)/slimdlna"
echo ""
echo "To run the server:"
echo "  ./build/slimdlna ~/Movies"
echo ""
echo "Or install system-wide:"
echo "  cd build && sudo make install"
echo ""

