/* adf_test OUT BLOCKS FFS NAME - an empty disk of src/ztools/adf.h as a file, for xdftool (tests/adf.sh) */
#include <stdio.h>
#include <stdlib.h>
#include "../src/ztools/adf.h"
int main(int c, char **v)
{
    unsigned char b[ADF_BLOCK];
    unsigned long i, n = atol(v[2]), d[3] = { 17897, 754, 1234 };
    FILE *f = fopen(v[1], "wb");
    if (!adf_name_ok(v[4])) return 5;
    for (i = 0; i < n; i++) { adf_block(b, i, n, atoi(v[3]), v[4], d); fwrite(b, 1, ADF_BLOCK, f); }
    return fclose(f) != 0;
}
