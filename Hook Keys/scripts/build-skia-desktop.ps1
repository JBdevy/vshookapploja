# Skia do Bronze Keys desktop nativo no Windows (x64), na mesma revisao do app Apple.
# Gera desktop-native/third_party/skia/lib/windows/skia.lib e copia os cabecalhos.
# Precisa de Python 3, git, Visual Studio (C++) e LLVM (clang-cl): com o cl.exe o desenho do Skia fica lento.
# As dependencias do Skia (tools/git-sync-deps, varios GB) nao sao usadas por esta configuracao.
# Uso: pwsh -File scripts\build-skia-desktop.ps1 [-Llvm "C:\Program Files\LLVM"]
param([string]$Llvm = "C:\Program Files\LLVM")
$ErrorActionPreference = "Stop"

$ProjectRoot = Split-Path -Parent $PSScriptRoot
$Revision = (Get-Content "$ProjectRoot\scripts\skia-apple.revision" -Raw).Trim()
$OutRoot = "$ProjectRoot\desktop-native\third_party\skia"
$WorkRoot = if ($env:RUNNER_TEMP) { "$env:RUNNER_TEMP\bronze-skia" } else { "$env:LOCALAPPDATA\BronzeSkia" }
$SkiaSource = "$WorkRoot\skia"
function Check($what) { if ($LASTEXITCODE -ne 0) { throw "$what falhou" } }

if (-not (Test-Path "$Llvm\bin\clang-cl.exe")) { throw "clang-cl nao encontrado em $Llvm" }
if (-not (Test-Path "$SkiaSource\.git")) {
  New-Item -ItemType Directory -Force -Path $SkiaSource | Out-Null
  git init -q $SkiaSource; Check "git init"
}
git -C $SkiaSource fetch --depth 1 https://skia.googlesource.com/skia.git $Revision; Check "git fetch"
git -C $SkiaSource checkout -q --detach FETCH_HEAD; Check "git checkout"

Push-Location $SkiaSource
try {
  python bin\fetch-gn; Check "fetch-gn"
  $Ninja = (Get-Command ninja -ErrorAction SilentlyContinue).Source
  if (-not $Ninja) {
    python bin\fetch-ninja; Check "fetch-ninja"
    $Ninja = "$SkiaSource\third_party\ninja\ninja.exe"
  }
  # So CPU (raster), como no Mac: a janela recebe os pixels prontos. Fonte pelo DirectWrite.
  # /MD: o mesmo runtime do C++ que o JUCE usa no CMake.
  $Lines = @(
    'is_official_build = true', 'is_debug = false', 'target_os = "win"', 'target_cpu = "x64"', 'extra_cflags = [ "/MD" ]',
    "clang_win = `"$($Llvm -replace '\\', '/')`"")
  foreach ($Name in @('skia_enable_ganesh', 'skia_enable_graphite', 'skia_enable_pdf', 'skia_enable_skottie', 'skia_enable_svg',
      'skia_use_expat', 'skia_use_freetype', 'skia_use_fontconfig', 'skia_use_harfbuzz', 'skia_use_icu',
      'skia_use_libjpeg_turbo_decode', 'skia_use_libjpeg_turbo_encode', 'skia_use_libpng_decode', 'skia_use_libpng_encode',
      'skia_use_wuffs', 'skia_use_partition_alloc', 'skia_use_libwebp_decode', 'skia_use_libwebp_encode', 'skia_use_zlib')) {
    $Lines += "$Name = false"
  }
  New-Item -ItemType Directory -Force -Path out\desktop-win-x64 | Out-Null
  [IO.File]::WriteAllLines("$SkiaSource\out\desktop-win-x64\args.gn", $Lines)
  bin\gn.exe gen out\desktop-win-x64; Check "gn"
  & $Ninja -C out\desktop-win-x64 skia; Check "ninja"
} finally {
  Pop-Location
}

foreach ($Folder in @("include", "modules", "lib\windows")) {
  if (Test-Path "$OutRoot\$Folder") { Remove-Item -Recurse -Force "$OutRoot\$Folder" }
}
New-Item -ItemType Directory -Force -Path "$OutRoot\lib\windows", "$OutRoot\modules\skcms\src" | Out-Null
# O codigo inclui "include/core/SkCanvas.h": a raiz de includes e a propria pasta skia\.
Copy-Item -Recurse "$SkiaSource\include" "$OutRoot\include"
Copy-Item "$SkiaSource\modules\skcms\skcms.h" "$OutRoot\modules\skcms\"
Copy-Item "$SkiaSource\modules\skcms\src\*.h" "$OutRoot\modules\skcms\src\"
Copy-Item "$SkiaSource\out\desktop-win-x64\skia.lib" "$OutRoot\lib\windows\skia.lib"
Set-Content -Path "$OutRoot\REVISION" -Value $Revision
Write-Host "SKIA_DESKTOP_OK: $OutRoot"
