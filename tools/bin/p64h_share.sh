#! /bin/bash
#----------------------------------------------------------------------------
# Install p64h-share, kick off script to download the install script from
# p64h-share jenkins job.
#
# (c) 2024 Microchip Technology Inc.
# SPDX-License-Identifier: MIT
#----------------------------------------------------------------------------
# shellcheck disable=SC1091

BIN_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" &>/dev/null && pwd)
export INSTALL_DIR="$BIN_DIR"/../../install
. "$BIN_DIR"/dependencies_local.rc

[[ -z "$SHARE_JOB" ]] && echo "ERROR: \$SHARE_JOB is undefined." && exit 1
[[ -z "$SHARE_BRANCH" ]] && echo "ERROR: \$SHARE_BRANCH is undefined." && exit 1
[[ -z "$SHARE_BUILD_NUM" ]] && echo "ERROR: \$SHARE_BUILD_NUM is undefined." && exit 1
[[ -z "$SHARE_INSTALL_DIR" ]] && echo "ERROR: \$SHARE_INSTALL_DIR is undefined." && exit 1

for arg in "$@"; do
  if [[ "$arg" == "-w" ]] || [[ "$arg" == "-W" ]]; then
    export CLEAN=1
    break
  fi
done

if [[ ! -e "$SHARE_INSTALL_DIR"/tools/bin/p64h_share_install.sh ]] || [[ "$CLEAN" -gt 0 ]]; then
  mkdir -p "$SHARE_INSTALL_DIR/tools/bin"
  wget -q --clobber -O "$SHARE_INSTALL_DIR/tools/bin/p64h_share_install.sh" "$SHARE_JOB/job/${SHARE_BRANCH//\//%252F}/$SHARE_BUILD_NUM/artifact/p64h_share_install.sh"
  chmod 755 "$SHARE_INSTALL_DIR/tools/bin/p64h_share_install.sh"
fi

"$SHARE_INSTALL_DIR"/tools/bin/p64h_share_install.sh
