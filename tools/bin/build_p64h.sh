#!/bin/bash

#----------------------------------------------------------------------------
# Build script for p64h-openmpi
#
# (c) 2024 Microchip Technology Inc.
# SPDX-License-Identifier: MIT
#----------------------------------------------------------------------------

set -e  # Exit immediately if a command exits with a non-zero status.

SCRIPT_DIR=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )
TOP_DIR=$SCRIPT_DIR/../..
BUILD_DIR=$TOP_DIR/build
PLATFORM_RISCV_XLEN=64

TARGET="all"
CONFIG=""
CLEAN=0
GEN_OBJ_DUMP=1

if [[ -e "$SCRIPT_DIR"/p64h_share.sh ]]; then
  echo "Sourcing p64h_share.sh"
  "$SCRIPT_DIR"/p64h_share.sh
fi

. "$SCRIPT_DIR"/env.rc
. "$SCRIPT_DIR"/logging.sh

# source toolchain
. "$SCRIPT_DIR"/source_toolchain.sh linux

# default objdump/nm to the toolchain that was just sourced above,
# so the disassembly/symbol dump matches the toolchain used to build fw_dynamic/fw_jump
OBJDUMP=${OBJDUMP:-${CROSS_COMPILE}objdump}


#
# Generate disassembly listing for fw_dynamic.elf, fw_jump.elf
#
# Parameters:
#   $1 - firmware name, e.g. fw_dynamic or fw_jump
#
dump_debug_symbol() {
  local fw_name="$1"
  local fw_elf="$BUILD_DIR/platform/generic/firmware/$fw_name.elf"
  local fw_lst="$BUILD_DIR/platform/generic/firmware/$fw_name.lst"

  if [ ! -f "$fw_elf" ]; then
    log_error "ERROR: objdump for $fw_name not found: $fw_elf"
    return
  fi

  if [ ! -x "$OBJDUMP" ]; then
    log_error "ERROR: objdump not found or not executable: $OBJDUMP"
    exit 1
  fi

  log_info "... generating disassembly listing: $fw_lst"
  "$OBJDUMP" -D -S "$fw_elf" > "$fw_lst"
}

usage(){
    cat <<EOT
    $0 [options]

    Build OpenSBI for P64H target

      -c             Clean the build directory, then rebuild
      -C             Clean the build directory
      -config        Defconfig to use
      -target        Makefile.p64h target, default: 'all'
      -j <n>/-j<n>   Use <n> threads (default: 8)
      -objdump       Generate .lst disassembly listing for fw_dynamic/fw_jump
                     after build (uses \$OBJDUMP if set, else the sourced 
                     toolchain's objdump). Enabled by default.
      -no-objdump    Skip generating fw_dynamic/fw_jump .lst files
      -h             Print this help message
EOT

}

# parse cli args
while [ $# -gt 0 ]; do
  case "$1" in
    -c)
      CLEAN=1
      ;;
    -C)
      CLEAN=2
      ;;
    -config)
      shift
      CONFIG=$1
      ;;
    -target)
      shift
      TARGET=$1
      ;;
    -objdump)
      GEN_OBJ_DUMP=1
      ;;
    -no-objdump)
      GEN_OBJ_DUMP=0
      ;;
    -h)
      usage
      exit 0
      ;;
    *)
      echo "unrecognized option: $1"
      exit 1
      ;;
  esac
  shift
done

if [ $CLEAN -gt 0 ]; then
  log_info "... cleaning build at ${BUILD_DIR}"
  DEFCONFIG=p64h-defconfig
  if [ "${CONFIG}" != "" ]; then
    DEFCONFIG="p64h-defconfig-$CONFIG"
  fi

  if [ -e "platform/generic/configs/$DEFCONFIG" ]; then
    make -f p64h/makefile.p64h clean

    if [ "$CLEAN" -eq 2 ]; then
      exit 0
    fi
  fi
fi

make -f p64h/makefile.p64h CONFIG=$CONFIG $TARGET

if [ "$GEN_OBJ_DUMP" -eq 1 ]; then
  dump_debug_symbol fw_dynamic
  dump_debug_symbol fw_jump
fi
