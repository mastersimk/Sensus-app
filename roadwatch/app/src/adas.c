/* adas.c - the unit's ADAS information (road signs and the like) through QtVictoriaIF.dll.
 *
 *   QVICIFCarStat::GetInstance -> Initialize -> AddEventCallback(&callback) -> RequestADASInformation()
 *
 * The callback interface AbstractQVICIFCarStatCallBack is an array of virtual methods; which slot carries the
 * ADAS data is not documented anywhere yet. So every slot of our table is a small watchdog that logs the slot
 * number and the three arguments - one car trip with this program will tell us which slot is the ADAS one
 * and what the bytes in it are. Nothing here writes to the car. */
#include "adas.h"
#include "util.h"
#include <ihu/ihu.h>

void fm_log(int level, const char *f, ...);
#define LOG(...) fm_log(1, __VA_ARGS__)

static struct {
  int loaded;
  void *(*instance)(void);
  void (*init)(void *);
  BOOL (*add)(void *, const void *);
  BOOL (*del)(void *, const void *);
  void (*req)(void *);
  void *obj;
} cs;

static volatile unsigned sig_seq;
static char sig_text[400];

static void adas_slot(int n, unsigned r1, unsigned r2, unsigned r3)
{
  unsigned k = sig_seq;
  fmt(sig_text, sizeof sig_text, "slot %d: %08x %08x %08x", n, r1, r2, r3);
  __atomic_store_n(&sig_seq, k + 1, __ATOMIC_SEQ_CST);
  LOG("[adas] slot %d r1=%08x r2=%08x r3=%08x", n, r1, r2, r3);
}

/* one little function per slot: self in a, the rest after it */
#define SLOT(n) static void cs_slot_##n(unsigned self, unsigned r1, unsigned r2, unsigned r3) \
  { (void)self; adas_slot(n, r1, r2, r3); }
SLOT(0)  SLOT(1)  SLOT(2)  SLOT(3)  SLOT(4)  SLOT(5)  SLOT(6)  SLOT(7)
SLOT(8)  SLOT(9)  SLOT(10) SLOT(11) SLOT(12) SLOT(13) SLOT(14) SLOT(15)
SLOT(16) SLOT(17) SLOT(18) SLOT(19) SLOT(20) SLOT(21) SLOT(22) SLOT(23)
SLOT(24) SLOT(25) SLOT(26) SLOT(27) SLOT(28) SLOT(29) SLOT(30) SLOT(31)

static void *const cs_table[32] = {
  (void *)cs_slot_0,  (void *)cs_slot_1,  (void *)cs_slot_2,  (void *)cs_slot_3,
  (void *)cs_slot_4,  (void *)cs_slot_5,  (void *)cs_slot_6,  (void *)cs_slot_7,
  (void *)cs_slot_8,  (void *)cs_slot_9,  (void *)cs_slot_10, (void *)cs_slot_11,
  (void *)cs_slot_12, (void *)cs_slot_13, (void *)cs_slot_14, (void *)cs_slot_15,
  (void *)cs_slot_16, (void *)cs_slot_17, (void *)cs_slot_18, (void *)cs_slot_19,
  (void *)cs_slot_20, (void *)cs_slot_21, (void *)cs_slot_22, (void *)cs_slot_23,
  (void *)cs_slot_24, (void *)cs_slot_25, (void *)cs_slot_26, (void *)cs_slot_27,
  (void *)cs_slot_28, (void *)cs_slot_29, (void *)cs_slot_30, (void *)cs_slot_31,
};
static struct { void *const *table; } cs_callback = { cs_table };

int adas_start(void)
{
  HANDLE m;
  void *o;

  if (!cs.loaded) {
    cs.loaded = 1;
    m = LoadLibraryW(L"QtVictoriaIF.dll");
    if (!m) { LOG("[adas] QtVictoriaIF.dll cannot be loaded"); return 0; }
    *(void **)&cs.instance = (void *)GetProcAddressW(m, L"?GetInstance@QVICIFCarStat@@SAPAV1@XZ");
    *(void **)&cs.init = (void *)GetProcAddressW(m, L"?Initialize@QVICIFCarStat@@QAAXXZ");
    *(void **)&cs.add = (void *)GetProcAddressW(m, L"?AddEventCallback@QVICIFCarStat@@QAA_NPBVAbstractQVICIFCarStatCallBack@@@Z");
    *(void **)&cs.del = (void *)GetProcAddressW(m, L"?DeleteEventCallback@QVICIFCarStat@@QAA_NPBVAbstractQVICIFCarStatCallBack@@@Z");
    *(void **)&cs.req = (void *)GetProcAddressW(m, L"?RequestADASInformation@QVICIFCarStat@@QBAXXZ");
    LOG("[adas] CarStat: %d %d %d %d %d", cs.instance != 0, cs.init != 0, cs.add != 0, cs.del != 0, cs.req != 0);
  }
  if (!cs.instance || !cs.init || !cs.add || !cs.req) return 0;
  o = cs.instance();
  if (!o) { LOG("[adas] GetInstance gave nothing"); return 0; }
  cs.init(o);
  {
    int added = cs.add(o, &cs_callback) & 0xff;
    LOG("[adas] AddEventCallback: %d", added);
    if (!added) return 0;
  }
  cs.obj = o;
  cs.req(o);
  LOG("[adas] RequestADASInformation asked");
  return 1;
}

void adas_poke(void)
{
  if (cs.obj && cs.req) cs.req(cs.obj);
}

unsigned adas_seq(void) { return __atomic_load_n(&sig_seq, __ATOMIC_SEQ_CST); }
const char *adas_text(void) { return sig_text; }
