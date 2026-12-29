/* net_fw.c — WFP-файрвол IHU (порт из SPAppstore firewall_ihu.c).
 *
 * На устройстве исходящие соединения по умолчанию заблокированы (у системы свой
 * блокирующий подслой). Открываем «жёсткие» permit-правила (флаг 8 =
 * CLEAR_ACTION_RIGHT, чтобы перебороть блок устройства) на нужные порты через
 * fwpuclnt.dll (FwpmEngineOpen0 / FwpmSubLayerAdd0 / FwpmFilterAdd0).
 *
 * 32-битные раскладки fwpmtypes.h выверены Homebrew на реальном устройстве. */
#include "net_fw.h"
#include <ihu/ihu.h>

void fm_log(int level, const char *f, ...);
#define LOG(...)  fm_log(1, __VA_ARGS__)

typedef struct { unsigned a; unsigned short b, c; unsigned char d[8]; } fw_guid;
typedef struct { unsigned type; union { unsigned u; const void *p; } v; } fw_value;
typedef struct { fw_guid field; unsigned match; fw_value value; } fw_cond;
typedef struct {
  fw_guid key; const wchar_t *name, *text; unsigned flags; const void *provider; unsigned blob[2];
  fw_guid layer, sublayer; fw_value weight; unsigned nconds; fw_cond *conds; unsigned action; fw_guid callout;
  unsigned pad; unsigned context[4]; void *reserved; unsigned pad2; unsigned id[2]; fw_value effective;
} fw_filter;
typedef struct { fw_guid key; const wchar_t *name, *text; unsigned flags; const void *provider; unsigned blob[2]; unsigned short weight, pad; } fw_sublayer;
typedef struct { fw_guid key; const wchar_t *name, *text; unsigned flags, wait_, pid; const void *sid; const wchar_t *user; int kernel; } fw_session;

static const fw_guid LAYER_CONNECT_V4  = { 0xc38d57d1, 0x05a7, 0x4c33, { 0x90, 0x4f, 0x7f, 0xbc, 0xee, 0xe6, 0x0e, 0x82 } };
static const fw_guid COND_PROTOCOL     = { 0x3971ef2b, 0x623e, 0x4f9a, { 0x8c, 0xb1, 0x6e, 0x79, 0xb8, 0x06, 0xb9, 0xa7 } };
static const fw_guid COND_REMOTE_PORT  = { 0xc35a604d, 0xd22b, 0x4e1a, { 0x91, 0xb4, 0x68, 0xf6, 0x74, 0xee, 0x67, 0x4b } };
static const fw_guid OUR_SUBLAYER      = { 0x5a7c21e0, 0x91d4, 0x4b0e, { 0xa6, 0x1f, 0x53, 0x50, 0x41, 0x53, 0x00, 0xc1 } };

int net_allow_out(int on)
{
  typedef unsigned long (__stdcall *openfn)(const wchar_t *, unsigned, void *, const void *, HANDLE *);
  typedef unsigned long (__stdcall *h1fn)(HANDLE);
  typedef unsigned long (__stdcall *subfn)(HANDLE, const fw_sublayer *, void *);
  typedef unsigned long (__stdcall *addfn)(HANDLE, const fw_filter *, void *, void *);
  /* порты: TCP 80 (каталог и часть потоков), TCP 443 (логотипы по HTTPS),
   * TCP 8000 (потоки icecast), UDP 53 (DNS). */
  static const struct { unsigned char proto; unsigned short port; } RULE[4] = {
    { 6, 80 }, { 6, 443 }, { 6, 8000 }, { 17, 53 }
  };
  static const unsigned HIGH[2] = { 0xffffffffu, 0xffffffffu };
  static HANDLE eng;
  HANDLE m = LoadLibraryW(L"fwpuclnt.dll");
  openfn fopen_ = m ? (openfn)GetProcAddressW(m, L"FwpmEngineOpen0") : 0;
  h1fn fclose_ = m ? (h1fn)GetProcAddressW(m, L"FwpmEngineClose0") : 0;
  subfn fsub = m ? (subfn)GetProcAddressW(m, L"FwpmSubLayerAdd0") : 0;
  addfn fadd = m ? (addfn)GetProcAddressW(m, L"FwpmFilterAdd0") : 0;
  fw_session ses;
  fw_sublayer s;
  unsigned long r;
  int i;
  if (!fopen_ || !fclose_ || !fsub || !fadd) return -1;
  if (eng) {
    if (on) return 0;
    r = fclose_(eng);
    if (!r) eng = 0;
    return (int)r;
  }
  if (!on) return 0;
  memset(&ses, 0, sizeof ses);
  ses.name = ses.text = L"fmplay Radio"; ses.flags = 1;      /* FWPM_SESSION_FLAG_DYNAMIC */
  r = fopen_(0, 10, 0, &ses, &eng);                          /* 10: RPC_C_AUTHN_WINNT */
  if (r) { eng = 0; LOG("[fw] open %x", (unsigned)r); return (int)r; }
  memset(&s, 0, sizeof s);
  s.key = OUR_SUBLAYER; s.name = s.text = L"fmplay Radio"; s.weight = 0xffff;
  r = fsub(eng, &s, 0);
  if (r == 0x80320009u) r = 0;                               /* уже есть */
  for (i = 0; i < 4 && !r; i++) {
    fw_filter f;
    fw_cond c[2];
    unsigned id[2] = { 0, 0 };
    memset(&f, 0, sizeof f);
    memset(c, 0, sizeof c);
    c[0].field = COND_PROTOCOL; c[0].value.type = 1; c[0].value.v.u = RULE[i].proto;
    c[1].field = COND_REMOTE_PORT; c[1].value.type = 2; c[1].value.v.u = RULE[i].port;
    f.name = f.text = L"fmplay Radio: outgoing";
    f.flags = 8;                                             /* CLEAR_ACTION_RIGHT */
    f.layer = LAYER_CONNECT_V4; f.sublayer = OUR_SUBLAYER;
    f.weight.type = 4; f.weight.v.p = HIGH;
    f.nconds = 2; f.conds = c;
    f.action = 0x1002;                                       /* FWP_ACTION_PERMIT */
    r = fadd(eng, &f, 0, id);
    LOG("[fw] permit proto %u port %u: %x", (unsigned)RULE[i].proto, (unsigned)RULE[i].port, (unsigned)r);
  }
  if (r) { fclose_(eng); eng = 0; }
  return (int)r;
}