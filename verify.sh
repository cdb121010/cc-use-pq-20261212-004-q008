#!/bin/sh
set -eu
root=${BUILD_ROOT:-/tmp/platen-check}
build() {
    cmake -S . -B "$root/$1" -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE="$2" -DPLATE_ASAN="$3"
    cmake --build "$root/$1" --parallel 4
}
case "${1:-}" in
    build)
        build normal Release OFF
        ;;
    test)
        build normal Release OFF
        ctest --test-dir "$root/normal" -V --no-tests=error
        build asan Debug ON
        export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1
        ctest --test-dir "$root/asan" --output-on-failure --no-tests=error
        "$root/asan/platen" cases/thin.plate
        "$root/asan/platen" cases/hotspot.plate
        ;;
    demo)
        build normal Release OFF
        dir=$(mktemp -d "$root/example.XXXXXX")
        app="$root/normal/platen"
        "$app" cases/laminate.plate --stop 1 --out "$dir/first"
        "$app" cases/laminate.plate --resume "$dir/first/restart.plate" --out "$dir/final"
        "$app" cases/full.plate --limit-kib 65536
        echo "Reports in $dir"
        ;;
    *) echo "use build, test or demo" >&2; exit 2 ;;
esac
