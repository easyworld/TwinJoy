// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "esp_attr.h"
#include "esp_idf_version.h"
#include "esp_memory_utils.h"

#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(6,1,1)
#error TwinJoy requires ESP-IDF 6.1.1
#endif

// A single console may connect once to each of the two local identities.
// Keep the controller's normal duplicate check for every other peer.
static volatile int advertising_side=-1;
static volatile unsigned same_peer;
static bool IRAM_ATTR second_side(const uint8_t *addr, uint8_t type){
    int i=advertising_side;
    if(i>=0 && i<2){
        side_t *other=&pad[1-i],*target=&pad[i];
        if(ONLINE(other) && other->encrypted && other->bonded && !ONLINE(target)
            && target->enabled && ((other->bond.peer.type^type)&1)==0
            && memcmp(other->bond.peer.val,addr,6)==0
            && memcmp(other->local,target->local,6)!=0){
            same_peer++;
            return true;
        }
    }
    return false;
}

#if CONFIG_IDF_TARGET_ESP32C6
#include "c6_identity.h"
#else
#include "btdm_identity.h"
#endif
