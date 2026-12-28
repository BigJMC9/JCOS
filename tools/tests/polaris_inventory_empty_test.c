/* Default build cannot publish hardware data; no GPU/assignment symbols are
 * linked here. Exercise the actual fallback controller and RAM query parser. */
#include <stdio.h>
#include <string.h>
#include "polaris_inventory.h"
#include "polaris_pipe_state.h"
#include "terminal.h"
static bool empty,usage,refused,unexpected;
void terminal_write(const char *s){(void)s;unexpected=true;}
void terminal_writeln(const char *s){
 if(strstr(s,"NO VALIDATED RETAINED CAPTURE; NO GPU IO."))empty=true;
 else if(strstr(s,"USAGE: polaris-inventory-data [0..21]"))usage=true;
 else if(strstr(s,"USAGE: polaris-pipe-state-data"))usage=true;
 else if(strstr(s,"REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED."))refused=true;
 else unexpected=true;
}
void terminal_write_u64(u64 n){(void)n;unexpected=true;}
void terminal_write_hex(u64 n){(void)n;unexpected=true;}
void terminal_putchar(char c){(void)c;unexpected=true;}
int main(void){
 polaris_inventory_capture(0);if(!refused || unexpected)return 1;
 polaris_inventory_data(0);if(!empty || unexpected)return 1;
 for(u32 n=0;n<22;++n){char index[8];snprintf(index,sizeof(index),"%u",n);empty=false;polaris_inventory_data(index);if(!empty || unexpected)return 1;}
 polaris_inventory_data("22");if(!usage || unexpected)return 1;
 refused=false;polaris_pipe_state_capture(0);if(!refused || unexpected)return 1;
 empty=false;polaris_pipe_state_data(0);if(!empty || unexpected)return 1;
 usage=false;polaris_pipe_state_data("0");if(!usage || unexpected)return 1;
 puts("POLARIS DEFAULT BUILD: PASS;capture refused;all22 RAM chunks empty;no GPU symbols linked");return 0;
}
