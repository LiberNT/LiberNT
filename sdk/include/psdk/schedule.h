/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Directory service replication schedule definitions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _SCHEDULE_H_
#define _SCHEDULE_H_

#ifdef __cplusplus
extern "C" {
#endif

#define SCHEDULE_INTERVAL   0
#define SCHEDULE_BANDWIDTH  1
#define SCHEDULE_PRIORITY   2

typedef struct _SCHEDULE_HEADER
{
    ULONG Type;
    ULONG Offset;
} SCHEDULE_HEADER, *PSCHEDULE_HEADER;

typedef struct _SCHEDULE
{
    ULONG Size;
    ULONG Bandwidth;
    ULONG NumberOfSchedules;
    SCHEDULE_HEADER Schedules[1];
} SCHEDULE, *PSCHEDULE;

#define SCHEDULE_DATA_ENTRIES (7 * 24)

#ifdef __cplusplus
}
#endif

#endif /* _SCHEDULE_H_ */
