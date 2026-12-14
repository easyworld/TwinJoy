// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#if CONFIG_IDF_TARGET_ESP32C3
#define TWINJOY_MODEL "C3"
#define TWINJOY_VERSION "v1.1"
#define BTDM_ADDR_OFFSET 12
#elif CONFIG_IDF_TARGET_ESP32S3
#define TWINJOY_MODEL "S3"
#define TWINJOY_VERSION "v1.1-s3-dev"
#define BTDM_ADDR_OFFSET 12
#else
#error Unsupported controller target. Select esp32c3, esp32s3 or esp32c6.
#endif

extern bool __real_r_llm_is_dev_connected(const uint8_t *addr, uint8_t type);
bool __wrap_r_llm_is_dev_connected(const uint8_t *addr, uint8_t type){
    bool found=__real_r_llm_is_dev_connected(addr,type);
    return found && !second_side(addr,type);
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
