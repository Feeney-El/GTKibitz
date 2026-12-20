# Windows installer

Two steps: build the relocatable folder, then compile it into a setup program.

## 1. Build the payload

```bash
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release -j 8
packaging/windows/package.sh
```

Pass `-DWIN32_GUI_SUBSYSTEM=ON` to the configure step to hide the Windows console window for release builds.

`package.sh` writes `dist/GTKBoard/`:

- `gtk-board.exe` (renamed from `GtkmmApp.exe`) and `static/`
- the MSYS2 UCRT64 DLL closure of the exe
- `lib/gdk-pixbuf-2.0/2.10.0/` loaders plus the closure of the SVG loader (`librsvg` is loaded
  by name, so it is not in the exe's ldd output)
- `share/glib-2.0/schemas`, `share/icons/Adwaita`, `etc/fonts`
- an empty `config.json` (`{"version":1,"engines":[]}`)

Override `BUILD_DIR` or `MSYS2_PREFIX` if the build or MSYS2 lives elsewhere.

The bundle is relocatable: MSYS2's GLib/GDK-Pixbuf derive their data prefix from the DLL's own
directory, so it runs from any folder as long as the exe is launched with that folder as its
working directory (the shortcuts set this).

## 2. Build the setup

Inno Setup 6 is required (winget id `JRSoftware.InnoSetup`).

```bash
"/c/Users/<you>/AppData/Local/Programs/Inno Setup 6/ISCC.exe" packaging/windows/gtk-board.iss
```

The result is `dist/GTKBoard-0.1.0-Setup.exe`.

It installs per-user into `%LOCALAPPDATA%\Programs\GTK Board`, so `config.json` beside the exe is
writable without elevation. An existing `config.json` is never overwritten on upgrade; uninstall
removes it with the rest of the app. Edit the version, publisher and `AppId` at the top of
`gtk-board.iss` for a real release.

Third-party license texts are copied to `licenses/` in the payload; the summary is
`THIRD-PARTY-NOTICES.txt`.
