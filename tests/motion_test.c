#include <stdint.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
static int64_t t=4000000;
static int64_t esp_timer_get_time(void){return t;}
#include "XData_right.h"
#include "motion.h"
static uint8_t frame[63];
static void step(int us){
    t+=us;
    memcpy(frame,REAL_REPORTS[25+(t/1000)%13],63);
    uint8_t before[63];memcpy(before,frame,63);
    motion_report(frame,t);
    assert(!memcmp(frame,before,9)&&!memcmp(frame+56,before+56,7));
    assert(frame[15]==40 && frame[14]==0);
    if(mode==MODE_GYRO){
        assert(frame[13]==255 && !frame[9]&&!frame[10]&&!frame[11]&&!frame[12]);
        assert(jm_get(frame,0,12)==((t/1000)&4095));
        int64_t sq=0;
        for(int i=0;i<4;i++)sq+=(int64_t)jm_q[i]*jm_q[i];
        assert(sq>(1LL<<60)*0.98 && sq<(1LL<<60)*1.02);
    }
}
int main(void){
    mode=MODE_MOUSE;motion_reset();
    accel_on=false;mouse_gain=250;
    step(10000);assert(frame[13]==255);
    motion_input(80,-40,t);
    int x=0,y=0;
    for(int i=0;i<7;i++){
        step(10000);
        assert(frame[13]!=255);
        x+=(int16_t)(frame[9]|frame[10]<<8);
        y+=(int16_t)(frame[11]|frame[12]<<8);
    }
    assert(x==200 && y==-100);
    printf("mouse: 80,-40 at 250%% -> %d,%d; surface active\n",x,y);
    for(int i=0;i<1010;i++)step(10000);
    assert(frame[13]==255);
    mode=MODE_GYRO;motion_reset();
    step(10000);uint8_t initial[63];memcpy(initial,frame,63);
    motion_input(55,-20,t);step(10000);
    assert(last_rate_x<0 && last_rate_y>0);
    assert(memcmp(frame+20,initial+20,8));
    for(int i=0;i<20000;i++){
        if(i%47==0)motion_input((i%141)-70,(i%87)-43,t);
        step(5000+(i%3)*5000);
    }
    motion_reset();step(10000);assert(!last_rate_x&&!last_rate_y);
    assert(!memcmp(frame+20,initial+20,8));
    printf("gyro: reset, time, report boundaries and quaternion norm passed; %u driven frames\n",gyro_frames);
}
