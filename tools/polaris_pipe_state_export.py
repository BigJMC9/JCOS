#!/usr/bin/env python3
"""Export the retained 84-word pipe power/update record through RAM-only queries."""
import argparse,binascii,hashlib,json,re,struct
from pathlib import Path
from polaris_surface_export import Connection as BaseConnection
WORDS=84
FRAME=re.compile(rb'^POLARIS_PIPE_STATE_DATA V1 WORDS=84 CRC32=0x([0-9A-Fa-f]{1,8})\r?\nDATA=([0-9A-F]{672})\r?\nEND_POLARIS_PIPE_STATE_DATA\r?$',re.M)
def parse(raw):
 matches=FRAME.findall(raw)
 if len(matches)!=1 or raw.count(b'POLARIS_PIPE_STATE_DATA V1 ')!=1:raise ValueError('missing,damaged or ambiguous pipe-state record')
 crc,text=matches[0];data=struct.pack('<84I',*[int(text[n:n+8],16) for n in range(0,len(text),8)])
 if binascii.crc32(data)!=int(crc,16):raise ValueError('pipe-state CRC mismatch')
 return data
class Connection(BaseConnection):
 COMMAND=re.compile(r'polaris-pipe-state-data')
def export(request,output,attempts=3):
 if attempts not in range(1,4):raise ValueError('attempt limit must be1..3')
 output=Path(output);output.mkdir(parents=True,exist_ok=False);journal=[]
 def get():
  for n in range(attempts):
   at=len(journal);entry={'command':'polaris-pipe-state-data','attempt':n+1}
   (output/f'{at:03d}.tx').write_bytes(b'polaris-pipe-state-data\n')
   try:
    raw=request('polaris-pipe-state-data');(output/f'{at:03d}.rx').write_bytes(raw);entry['received_bytes']=len(raw)
    result=parse(raw)
   except (ValueError,OSError) as error:entry['error']=str(error)
   else:
    entry['verified']=True;journal.append(entry);(output/'attempts.json').write_text(json.dumps(journal,indent=2)+'\n');return result
   journal.append(entry);(output/'attempts.json').write_text(json.dumps(journal,indent=2)+'\n')
  raise ValueError('RAM query exhausted;no GPU retry')
 try:
  first=get();second=get()
  if first!=second:raise ValueError('retained record changed between queries')
  v=dict(result='PASS_CHECKED_RETAINED_PIPE_STATE_RAM',bytes=len(first),words=84,crc32=f'{binascii.crc32(first):08x}',sha256=hashlib.sha256(first).hexdigest(),queries=len(journal),gpu_reads_requested=0,reconstructed_words=0,limits='CRC detects damage;not authentication,power qualification,ownership or completion')
  (output/'pipe-state.bin').write_bytes(first);(output/'verified.json').write_text(json.dumps(v,indent=2)+'\n');return v
 except Exception as error:
  (output/'failure.json').write_text(json.dumps(dict(error=str(error),queries=len(journal)),indent=2)+'\n');raise
def main():
 p=argparse.ArgumentParser(description=__doc__);e=p.add_mutually_exclusive_group(required=True);e.add_argument('--port');e.add_argument('--tcp-port',type=int)
 p.add_argument('--tcp-host',default='127.0.0.1');p.add_argument('--timeout',type=float,default=3);p.add_argument('--output',required=True,type=Path);a=p.parse_args()
 if not 0<a.timeout<=30 or (a.tcp_port is not None and not 0<a.tcp_port<65536):p.error('invalid timeout or port')
 if a.output.exists():p.error('output directory already exists')
 c=Connection(a)
 try:print(json.dumps(export(c.request,a.output),indent=2))
 finally:c.io.close()
if __name__=='__main__':main()
