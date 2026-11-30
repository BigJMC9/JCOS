#ifndef JAOS_AMD_POLARIS_DP_H
#define JAOS_AMD_POLARIS_DP_H
#include "../../include/polaris_dp_protocol.h"
typedef struct {void *context;int (*exchange)(void*,JcosU32,JcosU32,JcosU32,JcosU32*);} PolarisUserDpIo;
int polaris_user_dp(const PolarisUserDpIo*,int,JcosU32*);
#endif
