#!/usr/bin/env bash
# Skia do Bronze Keys desktop nativo (Windows e macOS legacy), na mesma revisão do app Apple.
# No Mac gera desktop-native/third_party/skia/lib/macos/libskia.a (arm64 + x86_64, macOS 10.15+).
# Uso: bash scripts/build-skia-desktop.sh            (universal)
#      BRONZE_SKIA_HOST_ONLY=1 bash scripts/build-skia-desktop.sh   (só a arquitetura deste Mac)
set -euo pipefail

if [[ "$(uname -s)" != "Darwin" ]]; then
  echo "No Windows use scripts/build-skia-desktop.ps1." >&2
  exit 1
fi

PROJECT_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SKIA_REVISION="$(tr -d '[:space:]' < "$PROJECT_ROOT/scripts/skia-apple.revision")"
WORK_ROOT="${RUNNER_TEMP:-$PROJECT_ROOT/.apple-build}/bronze-skia"
SKIA_ROOT="$WORK_ROOT/skia"
OUT_ROOT="$PROJECT_ROOT/desktop-native/third_party/skia"

mkdir -p "$WORK_ROOT"
# Só a revisão usada, sem o histórico e sem as dependências (tools/git-sync-deps, vários GB): com o
# desenho só em CPU e o texto pelo CoreText, esta configuração não usa nenhuma delas.
if [[ ! -d "$SKIA_ROOT/.git" ]]; then
  git init -q "$SKIA_ROOT"
fi
if [[ "$(git -C "$SKIA_ROOT" rev-parse -q --verify HEAD || true)" != "$SKIA_REVISION" ]]; then
  git -C "$SKIA_ROOT" fetch --depth 1 https://skia.googlesource.com/skia.git "$SKIA_REVISION"
  git -C "$SKIA_ROOT" checkout -q --detach FETCH_HEAD
fi
ARM64_PATCH="$PROJECT_ROOT/scripts/skia-apple-arm64.patch"
if ! git -C "$SKIA_ROOT" apply --reverse --check "$ARM64_PATCH" 2>/dev/null; then
  git -C "$SKIA_ROOT" apply --check "$ARM64_PATCH"
  git -C "$SKIA_ROOT" apply "$ARM64_PATCH"
fi
[[ -x "$SKIA_ROOT/bin/gn" ]] || (cd "$SKIA_ROOT" && python3 bin/fetch-gn)

if command -v ninja >/dev/null 2>&1; then
  NINJA_BIN="$(command -v ninja)"
else
  (cd "$SKIA_ROOT" && python3 bin/fetch-ninja)
  NINJA_BIN="$SKIA_ROOT/third_party/ninja/ninja"
fi
"$NINJA_BIN" --version

build_slice() {
  local cpu="$1"
  # O gn do Skia fixa "-target <cpu>-apple-macos11"; o -target das extra_cflags vem depois e vale.
  # Intel: macOS 10.15 (o mínimo do motor). Apple Silicon: o 11 já é o primeiro macOS dele.
  local triple="arm64-apple-macos11"
  [[ "$cpu" == x64 ]] && triple="x86_64-apple-macos10.15"
  local MIN_FLAGS="[\"-target\", \"$triple\"]"
  (
  cd "$SKIA_ROOT"
  # Só CPU (raster), como o app Apple: a janela recebe os pixels prontos. Texto pelo CoreText.
  bin/gn gen "out/desktop-mac-$cpu" --fail-on-unused-args --args="
    is_official_build=true
    is_debug=false
    target_os=\"mac\"
    target_cpu=\"$cpu\"
    skia_enable_ganesh=false
    skia_enable_graphite=false
    skia_enable_pdf=false
    skia_enable_skottie=false
    skia_enable_svg=false
    skia_use_expat=false
    skia_use_freetype=false
    skia_use_fontconfig=false
    skia_use_harfbuzz=false
    skia_use_icu=false
    skia_use_libjpeg_turbo_decode=false
    skia_use_libjpeg_turbo_encode=false
    skia_use_libpng_decode=false
    skia_use_libpng_encode=false
    skia_use_wuffs=false
    skia_use_partition_alloc=false
    skia_use_libwebp_decode=false
    skia_use_libwebp_encode=false
    skia_use_zlib=false
    extra_cflags=$MIN_FLAGS
    extra_asmflags=$MIN_FLAGS
    extra_ldflags=$MIN_FLAGS
  "
  )
  "$NINJA_BIN" -C "$SKIA_ROOT/out/desktop-mac-$cpu" skia
}

if [[ "${BRONZE_SKIA_HOST_ONLY:-0}" == 1 ]]; then
  [[ "$(uname -m)" == arm64 ]] && CPUS=(arm64) || CPUS=(x64)
else
  CPUS=(arm64 x64)
fi
libraries=()
for cpu in "${CPUS[@]}"; do
  build_slice "$cpu"
  libraries+=("$SKIA_ROOT/out/desktop-mac-$cpu/libskia.a")
done

rm -rf "$OUT_ROOT/include" "$OUT_ROOT/modules" "$OUT_ROOT/lib/macos"
mkdir -p "$OUT_ROOT/lib/macos" "$OUT_ROOT/modules/skcms/src"
# O código inclui "include/core/SkCanvas.h": a raiz de includes é a própria pasta skia/.
cp -R "$SKIA_ROOT/include" "$OUT_ROOT/include"
# SkColorSpace.h inclui o cabeçalho público do skcms.
cp "$SKIA_ROOT/modules/skcms/skcms.h" "$OUT_ROOT/modules/skcms/"
cp "$SKIA_ROOT/modules/skcms/src/"*.h "$OUT_ROOT/modules/skcms/src/"
lipo -create "${libraries[@]}" -output "$OUT_ROOT/lib/macos/libskia.a"
lipo -info "$OUT_ROOT/lib/macos/libskia.a"
echo "$SKIA_REVISION" > "$OUT_ROOT/REVISION"
echo "SKIA_DESKTOP_OK: $OUT_ROOT"
