#include "polaris_inventory_test.h"
#include "polaris_inventory.h"
#include "lib.h"
#define CHECK(x) do{if(!(x))return false;}while(0)
static BootInfo boot;
static BootDisplayBar bar;
static u32 source[POLARIS_INVENTORY_LOADS],output[POLARIS_INVENTORY_LOADS];
static u64 rom[POLARIS_ROM_MEMORY_WORDS];
static PolarisMemoryPlan plan;
typedef struct {u32 reads,admissions,fail_read,fail_admit,allones;bool wrong;} Model;
static Model model;
static void fixture(void){
 k_memset(&boot,0,sizeof(boot));boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
 k_memset(&bar,0,sizeof(bar));bar.base=0x50000000;bar.size=0x10000000;bar.flags=15;
 k_memset(source,0,sizeof(source));
 for(u32 pipe=0;pipe<6;++pipe){
  u32 c=pipe?0x80400310:0x80410311;source[pipe]=source[336+pipe]=c;
  for(u32 sample=0;sample<2;++sample)source[6+sample*165+39+pipe*21]=c;
 }
 for(u32 sample=0;sample<2;++sample){
  u32 *s=source+6+sample*165;
  s[0]=0xF5FFF400;s[1]=0xF4000000;s[2]=8192;s[3]=0;
  s[4]=0x0C0B8602;s[5]=s[6]=0x00FFFED8;
  const u32 engine[]={0,8,0x15000000,0x50000000,0,0,1,1};k_memcpy(s+29,engine,sizeof(engine));
  s[38]=0x04000300;
  u32 *p=s+39;p[POLARIS_REG_GRPH_ENABLE]=1;p[POLARIS_REG_GRPH_CONTROL]=2;
  p[POLARIS_REG_PRIMARY_HIGH]=0xF4;p[POLARIS_REG_PITCH]=p[POLARIS_REG_X_END]=1024;p[POLARIS_REG_Y_END]=768;
 }
 rom[0]=(12ULL<<48)|(0x9AF8ULL<<32)|0x05010000ULL;rom[1]=32ULL<<48;rom[2]=rom[3]=0;rom[4]=32768;
 k_memset(&model,0,sizeof(model));model.fail_read=model.fail_admit=model.allones=~0U;
}
static bool admit(void *p){Model *m=p;return m->admissions++!=m->fail_admit;}
static bool read(void *p,const PolarisInventoryRead *r,u32 *out){
 Model *m=p;u32 index=m->reads++,pos=index>=6?(index-6)%165:0;
 /* Independent contract for selector boundaries; no production selector call. */
 PolarisInventoryKind kind=index<6 || index>=336?POLARIS_INVENTORY_CRTC:
  pos<4?POLARIS_INVENTORY_MEMORY:pos<29?POLARIS_INVENTORY_VM:pos<37?POLARIS_INVENTORY_ENGINE:
  pos<39?POLARIS_INVENTORY_RESERVATION:POLARIS_INVENTORY_SURFACE;
 u32 unit=kind==POLARIS_INVENTORY_CRTC?(index<6?index:index-336):kind==POLARIS_INVENTORY_SURFACE?(pos-39)/21:0;
 u32 field=kind==POLARIS_INVENTORY_CRTC?0:kind==POLARIS_INVENTORY_MEMORY?pos:
  kind==POLARIS_INVENTORY_VM?pos-4:kind==POLARIS_INVENTORY_ENGINE?pos-29:
  kind==POLARIS_INVENTORY_RESERVATION?pos-37:(pos-39)%21;
 if(index>=342 || r->kind!=kind || r->unit!=unit || r->field!=field){m->wrong=true;return false;}
 if(index==m->fail_read)return false;
 *out=index==m->allones?~0U:source[index];return true;
}
static bool zero(const void *p,usize bytes){for(usize i=0;i<bytes;++i)if(((const u8*)p)[i])return false;return true;}
static void init_io(PolarisInventoryIo *io){io->context=&model;io->admit=admit;io->read=read;}
static bool collect(u32 *attempts){PolarisInventoryIo io;init_io(&io);return polaris_inventory_collect(&boot,&bar,&io,output,attempts);}
static bool decode(void){return polaris_inventory_decode(&boot,&bar,source,rom,0x1D000,&plan);}
bool polaris_inventory_test(void){
 u32 attempts;fixture();CHECK(collect(&attempts) && attempts==342 && model.reads==342 && model.admissions==343 && !model.wrong);
 for(u32 i=0;i<342;++i)CHECK(output[i]==source[i]);
 CHECK(decode() && plan.blockers==31 && !plan.unresolved_pipes && plan.driver_offset==0xFFF8000 && plan.candidate_bytes);
 for(u32 i=0;i<342;++i){
  fixture();model.fail_read=i;CHECK(!collect(&attempts) && attempts==i+1 && model.reads==i+1 && !model.wrong && zero(output,sizeof(output)));
  fixture();model.allones=i;CHECK(!collect(&attempts) && attempts==i+1 && model.reads==i+1 && zero(output,sizeof(output)));
  fixture();source[i]=~0U;k_memset(&plan,0xA5,sizeof(plan));CHECK(!decode() && zero(&plan,sizeof(plan)));
 }
 for(u32 i=0;i<=342;++i){fixture();model.fail_admit=i;CHECK(!collect(&attempts) && attempts==i && model.reads==i && zero(output,sizeof(output)));}
 fixture();source[0]=0;CHECK(!collect(&attempts) && attempts==6);
 fixture();source[8]=0;CHECK(!collect(&attempts) && attempts==10);
 fixture();source[11]|=1;CHECK(!collect(&attempts) && attempts==35);
 fixture();source[175]^=2;CHECK(!collect(&attempts) && attempts==200);
 fixture();source[173]^=1;CHECK(!collect(&attempts) && attempts==175);
 fixture();source[336]^=2;CHECK(collect(&attempts) && !decode() && zero(&plan,sizeof(plan)));
 fixture();source[6+165+38]^=1;CHECK(collect(&attempts) && !decode() && zero(&plan,sizeof(plan)));
 fixture();source[6+165+29]^=1;CHECK(decode() && (plan.blockers&POLARIS_PLAN_ENGINE_STATE) && !plan.candidate_bytes);
 fixture();for(u32 s=0;s<2;++s)source[6+s*165+39+2*21+POLARIS_REG_GRPH_ENABLE]=1;
 CHECK(decode() && plan.unresolved_pipes==4 && !plan.candidate_bytes);
 fixture();PolarisInventoryIo io;init_io(&io);
 output[0]=0x1234;CHECK(!polaris_inventory_collect(&boot,&bar,&io,output,output) && output[0]==0x1234);
 CHECK(!polaris_inventory_collect(&boot,&bar,&io,(u32*)&boot,&attempts) && boot.framebuffer_base==0x50000000);
 CHECK(!polaris_inventory_collect(0,&bar,&io,output,&attempts) && !attempts && zero(output,sizeof(output)));
 u32 original=source[0];CHECK(!polaris_inventory_decode(&boot,&bar,source,rom,0x1D000,(PolarisMemoryPlan*)source) && source[0]==original);
 PolarisInventoryRead selector;CHECK(!polaris_inventory_select(342,&selector) && zero(&selector,sizeof(selector)) && !polaris_inventory_select(~0U,&selector));
 /* Independent Python zlib/struct oracles over explicit LE words. */
 k_memset(output,0,sizeof(output));CHECK(polaris_inventory_crc(output)==0xB57229AFU && !polaris_inventory_crc(0));
 for(u32 i=0;i<342;++i)output[i]=i;
 CHECK(polaris_inventory_crc(output)==0x4BAE6ABFU);
 for(u32 i=0;i<342;++i){output[i]^=1;CHECK(polaris_inventory_crc(output)!=0x4BAE6ABFU);output[i]^=1;}
 return true;
}

bool polaris_inventory_record_test(void){
 PolarisInventoryRecord record,copy;
 PolarisInventoryRecordInfo info;
 PolarisInventoryRecordChunk chunk,again;
 u32 values[POLARIS_INVENTORY_LOADS];
 k_memset(&record,0,sizeof(record));for(u32 n=0;n<342;++n)values[n]=n;
 CHECK(!polaris_inventory_record_info(&record,&info) && zero(&info,sizeof(info)));
 CHECK(!polaris_inventory_record_chunk(&record,0,&chunk) && zero(&chunk,sizeof(chunk)));
 CHECK(!polaris_inventory_record_publish(0,values,342));
 CHECK(!polaris_inventory_record_publish(&record,0,342));
 CHECK(!polaris_inventory_record_publish(&record,values,341));
 CHECK(!polaris_inventory_record_publish(&record,values,343));
 CHECK(!polaris_inventory_record_publish(&record,record.words,342));
 CHECK(zero(&record,sizeof(record)) && polaris_inventory_record_publish(&record,values,342));
 CHECK(polaris_inventory_record_info(&record,&info) && info.words==342 && info.chunks==22 && info.crc==0x4BAE6ABF);
 CHECK(!polaris_inventory_record_publish(&record,values,342));
 k_memcpy(&copy,&record,sizeof(copy));CHECK(!polaris_inventory_record_info(&copy,&info));
 CHECK(!polaris_inventory_record_info(&record,(PolarisInventoryRecordInfo*)record.words));
 CHECK(!polaris_inventory_record_chunk(&record,0,(PolarisInventoryRecordChunk*)record.words));
 CHECK(!polaris_inventory_record_info(0,&info) && !polaris_inventory_record_info(&record,0));
 CHECK(!polaris_inventory_record_chunk(0,0,&chunk) && !polaris_inventory_record_chunk(&record,0,0));
 for(u32 n=0;n<22;++n){
  u32 index=21-n,count=index==21?6:16;
  CHECK(polaris_inventory_record_chunk(&record,index,&chunk) && chunk.index==index && chunk.count==count && chunk.record_crc==0x4BAE6ABF);
  CHECK(polaris_inventory_record_chunk(&record,index,&again));
  for(usize byte=0;byte<sizeof(chunk);++byte)CHECK(((u8*)&chunk)[byte]==((u8*)&again)[byte]);
  for(u32 word=0;word<16;++word)CHECK(chunk.words[word]==(word<count?index*16+word:0));
 }
 CHECK(!polaris_inventory_record_chunk(&record,22,&chunk) && zero(&chunk,sizeof(chunk)));
 CHECK(!polaris_inventory_record_chunk(&record,~0U,&chunk) && zero(&chunk,sizeof(chunk)));
 for(u32 n=0;n<342;++n){
  record.words[n]^=1U;
  CHECK(!polaris_inventory_record_info(&record,&info) && zero(&info,sizeof(info)));
  CHECK(!polaris_inventory_record_chunk(&record,n/16,&chunk) && zero(&chunk,sizeof(chunk)));
  record.words[n]^=1U;
 }
 record.crc^=1U;CHECK(!polaris_inventory_record_info(&record,&info));record.crc^=1U;
 record.published=false;CHECK(!polaris_inventory_record_info(&record,&info));record.published=true;
 record.self=0;CHECK(!polaris_inventory_record_info(&record,&info));record.self=&record;
 CHECK(polaris_inventory_record_info(&record,&info) && info.crc==0x4BAE6ABF);
 u32 index;
 CHECK(polaris_inventory_record_index("0",&index) && !index);
 CHECK(polaris_inventory_record_index("21",&index) && index==21);
 const char *bad[]={0,"","00","01","22","-1","+1","1 "," 1","1x","4294967296","99999999999999999999999"};
 for(u32 n=0;n<sizeof(bad)/sizeof(*bad);++n)CHECK(!polaris_inventory_record_index(bad[n],&index) && !index);
 CHECK(!polaris_inventory_record_index("1",0));return true;
}
