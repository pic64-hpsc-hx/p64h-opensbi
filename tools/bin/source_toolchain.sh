#!/bin/bash
#----------------------------------------------------------------------------
# install_toolchain.sh
#
# This script is used to source the toolchain locally or download/install it
#
# (c) 2024 Microchip Technology Inc.
# SPDX-License-Identifier: MIT
#----------------------------------------------------------------------------
# shellcheck disable=SC1091,SC1090

bin_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" &>/dev/null && pwd)
top_dir=$(realpath "$bin_dir"/../../)
build_dir=$top_dir/build

linux_toolchain_release_version=$("$bin_dir"/install_toolchain.sh linux -v)
rtems_toolchain_release_version=$("$bin_dir"/install_toolchain.sh rtems -v)
gcc_version=$("$bin_dir"/install_toolchain.sh linux -gcc-version)

toolchain_os="$1"
[[ -z "$toolchain_os" ]] && log_error "ERROR: Toolchain OS is undefined. Please provide a Toolchain version to install." && exit 1

source_toolchain() {

  . "$bin_dir/check_os_version.sh"

  if [[ "$toolchain_os" == "linux" ]]; then
    TOOLS_DIR=P64hTools-$linux_toolchain_release_version-x86_64-linux-$TOOL_VER
    : "${P64H_LINUX_TOOLCHAIN_SUB_DIR:=riscv64-unknown-linux-toolsuite-$linux_toolchain_release_version}"
  elif [[ "$toolchain_os" == "rtems" ]]; then
    TOOLS_DIR=P64hRtemsTools-$rtems_toolchain_release_version-x86_64-linux-$TOOL_VER
    : "${P64H_RTEMS_TOOLCHAIN_SUB_DIR:=rtems-6.1-2025.04.25/6}"
  elif [[ "$toolchain_os" == "metal" ]]; then
    TOOLS_DIR=P64hTools-$linux_toolchain_release_version-x86_64-linux-$TOOL_VER
    : "${P64H_METAL_TOOLCHAIN_SUB_DIR:=riscv64-unknown-elf-gnu-toolsuite-$linux_toolchain_release_version}"
  else
    log_error "ERROR: Toolchain OS '$toolchain_os' is not an installable toolchain." && exit 1
  fi

  # source local toolchain location
  if [[ -e "$bin_dir"/source_toolchain_local.rc ]]; then
    . "$bin_dir"/source_toolchain_local.rc
  fi

  : "${TOOLS_BASE_DIR:=$top_dir/install}"

  if [[ "$toolchain_os" == "linux" ]]; then
    toolchain_dir=$TOOLS_BASE_DIR/$TOOLS_DIR/$P64H_LINUX_TOOLCHAIN_SUB_DIR
  elif [[ "$toolchain_os" == "rtems" ]]; then
    toolchain_dir=$TOOLS_BASE_DIR/$TOOLS_DIR/$P64H_RTEMS_TOOLCHAIN_SUB_DIR
  elif [[ "$toolchain_os" == "metal" ]]; then
    toolchain_dir=$TOOLS_BASE_DIR/$TOOLS_DIR/$P64H_METAL_TOOLCHAIN_SUB_DIR
  fi

  toolchain_bin_dir=$toolchain_dir/bin

  export PATH="$toolchain_bin_dir:$PATH"

  if [[ -e "$toolchain_bin_dir" ]]; then
    log_info "... Toolchain sourced from: '$toolchain_bin_dir'. Skipping install."
  else
    "$bin_dir"/install_toolchain.sh "$toolchain_os"
  fi

  mkdir -p "$build_dir/toolchain"

  if [[ "$toolchain_os" == "linux" ]]; then
    : "${RISCV_PATH:=$toolchain_dir}"
    export RISCV_PATH
    export CROSS_COMPILE="$toolchain_bin_dir/riscv64-unknown-linux-gnu-"
    echo "
#!/bin/bash
export LINUX_TOOLCHAIN_VERSION=$linux_toolchain_release_version
export RISCV_PATH=$RISCV_PATH
export CROSS_COMPILE=$CROSS_COMPILE
export PATH=\"$toolchain_bin_dir:\$PATH\"
    " >"$build_dir/toolchain/source_${toolchain_os}_toolchain.rc"
  elif [[ "$toolchain_os" == "rtems" ]]; then
    : "${RTEMS_TOOLS_DIR=$toolchain_dir}"
    export RTEMS_TOOLS_DIR
    echo "
#!/bin/bash
export RTEMS_TOOLCHAIN_VERSION=$rtems_toolchain_release_version
export RTEMS_TOOLS_DIR=$RTEMS_TOOLS_DIR
export PATH=\"$toolchain_bin_dir:\$PATH\"
    " >"$build_dir/toolchain/source_${toolchain_os}_toolchain.rc"
  elif [[ "$toolchain_os" == "metal" ]]; then
    : "${RISCV_PATH:=$toolchain_dir}"
    export RISCV_PATH
    export CROSS_COMPILE="$toolchain_bin_dir/riscv64-unknown-elf-"
    echo "
#!/bin/bash
export LINUX_TOOLCHAIN_VERSION=$linux_toolchain_release_version
export RISCV_PATH=$RISCV_PATH
export CROSS_COMPILE=$CROSS_COMPILE
export PATH=\"$toolchain_bin_dir:\$PATH\"
    " >"$build_dir/toolchain/source_${toolchain_os}_toolchain.rc"
gcc_inc_path=${toolchain_dir}/riscv64-unknown-elf/include/c++/${gcc_version}
export GCC_CPLUS_INCLUDE_PATH="${gcc_inc_path};${gcc_inc_path}/riscv64-unknown-elf"
  fi

}

while [[ $# -gt 0 ]]; do
  case "$1" in
  -b | --build-dir)
    shift
    build_dir="$1"
    ;;
  esac
  shift
done

if [[ -s "$build_dir/toolchain/source_${toolchain_os}_toolchain.rc" ]]; then
  . "$build_dir/toolchain/source_${toolchain_os}_toolchain.rc"
  if { [[ "$toolchain_os" == "linux" ]] || [[ "$toolchain_os" == "metal" ]]; } && [[ "$LINUX_TOOLCHAIN_VERSION" != "$linux_toolchain_release_version" ]]; then
    source_toolchain
  elif [[ "$toolchain_os" == "rtems" ]] && [[ "$RTEMS_TOOLCHAIN_VERSION" != "$rtems_toolchain_release_version" ]]; then
    source_toolchain
  fi
else
  source_toolchain
fi
