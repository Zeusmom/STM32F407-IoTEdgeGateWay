#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#define APP_NET_ETH 1
#define NTP_IP_1 "1"
#define NTP_IP_2 "2"
#define NTP_IP_3 "3"
#define NTP_PORT 123
#define ERR_OK 0
#define log_printf(...) ((void)0)
#define pdMS_TO_TICKS(n) (n)
#define ip4addr_aton(a,b) 1
typedef int err_t,ip_addr_t,ip4_addr_t;
typedef uint16_t u16_t;
struct udp_pcb { int x; } mock_pcb;
struct pbuf { int tot_len; uint8_t payload[48]; } sendbuf,recvbuf;
static int mode,pcbs,tx,rx;
static uint32_t tick;
static struct {int KR;} watchdog;
#define IWDG (&watchdog)
#define xTaskGetTickCount() tick
#define vTaskDelay(n) (tick+=1000)
#define udp_new() (pcbs++,&mock_pcb)
#define udp_remove(p) (pcbs--)
#define udp_recv(...) ((void)0)
#define pbuf_alloc(...) (mode==3 ? NULL : (tx++,&sendbuf))
#define pbuf_free(p) ((p)==&sendbuf ? --tx : --rx)
#define pbuf_copy_partial(p,b,n,o) (memcpy(b,p->payload,n),n)
#define udp_sendto(...) (mode==2 ? -1 : 0)
static void MX_LWIP_Process(void);
#include "app_sntp.c"
int app_time_set_beijing_frac(uint32_t t,uint16_t ms){return 0;}
int app_time_get(app_time_t *t){return 0;}
static void MX_LWIP_Process(void)
{
    assert(tx==0);
    if(mode==0){
        ++rx;
        recvbuf.tot_len=48;
        recvbuf.payload[40]=0xe1;
        recvbuf.payload[0]=0x24;
        recvbuf.payload[1]=1;
        sntp_recv_cb(NULL,&mock_pcb,&recvbuf,NULL,123);
    }
}
int main(void)
{
    for(mode=0;mode<4;mode++) for(int i=0;i<1000;i++){
        assert((app_sntp_sync()==0)==(mode==0));
        assert(!tx && !rx && !pcbs);
    }
    assert(s_stats.pbuf_frees==s_stats.sent+s_stats.send_errors);
    assert(s_stats.replies==1000 && s_stats.timeouts==3000 &&
           s_stats.send_errors==3000 && s_stats.alloc_errors==3000);
    puts("PASS: SNTP success, timeout, send failure, allocation failure x1000");
}
