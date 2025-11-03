#!/bin/bash


set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

echo -e "${GREEN}=== Raman Spectroscopy CCD Build Script ===${NC}"

# Check if west is installed
if ! command -v west &> /dev/null; then
    echo -e "${RED}Error: west not found. Please install Zephyr SDK.${NC}"
    exit 1
fi

# Parse arguments
BOARD="blackpill_f401cc"
BUILD_TYPE="debug"
CLEAN=0
FLASH=0
MENUCONFIG=0

while [[ $# -gt 0 ]]; do
    case $1 in
        -b|--board)
            BOARD="$2"
            shift 2
            ;;
        -r|--release)
            BUILD_TYPE="release"
            shift
            ;;
        -c|--clean)
            CLEAN=1
            shift
            ;;
        -f|--flash)
            FLASH=1
            shift
            ;;
        -m|--menuconfig)
            MENUCONFIG=1
            shift
            ;;
        -h|--help)
            echo "Usage: $0 [OPTIONS]"
            echo ""
            echo "Options:"
            echo "  -b, --board BOARD      Target board (default: blackpill_f401cc)"
            echo "  -r, --release          Build release version"
            echo "  -c, --clean            Clean before build"
            echo "  -f, --flash            Flash after build"
            echo "  -m, --menuconfig       Run menuconfig"
            echo "  -h, --help             Show this help"
            exit 0
            ;;
        *)
            echo -e "${RED}Unknown option: $1${NC}"
            exit 1
            ;;
    esac
done

echo -e "${YELLOW}Board: ${BOARD}${NC}"
echo -e "${YELLOW}Build Type: ${BUILD_TYPE}${NC}"

# Clean if requested
if [ $CLEAN -eq 1 ]; then
    echo -e "${YELLOW}Cleaning build directory...${NC}"
    rm -rf build
fi

# Run menuconfig if requested
if [ $MENUCONFIG -eq 1 ]; then
    echo -e "${YELLOW}Opening menuconfig...${NC}"
    west build -t menuconfig -b ${BOARD}
    exit 0
fi

# Build
echo -e "${YELLOW}Building project...${NC}"
if [ "$BUILD_TYPE" == "release" ]; then
    west build -b ${BOARD} -- -DCONFIG_DEBUG=n -DCONFIG_SPEED_OPTIMIZATIONS=y
else
    west build -b ${BOARD}
fi

echo -e "${GREEN}Build completed successfully!${NC}"

# Display binary info
echo ""
echo -e "${YELLOW}Binary Information:${NC}"
arm-none-eabi-size build/zephyr/zephyr.elf

# Flash if requested
if [ $FLASH -eq 1 ]; then
    echo ""
    echo -e "${YELLOW}Flashing to device...${NC}"
    west flash
    echo -e "${GREEN}Flashing completed!${NC}"
fi

echo ""
echo -e "${GREEN}=== Build Complete ===${NC}"
