#include <stdio.h>
#include "../../kernel/tests/polaris_engine_test.h"
int main(void){if(!polaris_engine_test())return 1;puts("PASS: engine snapshots;86 all-ones,29 changed VM/memory fields,6 brackets,18 VM prefixes refused;eight changed engine words preserved;flags are not completion authority;no IO.");return 0;}
