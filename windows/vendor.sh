#!/usr/bin/env bash
set -euo pipefail
source_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
mkdir -p -- "$1"
cd -- "$1"
get() {
  if ! printf "%s  %s\n" "$3" "$2" | sha256sum -c --status 2>/dev/null; then
    if printf "%s  %s\n" "$3" "$source_dir/vendor/$2" | sha256sum -c --status 2>/dev/null; then
      cp -- "$source_dir/vendor/$2" "$2.tmp"
    else
      curl -fLsS --retry 2 --max-time 45 "$1" -o "$2.tmp"
    fi
    printf "%s  %s\n" "$3" "$2.tmp" | sha256sum -c --status
    mv -f "$2.tmp" "$2"
  fi
}
get 'https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp' 'json.hpp' aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63
get 'https://raw.githubusercontent.com/mackron/miniaudio/0.11.23/miniaudio.h' 'miniaudio.h' 7e4f3f13c8fe66df2080ac3dd12a89193e3c2463cb7f067c798abd7331cd8ee6
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz.c' 'miniz.c' d8b837863cc6536a270751893a9778c4241467d8906719ae6cb787a62fa797bc
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz.h' 'miniz.h' 8033197e77c9567de66425939ab6164405e54aa3c60acf9312905d32c8cddc03
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz_common.h' 'miniz_common.h' 8b60e76e726dfcf41a338c3a4c54c70038041a21e6314aa54fd3b7f729ea3412
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz_tdef.c' 'miniz_tdef.c' 69a1d22a01e698286a7d2a8df90884aa33b4f073e080749e1fce76c5117a5a29
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz_tdef.h' 'miniz_tdef.h' 12b09b189c27aa7d0b0ebe0be2f3021a3bab26fe7b19e9b3b6f5c4df7c21e9df
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz_tinfl.c' 'miniz_tinfl.c' 9b7edc1fab708166e10f5e90a618a91c95a91496c4692e38160fdae810c1149a
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz_tinfl.h' 'miniz_tinfl.h' 040aad2d9ca23c487652c150277d950be12e72c5453ae1f7c6713ed2efd16b4e
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz_zip.c' 'miniz_zip.c' 7179062fdaa868d18e86ae9391fe47316ef4632c5a24fe3d3ce73d6535c7dd5c
get 'https://raw.githubusercontent.com/richgel999/miniz/3.0.2/miniz_zip.h' 'miniz_zip.h' c9343f0d251d92f3730d5fe684d4af67aa0bed25d2d1d39d5fd4746a3c63f796
get 'https://raw.githubusercontent.com/nothings/stb/f0569113c93ad095470c54bf34a17b36646bbbb5/stb_vorbis.c' 'stb_vorbis.c' 4c7cb2ff1f7011e9d67950446b7eb9ca044f2e464d76bfbb0b84dd2e23e65636
get 'https://raw.githubusercontent.com/leethomason/tinyxml2/11.0.0/tinyxml2.cpp' 'tinyxml2.cpp' 95f64e4cb06c9e147d5b12e8860c88898944858dfbc38fed92ebf918f1436554
get 'https://raw.githubusercontent.com/leethomason/tinyxml2/11.0.0/tinyxml2.h' 'tinyxml2.h' 0f3c6e5a91b6d65caca3cc7239926455f21e488cff80ac3d27c74f5262fd2602
printf '#pragma once\n#define MINIZ_EXPORT\n' > miniz_export.h
