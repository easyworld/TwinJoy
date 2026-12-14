// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#define TWINJOY_MODEL "C6"
#define TWINJOY_VERSION "v1.1-c6-dev"

// ESP-IDF 6.1.1 C6 uses the NimBLE controller. Its public address is the
// first field returned by Read BD_ADDR. Use the controller setter so the
// address is updated in the radio as well as in the link layer.
extern uint8_t *ble_ll_env_p;
extern int r_esp_ble_ll_set_public_addr(const uint8_t *addr);
static bool select_identity(side_t *j){
    const uint8_t *addr=ble_ll_env_p;
    if(ble_gap_adv_active() || !addr || !esp_ptr_in_dram(addr)
        || !esp_ptr_in_dram(addr+5))return false;
    if(memcmp(addr,pad[0].local,6) && memcmp(addr,pad[1].local,6))return false;
    if(!memcmp(addr,j->local,6))return true;
    return !r_esp_ble_ll_set_public_addr(j->local) && !memcmp(addr,j->local,6);
}

// Both definitions are in ble_ll_conn.c.o, so the normal --wrap link
// option does not interpose this call. See tools/c6_controller.py.
extern int twinjoy_c6_peer_connected(const uint8_t *addr,uint8_t type);
int IRAM_ATTR r_ble_ll_conn_is_dev_connected(const uint8_t *addr,uint8_t type){
    int found=twinjoy_c6_peer_connected(addr,type);
    return found && !second_side(addr,type);
}
