/* Experimental forwarding path for AmebaD 3.1.9. Only tcpip_thread touches
 * the queues. The Arduino loop only reads approximate diagnostic counters. */
#ifdef BW16_TX_RETRY
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/sys.h"
#include "lwip/timeouts.h"
#include <stdio.h>

#define TX_PORTS 2
#define TX_DEPTH 2
#define TX_MAX_LEN 1518
#define TX_MAX_AGE_MS 12U
#define TX_INTERVAL_MS 2U

struct tx_stats {
  u32_t frames, busy, queued, drained, dropped;
};
static volatile struct tx_stats counts[TX_PORTS];

#if BW16_TX_RETRY
struct tx_slot {
  struct pbuf packet;
  u32_t bytes[(TX_MAX_LEN + 3) / 4];
  u32_t at;
};
struct tx_queue {
  struct netif *port;
  struct tx_slot slots[TX_DEPTH];
  unsigned int head, pending;
};
static struct tx_queue queues[TX_PORTS];
static int active, armed;
static u32_t armed_at;

static void drain(void *unused);

static void schedule(void) {
  if (!armed) {
    armed = 1;
    armed_at = sys_now();
    sys_timeout(TX_INTERVAL_MS, drain, NULL);
  }
}

static void flush(void) {
  if (armed) sys_untimeout(drain, NULL);
  armed = 0;
  for (unsigned int i = 0; i < TX_PORTS; ++i) {
    counts[i].dropped += queues[i].pending;
    queues[i].pending = 0;
    queues[i].port = NULL;
  }
}

/* Called from the DHCP relay's tcpip_thread lifecycle callbacks. */
void bw16_forward_active(int enabled) {
  flush();
  active = enabled;
}

static void drain(void *unused) {
  (void)unused;
  armed = 0;
  for (unsigned int i = 0; i < TX_PORTS; ++i) {
    struct tx_queue *q = &queues[i];
    while (q->pending) {
      struct tx_slot *slot = &q->slots[q->head];
      err_t result = ERR_IF;
      if (active && q->port && q->port->linkoutput && netif_is_link_up(q->port) &&
          (u32_t)(sys_now() - slot->at) < TX_MAX_AGE_MS) {
        result = q->port->linkoutput(q->port, &slot->packet);
      }
      if (result == ERR_BUF) {
        ++counts[i].busy;
        schedule();
        break;
      }
      if (result == ERR_OK) ++counts[i].drained;
      else ++counts[i].dropped;
      q->head = (q->head + 1) % TX_DEPTH;
      --q->pending;
    }
  }
}
#endif

err_t bw16_forward_output(unsigned int i, struct netif *port, struct pbuf *p) {
  if (i >= TX_PORTS) return port->linkoutput(port, p);
  ++counts[i].frames;
#if BW16_TX_RETRY
  struct tx_queue *q = &queues[i];
  /* Recover even if lwIP's timeout pool was exhausted. */
  if (armed && (u32_t)(sys_now() - armed_at) >= TX_MAX_AGE_MS) flush();
  if (!q->pending) {
#endif
    err_t result = port->linkoutput(port, p);
    if (result == ERR_BUF) ++counts[i].busy;
#if BW16_TX_RETRY
    if (result != ERR_BUF || !active) {
#endif
      if (result != ERR_OK) ++counts[i].dropped;
      return result;
#if BW16_TX_RETRY
    }
  }
  /* Store a private, aligned copy after MAC translation. Never hold an RX
   * pool buffer. Realtek low_level_output reads the scatter list synchronously. */
  if (q->pending < TX_DEPTH && (!q->pending || port == q->port) &&
      p->tot_len > 0 && p->tot_len <= TX_MAX_LEN) {
    struct tx_slot *slot = &q->slots[(q->head + q->pending) % TX_DEPTH];
    if (pbuf_copy_partial(p, slot->bytes, p->tot_len, 0) == p->tot_len) {
      slot->packet.payload = slot->bytes;
      slot->packet.len = slot->packet.tot_len = p->tot_len;
      slot->packet.type = PBUF_REF;
      slot->packet.ref = 1;
      slot->at = sys_now();
      q->port = port;
      ++q->pending;
      ++counts[i].queued;
      schedule();
      return ERR_OK;
    }
  }
  ++counts[i].dropped;
  return ERR_BUF;
#endif
}

void bw16_forward_report(void) {
  for (unsigned int i = 0; i < TX_PORTS; ++i) {
    printf("[TXQ] retry=%u port=%u frames=%lu busy=%lu queued=%lu drained=%lu dropped=%lu\n",
           (unsigned)BW16_TX_RETRY, i, (unsigned long)counts[i].frames,
           (unsigned long)counts[i].busy, (unsigned long)counts[i].queued,
           (unsigned long)counts[i].drained, (unsigned long)counts[i].dropped);
  }
}
#endif
