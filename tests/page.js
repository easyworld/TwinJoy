const fs = require("fs"), vm = require("vm"), assert = require("assert")
const page = fs.readFileSync(require("path").join(__dirname,"../controller.html"),"utf8")
const script = page.split("<script>")[1].split("</script>")[0]
const elements={}, intervals={}, out=[]
function element(){return {style:{},blur(){},append(){},setAttribute(k,v){this[k]=v},classList:{toggle(){}},value:44}}
const c={TextEncoder,document:{createElement:element,getElementById(id){
 assert(page.includes('id="'+id+'"'),id)
 return elements[id]??=element()
}},window:{},setInterval(fn,ms){intervals[ms]=fn},sink:{write(data){out.push(Buffer.from(data).toString())}}}
vm.createContext(c)
const run=code=>vm.runInContext(code,c)
run(script)
run("writer=sink; parse('C3-R v0.9 conn=1 enc=1 stream=1 us=5000 sent=100 drop=0 sub=1');parse('C3-L v0.9 conn=1 enc=1 stream=1 us=5000 sent=92 drop=0 sub=1');active=false")
const key=code=>c.window.onkeydown({code,preventDefault(){}})
const mouse=()=>{c.window.onmousemove({movementX:30,movementY:-15});c.window.onmousedown({button:0})}
const tick=intervals[16]
async function expect(s){await new Promise(setImmediate);assert.equal(out.shift(),s+'\n')}
function report(mode){run("parse('MOTION mode="+mode+" mouse=420 gyro=32 accel=1 ix=0 iy=0 swap=1 moves=2333 pointer=2293 desk=5282 rotation=199 x=0 y=0 vx=0 vy=0')")}
async function test(){
 elements.kb.onclick();mouse();['KeyJ','KeyW','ArrowLeft'].forEach(key);tick()
 await expect('D 4 0 1350 2 0 0')
 key("Escape");tick();await expect("D 0 0 0 0 0 0")
 assert.equal(elements.lr.disabled,false);elements.lr.onclick();await expect("LR")
 report(0);run("active=true");mouse();tick();await expect("D 0 0 0 20 1320 660")
 key('F7');await expect("MODE 1");report(1)
 assert.equal(elements.m1['aria-pressed'],'true')
 mouse();tick();await expect("D 0 0 0 10 0 0\nMOVE 30 -15")
 key('F8');await expect("MODE 2");report(2)
 run("busy=true");mouse();tick();run("busy=false");mouse();tick()
 await expect("D 0 0 0 20 0 0\nMOVE 60 -30")
 c.window.onmouseup({button:0});tick();await expect("D 0 0 0 0 0 0")
 elements.trace.open=true
 run("parse('MOTION mode=2 mouse=420 gyro=32 accel=1 ix=0 iy=0 swap=1 moves=2432 pointer=2293 desk=5282 rotation=94 x=0 y=0 vx=-316 vy=132')")
 assert.equal(elements.sample.textContent,'X 316　Y -132')
 intervals[100]();await expect("MOTION");elements.trace.open=false
 key('F9');await expect('CENTER')
 elements.gg.value=60;elements.iy.checked=true;elements.iy.onchange();await expect("TUNE 420 60 13")
 elements.store.onclick();await expect('SAVE');run("parse('MOTION_SAVE ESP_OK')")
 assert(elements.saved.textContent.includes('已保存'))
 elements.defaults.onclick();await expect("GAIN 44\nTUNE 420 32 9\n?")
 key('F6');await expect("MODE 0")
 assert.equal(out.length,0)
 console.log("PASS: both pads, keyboard-only, release, modes, raw mouse, swap, busy, recenter, tuning, save, defaults")
}
test().catch(e=>{console.error(e);process.exitCode=1})
