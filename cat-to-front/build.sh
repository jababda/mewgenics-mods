#!/bin/sh
# Builds CatToFront.dll with MinGW-w64 and packs the Vortex archive. Run from this folder.
set -e
cc -std=c99 -Wall -Wextra -Werror -Isrc test/test_logic.c src/front_logic.c -o /tmp/ctf_test_logic && /tmp/ctf_test_logic
cc -std=c11 -Wall -Wno-unused-function -Itest/fake_windows -Isrc test/test_process.c src/front_logic.c -o /tmp/ctf_test_process && /tmp/ctf_test_process > /dev/null && echo "all process tests passed"
mkdir -p build/CatToFront
x86_64-w64-mingw32-gcc -O2 -std=c99 -Wall -Wextra -Wno-cast-function-type -shared -static-libgcc -s \
    -o build/CatToFront/CatToFront.dll src/main.c src/front_logic.c
cp description.json cat_to_front.ini THIRD_PARTY_NOTICES.md build/CatToFront/
cp LICENSE build/CatToFront/LICENSE.txt
rm -f CatToFront-0.1.0.zip
(cd build && TZ=UTC touch -t 198001010000 CatToFront/* && zip -X -q -r ../CatToFront-0.1.0.zip CatToFront)
sha256sum CatToFront-0.1.0.zip build/CatToFront/CatToFront.dll
