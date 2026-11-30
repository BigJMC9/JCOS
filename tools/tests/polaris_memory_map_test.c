#include <stdio.h>
#include "../../kernel/tests/polaris_memory_map_test.h"
int main(void){
    if(!polaris_memory_map_test()){fputs("Polaris memory map decoder FAILED\n",stderr);return 1;}
    puts("POLARIS MEMORY MAP: SIZE/SPAN/TRANSLATION/CHANGED-SAMPLE REFUSALS: PASS");return 0;
}
