// SPDX-License-Identifier: GPL-3.0-only
// Joy-Con 2 appearance and charging grip, based on desktopsetup/XD2Joy 38e3a59.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { SHELL_COLOR_OFFSET=33, SHELL_PALETTE=12, SHELL_DELAY=6 };
typedef struct {
    uint8_t charging;
    uint8_t palette[2][SHELL_PALETTE]; // [left, right], each body, buttons, rail, stick.
} shell_t;

static int shell_digit(char c){
    if(c>='0' && c<='9')return c-'0';
    if(c>='a' && c<='f')return 10+c-'a';
    if(c>='A' && c<='F')return 10+c-'A';
    return -1;
}
// Input is "0 LLLLLL... RRRRRR..." with 24 hex digits per side.
static bool shell_parse(shell_t *out,const char *arg){
    if(strlen(arg)!=51 || (arg[0]!='0' && arg[0]!='1') || arg[1]!=' ' || arg[26]!=' ')return false;
    shell_t tmp={.charging=arg[0]=='1'};
    for(unsigned side=0;side<2;side++){
        const char *p=arg+2+25*side;
        for(unsigned k=0;k<SHELL_PALETTE;k++){
            int hi=shell_digit(p[2*k]),lo=shell_digit(p[2*k+1]);
            if(hi<0 || lo<0)return false;
            tmp.palette[side][k]=(uint8_t)(16*hi+lo);
        }
    }
    *out=tmp;
    return true;
}
static void shell_patch(const shell_t *cfg,bool left,uint32_t addr,uint8_t *data,unsigned len){
    if(addr==0x013000 && len>=SHELL_COLOR_OFFSET+SHELL_PALETTE)
        memcpy(data+SHELL_COLOR_OFFSET,cfg->palette[left?0:1],SHELL_PALETTE);
}
// Wait for the console's 01/0C query, then six accepted ordinary reports.
static bool shell_attached(const shell_t *cfg,bool dual,bool initialized,unsigned remaining){
    return cfg->charging && dual && initialized && remaining==0;
}
