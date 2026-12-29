#!/usr/bin/env bash
# Omarec 0.1.1 · Omarchy A / Arch Linux. Run as the desktop user.
set -euo pipefail

version=0.1.1
release="https://github.com/BLTs-Ice/omarec/releases/download/v$version"
data=${XDG_DATA_HOME:-$HOME/.local/share}
current="$HOME/.local/state/omarchy/current"
sets="$HOME/.config/omarchy/icons"
link="$data/icons/hicolor/scalable/apps/omarec.svg"
drawn="$current/icons/omarec.svg"
manifest="$data/omarec/install.sha256"
pending=
declare -A targets=(
  [bin]="$HOME/.local/bin/omarec"
  [desktop]="$data/applications/omarec.desktop"
  [license]="$data/licenses/omarec/LICENSE"
  [png]="$data/icons/hicolor/256x256/apps/omarec.png"
  [papercraft]="$sets/papercraft/omarec.svg.tpl"
  [arcade]="$sets/arcade/omarec.svg.tpl"
)

fail() { printf 'Omarec · %s\n' "$*" >&2; exit 1; }
digest() { sha256sum < "$1" | cut -d' ' -f1; }

# Use the userspace ABI even if a 32-bit system is running on a 64-bit CPU.
select_package() {
  local cpu
  cpu=$(pacman-conf Architecture 2>/dev/null || :)
  case ${cpu:-auto} in auto) cpu=$(uname -m) ;; esac
  case $cpu in
    aarch64|arm64)
      arch=aarch64
      checksum=4b5784c2b7961f1a9436ed95075fb1b974c1f74fb8702c6b72c01ed28a3cb730 ;;
    armv7h|armv7l|armv8l)
      arch=armv7h
      checksum=004ae8b83449fa75d67390e353a176e7f3f510e857e3ee0a0cdd1ebf7bcbe099 ;;
    x86_64|amd64)
      arch=x86_64
      checksum=73a3c6c965c3f0866590a3647c271ffc427d7ab7cc8ff85045c7a131e791124f ;;
    *) fail "Unsupported CPU architecture ($cpu)." ;;
  esac
  package="omarec-$version-1-$arch.pkg.tar.zst"
}

dependencies() {
  local required=(glibc libgcc libstdc++ 'qt6-base>=6.12' 'qt6-declarative>=6.12'
                  qt6-svg qt6-wayland libpipewire pipewire pipewire-audio libsndfile)
  local missing
  if missing=$(pacman -T "${required[@]}"); then return; fi
  [[ -n $missing ]] || fail 'Cannot read the package database.'
  printf 'Missing dependencies\n%s\n' "$missing" >&2
  [[ -z $offline && -t 2 ]] && command -v sudo >/dev/null ||
    fail 'Install the dependencies with pacman and try again.'
  # Only the distribution's packages may require privileges. Keep pacman's prompt.
  sudo pacman -S --needed "${required[@]%%>*}" </dev/tty
  pacman -T "${required[@]}" || fail 'Update your system and try again.'
}

unpack() {
  printf 'Omarec %s · %s\n' "$version" "$arch"
  if [[ $offline ]]; then
    cp -- "$offline/$package" "$work/package"
  else
    curl --proto '=https' --proto-redir '=https' -fsSL --retry 2 \
      -o "$work/package" "$release/$package"
  fi
  [[ $(digest "$work/package") == "$checksum" ]] ||
    fail 'Package SHA-256 mismatch. Installation stopped.'
  # Extract only the payload. No pacman hooks or package scripts run here.
  bsdtar -xf "$work/package" -C "$work" \
    usr/bin/omarec usr/share/applications/omarec.desktop \
    usr/share/licenses/omarec/LICENSE usr/share/icons/hicolor/256x256/apps/omarec.png \
    usr/share/omarec/icons/{papercraft,arcade}/omarec.svg.tpl
}

verify_owned() {
  local name=$1 file=${targets[$1]}
  [[ -f $manifest && ! -L $manifest && -f $file && ! -L $file ]] &&
    grep -Fxq -- "$(digest "$file")  $name" "$manifest"
}

# Rename completed files in place, including when the old app is still running.
place() {
  local src=$1 dst=$2 mode=${3:-644}
  mkdir -p -- "${dst%/*}"
  pending=$(mktemp "$dst.XXXXXXXX")
  install -m "$mode" -- "$src" "$pending"
  mv -fT -- "$pending" "$dst"
  pending=
}

# Render just our icon on first install. Omarchy takes over on theme changes.
sync_icon_link() {
  local action=$1 active tpl
  if [[ -L $link ]]; then
    [[ $(readlink "$link") == "$drawn" ]] || return 0
  elif [[ -e $link ]]; then
    return 0
  fi
  if [[ $action == remove ]]; then
    [[ -L $link ]] || return 0
    active=$(omarchy-icons-current --id 2>/dev/null || :)
    [[ $active == papercraft || $active == arcade ]] || return 0
    [[ ! -e ${targets[$active]} && ! -e $sets/$active/omarec.svg ]] || return 0
    unlink "$link"
    [[ ! -f $drawn || -L $drawn ]] || unlink "$drawn"
  else
    [[ -r $current/theme/colors.toml ]] || return 0
    command -v omarchy-icons-current >/dev/null || return 0
    command -v omarchy-theme-set-templates >/dev/null || return 0
    active=$(omarchy-icons-current --id)
    case $active in papercraft|arcade) ;; *) return 0 ;; esac
    tpl=${targets[$active]}
    verify_owned "$active" || return 0
    mkdir "$work/one" "$work/out"
    cp -- "$tpl" "$work/one/"
    omarchy-theme-set-templates --icons "$current/theme" "$work/out" "$work/one"
    [[ -s $work/out/omarec.svg ]] || return 0
    place "$work/out/omarec.svg" "$drawn"
    mkdir -p -- "${link%/*}"
    [[ -L $link ]] || ln -s -- "$drawn" "$link"
  fi
}

# Omarchy caches the PNG used by Original, too. Invalidate that URL after
# upgrading even when the icon set has no SVG overlay to draw.
refresh_icon() (
  local rev
  [[ -d $current && ! -L $current/icons.revision ]] || exit 0
  exec 7>>"$current/.icons.lock"
  flock 7
  sync_icon_link "$1"
  rev=${EPOCHREALTIME//[!0-9]/}
  printf '%s\t%s\n' "$rev" "$rev" > "$current/icons.revision"
)

install_files() {
  local name dst mode source=$1
  local -a names=()
  if [[ $icons_only == no ]]; then
    names=(bin license png desktop)
    local unsafe='["$%`\\[:cntrl:]]'
    [[ ! $HOME =~ $unsafe ]] ||
      fail 'The home directory name cannot be used in a desktop entry.'
    while IFS= read -r line; do
      if [[ $line == Exec=* ]]; then
        printf 'Exec="%s" open\n' "${targets[bin]}"
      else
        printf '%s\n' "$line"
      fi
    done < "$work/usr/share/applications/omarec.desktop" > "$work/desktop"
  fi
  declare -A sources=(
    [bin]="$work/usr/bin/omarec"
    [desktop]="$work/desktop"
    [license]="$work/usr/share/licenses/omarec/LICENSE"
    [png]="$work/usr/share/icons/hicolor/256x256/apps/omarec.png"
    [papercraft]="$source/papercraft/omarec.svg.tpl"
    [arcade]="$source/arcade/omarec.svg.tpl"
  )
  if [[ -e $manifest || -L $manifest ]]; then
    [[ -f $manifest && ! -L $manifest ]] && grep -Fxq '# Omarec' "$manifest" ||
      fail "Keeping existing file · $manifest"
  fi
  for name in papercraft arcade; do
    dst=${targets[$name]}
    [[ -f ${sources[$name]} ]] || fail "Missing icon template ($name)."
    if [[ -e $dst || -L $dst || -e ${dst%.tpl} ]] && ! verify_owned "$name"; then
      printf 'Keeping custom icon · %s\n' "$name"
    else
      names+=("$name")
    fi
  done
  # Preflight conflicts before changing anything. Never run an existing binary.
  for name in "${names[@]}"; do
    dst=${targets[$name]}
    if [[ -e $dst || -L $dst ]]; then
      verify_owned "$name" || fail "Keeping existing file · $dst"
    fi
  done
  printf '# Omarec\n' > "$work/list"
  if [[ $icons_only == yes && -f $manifest ]]; then
    grep -E '^[0-9a-f]{64}  (bin|license|png|desktop)$' "$manifest" >> "$work/list" || :
  fi
  for name in "${names[@]}"; do
    mode=644
    [[ $name != bin ]] || mode=755
    place "${sources[$name]}" "${targets[$name]}" "$mode"
    printf '%s  %s\n' "$(digest "${sources[$name]}")" "$name" >> "$work/list"
  done
  place "$work/list" "$manifest"
  # Free the scalable slot only for a matching CMake install with a PNG fallback.
  if [[ $icons_only == yes && -f ${targets[png]} && -f $link && ! -L $link &&
        $(digest "$link") == 1a588f2103fc6bdc8dac6044d5a6d13f0d9fc284a1e9315c743047cc0e8c1fc3 ]]; then
    unlink "$link"
  fi
  refresh_icon install
}

uninstall() {
  local name file removed_icon=no
  [[ -f $manifest && ! -L $manifest ]] && grep -Fxq '# Omarec' "$manifest" ||
    fail 'No per-user installation found.'
  for name in "${!targets[@]}"; do
    file=${targets[$name]}
    if verify_owned "$name"; then
      unlink "$file"
      case $name in papercraft|arcade|png) removed_icon=yes ;; esac
    elif [[ -e $file || -L $file ]]; then
      printf 'Kept · %s\n' "$file"
    fi
  done
  if [[ $removed_icon == yes ]]; then refresh_icon remove; fi
  unlink "$manifest"
  printf 'Removed the per-user installation. Your recordings are safe.\n'
}

main() {
  local offline= icons_only=no
  case "${1:-}" in
    --help|-h)
      printf '%s\n' 'Usage  bash install.sh [--offline DIRECTORY | --icons | --uninstall]' \
        'Installs for the current user. Use --icons to add themed icons to an existing installation.'
      return ;;
    --uninstall) [[ $# == 1 ]] || fail 'Unexpected argument.' ;;
    --offline) [[ $# == 2 && -d $2 ]] || fail 'Provide a directory containing the package.'; offline=$2 ;;
    --icons) [[ $# == 1 ]] || fail 'Unexpected argument.'; icons_only=yes ;;
    '') ;;
    *) fail 'Run bash install.sh --help for available options.' ;;
  esac
  (( EUID != 0 )) || fail 'Run this installer as a regular user.'
  [[ $HOME == /* && $data == /* ]] || fail 'HOME and XDG_DATA_HOME must be absolute paths.'
  export PATH="$PATH:${OMARCHY_PATH:-/usr/share/omarchy}/bin"
  if [[ ${1:-} == --uninstall ]]; then uninstall; return; fi
  work=$(mktemp -d)
  trap '[[ -z ${pending:-} ]] || unlink "$pending"; rm -rf -- "$work"' EXIT
  if [[ $icons_only == yes ]]; then
    local source=/usr/share/omarec/icons
    if [[ -d $data/omarec/icons ]]; then source="$data/omarec/icons"; fi
    install_files "$source"
    printf 'Omarec icons installed.\n'
    return
  fi
  for tool in pacman bsdtar sha256sum; do
    command -v "$tool" >/dev/null || fail "Missing $tool. This installer requires Omarchy A or Arch Linux."
  done
  select_package
  unpack
  dependencies
  [[ $("$work/usr/bin/omarec" --version) == "Omarec $version" ]] ||
    fail 'Omarec could not start on this system.'
  install_files "$work/usr/share/omarec/icons"
  printf 'Omarec installed. Open it from your application launcher.\nTry the demo with %q demo\n' "${targets[bin]}"
}

main "$@"
