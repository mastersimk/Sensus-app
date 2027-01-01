/* aac_out.h - an fmplay station on the speaker. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum { AOUT_STOPPED = 0, AOUT_STARTING, AOUT_PLAYING, AOUT_NO_STREAM, AOUT_NO_DECODER, AOUT_NO_WAVE };

extern volatile int g_state;
extern volatile int g_gen;               /* the generation of the run: changes at every start and stop */
extern char g_url[512];

int aout_start(const char *url);
void aout_stop(void);

/* the SDK's libc has no strcmp/strncmp/strcpy: the few helpers the sources share */
int str_eq(const char *a, const char *b);
int str_start(const char *s, const char *p);
void str_copy(char *d, const char *s, int cap);

#ifdef __cplusplus
}
#endif
