import sys,pathlib
from playwright.sync_api import sync_playwright
p=pathlib.Path(__file__).resolve().parents[1]/'controller.html'
mock="""window.out=[]
let mockReader
window.inject=l=>mockReader.enqueue(new TextEncoder().encode(l+'\\n'))
Object.defineProperty(navigator,'serial',{value:{requestPort:async options=>(window.requestedPorts=options.filters,{
 open:async options=>{window.openedBaud=options.baudRate},close:async()=>{},
 writable:new WritableStream({write(a){out.push(new TextDecoder().decode(a).trim())}}),
 readable:new ReadableStream({start(c){mockReader=c}})
})}})
"""
sample="""BIND 000000000000000000000000000000000000000000000000000000
MOTION mode=1 mouse=420 gyro=32 accel=1 ix=0 iy=0 swap=1 moves=3067 pointer=2293 desk=5282 rotation=990 x=0 y=0 vx=0 vy=0
HID-K saved=0 conn=0 enc=0 ready=0 sub=0 rx=0 bad=0 muted=0 gain=44 busy=0
HID-M saved=1 conn=1 enc=1 ready=1 sub=2 rx=3225 bad=0 muted=0 gain=44 busy=0
C3-R v1.0 adv=0 bond=1 conn=1 h=4 enc=1 stream=1 us=5000 sent=28166 drop=0 sub=1 paced=147919 enabled=1 dual=2
C3-L v1.0 adv=0 bond=1 conn=1 h=3 enc=1 stream=1 us=5000 sent=27381 drop=0 sub=1 paced=139048 enabled=1 dual=2"""
with sync_playwright() as w:
 b=w.chromium.launch(channel='msedge',headless=True)
 t=b.new_page(viewport={'width':1366,'height':768})
 t.set_default_timeout(2500)
 errors=[]
 t.on('pageerror',lambda e:(print('ERROR',str(e)),errors.append(e)))
 t.add_init_script(mock)
 t.goto(p.as_uri())
 assert t.title()=='TwinJoy · 双手柄控制台'
 assert t.inner_text('.brand')=='TwinJoy'
 assert t.inner_text('#open')=='连接设备'
 assert 'ESP32' not in t.inner_text('body')
 # The title carries connection notices without moving the dashboard.
 for width in (320,390,768,820,1200,1366):
  t.set_viewport_size({'width':width,'height':768})
  top=t.locator('#hero').bounding_box()['y']
  for msg in ('','正在读取固件配置…','正在回连，请停留在「更改握法／顺序」。两侧就绪后自动按 L\u00a0+\u00a0R。',''):
   t.evaluate('s=>notice(s)',msg)
   assert t.locator('#hero').bounding_box()['y']==top,width
   if msg:
    assert t.evaluate("""()=>{const n=$('notice'),a=$('heading').getBoundingClientRect(),b=n.getBoundingClientRect()
     return b.left>a.right && b.top<a.bottom && b.bottom>a.top && n.scrollHeight<=n.clientHeight && n.scrollWidth<=n.clientWidth}"""),width
 print('PASS inline connection notices without layout shift')
 t.click('#open')
 t.wait_for_function("window.out.includes('?')")
 assert t.evaluate('openedBaud')==115200
 t.evaluate('l=>inject(l)',sample)
 t.wait_for_timeout(130)
 assert t.inner_text('#usb')=='ESP32-C3 已连接'
 assert t.evaluate('requestedPorts.map(f=>[f.usbVendorId,f.usbProductId])')==[[0x303a,0x1001],[0x1a86,0x55d3]]
 assert t.inner_text('#version')=='固件 v1.0'
 assert t.is_visible('#modeTip') and 'C3 模拟的手柄可能与 Switch 2 短暂断开' in t.inner_text('#modeTip')
 assert '恢复为「在线」' in t.inner_text('#modeTip')
 t.set_viewport_size({'width':390,'height':844})
 t.set_viewport_size({'width':1366,'height':768})
 assert not errors


 do=t.evaluate
 def cmd(s):
  t.wait_for_timeout(45)
  sent=do('out.filter(a=>a!=="?"&&a!=="VIEW")')
  assert s in sent,(s,sent)
 def reset():
  do('out.length=0')
 def frames():
  return do('out.filter(a=>a.startsWith("D "))')
 def stick(i):
  box=t.locator('#stick'+str(i)).bounding_box()
  return box['x']+box['width']/2,box['y']+box['height']/2
 def drag(i,x,y,keep=False):
  a,b=stick(i);t.mouse.move(a,b);t.mouse.down()
  t.mouse.move(a+x,b+y,steps=6);t.wait_for_timeout(60)
  if not keep:t.mouse.up()
  t.wait_for_timeout(45)
 reset()
 t.keyboard.press('j');cmd('D 0 0 0 2 0 0')
 t.wait_for_timeout(60);assert frames()[-1]=='D 0 0 0 0 0 0'
 t.focus('#nmg')
 t.keyboard.press('F8');cmd('MODE 2')
 t.keyboard.press('F9');cmd('CENTER')
 t.keyboard.press('F6');cmd('MODE 0')
 t.keyboard.press('F7');cmd('MODE 1')
 t.click('#hero header')
 for key,name in [('3','MODE 2'),('4','CENTER'),('1','MODE 0'),('2','MODE 1')]:
  reset();t.keyboard.press(key);cmd(name)
 reset()
 t.focus('#nmg');t.keyboard.press('j');t.wait_for_timeout(65);assert not frames()
 t.click('#hero header');t.keyboard.press('Escape')
 t.keyboard.press('j');t.wait_for_timeout(65);assert not frames()
 t.click('#kb');t.keyboard.press('k');cmd('D 0 0 0 1 0 0')
 t.wait_for_timeout(100)
 print('PASS immediate game shortcuts, numeric focus, keyboard pause, F6-F9 and digits')
 # All eight transitions happen in one JS turn while the first write is pending.
 reset()
 do("""()=>{
  parse('KEYS R depth=0 queued=8 sent=8 overflow=0 aborted=0 active=0')
  for(let i=0;i<8;i++)for(const k of ['keydown','keyup'])
   window.dispatchEvent(new KeyboardEvent(k,{key:'j',code:'KeyJ'}))
 }""")
 t.wait_for_function('!sending&&!queue.length')
 assert frames()==['D 0 0 0 2 0 0','D 0 0 0 0 0 0']*8,frames()
 reset()
 t.keyboard.down('j');t.keyboard.down('k');t.keyboard.up('j');t.keyboard.up('k')
 t.wait_for_function('!sending&&!queue.length')
 masks=[int(f.split()[4],16) for f in frames()]
 assert [n for i,n in enumerate(masks) if not i or masks[i-1]!=n]==[2,3,1,0]
 reset()
 t.keyboard.down('j');do("releaseInput()");t.keyboard.up('j');cmd('KEYS STOP')
 assert do("!down.size&&!held.size&&!had")
 do("keyStats={};$('keyStats').hidden=true")
 print('PASS queued keyboard edges, chords, focus reset and legacy fallback')
 reset()
 drag(7,115,0)
 assert 'D 0 1500 0 0 0 0' in frames() and frames()[-1]=='D 0 0 0 0 0 0',frames()
 assert not any('80 ' in f for f in frames())
 reset()
 drag(15,-95,-95,True)
 assert frames()[-1]=='D 0 0 0 0 -1061 1061',frames()
 do("inject('VIEW 0 0 0 0 0 0 0 0 32768 0 0 0')")
 t.wait_for_timeout(60)
 assert t.get_attribute('#stick15','transform')!='translate(0 0)'
 t.mouse.up();t.wait_for_timeout(80)
 assert frames()[-1]=='D 0 0 0 0 0 0'
 assert t.get_attribute('#stick15','transform')=='translate(0 0)'
 reset()
 drag(7,0,21)
 assert any(-1400<int(v.split()[3])<-200 for v in frames()),frames()
 reset()
 t.click('#stick7');cmd('D 80 0 0 0 0 0')
 t.wait_for_timeout(110);reset()
 t.click('#stick15');cmd('D 0 0 0 80 0 0')
 t.wait_for_timeout(110);reset()
 t.keyboard.down('w')
 drag(15,150,0,True)
 assert frames()[-1]=='D 0 0 1350 0 1500 0',frames()
 do("window.dispatchEvent(new Event('blur'))");t.wait_for_timeout(40)
 assert frames()[-1]=='D 0 0 0 0 0 0' and do('!drags.size')
 t.mouse.up();t.keyboard.up('w');do("window.dispatchEvent(new Event('focus'))")
 reset()
 drag(7,100,0,True)
 do("document.querySelector('[data-key=\"7\"]').dispatchEvent(new PointerEvent('pointercancel',{pointerId:drags.get(7).id}))")
 t.mouse.up();t.wait_for_timeout(70)
 assert frames()[-1]=='D 0 0 0 0 0 0' and do('!drags.size')
 a,bottom=stick(15)
 t.mouse.move(a,bottom);t.mouse.down(button='right')
 t.wait_for_timeout(150)
 assert frames()[-1]=='D 0 0 0 80 0 0'
 t.mouse.up(button='right');t.wait_for_timeout(80)
 assert frames()[-1]=='D 0 0 0 0 0 0'
 reset()
 t.click('#m1');t.keyboard.press('Enter');cmd('D 0 0 0 40 0 0')
 t.wait_for_timeout(85)
 t.click('#mapEdit')
 t.click('#stick7')
 assert t.locator('#dialog').is_visible()
 t.click('#cancel');t.click('#mapEdit')
 print('PASS left/right drag, proportional output, diagonal clamp, click, release, focus loss, cancellation')
 reset()

 t.click('#m2');cmd('MODE 2')
 t.click('#center');cmd('CENTER')
 t.click('#nav [data-go=scope]')
 do("inject('VIEW 8 700 400 2 0 0 50 10 32768 0 0 0')")
 t.wait_for_timeout(80)
 assert '50' in t.inner_text('#sample')
 assert t.locator('[data-key="8"].press').count()==1
 t.click('#nav [data-go=home]')
 t.click('#m0');cmd('MODE 0')
 assert do("pcMode==='kb'")
 t.keyboard.down('j');t.keyboard.down('w');cmd('D 0 0 1350 2 0 0');t.keyboard.up('j');t.keyboard.up('w');t.keyboard.press('Escape');cmd('D 0 0 0 0 0 0')
 t.click('[data-key="8"]');cmd('D 0 0 0 2 0 0')
 t.keyboard.press('F7');cmd('MODE 1')
 t.click('#regroup');cmd('LR')
 t.click('#nav [data-go=keys]');t.select_option('#mapping select:first-of-type >> nth=2',value='9')
 cmd('BIND 000009'+'0'*48)
 t.click('[data-source="2"]')
 t.locator('#mapping button').nth(8).click()
 t.keyboard.press('p')
 assert do("pc.codes[8]")== 'KeyP'
 t.click('#nav [data-go=profiles]')
 t.fill('#profileName','测试方案');t.click('#create button')
 t.click('#list button:first-of-type')
 t.click('#save');cmd('SAVE')
 do("inject('MOTION_SAVE ESP_OK')");t.wait_for_timeout(80)
 assert not do('dirty')
 t.click('#nav [data-go=ble]');t.click('#scan');cmd('SCAN')
 do("inject('DEVICE 4 -36 962 Test mouse\\nHID SCAN END')");t.click('#linkM');cmd('LINK M 4')
 do("inject('HID rescheduling console')")
 t.wait_for_function("document.querySelector('#hint').textContent.includes('自动回连')")
 t.click('#mute2');cmd('MUTE')
 t.click('#open')
 t.wait_for_timeout(50)
 assert not do('online')
 assert not errors
 print('PASS mock')
 t.click('#open')
 t.evaluate('l=>inject(l)',sample)
 t.wait_for_timeout(100)
 assert do("online && ready.L && ready.R")
 t.click('#nav [data-go=home]')
 t.click('#mapEdit')
 t.click('[data-key="10"]')
 t.select_option('#dialog select',value='2')
 t.click('#ok')
 cmd('BIND 00000b'+'0'*48)
 t.click('#mapEdit')
 t.evaluate("inject('C3-R v1.0 bond=1 conn=0 enc=0 stream=0 sub=0 enabled=0')")
 t.wait_for_timeout(50)
 assert t.is_disabled('#m2')
 t.click('#open')
 t.click('#open')
 t.evaluate('l=>inject(l)',sample.partition('\n')[2].replace("v1.0","v0.9"))
 t.wait_for_timeout(100)
 assert do('online && !extended')
 t.click('#m2')
 t.click('#nav [data-go=keys]')
 t.click('[data-source="0"]')
 assert t.locator('#mapping select').first.is_disabled()
 t.click('#open')
 assert not errors
 print('PASS reconnect + quick mapping + single hand + v0.9 fallback')

 t.click('#nav [data-go=home]')
 for chip in ['C3','C6','S3']:
  t.click('#open')
  t.evaluate('l=>inject(l)',sample.replace('C3-',chip+'-').replace('v1.0','v1.2').replace('BIND ','BIND 0000'))
  t.wait_for_timeout(100)
  assert t.inner_text('#usb')=='ESP32-'+chip+' 已连接'
  assert t.is_visible('#modeTip')
  assert t.inner_text('#version')=='固件 v1.2' and do('boardInputs===29')
  expected='可能与 Switch 2 短暂断开' if chip=='C3' else '通常会与 Switch 2 保持连接'
  assert chip+' 模拟的手柄'+expected in t.inner_text('#modeTip')
  for i in [2,0,1]:
   t.click('#m'+str(i))
   assert t.get_attribute('#m'+str(i),'aria-pressed')=='true'
   assert expected in t.inner_text('#modeTip') and '蓝牙通道' not in t.inner_text('#modeTip')
  assert t.inner_text('.brand')=='TwinJoy'
  t.click('#open')
  t.wait_for_timeout(60)
  assert 'ESP32' not in t.inner_text('body')
  assert t.is_hidden('#modeTip') and not t.text_content('#modeTipText')
 assert not errors
 print('PASS model labels, mode hints, BLE recovery and disconnect cleanup')

 t.click('#open')
 modern=sample.replace('v1.0','v1.1').replace('BIND ','BIND 0000')
 t.evaluate('l=>inject(l)',modern)
 t.wait_for_timeout(150)
 assert do('extended && boardInputs===29')
 assert do("(()=>{let p={codes:[...codes.slice(0,20)]};p.codes[2]='KeyV';upgradePC(p);return p.codes[2]==='KeyV' && p.codes[21]==='KeyB'})()")
 t.click('#nav [data-go=home]')
 if not do('keyboardWanted'):t.click('#kb')
 # Right and left rail targets share masks but occupy separate halves.
 for i,k,l,r in [(20,'v','8000','0'),(21,'b','4000','0'),(16,'z','0','8000'),(17,'x','0','4000')]:
  for method in ['click','key']:
   reset()
   if method=='key':t.keyboard.press(k)
   else:t.click('[data-key="'+str(i)+'"]')
   cmd('D '+l+' 0 0 '+r+' 0 0')
   t.wait_for_timeout(100)
   assert frames()[-1]=='D 0 0 0 0 0 0'
  do('l=>inject(l)','VIEW '+str(int(l,16))+' 0 0 '+str(int(r,16))+' 0 0 0 0 32768 0 0 0')
  t.wait_for_timeout(50)
  assert do("Array.from(document.querySelectorAll('.rail.press')).map(b=>+b.dataset.key)")==[i]
 t.keyboard.down('v');t.keyboard.down('b');cmd('D c000 0 0 0 0 0')
 t.keyboard.up('v');t.keyboard.up('b');t.wait_for_timeout(80)

 t.click('#mapEdit')
 t.click('[data-key="20"]');t.select_option('#dialog select',value='0');t.click('#ok');cmd('BIND 16'+'0'*56)
 t.click('[data-key="21"]');t.select_option('#dialog select',value='1');t.click('#ok');cmd('BIND 1617'+'0'*54)
 t.click('#mapEdit')
 t.click('#nav [data-go=keys]')
 t.click('[data-source="1"]')
 assert t.locator('#mapping select').count()==22
 t.locator('#mapping select').nth(20).select_option('23');cmd('BIND 1617'+'0'*50+'1700')
 t.locator('#mapping select').nth(21).select_option('21');cmd('BIND 1617'+'0'*50+'1715')
 t.click('[data-source="2"]')
 assert t.locator('#mapping button').count()==22
 t.locator('#mapping select').first.select_option('22')
 assert do("mouseTarget(pc.mouse[0],0)===20 && mouseTarget(17,0)===16 && destIndex(23)===21")
 t.locator('#mapping button').nth(21).click();t.keyboard.press('m')
 t.click('#nav [data-go=home]')
 t.keyboard.press('m');cmd('D 4000 0 0 0 0 0')
 assert do("(()=>{let p={codes:[...codes.slice(0,20)]};p.codes[0]='KeyV';p.codes[3]='KeyP';upgradePC(p);return p.codes[0]==='KeyV' && p.codes[3]==='KeyP' && new Set(p.codes).size===25})()")
 print('PASS v1.1 left/right buttons, independent masks, direct bindings, override, keyboard migration')

 assert not errors
 t.click('#open')
 # A deliberate selection before opening serial takes precedence over NVS.
 def state(g):
  lines=modern.replace('v1.1','v1.3').replace('C3-','C6-').splitlines()
  for n,side in [(-1,'LEFT'),(-2,'RIGHT')]:
   if g not in (side,'BOTH'):
    for k in ['enabled','conn','enc','stream','sub']:lines[n]=lines[n].replace(k+'=1',k+'=0')
  do('l=>inject(l)','GRIP '+g+' saved='+g+' state=idle\n'+'\n'.join(lines))
  t.wait_for_timeout(120)
 def choose(g):t.click('[data-grip-choice='+g+']')
 choose('LEFT')
 assert t.is_hidden('#modeCard') and t.is_visible('#leftKeys')
 t.click('#open');reset();state('BOTH');cmd('GRIP LEFT')
 for g in ('LEFT','RIGHT','BOTH'):
  if g!='LEFT':choose(g);cmd('GRIP '+g)
  state(g)
  assert do("gripReady()&&!pendingGrip&&nativeGrip")
  assert do("grip")==g and t.get_attribute('[data-grip-choice='+g+']','aria-pressed')=='true'
  assert t.is_visible('#stick7')==(g!='RIGHT') and t.is_visible('#stick15')==(g!='LEFT')
  assert t.is_visible('#modeCard')==(g!='LEFT') and t.is_visible('#right')==(g!='LEFT')
  assert t.is_visible('#left')==(g!='RIGHT') and t.locator('.rail').count()==(4 if g=='BOTH' else 2)
  reset();choose(g);state(g)
  assert not do("out.some(c=>/^(GRIP |REGROUP|LR|SLL|SLR)/.test(c))")
  if g!='BOTH':
   drag(7 if g=='LEFT' else 15,110,0)
   assert ('D 0 0 -1500 0 0 0' if g=='LEFT' else 'D 0 0 0 0 0 1500') in frames(),frames()
   t.click('#nav [data-go=keys]');t.click('[data-source="2"]')
   assert t.locator('#mapping button').count()==(10 if g=='LEFT' else 12)
   t.locator('#mapping button').first.click();t.keyboard.press('Escape')
   t.click('#nav [data-go=home]')
  t.click('#regroup');cmd('REGROUP')
  t.set_viewport_size({'width':360,'height':800})
  assert do("document.documentElement.scrollWidth<=360")
  t.set_viewport_size({'width':1366,'height':768})
 reset()
 for phase,count,hint in [('holding',1,'第 1 次'),('retry',1,'第 2 次'),('holding',2,'第 2 次'),('retry',2,'第 3 次'),('holding',3,'第 3 次'),('idle',3,'已尝试 3 次'),('retry',3,'第 4 次'),('holding',6,'第 6 次'),('idle',6,'已尝试 6 次')]:
  line='GRIP BOTH saved=BOTH state='+phase+' attempt='+str(count)+' feedback=0'
  do('l=>inject(l)',('CHORD BOTH\n' if phase=='holding' else '')+line)
  t.wait_for_function("hint=>$('gripStatus').textContent.includes(hint)",arg=hint)
  assert t.is_disabled('#regroup')==(phase!='idle')
 assert not do("out.some(c=>/^(GRIP |REGROUP|LR|SLL|SLR)/.test(c))")
 print('PASS v1.8 L+R retries are firmware-only and the page tracks attempts 1 through 6')
 assert t.is_hidden('#confirmLabel')
 do("inject('GRIP BOTH saved=BOTH state=waiting attempt=0 feedback=0 auto_a=1 a_sent=0 rebuilt=1')")
 t.wait_for_function("gripRebuilt&&$('gripStatus').textContent.includes('重新连接双手柄')")
 assert t.is_disabled('#regroup')
 assert not do("out.some(c=>/^(GRIP |REGROUP|LR|SLL|SLR)/.test(c))")
 reset()
 def report(g='BOTH',phase='idle',enabled=1,sent=0):
  do('l=>inject(l)',f'GRIP {g} saved={g} state={phase} attempt=1 feedback=0 auto_a={enabled} a_sent={sent}')
  t.wait_for_function('v=>grip===v[0]&&gripState===v[1]&&autoA===!!v[2]&&aSent===!!v[3]',arg=[g,phase,enabled,sent])
 report()
 assert t.is_checked('#autoA') and t.is_visible('#autoA')
 t.click('#autoA');cmd('AUTO_A 0')
 assert t.is_disabled('#autoA')
 do("inject('AUTO_A_OK 0')")
 t.wait_for_function('autoA===false&&autoPending===null')
 report(enabled=0)
 assert not t.is_checked('#autoA')
 t.click('#autoA');cmd('AUTO_A 1')
 do("inject('AUTO_A_ERR TEST')")
 t.wait_for_function('autoPending===null')
 assert not t.is_checked('#autoA')
 t.click('#autoA')
 do("inject('AUTO_A_OK 1')")
 t.wait_for_function('autoA===true&&autoPending===null')
 for phase,hint in [('feedback','等待主机反馈'),('confirming','准备确认'),('pressing_a','正在自动确认')]:
  report(phase=phase)
  assert hint in t.inner_text('#gripStatus') and t.is_disabled('#regroup')
 report(sent=1)
 assert '已自动确认' in t.inner_text('#gripStatus')
 for g in ('BOTH','LEFT','RIGHT'):
  report(g)
  assert t.inner_text('#confirmText')==('组合后自动按 A' if g=='BOTH' else '横握后自动确认')
  for width in (320,390,768,1366):
   t.set_viewport_size({'width':width,'height':800})
   assert do("document.documentElement.scrollWidth<=innerWidth && $('autoA').getBoundingClientRect().right<$('mapEdit').getBoundingClientRect().left"),(g,width)
 assert do("out.filter(c=>!['?','VIEW'].includes(c))")==['AUTO_A 0','AUTO_A 1','AUTO_A 1']
 print('PASS automatic confirmation switch, save failure, no key injection and layout')
 t.click('#open');t.click('#open');reset();state('RIGHT')
 assert t.is_hidden('#confirmLabel')
 assert do("grip==='RIGHT'&&!out.some(c=>/^(GRIP |REGROUP|LR|SLL|SLR)/.test(c))")
 t.click('#open')
 assert not errors
 print('PASS grip preselection, restore, no replay, single-side mapping, horizontal drag and retry')
 # Synthetic files only. Never use real tag data in this test.
 t.click('#nav [data-go=ami]')
 assert t.is_disabled('#amiTap')
 fixture=bytearray(540)
 fixture[3]=0x88
 fixture[12:17]=bytes.fromhex('f110ffeea5')
 def card_file(name,data):
  return {'name':name+'.bin','mimeType':'application/octet-stream','buffer':bytes(data)}
 t.locator('#amiFiles').set_input_files([
  card_file('test-a',fixture),card_file('duplicate',fixture[:532]),
  card_file('invalid',bytes(540)),card_file('short',fixture[:531]),
  card_file('test-b',fixture[:90]+bytes([3])+bytes(481))])
 t.wait_for_function('cards.size===2')
 assert t.locator('#amiList button[data-hash]').count()==2
 t.fill('#amiSearch','test-a')
 assert t.locator('#amiList button[data-hash]').count()==1
 t.click('#open');state('BOTH')
 assert t.is_disabled('#amiList button[data-hash]')
 do("inject('AMI id=- hash=00000000 saved=0 dirty=0 poll=0 state=0 tap=0 held=0 reads=0 writes=0')")
 t.click('#amiList button[data-hash]')
 t.wait_for_function("out.some(c=>c.startsWith('AMI BEGIN '))")
 do("inject('AMI NEXT 0')")
 t.wait_for_function("out.some(c=>c.startsWith('AMI DATA 0 ')&&c.length<96)")
 do("inject('AMI NEXT 17')")
 t.wait_for_function('!cardBusy')
 assert not do("out.includes('AMI USE')")
 do("inject('AMI id=0000000000000000 hash=00000001 saved=0 dirty=0 poll=1 state=0 tap=0 held=0 reads=0 writes=0')")
 t.click('#amiName');t.keyboard.press('F10')
 t.wait_for_function("out.includes('AMI TAP')")
 do("inject('AMI OK')")
 t.wait_for_timeout(100)
 do("inject('AMI id=0000000000000000 hash=00000001 saved=0 dirty=0 poll=1 state=0 tap=1 held=0 reads=0 writes=0')")
 t.wait_for_function('!cardBusy')
 assert t.is_enabled('#amiLift')
 for width in (320,390,768,820,1040,1366):
  t.set_viewport_size({'width':width,'height':800})
  assert do('document.documentElement.scrollWidth<=innerWidth'),width
 t.click('#open')
 assert t.is_disabled('#amiTap') and not errors
 print('PASS amiibo import, filtering, rejection, F10, offline and layout')
 t.click('#nav [data-go=appearance]')
 assert t.is_disabled('#shellSave')
 t.click('#open')
 v15=sample.replace('v1.0','v1.5').replace('BIND ','BIND '+'0'*10)
 default='SHELL charging=0 left=323232aaaaaa9be1e6323232 right=323232aaaaaaff8c5f323232'
 t.evaluate('l=>inject(l)',v15+'\n'+default)
 t.wait_for_function('shellSaved===shellDefault && boardInputs===32')
 t.click('#charging')
 body=t.locator('.palette input[type=text]').first
 body.fill('#123')
 assert t.is_disabled('#shellSave')
 body.fill('abCD12')
 t.evaluate('l=>inject(l)',default)
 for width in (320,390,768,820,1040,1366):
  t.set_viewport_size({'width':width,'height':800})
  assert do('document.documentElement.scrollWidth<=innerWidth'),width
 assert body.input_value()=='abCD12'
 t.click('#shellSave')
 cmd('SHELL 1 abcd12aaaaaa9be1e6323232 323232aaaaaaff8c5f323232')
 do("inject('SHELL_ERR INVALID')")
 t.wait_for_function('!shellPending')
 assert t.is_enabled('#shellSave')
 t.click('#shellSave')
 t.evaluate('l=>inject(l)',default.replace('charging=0','charging=1').replace('323232','abcd12',1))
 t.wait_for_function('!shellPending')
 t.click('#nav [data-go=home]')
 do('pc.codes=[...codes];drawPad()')
 for i,k,l,r in [(22,'p','100','0'),(23,'n','400','0'),(24,'m','0','400')]:
  for key in (True,False):
   reset()
   if key:t.keyboard.press(k)
   else:t.click('[data-key="'+str(i)+'"]')
   cmd(f'D {l} 0 0 {r} 0 0')
 do("displayGrip('LEFT')")
 assert t.locator('[data-key="22"]').count()==1 and not t.locator('[data-key="23"],[data-key="24"]').count()
 do("displayGrip('BOTH')")
 t.evaluate('l=>inject(l)',default)
 t.wait_for_function('!backKeys()')
 assert not t.locator('[data-key="23"],[data-key="24"]').count()
 assert not errors
 print('PASS v1.5 appearance, input validation, save/retry, capture, GL/GR and single mode')
 # Synthetic keys and payload, independent of the user's files.
 assert do("""async()=>{
  const k=crypto.getRandomValues(new Uint8Array(160))
  k[16]=k[96]=k[31]=k[111]=0
  const d=new Uint8Array(520)
  d.set([241,16,255,238],4);d[40]=165;d[172]=37
  const a=await tokenCrypto.next(k,d,new Uint8Array(540))
  const plain=await tokenCrypto.open(k,a)
  const b=await tokenCrypto.next(k,plain,a)
  if(!cardBytes(a)||!cardBytes(b)||a.slice(0,8).every((v,i)=>b[i]===v)||
     (await tokenCrypto.open(k,b))[172]!==37)return false
  b[170]^=1
  try{await tokenCrypto.open(k,b);return false}catch{}
  retail=k;return true
 }""")
 top=t.locator('#hero').bounding_box()['y']
 do("run={gen:2,ready:true};cardPaint()")
 assert t.is_visible('#runBadge') and t.locator('#hero').bounding_box()['y']==top
 for width in (320,390,768,1040,1041,1366):
  t.set_viewport_size({'width':width,'height':800})
  assert do("""()=>{const e=$('runBadge'),r=e.getBoundingClientRect()
   return document.elementFromPoint(r.x+r.width/2,r.y+r.height/2)===e &&
    document.documentElement.scrollWidth<=innerWidth}"""),width
 do("nfcEvent('NFC WRITE 9 2 2777')")
 assert do("!run&&runNote.includes('写回')")
 do("forgetKey()")
 assert do("!retail") and not errors
 print('PASS v1.6 synthetic UID roundtrip, tamper detection, global stop layout and write pause')
 # All files in these cases are generated in memory.
 do("host={paused:'0',wake:'0',bonds:'3'};statusUI()")
 t.click('[data-go=profiles]')
 assert do("""()=>{
  const p=cleanProfile({name:'portable',cfg:fresh(),pc:{gain:44,codes:[...codes],mouse:Array(7).fill(0)}})
  const doc={format:'TwinJoy',version:1,profiles:[p]}
  for(const bad of [{version:2},{profiles:[{...p,secret:'bad'}]},
    {profiles:[{...p,cfg:{...p.cfg,mode:5}}]},{profiles:[{...p,pc:{...p.pc,codes:[]}}]},
    {profiles:[{...p,cfg:{...p.cfg,bind:Array(32).fill(27)}}]}]){
   try{readProfiles({...doc,...bad});return false}catch{}
  }
  const a=profiles.length
  mergeProfiles(readProfiles(doc),'copy');mergeProfiles(readProfiles(doc),'copy')
  mergeProfiles([p],'skip');mergeProfiles([p],'replace')
  return profiles.length===a+2&&profiles.at(-1).name==='portable (2)'
 }""")
 t.locator('#list .item').last.get_by_text('重命名').click()
 t.fill('#dinner input','长'*32);t.click('#ok')
 with t.expect_download() as dl:t.click('#exportProfiles')
 import json
 data=json.loads(dl.value.path().read_bytes())
 assert data['format']=='TwinJoy' and len(data['profiles'])>=3
 t.locator('#profileFile').set_input_files(dl.value.path());t.wait_for_function("$('dialog').open")
 t.click('#cancel')
 for page in ('profiles','system','ami'):
  t.click('[data-go='+page+']')
  for width in (320,390,768,1040,1366):
   t.set_viewport_size({'width':width,'height':800})
   assert do('document.documentElement.scrollWidth<=innerWidth'),(page,width)
 t.locator('#amiList button.plain').first.click()
 t.fill('#dinner input:not([type=checkbox])','synthetic')
 t.check('#dinner input[type=checkbox]');t.click('#ok')
 assert do("!localStorage.getItem('tj1-library')")
 t.click('#rememberCards');t.click('#ok')
 assert do("stored('library',[]).some(([name,star])=>star&&name==='synthetic')")
 t.click('#rememberCards')
 assert do("!localStorage.getItem('tj1-library')")
 do("nfcEvent('NFC POLL 7 0 100');nfcEvent('NFC LAST 7 0 1010');nfcEvent('NFC LAST 7 0 1011')")
 assert do('recentReads===1&&recentMs===910')
 do("host={bonds:'0',wake:'0',paused:'0'};hostUI()")
 assert t.is_disabled('#wake') and not errors
 do("parse('HID-M saved=1 conn=1 enc=1 ready=1 sub=2 rx=5 bad=0 muted=0 gain=44 busy=0 battery=0')")
 assert '电量 0%' in t.inner_text('#rxM')
 do("parse('HID-M saved=1 conn=1 enc=1 ready=1 sub=2 rx=5 bad=0 muted=0 gain=44 busy=0 battery=73')")
 assert '电量 73%' in t.inner_text('#rxM')
 do("parse('HID-M saved=1 conn=0 enc=0 ready=0 sub=0 rx=0 bad=0 muted=0 gain=44 busy=0 battery=-1')")
 assert '电量 未知' in t.inner_text('#rxM') and not errors
 print('PASS v1.7 profiles, JSON validation, conflicts, card opt-in, timing, diagnostics and layout')
 b.close()
