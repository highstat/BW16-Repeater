#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>

typedef uint32_t u32_t;
typedef int err_t;
enum { ERR_OK = 0, ERR_IF = -1, ERR_BUF = -2, PBUF_REF = 2 };
struct pbuf {
  void *payload;
  unsigned int len, tot_len, ref, type;
  struct pbuf *next;
};
struct netif {
  err_t (*linkoutput)(struct netif *, struct pbuf *);
  int link, result;
};
#if BW16_TX_RETRY
static u32_t now;
static void (*cb)(void *);
static u32_t sys_now(void) { return now; }
static int netif_is_link_up(struct netif *n) { return n->link; }
static void sys_timeout(u32_t ms, void (*fn)(void *), void *arg) {
  assert(ms == 2 && !cb && !arg);
  cb = fn;
}
static void sys_untimeout(void (*fn)(void *), void *arg) {
  assert(!arg && (!cb || cb == fn));
  cb = NULL;
}
static void tick(u32_t ms) {
  void (*timer)(void *) = cb;
  assert(timer);
  cb = NULL;
  now += ms;
  timer(NULL);
}
static unsigned int pbuf_copy_partial(struct pbuf *p, void *buf, unsigned int len,
                                      unsigned int offset) {
  assert(!offset);
  unsigned int copied = 0;
  for (; p && copied + p->len <= len; p = p->next) {
    memcpy((char *)buf + copied, p->payload, p->len);
    copied += p->len;
  }
  return copied;
}
#endif
#include "../src/bridge_manager/ForwardTx.c"

static char sent[20];
static unsigned int total;
static err_t send_frame(struct netif *n, struct pbuf *p) {
  if (n->result) return n->result;
  assert(p->len == 2 && !p->next);
  assert(((char *)p->payload)[1] == 'x');
  sent[total++] = *(char *)p->payload;
  return ERR_OK;
}

int main(void) {
  struct netif sta = {send_frame, 1, ERR_BUF};
  char bytes[] = "Ax";
  struct pbuf tail = {.payload = bytes + 1, .len = 1, .tot_len = 1};
  struct pbuf p = {.payload = bytes, .len = 1, .tot_len = 2, .next = &tail};
  assert(bw16_forward_output(0, &sta, &p) == ERR_BUF);
  assert(counts[0].busy == 1 && counts[0].dropped == 1);
#if BW16_TX_RETRY
  bw16_forward_active(1);
  now = UINT32_MAX - 1;
  assert(bw16_forward_output(0, &sta, &p) == ERR_OK);
  bytes[0] = 'B';
  sta.result = ERR_OK;
  assert(bw16_forward_output(0, &sta, &p) == ERR_OK);
  bytes[0] = 'C';
  assert(bw16_forward_output(0, &sta, &p) == ERR_BUF);
  assert(!total && counts[0].queued == 2 && counts[0].dropped == 2);
  struct netif ap = {send_frame, 1, ERR_BUF};
  assert(bw16_forward_output(1, &ap, &p) == ERR_OK);
  tick(2);
  assert(total == 2 && !memcmp(sent, "AB", 2));
  assert(counts[0].drained == 2 && counts[1].busy == 2);
  ap.result = ERR_OK;
  tick(2);
  assert(!cb && total == 3 && sent[2] == 'C');
  sta.result = ERR_BUF;
  assert(bw16_forward_output(0, &sta, &p) == ERR_OK);
  tick(12);
  assert(!cb && counts[0].dropped == 3);
  assert(bw16_forward_output(0, &sta, &p) == ERR_OK);
  sta.link = 0;
  tick(2);
  assert(!cb && counts[0].dropped == 4);
  sta.link = 1;
  assert(bw16_forward_output(0, &sta, &p) == ERR_OK);
  bw16_forward_active(0);
  assert(!cb && counts[0].dropped == 5);
  bw16_forward_active(1);
  assert(bw16_forward_output(0, &sta, &p) == ERR_OK);
  cb = NULL; /* Simulate an unavailable timer. */
  now += 13;
  sta.result = ERR_IF;
  assert(bw16_forward_output(0, &sta, &p) == ERR_IF);
  assert(!cb && !queues[0].pending && counts[0].dropped == 7);
  sta.result = ERR_BUF;
  p.tot_len = TX_MAX_LEN + 1;
  assert(bw16_forward_output(0, &sta, &p) == ERR_BUF);
  assert(!cb && counts[0].dropped == 8);
#endif
  return 0;
}
