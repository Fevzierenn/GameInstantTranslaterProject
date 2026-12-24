# Installer

Builds a per-user Windows setup that needs no administrator rights, Python or compiler on the target PC.

```powershell
cmake --build --preset release
powershell -NoProfile -File packaging/build-installer.ps1 -Version 1.0.0
powershell -NoProfile -File packaging/test-installer.ps1 -Launch
powershell -NoProfile -File packaging/test-installer.ps1 -Launch -Language english
```

Output: `build/installer/OyunCeviri-Kurulum.exe`. The first build downloads Inno Setup and the Python embeddable package, both checked against pinned hashes, into `build/installer/tools`. The text recognition packages and models must already be in `build/ocr-candidates/ppocrv5`.

- `stage.py` copies an allowlist and stops the build if a private file or a saved key ends up in the package.
- Upgrades and silent uninstalls keep the user's key, settings and history. The normal uninstaller asks.
- The wizard is in Turkish or English, and the app starts in the chosen language.
- The setup is not code-signed, so Windows SmartScreen may warn when it is downloaded.
- `test-installer.ps1` installs into a temporary folder and removes everything afterwards.
