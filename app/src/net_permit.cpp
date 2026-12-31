/* net_permit.cpp - the network permit: register a host with the unit's network framework.
 *
 * Ported from Homebrew 1.7.0 (core/net/permit.c, view/permit_view.h, view/network.cpp):
 * the unit opens its firewall for a destination only when the app's Qt view registers it
 * with QVICIFStreamCore (QtVictoriaIF.dll):
 *   SetOnEventCallback(cb, 100), RequestStreamConnection("https://<host>:443/", 1, 0, ""),
 *   RequestStreamControl(0); status 0 in the callback (or two seconds without any) is a grant.
 * Giving it back: RequestStreamControl(1), SetOffEventCallback().
 *
 * fmplay is one process, so the request/answer block is plain memory: the workers call
 * permit_acquire() and wait; the Qt thread runs permit_tick() from the view's beat timer.
 */
#include "net_permit.h"
#include "view.h"
#include <ihu/ihu.h>

struct stream_text { const char *p; unsigned n; };              /* QVICIF_Common_String, handed over by address */
struct stream_callback { void *const *vtable; volatile int got, status; volatile unsigned bytes; };

static void cb_unused(stream_callback *) {}
static void cb_data(stream_callback *c, int status, const void *, unsigned n)
{
  if (c->got) return;                                           /* the first one is the answer */
  c->status = status; c->bytes = n;
  __atomic_store_n(&c->got, 1, __ATOMIC_RELEASE);
}
static void *const g_cb_vtable[4] = { (void *)cb_unused, (void *)cb_unused, (void *)cb_data, (void *)cb_unused };

typedef void *(*inst_fn)();
typedef int (*set_on_fn)(void *, void *, unsigned short);
typedef int (*set_off_fn)(void *);
typedef int (*connect_fn)(void *, stream_text *, unsigned short, int, stream_text *);
typedef int (*control_fn)(void *, int);

static inst_fn f_inst;
static set_on_fn f_on;
static set_off_fn f_off;
static connect_fn f_connect;
static control_fn f_control;

enum { PERMIT_READY = 1u, PERMIT_FAILED = 2u };

/* request/answer block (worker <- view) */
static int g_on;
static unsigned g_beat;                 /* view: GetTickCount() at its last look, never 0 */
static unsigned g_want;                 /* worker: request counter, written last */
static char g_host[256];
static unsigned g_done;                 /* view: the request that state and text answer, written last */
static unsigned g_pstate;
static unsigned g_epoch = 1u;
static char g_text[156];

static char g_held[256];                /* worker side: what is registered now */
static unsigned g_held_epoch;
static unsigned g_lock;

/* view side (main thread only) */
static unsigned g_seen, g_since;
static int g_vstate;                    /* 0 idle, 1 pending, 2 held */
static void *g_core;
static char v_host[256];
static stream_callback g_cb;

static unsigned ld(unsigned *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static void st(unsigned *p, unsigned v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }

static void copy_text(char *d, int cap, const char *s)
{
  int i = 0;
  if (!s) s = "";
  while (s[i] && i < cap - 1) { d[i] = s[i]; i++; }
  d[i] = 0;
}

static int ieq(const char *a, const char *b)
{
  while (*a && *b) {
    char x = *a++, y = *b++;
    if (x >= 'A' && x <= 'Z') x += 32;
    if (y >= 'A' && y <= 'Z') y += 32;
    if (x != y) return 0;
  }
  return *a == *b;
}

static int is_loopback(const char *h) { return !h || !h[0] || str_eq(h, "127.0.0.1") || ieq(h, "localhost"); }

/* ---- loading the framework (main thread, once) ------------------------------------ */

void permit_init(void)
{
  static int tried;
  HANDLE m;
  if (tried) return;
  tried = 1;
  m = LoadLibraryW(L"QtVictoriaIF.dll");
  if (!m) {
    LOG("[permit] QtVictoriaIF.dll cannot be loaded, error %u - connecting without the permit", (unsigned)GetLastError());
    return;
  }
  *(void **)&f_inst = GetProcAddressW(m, L"?GetInstance@QVICIFStreamCore@@SAPAV1@XZ");
  *(void **)&f_on = GetProcAddressW(m, L"?SetOnEventCallback@QVICIFStreamCore@@QAA_NPAVAbstractQVICIFStreamCoreCallback@@G@Z");
  *(void **)&f_off = GetProcAddressW(m, L"?SetOffEventCallback@QVICIFStreamCore@@QAA_NXZ");
  *(void **)&f_connect = GetProcAddressW(m, L"?RequestStreamConnection@QVICIFStreamCore@@QBA?AW4QVICIF_RES_TYPE@1@UQVICIF_Common_String@@GW4QVICIF_STREAM_TYPE@1@0@Z");
  *(void **)&f_control = GetProcAddressW(m, L"?RequestStreamControl@QVICIFStreamCore@@QBA?AW4QVICIF_RES_TYPE@1@W4QVICIF_CONTROL_TYPE@1@@Z");
  LOG("[permit] StreamCore: %d %d %d %d %d", f_inst != 0, f_on != 0, f_off != 0, f_connect != 0, f_control != 0);
  {
    void *(*ids)() = 0;
    unsigned (*id)(void *) = 0;
    *(void **)&ids = GetProcAddressW(m, L"?GetInstance@QVICIFQexecIdManager@@SAPAV1@XZ");
    *(void **)&id = GetProcAddressW(m, L"?GetQexecId@QVICIFQexecIdManager@@QBAIXZ");
    void *o = ids ? ids() : 0;
    LOG("[permit] the framework has run ID 0x%x (ours is the first argument)", (unsigned)(o && id ? id(o) : 0));
  }
  if (!f_inst || !f_on || !f_off || !f_connect || !f_control) {
    LOG("[permit] QtVictoriaIF.dll has no StreamCore - connecting without the permit");
    return;
  }
  g_cb.vtable = g_cb_vtable;
  g_cb.got = 0;
  g_cb.status = 0;
  g_cb.bytes = 0;
  st(&g_epoch, ld(&g_epoch) + 1u);
  g_seen = ld(&g_want);
  g_on = 1;
}

/* ---- the view's side (Qt main thread) --------------------------------------------- */

static unsigned put(char *d, unsigned at, const char *s)
{
  while (*s) d[at++] = *s++;
  d[at] = 0;
  return at;
}

static void answer(unsigned result, const char *text, int code)
{
  unsigned n = 0;
  while (text[n] && n < sizeof g_text - 20) { g_text[n] = text[n]; n++; }
  g_text[n] = 0;
  if (code) {
    char d[12];
    int i = 0;
    unsigned v = code < 0 ? 0u - (unsigned)code : (unsigned)code;
    n = put(g_text, n, code < 0 ? " (-" : " (");
    do d[i++] = (char)('0' + v % 10); while ((v /= 10) != 0);
    while (i) g_text[n++] = d[--i];
    g_text[n++] = ')';
    g_text[n] = 0;
  }
  st(&g_pstate, result);
  st(&g_done, g_seen);
}

static void v_drop(void)
{
  if (g_core) {
    int stop = f_control(g_core, 1), off = f_off(g_core) & 0xff;
    LOG("[permit] released %s, RequestStreamControl(1): %d", v_host, stop);
    if (!off) LOG("[permit] SetOffEventCallback failed");
  }
  g_core = 0;
  g_vstate = 0;
}

static void v_request(unsigned now)
{
  unsigned i;
  int r;
  char url[300];
  unsigned n;
  stream_text u, none;

  v_drop();
  for (i = 0; i + 1 < sizeof v_host && g_host[i]; i++) v_host[i] = g_host[i];
  v_host[i] = 0;
  if (!v_host[0]) { answer(PERMIT_READY, "released", 0); return; }
  g_core = f_inst();
  if (!g_core) { answer(PERMIT_FAILED, "the unit's network framework is not available", 0); return; }
  g_cb.got = 0;
  if (!(f_on(g_core, &g_cb, 100) & 0xff)) {
    g_core = 0;
    answer(PERMIT_FAILED, "the unit's network framework is already in use", 0);
    return;
  }
  n = put(url, 0, v_host);                                     /* the caller gave the whole URL: scheme, host, port */
  u.p = url; u.n = n;
  none.p = ""; none.n = 0;
  r = f_connect(g_core, &u, 1, 0, &none);                       /* 1: accepted */
  LOG("[permit] RequestStreamConnection %s: %d", url, r);
  if (r == 1) { r = f_control(g_core, 0); LOG("[permit] RequestStreamControl(0) %s: %d", v_host, r); }
  if (r != 1) {
    v_drop();
    answer(PERMIT_FAILED, "the unit did not accept the registration", r);
    return;
  }
  g_since = now;
  g_vstate = 1;
}

void permit_tick(void)
{
  unsigned now = GetTickCount();
  unsigned want;
  st(&g_beat, now ? now : 1u);
  if (!g_on) return;
  want = ld(&g_want);
  if (want != g_seen) { g_seen = want; v_request(now); }
  if (g_vstate != 1) return;
  if (__atomic_load_n(&g_cb.got, __ATOMIC_ACQUIRE)) {
    int status = g_cb.status;
    LOG("[permit] stream status %s: %d", v_host, status);
    if (status == 0) { g_vstate = 2; answer(PERMIT_READY, "registered", 0); }
    else { v_drop(); answer(PERMIT_FAILED, "the unit's network framework rejected the registration", status); }
  } else if (now - g_since >= 2000u) {
    LOG("[permit] no status after 2000 ms, going on for %s", v_host);
    g_vstate = 2;
    answer(PERMIT_READY, "accepted, no status", 0);
  }
}

/* ---- the worker's side ------------------------------------------------------------ */

static int view_alive(void)
{
  unsigned beat = ld(&g_beat);
  return beat && (GetTickCount() - beat) < 5000u && g_on;
}

static void lock_take(void)
{
  for (;;) {
    unsigned e = 0;
    if (__atomic_compare_exchange_n(&g_lock, &e, 1u, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
    Sleep(10);
  }
}

static void lock_give(void) { __atomic_store_n(&g_lock, 0u, __ATOMIC_RELEASE); }

/* the common path: key is the URL the unit is asked to open ("scheme://host:port/"), host is for the log */
static int acquire_key(const char *key, const char *host, char *why, int whycap)
{
  unsigned t, seq;
  int rc;

  if (!g_on || is_loopback(host)) return 0;
  if (strlen(key) >= sizeof g_held) { copy_text(why, whycap, "the host name is too long"); return -1; }
  lock_take();
  for (t = GetTickCount(); !view_alive(); Sleep(100)) {
    if (GetTickCount() - t > 10000u) {
      g_held[0] = 0;
      copy_text(why, whycap, "the view is not running: the network permit is registered by it");
      LOG("[permit] no view is running, cannot register %s", host);
      lock_give();
      return -1;
    }
  }
  if (ieq(g_held, key) && g_held_epoch == ld(&g_epoch)) { lock_give(); return 0; }
  g_held[0] = 0;
  LOG("[permit] asking the view to register %s", key);
  seq = ld(&g_want) + 1u;
  copy_text(g_host, (int)sizeof g_host, key);
  st(&g_want, seq);
  rc = 0;
  for (t = GetTickCount(); ld(&g_done) != seq; Sleep(50)) {
    if (!view_alive()) { copy_text(why, whycap, "the view closed during the network request"); rc = -1; break; }
    if (GetTickCount() - t > 25000u) { copy_text(why, whycap, "the view did not answer the network request"); rc = -1; break; }
  }
  if (rc) { LOG("[permit] %s for %s", why, host); lock_give(); return -1; }
  if (ld(&g_pstate) != PERMIT_READY) {
    copy_text(why, whycap, g_text);
    LOG("[permit] refused for %s: %s", host, why);
    lock_give();
    return -1;
  }
  copy_text(g_held, (int)sizeof g_held, key);
  g_held_epoch = ld(&g_epoch);
  LOG("[permit] granted for %s (%s) after %u ms", host, g_text, GetTickCount() - t);
  lock_give();
  return 0;
}

/* build "scheme://host:port/" */
static void build_key(char *key, int cap, const char *scheme, const char *host, unsigned port)
{
  unsigned n = 0;
  const char *p;

  for (p = scheme; *p && n + 8 < (unsigned)cap; p++) key[n++] = *p;
  key[n++] = ':'; key[n++] = '/'; key[n++] = '/';
  for (p = host; *p && n + 8 < (unsigned)cap; p++) key[n++] = *p;
  key[n++] = ':';
  {
    char d[12];
    int i = 0;

    do d[i++] = (char)('0' + port % 10); while ((port /= 10) != 0);
    while (i && n + 2 < (unsigned)cap) key[n++] = d[--i];
  }
  if (n + 2 < (unsigned)cap) key[n++] = '/';
  key[n] = 0;
}

int permit_acquire_url(const char *scheme, const char *host, unsigned port, char *why, int whycap)
{
  char key[300];

  build_key(key, (int)sizeof key, scheme, host, port);
  return acquire_key(key, host, why, whycap);
}

/* the old call site: https on 443, as Homebrew 1.7.0 registers its hosts */
int permit_acquire(const char *host, char *why, int whycap)
{
  return permit_acquire_url("https", host, 443u, why, whycap);
}

int permit_held(const char *host)
{
  char key[300];

  if (!g_on || is_loopback(host)) return 1;
  build_key(key, (int)sizeof key, "https", host, 443u);   /* the same key permit_acquire() builds */
  return view_alive() && ieq(g_held, key) && g_held_epoch == ld(&g_epoch);
}

void permit_release(void)
{
  if (!g_on || !g_held[0]) return;
  lock_take();
  g_held[0] = 0;
  g_host[0] = 0;
  st(&g_want, ld(&g_want) + 1u);
  lock_give();
}
