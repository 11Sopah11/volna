#!/usr/bin/env bash
set -euo pipefail
source_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
target=${1:-"$source_dir/build"}
mode=${2:-release}
case "$mode" in release|fixture|vendor-only) ;; *) echo "Use: build.sh [build-dir] [release|fixture|vendor-only]" >&2; exit 2;; esac
mkdir -p -- "$target"
cd -- "$target"
target=$(pwd)
vendor="$target/vendor"
bash "$source_dir/vendor.sh" "$vendor"
cc=${CC:-x86_64-w64-mingw32-gcc-posix}
cxx=${CXX:-x86_64-w64-mingw32-g++-posix}
pathmap=("-ffile-prefix-map=$source_dir=windows" "-ffile-prefix-map=$target=build/windows")
opts=("${pathmap[@]}" -O2 -std=c++20 -Wall -Wextra -Werror -finput-charset=UTF-8 -DNOMINMAX -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -I"$source_dir" -I"$vendor" -I"$target")
miniz=(-DMINIZ_NO_ZLIB_APIS -DMINIZ_NO_DEFLATE_APIS -DMINIZ_NO_STDIO)
libs=(-ld2d1 -ldwrite -ldwmapi -lgdi32 -lcomctl32 -lcomdlg32 -lole32 -lshell32 -lshlwapi -lwinhttp -lbcrypt -lwindowscodecs -lmfuuid -luuid)
rebuild() { # Output, main input, compile command and args
  local out=$1 dep=$2; shift 2
  if [[ ! -f $out || $dep -nt $out ]] || [[ -n ${REBUILD:-} ]]; then "$@" -o "$out"; fi
}
if [[ $mode == vendor-only ]]; then
  rebuild audio_impl.o "$source_dir/audio_impl.c" "$cc" "${pathmap[@]}" -O2 -w -I"$vendor" -c "$source_dir/audio_impl.c"
  for file in miniz miniz_zip miniz_tinfl; do rebuild "${file}.o" "$vendor/${file}.c" "$cc" "${pathmap[@]}" -O2 -w -I"$vendor" "${miniz[@]}" -c "$vendor/${file}.c"; done
  rebuild tinyxml2.o "$vendor/tinyxml2.cpp" "$cxx" "${pathmap[@]}" -O2 -w -I"$vendor" -c "$vendor/tinyxml2.cpp"
  exit 0
fi
bash "$source_dir/build.sh" "$target" vendor-only
mkdir -p "$target/$mode"
if [[ $mode == fixture ]]; then opts+=(-DVOLNA_FIXTURE); fi
for file in base net music python_library audio metadata accent visual settings listening recycle lyrics_parse lyrics_files lyrics_online; do
    "$cxx" "${opts[@]}" "${miniz[@]}" -c "$source_dir/$file.cpp" -o "$mode/$file.o"
done
x86_64-w64-mingw32-windres -I "$source_dir" "$source_dir/resource.rc" -O coff -o "$mode/resource.o"
"$cxx" "${opts[@]}" -c "$source_dir/main.cpp" -o "$mode/main.o"
"$cxx" -municode -mwindows -static -static-libgcc -static-libstdc++ -s -o "$mode/VolnaPlayer.exe" "$mode"/*.o audio_impl.o miniz.o miniz_zip.o miniz_tinfl.o tinyxml2.o "${libs[@]}"
