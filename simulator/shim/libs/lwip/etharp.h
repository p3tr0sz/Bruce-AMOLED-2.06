#pragma once
#include <stdint.h>
#include "esp_err.h"
#include "esp_netif.h"
typedef int8_t err_t;
#define ERR_OK 0
struct ip4_addr { uint32_t addr; };
typedef struct ip4_addr ip4_addr_t;
typedef ip4_addr_t ip_addr_t;
struct eth_addr { uint8_t addr[6]; };
struct pbuf { struct pbuf *next; void *payload; uint16_t tot_len, len; };
struct netif { uint8_t hwaddr[6]; };
#define ETHARP_HWADDR_LEN 6
struct eth_hdr { struct eth_addr dest, src; uint16_t type; } __attribute__((packed));
struct ip_hdr { uint8_t _v_hl, _tos; uint16_t _len, _id, _offset; uint8_t _ttl, _proto; uint16_t _chksum; ip4_addr_t src, dest; } __attribute__((packed));
struct udp_hdr { uint16_t src, dest, len, chksum; } __attribute__((packed));
struct dhcp_msg { uint8_t op, htype, hlen, hops; uint32_t xid; uint16_t secs, flags; ip4_addr_t ciaddr, yiaddr, siaddr, giaddr; uint8_t chaddr[16], sname[64], file[128]; uint32_t cookie; uint8_t options[68]; } __attribute__((packed));
