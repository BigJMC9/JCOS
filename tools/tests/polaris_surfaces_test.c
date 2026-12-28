#include <stdio.h>
#include "../../kernel/tests/polaris_surfaces_test.h"
int main(void){
    if(!polaris_surfaces_test()){fputs("SURFACE INVENTORY: FAILED\n",stderr);return 1;}
    puts("SURFACE INVENTORY: PASS; six pipes; primary/secondary/cursor ranges; 272 all-ones and 130 changed-sample refusals; unsupported geometry unresolved; aperture bounds; no hardware");
    return 0;
}
