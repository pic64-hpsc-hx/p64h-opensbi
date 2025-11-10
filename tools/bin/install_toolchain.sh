#!/bin/bash
#----------------------------------------------------------------------------
# install_toolchain.sh
#
# This script is used to download and install the toolchain from hpsc.microchip.com
#
# (c) 2024 Microchip Technology Inc.
# SPDX-License-Identifier: MIT
#----------------------------------------------------------------------------
# shellcheck disable=SC1091

set -e # Exit immediately if a command exits with a non-zero status.

bin_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" &>/dev/null && pwd)
top_dir=$(realpath "$bin_dir"/../..)

. "$bin_dir"/logging.sh

force_download=0
use_mchp_tools_site=1
linux_toolchain_release_version=${P64H_TOOLCHAIN_VERSION:-"1.8.0"}
rtems_toolchain_release_version=${P64H_TOOLCHAIN_VERSION:-"1.7.0"}
gcc_version=${P64H_TOOLCHAIN_GCC_VERSION:-"15.1.0"}

#
# Show usage information
#
usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name <toolchain type> [options]

Tool to download and install the P64H toolchain from hpsc.microchip.com

Options for Toolchain type:
  linux $linux_toolchain_release_version
  rtems $rtems_toolchain_release_version

Options:
  -f, --force-download      Re-download the toolchain if it exists already.
  -i, --install-dir         Directory to install the toolchain to.
  -r, --release-version     Overrides the default version for the one specified
  -v, --version             Print toolchain release version.
  -h, --help                Print this help message.

EOT
}

# parse options and positional arguments
pos_args=()
while [[ $# -gt 0 ]]; do
  case "$1" in
  -i | --install-dir)
    shift
    toolchain_install_dir="$1"
    ;;
  -f | --force-download)
    force_download=1
    ;;
  -h | --help)
    usage
    exit 0
    ;;
  -r | --release-version)
    shift
    linux_toolchain_release_version="$1"
    rtems_toolchain_release_version="$1"
    ;;
  -v | --version)
    print_version=1
    ;;
  -gcc-version)
    echo "${gcc_version}"
    exit 0
    ;;
  -*)
    usage
    log_error "ERROR: Unsupported option: $1"
    exit
    ;;
  *)
    pos_args+=("$1")
    ;;
  esac
  shift
done

toolchain_type="${pos_args[0]}"

if [[ "$print_version" -gt 0 ]]; then
  if [[ "$toolchain_type" == "linux" ]] || [[ "$toolchain_type" == "metal" ]]; then
    echo "$linux_toolchain_release_version"
  elif [[ "$toolchain_type" == "rtems" ]]; then
    echo "$rtems_toolchain_release_version"
  else
    echo "Current toolchain versions are:"
    echo "          linux: $linux_toolchain_release_version
          rtems: $rtems_toolchain_release_version
          metal: $linux_toolchain_release_version"
  fi
  exit 0
fi

[[ -z "$toolchain_type" ]] && log_error "ERROR: Toolchain type is undefined. Please provide a Toolchain type (linux, metal or rtems) to install." && exit 1

. "$bin_dir/check_os_version.sh"

if [[ "$toolchain_type" == "linux" ]] || [[ "$toolchain_type" == "metal" ]]; then
  tools_dir=P64hTools-$linux_toolchain_release_version-x86_64-linux-$TOOL_VER
elif [[ "$toolchain_type" == "rtems" ]]; then
  tools_dir=P64hRtemsTools-$rtems_toolchain_release_version-x86_64-linux-$TOOL_VER
else
  log_error "ERROR: Toolchain OS '$toolchain_type' is not an installable toolchain." && exit 1
fi

: "${toolchain_install_dir:=$top_dir/install/$tools_dir}"

if [[ "$force_download" -gt 0 ]]; then
  log_info "Forcing redownload of toolchain."
  rm -f "$toolchain_install_dir"/.stamp_installed
fi

if [[ -e "$toolchain_install_dir"/.stamp_installed ]]; then
  log_info "Toolchain already installed at $toolchain_install_dir... Skipping."
  exit 0
fi

if ! mkdir -p "$toolchain_install_dir"; then
  log_error "ERROR: Unable to create toolchain path $toolchain_install_dir. Please check permissions"
  exit 1
fi

log_info "Toolchain will be installed in $toolchain_install_dir"


if [[ "$use_mchp_tools_site" -eq 0 ]]; then
  . "$bin_dir"/install_gh.sh

  # extract username and token from the github cli
  p64h_user=$($GH_TOOL api user -q ".login")
  p64h_api_key=$($GH_TOOL auth token)

  # check membership in external-users group. If membership is not present, call to the download API will fail
  if ! $GH_TOOL api orgs/pic64-hpsc-hx/members/"$p64h_user" --silent; then
    log_error "ERROR: Unable to verify membership in Microchip pic64-hpsc-hx GitHub Organization. Please check contact your Microchip representative"
    exit 1
  else
    log_info "Verified membership in Microchip pic64-hpsc-hx GitHub Organization"
  fi
fi

# create a temporary directory to download the toolchain
tmp_dir="$top_dir"/install/p64h-toolchain-downloads
# check if tmp_dir is not empty
if ! mkdir -p "$tmp_dir"; then
  log_error "ERROR: Unable to create temporary download directory. Please check permissions"
  exit 1
else
  log_info "Toolchain archives will be downloaded in $tmp_dir"
fi

if [[ "$TOOL_VER" = "redhat9" ]] || [[ "$TOOL_VER" = "ubuntu22" ]]; then
  log_info "Toolchain version $TOOL_VER is supported"
else
  log_error "ERROR: OS version $TOOL_VER is not supported."
  log_error "Please download the toolchain manually from https://hpsc.microchip.com/downloads and install it. "
  log_error "   Once installed, please set TOOLS_BASE_DIR to the new install location."
  log_error "   For more information, please refer to the HPSC documentation at https://hpsc.microchip.com/docs/"
  exit 1
fi

# NOTE: the URL is 'artifacts' and not 'downloads'. The latter requires authentication with webUI

if [[ "$toolchain_type" == "linux" ]] || [[ "$toolchain_type" == "metal" ]]; then
  toolchain_archive="https://hpsc.microchip.com/artifacts/P64hTools-${linux_toolchain_release_version}"
  toolchain_folder="llvm-gcc-toolchain"
elif [[ "$toolchain_type" == "rtems" ]]; then
  toolchain_archive="https://hpsc.microchip.com/artifacts/P64hTools-${rtems_toolchain_release_version}"
  toolchain_folder="rtems-toolchain"
fi

#wget --header "" \
#    --header "llvm-gcc-toolchain" \
#    -continue --tries=3 -q --show-progress -O "P64hTools-1.8.0-x86_64-linux-redhat9.tar.xz.sha256" \
#    llvm-gcc-toolchain/P64hTools-1.8.0-x86_64-linux-redhat9.tar.xz.sha256


# + wget --header 'User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36' \
# --header Referer:https://www.microchip.com/en-us/tools-resources/tools/software-development-tools/pic64-hpsc-hx-llvm-gcc-toolchain --continue --tries=3 -q --show-progress 
# -O /proj/sg921cana0/fw_bby_01/users/vandegri-c33350/p64h-share/install/p64h-toolchain-downloads/P64hTools-1.8.0-x86_64-linux-redhat9.tar.gz \
# https://www.microchip.com/content/dam/mchp/documents/MPU64/ProductDocuments/SoftwareTools/pic64-hpsc-hx/llvm-gcc-toolchain/P64hTools-1.8.0-x86_64-linux-redhat9.tar.xz

if [[ "$use_mchp_tools_site" -gt 0 ]]; then
  toolchain_artifact_name="$tools_dir.tar.xz"
  site="https://www.microchip.com/en-us/products/microprocessors/64-bit-mpus/pic64-hpsc/toolchain"
  base_url="https://www.microchip.com/content/dam/mchp/documents/MPU64/ProductDocuments/SoftwareTools/pic64-hpsc-hx"
  header1="User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36"
  header2="Referer:https://www.microchip.com/en-us/tools-resources/tools/software-development-tools/pic64-hpsc-hx-${toolchain_folder}"
  compression_suffix="xz"
  log_info "Downloading $toolchain_artifact_name from $site"
  if ! wget --header "$header1" --header "$header2" --continue --tries=3 -q --show-progress -O "$tmp_dir/$toolchain_artifact_name" "$base_url/$toolchain_folder/$toolchain_artifact_name"; then
    log_error "Failed to download $toolchain_archive/$toolchain_artifact_name"
    exit 1
  fi

  sha256_file_name="${toolchain_artifact_name}"
  sha256_file_name+=".sha256"
  log_info "Downloading $toolchain_archive/$sha256_file_name"
  if ! wget --header "$header1" --header "$header2" --continue --tries=3 -q --show-progress -O "$tmp_dir/$sha256_file_name" "$base_url/$toolchain_folder/$sha256_file_name"; then
    log_error "Failed to download $toolchain_archive/$sha256_file_name"
    exit 1
  fi

else
  compression_suffix="gz"
  toolchain_artifact_name="$tools_dir.tar.gz"
  log_info "Downloading $toolchain_artifact_name from $toolchain_archive"
  if ! wget --header "user: $p64h_user" --header "apikey: $p64h_api_key" --no-check-certificate --continue --tries=3 -q --show-progress -O "$tmp_dir/$toolchain_artifact_name" "$toolchain_archive/$toolchain_artifact_name"; then
    log_error "Failed to download $toolchain_archive/$toolchain_artifact_name"
    exit 1
  fi

  sha256_file_name="${toolchain_artifact_name//.tar.gz/.sha256}"
  log_info "Downloading $toolchain_archive/$sha256_file_name"
  if ! wget --header "user: $p64h_user" --header "apikey: $p64h_api_key" --no-check-certificate --continue --tries=3 -q --show-progress -O "$tmp_dir/$sha256_file_name" "$toolchain_archive/$sha256_file_name"; then
    log_error "Failed to download $toolchain_archive/$sha256_file_name"
    exit 1
  fi
fi

# Check integrity
log_info "Checking integrity of $toolchain_archive/$toolchain_artifact_name"
pushd "$tmp_dir" >/dev/null
set +e
if ! sha256sum -c "$sha256_file_name" >/dev/null 2>&1; then
  log_error "ERROR: Failed to verify the integrity of $toolchain_archive. The toolchain archive may be corrupted."
  exit 1
fi
set -e
rm -f "$tmp_dir/$sha256_file_name"
popd >/dev/null

log_info "Extracting $toolchain_artifact_name to $toolchain_install_dir"
tar -C "$toolchain_install_dir" -xf "$tmp_dir/$toolchain_artifact_name" --strip-components=1 --${compression_suffix}

touch "$toolchain_install_dir"/.stamp_installed
