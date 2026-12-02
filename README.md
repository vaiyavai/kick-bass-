# Kick Bass Align

Put it on the BASS track. Route the KICK to its sidechain input.

1. Press **Learn**, play the section you want to align (kick + bass together), then press **Stop & apply** (0.5-20 s; it stops by itself at 20 s).
2. It cross-correlates the low-passed kick and bass, then sets **Bass delay** (+/-10 ms) and **Invert polarity**.
3. The **Low-end match** meter shows live correlation (-1..+1) between the kick and the aligned bass in the analysis band: aim for the right side, green above ~0.7.
4. Fine-tune by ear/meter with **Phase freq / stages** (all-pass rotation) around the crossover.

The plugin reports ~10 ms latency so the host can compensate; that is what lets the bass move earlier than the kick.

## Build (needs CMake 3.22+, git, a C++17 compiler)
    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release
VST3/AU/Standalone appear under build/KickBassAlign_artefacts/.
(Mac: Xcode tools; Windows: Visual Studio 2022; Linux: libasound2-dev, libfreetype-dev, libx11-dev, etc.)

## Logic Pro (AU, macOS only)
    cmake -B build -G Xcode -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
    cmake --build build --config Release
The AU is copied to ~/Library/Audio/Plug-Ins/Components/ automatically.
    auval -v aufx Kbal Ynam        # validation; must end with "AU VALIDATION SUCCEEDED"
Then in Logic: Settings > Plug-in Manager > Reset & Rescan Selection (or restart Logic).
Insert it on the bass track (Audio FX > AU Effects > YourName > Kick Bass Align), and pick the kick track in the plug-in window's **Side Chain** menu (top right).

## No Mac build setup? Use GitHub Actions
Upload this folder (including .github/) to a GitHub repo, open Actions > "Build AU (macOS)" > Run workflow, then download the
KickBassAlign-AU artifact. Unzip, run `xattr -dr com.apple.quarantine "Kick Bass Align.component"`, and copy it to
~/Library/Audio/Plug-Ins/Components/.
