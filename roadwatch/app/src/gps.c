/* gps.c - position through QtVictoriaIF.dll: QVICIFLocation.
 *
 * Taken from sensus-slint (host/net/net.c) - the same calls Nearby uses on a car, where the positions were right.
 * The callback comes on a thread of the unit's own; the four fixed words and the satellites pointer are passed
 * to it, as the DLL does. */
#include "gps.h"
#include <ihu/ihu.h>

static struct {
  int state;
  void *(*instance)(void);
  void (*init)(void *);
  BOOL (*on)(void *, const void *);
  BOOL (*off)(void *);
  BOOL (*request)(void *, int);
} loc;

static volatile int fix_x, fix_y, fix_sats;
static volatile unsigned fix_n;

static void nothing(void) {}

/* 24 bytes by value, longitude and latitude first; the unit calls from a thread of its own */
static void fix(void *self, int x, int y, unsigned a, unsigned b, unsigned c, unsigned d,
                const void *satellites, int n)
{
  unsigned k = fix_n;
  (void)self; (void)a; (void)b; (void)c; (void)d; (void)satellites;
  __atomic_store_n(&fix_n, k + 1, __ATOMIC_SEQ_CST);
  __atomic_store_n(&fix_x, x, __ATOMIC_SEQ_CST);
  __atomic_store_n(&fix_y, y, __ATOMIC_SEQ_CST);
  __atomic_store_n(&fix_sats, n, __ATOMIC_SEQ_CST);
  __atomic_store_n(&fix_n, k + 2, __ATOMIC_SEQ_CST);
}

#define N (void *)nothing
static void *const loc_table[24] = {
  N, (void *)fix, N, N, N, N, N, N, N, N, N, N,
  N, N, N, N, N, N, N, N, N, N, N, N
};
static struct { void *const *table; } loc_callback = { loc_table };

static void *loc_proc(HANDLE m, const wchar_t *name)
{
  return (void *)GetProcAddressW(m, name);
}

int gps_start(void)
{
  HANDLE m;
  void *o;

  if (!loc.state) {
    m = LoadLibraryW(L"QtVictoriaIF.dll");
    if (!m) return 0;
    *(void **)&loc.instance = loc_proc(m, L"?GetInstance@QVICIFLocation@@SAPAV1@XZ");
    *(void **)&loc.init = loc_proc(m, L"?Initialize@QVICIFLocation@@QAAXXZ");
    *(void **)&loc.on = loc_proc(m, L"?SetOnEventCallback@QVICIFLocation@@QAA_NPAVAbstractQVICIFLocationCallback@@@Z");
    *(void **)&loc.off = loc_proc(m, L"?SetOffEventCallback@QVICIFLocation@@QAA_NXZ");
    *(void **)&loc.request = loc_proc(m, L"?RequestGNSSData@QVICIFLocation@@QBA_N_N@Z");
    loc.state = (loc.instance && loc.init && loc.on && loc.off && loc.request) ? 1 : 2;
  }
  if (loc.state != 1) return 0;
  o = loc.instance();
  if (!o) return 0;
  __atomic_store_n(&fix_n, 0, __ATOMIC_SEQ_CST);
  loc.init(o);
  loc.on(o, &loc_callback);
  loc.request(o, 1);
  return 1;
}

void gps_stop(void)
{
  void *o = loc.state == 1 ? loc.instance() : 0;
  if (o) { loc.request(o, 0); loc.off(o); }
}

unsigned gps_read(int *x, int *y)
{
  for (;;) {
    unsigned a = __atomic_load_n(&fix_n, __ATOMIC_SEQ_CST);
    *x = __atomic_load_n(&fix_x, __ATOMIC_SEQ_CST);
    *y = __atomic_load_n(&fix_y, __ATOMIC_SEQ_CST);
    if (!(a & 1) && a == __atomic_load_n(&fix_n, __ATOMIC_SEQ_CST)) return a / 2;
    Sleep(1);
  }
}

int gps_last_sats(void) { return __atomic_load_n(&fix_sats, __ATOMIC_SEQ_CST); }
