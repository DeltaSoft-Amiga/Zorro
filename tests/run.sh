#!/bin/sh
# run.sh - the tests that need no Amiga
cd "$(dirname "$0")" && gcc -g -O1 -Wall -fsanitize=address,undefined -o /tmp/catalogue_test.$$ catalogue_test.c ../src/update/catalogue.c ../src/update/ghlatest.c && /tmp/catalogue_test.$$; r=$?; rm -f /tmp/catalogue_test.$$; exit $r
