#pragma once

/*******************************************************************************\
|*                               Icon Resources                                *|
\*******************************************************************************/

#define IDI_MAIN            100
#define IDI_CABINET         101
#define IDI_PRINTER         102
#define IDI_DESKTOP         103
#define IDI_PRINTER_PROBLEM 104
#define IDI_STARTMENU       107
#define IDI_RECYCLEBIN      108
#define IDI_SHOWINFO        109
#define IDI_SHOWALERT       110
#define IDI_SHOWERROR       111
#define IDI_COMPUTER        205
#define IDI_ARROWLEFT       250
#define IDI_ARROWRIGHT      251
#define IDI_FOLDER          252
#define IDI_INTERNET        253
#define IDI_MAIL            254
#define IDI_MAILSMALL       256
#define IDI_STARTMENU2      257
#define IDI_STARTORB        258
#define IDI_STARTORB_HOVER  259
#define IDI_STARTORB_PRESSED 260
#define IDI_FLU_WIFI1       300
#define IDI_FLU_WIFI2       301
#define IDI_FLU_WIFI3       302
#define IDI_FLU_WIFI4       303
#define IDI_FLU_WIFIOFF     304
#define IDI_FLU_PLUG        305
#define IDI_FLU_SETTINGS    306
#define IDI_FLU_REFRESH     307
#define IDI_FLU_GLOBE       308
#define IDI_FLU_SPK0        309
#define IDI_FLU_SPK1        310
#define IDI_FLU_SPK2        311
#define IDI_FLU_SPKMUTE     312
#define IDI_FLU_SPK3        313
#define IDI_FLU_SQUARE       320
#define IDI_FLU_SQUAREMULTI  321
#define IDI_FLU_GRID         322
#define IDI_FLU_GRIDREG      323
#define IDI_FLU_LIST         324
#define IDI_FLU_NAVIGATION   325
#define IDI_FLU_TILES        326
#define IDI_FLU_COPYICO      327
#define IDI_FLU_CUTICO       328
#define IDI_FLU_PASTEICO     329
#define IDI_FLU_DELETEICO    330
#define IDI_FLU_RENAME       331
#define IDI_FLU_FOLDERADD    332
#define IDI_FLU_FOLDEROPEN   333
#define IDI_FLU_OPTIONS      334
#define IDI_FLU_PIN          335
#define IDI_FLU_LINK         336
#define IDI_FLU_WRENCH       337
#define IDI_FLU_HARDDRIVE    338
#define IDI_FLU_DESKTOP      339
#define IDI_FLU_DOCUMENT     340
#define IDI_FLU_SEARCH       341
#define IDI_FLU_ARROWLEFT    342
#define IDI_FLU_ARROWRIGHT   343
#define IDI_FLU_ARROWUP      344
#define IDI_FLU_CHEVDOWN     345
#define IDI_FLU_CHEVUP       346
#define IDI_FLU_CHEVRIGHT    347
#define IDI_FLU_PLAYCIRCLE   348
#define IDI_FLU_UNINSTALL    349
#define IDI_FLU_DESKCHECK    350
#define IDI_FLU_FOLDERMONO   351
#define IDI_FLU_LOCK         352
#define IDI_FLU_AIRPLANE     353
#define IDI_FLU_WIFIWARN     354
#define IDI_FLU_WIFI1_LIGHT        1300
#define IDI_FLU_WIFI2_LIGHT        1301
#define IDI_FLU_WIFI3_LIGHT        1302
#define IDI_FLU_WIFI4_LIGHT        1303
#define IDI_FLU_WIFIOFF_LIGHT      1304
#define IDI_FLU_SPK0_LIGHT         1309
#define IDI_FLU_SPK1_LIGHT         1310
#define IDI_FLU_SPK2_LIGHT         1311
#define IDI_FLU_SPKMUTE_LIGHT      1312
#define IDI_FLU_SPK3_LIGHT         1313
#define IDI_FLU_SPK0_CLASSIC       2309
#define IDI_FLU_SPK1_CLASSIC       2310
#define IDI_FLU_SPK2_CLASSIC       2311
#define IDI_FLU_SPKMUTE_CLASSIC    2312
#define IDI_FLU_SPK3_CLASSIC       2313
#define IDI_FLU_WIFIWARN_LIGHT     1354
#define IDI_FLU_BATT0        355
#define IDI_FLU_BATT1        356
#define IDI_FLU_BATT2        357
#define IDI_FLU_BATT3        358
#define IDI_FLU_BATT4        359
#define IDI_FLU_BATTCHG      360
#define IDI_FLU_BATTWARN     361
#define IDI_FLU_NETADAPTER   362
#define IDI_FLU_ADD          363
#define IDI_FLU_TRAYCHEVUP   364
#define IDI_FLU_TRAYCHEVDOWN 365
#define IDI_FLU_BELL         366
#define IDI_FLU_BELLUNREAD   367
#define IDI_FLU_TRAYACCESS   368
#define IDI_FLU_TRAYCHEVRIGHT 369
#define IDI_FLU_TRAYDISMISS  380
#define IDI_FLU_SEARCHREG    381
#define IDI_FLU_WIFI1_LOCK   382
#define IDI_FLU_WIFI2_LOCK   383
#define IDI_FLU_WIFI3_LOCK   384
#define IDI_FLU_WIFI4_LOCK   385
#define IDI_FLU_WIFI1_LOCK_LIGHT   1382
#define IDI_FLU_WIFI2_LOCK_LIGHT   1383
#define IDI_FLU_WIFI3_LOCK_LIGHT   1384
#define IDI_FLU_WIFI4_LOCK_LIGHT   1385
#define IDI_FOLDER_DOCUMENTS 370
#define IDI_FOLDER_DOWNLOADS 371
#define IDI_FOLDER_MUSIC     372
#define IDI_FOLDER_PICTURES  373
#define IDI_FOLDER_VIDEOS    374
#define IDI_FOLDER_DESKTOP   375
#define IDI_FOLDER_GENERIC   376
#define IDI_DRIVE_FIXED      377
#define IDI_MY_PC            378
#define IDI_NETWORK_PLACES   379

/*******************************************************************************\
|*                               Bitmap Resources                              *|
\*******************************************************************************/

#define IDB_START                           143

/*******************************************************************************\
|*                                Menu Resources                               *|
\*******************************************************************************/

#define IDM_STARTMENU 204
#define IDM_TRAYWND   205

/* NOTE: The following constants may *NOT* be changed because
         they're hardcoded and need to be the exact values
         in order to get the start menu to work! */
#define IDM_PROGRAMS                504
#define IDM_FAVORITES               507
#define IDM_DOCUMENTS               501
#define IDM_SETTINGS                508
#define IDM_CONTROLPANEL            505
#define IDM_SECURITY                5001
#define IDM_SETTINGSAPP             5002
#define IDM_NETWORKCONNECTIONS      557
#define IDM_PRINTERSANDFAXES        510
#define IDM_TASKBARANDSTARTMENU     413
#define IDM_SEARCH                  520
#define IDM_HELPANDSUPPORT          503
#define IDM_RUN                     401
#define IDM_SYNCHRONIZE             553
#define IDM_LOGOFF                  402
#define IDM_DISCONNECT              5000
#define IDM_UNDOCKCOMPUTER          410
#define IDM_SHUTDOWN                506

/*******************************************************************************\
|*                               Dialog Resources                              *|
\*******************************************************************************/

#define IDD_STARTMENU_RENAME          21
#define IDC_STARTMENU_NAME            100

/*******************************************************************************\
|*                               String Resources                              *|
\*******************************************************************************/

#define IDS_STARTUP_ERROR                  105
#define IDS_START                          595
#define IDS_HELP_COMMAND                   732
#define IDS_RESTORE_ALL                    811
#define IDS_TRAYWND_UNDO_CASCADE           812
#define IDS_TRAYWND_UNDO_TILE              813
#define IDS_TRAYDESKBTN_TOOLTIP            814
#define IDS_TRAYCHEVRON_TOOLTIP            815
#define IDS_TRAYCLOCK_NEWNOTIFICATION      816
#define IDS_TRAYCLOCK_NEWNOTIFICATIONS     817
#define IDS_TRAYQUICKSETTINGS_TOOLTIP      818
#define IDS_SM2_SHUTDOWN                   832
#define IDS_QL_INSTALLED_APPS              1600
#define IDS_QL_POWER_OPTIONS               1601
#define IDS_QL_EVENT_VIEWER                1602
#define IDS_QL_SYSTEM                      1603
#define IDS_QL_DEVICE_MANAGER              1604
#define IDS_QL_NETWORK_CONNECTIONS         1605
#define IDS_QL_DISK_MANAGEMENT             1606
#define IDS_QL_COMPUTER_MANAGEMENT         1607
#define IDS_QL_TERMINAL                    1608
#define IDS_QL_TERMINAL_ADMIN              1609
#define IDS_QL_TASK_MANAGER                1610
#define IDS_QL_SETTINGS                    1611
#define IDS_QL_FILE_EXPLORER               1612
#define IDS_QL_SEARCH                      1613
#define IDS_QL_RUN                         1614
#define IDS_QL_POWER                       1615
#define IDS_QL_SIGN_OUT                    1616
#define IDS_QL_SLEEP                       1617
#define IDS_QL_HIBERNATE                   1618
#define IDS_QL_SHUT_DOWN                   1619
#define IDS_QL_RESTART                     1620
#define IDS_QL_DESKTOP                     1621
#define IDS_SM2_RESTART                    833
#define IDS_SM2_LOGOFF                     834
#define IDS_SM2_LOCK                       835
#define IDS_SM2_SLEEP                      836
#define IDS_SM2_HIBERNATE                  837
#define IDS_SM2_ERROR                      838
#define IDS_SM2_DOCUMENTS                  839
#define IDS_SM2_PICTURES                   840
#define IDS_SM2_MUSIC                      841
#define IDS_SM2_GAMES                      842
#define IDS_SM2_COMPUTER                   843
#define IDS_SM2_SETTINGS                   844
#define IDS_SM2_DEVICES                    845
#define IDS_SM2_ASSIST                     846
#define IDS_SM2_ALLPROGRAMS                847
#define IDS_SM2_BACK                       848
#define IDS_SM2_NOMATCH                    849
#define IDS_SM2_RENAME                     850
#define IDS_SM2_RENAME_FAILED              851
#define IDS_SM2_REMOVE                     852
#define IDS_SM2_SEARCH                     853
#define IDS_SM2_APPS                       854
#define IDS_SM2_RECENTFILES                855
#define IDS_SM2_PLACES                     856
#define IDS_SM2_NOFILES                    857
#define IDS_SM2_MORE                       858
#define IDS_KO_SEARCH                      860
#define IDS_KO_APPLICATIONS                861
#define IDS_KO_PLACES                      862
#define IDS_KO_FAVORITES                   863
#define IDS_KO_ALLAPPS                     864
#define IDS_KO_COMPUTER                    865
#define IDS_KO_HISTORY                     866
#define IDS_KO_FREQUENT                    867
#define IDS_KO_SLEEP                       868
#define IDS_KO_HIBERNATE                   869
#define IDS_KO_RESTART                     870
#define IDS_KO_SHUTDOWN                    871
#define IDS_KO_SESSION                     872
#define IDS_KO_LOCK                        873
#define IDS_KO_LOGOUT                      874
#define IDS_KO_NOMATCH                     875
#define IDS_KO_CONFIGURE                   876
#define IDS_KO_PIN                         877
#define IDS_KO_RESULTS                     878
#define IDS_KO_SETTINGS                    879
#define IDS_KO_HOME                        880
#define IDS_KO_DOCUMENTS                   881
#define IDS_KO_PICTURES                    882
#define IDS_KO_MUSIC                       883
#define IDS_KO_THISPC                      884
#define IDS_KO_ADDFAV                      885
#define IDS_KO_REMOVEFAV                   886
#define IDS_KO_ADDDESKTOP                  887
#define IDS_KO_PINTASK                     888
#define IDS_KO_EDITAPP                     889
#define IDS_KO_MANAGE                      890
#define IDS_KO_STATUS                      891
#define IDS_KO_BACK                        892
#define IDS_KO_CONFIGTRAY                  893
#define IDS_KO_NETWORKS                    894
#define IDS_KO_BLUETOOTH                   895
#define IDS_KO_AUDIO                       896
#define IDS_KO_POWER                       897
#define IDS_KO_MEDIA                       995
#define IDS_PM_NOMEDIA                     996
#define IDS_PM_NOTITLE                     997
#define IDS_KO_NOTIFICATIONS               898
#define IDS_PC_TODAY                       899
#define IDS_PC_DAYS                        900
#define IDS_PC_MONTHS                      901
#define IDS_PC_YEARS                       902
#define IDS_PN_DND                         903
#define IDS_PN_HOUR                        904
#define IDS_PN_FOURHOURS                   905
#define IDS_PN_EVENING                     906
#define IDS_PN_MORNING                     907
#define IDS_PN_MONDAY                      908
#define IDS_PN_MANUAL                      909
#define IDS_PN_AUTOEND                     910
#define IDS_PN_EMPTY                       911
#define IDS_PN_CLEARALL                    912
#define IDS_PN_CONFIGURE                   913
#define IDS_PN_JUSTNOW                     914
#define IDS_PN_MINAGO                      915
#define IDS_PN_MINUTESAGO                  916
#define IDS_PN_NOW                         917
#define IDS_PN_INMINUTES                   918
#define IDS_PN_TODAY                       919
#define IDS_PN_YESTERDAY                   920
#define IDS_PN_TOMORROW                    921
#define IDS_PN_DATEAT                      922
#define IDS_PA_DEVICES                     923
#define IDS_PA_APPLICATIONS                924
#define IDS_PA_OUTPUTDEVICES               925
#define IDS_PA_INPUTDEVICES                926
#define IDS_PA_OUTPUTSTREAMS               927
#define IDS_PA_INPUTSTREAMS                928
#define IDS_PA_NODEVICES                   929
#define IDS_PA_NOAPPS                      930
#define IDS_PA_CONFIGURE                   931
#define IDS_PA_MOREACTIONS                 932
#define IDS_PA_MUTEPLAYBACK                933
#define IDS_PA_MUTEINPUT                   934
#define IDS_PA_PLAYVIA                     935
#define IDS_PA_RECORDVIA                   936
#define IDS_PA_SYSTEMSOUNDS                937
#define IDS_PP_TITLE                       938
#define IDS_PP_TITLEBATTERY                939
#define IDS_PP_CONFIGURE                   940
#define IDS_PP_PROFILE                     941
#define IDS_PP_POWERSAVE                   942
#define IDS_PP_BALANCED                    943
#define IDS_PP_PERFORMANCE                 944
#define IDS_PP_NOTAVAILABLE                945
#define IDS_PP_NOPROFILES                  946
#define IDS_PP_BATTERY                     947
#define IDS_PP_CHARGING                    948
#define IDS_PP_DISCHARGING                 949
#define IDS_PP_FULL                        950
#define IDS_PP_NOTCHARGING                 951
#define IDS_PP_UNKNOWN                     952
#define IDS_PP_REMAINING                   953
#define IDS_PP_TOFULL                      954
#define IDS_PP_ESTIMATING                  955
#define IDS_PP_BLOCK                       956
#define IDS_PP_BLOCKHINT                   957
#define IDS_PB_CONFIGURE                   958
#define IDS_PB_PAIR                        959
#define IDS_PB_ENABLE                      960
#define IDS_PB_ENABLEBUTTON                961
#define IDS_PB_NOADAPTERS                  962
#define IDS_PB_DISABLED                    963
#define IDS_PB_NODEVICES                   964
#define IDS_PB_CONNECTED                   965
#define IDS_PB_AVAILABLE                   966
#define IDS_PB_HEADSET                     967
#define IDS_PB_HEADPHONES                  968
#define IDS_PB_AUDIO                       969
#define IDS_PB_KEYBOARD                    970
#define IDS_PB_MOUSE                       971
#define IDS_PB_JOYPAD                      972
#define IDS_PB_PHONE                       973
#define IDS_PB_CAMERA                      974
#define IDS_PB_PRINTER                     975
#define IDS_PB_OTHER                       976
#define IDS_PW_CONFIGURE                   977
#define IDS_PW_SEARCH                      978
#define IDS_PW_HOTSPOT                     979
#define IDS_PW_CONNECT                     980
#define IDS_PW_DISCONNECT                  981
#define IDS_PW_CONNECTED                   982
#define IDS_PW_AVAILABLE                   983
#define IDS_PW_UNAVAILABLE                 984
#define IDS_PW_AIRPLANE                    985
#define IDS_PW_WIFIOFF                     986
#define IDS_PW_LOOKING                     987
#define IDS_PW_NOMATCHES                   988
#define IDS_PW_NOCONNECTIONS               989
#define IDS_PW_AIRPLANEHINT                990
#define IDS_PW_WIFIHINT                    991
#define IDS_PW_CONNECTING                  992
#define IDS_PW_TRAFFIC                     993
#define IDS_PW_PASSWORD                    994
#define IDS_SM2_PIN                        998
#define IDS_SM2_UNPIN                      999
#define IDS_SM2_MOVELEFT                   1000
#define IDS_SM2_MOVERIGHT                  1001
#define IDS_FP_VOLUME                      1010
#define IDS_FP_WIFI                        1011
#define IDS_FP_NETWORK                     1012
#define IDS_FP_POWER                       1013
#define IDS_FP_SOUNDSETTINGS               1014
#define IDS_FP_NETWORKSETTINGS             1015
#define IDS_FP_POWERSETTINGS               1016
#define IDS_FP_BLUETOOTHSETTINGS           1017
#define IDS_FP_SECURED                     1018
#define IDS_FP_OPEN                        1019
#define IDS_FP_CONNECTEDSECURED            1020

/*******************************************************************************\
|*                              Control Resources                              *|
\*******************************************************************************/

#define IDC_STARTBTN                         1140

/*******************************************************************************\
|*                            Accelerator Resources                            *|
\*******************************************************************************/

#define IDA_TASKBAR 251
#define IDMA_START 305
#define IDMA_CYCLE_FOCUS 41008
#define IDMA_SEARCH 41093
#define IDMA_RESTORE_OPEN 416
#define IDMA_MINIMIZE_ALL 419

#define ID_SHELL_CMD_PROPERTIES         (401)
#define ID_SHELL_CMD_OPEN_ALL_USERS     (402)
#define ID_SHELL_CMD_EXPLORE_ALL_USERS  (403)
#define ID_LOCKTASKBAR                  (404)
#define ID_SHELL_CMD_OPEN_TASKMGR       (405)
#define ID_SHELL_CMD_UNDO_ACTION        (406)
#define ID_SHELL_CMD_SHOW_DESKTOP       (407)
#define ID_SHELL_CMD_TILE_WND_V         (408)
#define ID_SHELL_CMD_TILE_WND_H         (409)
#define ID_SHELL_CMD_CASCADE_WND        (410)
#define ID_SHELL_CMD_CUST_NOTIF         (411)
#define ID_SHELL_CMD_ADJUST_DAT         (412)
#define ID_SHELL_CMD_RESTORE_ALL        (413)
