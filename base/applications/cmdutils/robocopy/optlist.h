/*
 * PROJECT:     LiberNT Robocopy
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Options of the command, in the order of the help
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef enum _RC_OPTION_ID
{
    OptSubfolders, OptEmpty, OptLevels, OptRestart, OptBackup, OptRestartBackup, OptUnbuffered, OptEfsraw, OptCopy,
    OptSec, OptCopyall, OptNocopy, OptSecfix, OptTimfix, OptPurge, OptMir, OptMov, OptMove, OptAplus, OptAminus,
    OptCreate, OptFat, OptShort, OptMon, OptMot, OptRh, OptPf, OptIpg, OptSj, OptSl, OptMt, OptDcopy, OptNodcopy,
    OptNooffload, OptCompress, OptSparse, OptNoclone, OptIomax, OptIorate, OptThreshold, OptArchive,
    OptArchiveReset, OptIa, OptXa, OptXf, OptXd, OptXc, OptXn, OptXo, OptXx, OptXl, OptIs, OptIt, OptIm, OptMax,
    OptMin, OptMaxage, OptMinage, OptMaxlad, OptMinlad, OptFft, OptDst, OptXj, OptXjd, OptXjf, OptRetry, OptWait,
    OptReg, OptTbd, OptLfsm, OptList, OptReportExtra, OptVerbose, OptTs, OptFp, OptBytes, OptNs, OptNc, OptNfl,
    OptNdl, OptNp, OptEta, OptLog, OptLogadd, OptUnilog, OptUnilogadd, OptTee, OptNjh, OptNjs, OptUnicode, OptJob,
    OptSave, OptQuit, OptNosd, OptNodd, OptIf, OptSd, OptDd, OptCount
} RC_OPTION_ID;
