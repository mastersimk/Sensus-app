/* adas.h - try the unit's ADAS information (road signs) through QtVictoriaIF.dll: QVICIFCarStat. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int adas_start(void);              /* 1: the unit took the callback */
void adas_poke(void);              /* ask for the ADAS information again */
unsigned adas_seq(void);           /* grows with every callback the unit makes */
const char *adas_text(void);       /* last callback, as text */
#ifdef __cplusplus
}
#endif
