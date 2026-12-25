# Build nsa-video-converter on Windows using the tools installed by the
# Raspberry Pi Pico VS Code extension (in %USERPROFILE%\.pico-sdk).
#
# Usage, from this folder:
#   powershell -ExecutionPolicy Bypass -File build.ps1
# or in VS Code: Terminal > Run Build Task (Ctrl+Shift+B)
#
# Optional: -Extras C:\path\to\pico-extras   (otherwise ..\pico-extras, cloned if missing)
#           -Clean                           (delete the build folder first)

param(
    [string]$Extras = "",
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$Repo = $PSScriptRoot
$P = Join-Path $HOME ".pico-sdk"

if (-not (Test-Path $P)) {
    throw "No $P folder. Install the 'Raspberry Pi Pico' VS Code extension, then create and build one example project with it so it downloads the SDK and tools."
}

function Latest([string]$sub) {
    $d = Join-Path $P $sub
    if (-not (Test-Path $d)) {
        throw "Missing $d. Create and build an example C/C++ project with the Pico extension first."
    }
    $x = Get-ChildItem $d -Directory | Sort-Object Name | Select-Object -Last 1
    if (-not $x) { throw "Nothing installed in $d" }
    return $x
}

$sdk  = Latest "sdk"
$tc   = Latest "toolchain"
$cm   = Latest "cmake"
$nj   = Latest "ninja"

Write-Host "Pico SDK   : $($sdk.FullName)"
Write-Host "Toolchain  : $($tc.FullName)"
Write-Host "CMake      : $($cm.FullName)"
Write-Host "Ninja      : $($nj.FullName)"

# pico-extras (needed for the scanvideo VGA library); not installed by the extension
if ($Extras -eq "") { $Extras = Join-Path (Split-Path $Repo -Parent) "pico-extras" }
if (-not (Test-Path (Join-Path $Extras "external\pico_extras_import.cmake"))) {
    Write-Host "pico-extras not found at $Extras, cloning it..."
    $gitExe = (Get-Command git -ErrorAction SilentlyContinue)
    if (-not $gitExe) {
        $pgit = Get-ChildItem (Join-Path $P "git") -Recurse -Filter git.exe -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($pgit) { $gitExe = $pgit.FullName } else { throw "git not found. Install Git for Windows, or clone https://github.com/raspberrypi/pico-extras to $Extras yourself." }
    } else { $gitExe = $gitExe.Source }
    # git prints progress on stderr, which Windows PowerShell treats as an error under "Stop"
    $ErrorActionPreference = "Continue"
    # try the branch/tag matching the SDK version first, fall back to the default branch
    & $gitExe clone --depth 1 -b "sdk-$($sdk.Name)" https://github.com/raspberrypi/pico-extras $Extras 2>&1 | Out-Host
    if ($LASTEXITCODE -ne 0) {
        Write-Host "No sdk-$($sdk.Name) tag in pico-extras, using its default branch instead."
        if (Test-Path $Extras) { Remove-Item $Extras -Recurse -Force }
        & $gitExe clone --depth 1 https://github.com/raspberrypi/pico-extras $Extras 2>&1 | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "Cloning pico-extras failed." }
    }
    $ErrorActionPreference = "Stop"
}
Write-Host "pico-extras: $Extras"

# the CMakeLists expects these two files in the project root
Copy-Item (Join-Path $sdk.FullName "external\pico_sdk_import.cmake") $Repo -Force
Copy-Item (Join-Path $Extras "external\pico_extras_import.cmake") $Repo -Force

# environment for this build only
$env:PICO_SDK_PATH = $sdk.FullName
$env:PICO_EXTRAS_PATH = $Extras
$env:PICO_TOOLCHAIN_PATH = $tc.FullName
$env:Path = "$(Join-Path $cm.FullName 'bin');$($nj.FullName);$(Join-Path $tc.FullName 'bin');$env:Path"

$build = Join-Path $Repo "build"
if ($Clean -and (Test-Path $build)) { Remove-Item $build -Recurse -Force }
New-Item -ItemType Directory -Force (Join-Path $Repo "generated") | Out-Null
New-Item -ItemType Directory -Force $build | Out-Null

# Use the prebuilt host tools (pioasm, picotool) the extension downloaded.
# Otherwise the SDK tries to compile them from source, which needs a
# Windows C++ compiler (Visual Studio) that we don't have or want.
function FindToolConfig([string]$name) {
    $all = Get-ChildItem $P -Recurse -Filter "${name}Config.cmake" -ErrorAction SilentlyContinue |
           Where-Object { $_.FullName -notlike "*\sdk\*" }
    if (-not $all) { return $null }
    # prefer the copy made for this SDK version, else the newest
    $match = $all | Where-Object { $_.FullName -like "*\$($sdk.Name)\*" } | Select-Object -First 1
    if (-not $match) { $match = $all | Sort-Object FullName | Select-Object -Last 1 }
    return $match.DirectoryName
}

$pioasmDir = FindToolConfig "pioasm"
$picotoolDir = FindToolConfig "picotool"
if (-not $pioasmDir) { throw "No prebuilt pioasm found under $P. Build an example project in VS Code with the Pico extension once so it downloads it." }
if (-not $picotoolDir) { throw "No prebuilt picotool found under $P. Build an example project in VS Code with the Pico extension once so it downloads it." }
Write-Host "pioasm     : $pioasmDir"
Write-Host "picotool   : $picotoolDir"

# Python 3: the SDK runs a small script while building (boot stage 2 checksum).
# Prefer a copy the Pico extension downloaded, then any real installed Python.
# (The "python.exe" in WindowsApps is only a Microsoft Store shortcut, skip it.)
$python = Get-ChildItem (Join-Path $P "python") -Recurse -Filter python.exe -ErrorAction SilentlyContinue |
          Sort-Object FullName | Select-Object -Last 1 | ForEach-Object { $_.FullName }
if (-not $python) {
    foreach ($name in @("python3", "python", "py")) {
        $cmd = Get-Command $name -ErrorAction SilentlyContinue |
               Where-Object { $_.Source -notlike "*\WindowsApps\*" } | Select-Object -First 1
        if ($cmd) {
            if ($name -eq "py") {
                $python = (& $cmd.Source -3 -c "import sys; print(sys.executable)" 2>$null)
            } else {
                $python = $cmd.Source
            }
            if ($python) { break }
        }
    }
}
if (-not $python) {
    throw "Python 3 not found. Install it (https://www.python.org/downloads/ , tick 'Add python.exe to PATH', or run: winget install Python.Python.3.12), open a new terminal, and build again with -Clean."
}
Write-Host "Python     : $python"

cmake -S $Repo -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-Dpioasm_DIR=$pioasmDir" "-Dpicotool_DIR=$picotoolDir" "-DPython3_EXECUTABLE=$python"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed (if you changed tools, try again with -Clean)" }

cmake --build $build
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

$uf2 = Join-Path $build "nsa.uf2"
Write-Host ""
Write-Host "Done: $uf2"
Write-Host "Hold BOOTSEL on the Pico while plugging it in, then copy nsa.uf2 onto the RPI-RP2 drive."
