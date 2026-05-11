# RUAWDS

RUAWDS stands for `Realtek USB Audio` + `Windows Driver Sucks`.

The goal of this project is to automate the manual workaround used when some `Realtek USB Audio` devices stop playing audio on Windows. Instead of opening Device Manager and manually disabling/re-enabling the device, `ruawds.exe` does this through the Windows API.

## Status

This first version was designed for manual use:

- list the compatible audio devices that were found;
- automatically disable and re-enable detected `Realtek USB Audio` devices;
- allow filtering by name or `instance ID` to target a single device.

The initial focus is Windows 10 and Windows 11.

## How it works

The program enumerates devices present in the `MEDIA` class (`Sound, video and game controllers`) using `SetupAPI`, looks for entries that appear to be `Realtek USB Audio`, and when `fix` is executed it does:

1. `disable`
2. wait a few milliseconds
3. `enable`

By default, if multiple compatible devices are found, all of them are processed.

If the target device is being used as the default audio output, RUAWDS tries to temporarily move the default endpoint to another active rendering output, perform the reset, and then restore the original configuration. If that is not possible, the program reports the failure and you may need to switch the output manually before running `fix`.

## Requirements

- Windows 10 or Windows 11
- PowerShell for the toolchain setup script
- Administrator permissions to use `ruawds fix`
- Microsoft Visual C++ Build Tools 2022 with Windows SDK

## Installing the compiler and tools

The script below downloads the official Microsoft bootstrapper and installs the C++ workload with the Windows SDK:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\install_msvc_build_tools.ps1
```

Notes:

- run PowerShell as administrator;
- the script installs Build Tools to `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` by default;
- if you want to reuse a bootstrapper that was already downloaded to `%TEMP%\vs_BuildTools.exe`, use `-SkipDownload`.

## Building

Open a Visual Studio Developer Command Prompt, go to the project folder, and run:

```bat
nmake /f Makefile
```

The executable will be generated at `build\ruawds.exe`.

To clean build artifacts:

```bat
nmake /f Makefile clean
```

## Usage

Show help:

```bat
build\ruawds.exe --help
```

List compatible devices:

```bat
build\ruawds.exe list
```

List only devices whose name contains a given string:

```bat
build\ruawds.exe list --name "Digital Output"
```

Run the workaround on all compatible devices found:

```bat
build\ruawds.exe fix
```

Run the workaround on a single device by name:

```bat
build\ruawds.exe fix --name "Realtek Digital Output"
```

Run the workaround on a single device by `instance ID`:

```bat
build\ruawds.exe fix --instance-id "USB\VID_0BDA&PID_XXXX\..."
```

Change the wait time between disabling and re-enabling:

```bat
build\ruawds.exe fix --delay-ms 3000
```

## Exit codes

- `0`: success
- `1`: invalid arguments
- `2`: no compatible device found
- `3`: elevated privileges required
- `4`: failed to enumerate devices or change device state

## How the device is identified

Matching is heuristic. The tool looks for present devices whose combination of properties indicates `Realtek` and `USB Audio`, prioritizing:

- `Friendly Name`
- `Device Description`
- `Manufacturer`
- `Hardware IDs`

If automatic matching is not enough, use `--name` or `--instance-id`.

## Known limitations

- there is no automatic problem detection yet;
- there is no background service, tray app, or scheduled task yet;
- the behavior was designed for `Realtek USB Audio` devices, but it still needs validation on more hardware;
- temporary default output switching uses a private Windows API and may vary across OS versions;
- changing device state requires administrative permission.

## Project structure

- `src/main.cpp`: main CLI and SetupAPI integration
- `scripts/install_msvc_build_tools.ps1`: MSVC environment bootstrap
- `Makefile`: build with `nmake`

## Authorship

The code in this project was written by [OpenAI Codex](https://openai.com/codex/). Human maintainers review the changes, run the builds, and curate the documentation.

## Contributing

Issues and pull requests are welcome. If you can reproduce the problem on other Realtek USB Audio hardware, sharing the motherboard model, codec, output in use, and Windows version helps a lot.
