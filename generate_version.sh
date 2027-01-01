#!/bin/bash
# Auto-increment build number and generate version.h

VERSION_FILE="version.txt"
VERSION_HEADER="src/version.h"

# The product version is set in CMakeLists.txt, which passes it to this script
APP_VERSION="$1"
if [ -z "$APP_VERSION" ]; then
    echo "Usage: $0 VERSION (normally called by CMake)" >&2
    exit 1
fi

# Read current build number
if [ -f "$VERSION_FILE" ]; then
    BUILD_NUMBER=$(cat "$VERSION_FILE")
else
    BUILD_NUMBER=0
fi

# Increment build number
BUILD_NUMBER=$((BUILD_NUMBER + 1))

# Save new build number
echo "$BUILD_NUMBER" > "$VERSION_FILE"

# Get current date/time
BUILD_DATE=$(date "+%Y-%m-%d %H:%M:%S")
BUILD_TIMESTAMP=$(date "+%Y%m%d_%H%M%S")

# Generate version.h
cat > "$VERSION_HEADER" << EOF
#ifndef VERSION_H
#define VERSION_H

#define APP_VERSION "$APP_VERSION"
#define APP_BUILD_NUMBER $BUILD_NUMBER
#define APP_BUILD_DATE "$BUILD_DATE"
#define APP_BUILD_TIMESTAMP "$BUILD_TIMESTAMP"
#define APP_FULL_VERSION "$APP_VERSION (build $BUILD_NUMBER)"

#endif // VERSION_H
EOF

echo "Build #$BUILD_NUMBER generated at $BUILD_DATE"

