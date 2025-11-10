#!/bin/bash
#----------------------------------------------------------------------------
# install_tools_local.sh
#
# This file is a library used to install p64h repositories, artifacts, or local
# directories of p64h-hpsc-hx projects through Jenkins. This library is meant to
# be sourced by install_tools.sh to override install functions for GitHub.
#
# Primarily sourced by install_tools.sh. But independently
# useable elsewhere as well.
#
# (c) 2024 Microchip Technology Inc.
# SPDX-License-Identifier: MIT
#----------------------------------------------------------------------------
# shellcheck disable=SC1090,SC2154

set -e # Exit immediately if a command exits with a non-zero status.

jenkins_artifact_usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name artifact <dir> <url> <var> <number> [<branch>]
  Download and extract artifacts from Jenkins.

  Parameters:
    <dir>        Install directory of extracted artifacts
    <url>        Jenkins job url
    <var>        Name of var file for artifacts
    <number>     Jenkins build number
    [<branch>]   Jenkins build branch

  Options:
    -s, --strip   Number of directory layers to strip from extracted artifacts (default 0)
    -h, --help    Print this help message

EOT
}

jenkins_remote_usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name remote [-f <path>] <dep> [<dir> <url> <branch> <number> <var>]
  Download and install a remote dependency from Jenkins. Downloads the installation 
  script of another repository and runs the parent command. If dependency file is provided
  to the parent command, the file is automatically passed to the remote install script.
  Optional arguments default values are sourced from indirect expansion of dependency name.

  Parameters:
    <dep>      Dependency name
    <dir>      Install directory of extracted artifacts
    <url>      Jenkins job url
    <branch>   Jenkins build branch
    <number>   Jenkins build number
    <var>      Name of var file for artifacts

  Options:
    -f, --dependency-file <path>   Path to a dependency file to source for default values.
    -l, --local <path>             Path to local install script to use instead.
    -h, --help                     Print this help message

EOT
}

usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name

Install script for PIC64 HPSC/HX SoC application projects.

EOT

  parent_usage
  local_usage
  clone_usage
  archive_usage
  jenkins_artifact_usage
  jenkins_remote_usage
}

#
# download and extract artifacts from Jenkins builds
#
# Parameters:
#    $1 - Install directory of extracted artifacts
#    $2 - Jenkins job url
#    $3 - Name of var file for artifacts
#    $4 - Jenkins build number
#    $5 - Jenkins build branch name
#
# Options:
#    -s, --strip   Number of directory layers to strip from extracted artifacts (default 0)
#    -h, --help    Print usage
#
download_artifact() {
  log_verbose_info download_jenkins_artifact "$@"
  local strip=0
  local pos_args=()
  while [[ $# -gt 0 ]]; do
    case "$1" in
    -s | --strip)
      local strip="$2"
      shift
      ;;
    -h | --help)
      jenkins_artifact_usage
      exit
      ;;
    -*)
      jenkins_artifact_usage
      log_error "ERROR: Unknown option '$1'."
      exit 1
      ;;
    *)
      pos_args+=("$1")
      ;;
    esac
    shift
  done
  local install_dir="${pos_args[0]}"
  [[ -z "$install_dir" ]] && jenkins_artifact_usage && log_error "ERROR: install directory is undefined. Please provide an installation directory for extracted artifacts." && exit 1
  local job_url="${pos_args[1]}"
  [[ -z "$job_url" ]] && jenkins_artifact_usage && log_error "ERROR: Jenkins job URL is undefined. Please provide a Jenkins job URL." && exit 1
  local var_file="${pos_args[2]}"
  [[ -z "$var_file" ]] && jenkins_artifact_usage && log_error "ERROR: artifact var-file is undefined. Please provide the name of the artifacts var-file." && exit 1
  local build_num="${pos_args[3]}"
  [[ -z "$build_num" ]] && jenkins_artifact_usage && log_error "ERROR: build number is undefined. Please provide the Jenkins job build number." && exit 1
  local branch_name="${pos_args[4]}"

  # accommodate jenkins jobs that do not use branches
  if [[ -n "$branch_name" ]]; then
    local build_url="$job_url/job/${branch_name//\//%252F}/$build_num"
  else
    local build_url="$job_url/$build_num"
  fi

  # don't redownload artifacts if currently-downloaded version is already up-to-date
  if [[ -s "$install_dir/$var_file" ]]; then
    local cached_build_num cached_branch_name component_name available_build_num
    cached_build_num=$(grep -E '^build_num' "$install_dir/$var_file" | cut -d = -f 2)
    cached_branch_name=$(grep -E '^branch_name' "$install_dir/$var_file" | cut -d = -f 2)
    component_name=$(grep component "$install_dir/$var_file" | cut -d = -f 2)
    available_build_num=$(download_file "/dev/stdout" "$build_url/buildNumber" "... Unable to access Jenkins build: $build_url/buildNumber")
    if [[ -n "$branch_name" ]] && [[ "$branch_name" != "$cached_branch_name" ]]; then
      log_warning "... Switching artifact branch to '$branch_name' from '$cached_branch_name'."
    elif [[ "$build_num" == "lastSuccessfulBuild" ]] && [[ "$cached_build_num" -lt "$available_build_num" ]]; then
      log_warning "... Newer build '$available_build_num' artifact available."
    elif { [[ "$build_num" != "lastSuccessfulBuild" ]] && [[ "$build_num" -eq "$cached_build_num" ]]; } ||
      { [[ "$build_num" == "lastSuccessfulBuild" ]] && [[ "$cached_build_num" -ge "$available_build_num" ]]; }; then
      log_info "... Using $component_name installed artifacts (branch name: $cached_branch_name, build: $cached_build_num) $install_dir"
      return
    fi
  fi
  mkdir -p "$install_dir"
  log_info "... Downloading varfile from $build_url/artifact/$var_file"
  download_file "$install_dir/$var_file" "$build_url/artifact/$var_file" "... Unable to download varfile '$var_file' from $build_url/artifact/$var_file. The provided Jenkins branch or build may be incorrectly set or artifacts for this branch/build do not exist."
  local tar_file
  tar_file=$(grep ^tarfile "$install_dir/$var_file" | cut -d = -f 2)
  log_info "... Installing $tar_file from $build_url"
  download_file "$install_dir/$tar_file" "$build_url/artifact/$tar_file" "... Unable to download artifact '$tar_file' from $build_url/artifact/$tar_file."
  tar -C "$install_dir" --strip-components="$strip" -zxf "$install_dir/$tar_file"
  rm -f "$install_dir/$tar_file"
  log_info "... Done"
}

#
# install a dependency from a remote install script
#
# Parameters:
#    $1 - dependency name
#    $2 - install directory of install script
#    $3 - Jenkins job url
#    $4 - Jenkins build branch name
#    $5 - Jenkins build number
#
# Options:
#    -d, --dependencies   Dependency file to source
#    -h, --help           Print usage
#
install_remote_dependency() {
  local pos_args=()
  while [[ $# -gt 0 ]]; do
    case "$1" in
    -d | --dependencies)
      local dependency_file="$2"
      if [[ ! -f "$dependency_file" ]]; then
        echo "ERROR: dependency file '$2' does not exist."
        exit 1
      fi
      local dependency_file_option=(-d "$dependency_file")
      shift
      ;;
    -h | --help)
      jenkins_remote_usage
      exit
      ;;
    -x | --extra)
      local extra_options=("$2")
      shift
      ;;
    -*)
      jenkins_remote_usage
      log_error "ERROR: Unknown option '$1'."
      exit 1
      ;;
    *)
      pos_args+=("$1")
      ;;
    esac
    shift
  done
  local dependency="${pos_args[0]}"
  [[ -z "$dependency" ]] && jenkins_remote_usage && log_error "ERROR: dependency name is undefined. Please provide a dependency name to install remotely." && exit 1
  local install_dir="${pos_args[1]}"
  [[ -z "$install_dir" ]] && jenkins_remote_usage && log_error "ERROR: install directory is undefined. Please provide an installation directory for extracted artifacts." && exit 1
  local job_url="${pos_args[2]}"
  [[ -z "$job_url" ]] && jenkins_remote_usage && log_error "ERROR: Jenkins job URL is undefined. Please provide a Jenkins job URL." && exit 1
  local branch_name="${pos_args[3]}"
  [[ -z "$branch_name" ]] && jenkins_remote_usage && log_error "ERROR: branch name is undefined. Please provide the Jenkins job branch name." && exit 1
  local build_num="${pos_args[4]}"
  [[ -z "$build_num" ]] && jenkins_remote_usage && log_error "ERROR: build number is undefined. Please provide the Jenkins job build number." && exit 1
  local install_script=${dependency}_install.sh
  local install_script_path="$install_dir"/$install_script
  local install_script_url="$job_url/job/$branch_name/$build_num/artifact/$install_script"
  log_info "... Downloading remote install script for $dependency from $install_script_url"
  download_file "$install_script_path" "$install_script_url" "... Unable to download $dependency installation script from $install_script_url. The provided Jenkins branch or build may be incorrectly set or artifacts for this branch/build do not exist."
  chmod 755 "$install_script_path"
  log_verbose_info "$install_script_path" "${verbose_option[@]}" "${env_file_option[@]}" "${dependency_file_option[@]}" "${extra_options[@]}"
  $install_script_path "${verbose_option[@]}" "${env_file_option[@]}" "${dependency_file_option[@]}" "${extra_options[@]}"
}

#
# Installs a remote dependency from default values
# populated from dependency files.
#
# Parameters:
#    $1 - dependency name
#
install_default_remote_dependency() {
  dependency_name="$1"
  log_verbose_info main remote "$dependency_name" "$(indirect_expansion "$dependency_name" "_INSTALL_DIR")" "$(indirect_expansion "$dependency_name" "_JOB")" "$(indirect_expansion "$dependency_name" "_BRANCH")" "$(indirect_expansion "$dependency_name" "_BUILD_NUM")" "$(indirect_expansion "$dependency_name" "_VAR_FILE")" "$@"
  main remote "$dependency_name" \
    "$(indirect_expansion "$dependency_name" "_INSTALL_DIR")" \
    "$(indirect_expansion "$dependency_name" "_JOB")" \
    "$(indirect_expansion "$dependency_name" "_BRANCH")" \
    "$(indirect_expansion "$dependency_name" "_BUILD_NUM")" \
    "$(indirect_expansion "$dependency_name" "_VAR_FILE")" \
    "$@"
}
