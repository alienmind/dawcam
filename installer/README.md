# Installers

One installer per platform. Each puts the VST3 in the standard folder, lets the user pick
another folder, asks about the Standalone app, and can uninstall.

AAX is EXPERIMENTAL everywhere: it has never run in Pro Tools and is not PACE-signed, so only
Pro Tools Developer can load it. Every installer leaves it off by default.

| Platform | Files | Output |
|---|---|---|
| Windows | `windows/DawCam.iss` (Inno Setup 6.3 or later) | `DawCam-<version>-windows-setup.exe` |
| macOS | `macos/build-pkg.sh` (pkgbuild, productbuild) | `DawCam-<version>-macos.pkg` |
| Linux | `unix/install.sh`, packed by `unix/make-run.sh` | `DawCam-<version>-linux.run` |
| macOS, fallback | `unix/install.sh` | same script, run in Terminal |

## Windows

Build the plugins first (see the main README), then from the repo root:

```
iscc /DAppVersion=0.5.0 installer\windows\DawCam.iss
```

Output goes to `build\installer\`. `/DArtDir=<folder>` points at other artefacts,
`/DOutDir=<folder>` changes the output folder. A component is in the installer only if its
artefact exists, so build `DawCam_AAX` and `DawCam_Standalone` too if they should be offered.

| Component | Default | Goes to |
|---|---|---|
| VST3 | on | `C:\Program Files\Common Files\VST3\DawCam.vst3` (whole bundle folder) |
| AAX, experimental | off | `C:\Program Files\Common Files\Avid\Audio\Plug-Ins\DawCam.aaxplugin` |
| Standalone | off | `C:\Program Files\DAWCam\DawCam.exe`, Start menu entry |
| Uninstaller | always | `C:\Program Files\DAWCam\`, listed in Apps |

Pages: license, setup folder (uninstaller and Standalone), components, plugin folders (VST3
and AAX, standard paths filled in), install. The plugin folders are remembered for upgrades.
At start it asks: install for all users (admin, the paths above) or only for me (no admin).
Only for me puts the VST3 in `%LOCALAPPDATA%\Programs\Common\VST3` (the per-user folder of
the VST3 spec) and the Standalone and uninstaller in `%LOCALAPPDATA%\Programs\DAWCam`. Some
DAWs scan only the all-users folder: add the per-user one in the DAW's plugin settings. AAX is
not offered for only me: Pro Tools reads only the system Avid folder. Silent installs choose
with `/ALLUSERS` or `/CURRENTUSER`. There is no "launch now" box: the Standalone can take the
audio interface and webcam a running DAW needs.

CI: the `windows` job in `.github/workflows/release.yml` runs on tags v* and on pushes to
`main` and `installer` (those only upload workflow artifacts). It builds and zips the
Standalone and runs
`ISCC.exe` from `C:\Program Files (x86)\Inno Setup 6`. Inno Setup is preinstalled on
`windows-latest` (Windows Server 2025; its image readme lists InnoSetup 6.7.1). The step has
`continue-on-error`, so a broken installer does not block the zips.

## macOS

The macOS build lives on the `mac` branch (not merged). There, after the CI build:

```
installer/macos/build-pkg.sh 0.6.0 [artefact dir] [out dir]
```

Defaults: `build/DawCam_artefacts/Release`, output to `build/installer`. One component pkg
per format, joined by productbuild. The script writes `distribution.xml` itself, so a choice
exists only for an artefact that was built. `--dist-only` writes just the XML (needs no
macOS tools).

| Choice | Default | Goes to | Location can change |
|---|---|---|---|
| VST3 | on | `/Library/Audio/Plug-Ins/VST3` | yes |
| AU | on, if built | `/Library/Audio/Plug-Ins/Components` | yes |
| AAX, experimental | off, if built | `/Library/Application Support/Avid/Audio/Plug-Ins` | no, Pro Tools reads only this one |
| Standalone | off, if built | `/Applications` | yes |

The Customize page opens by itself. A per-choice folder comes from `customLocation` in
`distribution.xml`: the user clicks the Location column. The install volume is fixed to the
system disk. Bundles are marked not relocatable, so Installer does not "upgrade" a copy it
finds in a build folder instead of installing.

There is no uninstaller in a pkg. Remove the bundles by hand, or use
`unix/install.sh --uninstall` if the script installed them.

**Not signed or notarized.** Gatekeeper blocks the pkg: "cannot be opened because it is from
an unidentified developer". To get past it: Control-click the pkg, Open, then Open again; on
macOS 15 and later open it once, then System Settings > Privacy & Security > Open Anyway. Or
in Terminal: `xattr -d com.apple.quarantine DawCam-<version>-macos.pkg`. Signing needs a
Developer ID Installer certificate (`productsign`) and `notarytool`.

### Fallback: the script

For a folder the pkg cannot do, or no admin rights:

```
sh installer/unix/install.sh --source <artefacts> [--user|--system] [--vst3-dir DIR] [--au-dir DIR]
```

`--user` (default) uses `~/Library/Audio/Plug-Ins/...` and `~/Applications`; `--system` uses
`/Library/...` and `/Applications` through sudo. It removes the quarantine flag from what it
copies. `--aax` needs `--system`.

## Linux

There is no Linux build of DAWCam yet (no Linux video capture). The script is ready for the
bundle JUCE makes there: `DawCam.vst3/Contents/x86_64-linux/DawCam.so`, and the Standalone
executable `Standalone/DawCam`. It checks the `.so` for the machine's architecture.

Pack a self-extracting file:

```
sh installer/unix/make-run.sh build/DawCam_artefacts/Release DawCam-<version>-linux.run
```

Users run `sh DawCam-<version>-linux.run [options]`; options pass to `install.sh`.

| Mode | VST3 | Standalone | Menu entry |
|---|---|---|---|
| `--user` (default) | `~/.vst3` | `~/.local/bin/DawCam` | `~/.local/share/applications/dawcam.desktop` |
| `--system` (sudo) | `/usr/lib/vst3` | `/usr/local/bin/DawCam` | `/usr/local/share/applications/dawcam.desktop` |

Other options: `--vst3-dir DIR`, `--prefix DIR` (Standalone in `DIR/bin`), `--standalone`,
`--no-standalone`, `-y`, `--dry-run`, `--uninstall`, `--help`. Without `--standalone` or
`-y` it asks. It records what it installed in `<data dir>/dawcam/installed.txt`;
`--uninstall` removes only those paths, and only names DAWCam installs.

## What was tested

Only on Windows, in Git Bash:

- `unix/install.sh` and `unix/make-run.sh`: `sh -n`, plus install, custom `--vst3-dir`,
  `--standalone`, `-y`, `--dry-run`, `--uninstall` and argument errors against fake
  artefacts, with `uname` faked to Linux and to Darwin. shellcheck was not available.
- `macos/build-pkg.sh --dist-only`: the generated `distribution.xml` parses as XML, with all
  four choices and with only the VST3.

Not tested at all:

- `windows/DawCam.iss` was never compiled: Inno Setup is not installed on the dev machine.
  The first CI run is the first compile.
- No installer was run on any platform. pkgbuild, productbuild and Installer.app behaviour,
  `customLocation`, Gatekeeper prompts, sudo re-run, and a real Linux host are all untested.
- The CI installer step has never run.
