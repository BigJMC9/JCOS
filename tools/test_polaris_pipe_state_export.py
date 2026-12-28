"""Independent CRC/framing/transport tests for the retained pipe-state record."""
import binascii, socket, struct, subprocess, tempfile, threading
from pathlib import Path
from types import SimpleNamespace
from polaris_pipe_state_export import Connection, export, parse
def run(exe,output):
 output=Path(tempfile.mkdtemp(prefix='pipe-transfers-',dir=output))
 data=struct.pack('<84I',*range(84));crc=binascii.crc32(data)
 row=subprocess.check_output([str(exe),'--record'],text=True).strip().split()
 assert len(row)==2 and int(row[0],16)==crc
 assert row[1]==''.join(f'{n:08X}' for n in range(84))
 def frame(raw=data):
  text=''.join(f'{n:08X}' for n in struct.unpack('<84I',raw))
  return f'POLARIS_PIPE_STATE_DATA V1 WORDS=84 CRC32=0x{binascii.crc32(raw):X}\r\nDATA={text}\r\nEND_POLARIS_PIPE_STATE_DATA\r\nJA:/> '.encode()
 good=frame();assert parse(good)==data
 for n in range(84):
  start=good.index(b'DATA=')+5+n*8
  damaged=good[:start]+f'{n^1:08X}'.encode()+good[start+8:]
  try:parse(damaged)
  except ValueError:pass
  else:raise AssertionError(f'accepted corrupted word {n}')
 cases=['normal','drop','truncate','bitflip','duplicate','wrong-count','exhaust','empty','changed']
 for case in cases:
  calls=[];target=output/case
  def request(command):
   calls.append(command);assert command=='polaris-pipe-state-data'
   if case in ['exhaust','empty']:return b''
   if case=='changed' and len(calls)==2:return frame(struct.pack('<84I',*range(1,85)))
   if len(calls)==1:
    if case=='drop':return b''
    if case=='truncate':return good[:-50]
    if case=='bitflip':return good.replace(b'DATA=00000000',b'DATA=00000001')
    if case=='duplicate':return good+good
    if case=='wrong-count':return good.replace(b'WORDS=84',b'WORDS=83')
   return good
  fail=case in ['exhaust','empty','changed']
  try:result=export(request,target)
  except ValueError:
   assert fail and not (target/'pipe-state.bin').exists() and (target/'failure.json').exists(),case
  else:
   assert not fail and (target/'pipe-state.bin').read_bytes()==data,case
   assert result['queries']==(2 if case=='normal' else 3)
   assert result['gpu_reads_requested']==result['reconstructed_words']==0
  before=(target/'attempts.json').read_bytes()
  try:export(request,target)
  except FileExistsError:pass
  else:raise AssertionError('overwrote evidence')
  assert (target/'attempts.json').read_bytes()==before and len(calls)<=3
 with socket.socket() as listener:
  listener.bind(('127.0.0.1',0));listener.listen();listener.settimeout(10);errors=[]
  def serve():
   try:
    with listener.accept()[0] as peer:
     peer.settimeout(10);pending=b''
     for _ in range(2):
      while b'\n' not in pending:
       part=peer.recv(128)
       if not part:raise EOFError('closed mid-query')
       pending+=part
      command,pending=pending.split(b'\n',1);assert command==b'polaris-pipe-state-data'
      for n in range(0,len(good),7):peer.sendall(good[n:n+7])
   except Exception as error:errors.append(error)
  server=threading.Thread(target=serve);server.start()
  connection=Connection(SimpleNamespace(port=None,tcp_host='127.0.0.1',tcp_port=listener.getsockname()[1],timeout=2))
  try:
   export(connection.request,output/'tcp-fragments')
   for bad in ['polaris-pipe-state','polaris-pipe-state-data 0','reboot','polaris-inventory-data','polaris-pipe-state-data\nreboot']:
    try:connection.request(bad)
    except ValueError:pass
    else:raise AssertionError('non-RAM command accepted')
  finally:connection.io.close()
  server.join(10);assert not server.is_alive() and not errors,errors
 print('POLARIS PIPE RAM EXPORT: PASS;independent CRC;84 corruptions;9 transfer cases;two matching records;bounded RAM retry;fragmented TCP;strict query;no reconstruction')
