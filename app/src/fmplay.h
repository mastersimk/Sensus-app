/* fmplay.h - the catalog of fmplay.ru and the HTTP GET that fetches it. */
#pragma once
#include <ihu/ihu.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FM_NAME_MAX 96
#define FM_URL_MAX  256
#define FM_KEY_MAX  64
#define FM_LOGO_MAX 128
#define FM_CAT_MAX  16

typedef struct {
  char key[FM_KEY_MAX];
  char name[FM_NAME_MAX];
  char url[FM_URL_MAX];
  char url_hi[FM_URL_MAX];
  char url_low[FM_URL_MAX];
  char logo[FM_LOGO_MAX];
  char category[FM_CAT_MAX];
} FmStation;

typedef void (*FmProgress)(int got, int cap);

/* parses the catalog; returns how many stations went into out */
int fm_stations_json(const char *json, int len, FmStation *out, int cap);

/* the stream URL of a station: the best one on an fmplay.ru host (fed.fmplay.ru, reg.fmplay.ru), else the first */
const char *fm_stream_url(const FmStation *s);

/* GET over ws2.dll; *out is allocated with ihu_alloc (call ihu_free). 1 on success */
int fm_http_get(const char *url, char **out, int *out_len, FmProgress progress);

/* последняя ошибка fm_http_get: 0 — успех; <0 — не сетевой шаг (см. fmplay.c);
 * >0 — код Winsock (10013 — файрвол, 10050/10051/10065 — нет маршрута, 10060/10061 — нет ответа). */
int fm_http_err(void);

#ifdef __cplusplus
}
#endif
