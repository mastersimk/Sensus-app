/* net_route.c — маршрутизация к интернету на IHU (порт из SPAppstore route_ihu.c).
 *
 * На устройстве интернет доступен не через маршрут по умолчанию, а через адаптер
 * телефона (Bluetooth-PAN) или OEM-линк. Обычный connect() не находит маршрут и
 * падает с 10050/10051/10065. Тогда: найти адаптер с настоящим шлюзом, добавить
 * /32 маршрут к цели через его шлюз и привязать сокет к этому адаптеру.
 *
 * Смещения IP_ADAPTER_INFO (IpAddressList +0x1b0, GatewayList +0x1d8, Index +0x19c,
 * Next +0) подтверждены на устройстве — как в Homebrew (aaayd/SPAppstore). */
#include "net_route.h"
#include <ihu/ihu.h>

void fm_log(int level, const char *f, ...);
#define LOG(...)  fm_log(1, __VA_ARGS__)

static HANDLE g_ws2, g_iphlp;
static int (__stdcall *w_bind)(unsigned, const void *, int);
static int (__stdcall *w_wsaerr)(void);
typedef unsigned long (__stdcall *gai_fn)(void *, unsigned long *);
typedef unsigned long (__stdcall *cife_fn)(void *);
static gai_fn w_getinfo;
static cife_fn w_addroute;

int net_route_init(void)
{
  if (g_ws2 && g_iphlp) return (w_bind && w_wsaerr && w_getinfo && w_addroute) ? 1 : 0;
  if (!g_ws2) {
    g_ws2 = LoadLibraryW(L"ws2.dll");
    if (g_ws2) {
      w_bind = (int (__stdcall *)(unsigned, const void *, int))GetProcAddressW(g_ws2, L"bind");
      w_wsaerr = (int (__stdcall *)(void))GetProcAddressW(g_ws2, L"WSAGetLastError");
    }
  }
  if (!g_iphlp) {
    g_iphlp = LoadLibraryW(L"iphlpapi.dll");
    if (g_iphlp) {
      w_getinfo = (gai_fn)GetProcAddressW(g_iphlp, L"GetAdaptersInfo");
      w_addroute = (cife_fn)GetProcAddressW(g_iphlp, L"CreateIpForwardEntry");
    }
  }
  return (w_bind && w_wsaerr && w_getinfo && w_addroute) ? 1 : 0;
}

int net_last_error(void)
{
  if (!w_wsaerr) net_route_init();
  return w_wsaerr ? w_wsaerr() : 10050;
}

/* dotted-quad -> u32 в сетевом порядке в памяти (как Homebrew parse_ip) */
static int parse_ip(const char *s, unsigned *out)
{
  unsigned v = 0, ip = 0, digits = 0, parts = 0;
  for (;; s++) {
    if (*s >= '0' && *s <= '9') { v = v * 10 + (unsigned)(*s - '0'); if (++digits > 3 || v > 255) return 0; }
    else if (*s == '.' || *s == 0) {
      if (!digits) return 0;
      if (parts < 4) ip |= v << (8 * parts);
      parts++; v = 0; digits = 0;
      if (*s == 0) break;
      if (parts > 3) return 0;
    } else return 0;
  }
  if (parts != 4) return 0;
  *out = ip;
  return 1;
}

/* адаптер с настоящим шлюзом — тот, что выходит в интернет */
static int find_gw(unsigned *addr, unsigned *gw, unsigned *ifidx)
{
  unsigned long sz = 0;
  unsigned char *buf, *a;
  if (!net_route_init() || !w_getinfo) return 0;
  w_getinfo(0, &sz);
  if (!sz || sz > 65536) return 0;
  buf = (unsigned char *)ihu_alloc(sz);
  if (!buf) return 0;
  if (w_getinfo(buf, &sz) == 0) {
    for (a = buf; a; a = *(unsigned char **)a) {
      const char *as = (const char *)(a + 0x1b0);     /* IpAddressList.IpAddress.String */
      const char *gs = (const char *)(a + 0x1d8);     /* GatewayList.IpAddress.String */
      unsigned aip = 0, gip = 0;
      if (parse_ip(gs, &gip) && gip && parse_ip(as, &aip) && aip) {
        if (addr) *addr = aip;
        if (gw) *gw = gip;
        if (ifidx) *ifidx = *(unsigned *)(a + 0x19c); /* IP_ADAPTER_INFO.Index */
        ihu_free(buf);
        return 1;
      }
    }
  }
  ihu_free(buf);
  return 0;
}

/* привязать сокет к интернет-адаптеру перед connect */
void net_bind_internet(unsigned sock, unsigned target)
{
  struct { unsigned short fam, port; unsigned char a[4]; unsigned char z[8]; } la;
  unsigned aip = 0;
  if ((target & 0xff) == 127) return;               /* 127.x: loopback, не привязываем */
  if (!net_route_init() || !w_bind || !w_getinfo) return;
  if (!find_gw(&aip, 0, 0)) return;
  memset(&la, 0, sizeof la);
  la.fam = 2;
  memcpy(la.a, &aip, 4);
  w_bind(sock, &la, sizeof la);
}

/* /32 маршрут к адресу назначения через шлюз телефона. MIB_IPFORWARDROW: 14 DWORD. */
int net_add_host_route(unsigned dest)
{
  unsigned gw = 0, ifidx = 0, row[14];
  const unsigned char *d = (const unsigned char *)&dest;
  unsigned long r;
  if (!net_route_init() || !w_addroute) return -1;
  if (!find_gw(0, &gw, &ifidx)) return -1;
  memset(row, 0, sizeof row);
  row[0] = dest;                       /* dwForwardDest (network order) */
  row[1] = 0xFFFFFFFFu;                /* dwForwardMask: /32 */
  row[3] = gw;                          /* dwForwardNextHop */
  row[4] = ifidx;                       /* dwForwardIfIndex */
  row[5] = 4;                           /* dwForwardType: remote (indirect) */
  row[6] = 3;                           /* dwForwardProto: MIB_IPPROTO_NETMGMT */
  row[9] = 1;                           /* dwForwardMetric1 */
  row[10] = row[11] = row[12] = row[13] = 0xFFFFFFFFu;
  r = w_addroute(row);
  if (r != 0 && r != 5010u) return -1;  /* 5010: ERROR_OBJECT_ALREADY_EXISTS */
  LOG("[net] route %u.%u.%u.%u/32 via if %u", (unsigned)d[0], (unsigned)d[1], (unsigned)d[2], (unsigned)d[3], ifidx);
  return 0;
}