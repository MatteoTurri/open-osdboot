/* libscf: the console settings made in the browser. */

#ifndef SCE_LIBSCF_H
#define SCE_LIBSCF_H

#include <eetypes.h>
#include <libcdvd.h>

/* sceScfGetAspect() */
#define SCE_ASPECT_43       0
#define SCE_ASPECT_FULL     1
#define SCE_ASPECT_169      2

/* sceScfGetDateNotation() */
#define SCE_DATE_YYYYMMDD   0
#define SCE_DATE_MMDDYYYY   1
#define SCE_DATE_DDMMYYYY   2

/* sceScfGetLanguage() */
#define SCE_JAPANESE_LANGUAGE   0
#define SCE_ENGLISH_LANGUAGE    1
#define SCE_FRENCH_LANGUAGE     2
#define SCE_SPANISH_LANGUAGE    3
#define SCE_GERMAN_LANGUAGE     4
#define SCE_ITALIAN_LANGUAGE    5
#define SCE_DUTCH_LANGUAGE      6
#define SCE_PORTUGUESE_LANGUAGE 7

/* sceScfGetSpdif() */
#define SCE_SPDIF_ON    0
#define SCE_SPDIF_OFF   1

/* sceScfGetSummerTime() */
#define SCE_SUMMERTIME_OFF  0
#define SCE_SUMMERTIME_ON   1

/* sceScfGetTimeNotation() */
#define SCE_TIME_24HOUR 0
#define SCE_TIME_12HOUR 1

/* Settings used on a development tool, which has no configuration of its own. */
typedef struct {
	short timeZone; /* minutes east of GMT */
	u_char aspect;
	u_char dateNotation;
	u_char language;
	u_char spdif;
	u_char summerTime;
	u_char timeNotation;
} sceScfT10kConfig;

void sceScfSetT10kConfig(sceScfT10kConfig *config);
int sceScfGetLanguage(void);
int sceScfGetAspect(void);
int sceScfGetSpdif(void);
int sceScfGetTimeZone(void);
int sceScfGetDateNotation(void);
int sceScfGetSummerTime(void);
int sceScfGetTimeNotation(void);
void sceScfGetGMTfromRTC(sceCdCLOCK *prtc);
void sceScfGetLocalTimefromRTC(sceCdCLOCK *prtc);

#endif /* SCE_LIBSCF_H */
