#include <stdio.h>
#include "../../kernel/tests/polaris_reservation_test.h"
int main(void){
 if(!polaris_reservation_test()){fputs("Polaris reservation test FAILED\n",stderr);return 1;}
 puts("POLARIS RESERVATION: VGA/VIEWPORT/ROM EXCLUSIONS / CANDIDATE BOUNDS / PHYSICAL BLOCKERS: PASS");
 puts("ATOM1.5 DRIVER ACCESS: PLACEMENT RULES / UNDERFLOW / THREE EXCLUSIONS / 256 PAGE-ORACLE CASES: PASS");return 0;
}
