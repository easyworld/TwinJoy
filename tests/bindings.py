from pathlib import Path
import tempfile, subprocess, sys
# Native test of the same mapping code used by the NimBLE task.
root=Path(__file__).resolve().parents[1]
s=(root/'main/hid_host.h').read_text()
code=r'''#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#define MODE_MOUSE 1
static int mode;
static bool swap_mouse;
''' + s[s.index('enum { LEGACY_INPUTS'):s.index('static void hid_mix(')] + r'''
static void check(int src,int l,int r){
    uint16_t a=0,b=0;
    mapped(src,true,&a); mapped(src,false,&b);
    assert(a==l && b==r);
}
int main(void){
    assert(usages[20]==25 && usages[21]==5);
    check(27,0x8000,0);check(28,0x4000,0);
    check(23,0,0x8000);check(24,0,0x4000);
    assert(INPUTS==32 && usages[22]==19 && usages[23]==17 && usages[24]==16);
    check(29,0x100,0);check(30,0x400,0);check(31,0,0x400);
    for(int i=0;i<INPUTS;i++){
        binds[i]=24;check(i,0x100,0);
        binds[i]=25;check(i,0x400,0);
        binds[i]=26;check(i,0,0x400);
        binds[i]=22;check(i,0x8000,0);
        binds[i]=23;check(i,0x4000,0);
        binds[i]=21;check(i,0,0);
        binds[i]=17;check(i,0,0x8000);
        binds[i]=18;check(i,0,0x4000);
        binds[i]=0;
    }
    check(0,0,32);check(1,0,16);mode=1;swap_mouse=true;
    check(0,0,16);check(1,0,32);
    puts("PASS 32 sources, capture, GL/GR, both rail pairs, keyboard defaults and mouse swap");
}
'''
with tempfile.TemporaryDirectory() as d:
    c=Path(d)/'binding.c'
    out=Path(d)/('check.exe' if sys.platform=='win32' else 'check')
    c.write_text(code)
    subprocess.run([*(sys.argv[1:] or ['cc']),str(c),'-o',str(out)],check=True)
    subprocess.run([str(out)],check=True)
