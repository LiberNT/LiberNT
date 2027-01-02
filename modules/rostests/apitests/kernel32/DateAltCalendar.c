/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for GetDateFormatEx with the default and the alternative calendar of a locale
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* yyyy|y|M|d of a date in a calendar and the number of its month name; no text where the calendar does not have the date */
static const struct
{
    CALID Calendar;
    WORD Year, Month, Day;
    PCWSTR Text;
    ULONG MonthName;
} Dates[] =
{
    { 6, 1601, 1, 1, L"1009|9|6|26", 6 },
    { 6, 1601, 3, 20, L"1009|9|9|16", 9 },
    { 6, 1601, 3, 21, L"1009|9|9|17", 9 },
    { 6, 1899, 12, 31, L"1317|17|8|28", 8 },
    { 6, 1900, 3, 1, L"1317|17|10|29", 10 },
    { 6, 1900, 4, 29, L"1317|17|12|29", 12 },
    { 6, 1900, 4, 30, L"1318|18|1|1", 1 },
    { 6, 1900, 5, 1, L"1318|18|1|2", 1 },
    { 6, 1911, 12, 31, L"1330|30|1|11", 1 },
    { 6, 1912, 1, 1, L"1330|30|1|12", 1 },
    { 6, 1939, 12, 31, L"1358|58|11|20", 11 },
    { 6, 1940, 4, 1, L"1359|59|2|23", 2 },
    { 6, 1941, 1, 1, L"1359|59|12|3", 12 },
    { 6, 1950, 1, 1, L"1369|69|3|12", 3 },
    { 6, 1583, 1, 1, NULL, 0 },
    { 6, 2000, 2, 29, L"1420|20|11|25", 11 },
    { 6, 2023, 9, 16, L"1445|45|3|2", 3 },
    { 6, 2024, 2, 20, L"1445|45|8|11", 8 },
    { 6, 2024, 3, 19, L"1445|45|9|10", 9 },
    { 6, 2024, 3, 20, L"1445|45|9|11", 9 },
    { 6, 2024, 3, 21, L"1445|45|9|12", 9 },
    { 6, 2024, 10, 3, L"1446|46|3|30", 3 },
    { 6, 2025, 3, 20, L"1446|46|9|21", 9 },
    { 6, 2025, 3, 21, L"1446|46|9|22", 9 },
    { 6, 2026, 3, 30, L"1447|47|10|12", 10 },
    { 6, 2077, 11, 16, L"1501|1|1|1", 1 },
    { 6, 2077, 11, 17, L"1501|1|1|2", 1 },
    { 6, 2078, 1, 1, L"1501|1|2|17", 2 },
    { 6, 2239, 9, 29, L"1667|67|11|1", 11 },
    { 6, 2239, 9, 30, L"1667|67|11|2", 11 },
    { 6, 2240, 1, 1, L"1668|68|2|6", 2 },
    { 6, 9377, 1, 1, L"9024|24|2|22", 2 },
    { 6, 9999, 12, 31, L"9666|66|4|3", 4 },
    { 6, 30827, 1, 1, NULL, 0 },
    { 6, 622, 1, 1, NULL, 0 },
    { 23, 1601, 1, 1, NULL, 0 },
    { 23, 1601, 3, 20, NULL, 0 },
    { 23, 1601, 3, 21, NULL, 0 },
    { 23, 1899, 12, 31, NULL, 0 },
    { 23, 1900, 3, 1, NULL, 0 },
    { 23, 1900, 4, 29, NULL, 0 },
    { 23, 1900, 4, 30, L"1318|18|1|1", 1 },
    { 23, 1900, 5, 1, L"1318|18|1|2", 1 },
    { 23, 1911, 12, 31, L"1330|30|1|11", 1 },
    { 23, 1912, 1, 1, L"1330|30|1|12", 1 },
    { 23, 1939, 12, 31, L"1358|58|11|21", 11 },
    { 23, 1940, 4, 1, L"1359|59|2|23", 2 },
    { 23, 1941, 1, 1, L"1359|59|12|4", 12 },
    { 23, 1950, 1, 1, L"1369|69|3|13", 3 },
    { 23, 1583, 1, 1, NULL, 0 },
    { 23, 2000, 2, 29, L"1420|20|11|23", 11 },
    { 23, 2023, 9, 16, L"1445|45|3|1", 3 },
    { 23, 2024, 2, 20, L"1445|45|8|10", 8 },
    { 23, 2024, 3, 19, L"1445|45|9|9", 9 },
    { 23, 2024, 3, 20, L"1445|45|9|10", 9 },
    { 23, 2024, 3, 21, L"1445|45|9|11", 9 },
    { 23, 2024, 10, 3, L"1446|46|3|30", 3 },
    { 23, 2025, 3, 20, L"1446|46|9|20", 9 },
    { 23, 2025, 3, 21, L"1446|46|9|21", 9 },
    { 23, 2026, 3, 30, L"1447|47|10|11", 10 },
    { 23, 2077, 11, 16, L"1500|0|12|30", 12 },
    { 23, 2077, 11, 17, NULL, 0 },
    { 23, 2078, 1, 1, NULL, 0 },
    { 23, 2239, 9, 29, NULL, 0 },
    { 23, 2239, 9, 30, NULL, 0 },
    { 23, 2240, 1, 1, NULL, 0 },
    { 23, 9377, 1, 1, NULL, 0 },
    { 23, 9999, 12, 31, NULL, 0 },
    { 23, 30827, 1, 1, NULL, 0 },
    { 23, 622, 1, 1, NULL, 0 },
    { 5, 1601, 1, 1, L"3934|34|1|1", 1 },
    { 5, 1601, 3, 20, L"3934|34|3|20", 3 },
    { 5, 1601, 3, 21, L"3934|34|3|21", 3 },
    { 5, 1899, 12, 31, L"4232|32|12|31", 12 },
    { 5, 1900, 3, 1, L"4233|33|3|1", 3 },
    { 5, 1900, 4, 29, L"4233|33|4|29", 4 },
    { 5, 1900, 4, 30, L"4233|33|4|30", 4 },
    { 5, 1900, 5, 1, L"4233|33|5|1", 5 },
    { 5, 1911, 12, 31, L"4244|44|12|31", 12 },
    { 5, 1912, 1, 1, L"4245|45|1|1", 1 },
    { 5, 1939, 12, 31, L"4272|72|12|31", 12 },
    { 5, 1940, 4, 1, L"4273|73|4|1", 4 },
    { 5, 1941, 1, 1, L"4274|74|1|1", 1 },
    { 5, 1950, 1, 1, L"4283|83|1|1", 1 },
    { 5, 1583, 1, 1, NULL, 0 },
    { 5, 2000, 2, 29, L"4333|33|2|29", 2 },
    { 5, 2023, 9, 16, L"4356|56|9|16", 9 },
    { 5, 2024, 2, 20, L"4357|57|2|20", 2 },
    { 5, 2024, 3, 19, L"4357|57|3|19", 3 },
    { 5, 2024, 3, 20, L"4357|57|3|20", 3 },
    { 5, 2024, 3, 21, L"4357|57|3|21", 3 },
    { 5, 2024, 10, 3, L"4357|57|10|3", 10 },
    { 5, 2025, 3, 20, L"4358|58|3|20", 3 },
    { 5, 2025, 3, 21, L"4358|58|3|21", 3 },
    { 5, 2026, 3, 30, L"4359|59|3|30", 3 },
    { 5, 2077, 11, 16, L"4410|10|11|16", 11 },
    { 5, 2077, 11, 17, L"4410|10|11|17", 11 },
    { 5, 2078, 1, 1, L"4411|11|1|1", 1 },
    { 5, 2239, 9, 29, L"4572|72|9|29", 9 },
    { 5, 2239, 9, 30, L"4572|72|9|30", 9 },
    { 5, 2240, 1, 1, L"4573|73|1|1", 1 },
    { 5, 9377, 1, 1, L"11710|10|1|1", 1 },
    { 5, 9999, 12, 31, L"12332|32|12|31", 12 },
    { 5, 30827, 1, 1, L"33160|60|1|1", 1 },
    { 5, 622, 1, 1, NULL, 0 },
    { 8, 1601, 1, 1, L"\u05e9\u05e1\"\u05d0|\u05e9\u05e1\"\u05d0|\u05d3'|\u05db\"\u05d6", 4 },
    { 8, 1601, 3, 20, L"\u05e9\u05e1\"\u05d0|\u05e9\u05e1\"\u05d0|\u05d6'|\u05d8\"\u05d6", 7 },
    { 8, 1601, 3, 21, L"\u05e9\u05e1\"\u05d0|\u05e9\u05e1\"\u05d0|\u05d6'|\u05d9\"\u05d6", 7 },
    { 8, 1899, 12, 31, L"\u05ea\u05e8\"\u05e1|\u05ea\u05e8\"\u05e1|\u05d3'|\u05db\"\u05d8", 4 },
    { 8, 1900, 3, 1, L"\u05ea\u05e8\"\u05e1|\u05ea\u05e8\"\u05e1|\u05d5'|\u05dc'", 6 },
    { 8, 1900, 4, 29, L"\u05ea\u05e8\"\u05e1|\u05ea\u05e8\"\u05e1|\u05d7'|\u05dc'", 8 },
    { 8, 1900, 4, 30, L"\u05ea\u05e8\"\u05e1|\u05ea\u05e8\"\u05e1|\u05d8'|\u05d0'", 9 },
    { 8, 1900, 5, 1, L"\u05ea\u05e8\"\u05e1|\u05ea\u05e8\"\u05e1|\u05d8'|\u05d1'", 9 },
    { 8, 1911, 12, 31, L"\u05ea\u05e8\u05e2\"\u05d1|\u05ea\u05e8\u05e2\"\u05d1|\u05d3'|\u05d9'", 4 },
    { 8, 1912, 1, 1, L"\u05ea\u05e8\u05e2\"\u05d1|\u05ea\u05e8\u05e2\"\u05d1|\u05d3'|\u05d9\"\u05d0", 4 },
    { 8, 1939, 12, 31, L"\u05ea\"\u05e9|\u05ea\"\u05e9|\u05d3'|\u05d9\"\u05d8", 4 },
    { 8, 1940, 4, 1, L"\u05ea\"\u05e9|\u05ea\"\u05e9|\u05d6'|\u05db\"\u05d1", 7 },
    { 8, 1941, 1, 1, L"\u05ea\u05e9\"\u05d0|\u05ea\u05e9\"\u05d0|\u05d3'|\u05d1'", 4 },
    { 8, 1950, 1, 1, L"\u05ea\u05e9\"\u05d9|\u05ea\u05e9\"\u05d9|\u05d3'|\u05d9\"\u05d1", 4 },
    { 8, 1583, 1, 1, NULL, 0 },
    { 8, 2000, 2, 29, L"\u05ea\u05e9\"\u05e1|\u05ea\u05e9\"\u05e1|\u05d5'|\u05db\"\u05d2", 6 },
    { 8, 2023, 9, 16, L"\u05ea\u05e9\u05e4\"\u05d3|\u05ea\u05e9\u05e4\"\u05d3|\u05d0'|\u05d0'", 1 },
    { 8, 2024, 2, 20, L"\u05ea\u05e9\u05e4\"\u05d3|\u05ea\u05e9\u05e4\"\u05d3|\u05d5'|\u05d9\"\u05d0", 6 },
    { 8, 2024, 3, 19, L"\u05ea\u05e9\u05e4\"\u05d3|\u05ea\u05e9\u05e4\"\u05d3|\u05d6'|\u05d8'", 7 },
    { 8, 2024, 3, 20, L"\u05ea\u05e9\u05e4\"\u05d3|\u05ea\u05e9\u05e4\"\u05d3|\u05d6'|\u05d9'", 7 },
    { 8, 2024, 3, 21, L"\u05ea\u05e9\u05e4\"\u05d3|\u05ea\u05e9\u05e4\"\u05d3|\u05d6'|\u05d9\"\u05d0", 7 },
    { 8, 2024, 10, 3, L"\u05ea\u05e9\u05e4\"\u05d4|\u05ea\u05e9\u05e4\"\u05d4|\u05d0'|\u05d0'", 1 },
    { 8, 2025, 3, 20, L"\u05ea\u05e9\u05e4\"\u05d4|\u05ea\u05e9\u05e4\"\u05d4|\u05d5'|\u05db'", 6 },
    { 8, 2025, 3, 21, L"\u05ea\u05e9\u05e4\"\u05d4|\u05ea\u05e9\u05e4\"\u05d4|\u05d5'|\u05db\"\u05d0", 6 },
    { 8, 2026, 3, 30, L"\u05ea\u05e9\u05e4\"\u05d5|\u05ea\u05e9\u05e4\"\u05d5|\u05d6'|\u05d9\"\u05d1", 8 },
    { 8, 2077, 11, 16, L"\u05ea\u05ea\u05dc\"\u05d7|\u05ea\u05ea\u05dc\"\u05d7|\u05d1'|\u05dc'", 2 },
    { 8, 2077, 11, 17, L"\u05ea\u05ea\u05dc\"\u05d7|\u05ea\u05ea\u05dc\"\u05d7|\u05d2'|\u05d0'", 3 },
    { 8, 2078, 1, 1, L"\u05ea\u05ea\u05dc\"\u05d7|\u05ea\u05ea\u05dc\"\u05d7|\u05d3'|\u05d8\"\u05d6", 4 },
    { 8, 2239, 9, 29, L"\u05ea\u05ea\u05e7\u05e6\"\u05d8|\u05ea\u05ea\u05e7\u05e6\"\u05d8|\u05d9\"\u05d2|\u05db\"\u05d8", 13 },
    { 8, 2239, 9, 30, NULL, 0 },
    { 8, 2240, 1, 1, NULL, 0 },
    { 8, 9377, 1, 1, NULL, 0 },
    { 8, 9999, 12, 31, NULL, 0 },
    { 8, 30827, 1, 1, NULL, 0 },
    { 8, 622, 1, 1, NULL, 0 },
    { 1, 1601, 1, 1, L"1601|1|1|1", 1 },
    { 1, 1601, 3, 20, L"1601|1|3|20", 3 },
    { 1, 1601, 3, 21, L"1601|1|3|21", 3 },
    { 1, 1899, 12, 31, L"1899|99|12|31", 12 },
    { 1, 1900, 3, 1, L"1900|0|3|1", 3 },
    { 1, 1900, 4, 29, L"1900|0|4|29", 4 },
    { 1, 1900, 4, 30, L"1900|0|4|30", 4 },
    { 1, 1900, 5, 1, L"1900|0|5|1", 5 },
    { 1, 1911, 12, 31, L"1911|11|12|31", 12 },
    { 1, 1912, 1, 1, L"1912|12|1|1", 1 },
    { 1, 1939, 12, 31, L"1939|39|12|31", 12 },
    { 1, 1940, 4, 1, L"1940|40|4|1", 4 },
    { 1, 1941, 1, 1, L"1941|41|1|1", 1 },
    { 1, 1950, 1, 1, L"1950|50|1|1", 1 },
    { 1, 1583, 1, 1, NULL, 0 },
    { 1, 2000, 2, 29, L"2000|0|2|29", 2 },
    { 1, 2023, 9, 16, L"2023|23|9|16", 9 },
    { 1, 2024, 2, 20, L"2024|24|2|20", 2 },
    { 1, 2024, 3, 19, L"2024|24|3|19", 3 },
    { 1, 2024, 3, 20, L"2024|24|3|20", 3 },
    { 1, 2024, 3, 21, L"2024|24|3|21", 3 },
    { 1, 2024, 10, 3, L"2024|24|10|3", 10 },
    { 1, 2025, 3, 20, L"2025|25|3|20", 3 },
    { 1, 2025, 3, 21, L"2025|25|3|21", 3 },
    { 1, 2026, 3, 30, L"2026|26|3|30", 3 },
    { 1, 2077, 11, 16, L"2077|77|11|16", 11 },
    { 1, 2077, 11, 17, L"2077|77|11|17", 11 },
    { 1, 2078, 1, 1, L"2078|78|1|1", 1 },
    { 1, 2239, 9, 29, L"2239|39|9|29", 9 },
    { 1, 2239, 9, 30, L"2239|39|9|30", 9 },
    { 1, 2240, 1, 1, L"2240|40|1|1", 1 },
    { 1, 9377, 1, 1, L"9377|77|1|1", 1 },
    { 1, 9999, 12, 31, L"9999|99|12|31", 12 },
    { 1, 30827, 1, 1, L"30827|27|1|1", 1 },
    { 1, 622, 1, 1, NULL, 0 },
    { 7, 1601, 1, 1, L"2144|44|1|1", 1 },
    { 7, 1601, 3, 20, L"2144|44|3|20", 3 },
    { 7, 1601, 3, 21, L"2144|44|3|21", 3 },
    { 7, 1601, 3, 22, L"2144|44|3|22", 3 },
    { 7, 1605, 7, 9, L"2148|48|7|9", 7 },
    { 7, 1799, 3, 21, L"2342|42|3|21", 3 },
    { 7, 1899, 12, 31, L"2442|42|12|31", 12 },
    { 7, 1900, 4, 29, L"2443|43|4|29", 4 },
    { 7, 1900, 4, 30, L"2443|43|4|30", 4 },
    { 7, 1912, 1, 1, L"2455|55|1|1", 1 },
    { 7, 1941, 1, 1, L"2484|84|1|1", 1 },
    { 7, 2000, 2, 29, L"2543|43|2|29", 2 },
    { 7, 2005, 3, 20, L"2548|48|3|20", 3 },
    { 7, 2005, 3, 21, L"2548|48|3|21", 3 },
    { 7, 2024, 2, 20, L"2567|67|2|20", 2 },
    { 7, 2024, 3, 19, L"2567|67|3|19", 3 },
    { 7, 2024, 3, 20, L"2567|67|3|20", 3 },
    { 7, 2024, 3, 21, L"2567|67|3|21", 3 },
    { 7, 2025, 3, 20, L"2568|68|3|20", 3 },
    { 7, 2025, 3, 21, L"2568|68|3|21", 3 },
    { 7, 2077, 11, 16, L"2620|20|11|16", 11 },
    { 7, 2077, 11, 17, L"2620|20|11|17", 11 },
    { 7, 2078, 1, 1, L"2621|21|1|1", 1 },
    { 7, 2239, 9, 30, L"2782|82|9|30", 9 },
    { 7, 2300, 3, 20, L"2843|43|3|20", 3 },
    { 7, 2300, 3, 21, L"2843|43|3|21", 3 },
    { 7, 9377, 1, 1, L"9920|20|1|1", 1 },
    { 7, 9999, 12, 31, L"10542|42|12|31", 12 },
    { 7, 10000, 1, 1, L"10543|43|1|1", 1 },
    { 7, 30827, 1, 1, L"31370|70|1|1", 1 },
    { 22, 1601, 1, 1, L"979|79|10|11", 10 },
    { 22, 1601, 3, 20, L"979|79|12|29", 12 },
    { 22, 1601, 3, 21, L"980|80|1|1", 1 },
    { 22, 1601, 3, 22, L"980|80|1|2", 1 },
    { 22, 1605, 7, 9, L"984|84|4|18", 4 },
    { 22, 1799, 3, 21, L"1178|78|1|1", 1 },
    { 22, 1899, 12, 31, L"1278|78|10|10", 10 },
    { 22, 1900, 4, 29, L"1279|79|2|9", 2 },
    { 22, 1900, 4, 30, L"1279|79|2|10", 2 },
    { 22, 1912, 1, 1, L"1290|90|10|10", 10 },
    { 22, 1941, 1, 1, L"1319|19|10|11", 10 },
    { 22, 2000, 2, 29, L"1378|78|12|10", 12 },
    { 22, 2005, 3, 20, L"1383|83|12|30", 12 },
    { 22, 2005, 3, 21, L"1384|84|1|1", 1 },
    { 22, 2024, 2, 20, L"1402|2|12|1", 12 },
    { 22, 2024, 3, 19, L"1402|2|12|29", 12 },
    { 22, 2024, 3, 20, L"1403|3|1|1", 1 },
    { 22, 2024, 3, 21, L"1403|3|1|2", 1 },
    { 22, 2025, 3, 20, L"1403|3|12|30", 12 },
    { 22, 2025, 3, 21, L"1404|4|1|1", 1 },
    { 22, 2077, 11, 16, L"1456|56|8|26", 8 },
    { 22, 2077, 11, 17, L"1456|56|8|27", 8 },
    { 22, 2078, 1, 1, L"1456|56|10|12", 10 },
    { 22, 2239, 9, 30, L"1618|18|7|8", 7 },
    { 22, 2300, 3, 20, L"1678|78|12|29", 12 },
    { 22, 2300, 3, 21, L"1679|79|1|1", 1 },
    { 22, 9377, 1, 1, L"8755|55|10|15", 10 },
    { 22, 9999, 12, 31, L"9378|78|10|13", 10 },
    { 22, 10000, 1, 1, NULL, 0 },
    { 22, 30827, 1, 1, NULL, 0 },
};

static const PCWSTR Locales[] =
{
    L"ar-SA", L"ar-EG", L"ar-MA", L"dv-MV", L"he-IL", L"ko-KR", L"fa-IR", L"ps-AF", L"uz-Arab-AF", L"ckb-IR", L"th-TH"
};

static CALID
FirstCalendar(PCWSTR Locale, LCTYPE Type)
{
    WCHAR Text[80] = L"";

    ok(GetLocaleInfoEx(Locale, Type, Text, RTL_NUMBER_OF(Text)) != 0, "%ls: type %lx, error %lu\n", Locale, Type,
       GetLastError());
    return _wtoi(Text);
}

static VOID
CheckText(PCWSTR Locale, DWORD Flags, const SYSTEMTIME *Time, PCWSTR Picture, PCWSTR Expected)
{
    WCHAR Text[160] = L"";

    ok(GetDateFormatEx(Locale, Flags, Time, Picture, Text, RTL_NUMBER_OF(Text), NULL) != 0, "%ls: error %lu\n",
       Picture ? Picture : L"(none)", GetLastError());
    ok(!wcscmp(Text, Expected), "%ls: %s, expected %s\n", Picture ? Picture : L"(none)", wine_dbgstr_w(Text),
       wine_dbgstr_w(Expected));
}

static VOID
CheckInfo(PCWSTR Locale, DWORD Flags, const SYSTEMTIME *Time, PCWSTR Picture, CALID Calendar, CALTYPE Type)
{
    WCHAR Expected[160] = L"";

    ok(GetCalendarInfoEx(Locale, Calendar, NULL, Type, Expected, RTL_NUMBER_OF(Expected), NULL) != 0,
       "calendar %lu, type %lx: error %lu\n", Calendar, Type, GetLastError());
    CheckText(Locale, Flags, Time, Picture, Expected);
}

static VOID
TestLocale(PCWSTR Locale, DWORD Flags, CALID Calendar)
{
    static const struct { DWORD Flags; CALTYPE Type; } Pictures[] =
    {
        { DATE_SHORTDATE, CAL_SSHORTDATE }, { DATE_LONGDATE, CAL_SLONGDATE }, { DATE_YEARMONTH, CAL_SYEARMONTH }
    };
    WCHAR Text[160], Picture[160];
    SYSTEMTIME Time;
    ULONG i, j, Tested = 0;

    winetest_push_context("%ls, calendar %lu, flags %lx", Locale, Calendar, Flags);
    for (i = 0; i < RTL_NUMBER_OF(Dates); i++)
    {
        if (Dates[i].Calendar != Calendar)
            continue;
        Tested++;
        memset(&Time, 0, sizeof(Time));
        Time.wYear = Dates[i].Year;
        Time.wMonth = Dates[i].Month;
        Time.wDay = Dates[i].Day;
        winetest_push_context("%u-%u-%u", Time.wYear, Time.wMonth, Time.wDay);
        if (!Dates[i].Text)
        {
            SetLastError(0xdead);
            ok_int(GetDateFormatEx(Locale, Flags, &Time, L"yyyy|y|M|d", Text, RTL_NUMBER_OF(Text), NULL), 0);
            ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
        }
        else
        {
            CheckText(Locale, Flags, &Time, L"yyyy|y|M|d", Dates[i].Text);
            CheckInfo(Locale, Flags, &Time, L"MMMM", Calendar, CAL_SMONTHNAME1 + Dates[i].MonthName - 1);
            CheckInfo(Locale, Flags, &Time, L"MMM", Calendar, CAL_SABBREVMONTHNAME1 + Dates[i].MonthName - 1);
            CheckInfo(Locale, Flags, &Time, L"g", Calendar, CAL_SERASTRING);
            CheckInfo(Locale, Flags, &Time, L"gg", Calendar, CAL_SERASTRING);
            for (j = 0; j < RTL_NUMBER_OF(Pictures) && (Flags & DATE_USE_ALT_CALENDAR); j++)
            {
                ok(GetCalendarInfoEx(Locale, Calendar, NULL, Pictures[j].Type, Picture, RTL_NUMBER_OF(Picture), NULL) != 0,
                   "type %lx: error %lu\n", Pictures[j].Type, GetLastError());
                ok(GetDateFormatEx(Locale, Flags, &Time, Picture, Text, RTL_NUMBER_OF(Text), NULL) != 0, "error %lu\n",
                   GetLastError());
                CheckText(Locale, Flags | Pictures[j].Flags, &Time, NULL, Text);
            }
        }
        winetest_pop_context();
    }
    ok(Tested != 0, "no dates for this calendar\n");
    winetest_pop_context();
}

START_TEST(DateAltCalendar)
{
    static const SYSTEMTIME March = { 2024, 3, 0, 20 }, Leap = { 2000, 2, 0, 29 }, First = { 1601, 1, 0, 1 };
    WCHAR Hijri[80], UmAlQura[80], Text[80];
    CALID Calendar;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Locales); i++)
    {
        TestLocale(Locales[i], DATE_USE_ALT_CALENDAR, FirstCalendar(Locales[i], LOCALE_IOPTIONALCALENDAR));
        Calendar = FirstCalendar(Locales[i], LOCALE_ICALENDARTYPE);
        if (Calendar != CAL_GREGORIAN)
            TestLocale(Locales[i], 0, Calendar);
        SetLastError(0xdead);
        ok_int(GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR | 0x80, &March, NULL, Text, RTL_NUMBER_OF(Text), NULL), 0);
        ok_long(GetLastError(), ERROR_INVALID_FLAGS);
    }

    CheckText(L"en-US", 0, &Leap, L"y|yy|yyy|yyyy|yyyyy", L"0|00|2000|2000|2000");
    CheckText(L"en-US", 0, &First, L"y|yy|yyy", L"1|01|1601");
    CheckText(L"ko-KR", DATE_USE_ALT_CALENDAR, &Leap, L"y|yy|yyy|yyyyy", L"33|33|4333|4333");
    CheckText(L"fa-IR", 0, &March, L"y|yy|yyy|yyyyy", L"3|03|1403|1403");

    for (i = 0; i < 12; i++)
    {
        Hijri[0] = UmAlQura[0] = 0;
        ok(GetCalendarInfoEx(L"ar-SA", CAL_HIJRI, NULL, CAL_SMONTHNAME1 + i, Hijri, RTL_NUMBER_OF(Hijri), NULL) != 0,
           "month %lu: error %lu\n", i + 1, GetLastError());
        ok(GetCalendarInfoEx(L"ar-SA", CAL_UMALQURA, NULL, CAL_SMONTHNAME1 + i, UmAlQura, RTL_NUMBER_OF(UmAlQura), NULL) != 0,
           "month %lu: error %lu\n", i + 1, GetLastError());
        ok(!wcscmp(Hijri, UmAlQura), "month %lu: %s and %s\n", i + 1, wine_dbgstr_w(Hijri), wine_dbgstr_w(UmAlQura));
        if (i == 0)
            ok(!wcscmp(UmAlQura, L"\u0645\u062d\u0631\u0645"), "%s\n", wine_dbgstr_w(UmAlQura));
    }
}
