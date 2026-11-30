#!/usr/bin/env python3
"""Check pinned VGA/viewport definitions and reservation inputs;no ownership proof."""
import argparse,hashlib,json,re
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parent.parent;v=json.loads((r/'docs/POLARIS_RESERVATION_REVIEW.json').read_text())
for s in v['sources']:
 assert hashlib.sha256((a.source_dir/s['file']).read_bytes()).hexdigest()==s['sha256'],s['file']
def define(file,name):
 text=(a.source_dir/file).read_text();m=re.search(r'^\s*#define\s+'+name+r'\s+(0x[0-9A-Fa-f]+|\d+)\b',text,re.M);assert m,name
 return int(m[1],0)
for name,dword,byte in [('mmD1VGA_CONTROL',0xCC,0x330),('mmVIEWPORT_SIZE',0x1B5D,0x6D74)]:
 assert define('dce_11_2_d.h',name)==dword and dword*4==byte
for name,value in [('D1VGA_CONTROL__D1VGA_MODE_ENABLE_MASK',1),('D1VGA_CONTROL__D1VGA_MODE_ENABLE__SHIFT',0),('VIEWPORT_SIZE__VIEWPORT_HEIGHT_MASK',0x3FFF),('VIEWPORT_SIZE__VIEWPORT_WIDTH_MASK',0x3FFF0000),('VIEWPORT_SIZE__VIEWPORT_HEIGHT__SHIFT',0),('VIEWPORT_SIZE__VIEWPORT_WIDTH__SHIFT',16)]:
 assert define('dce_11_2_sh_mask.h',name)==value,name
header=(a.source_dir/'amdgpu.h').read_text()
assert re.search(r'#define\s+AMDGPU_VBIOS_VGA_ALLOCATION\s+\(9\s*\*\s*1024\s*\*\s*1024\)',header)
source=(a.source_dir/'gmc_v8_0.c').read_text();body=source.split('static unsigned int gmc_v8_0_get_vbios_fb_size(')[1].split('\n}')[0]
for token in ['RREG32(mmD1VGA_CONTROL)','D1VGA_MODE_ENABLE','AMDGPU_VBIOS_VGA_ALLOCATION','RREG32(mmVIEWPORT_SIZE)','VIEWPORT_HEIGHT','VIEWPORT_WIDTH','4);']:assert token in body,token
gmc=(a.source_dir/'amdgpu_gmc.c').read_text()
for token in ['amdgpu_gmc_get_vbios_allocations','get_vbios_fb_size','stolen_vga_size','stolen_extended_size','AMDGPU_VBIOS_VGA_ALLOCATION']:assert token in gmc,token
ttm=(a.source_dir/'amdgpu_ttm.c').read_text()
for token in ['amdgpu_ttm_fw_reserve_vram_init','amdgpu_ttm_drv_reserve_vram_init','amdgpu_bo_create_kernel_at','stolen_vga_size','stolen_extended_size']:assert token in ttm,token
h=(r/'kernel/polaris_reservation.h').read_text();c=(r/'kernel/polaris_reservation.c').read_text()
assert '#define POLARIS_RESERVATION_LOADS 24U' in h and '#define POLARIS_VGA_CONTROL_BYTE 0x330U' in h and '#define POLARIS_VIEWPORT_SIZE_BYTE 0x6D74U' in h
assert 'POLARIS_RESERVE_NO_OWNERSHIP|POLARIS_RESERVE_NO_DEVICE_COMPLETION' in c
assert v['policy']['minimum_low_exclusion_bytes']==9*1024*1024 and v['policy']['candidate_alignment_bytes']==16*1024*1024
atom=re.sub(r'\s+','',(a.source_dir/'atombios.h').read_text())
for fact in ['If(ulStartAddrUsedByFirmware!=0)',
 'FBAccessAreaOffset=ulStartAddrUsedByFirmware-usFBUsedbyDrvInKB;',
 'if(FB_Size<=2Gb)', 'FBAccessAreaOffset=FB_Size-usFBUsedbyDrvInKB;',
 'FBAccessAreaOffset=Aper_Size-usFBUsedbyDrvInKB',
 'CAILneedstoclaimanreservedareadefinedbyFBAccessAreaOffsetandusFBUsedbyDrvInKBinnonVGAcase.',
 'changeverionto1.5,whenallowdrivertoallocatethevramareaforcommandtableaccess.']:
 assert fact in atom,fact
rules=v['policy']['driver_access_exclusion']
assert rules['table_revision']=='1.5' and rules['installed_threshold_bytes']==0x80000000
assert rules['rounding']=='outward to4096-byte pages;sort/merge all three exclusions;largest16MiB-aligned gap'
assert rules['live_placement_proven']==False and rules['scratch_blocker_retained']==True
assert not v['physical_allocator_provider']
print('PINNED POLARIS RESERVATION AUDIT: PASS;seven source hashes;DCE11.2 offsets/masks;ATOM1.5 Note3 placement branches;upstream sizing/JAOS policy;physical allocation blocked')
