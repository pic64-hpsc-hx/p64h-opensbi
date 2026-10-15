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
linux_toolchain_release_version=${P64H_LINUX_TOOLCHAIN_VERSION:-"2.3.0"}
rtems_toolchain_release_version=${P64H_RTEMS_TOOLCHAIN_VERSION:-"1.7.0"}
gcc_version=${P64H_TOOLCHAIN_GCC_VERSION:-"16.1.0"}
github_release_url=${P64H_TOOLCHAIN_GITHUB_RELEASE_URL:-"https://github.com/pic64-hpsc-hx/p64h-toolchain/releases/download/p64h-v2.3.0_dev"}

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

#
# Download $1 to $2, resuming a partial transfer if the server supports it.
# Retries up to $3 times (default 5) with an increasing back-off.
# Returns non-zero if the download could not be completed.
#
download_with_retry() {
  local url=$1 out=$2 attempts=${3:-5} n
  local rc
  for ((n = 1; n <= attempts; n++)); do
    wget "${wget_auth_args[@]}" --continue --tries=5 --waitretry=10 --read-timeout=60 --retry-connrefused \
      -q --show-progress -O "$out" "$url" && return 0
    rc=$?
    # 8 = the server returned an error response (e.g. 403/404); retrying will not help.
    [[ "$rc" -eq 8 ]] && rm -f "$out" && return 1
    log_info "Download attempt $n/$attempts of $url failed. Retrying..."
    sleep $((n * 10))
  done
  return 1
}

#
# Check the archive $1 against the sha256 file $2. Only the hash field is compared, so
# a path recorded in the sha256 file (e.g. from the build machine) does not matter.
#
verify_sha256() {
  local expected actual
  expected=$(awk '{print $1}' "$2")
  actual=$(sha256sum "$1" | awk '{print $1}')
  [[ -n "$expected" ]] && [[ "$expected" == "$actual" ]]
}

#
# Set the download variables (site, toolchain_archive, sha256_url, wget_auth_args)
# for download source $1.
#
select_source() {
  case "$1" in
  github)
    site="$github_release_url"
    wget_auth_args=()
    toolchain_archive="$github_release_url/$toolchain_artifact_name"
    sha256_url="$github_release_url/$sha256_file_name"
    ;;
  mchp)
    local base_url="https://ww1.microchip.com/downloads/aemDocuments/documents/MPU64/ProductDocuments/SoftwareTools/pic64-hpsc-hx"
    local toolchain_folder
    if [[ "$toolchain_type" == "linux" ]] || [[ "$toolchain_type" == "metal" ]]; then
      toolchain_folder="llvm-gcc-toolchain"
    elif [[ "$toolchain_type" == "rtems" ]]; then
      toolchain_folder="rtems-toolchain"
    fi
    site="https://www.microchip.com/en-us/products/microprocessors/64-bit-mpus/pic64-hpsc/toolchain"
    wget_auth_args=(
      --header "User-Agent: Mozilla/5.0 (X11; Linux x86_64)"
      --header "Referer:https://www.microchip.com/en-us/tools-resources/tools/software-development-tools/pic64-hpsc-hx-${toolchain_folder}"
    )
    toolchain_archive="$base_url/$toolchain_folder/$toolchain_artifact_name"
    sha256_url="$base_url/$toolchain_folder/$sha256_file_name"
    ;;
  hpsc)
    # NOTE: the URL is 'artifacts' and not 'downloads'. The latter requires authentication with webUI
    local artifacts_url
    if [[ "$toolchain_type" == "linux" ]] || [[ "$toolchain_type" == "metal" ]]; then
      artifacts_url="https://hpsc.microchip.com/artifacts/P64hTools-${linux_toolchain_release_version}"
    elif [[ "$toolchain_type" == "rtems" ]]; then
      artifacts_url="https://hpsc.microchip.com/artifacts/P64hTools-${rtems_toolchain_release_version}"
    fi
    site="$artifacts_url"
    wget_auth_args=(--header "user: $p64h_user" --header "apikey: $p64h_api_key" --no-check-certificate)
    toolchain_archive="$artifacts_url/$toolchain_artifact_name"
    sha256_url="$artifacts_url/$sha256_file_name"
    ;;
  esac
}

#
# Download and verify the toolchain archive from the current source.
# Returns non-zero if the archive could not be downloaded or verified.
#
download_from_source() {
  # Always fetch a fresh sha256 file first, so a bad download is detected before extracting.
  log_info "Downloading $sha256_url"
  rm -f "$tmp_dir/$sha256_file_name"
  if ! download_with_retry "$sha256_url" "$tmp_dir/$sha256_file_name"; then
    log_warning "Failed to download $sha256_url"
    return 1
  fi

  # Reuse a previously downloaded archive if it is valid.
  if [[ -s "$tmp_dir/$toolchain_artifact_name" ]]; then
    log_info "Checking integrity of previously downloaded $toolchain_artifact_name"
    verify_sha256 "$tmp_dir/$toolchain_artifact_name" "$tmp_dir/$sha256_file_name" && return 0
  fi

  # The server may not report the file size, so a truncated transfer can look
  # successful; the checksum is what catches it, and triggers a fresh download.
  local max_verify_attempts=3 attempt
  for ((attempt = 1; attempt <= max_verify_attempts; attempt++)); do
    rm -f "$tmp_dir/$toolchain_artifact_name"
    log_info "Downloading $toolchain_artifact_name from $site (attempt $attempt/$max_verify_attempts)"
    if ! download_with_retry "$toolchain_archive" "$tmp_dir/$toolchain_artifact_name"; then
      log_warning "Failed to download $toolchain_archive"
      return 1
    fi
    log_info "Checking integrity of $toolchain_archive"
    verify_sha256 "$tmp_dir/$toolchain_artifact_name" "$tmp_dir/$sha256_file_name" && return 0
    log_info "Integrity check of $toolchain_artifact_name failed."
  done
  return 1
}

compression_suffix="xz"
toolchain_artifact_name="$tools_dir.tar.xz"
sha256_file_name="${toolchain_artifact_name}.sha256"

# Try the GitHub release first, then fall back to the Microchip site.
if [[ "$use_mchp_tools_site" -gt 0 ]]; then
  download_sources=(github mchp)
else
  download_sources=(github hpsc)
fi

if [[ "$force_download" -gt 0 ]]; then
  rm -f "$tmp_dir/$toolchain_artifact_name"
fi

verified=0
for source in "${download_sources[@]}"; do
  select_source "$source"
  if download_from_source; then
    log_info "Verified integrity of $toolchain_artifact_name from $site"
    verified=1
    break
  fi
  log_warning "Unable to get a valid $toolchain_artifact_name from $site"
done

if [[ "$verified" -eq 0 ]]; then
  log_error "ERROR: Failed to download and verify $toolchain_artifact_name from any source. The toolchain archive may be corrupted."
  exit 1
fi
rm -f "$tmp_dir/$sha256_file_name"

log_info "Extracting $toolchain_artifact_name to $toolchain_install_dir"
tar -C "$toolchain_install_dir" -xf "$tmp_dir/$toolchain_artifact_name" --strip-components=1 --${compression_suffix}

touch "$toolchain_install_dir"/.stamp_installed
