#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build_bat_win="$(wslpath -w "${script_dir}/build_msvc.bat")"

cmd.exe /d /c call "${build_bat_win}"
