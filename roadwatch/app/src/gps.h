/* gps.h - the unit's position out of QtVictoriaIF.dll (QVICIFLocation), as sensus-slint does it. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int gps_start(void);                                   /* 1: the unit took the request */
void gps_stop(void);
unsigned gps_read(int *longitude, int *latitude);      /* how many positions came; thousandths of an arcsecond */
int gps_last_sats(void);                               /* satellites in the last fix, if the unit says */
#ifdef __cplusplus
}
#endif
