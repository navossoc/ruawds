#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
clean_bat_win="$(wslpath -w "${script_dir}/clean_msvc.bat")"

cmd.exe /d /c call "${clean_bat_win}"
