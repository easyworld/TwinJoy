// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "esp_idf_version.h"
#include "esp_memory_utils.h"

// Private BTDM ABI. Only enable a target after checking its controller library.
#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(6,1,1)
#error TwinJoy requires ESP-IDF 6.1.1
#endif
#if CONFIG_IDF_TARGET_ESP32C3
#define TWINJOY_MODEL "C3"
#define TWINJOY_VERSION "v1.1"
#define BTDM_ADDR_OFFSET 12
#elif CONFIG_IDF_TARGET_ESP32S3
#define TWINJOY_MODEL "S3"
#define TWINJOY_VERSION "v1.1-s3-dev"
#define BTDM_ADDR_OFFSET 12
#else
#error Unsupported controller target. Select esp32c3 or esp32s3.
#endif

// The stock BTDM link manager indexes an existing connection by peer alone.
// Match the pair (local controller, peer) for two bonded identities only.
static volatile int advertising_side=-1;
static volatile unsigned same_peer;
extern bool __real_r_llm_is_dev_connected(const uint8_t *addr, uint8_t type);
bool __wrap_r_llm_is_dev_connected(const uint8_t *addr, uint8_t type){
    bool found=__real_r_llm_is_dev_connected(addr,type);
    int i=advertising_side;
    if(found && i>=0 && i<2){
        side_t *other=&pad[1-i],*target=&pad[i];
        if(ONLINE(other) && other->encrypted && other->bonded && !ONLINE(target)
            && target->enabled && ((other->bond.peer.type^type)&1)==0
            && memcmp(other->bond.peer.val,addr,6)==0
            && memcmp(other->local,target->local,6)!=0){
            same_peer++;
            return false;
        }
    }
    return found;
}
// HCI Read BD_ADDR reads six bytes from the controller's LLM environment.
// Only switch the differing byte while idle and after matching a full known
// address. Do not scan memory or modify an unknown controller layout.
extern uint8_t *p_llm_env;
static bool select_identity(side_t *j){
    if(ble_gap_adv_active() || !p_llm_env || !esp_ptr_in_dram(p_llm_env)
        || !esp_ptr_in_dram(p_llm_env+BTDM_ADDR_OFFSET+5))return false;
    uint8_t *addr=p_llm_env+BTDM_ADDR_OFFSET;
    if(memcmp(addr,pad[0].local,6) && memcmp(addr,pad[1].local,6))return false;
    addr[0]=j->local[0];
    return true;
}
