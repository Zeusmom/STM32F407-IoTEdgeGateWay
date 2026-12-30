#ifndef OTA_HOST_LWIP_TCP_H
#define OTA_HOST_LWIP_TCP_H

#include <stdint.h>
#include "lwip/ip4_addr.h"

typedef uint16_t u16_t;
typedef int err_t;
#define ERR_OK 0
#define TCP_WRITE_FLAG_COPY 1u

struct tcp_pcb;
struct pbuf {
    struct pbuf *next;
    void *payload;
    uint16_t len;
};

typedef err_t (*tcp_connected_fn)(void *, struct tcp_pcb *, err_t);
typedef err_t (*tcp_recv_fn)(void *, struct tcp_pcb *, struct pbuf *, err_t);
typedef void (*tcp_err_fn)(void *, err_t);

struct tcp_pcb *tcp_new(void);
void tcp_arg(struct tcp_pcb *pcb, void *arg);
void tcp_recv(struct tcp_pcb *pcb, tcp_recv_fn recv);
void tcp_err(struct tcp_pcb *pcb, tcp_err_fn error);
err_t tcp_close(struct tcp_pcb *pcb);
void tcp_abort(struct tcp_pcb *pcb);
err_t tcp_connect(struct tcp_pcb *pcb, const ip4_addr_t *addr, uint16_t port,
                  tcp_connected_fn connected);
void tcp_nagle_disable(struct tcp_pcb *pcb);
void tcp_recved(struct tcp_pcb *pcb, u16_t len);
err_t tcp_write(struct tcp_pcb *pcb, const void *data, uint16_t len, uint8_t flags);
err_t tcp_output(struct tcp_pcb *pcb);
uint8_t pbuf_free(struct pbuf *p);

#endif
