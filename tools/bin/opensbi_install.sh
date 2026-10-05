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

#!/bin/bash
#----------------------------------------------------------------------------
# install_tools.sh
#
# This file is a library used to install p64h repositories, artifacts, or local
# directories of p64h-hpsc-hx projects.
#
# Primarily sourced by <project name>_install.sh scripts. But independently
# useable elsewhere as well.
#
# See the main() function for the entry point of this library.
#
# (c) 2024 Microchip Technology Inc.
# SPDX-License-Identifier: MIT
#----------------------------------------------------------------------------
# shellcheck disable=SC1090,SC1091

set -e # Exit immediately if a command exits with a non-zero status.

local_usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name local <target> <link name>
  Symbolically link a local directory.

  Parameters:
    <target>      Target directory
    <link name>   Link name
EOT
}

clone_usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name clone [--gh-cli] <repo> <dir> <branch>
  Clone the source code for the project.

  Parameters:
    <repo>     Repository to clone from
    <dir>      Directory to clone into
    <branch>   Repository branch to clone from

  Options:
    --gh-cli     Use gh cli, executable is sourced from 'gh' or '\$GH_TOOL'
    -h, --help   Print this help message

EOT
}

github_artifact_usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name artifact <dir> <tag> <name> <repo>
  Download and extract artifacts from GitHub release.
  NOTE: gh cli is required for this command, executable is sourced from 'gh' or '\$GH_TOOL'.

  Parameters:
    <dir>    Install directory of extracted artifacts
    <tag>    Release tag to download from
    <name>   Release artifact name to match
    <repo>   Repo to download artifacts from, in [HOST/]OWNER/REPO format

  Options:
    -s, --strip   Number of directory layers to strip from extracted artifacts (default 0)
    -h, --help    Print this help message

EOT
}

archive_usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name archive <dir> <name> <repo>
  Download and extract source code archive.

  Parameters:
    <dir>    Install directory of extracted archive
    <name>   Release artifact name
    <repo>   Repository url to download from without the file name
             (https://docs.github.com/en/repositories/working-with-files/using-files/downloading-source-code-archives#source-code-archive-urls)

  Options
    -s, --strip   Number of directory layers to strip from extracted artifacts (default 0)
    -h, --help    Print this help message

EOT
}

github_remote_usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
$name remote [-f <path>] <dep> [<dir> <tag> <name> <repo>]
  Download and install a remote dependency from GitHub release. Downloads the installation 
  script of another repository and runs the parent command. If dependency file is provided
  to the parent command, the file is automatically passed to the remote install script.
  Optional arguments default values are sourced from indirect expansion of dependency name.
  
  Parameters:
    <dep>    Dependency name
    <dir>    Install directory of extracted artifacts
    <tag>    Release tag to download from
    <repo>   Repo to download artifacts from, in [HOST/]OWNER/REPO format

  Options:
    -f, --dependency-file <path>   Path to a dependency file to source for default values.
    -l, --local <path>             Path to local install script to use instead.
    -h, --help                     Print this help message

EOT
}

parent_usage() {
  local name
  name=$(basename "$0")
  cat <<EOT
Parent Command:

$name [-d <path>] [-e <path>] [-h] [-v] [-p] [<command>]

Options:
  -d, --dependencies <path>   Path to a dependencies.rc file to source for default values.
  -e, --env <path>            Path to an env.rc file to source for default values.
  -h, --help                  Print this help message
  -v, --verbose               Print verbose info
  -p, --platform <platform>   Platform of downloaded artifacts.
  <command>                   Command to run
  -h, --help                  Print this help message

Commands:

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
  github_artifact_usage
  github_remote_usage
}

#
# logging functions
#
# Parameters:
#    $* - The string(s) to be printed in color
#
endcolor="\e[0m"
log_info() {
  local green="\e[32m"
  echo -e "${green}$*${endcolor}"
}
log_error() {
  local red="\e[31m"
  echo >&2 -e "${red}$*${endcolor}"
}
log_warning() {
  local yellow="\e[33m"
  echo >&2 -e "${yellow}$*${endcolor}"
}
log_verbose_info() {
  if [[ "$verbose" -gt 0 ]]; then
    local cyan="\e[36m"
    echo -e "${cyan}$(basename "$0"): $*${endcolor}"
  fi
}

#
# Update submodules in current directory
#
# Options:
#    -d, --directory   directory to move to before
#
update_submodules() {
  local dir
  dir="$(pwd)"
  while [[ $# -gt 0 ]]; do
    case "$1" in
    -d | --directory)
      shift
      dir="$1"
      ;;
    -*)
      log_error "ERROR: Unknown option '$1'."
      exit 1
      ;;
    esac
    shift
  done
  pushd "$dir" >/dev/null
  log_info "... Syncing submodules"
  git submodule sync --recursive -q
  for path in $(git config --file .gitmodules --get-regexp path | awk '{ print $2 }'); do
    log_info "... Updating submodule $path"
    git submodule update --init --recursive -q "$path"
  done
  popd >/dev/null
}

#
# symbolically link directories
#
# Parameters:
#    $1 - target directory
#    $2 - link name
#
link_directory() {
  local target="$1"
  [[ -z "$target" ]] && local_usage && log_error "ERROR: target directory is undefined. Please provide a target directory." && exit 1
  local link_name="$2"
  [[ -z "$link_name" ]] && local_usage && log_error "ERROR: link name directory is undefined. Please provide a link name." && exit 1
  rm -rf "$link_name"
  mkdir -p "$(dirname "$link_name")"
  log_info "... Linking target $target -> link $link_name"
  ln -sf "$(realpath -m "$target")" "$link_name"
}

#
# symbolically link content of directories
#
# Parameters:
#    $1 - target directory
#    $2 - link name
#
content_link_directory() {
  local target="$1"
  [[ -z "$target" ]] && local_usage && log_error "ERROR: target directory is undefined. Please provide a target directory." && exit 1
  local link_name="$2"
  [[ -z "$link_name" ]] && local_usage && log_error "ERROR: link name directory is undefined. Please provide a link name." && exit 1
  mkdir -p "$(dirname "$link_name")"
  log_info "... Linking content of target $target -> link $link_name"
  \cp -frs "$target" "$(dirname "$link_name")"
}

#
# locally link this repository
#
# Parameters:
#    $1 - target directory
#    $2 - link directory
#
install_local_artifact() {
  local target="$1"
  [[ -z "$target" ]] && local_usage && log_error "ERROR: target directory is undefined. Please provide a target directory." && exit 1
  local link="$2"
  [[ -z "$link" ]] && local_usage && log_error "ERROR: link directory is undefined. Please provide a link directory." && exit 1
  content_link_directory "$target" "$link"
}

#
# sets the GH_TOOL global variable
# with 'gh' if available. Errors
# if GH_TOOL is unset and 'gh'
# command does not exist
#
set_gh_tool() {
  if command -v "$GH_TOOL" >/dev/null 2>&1; then
    log_verbose_info "using '\$GH_TOOL=$GH_TOOL'"
  elif command -v gh >/dev/null 2>&1; then
    log_verbose_info "using 'gh' as GH_TOOL"
    GH_TOOL="gh"
  elif [[ -f "$BIN_DIR"/install_gh.sh ]]; then
    . "$BIN_DIR"/install_gh.sh
  else
    log_error "ERROR: No GitHub cli tool found under 'gh' or \$GH_TOOL"
    exit 1
  fi
}

#
# git clone repository with default options
# -c advice.detachedHead=false --depth=1 --single-branch
#
# Globals:
#   GH_TOOL
#
# Parameters:
#    $1 - repository
#    $2 - directory
#    $3 - branch
#
# Options:
#    -g, --gh-cli   Use gh cli 'gh repo clone' instead
#    -h, --help     Print usage
#
clone_repository() {
  local pos_args=()
  local git_cmd="git"
  while [[ $# -gt 0 ]]; do
    case "$1" in
    --gh-cli)
      set_gh_tool
      git_cmd="$GH_TOOL repo"
      ;;
    -h | --help)
      clone_usage
      exit
      ;;
    -*)
      clone_usage
      log_error "ERROR: Unknown option '$1'."
      exit 1
      ;;
    *)
      pos_args+=("$1")
      ;;
    esac
    shift
  done
  local repository="${pos_args[0]}"
  [[ -z "$repository" ]] && clone_usage && log_error "ERROR: repository is undefined. Please provide a repository to clone from." && exit 1
  local directory="${pos_args[1]}"
  [[ -z "$directory" ]] && clone_usage && log_error "ERROR: directory is undefined. Please provide a directory to clone to." && exit 1
  local branch="${pos_args[2]}"
  [[ -z "$branch" ]] && clone_usage && log_error "ERROR: branch is undefined. Please provide a branch to clone from." && exit 1
  if [[ -e "$directory/.stamp_cloned" ]]; then
    log_info "... Using cloned repository from $repository at $directory"
    log_info "... Updating repository to latest $branch"
    pushd "$directory" >/dev/null
    git fetch origin "$branch" -q
    git reset --hard "origin/$branch" -q
    popd >/dev/null
    return
  fi
  log_info "... Cloning $repository to $directory"
  if [[ "$git_cmd" != "git" ]]; then
    local gh_break="--"
  fi
  git_cmd="$git_cmd clone $repository $directory $gh_break --branch $branch -c advice.detachedHead=false --depth=1 --single-branch"
  log_verbose_info "$git_cmd"
  if ! $git_cmd; then
    log_error "... Unable to clone repo."
    exit 1
  fi
  log_info "... Done"

  # Mark installation as complete
  touch "$directory/.stamp_cloned"
}

#
# download a file with wget
#
# Parameters:
#   $1 - Download destination (/dev/stdout for stdout)
#   $2 - Download url
#   $2 - Error message
#
download_file() {
  local destination_path="$1"
  [[ -z "$destination_path" ]] && usage && log_error "ERROR: destination path is undefined. Please provide a destination path to download to." && exit 1
  local url="$2"
  [[ -z "$url" ]] && usage && log_error "ERROR: url is undefined. Please provide a url to download from." && exit 1
  local error_msg="$3"
  [[ -z "$error_msg" ]] && usage && log_error "ERROR: error message is undefined. Please provide an error message to print." && exit 1
  if ! wget -q --method HEAD "$url"; then
    log_error "$error_msg"
    exit 1
  fi
  mkdir -p "$(dirname "$destination_path")"
  wget -q --clobber -O "$destination_path" "$url"
}

#
# download a single file from github artifacts
#
# Parameters:
#    $1 - Install directory of artifact
#    $2 - Release tag to download from
#    $3 - Release artifact name to match
#    $4 - Repo to download artifacts from, in [HOST/]OWNER/REPO format
#
download_github_file() {
  set_gh_tool
  mkdir -p "$1"
  log_info "... Installing release $2 artifact $3 in $1"
  local git_cmd="$GH_TOOL release download $2 --clobber -D $1 -p $3 -R $4"
  log_verbose_info "$git_cmd"
  if ! $git_cmd; then
    log_error "... Unable to download release artifact."
    exit 1
  fi
}

#
# download and extract artifacts from GitHub
#
# Parameters:
#    $1 - Install directory of extracted artifacts
#    $2 - Release tag to download from
#    $3 - Release artifact name to match
#    $4 - Repo to download artifacts from, in [HOST/]OWNER/REPO format
#
# Optional
#    -s, --strip   Number of directory layers to strip from extracted artifacts (default 0)
#    -h, --help    Print usage
#
download_artifact() {
  local strip=0
  local pos_args=()
  while [[ $# -gt 0 ]]; do
    case "$1" in
    -s | --strip)
      local strip="$2"
      shift
      ;;
    -h | --help)
      github_artifact_usage
      exit
      ;;
    -*)
      github_artifact_usage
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
  [[ -z "$install_dir" ]] && github_artifact_usage && log_error "ERROR: installation directory is undefined. Please provide an install directory to download artifacts to." && exit 1
  local tag="${pos_args[1]}"
  [[ -z "$tag" ]] && github_artifact_usage && log_error "ERROR: release tag is undefined. Please provide a release tag to download artifacts from." && exit 1
  local file_name="${pos_args[2]}"
  [[ -z "$file_name" ]] && github_artifact_usage && log_error "ERROR: file name is undefined. Please provide the artifact name to match." && exit 1
  local repo="${pos_args[3]}"
  [[ -z "$repo" ]] && github_artifact_usage && log_error "ERROR: repository is undefined. Please provide the repository to download artifacts from." && exit 1
  if [[ -e "$install_dir/.stamp_${tag}_${file_name}_installed" ]]; then
    log_info "... Using installed release '$tag' artifacts in '$install_dir'"
    return
  fi

  download_github_file "$install_dir" "$tag" "$file_name" "$repo"

  log_info "... Extracting installed file $install_dir/$file_name"
  tar -C "$install_dir" --strip-components="$strip" -xf "$install_dir/$file_name"
  rm -f "$install_dir/$file_name"

  # Mark installation as complete
  touch "$install_dir/.stamp_${tag}_${file_name}_installed"
  log_info "... Done"
}

#
# download and extract source archives from GitHub
# (https://docs.github.com/en/repositories/working-with-files/using-files/downloading-source-code-archives#source-code-archive-urls)
#
# Parameters:
#    $1 - install directory of extracted archive
#    $2 - release tag name
#    $3 - repository url to download from
#
# Options
#    -s, --strip   number of directory layers to strip from extracted artifacts (default 0)
#    -h, --help    Print usage
#
download_github_source_archive() {
  local strip=0
  local pos_args=()
  while [[ $# -gt 0 ]]; do
    case "$1" in
    -s | --strip)
      local strip="$2"
      shift
      ;;
    -h | --help)
      archive_usage
      exit
      ;;
    -*)
      archive_usage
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
  [[ -z "$install_dir" ]] && archive_usage && log_error "ERROR: install directory is undefined. Please provide an installation directory for extracted artifacts." && exit 1
  local file_name="${pos_args[1]}"
  [[ -z "$file_name" ]] && archive_usage && log_error "ERROR: file name is undefined. Please provide the archive name to match." && exit 1
  local repo="${pos_args[2]}"
  [[ -z "$repo" ]] && archive_usage && log_error "ERROR: repository url is undefined. Please provide the repository url to download from." && exit 1

  if [[ -e "$install_dir/.stamp_${file_name}_installed" ]]; then
    log_info "... Using $file_name installed artifacts in $install_dir"
    return
  fi
  log_info "... Installing source archive $file_name from $repo"
  download_file "$install_dir/$file_name" "$repo/$file_name" "... Unable to download source archive '$file_name' from '$repo'".
  log_info "... Extracting installed source archive '$file_name' at $install_dir"
  tar -C "$install_dir" --strip-components="$strip" -xf "$install_dir/$file_name"
  rm -f "$install_dir/$file_name"

  # Mark installation as complete
  touch "$install_dir/.stamp_${file_name}_installed"
  log_info "... Done"
}

#
# indirectly expand a variable name.
#
# Parameters:
#    $1 - first half of variable name
#    $2 - second half of variable name
#
# Options:
#    $3 - default value
#
indirect_expansion() {
  local base_name="${1//-/_}"
  local extension="${2//-/_}"
  local default="$3"
  local variable_name="${base_name^^}${extension^^}"
  if [[ -n "${!variable_name}" ]]; then
    echo "${!variable_name}"
  else
    echo "$default"
  fi
}

#
# install a dependency from a remote install script
#
# Parameters:
#    $1 - dependency name
#    $2 - install directory of install script
#    $3 - Release tag to download from
#    $4 - Repo to download artifacts from, in [HOST/]OWNER/REPO format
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
      github_remote_usage
      exit
      ;;
    -x | --extra)
      read -r -a extra_options <<<"$2"
      local extra_options
      shift
      ;;
    -*)
      github_remote_usage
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
  [[ -z "$dependency" ]] && github_remote_usage && log_error "ERROR: dependency name is undefined. Please provide a dependency name to install remotely." && exit 1
  local install_dir="${pos_args[1]}"
  [[ -z "$install_dir" ]] && github_remote_usage && log_error "ERROR: installation directory is undefined. Please provide an install directory to download artifacts to." && exit 1
  local tag="${pos_args[2]}"
  [[ -z "$tag" ]] && github_remote_usage && log_error "ERROR: release tag is undefined. Please provide a release tag to download artifacts from." && exit 1
  local repo="${pos_args[4]}"
  [[ -z "$repo" ]] && github_remote_usage && log_error "ERROR: repository is undefined. Please provide the repository to download artifacts from." && exit 1
  local install_script=${dependency}_install.sh
  local install_script_path="$install_dir"/$install_script
  log_info "... Downloading remote install script for $dependency from $repo, release $tag"
  download_github_file "$install_dir" "$tag" "$install_script" "$repo"
  chmod 755 "$install_script_path"
  BIN_DIR=$BIN_DIR $install_script_path "${verbose_option[@]}" "${env_file_option[@]}" "${dependency_file_option[@]}" "${extra_options[@]}"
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
  log_verbose_info main remote "$dependency_name" "$(indirect_expansion "$dependency_name" "_INSTALL_DIR")" "$(indirect_expansion "$dependency_name" "_RELEASE_TAG")" "$(indirect_expansion "$dependency_name" "_ARTIFACT")" "$(indirect_expansion "$dependency_name" "_REPO")" "$@"
  main remote "$dependency_name" \
    "$(indirect_expansion "$dependency_name" "_INSTALL_DIR")" \
    "$(indirect_expansion "$dependency_name" "_RELEASE_TAG")" \
    "$(indirect_expansion "$dependency_name" "_ARTIFACT")" \
    "$(indirect_expansion "$dependency_name" "_REPO")" \
    "$@"
}

main() {
  # Place help here to allow for override of usage() functions
  if [[ "$help" -gt 0 ]]; then
    usage
    exit
  fi
  install_method="$1"
  [[ -z "$install_method" ]] && usage && log_error "ERROR: core command is undefined. Please provide a command for installation." && exit 1
  shift
  case "$install_method" in
  local)
    install_local_artifact "$@"
    ;;
  clone)
    clone_repository "$@"
    ;;
  artifact)
    download_artifact "$@"
    ;;
  remote)
    install_remote_dependency "$@"
    ;;
  *)
    usage
    log_error "ERROR: Unknown install method '$install_method'."
    exit 1
    ;;
  esac
}

# parse parent command args
help=0
verbose=0
while [[ $# -gt 0 ]]; do
  case "$1" in
  -d | --dependencies)
    dependency_file="$2"
    if [[ ! -f "$dependency_file" ]]; then
      echo "ERROR: dependency file '$2' does not exist."
      exit 1
    fi
    dependency_file_option=(-d "$dependency_file")
    shift
    ;;
  -e | --env)
    env_file="$2"
    if [[ ! -f "$env_file" ]]; then
      echo "ERROR: env file '$2' does not exist."
      exit 1
    fi
    env_file_option=(-e "$env_file")
    shift
    ;;
  -h | --help)
    help=1
    ;;
  -v | --verbose)
    verbose=1
    verbose_option=(-v)
    ;;
  -p | --platform)
    export PLATFORM="$2"
    shift
    ;;
  -*)
    parent_usage
    log_error "ERROR: Unknown option '$1'."
    exit 1
    ;;
  *)
    # break on first positional argument
    break
    ;;
  esac
  shift
done

# source env file if given
if [[ -n "$env_file" ]]; then
  log_verbose_info "sourcing env file $env_file"
  . "$env_file"
fi

# source dependencies if given
if [[ -n "$dependency_file" ]]; then
  log_verbose_info "sourcing dependencies file $dependency_file"
  . "$dependency_file"
fi

if [[ -f "$BIN_DIR"/install_tools_local.sh ]] && [[ "$RELEASE" -eq 0 ]]; then
  . "$BIN_DIR"/install_tools_local.sh
fi

if [[ -f "$BIN_DIR"/logging.sh ]]; then
  . "$BIN_DIR"/logging.sh
fi

# overwrite library functions
usage() {
	local name
	name=$(basename "$0")
	cat <<EOT
$name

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
: "${OPENSBI_RELEASE_TAG:=p64h-v2.3.0_dev}"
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