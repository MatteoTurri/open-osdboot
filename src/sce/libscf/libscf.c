/* libscf 2300: OSD settings and conversion of the BCD clock from Japan time to GMT or local time. */

#include <stddef.h>
#include <stdio.h>
#include <assert.h>
#include <eekernel.h>
#include <sifdev.h>
#include <libscf.h>

#define ROMVER_LEN          14
#define ROMVER_REGION       4
#define ROMVER_T10K         'T'
#define OSD_CONFIG2_OFFSET  1   /* second byte of the extended settings */

#define MINUTES_PER_HOUR    60
#define HOURS_PER_DAY       24
#define JST_OFFSET          (9 * MINUTES_PER_HOUR)
#define RTC_LAST_YEAR       99
#define MONTHS_PER_YEAR     12
#define MONTH_LENGTHS       { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }

static char __ps2_libinfo__[16] = "PsIIlibscf  2300"; /* unused, but part of the layout */

/* Defaults for development tools until sceScfSetT10kConfig() is called. */
sceScfT10kConfig t10k_config = {
	JST_OFFSET,
	SCE_ASPECT_43,
	SCE_DATE_YYYYMMDD,
	SCE_JAPANESE_LANGUAGE,
	SCE_SPDIF_ON,
	SCE_SUMMERTIME_OFF,
	SCE_TIME_24HOUR,
};

char romver[16] = "";

/* Caches ROMVER while its first byte is nonzero.
 * 0160JC20010704 encodes the version, region, machine type and date. */
char *GetRomName(void)
{
	int fd;

	if (romver[0] == 0) {
		fd = sceOpen("rom0:ROMVER", SCE_RDONLY);
		if (fd == -1) { /* NOTE: bug: only -1 is reported and failed opens still reach sceRead */
			printf("Can't open rom0:ROMVER\n");
		}
		if (sceRead(fd, romver, ROMVER_LEN) == -1) { /* NOTE: bug: a short read can be cached */
			printf("Can't read rom error\n");
		}
		sceClose(fd);
	}
	return romver;
}

int IsT10K(void)
{
	if (romver[0] == 0) {
		GetRomName();
	}
	return romver[ROMVER_REGION] == ROMVER_T10K;
}

/* Version 0 only distinguishes Japanese from English. */
int sceScfGetLanguage(void)
{
	sceOsdConfigParam config;
	int language;

	GetOsdConfigParam(&config); /* redundant as written */
	if (IsT10K()) {
		language = t10k_config.language;
	} else {
		GetOsdConfigParam(&config);
		if (config.version == 0) {
			language = config.japLanguage;
		} else {
			language = config.language;
		}
	}
	return language;
}

void sceScfSetT10kConfig(sceScfT10kConfig *config)
{
	t10k_config = *config;
}

int sceScfGetAspect(void)
{
	sceOsdConfigParam config;

	if (IsT10K()) {
		return t10k_config.aspect;
	}
	GetOsdConfigParam(&config);
	return config.screenType;
}

int sceScfGetSpdif(void)
{
	sceOsdConfigParam config;

	if (IsT10K()) {
		return t10k_config.spdif;
	}
	GetOsdConfigParam(&config);
	return config.spdifMode;
}

/* Returns minutes east of GMT, assuming Japan on version 0 consoles. */
int sceScfGetTimeZone(void)
{
	sceOsdConfigParam config;
	int tz;

	if (IsT10K()) {
		tz = t10k_config.timeZone;
	} else {
		tz = JST_OFFSET;
		GetOsdConfigParam(&config);
		if (config.version != 0) {
			tz = config.timezoneOffset;
			printf("Timezone=%d\n", tz);
		}
	}
	return tz;
}

int sceScfGetDateNotation(void)
{
	sceOsdConfigParam config;
	sceOsdConfigParam2 config2;
	int notation;

	if (IsT10K()) {
		notation = t10k_config.dateNotation;
	} else {
		GetOsdConfigParam(&config);
		if (config.version == 0) {
			notation = SCE_DATE_YYYYMMDD;
		} else {
			GetOsdConfigParam2(&config2, sizeof(config2), OSD_CONFIG2_OFFSET);
			notation = config2.dateNotation;
			printf("DateNotation=%d\n", notation);
		}
	}
	return notation;
}

int sceScfGetSummerTime(void)
{
	sceOsdConfigParam config;
	sceOsdConfigParam2 config2;
	int summer;

	if (IsT10K()) {
		summer = t10k_config.summerTime;
	} else {
		GetOsdConfigParam(&config);
		if (config.version == 0) {
			summer = SCE_SUMMERTIME_OFF;
		} else {
			GetOsdConfigParam2(&config2, sizeof(config2), OSD_CONFIG2_OFFSET);
			summer = config2.summerTime;
			printf("SummerTime=%d\n", summer);
		}
	}
	return summer;
}

int sceScfGetTimeNotation(void)
{
	sceOsdConfigParam config;
	sceOsdConfigParam2 config2;
	int notation;

	if (IsT10K()) {
		notation = t10k_config.timeNotation;
	} else {
		GetOsdConfigParam(&config);
		if (config.version == 0) {
			notation = SCE_TIME_24HOUR;
		} else {
			GetOsdConfigParam2(&config2, sizeof(config2), OSD_CONFIG2_OFFSET);
			notation = config2.timeNotation;
			printf("TimeNotation=%d\n", notation);
		}
	}
	return notation;
}

/* Each ten counts as 16 in packed BCD, hence the adjustment of 6 per ten. */
static u_char tobcd(u_char c)
{
	/* clang-format off */
#line 281 /* the line number is part of the binary */
	assert(c <=99);
	/* clang-format on */
	return c / 10 * 6 + c;
}

static u_char frombcd(u_char c)
{
	u_char adjust;

#line 294 /* the line number is part of the binary */
	assert(c <= 0x99);
	adjust = (c >> 4) * 6;
	return c - adjust;
}

/* Both conversions leave the status and padding bytes alone. */
static void convertfrombcd(sceCdCLOCK *prtc)
{
#line 306 /* the line number is part of the binary */
	assert(prtc != NULL);
	prtc->year = frombcd(prtc->year);
	prtc->month = frombcd(prtc->month);
	prtc->day = frombcd(prtc->day);
	prtc->hour = frombcd(prtc->hour);
	prtc->minute = frombcd(prtc->minute);
	prtc->second = frombcd(prtc->second);
}

static void converttobcd(sceCdCLOCK *prtc)
{
#line 321 /* the line number is part of the binary */
	assert(prtc != NULL);
	prtc->year = tobcd(prtc->year);
	prtc->month = tobcd(prtc->month);
	prtc->day = tobcd(prtc->day);
	prtc->hour = tobcd(prtc->hour);
	prtc->minute = tobcd(prtc->minute);
	prtc->second = tobcd(prtc->second);
}

/* The RTC year runs from 00 to 99, with 00 a leap year. */
static void adddate(sceCdCLOCK *prtc)
{
	char days[MONTHS_PER_YEAR] = MONTH_LENGTHS;

#line 336 /* the line number is part of the binary */
	assert(prtc != NULL);
	prtc->day++;
	if (prtc->year % 4 == 0) {
		days[1] = 29;
	}
	if (prtc->day > days[prtc->month - 1]) {
		prtc->day = 1;
		prtc->month++;
		if (prtc->month == MONTHS_PER_YEAR + 1) {
			if (prtc->year == RTC_LAST_YEAR) {
				prtc->year = 0;
			} else {
				prtc->year++;
			}
			prtc->month = 1;
		}
	}
}

static void subdate(sceCdCLOCK *prtc)
{
	char days[MONTHS_PER_YEAR] = MONTH_LENGTHS;

#line 360 /* the line number is part of the binary */
	assert(prtc != NULL);
	prtc->day--;
	if (prtc->year % 4 == 0) {
		days[1] = 29;
	}
	if (prtc->day == 0) {
		prtc->month--;
		if (prtc->month == 0) {
			if (prtc->year == 0) {
				prtc->year = RTC_LAST_YEAR;
			} else {
				prtc->year--;
			}
			prtc->month = MONTHS_PER_YEAR;
		}
		prtc->day = days[prtc->month - 1];
	}
}

static void addhour(sceCdCLOCK *prtc)
{
#line 385 /* the line number is part of the binary */
	assert(prtc != NULL);
	prtc->hour++;
	if (prtc->hour == HOURS_PER_DAY) {
		prtc->hour = 0;
		adddate(prtc);
	}
}

static void subhour(sceCdCLOCK *prtc)
{
#line 398 /* the line number is part of the binary */
	assert(prtc != NULL);
	if (prtc->hour == 0) {
		prtc->hour = HOURS_PER_DAY - 1;
		subdate(prtc);
	} else {
		prtc->hour--;
	}
}

/* Shifts the BCD clock in place by up to a day in either direction. */
static void AdjustTime(sceCdCLOCK *prtc, int diff)
{
	int min;

	/* clang-format off */
#line 416 /* the line number is part of the binary */
	assert(prtc != NULL);
	assert(-60*24<=diff && diff <= 60*24);
	/* clang-format on */
	convertfrombcd(prtc);
	min = prtc->minute + diff;
	if (min >= 0) {
		while (min > MINUTES_PER_HOUR) { /* NOTE: bug: positive multiples of 60 leave minute 60 */
			min -= MINUTES_PER_HOUR;
			addhour(prtc);
		}
	} else {
		while (min < 0) {
			min += MINUTES_PER_HOUR;
			subhour(prtc);
		}
	}
	prtc->minute = min;
	converttobcd(prtc);
}

void sceScfGetGMTfromRTC(sceCdCLOCK *prtc)
{
#line 444 /* the line number is part of the binary */
	assert(prtc != NULL);
	AdjustTime(prtc, -JST_OFFSET);
}

void sceScfGetLocalTimefromRTC(sceCdCLOCK *prtc)
{
	int diff;

	diff = sceScfGetTimeZone() - JST_OFFSET + sceScfGetSummerTime() * MINUTES_PER_HOUR;
#line 455 /* the line number is part of the binary */
	assert(prtc != NULL);
	AdjustTime(prtc, diff);
}
