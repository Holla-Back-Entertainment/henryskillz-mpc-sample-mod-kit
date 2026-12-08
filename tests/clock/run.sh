#!/bin/sh
set -eu

cd "$(dirname "$0")/../.."
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
case "${1:-release}" in
    bench)
        "${CC:-cc}" -std=c99 -O2 -Wall -Wextra -Werror -pedantic -Isrc/fx \
            tests/clock/bench_clock.c src/fx/hs_clock.c -lm -o "$build/bench-clock"
        "$build/bench-clock"
        exit
        ;;
    release) set -- -O2 ;;
    debug) set -- -O0 -g -fsanitize=address,undefined -fno-sanitize-recover=all ;;
    *) echo "usage: sh tests/clock/run.sh [release|debug|bench]" >&2; exit 2 ;;
esac

"${CC:-cc}" -std=c99 -Wall -Wextra -Werror -pedantic "$@" -Isrc/fx \
    tests/clock/test_clock.c src/fx/hs_clock.c src/fx/hs_texture_017_orbit.c \
    -lm -o "$build/check-clock"
"$build/check-clock"
