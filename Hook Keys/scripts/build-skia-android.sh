#!/usr/bin/env bash
# Skia do Bronze Keys nativo no Android, na mesma revisão do desktop nativo e do app Apple.
# Gera desktop-native/third_party/skia/lib/android/<abi>/libskia.a (Android 11+, o mínimo do app).
# Uso: bash scripts/build-skia-android.sh [arm64-v8a armeabi-v7a x86_64]   (padrão: arm64-v8a)
#      ANDROID_NDK=/caminho/do/ndk  BRONZE_SKIA_JOBS=6
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SDK_ROOT="${ANDROID_HOME:-$HOME/Library/Android/sdk}"
NDK_ROOT="${ANDROID_NDK:-$SDK_ROOT/ndk/27.2.12479018}"
SKIA_REVISION="$(tr -d '[:space:]' < "$PROJECT_ROOT/scripts/skia-apple.revision")"
WORK_ROOT="${RUNNER_TEMP:-$PROJECT_ROOT/.apple-build}/bronze-skia"
SKIA_ROOT="$WORK_ROOT/skia"
OUT_ROOT="$PROJECT_ROOT/desktop-native/third_party/skia"
[[ -d "$NDK_ROOT" ]] || { echo "NDK não encontrado em $NDK_ROOT" >&2; exit 1; }

mkdir -p "$WORK_ROOT"
[[ -d "$SKIA_ROOT/.git" ]] || git init -q "$SKIA_ROOT"
if [[ "$(git -C "$SKIA_ROOT" rev-parse -q --verify HEAD || true)" != "$SKIA_REVISION" ]]; then
  git -C "$SKIA_ROOT" fetch --depth 1 https://skia.googlesource.com/skia.git "$SKIA_REVISION"
  git -C "$SKIA_ROOT" checkout -q --detach FETCH_HEAD
fi
# Das dependências do Skia só entram o FreeType (texto), a libpng/zlib que ele usa e o expat (a lista de fontes do Android), na revisão do DEPS.
for item in freetype:include/ft2build.h libpng:png.h zlib:zlib.h expat:expat/lib/expat.h; do
  name="${item%%:*}"; folder="$SKIA_ROOT/third_party/externals/$name"
  [[ -f "$folder/${item#*:}" ]] && continue
  source_ref="$(sed -nE "s/.*\"third_party\/externals\/$name\" *: *\"([^\"]+)\".*/\1/p" "$SKIA_ROOT/DEPS")"
  git init -q "$folder"
  git -C "$folder" fetch --depth 1 "${source_ref%@*}" "${source_ref#*@}"
  git -C "$folder" checkout -q --detach FETCH_HEAD
done
[[ -x "$SKIA_ROOT/bin/gn" ]] || (cd "$SKIA_ROOT" && python3 bin/fetch-gn)
if command -v ninja >/dev/null 2>&1; then NINJA_BIN="$(command -v ninja)"
elif [[ -x "$SDK_ROOT/cmake/3.22.1/bin/ninja" ]]; then NINJA_BIN="$SDK_ROOT/cmake/3.22.1/bin/ninja"
else (cd "$SKIA_ROOT" && python3 bin/fetch-ninja); NINJA_BIN="$SKIA_ROOT/third_party/ninja/ninja"; fi

[[ $# -gt 0 ]] || set -- arm64-v8a
for abi in "$@"; do
  case "$abi" in
    arm64-v8a) cpu=arm64 ;; armeabi-v7a) cpu=arm ;; x86_64) cpu=x64 ;;
    *) echo "ABI desconhecida: $abi" >&2; exit 1 ;;
  esac
  # Desenho pela placa de vídeo (Ganesh/OpenGL ES): em CPU a tela de um celular não fecha 60 quadros.
  # Texto: FreeType com as fontes do sistema pelo NDK. As imagens são abertas pelo app.
  (cd "$SKIA_ROOT" && bin/gn gen "out/android-$cpu" --fail-on-unused-args --args="
    is_official_build=true
    is_debug=false
    target_os=\"android\"
    target_cpu=\"$cpu\"
    ndk=\"$NDK_ROOT\"
    ndk_api=30
    skia_enable_ganesh=true
    skia_enable_graphite=false
    skia_use_gl=true
    skia_use_egl=true
    skia_use_vulkan=false
    skia_use_perfetto=false
    skia_enable_pdf=false
    skia_enable_skottie=false
    skia_enable_svg=false
    skia_use_expat=true
    skia_use_system_expat=false
    skia_use_freetype=true
    skia_use_system_freetype2=false
    skia_use_freetype_woff2=false
    skia_use_freetype_zlib=false
    skia_use_harfbuzz=false
    skia_use_icu=false
    skia_use_libjpeg_turbo_decode=false
    skia_use_libjpeg_turbo_encode=false
    skia_use_libpng_decode=false
    skia_use_libpng_encode=false
    skia_use_system_libpng=false
    skia_use_system_zlib=false
    skia_use_wuffs=false
    skia_use_partition_alloc=false
    skia_use_libwebp_decode=false
    skia_use_libwebp_encode=false
    skia_use_zlib=false
  ")
  "$NINJA_BIN" -j "${BRONZE_SKIA_JOBS:-6}" -C "$SKIA_ROOT/out/android-$cpu" skia
  mkdir -p "$OUT_ROOT/lib/android/$abi"
  cp "$SKIA_ROOT/out/android-$cpu/libskia.a" "$OUT_ROOT/lib/android/$abi/libskia.a"
done
rm -rf "$OUT_ROOT/include"
mkdir -p "$OUT_ROOT/modules/skcms/src"
cp -R "$SKIA_ROOT/include" "$OUT_ROOT/include"
cp "$SKIA_ROOT/modules/skcms/skcms.h" "$OUT_ROOT/modules/skcms/"
cp "$SKIA_ROOT/modules/skcms/src/"*.h "$OUT_ROOT/modules/skcms/src/"
echo "$SKIA_REVISION" > "$OUT_ROOT/REVISION"
echo "SKIA_ANDROID_OK: $*"
