#!/bin/bash
#----------------------------------------------------------------------------
# opensbi_install.sh
#
# This file is used to install p64h-opensbi. Locally, this file sources
# the install_tools.sh library. Externally, the contents of install_tools.sh
# are injected into this file.
#
# (c) 2024 Microchip Technology Inc.
# SPDX-License-Identifier: MIT
#----------------------------------------------------------------------------

BIN_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" &>/dev/null && pwd)

# overwrite library functions
usage() {
	NAME=$(basename "$0")
	cat <<EOT
$NAME

Install script for PIC64 Linux Examples project.

If no command is provided to this script, then installation is determined
automatically with the following priorities if conditions are met:
1. local if \$OPENSBI_LOCAL_DIR is set (currently '$OPENSBI_LOCAL_DIR')
  <target>      (\$OPENSBI_LOCAL_DIR=$OPENSBI_LOCAL_DIR)
  <link name>   (\$OPENSBI_INSTALL_DIR=$OPENSBI_INSTALL_DIR)
2. clone if \$OPENSBI_FROM_SOURCE=1 (currently '$OPENSBI_FROM_SOURCE')
  <repo>        (\$OPENSBI_SOURCE_URL=$OPENSBI_SOURCE_URL)
  <dir>         (\$OPENSBI_SOURCE_DIR=$OPENSBI_SOURCE_DIR)
  <branch>      (\$OPENSBI_BRANCH=$OPENSBI_BRANCH)
EOT
	if [[ -z "$SITE" ]] || [[ "$SITE" == "github" ]]; then
		cat <<EOT
3. artifact
  <dir>         (\$OPENSBI_INSTALL_DIR=$OPENSBI_INSTALL_DIR)
  <tag>         (\$OPENSBI_RELEASE_TAG=$OPENSBI_RELEASE_TAG)
  <name>        (\$OPENSBI_ARTIFACT=$OPENSBI_ARTIFACT)
  <repo>        (\$OPENSBI_REPO=$OPENSBI_REPO)

EOT
	else
		cat <<EOT
3. artifact
  <dir>         (\$OPENSBI_INSTALL_DIR=$OPENSBI_INSTALL_DIR)
  <url>         (\$OPENSBI_JOB=$OPENSBI_JOB)
  <branch>      (\$OPENSBI_BRANCH=$OPENSBI_BRANCH)
  <number>      (\$OPENSBI_BUILD_NUM=$OPENSBI_BUILD_NUM)
  <var>         (\$OPENSBI_VAR_FILE=$OPENSBI_VAR_FILE)

EOT
	fi

	parent_usage
	local_usage
	clone_usage
	archive_usage
	if [[ -z "$SITE" ]] || [[ "$SITE" == "github" ]]; then
		github_artifact_usage
		github_remote_usage
	else
		jenkins_artifact_usage
		jenkins_remote_usage
	fi
}

#
# locally link this repository
#
# Parameters:
#    $1 - target directory
#    $2 - link directory
#
install_local_artifacts() {
	local target="$1"
	[[ -z "$target" ]] && local_usage && log_error "ERROR: target directory is undefined. Please provide a target directory." && exit 1
	local link="$2"
	[[ -z "$link" ]] && local_usage && log_error "ERROR: link directory is undefined. Please provide a link directory." && exit 1
	link_directory "$target/build/platform/generic/firmware" "$link/$PLATFORM/build"
}
# end of overwriting library functions

: "${OPENSBI_LOCAL_DIR:=""}"
: "${OPENSBI_FROM_SOURCE:=0}"
: "${OPENSBI_SOURCE_DIR:="$(pwd)/opensbi"}"
: "${OPENSBI_REPO:=pic64-hpsc-hx/p64h-opensbi}"
: "${OPENSBI_SOURCE_URL:="git@github.com:$OPENSBI_REPO.git"}"
: "${OPENSBI_RELEASE_TAG:=p64h-v1.7.0_dev}"
: "${OPENSBI_INSTALL_DIR:="$(pwd)/opensbi"}"
: "${OPENSBI_ARTIFACT:="p64h_opensbi_qemu.tar.gz"}"

log_info "... Installing opensbi"

# If no arguments given install automatically from globals
if [[ "$#" -eq 0 ]]; then
	if [[ -n "$OPENSBI_LOCAL_DIR" ]]; then
		main local "$OPENSBI_LOCAL_DIR" "$OPENSBI_INSTALL_DIR"
	elif [[ -n "$OPENSBI_FROM_SOURCE" ]] && [[ "$OPENSBI_FROM_SOURCE" -gt 0 ]]; then
		main clone "$OPENSBI_SOURCE_URL" "$OPENSBI_SOURCE_DIR" "$OPENSBI_BRANCH"
	else
		if [[ -z "$SITE" ]] || [[ "$SITE" == "github" ]]; then
			main artifact "$OPENSBI_INSTALL_DIR" "$OPENSBI_RELEASE_TAG" "$OPENSBI_ARTIFACT" "$OPENSBI_REPO"
		else
			main artifact "$OPENSBI_INSTALL_DIR" "$OPENSBI_JOB" "$OPENSBI_VAR_FILE" "$OPENSBI_BUILD_NUM" "$OPENSBI_BRANCH"
		fi
	fi
	exit
fi

main "$@"