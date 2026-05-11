#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
run_bat_win="$(wslpath -w "${script_dir}/run_fix_admin.bat")"

powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "& { Start-Process -FilePath 'cmd.exe' -Verb RunAs -ArgumentList @('/k', 'call', '""${run_bat_win}""') }"
