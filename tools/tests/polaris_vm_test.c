#include <stdio.h>
#include "../../kernel/tests/polaris_vm_test.h"
int main(void){if(!polaris_vm_test())return 1;puts("PASS: VM raw inventory, 70 all-ones,29 changed fields,6 changed brackets,25 exact bounded offsets,unknown bits preserved;no device IO.");return 0;}
