#include <stdio.h>
#include "../../kernel/tests/scanout_memory_test.h"
#include "../../kernel/terminal.h"
void terminal_writeln(const char *s){puts(s);}
void terminal_write(const char *s){fputs(s,stdout);}
void terminal_write_u64(u64 n){printf("%llu",(unsigned long long)n);}
void terminal_putchar(char c){putchar(c);}
int main(void){scanout_memory_test_run();return scanout_memory_contract_test() ? 0:1;}
