# Uses portable tools under .tools when available, or an installed CMake and Visual Studio.
param([switch]$FetchTools, [switch]$SmokeTest, [switch]$NoPublish)
$ErrorActionPreference = 'Stop'
$tools = Join-Path $PSScriptRoot '.tools'
$build = Join-Path $PSScriptRoot 'build'
$originalPath = $env:Path
$arguments = @()
function Get-JsnipBuildTool([string]$Url, [string]$Digest, [string]$Executable) {
    $archive = Join-Path $tools ([IO.Path]::GetFileName($Url))
    if (!(Test-Path -LiteralPath $archive)) {
        curl.exe --fail --location --silent --show-error --retry 2 --output $archive $Url
        if ($LASTEXITCODE) { throw "Download failed for $Url" }
    }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $Digest) {
        throw "Checksum mismatch for $archive"
    }
    if (!(Test-Path -LiteralPath (Join-Path $tools $Executable))) {
        tar.exe -xf $archive -C $tools
        if ($LASTEXITCODE) { throw "Extraction failed for $archive" }
    }
}
try {
    if ($FetchTools) {
        New-Item -Path $tools -ItemType Directory -Force | Out-Null
        Get-JsnipBuildTool 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip' '3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797' 'llvm-mingw-20261215-ucrt-x86_64\bin\clang++.exe'
        Get-JsnipBuildTool 'https://github.com/Kitware/CMake/releases/download/v4.5.2/cmake-4.5.2-windows-x86_64.zip' '146cb18047db605762c0ac1297fc52236d6d03ac0b866a40bbd680534d96d01d' 'cmake-4.5.2-windows-x86_64\bin\cmake.exe'
        Get-JsnipBuildTool 'https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip' '07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65' 'ninja.exe'
    }
    if (Test-Path -LiteralPath "$tools\ninja.exe") {
        $llvm = Get-ChildItem -LiteralPath $tools -Directory -Filter 'llvm-mingw-*-ucrt-x86_64' | Sort-Object Name -Descending | Select-Object -First 1
        $cmake = Get-ChildItem -LiteralPath $tools -Directory -Filter 'cmake-*-windows-x86_64' | Sort-Object Name -Descending | Select-Object -First 1
        $env:Path = "$($llvm.FullName)\bin;$($cmake.FullName)\bin;$tools;$originalPath"
        $arguments = @('-G', 'Ninja', '-DCMAKE_CXX_COMPILER=clang++.exe', '-DCMAKE_RC_COMPILER=windres.exe')
    }
    cmake.exe -S $PSScriptRoot -B $build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON @arguments
    if ($LASTEXITCODE) { throw 'CMake configuration failed' }
    cmake.exe --build $build --config Release --parallel
    if ($LASTEXITCODE) { throw 'Compilation failed' }
    ctest.exe --test-dir $build -C Release --output-on-failure
    if ($LASTEXITCODE) { throw 'Tests failed' }
    $exe = Join-Path $build 'Jsnip.exe'
    if (!(Test-Path -LiteralPath $exe)) { $exe = Join-Path $build 'Release\Jsnip.exe' }
    if ($SmokeTest) {
        cmake.exe --build $build --config Release --target jsnip_smoke
        if ($LASTEXITCODE) { throw 'Windows test compilation failed' }
        $smoke = Join-Path (Split-Path -Parent $exe) 'jsnip_smoke.exe'
        & $smoke
        if ($LASTEXITCODE) { throw 'Windows integration test failed' }
    }
    if (!$NoPublish) {
        Copy-Item -LiteralPath $exe -Destination (Join-Path $PSScriptRoot 'Jsnip.exe')
        $exe = Join-Path $PSScriptRoot 'Jsnip.exe'
    }
    Write-Output "Ready: $exe"
} finally {
    $env:Path = $originalPath
}
