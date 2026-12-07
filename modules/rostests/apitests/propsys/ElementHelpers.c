/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the PROPVARIANT and VARIANT element, default and array helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <objbase.h>
#include <oleauto.h>
#include <propvarutil.h>

/* Each line is what Windows 11 produced for the same call and formatting */
static const char *const Golden[] =
{
    "PV count empty 0",
    "PV count i2 1",
    "PV count ui2 1",
    "PV count i4 1",
    "PV count ui4 1",
    "PV count i8 1",
    "PV count ui8 1",
    "PV count bool 1",
    "PV count r8 1",
    "PV count ft 1",
    "PV count veci4 2",
    "PV count vecui4 2",
    "PV count veclpwstr 2",
    "PV count arrayi4 3",
    "PV count lpwstr 1",
    "PV count bstr 1",
    "PV elem empty 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem empty 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem empty 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i2 0 i2 0 -5 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i2 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i2 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui2 0 i2 80070057 0 u2 0 6 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui2 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui2 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i4 0 i2 80070057 0 u2 80070057 0 i4 0 -7 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i4 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i4 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui4 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 0 8 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui4 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui4 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i8 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 0 -4294967296 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i8 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem i8 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui8 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 0 4294967296 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui8 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ui8 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem bool 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 0 1 d 80070057 0 ft 80070057 0.0",
    "PV elem bool 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem bool 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem r8 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 0 2.75 ft 80070057 0.0",
    "PV elem r8 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem r8 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ft 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 0 2.1",
    "PV elem ft 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem ft 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem veci4 0 i2 80070057 0 u2 80070057 0 i4 0 7 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem veci4 1 i2 80070057 0 u2 80070057 0 i4 0 -9 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem veci4 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem vecui4 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 0 8 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem vecui4 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 0 9 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem vecui4 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem veclpwstr 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem veclpwstr 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem veclpwstr 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem arrayi4 0 i2 80070057 0 u2 80070057 0 i4 0 10 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem arrayi4 1 i2 80070057 0 u2 80070057 0 i4 0 11 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem arrayi4 2 i2 80070057 0 u2 80070057 0 i4 0 12 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem lpwstr 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem lpwstr 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem lpwstr 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem bstr 0 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem bstr 1 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV elem bstr 2 i2 80070057 0 u2 80070057 0 i4 80070057 0 u4 80070057 0 i8 80070057 0 u8 80070057 0 b 80070057 77 d 80070057 0 ft 80070057 0.0",
    "PV vecelem empty 0 80070057 vt 0 [-]",
    "PV vecelem empty 1 80070057 vt 0 [-]",
    "PV vecelem empty 2 80070057 vt 0 [-]",
    "PV vecelem i2 0 0 vt 2 [-5]",
    "PV vecelem i2 1 80070057 vt 0 [-]",
    "PV vecelem i2 2 80070057 vt 0 [-]",
    "PV vecelem ui2 0 0 vt 12 [6]",
    "PV vecelem ui2 1 80070057 vt 0 [-]",
    "PV vecelem ui2 2 80070057 vt 0 [-]",
    "PV vecelem i4 0 0 vt 3 [-7]",
    "PV vecelem i4 1 80070057 vt 0 [-]",
    "PV vecelem i4 2 80070057 vt 0 [-]",
    "PV vecelem ui4 0 0 vt 13 [8]",
    "PV vecelem ui4 1 80070057 vt 0 [-]",
    "PV vecelem ui4 2 80070057 vt 0 [-]",
    "PV vecelem i8 0 0 vt 14 [-4294967296]",
    "PV vecelem i8 1 80070057 vt 0 [-]",
    "PV vecelem i8 2 80070057 vt 0 [-]",
    "PV vecelem ui8 0 0 vt 15 [4294967296]",
    "PV vecelem ui8 1 80070057 vt 0 [-]",
    "PV vecelem ui8 2 80070057 vt 0 [-]",
    "PV vecelem bool 0 0 vt b [-1]",
    "PV vecelem bool 1 80070057 vt 0 [-]",
    "PV vecelem bool 2 80070057 vt 0 [-]",
    "PV vecelem r8 0 0 vt 5 [2.75]",
    "PV vecelem r8 1 80070057 vt 0 [-]",
    "PV vecelem r8 2 80070057 vt 0 [-]",
    "PV vecelem ft 0 0 vt 40 [1601/01/01:00:14:18.993]",
    "PV vecelem ft 1 80070057 vt 0 [-]",
    "PV vecelem ft 2 80070057 vt 0 [-]",
    "PV vecelem veci4 0 0 vt 3 [7]",
    "PV vecelem veci4 1 0 vt 3 [-9]",
    "PV vecelem veci4 2 80070057 vt 0 [-]",
    "PV vecelem vecui4 0 0 vt 13 [8]",
    "PV vecelem vecui4 1 0 vt 13 [9]",
    "PV vecelem vecui4 2 80070057 vt 0 [-]",
    "PV vecelem veclpwstr 0 0 vt 1f [x]",
    "PV vecelem veclpwstr 1 0 vt 1f [y]",
    "PV vecelem veclpwstr 2 80070057 vt 0 [-]",
    "PV vecelem arrayi4 0 0 vt 3 [10]",
    "PV vecelem arrayi4 1 0 vt 3 [11]",
    "PV vecelem arrayi4 2 0 vt 3 [12]",
    "PV vecelem lpwstr 0 0 vt 1f [12]",
    "PV vecelem lpwstr 1 80070057 vt 0 [-]",
    "PV vecelem lpwstr 2 80070057 vt 0 [-]",
    "PV vecelem bstr 0 0 vt 1f [13]",
    "PV vecelem bstr 1 80070057 vt 0 [-]",
    "PV vecelem bstr 2 80070057 vt 0 [-]",
    "PV vecfrom empty 80004005 vt 0 n 0 [-]",
    "PV vecfrom i2 0 vt 1002 n 1 [-5]",
    "PV vecfrom ui2 0 vt 1012 n 1 [6]",
    "PV vecfrom i4 0 vt 1003 n 1 [-7]",
    "PV vecfrom ui4 0 vt 1013 n 1 [8]",
    "PV vecfrom i8 0 vt 1014 n 1 [-4294967296]",
    "PV vecfrom ui8 0 vt 1015 n 1 [4294967296]",
    "PV vecfrom bool 0 vt 100b n 1 [-1]",
    "PV vecfrom r8 0 vt 1005 n 1 [2.75]",
    "PV vecfrom ft 0 vt 1040 n 1 [1601/01/01:00:14:18.993]",
    "PV vecfrom veci4 80004005 vt 0 n 0 [-]",
    "PV vecfrom vecui4 80004005 vt 0 n 0 [-]",
    "PV vecfrom veclpwstr 80004005 vt 0 n 0 [-]",
    "PV vecfrom arrayi4 80004005 vt 0 n 0 [-]",
    "PV vecfrom lpwstr 0 vt 101f n 1 [12]",
    "PV vecfrom bstr 0 vt 101f n 1 [13]",
    "PV strvec [a; b] 0 vt 101f n 2 [a] [b]",
    "PV strvec [ a ;b ] 0 vt 101f n 2 [a] [b]",
    "PV strvec [] 0 vt 101f n 0",
    "PV strvec [;] 0 vt 101f n 0",
    "PV strvec [a;;b] 0 vt 101f n 2 [a] [b]",
    "PV strvec [  ] 0 vt 101f n 0",
    "PV strvec [a] 0 vt 101f n 1 [a]",
    "PV strvec [(null)] 0 vt 0",
    "PV default empty b 2 i2 33 i4 44 i8 55 u2 66 u8 88 d 9.5",
    "PV default s12 b 1 i2 12 i4 12 i8 12 u2 12 u8 12 d 12",
    "PV default sabc b 2 i2 33 i4 44 i8 55 u2 66 u8 88 d 9.5",
    "PV default r8 b 1 i2 3 i4 3 i8 3 u2 3 u8 3 d 2.75",
    "PV default i8big b 1 i2 33 i4 44 i8 4886718345 u2 66 u8 4886718345 d 4.88672e+009",
    "PV default strue b 1 i2 33 i4 44 i8 55 u2 66 u8 88 d 9.5",
    "VA get empty b 0 0 i2 0 0 u2 0 0 i4 0 0 u4 0 0 i8 0 0 u8 0 0 d 0 0",
    "VA def empty b 2 i2 33 u2 44 i4 55 u4 66 i8 77 u8 88 d 9.5",
    "VA get null b 0 0 i2 0 0 u2 0 0 i4 0 0 u4 0 0 i8 0 0 u8 0 0 d 0 0",
    "VA def null b 0 i2 0 u2 0 i4 0 u4 0 i8 0 u8 0 d 0",
    "VA get i4_5 b 0 1 i2 0 5 u2 0 5 i4 0 5 u4 0 5 i8 0 5 u8 0 5 d 0 5",
    "VA def i4_5 b 1 i2 5 u2 5 i4 5 u4 5 i8 5 u8 5 d 5",
    "VA get s12 b 0 1 i2 0 12 u2 0 12 i4 0 12 u4 0 12 i8 0 12 u8 0 12 d 0 12",
    "VA def s12 b 1 i2 12 u2 12 i4 12 u4 12 i8 12 u8 12 d 12",
    "VA get s12sp b 0 1 i2 80028ca0 0 u2 80028ca0 0 i4 80028ca0 0 u4 80028ca0 0 i8 80028ca0 0 u8 80028ca0 0 d 80028ca0 0",
    "VA def s12sp b 1 i2 33 u2 44 i4 55 u4 66 i8 77 u8 88 d 9.5",
    "VA get sabc b 80020005 0 i2 80028ca0 0 u2 80028ca0 0 i4 80028ca0 0 u4 80028ca0 0 i8 80028ca0 0 u8 80028ca0 0 d 80028ca0 0",
    "VA def sabc b 2 i2 33 u2 44 i4 55 u4 66 i8 77 u8 88 d 9.5",
    "VA get r8 b 0 1 i2 0 3 u2 0 3 i4 0 3 u4 0 3 i8 0 3 u8 0 3 d 0 2.75",
    "VA def r8 b 1 i2 3 u2 3 i4 3 u4 3 i8 3 u8 3 d 2.75",
    "VA get booltrue b 0 1 i2 0 -1 u2 0 65535 i4 0 -1 u4 0 4294967295 i8 0 -1 u8 0 18446744073709551615 d 0 -1",
    "VA def booltrue b 1 i2 -1 u2 65535 i4 -1 u4 4294967295 i8 -1 u8 18446744073709551615 d -1",
    "VA get ui8big b 0 1 i2 80070216 0 u2 80070216 0 i4 80070216 0 u4 80070216 0 i8 0 4294967296 u8 0 4294967296 d 0 4.29497e+009",
    "VA def ui8big b 1 i2 33 u2 44 i4 55 u4 66 i8 4294967296 u8 4294967296 d 4.29497e+009",
    "VA get i4m3 b 0 1 i2 0 -3 u2 80070216 0 i4 0 -3 u4 80070216 0 i8 0 -3 u8 80070216 0 d 0 -3",
    "VA def i4m3 b 1 i2 -3 u2 44 i4 -3 u4 66 i8 -3 u8 88 d -3",
    "VA get array1 b 0 1 i2 0 9 u2 0 9 i4 0 9 u4 0 9 i8 0 9 u8 0 9 d 0 9",
    "VA def array1 b 1 i2 9 u2 9 i4 9 u4 9 i8 9 u8 9 d 9",
    "VA get strue b 0 1 i2 80028ca0 0 u2 80028ca0 0 i4 80028ca0 0 u4 80028ca0 0 i8 80028ca0 0 u8 80028ca0 0 d 80028ca0 0",
    "VA def strue b 1 i2 33 u2 44 i4 55 u4 66 i8 77 u8 88 d 9.5",
    "VA get i2 b 0 1 i2 0 -2 u2 80070216 0 i4 0 -2 u4 80070216 0 i8 0 -2 u8 80070216 0 d 0 -2",
    "VA def i2 b 1 i2 -2 u2 44 i4 -2 u4 66 i8 -2 u8 88 d -2",
    "VA get byrefi4 b 0 1 i2 0 42 u2 0 42 i4 0 42 u4 0 42 i8 0 42 u8 0 42 d 0 42",
    "VA def byrefi4 b 1 i2 42 u2 42 i4 42 u4 42 i8 42 u8 42 d 42",
    "VA arr bool 0 vt 200b dims 1 lb 0 ub 2 et b esize 2 dataffff0000ffff",
    "VA arr double 0 vt 2005 dims 1 lb 0 ub 1 et 5 esize 8 data000000000000f83f00000000000000c0",
    "VA arr filetime 0 vt 2007 dims 1 lb 0 ub 0 et 7 esize 8 data8b3b419caf7ce440",
    "VA arr i2 0 vt 2002 dims 1 lb 0 ub 1 et 2 esize 2 dataffff0200",
    "VA arr i4 0 vt 2003 dims 1 lb 0 ub 1 et 3 esize 4 dataffffffff02000000",
    "VA arr i8 0 vt 2014 dims 1 lb 0 ub 0 et 14 esize 8 datafbffffffffffffff",
    "VA arr str 0 vt 2008 dims 1 lb 0 ub 1 et 8 esize %u data[a][bc]",
    "VA arr u2 0 vt 2012 dims 1 lb 0 ub 0 et 12 esize 2 data0700",
    "VA arr u4 0 vt 2013 dims 1 lb 0 ub 0 et 13 esize 4 data08000000",
    "VA arr u8 0 vt 2015 dims 1 lb 0 ub 0 et 15 esize 8 data0900000000000000",
    "VA arr i4 zero 0 vt 2003 dims 1 lb 0 ub -1 et 3 esize 4",
    "VA arr i4 null0 0 vt 2003 dims 1 lb 0 ub -1 et 3 esize 4",
    "VA arr str zero 0 vt 2008 dims 1 lb 0 ub -1 et 8 esize %u",
    "VA arr str nullelem 0 vt 2008 dims 1 lb 0 ub 1 et 8 esize %u data[a][]",
    "VA elem empty 0 80070057 vt 0",
    "VA elem empty 1 80070057 vt 0",
    "VA elem null 0 80070057 vt 0",
    "VA elem null 1 80070057 vt 0",
    "VA elem i4_5 0 0 vt 3 (5)",
    "VA elem i4_5 1 80070057 vt 0",
    "VA elem s12 0 0 vt 8 [12]",
    "VA elem s12 1 80070057 vt 0",
    "VA elem s12sp 0 0 vt 8 [12 ]",
    "VA elem s12sp 1 80070057 vt 0",
    "VA elem sabc 0 0 vt 8 [abc]",
    "VA elem sabc 1 80070057 vt 0",
    "VA elem r8 0 0 vt 5 (2.75)",
    "VA elem r8 1 80070057 vt 0",
    "VA elem booltrue 0 0 vt b (-1)",
    "VA elem booltrue 1 80070057 vt 0",
    "VA elem ui8big 0 0 vt 15 (4294967296)",
    "VA elem ui8big 1 80070057 vt 0",
    "VA elem i4m3 0 0 vt 3 (-3)",
    "VA elem i4m3 1 80070057 vt 0",
    "VA elem array1 0 0 vt 3 (9)",
    "VA elem array1 1 80070057 vt 0",
    "VA elem strue 0 0 vt 8 [true]",
    "VA elem strue 1 80070057 vt 0",
    "VA elem i2 0 0 vt 2 (-2)",
    "VA elem i2 1 80070057 vt 0",
    "VA elem byrefi4 0 80070057 vt 0",
    "VA elem byrefi4 1 80070057 vt 0",
    "V2 pvbool [12 ] 0 1 pvi4 80028ca0 0 pvd 80028ca0 0 vbool 0 1 vi4 80028ca0 0 vd 80028ca0 0",
    "V2 pvbool [ 12] 0 1 pvi4 0 12 pvd 0 12 vbool 0 1 vi4 0 12 vd 0 12",
    "V2 pvbool [1.5] 0 1 pvi4 80028ca0 0 pvd 0 1.5 vbool 0 1 vi4 80028ca0 0 vd 0 1.5",
    "V2 pvbool [0x10] 80020005 0 pvi4 0 16 pvd 0 16 vbool 80020005 0 vi4 0 16 vd 0 16",
    "V2 pvbool [TRUE] 0 1 pvi4 80028ca0 0 pvd 80028ca0 0 vbool 0 1 vi4 80028ca0 0 vd 80028ca0 0",
    "V2 pvbool [#TRUE#] 0 1 pvi4 80028ca0 0 pvd 80028ca0 0 vbool 0 1 vi4 80028ca0 0 vd 80028ca0 0",
    "V2 pvbool [yes] 80020005 0 pvi4 80028ca0 0 pvd 80028ca0 0 vbool 80020005 0 vi4 80028ca0 0 vd 80028ca0 0",
    "V2 pvbool [0] 0 0 pvi4 0 0 pvd 0 0 vbool 0 0 vi4 0 0 vd 0 0",
    "V2 pvbool [false] 0 0 pvi4 80028ca0 0 pvd 80028ca0 0 vbool 0 0 vi4 80028ca0 0 vd 80028ca0 0",
    "V2 pvbool [ true] 80020005 0 pvi4 80028ca0 0 pvd 80028ca0 0 vbool 80020005 0 vi4 80028ca0 0 vd 80028ca0 0",
    "V2 pvbool [-1] 0 1 pvi4 0 -1 pvd 0 -1 vbool 0 1 vi4 0 -1 vd 0 -1",
    "V2 pvbool [] 80020005 0 pvi4 80028ca0 0 pvd 0 0 vbool 80020005 0 vi4 80028ca0 0 vd 0 0",
    "V2 pv bool->u2 0 65535",
    "V2 pv bool->u4 0 4294967295",
    "V2 pv bool->i4 0 -1",
    "V2 pv bool->d 0 -1",
    "V2 v array2 i4 80028ca0 0",
    "V2 v array2 bool 80028ca0 0",
    "V2 pv array2 i4 80028ca0 0",
    "V2 pv array1 i4 0 30",
    "V2 v arraybstr1 i4 0 31",
    "V2 v array0 i4 0 0",
    "V2 pv vec1 i4 0 40",
    "V2 strarray 0 [1 set] [0 set] [0 set]",
    "V2 ftarray 0 0 41957.487824074073",
    "V2 ftarray 1 0 0",
    "V2 ftarray 2 0 41957.487500000003",
    "V2 ftarray 3 80004005",
    "PC chg vec1->i4 0 vt 3 [40]",
    "PC chg vec1->lpwstr 0 vt 1f [40]",
    "PC vec0 i4 0 0",
    "PC array1 r8 double 0 2.5",
    "PC array1 r8 i4 0 2",
    "PC vec1 bool 0 1",
    "PC boolelem 1 0 0",
    "PC null default i4 0 b 0 count 0",
    "PC vecelem vecbstr 1 0 vt 1f [q]",
    "PC vecelem vecvariant 1 0 vt 1f [z]",
    "PC count vecvariant 2",
    "PC varelem arrvariant 80070057 vt 0 0",
    "PC vecelem arrbstr 0 0 vt 1f [w]",
    "VT stv 0 1 41957.487824074073 udate 41957.487824074073 valid 41957.487824074073",
    "VT stv 1 1 36526.999988425923 udate 36526.999988425923 valid 36526.999988425923",
    "VT stv 2 1 0.25 udate 0.25 valid 0.25",
    "VT stv 3 1 -36522.521006944444 udate -36522.521006944444 valid -36522.521006944444",
    "VT join ft 0 [1601/01/01:00:14:18.993; 2014/11/14:11:42:28.007]",
    "VT join r8 0 [1.5; -2]",
    "VT join bool 0 [-1; 0]",
    "VT join i8 0 [-5; 4294967296]",
    "VT join clsid 80028ca0 [-]",
    "VT dbl [ ] 80028ca0 0",
    "VT dbl [	] 80028ca0 0",
    "VT dbl [] 0 0",
    "VT dbl [ 1.5 ] 80028ca0 0",
};

static ULONG GoldenIndex;

static VOID Check(PCSTR Format, ...)
{
    char Line[512], Expected[512];
    va_list Args;

    va_start(Args, Format);
    vsnprintf(Line, sizeof(Line), Format, Args);
    va_end(Args);
    if (GoldenIndex >= ARRAYSIZE(Golden))
    {
        ok(0, "extra line: %s\n", Line);
        return;
    }
    if (strstr(Golden[GoldenIndex], "%u"))
        snprintf(Expected, sizeof(Expected), Golden[GoldenIndex], (UINT)sizeof(BSTR));
    else
        snprintf(Expected, sizeof(Expected), "%s", Golden[GoldenIndex]);
    ok(!strcmp(Line, Expected), "line %lu: %s, expected %s\n", GoldenIndex, Line, Expected);
    GoldenIndex++;
}

static PROPVARIANT Pv[16];
static const char *PvNames[16] = { "empty", "i2", "ui2", "i4", "ui4", "i8", "ui8", "bool", "r8", "ft", "veci4", "vecui4",
                                   "veclpwstr", "arrayi4", "lpwstr", "bstr" };

static VOID MakePropVariants(VOID)
{
    static LONG Signed[2] = { 7, -9 };
    static ULONG Unsigned[2] = { 8, 9 };
    static LPWSTR Strings[2] = { (LPWSTR)L"x", (LPWSTR)L"y" };
    SAFEARRAY *Array;
    LONG Index, Value;
    int i;

    for (i = 0; i < 16; i++)
        PropVariantInit(&Pv[i]);
    Pv[1].vt = VT_I2; Pv[1].iVal = -5;
    Pv[2].vt = VT_UI2; Pv[2].uiVal = 6;
    Pv[3].vt = VT_I4; Pv[3].lVal = -7;
    Pv[4].vt = VT_UI4; Pv[4].ulVal = 8;
    Pv[5].vt = VT_I8; Pv[5].hVal.QuadPart = -0x100000000LL;
    Pv[6].vt = VT_UI8; Pv[6].uhVal.QuadPart = 0x100000000ULL;
    Pv[7].vt = VT_BOOL; Pv[7].boolVal = VARIANT_TRUE;
    Pv[8].vt = VT_R8; Pv[8].dblVal = 2.75;
    Pv[9].vt = VT_FILETIME; Pv[9].filetime.dwLowDateTime = 1; Pv[9].filetime.dwHighDateTime = 2;
    Pv[10].vt = VT_VECTOR | VT_I4; Pv[10].cal.cElems = 2; Pv[10].cal.pElems = Signed;
    Pv[11].vt = VT_VECTOR | VT_UI4; Pv[11].caul.cElems = 2; Pv[11].caul.pElems = Unsigned;
    Pv[12].vt = VT_VECTOR | VT_LPWSTR; Pv[12].calpwstr.cElems = 2; Pv[12].calpwstr.pElems = Strings;
    Array = SafeArrayCreateVector(VT_I4, 0, 3);
    for (Index = 0; Index < 3; Index++)
    {
        Value = 10 + Index;
        SafeArrayPutElement(Array, &Index, &Value);
    }
    Pv[13].vt = VT_ARRAY | VT_I4; Pv[13].parray = Array;
    Pv[14].vt = VT_LPWSTR; Pv[14].pwszVal = (LPWSTR)L"12";
    Pv[15].vt = VT_BSTR; Pv[15].bstrVal = SysAllocString(L"13");
}

static VOID TestPropVariantHelpers(VOID)
{
    PROPVARIANT Out;
    HRESULT hr;
    WCHAR *Text;
    int i, k;

    MakePropVariants();
    for (i = 0; i < 16; i++)
        Check("PV count %s %lu", PvNames[i], PropVariantGetElementCount(&Pv[i]));
    for (i = 0; i < 16; i++)
    {
        for (k = 0; k < 3; k++)
        {
            SHORT s = 77; USHORT us = 77; LONG l = 77; ULONG ul = 77; LONGLONG ll = 77; ULONGLONG ull = 77; BOOL b = 77;
            double d = 77; FILETIME ft = { 77, 77 };
            HRESULT h1 = PropVariantGetInt16Elem(&Pv[i], k, &s), h2 = PropVariantGetUInt16Elem(&Pv[i], k, &us);
            HRESULT h3 = PropVariantGetInt32Elem(&Pv[i], k, &l), h4 = PropVariantGetUInt32Elem(&Pv[i], k, &ul);
            HRESULT h5 = PropVariantGetInt64Elem(&Pv[i], k, &ll), h6 = PropVariantGetUInt64Elem(&Pv[i], k, &ull);
            HRESULT h7 = PropVariantGetBooleanElem(&Pv[i], k, &b), h8 = PropVariantGetDoubleElem(&Pv[i], k, &d);
            HRESULT h9 = PropVariantGetFileTimeElem(&Pv[i], k, &ft);

            Check("PV elem %s %d i2 %lx %d u2 %lx %u i4 %lx %ld u4 %lx %lu i8 %lx %lld u8 %lx %llu b %lx %d d %lx %g ft %lx %lu.%lu",
                  PvNames[i], k, h1, s, h2, us, h3, l, h4, ul, h5, ll, h6, ull, h7, b, h8, d, h9, ft.dwHighDateTime,
                  ft.dwLowDateTime);
        }
    }
    for (i = 0; i < 16; i++)
    {
        for (k = 0; k < 3; k++)
        {
            Text = NULL;
            PropVariantInit(&Out);
            Out.vt = 0x77;
            hr = InitPropVariantFromPropVariantVectorElem(&Pv[i], k, &Out);
            if (SUCCEEDED(hr))
                PropVariantToStringAlloc(&Out, &Text);
            Check("PV vecelem %s %d %lx vt %x [%ls]", PvNames[i], k, hr, Out.vt, Text ? Text : L"-");
            CoTaskMemFree(Text);
            if (SUCCEEDED(hr))
                PropVariantClear(&Out);
        }
    }
    for (i = 0; i < 16; i++)
    {
        ULONG Count;

        Text = NULL;
        PropVariantInit(&Out);
        Out.vt = 0x77;
        hr = InitPropVariantVectorFromPropVariant(&Pv[i], &Out);
        if (SUCCEEDED(hr))
            PropVariantToStringAlloc(&Out, &Text);
        Count = SUCCEEDED(hr) ? PropVariantGetElementCount(&Out) : 0;
        Check("PV vecfrom %s %lx vt %x n %lu [%ls]", PvNames[i], hr, Out.vt, Count, Text ? Text : L"-");
        CoTaskMemFree(Text);
        if (SUCCEEDED(hr))
            PropVariantClear(&Out);
    }
    {
        static const WCHAR *Inputs[] = { L"a; b", L" a ;b ", L"", L";", L"a;;b", L"  ", L"a", NULL };
        char Line[256];
        ULONG j;

        for (i = 0; i < 8; i++)
        {
            PropVariantInit(&Out);
            Out.vt = 0x77;
            hr = InitPropVariantFromStringAsVector(Inputs[i], &Out);
            snprintf(Line, sizeof(Line), "PV strvec [%ls] %lx vt %x", Inputs[i] ? Inputs[i] : L"(null)", hr, Out.vt);
            if (SUCCEEDED(hr) && Out.vt == (VT_VECTOR | VT_LPWSTR))
            {
                snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), " n %lu", Out.calpwstr.cElems);
                for (j = 0; j < Out.calpwstr.cElems; j++)
                    snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), " [%ls]", Out.calpwstr.pElems[j]);
            }
            Check("%s", Line);
            if (SUCCEEDED(hr))
                PropVariantClear(&Out);
        }
    }
    {
        PROPVARIANT x[6];
        static const char *Names[6] = { "empty", "s12", "sabc", "r8", "i8big", "strue" };

        for (i = 0; i < 6; i++)
            PropVariantInit(&x[i]);
        x[1] = Pv[14];
        x[2].vt = VT_LPWSTR; x[2].pwszVal = (LPWSTR)L"abc";
        x[3] = Pv[8];
        x[4].vt = VT_I8; x[4].hVal.QuadPart = 0x123456789LL;
        x[5].vt = VT_LPWSTR; x[5].pwszVal = (LPWSTR)L"true";
        for (i = 0; i < 6; i++)
            Check("PV default %s b %d i2 %d i4 %ld i8 %lld u2 %u u8 %llu d %g", Names[i],
                  PropVariantToBooleanWithDefault(&x[i], 2), PropVariantToInt16WithDefault(&x[i], 33),
                  PropVariantToInt32WithDefault(&x[i], 44), PropVariantToInt64WithDefault(&x[i], 55LL),
                  PropVariantToUInt16WithDefault(&x[i], 66), PropVariantToUInt64WithDefault(&x[i], 88ULL),
                  PropVariantToDoubleWithDefault(&x[i], 9.5));
    }
    SafeArrayDestroy(Pv[13].parray);
    SysFreeString(Pv[15].bstrVal);
}

#define NV 14
static VARIANT Va[NV];
static const char *VaNames[NV] = { "empty", "null", "i4_5", "s12", "s12sp", "sabc", "r8", "booltrue", "ui8big", "i4m3",
                                   "array1", "strue", "i2", "byrefi4" };

static VOID ShowVariant(PCSTR Tag, HRESULT hr, VARIANT *Value)
{
    char Line[512];

    snprintf(Line, sizeof(Line), "VA %s %lx vt %x", Tag, hr, V_VT(Value));
    if (SUCCEEDED(hr) && (V_VT(Value) & VT_ARRAY))
    {
        SAFEARRAY *Array = V_ARRAY(Value);
        LONG Lower = 77, Upper = 77, i;
        VARTYPE Type = 0;
        BYTE *Data;
        ULONG j;

        SafeArrayGetLBound(Array, 1, &Lower);
        SafeArrayGetUBound(Array, 1, &Upper);
        SafeArrayGetVartype(Array, &Type);
        snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), " dims %u lb %ld ub %ld et %x esize %u",
                 SafeArrayGetDim(Array), Lower, Upper, Type, SafeArrayGetElemsize(Array));
        if (Upper >= Lower)
        {
            SafeArrayAccessData(Array, (void **)&Data);
            snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), " data");
            if (Type == VT_BSTR)
            {
                for (i = 0; i <= Upper - Lower; i++)
                    snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), "[%ls]", ((BSTR *)Data)[i]);
            }
            else
            {
                for (j = 0; j < (ULONG)(Upper - Lower + 1) * SafeArrayGetElemsize(Array) && j < 48; j++)
                    snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), "%02x", Data[j]);
            }
            SafeArrayUnaccessData(Array);
        }
    }
    else if (SUCCEEDED(hr) && V_VT(Value) == VT_BSTR)
        snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), " [%ls]", V_BSTR(Value));
    else if (SUCCEEDED(hr))
    {
        VARIANT Text;

        VariantInit(&Text);
        if (SUCCEEDED(VariantChangeType(&Text, Value, 0, VT_BSTR)))
        {
            snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), " (%ls)", V_BSTR(&Text));
            VariantClear(&Text);
        }
    }
    Check("%s", Line);
}

static VOID TestVariantHelpers(VOID)
{
    static LONG Referenced = 42;
    SAFEARRAY *Array;
    LONG Index = 0, Value = 9;
    VARIANT Out;
    HRESULT hr;
    int i, k;

    for (i = 0; i < NV; i++)
        VariantInit(&Va[i]);
    V_VT(&Va[1]) = VT_NULL;
    V_VT(&Va[2]) = VT_I4; V_I4(&Va[2]) = 5;
    V_VT(&Va[3]) = VT_BSTR; V_BSTR(&Va[3]) = SysAllocString(L"12");
    V_VT(&Va[4]) = VT_BSTR; V_BSTR(&Va[4]) = SysAllocString(L"12 ");
    V_VT(&Va[5]) = VT_BSTR; V_BSTR(&Va[5]) = SysAllocString(L"abc");
    V_VT(&Va[6]) = VT_R8; V_R8(&Va[6]) = 2.75;
    V_VT(&Va[7]) = VT_BOOL; V_BOOL(&Va[7]) = VARIANT_TRUE;
    V_VT(&Va[8]) = VT_UI8; V_UI8(&Va[8]) = 0x100000000ULL;
    V_VT(&Va[9]) = VT_I4; V_I4(&Va[9]) = -3;
    Array = SafeArrayCreateVector(VT_I4, 0, 1);
    SafeArrayPutElement(Array, &Index, &Value);
    V_VT(&Va[10]) = VT_ARRAY | VT_I4; V_ARRAY(&Va[10]) = Array;
    V_VT(&Va[11]) = VT_BSTR; V_BSTR(&Va[11]) = SysAllocString(L"true");
    V_VT(&Va[12]) = VT_I2; V_I2(&Va[12]) = -2;
    V_VT(&Va[13]) = VT_I4 | VT_BYREF; V_I4REF(&Va[13]) = &Referenced;

    for (i = 0; i < NV; i++)
    {
        BOOL b = 77; SHORT s = 77; USHORT us = 77; LONG l = 77; ULONG ul = 77; LONGLONG ll = 77; ULONGLONG ull = 77; double d = 77;
        HRESULT h1 = VariantToBoolean(&Va[i], &b), h2 = VariantToInt16(&Va[i], &s), h3 = VariantToUInt16(&Va[i], &us);
        HRESULT h4 = VariantToInt32(&Va[i], &l), h5 = VariantToUInt32(&Va[i], &ul), h6 = VariantToInt64(&Va[i], &ll);
        HRESULT h7 = VariantToUInt64(&Va[i], &ull), h8 = VariantToDouble(&Va[i], &d);

        Check("VA get %s b %lx %d i2 %lx %d u2 %lx %u i4 %lx %ld u4 %lx %lu i8 %lx %lld u8 %lx %llu d %lx %g", VaNames[i],
              h1, b, h2, s, h3, us, h4, l, h5, ul, h6, ll, h7, ull, h8, d);
        Check("VA def %s b %d i2 %d u2 %u i4 %ld u4 %lu i8 %lld u8 %llu d %g", VaNames[i],
              VariantToBooleanWithDefault(&Va[i], 2), VariantToInt16WithDefault(&Va[i], 33),
              VariantToUInt16WithDefault(&Va[i], 44), VariantToInt32WithDefault(&Va[i], 55),
              VariantToUInt32WithDefault(&Va[i], 66), VariantToInt64WithDefault(&Va[i], 77LL),
              VariantToUInt64WithDefault(&Va[i], 88ULL), VariantToDoubleWithDefault(&Va[i], 9.5));
    }
    {
        BOOL Booleans[3] = { TRUE, FALSE, 5 };
        double Doubles[2] = { 1.5, -2 };
        FILETIME Times[1] = { { 0x11111111, 0x01d00000 } };
        SHORT I2[2] = { -1, 2 };
        LONG I4[2] = { -1, 2 };
        LONGLONG I8[1] = { -5 };
        PCWSTR Strings[2] = { L"a", L"bc" }, WithNull[2] = { L"a", NULL };
        USHORT U2[1] = { 7 };
        ULONG U4[1] = { 8 };
        ULONGLONG U8[1] = { 9 };

#define ARRAY_CASE(Tag, Call) VariantInit(&Out); V_VT(&Out) = 0x77; hr = Call; ShowVariant(Tag, hr, &Out); if (SUCCEEDED(hr)) VariantClear(&Out);
        ARRAY_CASE("arr bool", InitVariantFromBooleanArray(Booleans, 3, &Out))
        ARRAY_CASE("arr double", InitVariantFromDoubleArray(Doubles, 2, &Out))
        ARRAY_CASE("arr filetime", InitVariantFromFileTimeArray(Times, 1, &Out))
        ARRAY_CASE("arr i2", InitVariantFromInt16Array(I2, 2, &Out))
        ARRAY_CASE("arr i4", InitVariantFromInt32Array(I4, 2, &Out))
        ARRAY_CASE("arr i8", InitVariantFromInt64Array(I8, 1, &Out))
        ARRAY_CASE("arr str", InitVariantFromStringArray(Strings, 2, &Out))
        ARRAY_CASE("arr u2", InitVariantFromUInt16Array(U2, 1, &Out))
        ARRAY_CASE("arr u4", InitVariantFromUInt32Array(U4, 1, &Out))
        ARRAY_CASE("arr u8", InitVariantFromUInt64Array(U8, 1, &Out))
        ARRAY_CASE("arr i4 zero", InitVariantFromInt32Array(I4, 0, &Out))
        ARRAY_CASE("arr i4 null0", InitVariantFromInt32Array(NULL, 0, &Out))
        ARRAY_CASE("arr str zero", InitVariantFromStringArray(Strings, 0, &Out))
        ARRAY_CASE("arr str nullelem", InitVariantFromStringArray(WithNull, 2, &Out))
    }
    for (i = 0; i < NV; i++)
    {
        for (k = 0; k < 2; k++)
        {
            char Tag[48];

            VariantInit(&Out);
            V_VT(&Out) = 0x77;
            hr = InitVariantFromVariantArrayElem(&Va[i], k, &Out);
            snprintf(Tag, sizeof(Tag), "elem %s %d", VaNames[i], k);
            ShowVariant(Tag, hr, &Out);
            if (SUCCEEDED(hr))
                VariantClear(&Out);
        }
    }
    for (i = 0; i < NV - 1; i++)
        VariantClear(&Va[i]);
}

static VOID TestConversions(VOID)
{
    static const WCHAR *Strings[] = { L"12 ", L" 12", L"1.5", L"0x10", L"TRUE", L"#TRUE#", L"yes", L"0", L"false", L" true",
                                      L"-1", L"" };
    PROPVARIANT Value;
    VARIANT Variant;
    HRESULT h1, h2, h3, h4, h5, h6;
    BOOL b1, b2;
    LONG l1, l2;
    double d1, d2;
    USHORT us;
    ULONG ul;
    int i;

    for (i = 0; i < 12; i++)
    {
        PropVariantInit(&Value);
        Value.vt = VT_LPWSTR;
        Value.pwszVal = (LPWSTR)Strings[i];
        VariantInit(&Variant);
        V_VT(&Variant) = VT_BSTR;
        V_BSTR(&Variant) = SysAllocString(Strings[i]);
        b1 = b2 = 77; l1 = l2 = 77; d1 = d2 = 77;
        h1 = PropVariantToBoolean(&Value, &b1);
        h2 = PropVariantToInt32(&Value, &l1);
        h3 = PropVariantToDouble(&Value, &d1);
        h4 = VariantToBoolean(&Variant, &b2);
        h5 = VariantToInt32(&Variant, &l2);
        h6 = VariantToDouble(&Variant, &d2);
        Check("V2 pvbool [%ls] %lx %d pvi4 %lx %ld pvd %lx %g vbool %lx %d vi4 %lx %ld vd %lx %g", Strings[i], h1, b1, h2,
              l1, h3, d1, h4, b2, h5, l2, h6, d2);
        VariantClear(&Variant);
    }
    PropVariantInit(&Value);
    Value.vt = VT_BOOL;
    Value.boolVal = VARIANT_TRUE;
    us = 77; h1 = PropVariantToUInt16(&Value, &us); Check("V2 pv bool->u2 %lx %u", h1, us);
    ul = 77; h1 = PropVariantToUInt32(&Value, &ul); Check("V2 pv bool->u4 %lx %lu", h1, ul);
    l1 = 77; h1 = PropVariantToInt32(&Value, &l1); Check("V2 pv bool->i4 %lx %ld", h1, l1);
    d1 = 77; h1 = PropVariantToDouble(&Value, &d1); Check("V2 pv bool->d %lx %g", h1, d1);
    {
        SAFEARRAY *Array = SafeArrayCreateVector(VT_I4, 0, 2);
        static LONG One[1] = { 40 };
        LONG Index, Number;
        BSTR Text;

        for (Index = 0; Index < 2; Index++)
        {
            Number = 20 + Index;
            SafeArrayPutElement(Array, &Index, &Number);
        }
        VariantInit(&Variant);
        V_VT(&Variant) = VT_ARRAY | VT_I4;
        V_ARRAY(&Variant) = Array;
        l1 = 77; h1 = VariantToInt32(&Variant, &l1); Check("V2 v array2 i4 %lx %ld", h1, l1);
        b1 = 77; h1 = VariantToBoolean(&Variant, &b1); Check("V2 v array2 bool %lx %d", h1, b1);
        Value.vt = VT_ARRAY | VT_I4;
        Value.parray = Array;
        l1 = 77; h1 = PropVariantToInt32(&Value, &l1); Check("V2 pv array2 i4 %lx %ld", h1, l1);
        VariantClear(&Variant);
        Array = SafeArrayCreateVector(VT_I4, 0, 1);
        Index = 0;
        Number = 30;
        SafeArrayPutElement(Array, &Index, &Number);
        Value.vt = VT_ARRAY | VT_I4;
        Value.parray = Array;
        l1 = 77; h1 = PropVariantToInt32(&Value, &l1); Check("V2 pv array1 i4 %lx %ld", h1, l1);
        SafeArrayDestroy(Array);
        Array = SafeArrayCreateVector(VT_BSTR, 0, 1);
        Text = SysAllocString(L"31");
        SafeArrayPutElement(Array, &Index, Text);
        SysFreeString(Text);
        VariantInit(&Variant);
        V_VT(&Variant) = VT_ARRAY | VT_BSTR;
        V_ARRAY(&Variant) = Array;
        l1 = 77; h1 = VariantToInt32(&Variant, &l1); Check("V2 v arraybstr1 i4 %lx %ld", h1, l1);
        VariantClear(&Variant);
        VariantInit(&Variant);
        V_VT(&Variant) = VT_ARRAY | VT_I4;
        V_ARRAY(&Variant) = SafeArrayCreateVector(VT_I4, 0, 0);
        l1 = 77; h1 = VariantToInt32(&Variant, &l1); Check("V2 v array0 i4 %lx %ld", h1, l1);
        VariantClear(&Variant);
        Value.vt = VT_VECTOR | VT_I4;
        Value.cal.cElems = 1;
        Value.cal.pElems = One;
        l1 = 77; h1 = PropVariantToInt32(&Value, &l1); Check("V2 pv vec1 i4 %lx %ld", h1, l1);
    }
    {
        PCWSTR Strings3[3] = { L"a", NULL, L"" };
        char Line[128];
        BSTR *Data;

        VariantInit(&Variant);
        h1 = InitVariantFromStringArray(Strings3, 3, &Variant);
        snprintf(Line, sizeof(Line), "V2 strarray %lx", h1);
        if (SUCCEEDED(h1))
        {
            SafeArrayAccessData(V_ARRAY(&Variant), (void **)&Data);
            for (i = 0; i < 3; i++)
                snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), " [%u %s]", Data[i] ? SysStringLen(Data[i]) : 0xffff,
                         Data[i] ? "set" : "null");
            SafeArrayUnaccessData(V_ARRAY(&Variant));
            VariantClear(&Variant);
        }
        Check("%s", Line);
    }
    {
        FILETIME Times[4] = { { 0x11111111, 0x01d00000 }, { 0, 0 }, { 10000 * 1500, 0x01d00000 }, { 0xffffffff, 0x7fffffff } };
        char Line[128];
        double *Data;

        for (i = 0; i < 4; i++)
        {
            VariantInit(&Variant);
            h1 = InitVariantFromFileTimeArray(&Times[i], 1, &Variant);
            snprintf(Line, sizeof(Line), "V2 ftarray %d %lx", i, h1);
            if (SUCCEEDED(h1))
            {
                SafeArrayAccessData(V_ARRAY(&Variant), (void **)&Data);
                snprintf(Line + strlen(Line), sizeof(Line) - strlen(Line), " %.17g", Data[0]);
                SafeArrayUnaccessData(V_ARRAY(&Variant));
                VariantClear(&Variant);
            }
            Check("%s", Line);
        }
    }
}

static VOID ShowPropVariant(PCSTR Tag, HRESULT hr, PROPVARIANT *Value)
{
    WCHAR *Text = NULL;

    if (SUCCEEDED(hr) && Value->vt != VT_EMPTY)
        PropVariantToStringAlloc(Value, &Text);
    if (Text)
        Check("PC %s %lx vt %x [%ls]", Tag, hr, Value->vt, Text);
    else
        Check("PC %s %lx vt %x", Tag, hr, Value->vt);
    CoTaskMemFree(Text);
}

static VOID TestContainers(VOID)
{
    static LONG One[1] = { 40 };
    static VARIANT_BOOL Booleans[2] = { VARIANT_TRUE, VARIANT_FALSE };
    PROPVARIANT Value, Out, Variants[2];
    VARIANT Variant, VariantOut;
    SAFEARRAY *Array;
    BSTR Bstrs[2];
    LONG Index, l;
    double d, r = 2.5;
    HRESULT hr;
    BOOL b;

    PropVariantInit(&Value);
    Value.vt = VT_VECTOR | VT_I4; Value.cal.cElems = 1; Value.cal.pElems = One;
    PropVariantInit(&Out); hr = PropVariantChangeType(&Out, &Value, 0, VT_I4); ShowPropVariant("chg vec1->i4", hr, &Out); PropVariantClear(&Out);
    PropVariantInit(&Out); hr = PropVariantChangeType(&Out, &Value, 0, VT_LPWSTR); ShowPropVariant("chg vec1->lpwstr", hr, &Out); PropVariantClear(&Out);
    Value.cal.cElems = 0;
    l = 77; hr = PropVariantToInt32(&Value, &l); Check("PC vec0 i4 %lx %ld", hr, l);
    Array = SafeArrayCreateVector(VT_R8, 0, 1);
    Index = 0;
    SafeArrayPutElement(Array, &Index, &r);
    PropVariantInit(&Value); Value.vt = VT_ARRAY | VT_R8; Value.parray = Array;
    d = 77; hr = PropVariantToDouble(&Value, &d); Check("PC array1 r8 double %lx %g", hr, d);
    l = 77; hr = PropVariantToInt32(&Value, &l); Check("PC array1 r8 i4 %lx %ld", hr, l);
    SafeArrayDestroy(Array);
    PropVariantInit(&Value); Value.vt = VT_VECTOR | VT_BOOL; Value.cabool.cElems = 1; Value.cabool.pElems = Booleans;
    b = 77; hr = PropVariantToBoolean(&Value, &b); Check("PC vec1 bool %lx %d", hr, b);
    Value.cabool.cElems = 2;
    b = 77; hr = PropVariantGetBooleanElem(&Value, 1, &b); Check("PC boolelem 1 %lx %d", hr, b);
    PropVariantInit(&Value); Value.vt = VT_NULL;
    Check("PC null default i4 %ld b %d count %lu", PropVariantToInt32WithDefault(&Value, 44),
          PropVariantToBooleanWithDefault(&Value, 2), PropVariantGetElementCount(&Value));
    {
        Bstrs[0] = SysAllocString(L"p");
        Bstrs[1] = SysAllocString(L"q");
        PropVariantInit(&Value); Value.vt = VT_VECTOR | VT_BSTR; Value.cabstr.cElems = 2; Value.cabstr.pElems = Bstrs;
        PropVariantInit(&Out); hr = InitPropVariantFromPropVariantVectorElem(&Value, 1, &Out);
        ShowPropVariant("vecelem vecbstr 1", hr, &Out); PropVariantClear(&Out);
        PropVariantInit(&Variants[0]); Variants[0].vt = VT_I4; Variants[0].lVal = 3;
        PropVariantInit(&Variants[1]); Variants[1].vt = VT_LPWSTR; Variants[1].pwszVal = (LPWSTR)L"z";
        Value.vt = VT_VECTOR | VT_VARIANT; Value.capropvar.cElems = 2; Value.capropvar.pElems = Variants;
        PropVariantInit(&Out); hr = InitPropVariantFromPropVariantVectorElem(&Value, 1, &Out);
        ShowPropVariant("vecelem vecvariant 1", hr, &Out); PropVariantClear(&Out);
        Check("PC count vecvariant %lu", PropVariantGetElementCount(&Value));
        SysFreeString(Bstrs[0]);
        SysFreeString(Bstrs[1]);
    }
    {
        VARIANT Element;
        BSTR Text;

        Array = SafeArrayCreateVector(VT_VARIANT, 0, 2);
        Index = 1;
        VariantInit(&Element);
        V_VT(&Element) = VT_I4;
        V_I4(&Element) = 6;
        SafeArrayPutElement(Array, &Index, &Element);
        VariantInit(&Variant); V_VT(&Variant) = VT_ARRAY | VT_VARIANT; V_ARRAY(&Variant) = Array;
        VariantInit(&VariantOut);
        hr = InitVariantFromVariantArrayElem(&Variant, 1, &VariantOut);
        Check("PC varelem arrvariant %lx vt %x %ld", hr, V_VT(&VariantOut), V_I4(&VariantOut));
        VariantClear(&VariantOut);
        VariantClear(&Variant);
        Array = SafeArrayCreateVector(VT_BSTR, 0, 1);
        Index = 0;
        Text = SysAllocString(L"w");
        SafeArrayPutElement(Array, &Index, Text);
        SysFreeString(Text);
        PropVariantInit(&Value); Value.vt = VT_ARRAY | VT_BSTR; Value.parray = Array;
        PropVariantInit(&Out); hr = InitPropVariantFromPropVariantVectorElem(&Value, 0, &Out);
        ShowPropVariant("vecelem arrbstr 0", hr, &Out); PropVariantClear(&Out);
        SafeArrayDestroy(Array);
    }
}

static VOID Join(PCSTR Tag, PROPVARIANT *Value)
{
    WCHAR *Text = NULL;
    HRESULT hr = PropVariantToStringAlloc(Value, &Text);

    Check("VT join %s %lx [%ls]", Tag, hr, Text ? Text : L"-");
    CoTaskMemFree(Text);
}

static VOID TestDatesAndJoins(VOID)
{
    SYSTEMTIME Times[4] =
    {
        { 2014, 11, 5, 14, 11, 42, 28, 7 }, { 2000, 1, 6, 1, 23, 59, 59, 999 }, { 1899, 12, 6, 30, 6, 0, 0, 0 },
        { 1800, 1, 3, 1, 12, 30, 15, 0 }
    };
    FILETIME FileTimes[2] = { { 1, 2 }, { 0x11111111, 0x01d00000 } };
    double Doubles[2] = { 1.5, -2 };
    VARIANT_BOOL Booleans[2] = { VARIANT_TRUE, VARIANT_FALSE };
    LONGLONG Longs[2] = { -5, 0x100000000LL };
    CLSID Clsids[1] = { { 0x12345678, 1, 2, { 3, 4, 5, 6, 7, 8, 9, 10 } } };
    static const WCHAR *Numbers[] = { L" ", L"\t", L"", L" 1.5 " };
    PROPVARIANT Value;
    UDATE Udate;
    DATE Date, ViaUdate, Valid;
    double Result;
    HRESULT hr;
    INT Done;
    int i;

    for (i = 0; i < 4; i++)
    {
        Done = SystemTimeToVariantTime(&Times[i], &Date);
        memset(&Udate, 0, sizeof(Udate));
        Udate.st = Times[i];
        VarDateFromUdate(&Udate, 0, &ViaUdate);
        VarDateFromUdate(&Udate, VAR_VALIDDATE, &Valid);
        Check("VT stv %d %d %.17g udate %.17g valid %.17g", i, Done, Date, ViaUdate, Valid);
    }
    PropVariantInit(&Value);
    Value.vt = VT_VECTOR | VT_FILETIME; Value.cafiletime.cElems = 2; Value.cafiletime.pElems = FileTimes; Join("ft", &Value);
    Value.vt = VT_VECTOR | VT_R8; Value.cadbl.cElems = 2; Value.cadbl.pElems = Doubles; Join("r8", &Value);
    Value.vt = VT_VECTOR | VT_BOOL; Value.cabool.cElems = 2; Value.cabool.pElems = Booleans; Join("bool", &Value);
    Value.vt = VT_VECTOR | VT_I8; Value.cah.cElems = 2; Value.cah.pElems = (LARGE_INTEGER *)Longs; Join("i8", &Value);
    Value.vt = VT_VECTOR | VT_CLSID; Value.cauuid.cElems = 1; Value.cauuid.pElems = Clsids; Join("clsid", &Value);
    for (i = 0; i < 4; i++)
    {
        PROPVARIANT Text;

        Text.vt = VT_LPWSTR;
        Text.pwszVal = (LPWSTR)Numbers[i];
        Result = 77;
        hr = PropVariantToDouble(&Text, &Result);
        Check("VT dbl [%ls] %lx %g", Numbers[i], hr, Result);
    }
}

START_TEST(ElementHelpers)
{
    CoInitialize(NULL);
    TestPropVariantHelpers();
    TestVariantHelpers();
    TestConversions();
    TestContainers();
    TestDatesAndJoins();
    ok(GoldenIndex == ARRAYSIZE(Golden), "%lu of %u lines\n", GoldenIndex, (UINT)ARRAYSIZE(Golden));
    CoUninitialize();
}
