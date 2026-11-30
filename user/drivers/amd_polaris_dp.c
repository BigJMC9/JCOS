#include "amd_polaris_dp.h"
static int read_reg(const PolarisUserDpIo *io,JcosU32 f,JcosU32 *v){*v=0;return io->exchange(io->context,POLARIS_DP_READ,f,0,v) && *v!=~0U;}
static int write_reg(const PolarisUserDpIo *io,JcosU32 f,JcosU32 v){JcosU32 out=0;return io->exchange(io->context,POLARIS_DP_WRITE,f,v,&out);}
static int wait_reg(const PolarisUserDpIo *io,JcosU32 prime){JcosU32 out=0;return io->exchange(io->context,POLARIS_DP_WAIT,prime,0,&out);}
static int known(JcosU32 f,JcosU32 v){
 if(f==0)return (v&~0x110001U)==0x200;
 if(f==1)return v<=1;
 if(f==2)return (v&~0x400U)==0x01000000U;
 if(f==3)return v==0;
 if(f==4)return v==2;
 if(f==5)return v==0x80410311U;
 return f==6 && v<=0xFFFFFFU;
}
int polaris_user_dp(const PolarisUserDpIo *io,int restore,JcosU32 *delta){
 if(!delta)return 0;*delta=0;if(!io || !io->exchange || (restore!=0 && restore!=1))return 0;
 JcosU32 initial[7],v=0;const JcosU32 original[5]={0x10201U,0,0x01000000U,0,2};
 for(JcosU32 f=0;f<7;++f)if(!read_reg(io,f,&initial[f]) || !known(f,initial[f]) || (!restore && f<5 && initial[f]!=original[f]))return 0;
 if(!write_reg(io,0,initial[0]&~1U))return 0;
 JcosU32 poll;
 for(poll=0;poll<16;++poll){
  if(!read_reg(io,0,&v) || (v&~0x110000U)!=0x200)return 0;
  if(!(v&0x10000U))break;
  if(poll+1<16 && !wait_reg(io,0))return 0;
 }
 if(poll==16 || !write_reg(io,1,1) || !read_reg(io,1,&v) || v!=1 ||
  !write_reg(io,2,0x01000400U) || !read_reg(io,2,&v) || !known(2,v) ||
  !write_reg(io,1,0) || !read_reg(io,1,&v) || v || !wait_reg(io,1) ||
  !read_reg(io,0,&v) || (v&~0x100000U)!=0x200 || !write_reg(io,0,v|1U) ||
  !read_reg(io,0,&v) || !known(0,v) || !(v&1))return 0;
 JcosU32 baseline;if(!read_reg(io,6,&baseline) || baseline>0xFFFFFFU)return 0;
 for(poll=0;poll<16;++poll){
  JcosU32 row[7];for(JcosU32 f=0;f<7;++f)if(!read_reg(io,f,&row[f]) || !known(f,row[f]))return 0;
  if(!(row[0]&1) || row[1])return 0;
  JcosU32 progress=(row[6]-baseline)&0xFFFFFFU;if(progress>512)return 0;
  if(progress>=2 && (row[0]&0x10000U)){*delta=progress;return 1;}
  if(poll+1<16 && !wait_reg(io,0))return 0;
 }
 return 0;
}
