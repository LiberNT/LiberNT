;
; netmsg_msg.mc MESSAGE resources for netmsg.dll
;
;
; IMPORTANT: When a new language is added, all messages in this file need to be
; either translated or at least duplicated for the new language.
; This is a new requirement by MS mc.exe
; To do this, start with a regex replace:
; - In VS IDE: "Language=English\r\n(?<String>(?:[^\.].*\r\n)*\.\r\n)" -> "Language=English\r\n${String}Language=MyLanguage\r\n${String}"
; - In Notepad++: "Language=English\r\n([^\.].*\r\n\.\r\n)" -> "Language=English\r\n(\1)Language=MyLanguage\r\n(\1)"
;

;
; Polish translation by; Updated by pithwz - Piotr Hetnarowicz (piotrhwz@gmail.com) (April, 2020)
; Romanian translation by Ștefan Fulea (stefan dot fulea at mail dot com)
; Russian translation by Kudratov Olimjon (olim98@bk.ru)
; Spanish translation by Ismael Ferreras Morezuelas <2014-11-07>
; Turkish translation by 2015 Erdem Ersoy (eersoy93) (erdemersoy [at] erdemersoy [dot] net)
; Simplified Chinese translation by Henry Tang Ih 2016 (henrytang2@hotmail.com)
; Traditional Chinese translation by Henry Tang Ih 2016 (henrytang2@hotmail.com)
;

MessageIdTypedef=DWORD

SeverityNames=(Success=0x0:STATUS_SEVERITY_SUCCESS
               Informational=0x1:STATUS_SEVERITY_INFORMATIONAL
               Warning=0x2:STATUS_SEVERITY_WARNING
               Error=0x3:STATUS_SEVERITY_ERROR
              )

FacilityNames=(System=0x0:FACILITY_SYSTEM
              )

LanguageNames=(English=0x409:MSG00409
               Polish=0x415:MSG00415
               Romanian=0x418:MSG00418
               Russian=0x419:MSG00419
               Spanish=0x40A:MSG0040A
               Turkish=0x41F:MSG0041F
               Chinese=0x804:MSG00804
               Taiwanese=0x404:MSG00404
              )


;
; lmerr.h message definitions (2100 - 2999 NERR_BASE)
;

MessageId=2102
Severity=Success
Facility=System
SymbolicName=NERR_NetNotStarted
Language=English
The workstation driver is not installed.
.
Language=Polish
Nie zainstalowano sterownika stacji roboczej.
.
Language=Romanian
The workstation driver is not installed.
.
Language=Russian
The workstation driver is not installed.
.
Language=Spanish
The workstation driver is not installed.
.
Language=Turkish
The workstation driver is not installed.
.
Language=Chinese
没有安装工作站驱动程序。
.
Language=Taiwanese
未安裝工作站驅動程式。
.

MessageId=2103
Severity=Success
Facility=System
SymbolicName=NERR_UnknownServer
Language=English
The server could not be located.
.
Language=Polish
Nie można zlokalizować serwera.
.
Language=Romanian
The server could not be located.
.
Language=Russian
The server could not be located.
.
Language=Spanish
The server could not be located.
.
Language=Turkish
The server could not be located.
.
Language=Chinese
无法找到服务器。
.
Language=Taiwanese
找不到伺服器。
.

MessageId=2104
Severity=Success
Facility=System
SymbolicName=NERR_ShareMem
Language=English
An internal error occurred.  The network cannot access a shared memory segment.
.
Language=Polish
Wystąpił błąd wewnętrzny. Sieć nie ma dostępu do wspólnego segmentu pamięci.
.
Language=Romanian
An internal error occurred. The network cannot access a shared memory segment.
.
Language=Russian
An internal error occurred. The network cannot access a shared memory segment.
.
Language=Spanish
An internal error occurred. The network cannot access a shared memory segment.
.
Language=Turkish
An internal error occurred. The network cannot access a shared memory segment.
.
Language=Chinese
发生内部错误。网络无法访问共享内存段。
.
Language=Taiwanese
發生內部錯誤。網路無法存取共用記憶體區段。
.

MessageId=2105
Severity=Success
Facility=System
SymbolicName=NERR_NoNetworkResource
Language=English
A network resource shortage occurred .
.
Language=Polish
Wystąpił niedobór zasobów sieciowych.
.
Language=Romanian
A network resource shortage occurred .
.
Language=Russian
A network resource shortage occurred .
.
Language=Spanish
A network resource shortage occurred .
.
Language=Turkish
A network resource shortage occurred .
.
Language=Chinese
出现网络资源短缺。
.
Language=Taiwanese
網路資源不足。
.

MessageId=2106
Severity=Success
Facility=System
SymbolicName=NERR_RemoteOnly
Language=English
This operation is not supported on workstations.
.
Language=Polish
Ta operacja nie jest obsługiwana na stacjach roboczych.
.
Language=Romanian
This operation is not supported on workstations.
.
Language=Russian
This operation is not supported on workstations.
.
Language=Spanish
This operation is not supported on workstations.
.
Language=Turkish
This operation is not supported on workstations.
.
Language=Chinese
工作站上不支持此操作。
.
Language=Taiwanese
工作站不支援這項作業。
.

MessageId=2107
Severity=Success
Facility=System
SymbolicName=NERR_DevNotRedirected
Language=English
The device is not connected.
.
Language=Polish
Urządzenie nie jest podłączone.
.
Language=Romanian
The device is not connected.
.
Language=Russian
The device is not connected.
.
Language=Spanish
The device is not connected.
.
Language=Turkish
The device is not connected.
.
Language=Chinese
设备未连接。
.
Language=Taiwanese
裝置未連線。
.

MessageId=2114
Severity=Success
Facility=System
SymbolicName=NERR_ServerNotStarted
Language=English
The Server service is not started.
.
Language=Polish
Nie uruchomiono usługi Serwer.
.
Language=Romanian
The Server service is not started.
.
Language=Russian
The Server service is not started.
.
Language=Spanish
The Server service is not started.
.
Language=Turkish
The Server service is not started.
.
Language=Chinese
Server 服务尚未启动。
.
Language=Taiwanese
Server 服務尚未啟動。
.

MessageId=2115
Severity=Success
Facility=System
SymbolicName=NERR_ItemNotFound
Language=English
The queue is empty.
.
Language=Polish
Kolejka jest pusta.
.
Language=Romanian
The queue is empty.
.
Language=Russian
The queue is empty.
.
Language=Spanish
The queue is empty.
.
Language=Turkish
The queue is empty.
.
Language=Chinese
队列为空。
.
Language=Taiwanese
佇列是空的。
.

MessageId=2116
Severity=Success
Facility=System
SymbolicName=NERR_UnknownDevDir
Language=English
The device or directory does not exist.
.
Language=Polish
Urządzenie lub katalog nie istnieje.
.
Language=Romanian
The device or directory does not exist.
.
Language=Russian
The device or directory does not exist.
.
Language=Spanish
The device or directory does not exist.
.
Language=Turkish
The device or directory does not exist.
.
Language=Chinese
设备或目录不存在。
.
Language=Taiwanese
裝置或目錄不存在。
.

MessageId=2117
Severity=Success
Facility=System
SymbolicName=NERR_RedirectedPath
Language=English
The operation is invalid on a redirected resource.
.
Language=Polish
Ta operacja na przekierowanym zasobie jest nieprawidłowa.
.
Language=Romanian
The operation is invalid on a redirected resource.
.
Language=Russian
The operation is invalid on a redirected resource.
.
Language=Spanish
The operation is invalid on a redirected resource.
.
Language=Turkish
The operation is invalid on a redirected resource.
.
Language=Chinese
对重定向资源的操作无效。
.
Language=Taiwanese
對重新導向的資源執行此作業無效。
.

MessageId=2118
Severity=Success
Facility=System
SymbolicName=NERR_DuplicateShare
Language=English
The name has already been shared.
.
Language=Polish
Ta nazwa została już udostępniona.
.
Language=Romanian
The name has already been shared.
.
Language=Russian
The name has already been shared.
.
Language=Spanish
The name has already been shared.
.
Language=Turkish
The name has already been shared.
.
Language=Chinese
该名称已被共享。
.
Language=Taiwanese
該名稱已經共用。
.

MessageId=2119
Severity=Success
Facility=System
SymbolicName=NERR_NoRoom
Language=English
The server is currently out of the requested resource.
.
Language=Polish
Na serwerze brak obecnie żądanego zasobu.
.
Language=Romanian
The server is currently out of the requested resource.
.
Language=Russian
The server is currently out of the requested resource.
.
Language=Spanish
The server is currently out of the requested resource.
.
Language=Turkish
The server is currently out of the requested resource.
.
Language=Chinese
服务器当前没有足够的所请求资源。
.
Language=Taiwanese
伺服器目前缺乏所要求的資源。
.

MessageId=2121
Severity=Success
Facility=System
SymbolicName=NERR_TooManyItems
Language=English
Requested addition of items exceeds the maximum allowed.
.
Language=Polish
Żądana operacja dodania elementów spowoduje przekroczenie dozwolonego maksimum.
.
Language=Romanian
Requested addition of items exceeds the maximum allowed.
.
Language=Russian
Requested addition of items exceeds the maximum allowed.
.
Language=Spanish
Requested addition of items exceeds the maximum allowed.
.
Language=Turkish
Requested addition of items exceeds the maximum allowed.
.
Language=Chinese
请求添加的项目数超过了允许的最大值。
.
Language=Taiwanese
要求新增的項目超出允許的最大值。
.

MessageId=2122
Severity=Success
Facility=System
SymbolicName=NERR_InvalidMaxUsers
Language=English
The Peer service supports only two simultaneous users.
.
Language=Polish
Usługa Peer obsługuje tylko dwóch jednocześnie działających użytkowników.
.
Language=Romanian
The Peer service supports only two simultaneous users.
.
Language=Russian
The Peer service supports only two simultaneous users.
.
Language=Spanish
The Peer service supports only two simultaneous users.
.
Language=Turkish
The Peer service supports only two simultaneous users.
.
Language=Chinese
Peer 服务只支持两个并发用户。
.
Language=Taiwanese
Peer 服務只支援兩個同時使用的使用者。
.

MessageId=2123
Severity=Success
Facility=System
SymbolicName=NERR_BufTooSmall
Language=English
The API return buffer is too small.
.
Language=Polish
Bufor zwrotu API jest za mały.
.
Language=Romanian
The API return buffer is too small.
.
Language=Russian
The API return buffer is too small.
.
Language=Spanish
The API return buffer is too small.
.
Language=Turkish
The API return buffer is too small.
.
Language=Chinese
API 返回缓冲区太小。
.
Language=Taiwanese
API 傳回緩衝區太小。
.

MessageId=2127
Severity=Success
Facility=System
SymbolicName=NERR_RemoteErr
Language=English
A remote API error occurred.
.
Language=Polish
Wystąpił błąd zdalnego API.
.
Language=Romanian
A remote API error occurred.
.
Language=Russian
A remote API error occurred.
.
Language=Spanish
A remote API error occurred.
.
Language=Turkish
A remote API error occurred.
.
Language=Chinese
发生远程 API 错误。
.
Language=Taiwanese
發生遠端 API 錯誤。
.

MessageId=2131
Severity=Success
Facility=System
SymbolicName=NERR_LanmanIniError
Language=English
An error occurred when opening or reading the configuration file.
.
Language=Polish
Wystąpił błąd podczas otwierania lub odczytu pliku konfiguracyjnego.
.
Language=Romanian
An error occurred when opening or reading the configuration file.
.
Language=Russian
An error occurred when opening or reading the configuration file.
.
Language=Spanish
An error occurred when opening or reading the configuration file.
.
Language=Turkish
An error occurred when opening or reading the configuration file.
.
Language=Chinese
打开或读取配置文件时出错。
.
Language=Taiwanese
開啟或讀取設定檔時發生錯誤。
.

MessageId=2136
Severity=Success
Facility=System
SymbolicName=NERR_NetworkError
Language=English
A general network error occurred.
.
Language=Polish
Wystąpił ogólny błąd sieciowy.
.
Language=Romanian
A general network error occurred.
.
Language=Russian
A general network error occurred.
.
Language=Spanish
A general network error occurred.
.
Language=Turkish
A general network error occurred.
.
Language=Chinese
发生常规网络错误。
.
Language=Taiwanese
發生一般網路錯誤。
.

MessageId=2137
Severity=Success
Facility=System
SymbolicName=NERR_WkstaInconsistentState
Language=English
The Workstation service is in an inconsistent state. Restart the computer before restarting the Workstation service.
.
Language=Polish
Usługa Stacja robocza jest w niezgodnym stanie. Uruchom ponownie komputer i uruchom tę usługę jeszcze raz.
.
Language=Romanian
The Workstation service is in an inconsistent state. Restart the computer before restarting the Workstation service.
.
Language=Russian
The Workstation service is in an inconsistent state. Restart the computer before restarting the Workstation service.
.
Language=Spanish
The Workstation service is in an inconsistent state. Restart the computer before restarting the Workstation service.
.
Language=Turkish
The Workstation service is in an inconsistent state. Restart the computer before restarting the Workstation service.
.
Language=Chinese
Workstation 服务处于不一致状态。请在重新启动 Workstation 服务之前重启计算机。
.
Language=Taiwanese
Workstation 服務處於不一致的狀態。請先重新啟動電腦，再重新啟動 Workstation 服務。
.

MessageId=2138
Severity=Success
Facility=System
SymbolicName=NERR_WkstaNotStarted
Language=English
The Workstation service has not been started.
.
Language=Polish
Nie uruchomiono usługi Stacja robocza.
.
Language=Romanian
The Workstation service has not been started.
.
Language=Russian
The Workstation service has not been started.
.
Language=Spanish
The Workstation service has not been started.
.
Language=Turkish
The Workstation service has not been started.
.
Language=Chinese
Workstation 服务尚未启动。
.
Language=Taiwanese
Workstation 服務尚未啟動。
.

MessageId=2139
Severity=Success
Facility=System
SymbolicName=NERR_BrowserNotStarted
Language=English
The requested information is not available.
.
Language=Polish
Żądane informacje nie są dostępne.
.
Language=Romanian
The requested information is not available.
.
Language=Russian
The requested information is not available.
.
Language=Spanish
The requested information is not available.
.
Language=Turkish
The requested information is not available.
.
Language=Chinese
请求的信息不可用。
.
Language=Taiwanese
無法取得要求的資訊。
.

MessageId=2140
Severity=Success
Facility=System
SymbolicName=NERR_InternalError
Language=English
An internal LiberNT error occurred.
.
Language=Polish
Wystąpił wewnętrzny błąd systemu LiberNT.
.
Language=Romanian
An internal LiberNT error occurred.
.
Language=Russian
An internal LiberNT error occurred.
.
Language=Spanish
An internal LiberNT error occurred.
.
Language=Turkish
An internal LiberNT error occurred.
.
Language=Chinese
发生内部错误。
.
Language=Taiwanese
發生內部錯誤。
.

MessageId=2141
Severity=Success
Facility=System
SymbolicName=NERR_BadTransactConfig
Language=English
The server is not configured for transactions.
.
Language=Polish
Serwer nie jest skonfigurowany do transakcji.
.
Language=Romanian
The server is not configured for transactions.
.
Language=Russian
The server is not configured for transactions.
.
Language=Spanish
The server is not configured for transactions.
.
Language=Turkish
The server is not configured for transactions.
.
Language=Chinese
服务器没有配置事务处理。
.
Language=Taiwanese
伺服器未設定交易處理。
.

MessageId=2142
Severity=Success
Facility=System
SymbolicName=NERR_InvalidAPI
Language=English
The requested API is not supported on the remote server.
.
Language=Polish
Żądany interfejs API nie jest obsługiwany na serwerze zdalnym.
.
Language=Romanian
The requested API is not supported on the remote server.
.
Language=Russian
The requested API is not supported on the remote server.
.
Language=Spanish
The requested API is not supported on the remote server.
.
Language=Turkish
The requested API is not supported on the remote server.
.
Language=Chinese
远程服务器不支持请求的 API。
.
Language=Taiwanese
遠端伺服器不支援要求的 API。
.

MessageId=2143
Severity=Success
Facility=System
SymbolicName=NERR_BadEventName
Language=English
The event name is invalid.
.
Language=Polish
Nazwa zdarzenia jest nieprawidłowa.
.
Language=Romanian
The event name is invalid.
.
Language=Russian
The event name is invalid.
.
Language=Spanish
The event name is invalid.
.
Language=Turkish
The event name is invalid.
.
Language=Chinese
事件名称无效。
.
Language=Taiwanese
事件名稱無效。
.

MessageId=2144
Severity=Success
Facility=System
SymbolicName=NERR_DupNameReboot
Language=English
The computer name already exists on the network. Change it and restart the computer.
.
Language=Polish
Nazwa komputera istnieje już w sieci. Zmień ją i ponownie uruchom komputer.
.
Language=Romanian
The computer name already exists on the network. Change it and restart the computer.
.
Language=Russian
The computer name already exists on the network. Change it and restart the computer.
.
Language=Spanish
The computer name already exists on the network. Change it and restart the computer.
.
Language=Turkish
The computer name already exists on the network. Change it and restart the computer.
.
Language=Chinese
网络上已存在该计算机名称。请更改名称并重启计算机。
.
Language=Taiwanese
網路上已經存在這個電腦名稱。請變更名稱並重新啟動電腦。
.

MessageId=2146
Severity=Success
Facility=System
SymbolicName=NERR_CfgCompNotFound
Language=English
The specified component could not be found in the configuration information.
.
Language=Polish
Nie można odnaleźć określonego składnika w informacjach konfiguracyjnych.
.
Language=Romanian
The specified component could not be found in the configuration information.
.
Language=Russian
The specified component could not be found in the configuration information.
.
Language=Spanish
The specified component could not be found in the configuration information.
.
Language=Turkish
The specified component could not be found in the configuration information.
.
Language=Chinese
在配置信息中找不到指定的组件。
.
Language=Taiwanese
在設定資訊中找不到指定的元件。
.

MessageId=2147
Severity=Success
Facility=System
SymbolicName=NERR_CfgParamNotFound
Language=English
The specified parameter could not be found in the configuration information.
.
Language=Polish
Nie można odnaleźć określonego parametru w informacjach konfiguracyjnych.
.
Language=Romanian
The specified parameter could not be found in the configuration information.
.
Language=Russian
The specified parameter could not be found in the configuration information.
.
Language=Spanish
The specified parameter could not be found in the configuration information.
.
Language=Turkish
The specified parameter could not be found in the configuration information.
.
Language=Chinese
在配置信息中找不到指定的参数。
.
Language=Taiwanese
在設定資訊中找不到指定的參數。
.

MessageId=2149
Severity=Success
Facility=System
SymbolicName=NERR_LineTooLong
Language=English
A line in the configuration file is too long.
.
Language=Polish
Jeden z wierszy pliku konfiguracyjnego jest za długi.
.
Language=Romanian
A line in the configuration file is too long.
.
Language=Russian
A line in the configuration file is too long.
.
Language=Spanish
A line in the configuration file is too long.
.
Language=Turkish
A line in the configuration file is too long.
.
Language=Chinese
配置文件中的某一行太长。
.
Language=Taiwanese
設定檔中的某一行太長。
.

MessageId=2150
Severity=Success
Facility=System
SymbolicName=NERR_QNotFound
Language=English
The printer does not exist.
.
Language=Polish
Drukarka nie istnieje.
.
Language=Romanian
The printer does not exist.
.
Language=Russian
The printer does not exist.
.
Language=Spanish
The printer does not exist.
.
Language=Turkish
The printer does not exist.
.
Language=Chinese
打印机不存在。
.
Language=Taiwanese
印表機不存在。
.

MessageId=2151
Severity=Success
Facility=System
SymbolicName=NERR_JobNotFound
Language=English
The print job does not exist.
.
Language=Polish
Zadanie drukowania nie istnieje.
.
Language=Romanian
The print job does not exist.
.
Language=Russian
The print job does not exist.
.
Language=Spanish
The print job does not exist.
.
Language=Turkish
The print job does not exist.
.
Language=Chinese
打印作业不存在。
.
Language=Taiwanese
列印工作不存在。
.

MessageId=2152
Severity=Success
Facility=System
SymbolicName=NERR_DestNotFound
Language=English
The printer destination cannot be found.
.
Language=Polish
Nie można odnaleźć miejsca docelowego drukowania.
.
Language=Romanian
The printer destination cannot be found.
.
Language=Russian
The printer destination cannot be found.
.
Language=Spanish
The printer destination cannot be found.
.
Language=Turkish
The printer destination cannot be found.
.
Language=Chinese
找不到打印机目标。
.
Language=Taiwanese
找不到印表機目的地。
.

MessageId=2153
Severity=Success
Facility=System
SymbolicName=NERR_DestExists
Language=English
The printer destination already exists.
.
Language=Polish
Drukarka docelowa już istnieje.
.
Language=Romanian
The printer destination already exists.
.
Language=Russian
The printer destination already exists.
.
Language=Spanish
The printer destination already exists.
.
Language=Turkish
The printer destination already exists.
.
Language=Chinese
打印机目标已存在。
.
Language=Taiwanese
印表機目的地已經存在。
.

MessageId=2154
Severity=Success
Facility=System
SymbolicName=NERR_QExists
Language=English
The printer queue already exists.
.
Language=Polish
Kolejka wydruku już istnieje.
.
Language=Romanian
The printer queue already exists.
.
Language=Russian
The printer queue already exists.
.
Language=Spanish
The printer queue already exists.
.
Language=Turkish
The printer queue already exists.
.
Language=Chinese
打印机队列已经存在。
.
Language=Taiwanese
印表機佇列已經存在。
.

MessageId=2155
Severity=Success
Facility=System
SymbolicName=NERR_QNoRoom
Language=English
No more printers can be added.
.
Language=Polish
Nie można dodać więcej drukarek.
.
Language=Romanian
No more printers can be added.
.
Language=Russian
No more printers can be added.
.
Language=Spanish
No more printers can be added.
.
Language=Turkish
No more printers can be added.
.
Language=Chinese
无法再添加打印机。
.
Language=Taiwanese
無法再新增印表機。
.

MessageId=2156
Severity=Success
Facility=System
SymbolicName=NERR_JobNoRoom
Language=English
No more print jobs can be added.
.
Language=Polish
Nie można dodać więcej zadań drukowania.
.
Language=Romanian
No more print jobs can be added.
.
Language=Russian
No more print jobs can be added.
.
Language=Spanish
No more print jobs can be added.
.
Language=Turkish
No more print jobs can be added.
.
Language=Chinese
无法再添加打印作业。
.
Language=Taiwanese
無法再新增列印工作。
.

MessageId=2157
Severity=Success
Facility=System
SymbolicName=NERR_DestNoRoom
Language=English
No more printer destinations can be added.
.
Language=Polish
Nie można dodać więcej drukarek docelowych.
.
Language=Romanian
No more printer destinations can be added.
.
Language=Russian
No more printer destinations can be added.
.
Language=Spanish
No more printer destinations can be added.
.
Language=Turkish
No more printer destinations can be added.
.
Language=Chinese
无法再添加打印机目标。
.
Language=Taiwanese
無法再新增印表機目的端。
.

MessageId=2158
Severity=Success
Facility=System
SymbolicName=NERR_DestIdle
Language=English
This printer destination is idle and cannot accept control operations.
.
Language=Polish
Ta drukarka docelowa jest bezczynna i nie może akceptować operacji sterujących.
.
Language=Romanian
This printer destination is idle and cannot accept control operations.
.
Language=Russian
This printer destination is idle and cannot accept control operations.
.
Language=Spanish
This printer destination is idle and cannot accept control operations.
.
Language=Turkish
This printer destination is idle and cannot accept control operations.
.
Language=Chinese
此打印机目标处于空闲状态，不能接受控制操作。
.
Language=Taiwanese
這個印表機目的端處於閒置狀態，無法接受控制操作。
.

MessageId=2159
Severity=Success
Facility=System
SymbolicName=NERR_DestInvalidOp
Language=English
This printer destination request contains an invalid control function.
.
Language=Polish
To żądanie drukarki docelowej zawiera nieprawidłową funkcję sterującą.
.
Language=Romanian
This printer destination request contains an invalid control function.
.
Language=Russian
This printer destination request contains an invalid control function.
.
Language=Spanish
This printer destination request contains an invalid control function.
.
Language=Turkish
This printer destination request contains an invalid control function.
.
Language=Chinese
此打印机目标请求包含无效的控制功能。
.
Language=Taiwanese
這個印表機目的端要求包含無效的控制功能。
.

MessageId=2160
Severity=Success
Facility=System
SymbolicName=NERR_ProcNoRespond
Language=English
The print processor is not responding.
.
Language=Polish
Procesor wydruku nie odpowiada.
.
Language=Romanian
The print processor is not responding.
.
Language=Russian
The print processor is not responding.
.
Language=Spanish
The print processor is not responding.
.
Language=Turkish
The print processor is not responding.
.
Language=Chinese
打印处理器没有响应。
.
Language=Taiwanese
列印處理器沒有回應。
.

MessageId=2161
Severity=Success
Facility=System
SymbolicName=NERR_SpoolerNotLoaded
Language=English
The spooler is not running.
.
Language=Polish
Program buforujący nie jest uruchomiony.
.
Language=Romanian
The spooler is not running.
.
Language=Russian
The spooler is not running.
.
Language=Spanish
The spooler is not running.
.
Language=Turkish
The spooler is not running.
.
Language=Chinese
后台打印程序没有运行。
.
Language=Taiwanese
多工緩衝處理器沒有執行。
.

MessageId=2162
Severity=Success
Facility=System
SymbolicName=NERR_DestInvalidState
Language=English
This operation cannot be performed on the print destination in its current state.
.
Language=Polish
Nie można wykonać tej operacji na docelowym miejscu drukowania w jego obecnym stanie.
.
Language=Romanian
This operation cannot be performed on the print destination in its current state.
.
Language=Russian
This operation cannot be performed on the print destination in its current state.
.
Language=Spanish
This operation cannot be performed on the print destination in its current state.
.
Language=Turkish
This operation cannot be performed on the print destination in its current state.
.
Language=Chinese
无法对当前状态的打印目标执行此操作。
.
Language=Taiwanese
無法對目前狀態的列印目的端執行這項操作。
.

MessageId=2163
Severity=Success
Facility=System
SymbolicName=NERR_QInvalidState
Language=English
This operation cannot be performed on the printer queue in its current state.
.
Language=Polish
Nie można wykonać tej operacji na kolejce wydruku w jej obecnym stanie.
.
Language=Romanian
This operation cannot be performed on the printer queue in its current state.
.
Language=Russian
This operation cannot be performed on the printer queue in its current state.
.
Language=Spanish
This operation cannot be performed on the printer queue in its current state.
.
Language=Turkish
This operation cannot be performed on the printer queue in its current state.
.
Language=Chinese
无法对当前状态的打印机队列执行此操作。
.
Language=Taiwanese
無法對目前狀態的印表機佇列執行這項操作。
.

MessageId=2164
Severity=Success
Facility=System
SymbolicName=NERR_JobInvalidState
Language=English
This operation cannot be performed on the print job in its current state.
.
Language=Polish
Nie można wykonać tej operacji na zadaniu wydruku w jego obecnym stanie.
.
Language=Romanian
This operation cannot be performed on the print job in its current state.
.
Language=Russian
This operation cannot be performed on the print job in its current state.
.
Language=Spanish
This operation cannot be performed on the print job in its current state.
.
Language=Turkish
This operation cannot be performed on the print job in its current state.
.
Language=Chinese
无法对当前状态的打印作业执行此操作。
.
Language=Taiwanese
無法對目前狀態的列印工作執行這項操作。
.

MessageId=2165
Severity=Success
Facility=System
SymbolicName=NERR_SpoolNoMemory
Language=English
A spooler memory allocation failure occurred.
.
Language=Polish
Wystąpił błąd przydzielenia pamięci przez program buforujący.
.
Language=Romanian
A spooler memory allocation failure occurred.
.
Language=Russian
A spooler memory allocation failure occurred.
.
Language=Spanish
A spooler memory allocation failure occurred.
.
Language=Turkish
A spooler memory allocation failure occurred.
.
Language=Chinese
后台打印程序内存分配失败。
.
Language=Taiwanese
多工緩衝處理器記憶體配置失敗。
.

MessageId=2166
Severity=Success
Facility=System
SymbolicName=NERR_DriverNotFound
Language=English
The device driver does not exist.
.
Language=Polish
Sterownik urządzenia nie istnieje.
.
Language=Romanian
The device driver does not exist.
.
Language=Russian
The device driver does not exist.
.
Language=Spanish
The device driver does not exist.
.
Language=Turkish
The device driver does not exist.
.
Language=Chinese
设备驱动程序不存在。
.
Language=Taiwanese
裝置驅動程式不存在。
.

MessageId=2167
Severity=Success
Facility=System
SymbolicName=NERR_DataTypeInvalid
Language=English
The data type is not supported by the print processor.
.
Language=Polish
Ten typ danych nie jest obsługiwany przez procesor wydruku.
.
Language=Romanian
The data type is not supported by the print processor.
.
Language=Russian
The data type is not supported by the print processor.
.
Language=Spanish
The data type is not supported by the print processor.
.
Language=Turkish
The data type is not supported by the print processor.
.
Language=Chinese
打印处理器不支持该数据类型。
.
Language=Taiwanese
列印處理器不支援這個資料類型。
.

MessageId=2168
Severity=Success
Facility=System
SymbolicName=NERR_ProcNotFound
Language=English
The print processor is not installed.
.
Language=Polish
Procesor wydruku nie jest zainstalowany.
.
Language=Romanian
The print processor is not installed.
.
Language=Russian
The print processor is not installed.
.
Language=Spanish
The print processor is not installed.
.
Language=Turkish
The print processor is not installed.
.
Language=Chinese
打印处理器未安装。
.
Language=Taiwanese
列印處理器尚未安裝。
.

MessageId=2180
Severity=Success
Facility=System
SymbolicName=NERR_ServiceTableLocked
Language=English
The service database is locked.
.
Language=Polish
Baza danych usługi jest zablokowana.
.
Language=Romanian
The service database is locked.
.
Language=Russian
The service database is locked.
.
Language=Spanish
The service database is locked.
.
Language=Turkish
The service database is locked.
.
Language=Chinese
服务数据库已锁定。
.
Language=Taiwanese
服務資料庫已鎖定。
.

MessageId=2181
Severity=Success
Facility=System
SymbolicName=NERR_ServiceTableFull
Language=English
The service table is full.
.
Language=Polish
Tabela usługi jest zapełniona.
.
Language=Romanian
The service table is full.
.
Language=Russian
The service table is full.
.
Language=Spanish
The service table is full.
.
Language=Turkish
The service table is full.
.
Language=Chinese
服务表已满。
.
Language=Taiwanese
服務資料表已滿。
.

MessageId=2182
Severity=Success
Facility=System
SymbolicName=NERR_ServiceInstalled
Language=English
The requested service has already been started.
.
Language=Polish
Żądana usługa została już uruchomiona.
.
Language=Romanian
The requested service has already been started.
.
Language=Russian
The requested service has already been started.
.
Language=Spanish
The requested service has already been started.
.
Language=Turkish
The requested service has already been started.
.
Language=Chinese
请求的服务已经启动。
.
Language=Taiwanese
要求的服務已經啟動。
.

MessageId=2183
Severity=Success
Facility=System
SymbolicName=NERR_ServiceEntryLocked
Language=English
The service does not respond to control actions.
.
Language=Polish
Usługa nie reaguje na operacje sterujące.
.
Language=Romanian
The service does not respond to control actions.
.
Language=Russian
The service does not respond to control actions.
.
Language=Spanish
The service does not respond to control actions.
.
Language=Turkish
The service does not respond to control actions.
.
Language=Chinese
服务没有响应控制操作。
.
Language=Taiwanese
服務沒有回應控制動作。
.

MessageId=2184
Severity=Success
Facility=System
SymbolicName=NERR_ServiceNotInstalled
Language=English
The service has not been started.
.
Language=Polish
Usługa nie została uruchomiona.
.
Language=Romanian
The service has not been started.
.
Language=Russian
The service has not been started.
.
Language=Spanish
The service has not been started.
.
Language=Turkish
The service has not been started.
.
Language=Chinese
服务尚未启动。
.
Language=Taiwanese
服務尚未啟動。
.

MessageId=2185
Severity=Success
Facility=System
SymbolicName=NERR_BadServiceName
Language=English
The service name is invalid.
.
Language=Polish
Nazwa usługi jest nieprawidłowa.
.
Language=Romanian
The service name is invalid.
.
Language=Russian
The service name is invalid.
.
Language=Spanish
The service name is invalid.
.
Language=Turkish
The service name is invalid.
.
Language=Chinese
服务名无效。
.
Language=Taiwanese
服務名稱無效。
.

MessageId=2186
Severity=Success
Facility=System
SymbolicName=NERR_ServiceCtlTimeout
Language=English
The service is not responding to the control function.
.
Language=Polish
Usługa nie reaguje na funkcję sterującą.
.
Language=Romanian
The service is not responding to the control function.
.
Language=Russian
The service is not responding to the control function.
.
Language=Spanish
The service is not responding to the control function.
.
Language=Turkish
The service is not responding to the control function.
.
Language=Chinese
服务没有响应控制功能。
.
Language=Taiwanese
服務沒有回應控制功能。
.

MessageId=2187
Severity=Success
Facility=System
SymbolicName=NERR_ServiceCtlBusy
Language=English
The service control is busy.
.
Language=Polish
Sterowanie usługą jest zajęte.
.
Language=Romanian
The service control is busy.
.
Language=Russian
The service control is busy.
.
Language=Spanish
The service control is busy.
.
Language=Turkish
The service control is busy.
.
Language=Chinese
服务控制正忙。
.
Language=Taiwanese
服務控制忙碌中。
.

MessageId=2188
Severity=Success
Facility=System
SymbolicName=NERR_BadServiceProgName
Language=English
The configuration file contains an invalid service program name.
.
Language=Polish
Plik konfiguracyjny zawiera nieprawidłową nazwę programu usługi.
.
Language=Romanian
The configuration file contains an invalid service program name.
.
Language=Russian
The configuration file contains an invalid service program name.
.
Language=Spanish
The configuration file contains an invalid service program name.
.
Language=Turkish
The configuration file contains an invalid service program name.
.
Language=Chinese
配置文件包含无效的服务程序名。
.
Language=Taiwanese
組態檔包含無效的服務程式名稱。
.

MessageId=2189
Severity=Success
Facility=System
SymbolicName=NERR_ServiceNotCtrl
Language=English
The service could not be controlled in its present state.
.
Language=Polish
Nie można sterować usługą w jej obecnym stanie.
.
Language=Romanian
The service could not be controlled in its present state.
.
Language=Russian
The service could not be controlled in its present state.
.
Language=Spanish
The service could not be controlled in its present state.
.
Language=Turkish
The service could not be controlled in its present state.
.
Language=Chinese
无法在当前状态控制该服务。
.
Language=Taiwanese
無法在目前狀態下控制這個服務。
.

MessageId=2190
Severity=Success
Facility=System
SymbolicName=NERR_ServiceKillProc
Language=English
The service ended abnormally.
.
Language=Polish
Usługa zakończyła działanie w niestandardowy sposób.
.
Language=Romanian
The service ended abnormally.
.
Language=Russian
The service ended abnormally.
.
Language=Spanish
The service ended abnormally.
.
Language=Turkish
The service ended abnormally.
.
Language=Chinese
服务异常终止。
.
Language=Taiwanese
服務異常結束。
.

MessageId=2191
Severity=Success
Facility=System
SymbolicName=NERR_ServiceCtlNotValid
Language=English
The requested pause, continue, or stop is not valid for this service.
.
Language=Polish
Żądane wstrzymanie, kontynuowanie lub zatrzymanie nie jest prawidłowe dla tej usługi.
.
Language=Romanian
The requested pause, continue, or stop is not valid for this service.
.
Language=Russian
The requested pause, continue, or stop is not valid for this service.
.
Language=Spanish
The requested pause, continue, or stop is not valid for this service.
.
Language=Turkish
The requested pause, continue, or stop is not valid for this service.
.
Language=Chinese
请求的暂停、继续或停止对该服务无效。
.
Language=Taiwanese
要求的暫停、繼續或停止對這個服務無效。
.

MessageId=2192
Severity=Success
Facility=System
SymbolicName=NERR_NotInDispatchTbl
Language=English
The service control dispatcher could not find the service name in the dispatch table.
.
Language=Polish
Dyspozytor sterowania usługą nie może odnaleźć nazwy usługi w tabeli dyspozycji.
.
Language=Romanian
The service control dispatcher could not find the service name in the dispatch table.
.
Language=Russian
The service control dispatcher could not find the service name in the dispatch table.
.
Language=Spanish
The service control dispatcher could not find the service name in the dispatch table.
.
Language=Turkish
The service control dispatcher could not find the service name in the dispatch table.
.
Language=Chinese
服务控制调度程序在调度表中找不到服务名。
.
Language=Taiwanese
服務控制發送程式在發送資料表中找不到服務名稱。
.

MessageId=2193
Severity=Success
Facility=System
SymbolicName=NERR_BadControlRecv
Language=English
The service control dispatcher pipe read failed.
.
Language=Polish
Odczytanie potoku dyspozytora sterowania usługą nie powiodło się.
.
Language=Romanian
The service control dispatcher pipe read failed.
.
Language=Russian
The service control dispatcher pipe read failed.
.
Language=Spanish
The service control dispatcher pipe read failed.
.
Language=Turkish
The service control dispatcher pipe read failed.
.
Language=Chinese
服务控制调度程序管道读取失败。
.
Language=Taiwanese
服務控制發送程式管線讀取失敗。
.

MessageId=2194
Severity=Success
Facility=System
SymbolicName=NERR_ServiceNotStarting
Language=English
A thread for the new service could not be created.
.
Language=Polish
Nie można utworzyć wątku dla nowej usługi.
.
Language=Romanian
A thread for the new service could not be created.
.
Language=Russian
A thread for the new service could not be created.
.
Language=Spanish
A thread for the new service could not be created.
.
Language=Turkish
A thread for the new service could not be created.
.
Language=Chinese
无法为新服务创建线程。
.
Language=Taiwanese
無法為新服務建立執行緒。
.

MessageId=2200
Severity=Success
Facility=System
SymbolicName=NERR_AlreadyLoggedOn
Language=English
This workstation is already logged on to the local-area network.
.
Language=Polish
Ta stacja robocza jest już zalogowana w sieci lokalnej.
.
Language=Romanian
This workstation is already logged on to the local-area network.
.
Language=Russian
This workstation is already logged on to the local-area network.
.
Language=Spanish
This workstation is already logged on to the local-area network.
.
Language=Turkish
This workstation is already logged on to the local-area network.
.
Language=Chinese
此工作站已登录到局域网。
.
Language=Taiwanese
這個工作站已經登入區域網路。
.

MessageId=2201
Severity=Success
Facility=System
SymbolicName=NERR_NotLoggedOn
Language=English
The workstation is not logged on to the local-area network.
.
Language=Polish
Ta stacja robocza nie jest zalogowana w sieci lokalnej.
.
Language=Romanian
The workstation is not logged on to the local-area network.
.
Language=Russian
The workstation is not logged on to the local-area network.
.
Language=Spanish
The workstation is not logged on to the local-area network.
.
Language=Turkish
The workstation is not logged on to the local-area network.
.
Language=Chinese
工作站尚未登录到局域网。
.
Language=Taiwanese
工作站尚未登入區域網路。
.

MessageId=2202
Severity=Success
Facility=System
SymbolicName=NERR_BadUsername
Language=English
The user name or group name parameter is invalid.
.
Language=Polish
Parametr nazwy użytkownika lub nazwy grupy jest nieprawidłowy.
.
Language=Romanian
The user name or group name parameter is invalid.
.
Language=Russian
The user name or group name parameter is invalid.
.
Language=Spanish
The user name or group name parameter is invalid.
.
Language=Turkish
The user name or group name parameter is invalid.
.
Language=Chinese
用户名或组名参数无效。
.
Language=Taiwanese
使用者名稱或群組名稱參數無效。
.

MessageId=2203
Severity=Success
Facility=System
SymbolicName=NERR_BadPassword
Language=English
The password parameter is invalid.
.
Language=Polish
Parametr hasła jest nieprawidłowy.
.
Language=Romanian
The password parameter is invalid.
.
Language=Russian
The password parameter is invalid.
.
Language=Spanish
The password parameter is invalid.
.
Language=Turkish
The password parameter is invalid.
.
Language=Chinese
密码参数无效。
.
Language=Taiwanese
密碼參數無效。
.

MessageId=2204
Severity=Success
Facility=System
SymbolicName=NERR_UnableToAddName_W
Language=English
The logon processor did not add the message alias.
.
Language=Polish
Procesor logowania nie dodał aliasu komunikatu.
.
Language=Romanian
The logon processor did not add the message alias.
.
Language=Russian
The logon processor did not add the message alias.
.
Language=Spanish
The logon processor did not add the message alias.
.
Language=Turkish
The logon processor did not add the message alias.
.
Language=Chinese
登录处理器未添加消息别名。
.
Language=Taiwanese
登入處理器未新增訊息別名。
.

MessageId=2205
Severity=Success
Facility=System
SymbolicName=NERR_UnableToAddName_F
Language=English
The logon processor did not add the message alias.
.
Language=Polish
Procesor logowania nie dodał aliasu komunikatu.
.
Language=Romanian
The logon processor did not add the message alias.
.
Language=Russian
The logon processor did not add the message alias.
.
Language=Spanish
The logon processor did not add the message alias.
.
Language=Turkish
The logon processor did not add the message alias.
.
Language=Chinese
登录处理器未添加消息别名。
.
Language=Taiwanese
登入處理器未新增訊息別名。
.

MessageId=2206
Severity=Success
Facility=System
SymbolicName=NERR_UnableToDelName_W
Language=English
The logoff processor did not delete the message alias.
.
Language=Polish
Procesor wylogowania nie usunął aliasu komunikatu.
.
Language=Romanian
The logoff processor did not delete the message alias.
.
Language=Russian
The logoff processor did not delete the message alias.
.
Language=Spanish
The logoff processor did not delete the message alias.
.
Language=Turkish
The logoff processor did not delete the message alias.
.
Language=Chinese
注销处理器未删除消息别名。
.
Language=Taiwanese
登出處理器未刪除訊息別名。
.

MessageId=2207
Severity=Success
Facility=System
SymbolicName=NERR_UnableToDelName_F
Language=English
The logoff processor did not delete the message alias.
.
Language=Polish
Procesor wylogowania nie usunął aliasu komunikatu.
.
Language=Romanian
The logoff processor did not delete the message alias.
.
Language=Russian
The logoff processor did not delete the message alias.
.
Language=Spanish
The logoff processor did not delete the message alias.
.
Language=Turkish
The logoff processor did not delete the message alias.
.
Language=Chinese
注销处理器未删除消息别名。
.
Language=Taiwanese
登出處理器未刪除訊息別名。
.

MessageId=2209
Severity=Success
Facility=System
SymbolicName=NERR_LogonsPaused
Language=English
Network logons are paused.
.
Language=Polish
Operacje logowania w sieci zostały wstrzymane.
.
Language=Romanian
Network logons are paused.
.
Language=Russian
Network logons are paused.
.
Language=Spanish
Network logons are paused.
.
Language=Turkish
Network logons are paused.
.
Language=Chinese
网络登录已暂停。
.
Language=Taiwanese
網路登入已暫停。
.

MessageId=2210
Severity=Success
Facility=System
SymbolicName=NERR_LogonServerConflict
Language=English
A centralized logon-server conflict occurred.
.
Language=Polish
Wystąpił scentralizowany konflikt logowanie-serwer.
.
Language=Romanian
A centralized logon-server conflict occurred.
.
Language=Russian
A centralized logon-server conflict occurred.
.
Language=Spanish
A centralized logon-server conflict occurred.
.
Language=Turkish
A centralized logon-server conflict occurred.
.
Language=Chinese
发生集中式登录服务器冲突。
.
Language=Taiwanese
發生集中式登入伺服器衝突。
.

MessageId=2211
Severity=Success
Facility=System
SymbolicName=NERR_LogonNoUserPath
Language=English
The server is configured without a valid user path.
.
Language=Polish
Serwer został skonfigurowany bez prawidłowej ścieżki użytkownika.
.
Language=Romanian
The server is configured without a valid user path.
.
Language=Russian
The server is configured without a valid user path.
.
Language=Spanish
The server is configured without a valid user path.
.
Language=Turkish
The server is configured without a valid user path.
.
Language=Chinese
服务器配置中没有有效的用户路径。
.
Language=Taiwanese
伺服器設定中沒有有效的使用者路徑。
.

MessageId=2212
Severity=Success
Facility=System
SymbolicName=NERR_LogonScriptError
Language=English
An error occurred while loading or running the logon script.
.
Language=Polish
Podczas ładowania lub uruchamiania skryptu logowania wystąpił błąd.
.
Language=Romanian
An error occurred while loading or running the logon script.
.
Language=Russian
An error occurred while loading or running the logon script.
.
Language=Spanish
An error occurred while loading or running the logon script.
.
Language=Turkish
An error occurred while loading or running the logon script.
.
Language=Chinese
加载或运行登录脚本时出错。
.
Language=Taiwanese
載入或執行登入指令碼時發生錯誤。
.

MessageId=2214
Severity=Success
Facility=System
SymbolicName=NERR_StandaloneLogon
Language=English
The logon server was not specified.  Your computer will be logged on as STANDALONE.
.
Language=Polish
Nie określono serwera logowania. Komputer zostanie zalogowany jako STANDALONE.
.
Language=Romanian
The logon server was not specified.  Your computer will be logged on as STANDALONE.
.
Language=Russian
The logon server was not specified.  Your computer will be logged on as STANDALONE.
.
Language=Spanish
The logon server was not specified.  Your computer will be logged on as STANDALONE.
.
Language=Turkish
The logon server was not specified.  Your computer will be logged on as STANDALONE.
.
Language=Chinese
未指定登录服务器。您的计算机将以 STANDALONE 身份登录。
.
Language=Taiwanese
未指定登入伺服器。您的電腦將會以 STANDALONE 身分登入。
.

MessageId=2215
Severity=Success
Facility=System
SymbolicName=NERR_LogonServerNotFound
Language=English
The logon server could not be found.
.
Language=Polish
Nie można odnaleźć serwera logowania.
.
Language=Romanian
The logon server could not be found.
.
Language=Russian
The logon server could not be found.
.
Language=Spanish
The logon server could not be found.
.
Language=Turkish
The logon server could not be found.
.
Language=Chinese
找不到登录服务器。
.
Language=Taiwanese
找不到登入伺服器。
.

MessageId=2216
Severity=Success
Facility=System
SymbolicName=NERR_LogonDomainExists
Language=English
There is already a logon domain for this computer.
.
Language=Polish
Dla tego komputera istnieje już domena logowania.
.
Language=Romanian
There is already a logon domain for this computer.
.
Language=Russian
There is already a logon domain for this computer.
.
Language=Spanish
There is already a logon domain for this computer.
.
Language=Turkish
There is already a logon domain for this computer.
.
Language=Chinese
此计算机已有一个登录域。
.
Language=Taiwanese
這部電腦已經有一個登入網域。
.

MessageId=2217
Severity=Success
Facility=System
SymbolicName=NERR_NonValidatedLogon
Language=English
The logon server could not validate the logon.
.
Language=Polish
Serwer logowania nie może sprawdzić poprawności logowania.
.
Language=Romanian
The logon server could not validate the logon.
.
Language=Russian
The logon server could not validate the logon.
.
Language=Spanish
The logon server could not validate the logon.
.
Language=Turkish
The logon server could not validate the logon.
.
Language=Chinese
登录服务器无法验证登录。
.
Language=Taiwanese
登入伺服器無法驗證登入。
.

MessageId=2219
Severity=Success
Facility=System
SymbolicName=NERR_ACFNotFound
Language=English
The security database could not be found.
.
Language=Polish
Nie można odnaleźć bazy danych zabezpieczeń.
.
Language=Romanian
The security database could not be found.
.
Language=Russian
The security database could not be found.
.
Language=Spanish
The security database could not be found.
.
Language=Turkish
The security database could not be found.
.
Language=Chinese
找不到安全数据库。
.
Language=Taiwanese
找不到安全性資料庫。
.

MessageId=2220
Severity=Success
Facility=System
SymbolicName=NERR_GroupNotFound
Language=English
The group name could not be found.
.
Language=Polish
Nie można odnaleźć nazwy grupy.
.
Language=Romanian
The group name could not be found.
.
Language=Russian
The group name could not be found.
.
Language=Spanish
The group name could not be found.
.
Language=Turkish
The group name could not be found.
.
Language=Chinese
找不到组名。
.
Language=Taiwanese
找不到群組名稱。
.

MessageId=2221
Severity=Success
Facility=System
SymbolicName=NERR_UserNotFound
Language=English
The user name could not be found.
.
Language=Polish
Nie można odnaleźć nazwy użytkownika.
.
Language=Romanian
The user name could not be found.
.
Language=Russian
Не найдено имя пользователя.
.
Language=Spanish
The user name could not be found.
.
Language=Turkish
The user name could not be found.
.
Language=Chinese
找不到用户名。
.
Language=Taiwanese
找不到使用者名稱。
.

MessageId=2222
Severity=Success
Facility=System
SymbolicName=NERR_ResourceNotFound
Language=English
The resource name could not be found.
.
Language=Polish
Nie można odnaleźć nazwy zasobu.
.
Language=Romanian
The resource name could not be found.
.
Language=Russian
The resource name could not be found.
.
Language=Spanish
The resource name could not be found.
.
Language=Turkish
The resource name could not be found.
.
Language=Chinese
找不到资源名。
.
Language=Taiwanese
找不到資源名稱。
.

MessageId=2223
Severity=Success
Facility=System
SymbolicName=NERR_GroupExists
Language=English
The group already exists.
.
Language=Polish
Ta grupa już istnieje.
.
Language=Romanian
The group already exists.
.
Language=Russian
Указанная группа уже существует.
.
Language=Spanish
The group already exists.
.
Language=Turkish
The group already exists.
.
Language=Chinese
组已存在。
.
Language=Taiwanese
群組已經存在。
.

MessageId=2224
Severity=Success
Facility=System
SymbolicName=NERR_UserExists
Language=English
The account already exists.
.
Language=Polish
To konto już istnieje.
.
Language=Romanian
The account already exists.
.
Language=Russian
Учётная запись уже существует.
.
Language=Spanish
The account already exists.
.
Language=Turkish
The account already exists.
.
Language=Chinese
帐户已存在。
.
Language=Taiwanese
帳戶已經存在。
.

MessageId=2225
Severity=Success
Facility=System
SymbolicName=NERR_ResourceExists
Language=English
The resource permission list already exists.
.
Language=Polish
Ta lista uprawnień do zasobów już istnieje.
.
Language=Romanian
The resource permission list already exists.
.
Language=Russian
The resource permission list already exists.
.
Language=Spanish
The resource permission list already exists.
.
Language=Turkish
The resource permission list already exists.
.
Language=Chinese
资源权限列表已存在。
.
Language=Taiwanese
資源權限清單已經存在。
.

MessageId=2226
Severity=Success
Facility=System
SymbolicName=NERR_NotPrimary
Language=English
This operation is only allowed on the primary domain controller of the domain.
.
Language=Polish
Ta operacja jest dozwolona tylko na podstawowym kontrolerze domeny dla tej domeny.
.
Language=Romanian
This operation is only allowed on the primary domain controller of the domain.
.
Language=Russian
This operation is only allowed on the primary domain controller of the domain.
.
Language=Spanish
This operation is only allowed on the primary domain controller of the domain.
.
Language=Turkish
This operation is only allowed on the primary domain controller of the domain.
.
Language=Chinese
此操作只允许在域的主域控制器上进行。
.
Language=Taiwanese
此作業只允許在網域的主網域控制站上進行。
.

MessageId=2227
Severity=Success
Facility=System
SymbolicName=NERR_ACFNotLoaded
Language=English
The security database has not been started.
.
Language=Polish
Nie uruchomiono bazy danych zabezpieczeń.
.
Language=Romanian
The security database has not been started.
.
Language=Russian
The security database has not been started.
.
Language=Spanish
The security database has not been started.
.
Language=Turkish
The security database has not been started.
.
Language=Chinese
安全数据库尚未启动。
.
Language=Taiwanese
安全性資料庫尚未啟動。
.

MessageId=2228
Severity=Success
Facility=System
SymbolicName=NERR_ACFNoRoom
Language=English
There are too many names in the user accounts database.
.
Language=Polish
W bazie danych kont użytkowników jest zbyt wiele nazw.
.
Language=Romanian
There are too many names in the user accounts database.
.
Language=Russian
There are too many names in the user accounts database.
.
Language=Spanish
There are too many names in the user accounts database.
.
Language=Turkish
There are too many names in the user accounts database.
.
Language=Chinese
用户帐户数据库中的名称太多。
.
Language=Taiwanese
使用者帳戶資料庫中的名稱過多。
.

MessageId=2229
Severity=Success
Facility=System
SymbolicName=NERR_ACFFileIOFail
Language=English
A disk I/O failure occurred.
.
Language=Polish
Dyskowa operacja We/Wy nie powiodła się.
.
Language=Romanian
A disk I/O failure occurred.
.
Language=Russian
A disk I/O failure occurred.
.
Language=Spanish
A disk I/O failure occurred.
.
Language=Turkish
A disk I/O failure occurred.
.
Language=Chinese
发生磁盘 I/O 失败。
.
Language=Taiwanese
發生磁碟 I/O 失敗。
.

MessageId=2230
Severity=Success
Facility=System
SymbolicName=NERR_ACFTooManyLists
Language=English
The limit of 64 entries per resource was exceeded.
.
Language=Polish
Przekroczono limit 64 wpisów na zasób.
.
Language=Romanian
The limit of 64 entries per resource was exceeded.
.
Language=Russian
The limit of 64 entries per resource was exceeded.
.
Language=Spanish
The limit of 64 entries per resource was exceeded.
.
Language=Turkish
The limit of 64 entries per resource was exceeded.
.
Language=Chinese
超出了每个资源 64 个条目的限制。
.
Language=Taiwanese
已超出每個資源 64 個項目的限制。
.

MessageId=2231
Severity=Success
Facility=System
SymbolicName=NERR_UserLogon
Language=English
Deleting a user with a session is not allowed.
.
Language=Polish
Usunięcie użytkownika korzystającego z sesji nie jest dozwolone.
.
Language=Romanian
Deleting a user with a session is not allowed.
.
Language=Russian
Deleting a user with a session is not allowed.
.
Language=Spanish
Deleting a user with a session is not allowed.
.
Language=Turkish
Deleting a user with a session is not allowed.
.
Language=Chinese
不允许删除具有会话的用户。
.
Language=Taiwanese
不允許刪除具有工作階段的使用者。
.

MessageId=2232
Severity=Success
Facility=System
SymbolicName=NERR_ACFNoParent
Language=English
The parent directory could not be located.
.
Language=Polish
Nie można odnaleźć katalogu nadrzędnego.
.
Language=Romanian
The parent directory could not be located.
.
Language=Russian
The parent directory could not be located.
.
Language=Spanish
The parent directory could not be located.
.
Language=Turkish
The parent directory could not be located.
.
Language=Chinese
无法定位父目录。
.
Language=Taiwanese
找不到上層目錄。
.

MessageId=2233
Severity=Success
Facility=System
SymbolicName=NERR_CanNotGrowSegment
Language=English
Unable to add to the security database session cache segment.
.
Language=Polish
Nie można zwiększyć segmentu buforu sesji bazy danych zabezpieczeń.
.
Language=Romanian
Unable to add to the security database session cache segment.
.
Language=Russian
Unable to add to the security database session cache segment.
.
Language=Spanish
Unable to add to the security database session cache segment.
.
Language=Turkish
Unable to add to the security database session cache segment.
.
Language=Chinese
无法添加到安全数据库会话缓存段。
.
Language=Taiwanese
無法新增至安全性資料庫工作階段快取區段。
.

MessageId=2234
Severity=Success
Facility=System
SymbolicName=NERR_SpeGroupOp
Language=English
This operation is not allowed on this special group.
.
Language=Polish
Ta operacja nie jest dozwolona na tej grupie specjalnej.
.
Language=Romanian
This operation is not allowed on this special group.
.
Language=Russian
This operation is not allowed on this special group.
.
Language=Spanish
This operation is not allowed on this special group.
.
Language=Turkish
This operation is not allowed on this special group.
.
Language=Chinese
不允许对此特殊组执行此操作。
.
Language=Taiwanese
不允許對此特殊群組執行此作業。
.

MessageId=2235
Severity=Success
Facility=System
SymbolicName=NERR_NotInCache
Language=English
This user is not cached in user accounts database session cache.
.
Language=Polish
Ten użytkownik nie jest buforowany w buforze sesji bazy danych kont użytkowników.
.
Language=Romanian
This user is not cached in user accounts database session cache.
.
Language=Russian
This user is not cached in user accounts database session cache.
.
Language=Spanish
This user is not cached in user accounts database session cache.
.
Language=Turkish
This user is not cached in user accounts database session cache.
.
Language=Chinese
此用户未缓存在用户帐户数据库会话缓存中。
.
Language=Taiwanese
此使用者未快取於使用者帳戶資料庫工作階段快取中。
.

MessageId=2236
Severity=Success
Facility=System
SymbolicName=NERR_UserInGroup
Language=English
The user already belongs to this group.
.
Language=Polish
Użytkownik należy już do tej grupy.
.
Language=Romanian
The user already belongs to this group.
.
Language=Russian
The user already belongs to this group.
.
Language=Spanish
The user already belongs to this group.
.
Language=Turkish
The user already belongs to this group.
.
Language=Chinese
用户已属于此组。
.
Language=Taiwanese
使用者已經屬於這個群組。
.

MessageId=2237
Severity=Success
Facility=System
SymbolicName=NERR_UserNotInGroup
Language=English
The user does not belong to this group.
.
Language=Polish
Użytkownik nie należy do tej grupy.
.
Language=Romanian
The user does not belong to this group.
.
Language=Russian
The user does not belong to this group.
.
Language=Spanish
The user does not belong to this group.
.
Language=Turkish
The user does not belong to this group.
.
Language=Chinese
用户不属于此组。
.
Language=Taiwanese
使用者不屬於這個群組。
.

MessageId=2238
Severity=Success
Facility=System
SymbolicName=NERR_AccountUndefined
Language=English
This user account is undefined.
.
Language=Polish
To konto użytkownika nie jest określone.
.
Language=Romanian
This user account is undefined.
.
Language=Russian
This user account is undefined.
.
Language=Spanish
This user account is undefined.
.
Language=Turkish
This user account is undefined.
.
Language=Chinese
此用户帐户未定义。
.
Language=Taiwanese
未定義此使用者帳戶。
.

MessageId=2239
Severity=Success
Facility=System
SymbolicName=NERR_AccountExpired
Language=English
This user account has expired.
.
Language=Polish
Wygasła ważność tego konta użytkownika.
.
Language=Romanian
This user account has expired.
.
Language=Russian
This user account has expired.
.
Language=Spanish
This user account has expired.
.
Language=Turkish
This user account has expired.
.
Language=Chinese
此用户帐户已过期。
.
Language=Taiwanese
此使用者帳戶已過期。
.

MessageId=2240
Severity=Success
Facility=System
SymbolicName=NERR_InvalidWorkstation
Language=English
The user is not allowed to log on from this workstation.
.
Language=Polish
Użytkownik nie ma prawa logować się z tej stacji roboczej.
.
Language=Romanian
The user is not allowed to log on from this workstation.
.
Language=Russian
The user is not allowed to log on from this workstation.
.
Language=Spanish
The user is not allowed to log on from this workstation.
.
Language=Turkish
The user is not allowed to log on from this workstation.
.
Language=Chinese
不允许用户从此工作站登录。
.
Language=Taiwanese
不允許使用者從這個工作站登入。
.

MessageId=2241
Severity=Success
Facility=System
SymbolicName=NERR_InvalidLogonHours
Language=English
The user is not allowed to log on at this time.
.
Language=Polish
Użytkownik nie ma prawa logować się o tej porze.
.
Language=Romanian
The user is not allowed to log on at this time.
.
Language=Russian
The user is not allowed to log on at this time.
.
Language=Spanish
The user is not allowed to log on at this time.
.
Language=Turkish
The user is not allowed to log on at this time.
.
Language=Chinese
不允许用户此时登录。
.
Language=Taiwanese
不允許使用者此時登入。
.

MessageId=2242
Severity=Success
Facility=System
SymbolicName=NERR_PasswordExpired
Language=English
The password of this user has expired.
.
Language=Polish
Wygasła ważność hasła tego użytkownika.
.
Language=Romanian
The password of this user has expired.
.
Language=Russian
The password of this user has expired.
.
Language=Spanish
The password of this user has expired.
.
Language=Turkish
The password of this user has expired.
.
Language=Chinese
此用户的密码已过期。
.
Language=Taiwanese
此使用者的密碼已經過期。
.

MessageId=2243
Severity=Success
Facility=System
SymbolicName=NERR_PasswordCantChange
Language=English
The password of this user cannot change.
.
Language=Polish
Hasło tego użytkownika nie może ulec zmianie.
.
Language=Romanian
The password of this user cannot change.
.
Language=Russian
The password of this user cannot change.
.
Language=Spanish
The password of this user cannot change.
.
Language=Turkish
The password of this user cannot change.
.
Language=Chinese
此用户的密码无法更改。
.
Language=Taiwanese
無法變更此使用者的密碼。
.

MessageId=2244
Severity=Success
Facility=System
SymbolicName=NERR_PasswordHistConflict
Language=English
This password cannot be used now.
.
Language=Polish
Tego hasła nie można obecnie użyć.
.
Language=Romanian
This password cannot be used now.
.
Language=Russian
This password cannot be used now.
.
Language=Spanish
This password cannot be used now.
.
Language=Turkish
This password cannot be used now.
.
Language=Chinese
现在无法使用此密码。
.
Language=Taiwanese
現在無法使用這個密碼。
.

MessageId=2245
Severity=Success
Facility=System
SymbolicName=NERR_PasswordTooShort
Language=English
The password does not meet the password policy requirements. Check the minimum password length, password complexity and password history requirements.
.
Language=Polish
Hasło nie odpowiada wymaganiom zasad haseł. Sprawdź minimalną długość hasła, jego złożoność i wymagania historii hasła.
.
Language=Romanian
The password does not meet the password policy requirements. Check the minimum password length, password complexity and password history requirements.
.
Language=Russian
The password does not meet the password policy requirements. Check the minimum password length, password complexity and password history requirements.
.
Language=Spanish
The password does not meet the password policy requirements. Check the minimum password length, password complexity and password history requirements.
.
Language=Turkish
The password does not meet the password policy requirements. Check the minimum password length, password complexity and password history requirements.
.
Language=Chinese
密码不符合密码策略要求。请检查最小密码长度、密码复杂性和密码历史记录要求。
.
Language=Taiwanese
密碼不符合密碼原則的需求。請檢查最小密碼長度、密碼複雜性以及密碼歷程記錄需求。
.

MessageId=2246
Severity=Success
Facility=System
SymbolicName=NERR_PasswordTooRecent
Language=English
The password of this user is too recent to change.
.
Language=Polish
Hasło tego użytkownika jest zbyt nowe, aby można było je zmienić.
.
Language=Romanian
The password of this user is too recent to change.
.
Language=Russian
The password of this user is too recent to change.
.
Language=Spanish
The password of this user is too recent to change.
.
Language=Turkish
The password of this user is too recent to change.
.
Language=Chinese
此用户的密码最近刚更改过，无法更改。
.
Language=Taiwanese
此使用者的密碼最近才變更過，無法變更。
.

MessageId=2247
Severity=Success
Facility=System
SymbolicName=NERR_InvalidDatabase
Language=English
The security database is corrupted.
.
Language=Polish
Plik bazy danych zabezpieczeń jest uszkodzony.
.
Language=Romanian
The security database is corrupted.
.
Language=Russian
The security database is corrupted.
.
Language=Spanish
The security database is corrupted.
.
Language=Turkish
The security database is corrupted.
.
Language=Chinese
安全数据库已损坏。
.
Language=Taiwanese
安全性資料庫已損毀。
.

MessageId=2248
Severity=Success
Facility=System
SymbolicName=NERR_DatabaseUpToDate
Language=English
No updates are necessary to this replicant network/local security database.
.
Language=Polish
Dla tej zreplikowanej sieciowej lub lokalnej bazy danych zabezpieczeń nie są potrzebne żadne aktualizacje.
.
Language=Romanian
No updates are necessary to this replicant network/local security database.
.
Language=Russian
No updates are necessary to this replicant network/local security database.
.
Language=Spanish
No updates are necessary to this replicant network/local security database.
.
Language=Turkish
No updates are necessary to this replicant network/local security database.
.
Language=Chinese
无需更新此复制网络/本地安全数据库。
.
Language=Taiwanese
不需要更新此複寫的網路/本機安全性資料庫。
.

MessageId=2249
Severity=Success
Facility=System
SymbolicName=NERR_SyncRequired
Language=English
This replicant database is outdated; synchronization is required.
.
Language=Polish
Ta zreplikowana baza danych jest nieaktualna; wymagana jest synchronizacja.
.
Language=Romanian
This replicant database is outdated; synchronization is required.
.
Language=Russian
This replicant database is outdated; synchronization is required.
.
Language=Spanish
This replicant database is outdated; synchronization is required.
.
Language=Turkish
This replicant database is outdated; synchronization is required.
.
Language=Chinese
此复制数据库已过期；需要同步。
.
Language=Taiwanese
此複寫的資料庫已過時；需要進行同步處理。
.

MessageId=2250
Severity=Success
Facility=System
SymbolicName=NERR_UseNotFound
Language=English
The network connection could not be found.
.
Language=Polish
Nie można odnaleźć połączenia sieciowego.
.
Language=Romanian
The network connection could not be found.
.
Language=Russian
The network connection could not be found.
.
Language=Spanish
The network connection could not be found.
.
Language=Turkish
The network connection could not be found.
.
Language=Chinese
找不到网络连接。
.
Language=Taiwanese
找不到網路連線。
.

MessageId=2251
Severity=Success
Facility=System
SymbolicName=NERR_BadAsgType
Language=English
This asg_type is invalid.
.
Language=Polish
Ten typ asg_type jest nieprawidłowy.
.
Language=Romanian
This asg_type is invalid.
.
Language=Russian
This asg_type is invalid.
.
Language=Spanish
This asg_type is invalid.
.
Language=Turkish
This asg_type is invalid.
.
Language=Chinese
此 asg_type 无效。
.
Language=Taiwanese
此 asg_type 無效。
.

MessageId=2252
Severity=Success
Facility=System
SymbolicName=NERR_DeviceIsShared
Language=English
This device is currently being shared.
.
Language=Polish
To urządzenie jest właśnie udostępniane.
.
Language=Romanian
This device is currently being shared.
.
Language=Russian
This device is currently being shared.
.
Language=Spanish
This device is currently being shared.
.
Language=Turkish
This device is currently being shared.
.
Language=Chinese
此设备当前正在共享。
.
Language=Taiwanese
目前正在共用此裝置。
.

MessageId=2253
Severity=Success
Facility=System
Language=English
The user name may not be same as computer name.
.
Language=Polish
The user name may not be same as computer name.
.
Language=Romanian
The user name may not be same as computer name.
.
Language=Russian
The user name may not be same as computer name.
.
Language=Spanish
The user name may not be same as computer name.
.
Language=Turkish
The user name may not be same as computer name.
.
Language=Chinese
The user name may not be same as computer name.
.
Language=Taiwanese
The user name may not be same as computer name.
.

MessageId=2270
Severity=Success
Facility=System
SymbolicName=NERR_NoComputerName
Language=English
The computer name could not be added as a message alias.  The name may already exist on the network.
.
Language=Polish
Nie można dodać nazwy komputera jako aliasu wiadomości. Być może ta nazwa istnieje już w sieci.
.
Language=Romanian
The computer name could not be added as a message alias.  The name may already exist on the network.
.
Language=Russian
The computer name could not be added as a message alias.  The name may already exist on the network.
.
Language=Spanish
The computer name could not be added as a message alias.  The name may already exist on the network.
.
Language=Turkish
The computer name could not be added as a message alias.  The name may already exist on the network.
.
Language=Chinese
无法将计算机名添加为消息别名。该名称可能已在网络上存在。
.
Language=Taiwanese
無法將電腦名稱新增為訊息別名。該名稱可能已經存在於網路上。
.

MessageId=2271
Severity=Success
Facility=System
SymbolicName=NERR_MsgAlreadyStarted
Language=English
The Messenger service is already started.
.
Language=Polish
Usługa Posłaniec jest już uruchomiona.
.
Language=Romanian
The Messenger service is already started.
.
Language=Russian
The Messenger service is already started.
.
Language=Spanish
The Messenger service is already started.
.
Language=Turkish
The Messenger service is already started.
.
Language=Chinese
信使服务已经启动。
.
Language=Taiwanese
信差服務已經啟動。
.

MessageId=2272
Severity=Success
Facility=System
SymbolicName=NERR_MsgInitFailed
Language=English
The Messenger service failed to start.
.
Language=Polish
Uruchomienie usługi Posłaniec nie powiodło się.
.
Language=Romanian
The Messenger service failed to start.
.
Language=Russian
The Messenger service failed to start.
.
Language=Spanish
The Messenger service failed to start.
.
Language=Turkish
The Messenger service failed to start.
.
Language=Chinese
信使服务未能启动。
.
Language=Taiwanese
信差服務無法啟動。
.

MessageId=2273
Severity=Success
Facility=System
SymbolicName=NERR_NameNotFound
Language=English
The message alias could not be found on the network.
.
Language=Polish
Nie można odnaleźć aliasu komunikatu w sieci lokalnej.
.
Language=Romanian
The message alias could not be found on the network.
.
Language=Russian
The message alias could not be found on the network.
.
Language=Spanish
The message alias could not be found on the network.
.
Language=Turkish
The message alias could not be found on the network.
.
Language=Chinese
在网络上找不到消息别名。
.
Language=Taiwanese
在網路上找不到訊息別名。
.

MessageId=2274
Severity=Success
Facility=System
SymbolicName=NERR_AlreadyForwarded
Language=English
This message alias has already been forwarded.
.
Language=Polish
Ten alias komunikatu został już przesłany dalej.
.
Language=Romanian
This message alias has already been forwarded.
.
Language=Russian
This message alias has already been forwarded.
.
Language=Spanish
This message alias has already been forwarded.
.
Language=Turkish
This message alias has already been forwarded.
.
Language=Chinese
此消息别名已被转发。
.
Language=Taiwanese
已經轉寄此訊息別名。
.

MessageId=2275
Severity=Success
Facility=System
SymbolicName=NERR_AddForwarded
Language=English
This message alias has been added but is still forwarded.
.
Language=Polish
Ten alias komunikatu został dodany, ale jest nadal przesyłany dalej.
.
Language=Romanian
This message alias has been added but is still forwarded.
.
Language=Russian
This message alias has been added but is still forwarded.
.
Language=Spanish
This message alias has been added but is still forwarded.
.
Language=Turkish
This message alias has been added but is still forwarded.
.
Language=Chinese
此消息别名已添加，但仍处于转发状态。
.
Language=Taiwanese
已新增此訊息別名，但仍處於轉寄狀態。
.

MessageId=2276
Severity=Success
Facility=System
SymbolicName=NERR_AlreadyExists
Language=English
This message alias already exists locally.
.
Language=Polish
Ten alias komunikatu już istnieje lokalnie.
.
Language=Romanian
This message alias already exists locally.
.
Language=Russian
This message alias already exists locally.
.
Language=Spanish
This message alias already exists locally.
.
Language=Turkish
This message alias already exists locally.
.
Language=Chinese
此消息别名已在本地存在。
.
Language=Taiwanese
此訊息別名已經存在於本機。
.

MessageId=2277
Severity=Success
Facility=System
SymbolicName=NERR_TooManyNames
Language=English
The maximum number of added message aliases has been exceeded.
.
Language=Polish
Przekroczono maksymalną liczbę dodanych aliasów komunikatów.
.
Language=Romanian
The maximum number of added message aliases has been exceeded.
.
Language=Russian
The maximum number of added message aliases has been exceeded.
.
Language=Spanish
The maximum number of added message aliases has been exceeded.
.
Language=Turkish
The maximum number of added message aliases has been exceeded.
.
Language=Chinese
已超出可添加消息别名的最大数量。
.
Language=Taiwanese
已超出可新增訊息別名的上限。
.

MessageId=2278
Severity=Success
Facility=System
SymbolicName=NERR_DelComputerName
Language=English
The computer name could not be deleted.
.
Language=Polish
Nie można usunąć nazwy komputera.
.
Language=Romanian
The computer name could not be deleted.
.
Language=Russian
The computer name could not be deleted.
.
Language=Spanish
The computer name could not be deleted.
.
Language=Turkish
The computer name could not be deleted.
.
Language=Chinese
无法删除计算机名。
.
Language=Taiwanese
無法刪除電腦名稱。
.

MessageId=2279
Severity=Success
Facility=System
SymbolicName=NERR_LocalForward
Language=English
Messages cannot be forwarded back to the same workstation.
.
Language=Polish
Nie można przesłać komunikatów z powrotem do tej samej stacji roboczej.
.
Language=Romanian
Messages cannot be forwarded back to the same workstation.
.
Language=Russian
Messages cannot be forwarded back to the same workstation.
.
Language=Spanish
Messages cannot be forwarded back to the same workstation.
.
Language=Turkish
Messages cannot be forwarded back to the same workstation.
.
Language=Chinese
无法将消息转发回同一工作站。
.
Language=Taiwanese
無法將訊息轉寄回同一個工作站。
.

MessageId=2280
Severity=Success
Facility=System
SymbolicName=NERR_GrpMsgProcessor
Language=English
An error occurred in the domain message processor.
.
Language=Polish
Wystąpił błąd w procesorze komunikatów domeny.
.
Language=Romanian
An error occurred in the domain message processor.
.
Language=Russian
An error occurred in the domain message processor.
.
Language=Spanish
An error occurred in the domain message processor.
.
Language=Turkish
An error occurred in the domain message processor.
.
Language=Chinese
域消息处理器发生错误。
.
Language=Taiwanese
網域訊息處理器發生錯誤。
.

MessageId=2281
Severity=Success
Facility=System
SymbolicName=NERR_PausedRemote
Language=English
The message was sent, but the recipient has paused the Messenger service.
.
Language=Polish
Komunikat został wysłany, ale odbiorca wstrzymał usługę Posłaniec.
.
Language=Romanian
The message was sent, but the recipient has paused the Messenger service.
.
Language=Russian
The message was sent, but the recipient has paused the Messenger service.
.
Language=Spanish
The message was sent, but the recipient has paused the Messenger service.
.
Language=Turkish
The message was sent, but the recipient has paused the Messenger service.
.
Language=Chinese
消息已发送，但接收方已暂停信使服务。
.
Language=Taiwanese
訊息已傳送，但收件者已暫停信差服務。
.

MessageId=2282
Severity=Success
Facility=System
SymbolicName=NERR_BadReceive
Language=English
The message was sent but not received.
.
Language=Polish
Komunikat został wysłany, ale nie odebrano go.
.
Language=Romanian
The message was sent but not received.
.
Language=Russian
The message was sent but not received.
.
Language=Spanish
The message was sent but not received.
.
Language=Turkish
The message was sent but not received.
.
Language=Chinese
消息已发送，但未收到。
.
Language=Taiwanese
訊息已傳送，但未被接收。
.

MessageId=2283
Severity=Success
Facility=System
SymbolicName=NERR_NameInUse
Language=English
The message alias is currently in use. Try again later.
.
Language=Polish
Alias komunikatu jest obecnie używany. Spróbuj ponownie później.
.
Language=Romanian
The message alias is currently in use. Try again later.
.
Language=Russian
The message alias is currently in use. Try again later.
.
Language=Spanish
The message alias is currently in use. Try again later.
.
Language=Turkish
The message alias is currently in use. Try again later.
.
Language=Chinese
消息别名当前正在使用。请稍后再试。
.
Language=Taiwanese
訊息別名目前正在使用中。請稍後再試。
.

MessageId=2284
Severity=Success
Facility=System
SymbolicName=NERR_MsgNotStarted
Language=English
The Messenger service has not been started.
.
Language=Polish
Usługa Posłaniec nie została uruchomiona.
.
Language=Romanian
The Messenger service has not been started.
.
Language=Russian
The Messenger service has not been started.
.
Language=Spanish
The Messenger service has not been started.
.
Language=Turkish
The Messenger service has not been started.
.
Language=Chinese
信使服务尚未启动。
.
Language=Taiwanese
信差服務尚未啟動。
.

MessageId=2285
Severity=Success
Facility=System
SymbolicName=NERR_NotLocalName
Language=English
The name is not on the local computer.
.
Language=Polish
Nazwa nie występuje na komputerze lokalnym.
.
Language=Romanian
The name is not on the local computer.
.
Language=Russian
The name is not on the local computer.
.
Language=Spanish
The name is not on the local computer.
.
Language=Turkish
The name is not on the local computer.
.
Language=Chinese
该名称不在本地计算机上。
.
Language=Taiwanese
這個名稱不在本機電腦上。
.

MessageId=2286
Severity=Success
Facility=System
SymbolicName=NERR_NoForwardName
Language=English
The forwarded message alias could not be found on the network.
.
Language=Polish
Nie można znaleźć w sieci aliasu komunikatu przesłanego dalej.
.
Language=Romanian
The forwarded message alias could not be found on the network.
.
Language=Russian
The forwarded message alias could not be found on the network.
.
Language=Spanish
The forwarded message alias could not be found on the network.
.
Language=Turkish
The forwarded message alias could not be found on the network.
.
Language=Chinese
在网络上找不到转发的消息别名。
.
Language=Taiwanese
在網路上找不到轉寄的訊息別名。
.

MessageId=2287
Severity=Success
Facility=System
SymbolicName=NERR_RemoteFull
Language=English
The message alias table on the remote station is full.
.
Language=Polish
Tabela aliasów komunikatów na stacji zdalnej jest zapełniona.
.
Language=Romanian
The message alias table on the remote station is full.
.
Language=Russian
The message alias table on the remote station is full.
.
Language=Spanish
The message alias table on the remote station is full.
.
Language=Turkish
The message alias table on the remote station is full.
.
Language=Chinese
远程工作站上的消息别名表已满。
.
Language=Taiwanese
遠端工作站上的訊息別名表格已滿。
.

MessageId=2288
Severity=Success
Facility=System
SymbolicName=NERR_NameNotForwarded
Language=English
Messages for this alias are not currently being forwarded.
.
Language=Polish
Komunikaty dla tego aliasu nie są obecnie przesyłane dalej.
.
Language=Romanian
Messages for this alias are not currently being forwarded.
.
Language=Russian
Messages for this alias are not currently being forwarded.
.
Language=Spanish
Messages for this alias are not currently being forwarded.
.
Language=Turkish
Messages for this alias are not currently being forwarded.
.
Language=Chinese
目前没有转发此别名的消息。
.
Language=Taiwanese
目前沒有轉寄這個別名的訊息。
.

MessageId=2289
Severity=Success
Facility=System
SymbolicName=NERR_TruncatedBroadcast
Language=English
The broadcast message was truncated.
.
Language=Polish
Komunikat emisji został obcięty.
.
Language=Romanian
The broadcast message was truncated.
.
Language=Russian
The broadcast message was truncated.
.
Language=Spanish
The broadcast message was truncated.
.
Language=Turkish
The broadcast message was truncated.
.
Language=Chinese
广播消息已被截断。
.
Language=Taiwanese
廣播訊息已被截斷。
.

MessageId=2294
Severity=Success
Facility=System
SymbolicName=NERR_InvalidDevice
Language=English
This is an invalid device name.
.
Language=Polish
Ta nazwa urządzenia jest nieprawidłowa.
.
Language=Romanian
This is an invalid device name.
.
Language=Russian
This is an invalid device name.
.
Language=Spanish
This is an invalid device name.
.
Language=Turkish
This is an invalid device name.
.
Language=Chinese
这是无效的设备名称。
.
Language=Taiwanese
這是無效的裝置名稱。
.

MessageId=2295
Severity=Success
Facility=System
SymbolicName=NERR_WriteFault
Language=English
A write fault occurred.
.
Language=Polish
Wystąpił błąd zapisu.
.
Language=Romanian
A write fault occurred.
.
Language=Russian
A write fault occurred.
.
Language=Spanish
A write fault occurred.
.
Language=Turkish
A write fault occurred.
.
Language=Chinese
发生写入错误。
.
Language=Taiwanese
發生寫入錯誤。
.

MessageId=2297
Severity=Success
Facility=System
SymbolicName=NERR_DuplicateName
Language=English
A duplicate message alias exists on the network.
.
Language=Polish
W sieci lokalnej istnieje duplikat aliasu komunikatu.
.
Language=Romanian
A duplicate message alias exists on the network.
.
Language=Russian
A duplicate message alias exists on the network.
.
Language=Spanish
A duplicate message alias exists on the network.
.
Language=Turkish
A duplicate message alias exists on the network.
.
Language=Chinese
网络上存在重复的消息别名。
.
Language=Taiwanese
網路上存在重複的訊息別名。
.

MessageId=2298
Severity=Success
Facility=System
SymbolicName=NERR_DeleteLater
Language=English
This message alias will be deleted later.
.
Language=Polish
Ten alias komunikatu zostanie usunięty później.
.
Language=Romanian
This message alias will be deleted later.
.
Language=Russian
This message alias will be deleted later.
.
Language=Spanish
This message alias will be deleted later.
.
Language=Turkish
This message alias will be deleted later.
.
Language=Chinese
此消息别名将在稍后删除。
.
Language=Taiwanese
稍後將刪除此訊息別名。
.

MessageId=2299
Severity=Success
Facility=System
SymbolicName=NERR_IncompleteDel
Language=English
The message alias was not successfully deleted from all networks.
.
Language=Polish
Alias komunikatu nie został pomyślnie usunięty ze wszystkich sieci.
.
Language=Romanian
The message alias was not successfully deleted from all networks.
.
Language=Russian
The message alias was not successfully deleted from all networks.
.
Language=Spanish
The message alias was not successfully deleted from all networks.
.
Language=Turkish
The message alias was not successfully deleted from all networks.
.
Language=Chinese
未能成功地从所有网络中删除该消息别名。
.
Language=Taiwanese
無法成功從所有網路刪除此訊息別名。
.

MessageId=2300
Severity=Success
Facility=System
SymbolicName=NERR_MultipleNets
Language=English
This operation is not supported on computers with multiple networks.
.
Language=Polish
Ta operacja nie jest obsługiwana w komputerach pracujących w wielu sieciach.
.
Language=Romanian
This operation is not supported on computers with multiple networks.
.
Language=Russian
This operation is not supported on computers with multiple networks.
.
Language=Spanish
This operation is not supported on computers with multiple networks.
.
Language=Turkish
This operation is not supported on computers with multiple networks.
.
Language=Chinese
具有多个网络的计算机不支持此操作。
.
Language=Taiwanese
具有多個網路的電腦不支援此操作。
.

MessageId=2310
Severity=Success
Facility=System
SymbolicName=NERR_NetNameNotFound
Language=English
This shared resource does not exist.
.
Language=Polish
Ten zasób udostępniony nie istnieje.
.
Language=Romanian
This shared resource does not exist.
.
Language=Russian
This shared resource does not exist.
.
Language=Spanish
This shared resource does not exist.
.
Language=Turkish
This shared resource does not exist.
.
Language=Chinese
此共享资源不存在。
.
Language=Taiwanese
這個共用資源不存在。
.

MessageId=2311
Severity=Success
Facility=System
SymbolicName=NERR_DeviceNotShared
Language=English
This device is not shared.
.
Language=Polish
To urządzenie nie jest udostępnione.
.
Language=Romanian
This device is not shared.
.
Language=Russian
This device is not shared.
.
Language=Spanish
This device is not shared.
.
Language=Turkish
This device is not shared.
.
Language=Chinese
此设备未共享。
.
Language=Taiwanese
這個裝置並未共用。
.

MessageId=2312
Severity=Success
Facility=System
SymbolicName=NERR_ClientNameNotFound
Language=English
A session does not exist with that computer name.
.
Language=Polish
Nie istnieje sesja o takiej nazwie komputera.
.
Language=Romanian
A session does not exist with that computer name.
.
Language=Russian
A session does not exist with that computer name.
.
Language=Spanish
A session does not exist with that computer name.
.
Language=Turkish
A session does not exist with that computer name.
.
Language=Chinese
不存在具有该计算机名的会话。
.
Language=Taiwanese
沒有使用該電腦名稱的工作階段。
.

MessageId=2314
Severity=Success
Facility=System
SymbolicName=NERR_FileIdNotFound
Language=English
There is not an open file with that identification number.
.
Language=Polish
Nie ma otwartego pliku o takim numerze identyfikacyjnym.
.
Language=Romanian
There is not an open file with that identification number.
.
Language=Russian
There is not an open file with that identification number.
.
Language=Spanish
There is not an open file with that identification number.
.
Language=Turkish
There is not an open file with that identification number.
.
Language=Chinese
没有具有该标识号的打开文件。
.
Language=Taiwanese
沒有使用該識別碼的開啟檔案。
.

MessageId=2315
Severity=Success
Facility=System
SymbolicName=NERR_ExecFailure
Language=English
A failure occurred when executing a remote administration command.
.
Language=Polish
Podczas wykonywania polecenia administracji zdalnej wystąpił błąd.
.
Language=Romanian
A failure occurred when executing a remote administration command.
.
Language=Russian
A failure occurred when executing a remote administration command.
.
Language=Spanish
A failure occurred when executing a remote administration command.
.
Language=Turkish
A failure occurred when executing a remote administration command.
.
Language=Chinese
执行远程管理命令时发生失败。
.
Language=Taiwanese
執行遠端管理命令時發生失敗。
.

MessageId=2316
Severity=Success
Facility=System
SymbolicName=NERR_TmpFile
Language=English
A failure occurred when opening a remote temporary file.
.
Language=Polish
Podczas otwierania zdalnego pliku tymczasowego wystąpił błąd.
.
Language=Romanian
A failure occurred when opening a remote temporary file.
.
Language=Russian
A failure occurred when opening a remote temporary file.
.
Language=Spanish
A failure occurred when opening a remote temporary file.
.
Language=Turkish
A failure occurred when opening a remote temporary file.
.
Language=Chinese
打开远程临时文件时发生失败。
.
Language=Taiwanese
開啟遠端暫存檔時發生失敗。
.

MessageId=2317
Severity=Success
Facility=System
SymbolicName=NERR_TooMuchData
Language=English
The data returned from a remote administration command has been truncated to 64K.
.
Language=Polish
Dane zwrócone z polecenia administracji zdalnej zostały obcięte do 64 KB.
.
Language=Romanian
The data returned from a remote administration command has been truncated to 64K.
.
Language=Russian
The data returned from a remote administration command has been truncated to 64K.
.
Language=Spanish
The data returned from a remote administration command has been truncated to 64K.
.
Language=Turkish
The data returned from a remote administration command has been truncated to 64K.
.
Language=Chinese
从远程管理命令返回的数据已被截断为 64K。
.
Language=Taiwanese
從遠端管理命令傳回的資料已經被截斷為 64K。
.

MessageId=2318
Severity=Success
Facility=System
SymbolicName=NERR_DeviceShareConflict
Language=English
This device cannot be shared as both a spooled and a non-spooled resource.
.
Language=Polish
To urządzenie nie może być udostępniane jednocześnie jako zasób buforowany i niebuforowany.
.
Language=Romanian
This device cannot be shared as both a spooled and a non-spooled resource.
.
Language=Russian
This device cannot be shared as both a spooled and a non-spooled resource.
.
Language=Spanish
This device cannot be shared as both a spooled and a non-spooled resource.
.
Language=Turkish
This device cannot be shared as both a spooled and a non-spooled resource.
.
Language=Chinese
不能将该设备同时作为后台打印资源和非后台打印资源共享。
.
Language=Taiwanese
這個裝置不能同時共用為多工緩衝資源及非多工緩衝資源。
.

MessageId=2319
Severity=Success
Facility=System
SymbolicName=NERR_BrowserTableIncomplete
Language=English
The information in the list of servers may be incorrect.
.
Language=Polish
Informacje na liście serwerów mogą być niepoprawne.
.
Language=Romanian
The information in the list of servers may be incorrect.
.
Language=Russian
The information in the list of servers may be incorrect.
.
Language=Spanish
The information in the list of servers may be incorrect.
.
Language=Turkish
The information in the list of servers may be incorrect.
.
Language=Chinese
服务器列表中的信息可能不正确。
.
Language=Taiwanese
伺服器清單中的資訊可能不正確。
.

MessageId=2320
Severity=Success
Facility=System
SymbolicName=NERR_NotLocalDomain
Language=English
The computer is not active in this domain.
.
Language=Polish
Komputer nie jest aktywny w tej domenie.
.
Language=Romanian
The computer is not active in this domain.
.
Language=Russian
The computer is not active in this domain.
.
Language=Spanish
The computer is not active in this domain.
.
Language=Turkish
The computer is not active in this domain.
.
Language=Chinese
计算机在此域中未处于活动状态。
.
Language=Taiwanese
電腦在這個網域中不是作用中狀態。
.

MessageId=2321
Severity=Success
Facility=System
SymbolicName=NERR_IsDfsShare
Language=English
The share must be removed from the Distributed File System before it can be deleted.
.
Language=Polish
Aby ten udział został usunięty, należy usunąć go z rozproszonego systemu plików DFS.
.
Language=Romanian
The share must be removed from the Distributed File System before it can be deleted.
.
Language=Russian
The share must be removed from the Distributed File System before it can be deleted.
.
Language=Spanish
The share must be removed from the Distributed File System before it can be deleted.
.
Language=Turkish
The share must be removed from the Distributed File System before it can be deleted.
.
Language=Chinese
在删除共享前，必须先将其从分布式文件系统中移除。
.
Language=Taiwanese
必須先從分散式檔案系統移除共用，才能將它刪除。
.

MessageId=2331
Severity=Success
Facility=System
SymbolicName=NERR_DevInvalidOpCode
Language=English
The operation is invalid for this device.
.
Language=Polish
Ta operacja jest nieprawidłowa dla tego urządzenia.
.
Language=Romanian
The operation is invalid for this device.
.
Language=Russian
The operation is invalid for this device.
.
Language=Spanish
The operation is invalid for this device.
.
Language=Turkish
The operation is invalid for this device.
.
Language=Chinese
此操作对该设备无效。
.
Language=Taiwanese
對這個裝置而言，這項操作無效。
.

MessageId=2332
Severity=Success
Facility=System
SymbolicName=NERR_DevNotFound
Language=English
This device cannot be shared.
.
Language=Polish
Tego urządzenia nie można udostępniać.
.
Language=Romanian
This device cannot be shared.
.
Language=Russian
This device cannot be shared.
.
Language=Spanish
This device cannot be shared.
.
Language=Turkish
This device cannot be shared.
.
Language=Chinese
无法共享此设备。
.
Language=Taiwanese
這個裝置不能共用。
.

MessageId=2333
Severity=Success
Facility=System
SymbolicName=NERR_DevNotOpen
Language=English
This device was not open.
.
Language=Polish
To urządzenie nie było otwarte.
.
Language=Romanian
This device was not open.
.
Language=Russian
This device was not open.
.
Language=Spanish
This device was not open.
.
Language=Turkish
This device was not open.
.
Language=Chinese
此设备未打开。
.
Language=Taiwanese
這個裝置並未開啟。
.

MessageId=2334
Severity=Success
Facility=System
SymbolicName=NERR_BadQueueDevString
Language=English
This device name list is invalid.
.
Language=Polish
Lista nazw urządzeń jest nieprawidłowa.
.
Language=Romanian
This device name list is invalid.
.
Language=Russian
This device name list is invalid.
.
Language=Spanish
This device name list is invalid.
.
Language=Turkish
This device name list is invalid.
.
Language=Chinese
此设备名列表无效。
.
Language=Taiwanese
這個裝置名稱清單無效。
.

MessageId=2335
Severity=Success
Facility=System
SymbolicName=NERR_BadQueuePriority
Language=English
The queue priority is invalid.
.
Language=Polish
Priorytet kolejki jest nieprawidłowy.
.
Language=Romanian
The queue priority is invalid.
.
Language=Russian
The queue priority is invalid.
.
Language=Spanish
The queue priority is invalid.
.
Language=Turkish
The queue priority is invalid.
.
Language=Chinese
队列优先级无效。
.
Language=Taiwanese
佇列優先順序無效。
.

MessageId=2337
Severity=Success
Facility=System
SymbolicName=NERR_NoCommDevs
Language=English
There are no shared communication devices.
.
Language=Polish
Nie ma udostępnionych urządzeń komunikacyjnych.
.
Language=Romanian
There are no shared communication devices.
.
Language=Russian
There are no shared communication devices.
.
Language=Spanish
There are no shared communication devices.
.
Language=Turkish
There are no shared communication devices.
.
Language=Chinese
没有共享的通信设备。
.
Language=Taiwanese
沒有共用的通訊裝置。
.

MessageId=2338
Severity=Success
Facility=System
SymbolicName=NERR_QueueNotFound
Language=English
The queue you specified does not exist.
.
Language=Polish
Określona kolejka nie istnieje.
.
Language=Romanian
The queue you specified does not exist.
.
Language=Russian
The queue you specified does not exist.
.
Language=Spanish
The queue you specified does not exist.
.
Language=Turkish
The queue you specified does not exist.
.
Language=Chinese
指定的队列不存在。
.
Language=Taiwanese
您指定的佇列不存在。
.

MessageId=2340
Severity=Success
Facility=System
SymbolicName=NERR_BadDevString
Language=English
This list of devices is invalid.
.
Language=Polish
Ta lista urządzeń jest nieprawidłowa.
.
Language=Romanian
This list of devices is invalid.
.
Language=Russian
This list of devices is invalid.
.
Language=Spanish
This list of devices is invalid.
.
Language=Turkish
This list of devices is invalid.
.
Language=Chinese
此设备列表无效。
.
Language=Taiwanese
這個裝置清單無效。
.

MessageId=2341
Severity=Success
Facility=System
SymbolicName=NERR_BadDev
Language=English
The requested device is invalid.
.
Language=Polish
Żądane urządzenie jest nieprawidłowe.
.
Language=Romanian
The requested device is invalid.
.
Language=Russian
The requested device is invalid.
.
Language=Spanish
The requested device is invalid.
.
Language=Turkish
The requested device is invalid.
.
Language=Chinese
请求的设备无效。
.
Language=Taiwanese
要求的裝置無效。
.

MessageId=2342
Severity=Success
Facility=System
SymbolicName=NERR_InUseBySpooler
Language=English
This device is already in use by the spooler.
.
Language=Polish
To urządzenie jest już używane przez program buforujący.
.
Language=Romanian
This device is already in use by the spooler.
.
Language=Russian
This device is already in use by the spooler.
.
Language=Spanish
This device is already in use by the spooler.
.
Language=Turkish
This device is already in use by the spooler.
.
Language=Chinese
后台打印程序正在使用此设备。
.
Language=Taiwanese
這個裝置已經被多工緩衝處理器使用中。
.

MessageId=2343
Severity=Success
Facility=System
SymbolicName=NERR_CommDevInUse
Language=English
This device is already in use as a communication device.
.
Language=Polish
To urządzenie jest już używane jako urządzenie komunikacyjne.
.
Language=Romanian
This device is already in use as a communication device.
.
Language=Russian
This device is already in use as a communication device.
.
Language=Spanish
This device is already in use as a communication device.
.
Language=Turkish
This device is already in use as a communication device.
.
Language=Chinese
此设备已作为通信设备在使用中。
.
Language=Taiwanese
這個裝置已經當作通訊裝置使用中。
.

MessageId=2351
Severity=Success
Facility=System
SymbolicName=NERR_InvalidComputer
Language=English
This computer name is invalid.
.
Language=Polish
Ta nazwa komputera jest nieprawidłowa.
.
Language=Romanian
This computer name is invalid.
.
Language=Russian
This computer name is invalid.
.
Language=Spanish
This computer name is invalid.
.
Language=Turkish
This computer name is invalid.
.
Language=Chinese
此计算机名无效。
.
Language=Taiwanese
這個電腦名稱無效。
.

MessageId=2354
Severity=Success
Facility=System
SymbolicName=NERR_MaxLenExceeded
Language=English
The string and prefix specified are too long.
.
Language=Polish
Określony ciąg i prefiks są za długie.
.
Language=Romanian
The string and prefix specified are too long.
.
Language=Russian
The string and prefix specified are too long.
.
Language=Spanish
The string and prefix specified are too long.
.
Language=Turkish
The string and prefix specified are too long.
.
Language=Chinese
指定的字符串和前缀太长。
.
Language=Taiwanese
指定的字串及首碼太長。
.

MessageId=2356
Severity=Success
Facility=System
SymbolicName=NERR_BadComponent
Language=English
This path component is invalid.
.
Language=Polish
Ten składnik ścieżki jest nieprawidłowy.
.
Language=Romanian
This path component is invalid.
.
Language=Russian
This path component is invalid.
.
Language=Spanish
This path component is invalid.
.
Language=Turkish
This path component is invalid.
.
Language=Chinese
此路径组件无效。
.
Language=Taiwanese
這個路徑元件無效。
.

MessageId=2357
Severity=Success
Facility=System
SymbolicName=NERR_CantType
Language=English
Could not determine the type of input.
.
Language=Polish
Nie można określić typu danych wejściowych.
.
Language=Romanian
Could not determine the type of input.
.
Language=Russian
Could not determine the type of input.
.
Language=Spanish
Could not determine the type of input.
.
Language=Turkish
Could not determine the type of input.
.
Language=Chinese
无法确定输入的类型。
.
Language=Taiwanese
無法判斷輸入的類型。
.

MessageId=2362
Severity=Success
Facility=System
SymbolicName=NERR_TooManyEntries
Language=English
The buffer for types is not big enough.
.
Language=Polish
Bufor dla typów nie jest wystarczająco duży.
.
Language=Romanian
The buffer for types is not big enough.
.
Language=Russian
The buffer for types is not big enough.
.
Language=Spanish
The buffer for types is not big enough.
.
Language=Turkish
The buffer for types is not big enough.
.
Language=Chinese
类型的缓冲区不够大。
.
Language=Taiwanese
類型的緩衝區不夠大。
.

MessageId=2370
Severity=Success
Facility=System
SymbolicName=NERR_ProfileFileTooBig
Language=English
Profile files cannot exceed 64K.
.
Language=Polish
Pliki profilów nie mogą przekraczać 64 KB.
.
Language=Romanian
Profile files cannot exceed 64K.
.
Language=Russian
Profile files cannot exceed 64K.
.
Language=Spanish
Profile files cannot exceed 64K.
.
Language=Turkish
Profile files cannot exceed 64K.
.
Language=Chinese
配置文件不能超过 64K。
.
Language=Taiwanese
設定檔不能超過 64K。
.

MessageId=2371
Severity=Success
Facility=System
SymbolicName=NERR_ProfileOffset
Language=English
The start offset is out of range.
.
Language=Polish
Przesunięcie początkowe jest spoza zakresu.
.
Language=Romanian
The start offset is out of range.
.
Language=Russian
The start offset is out of range.
.
Language=Spanish
The start offset is out of range.
.
Language=Turkish
The start offset is out of range.
.
Language=Chinese
起始偏移量超出范围。
.
Language=Taiwanese
開始位移超出範圍。
.

MessageId=2372
Severity=Success
Facility=System
SymbolicName=NERR_ProfileCleanup
Language=English
The system cannot delete current connections to network resources.
.
Language=Polish
Nie można usunąć bieżących połączeń z zasobami sieciowymi.
.
Language=Romanian
The system cannot delete current connections to network resources.
.
Language=Russian
The system cannot delete current connections to network resources.
.
Language=Spanish
The system cannot delete current connections to network resources.
.
Language=Turkish
The system cannot delete current connections to network resources.
.
Language=Chinese
系统无法删除当前与网络资源的连接。
.
Language=Taiwanese
系統無法刪除目前與網路資源的連線。
.

MessageId=2373
Severity=Success
Facility=System
SymbolicName=NERR_ProfileUnknownCmd
Language=English
The system was unable to parse the command line in this file.
.
Language=Polish
Nie można przeprowadzić analizy wiersza polecenia w tym pliku.
.
Language=Romanian
The system was unable to parse the command line in this file.
.
Language=Russian
The system was unable to parse the command line in this file.
.
Language=Spanish
The system was unable to parse the command line in this file.
.
Language=Turkish
The system was unable to parse the command line in this file.
.
Language=Chinese
系统无法解析此文件中的命令行。
.
Language=Taiwanese
系統無法剖析這個檔案中的命令列。
.

MessageId=2374
Severity=Success
Facility=System
SymbolicName=NERR_ProfileLoadErr
Language=English
An error occurred while loading the profile file.
.
Language=Polish
Podczas ładowania pliku profilu wystąpił błąd.
.
Language=Romanian
An error occurred while loading the profile file.
.
Language=Russian
An error occurred while loading the profile file.
.
Language=Spanish
An error occurred while loading the profile file.
.
Language=Turkish
An error occurred while loading the profile file.
.
Language=Chinese
加载配置文件时出错。
.
Language=Taiwanese
載入設定檔時發生錯誤。
.

MessageId=2375
Severity=Success
Facility=System
SymbolicName=NERR_ProfileSaveErr
Language=English
Errors occurred while saving the profile file.  The profile was partially saved.
.
Language=Polish
Podczas zapisywania pliku profilu wystąpił błąd. Profil został zapisany częściowo.
.
Language=Romanian
Errors occurred while saving the profile file.  The profile was partially saved.
.
Language=Russian
Errors occurred while saving the profile file.  The profile was partially saved.
.
Language=Spanish
Errors occurred while saving the profile file.  The profile was partially saved.
.
Language=Turkish
Errors occurred while saving the profile file.  The profile was partially saved.
.
Language=Chinese
保存配置文件时出错。只保存了部分配置文件。
.
Language=Taiwanese
儲存設定檔時發生錯誤。只儲存了部分設定檔。
.

MessageId=2377
Severity=Success
Facility=System
SymbolicName=NERR_LogOverflow
Language=English
Log file %1 is full.
.
Language=Polish
Plik dziennika %1 jest zapełniony.
.
Language=Romanian
Log file %1 is full.
.
Language=Russian
Log file %1 is full.
.
Language=Spanish
Log file %1 is full.
.
Language=Turkish
Log file %1 is full.
.
Language=Chinese
日志文件 %1 已满。
.
Language=Taiwanese
記錄檔 %1 已滿。
.

MessageId=2378
Severity=Success
Facility=System
SymbolicName=NERR_LogFileChanged
Language=English
This log file has changed between reads.
.
Language=Polish
Ten plik dziennika uległ zmianie między operacjami odczytu.
.
Language=Romanian
This log file has changed between reads.
.
Language=Russian
This log file has changed between reads.
.
Language=Spanish
This log file has changed between reads.
.
Language=Turkish
This log file has changed between reads.
.
Language=Chinese
此日志文件在两次读取之间发生了更改。
.
Language=Taiwanese
這個記錄檔在兩次讀取之間已變更。
.

MessageId=2379
Severity=Success
Facility=System
SymbolicName=NERR_LogFileCorrupt
Language=English
Log file %1 is corrupt.
.
Language=Polish
Plik dziennika %1 jest uszkodzony.
.
Language=Romanian
Log file %1 is corrupt.
.
Language=Russian
Log file %1 is corrupt.
.
Language=Spanish
Log file %1 is corrupt.
.
Language=Turkish
Log file %1 is corrupt.
.
Language=Chinese
日志文件 %1 已损坏。
.
Language=Taiwanese
記錄檔 %1 已損毀。
.

MessageId=2380
Severity=Success
Facility=System
SymbolicName=NERR_SourceIsDir
Language=English
The source path cannot be a directory.
.
Language=Polish
Ścieżka źródłowa nie może być katalogiem.
.
Language=Romanian
The source path cannot be a directory.
.
Language=Russian
The source path cannot be a directory.
.
Language=Spanish
The source path cannot be a directory.
.
Language=Turkish
The source path cannot be a directory.
.
Language=Chinese
源路径不能是目录。
.
Language=Taiwanese
來源路徑不能是目錄。
.

MessageId=2381
Severity=Success
Facility=System
SymbolicName=NERR_BadSource
Language=English
The source path is illegal.
.
Language=Polish
Ścieżka źródłowa jest niedozwolona.
.
Language=Romanian
The source path is illegal.
.
Language=Russian
The source path is illegal.
.
Language=Spanish
The source path is illegal.
.
Language=Turkish
The source path is illegal.
.
Language=Chinese
源路径非法。
.
Language=Taiwanese
來源路徑不合法。
.

MessageId=2382
Severity=Success
Facility=System
SymbolicName=NERR_BadDest
Language=English
The destination path is illegal.
.
Language=Polish
Ścieżka docelowa jest niedozwolona.
.
Language=Romanian
The destination path is illegal.
.
Language=Russian
The destination path is illegal.
.
Language=Spanish
The destination path is illegal.
.
Language=Turkish
The destination path is illegal.
.
Language=Chinese
目标路径非法。
.
Language=Taiwanese
目的路徑不合法。
.

MessageId=2383
Severity=Success
Facility=System
SymbolicName=NERR_DifferentServers
Language=English
The source and destination paths are on different servers.
.
Language=Polish
Ścieżki źródłowa i docelowa są na różnych serwerach.
.
Language=Romanian
The source and destination paths are on different servers.
.
Language=Russian
The source and destination paths are on different servers.
.
Language=Spanish
The source and destination paths are on different servers.
.
Language=Turkish
The source and destination paths are on different servers.
.
Language=Chinese
源路径和目标路径位于不同的服务器上。
.
Language=Taiwanese
來源和目的路徑位於不同的伺服器上。
.

MessageId=2385
Severity=Success
Facility=System
SymbolicName=NERR_RunSrvPaused
Language=English
The Run server you requested is paused.
.
Language=Polish
Żądany serwer uruchamiania został wstrzymany.
.
Language=Romanian
The Run server you requested is paused.
.
Language=Russian
The Run server you requested is paused.
.
Language=Spanish
The Run server you requested is paused.
.
Language=Turkish
The Run server you requested is paused.
.
Language=Chinese
您请求的运行服务器已暂停。
.
Language=Taiwanese
您要求的執行伺服器已暫停。
.

MessageId=2389
Severity=Success
Facility=System
SymbolicName=NERR_ErrCommRunSrv
Language=English
An error occurred when communicating with a Run server.
.
Language=Polish
Wystąpił błąd podczas komunikowania się z serwerem uruchamiania.
.
Language=Romanian
An error occurred when communicating with a Run server.
.
Language=Russian
An error occurred when communicating with a Run server.
.
Language=Spanish
An error occurred when communicating with a Run server.
.
Language=Turkish
An error occurred when communicating with a Run server.
.
Language=Chinese
与 Run 服务器通信时发生错误。
.
Language=Taiwanese
與 Run 伺服器通訊時發生錯誤。
.

MessageId=2391
Severity=Success
Facility=System
SymbolicName=NERR_ErrorExecingGhost
Language=English
An error occurred when starting a background process.
.
Language=Polish
Podczas uruchamiania procesu tła wystąpił błąd.
.
Language=Romanian
An error occurred when starting a background process.
.
Language=Russian
An error occurred when starting a background process.
.
Language=Spanish
An error occurred when starting a background process.
.
Language=Turkish
An error occurred when starting a background process.
.
Language=Chinese
启动后台进程时发生错误。
.
Language=Taiwanese
啟動背景處理程序時發生錯誤。
.

MessageId=2392
Severity=Success
Facility=System
SymbolicName=NERR_ShareNotFound
Language=English
The shared resource you are connected to could not be found.
.
Language=Polish
Nie można odnaleźć zasobu udostępnionego, do którego użytkownik jest podłączony.
.
Language=Romanian
The shared resource you are connected to could not be found.
.
Language=Russian
The shared resource you are connected to could not be found.
.
Language=Spanish
The shared resource you are connected to could not be found.
.
Language=Turkish
The shared resource you are connected to could not be found.
.
Language=Chinese
找不到您连接到的共享资源。
.
Language=Taiwanese
找不到您連線的共用資源。
.

MessageId=2400
Severity=Success
Facility=System
SymbolicName=NERR_InvalidLana
Language=English
The LAN adapter number is invalid.
.
Language=Polish
Numer karty LAN jest nieprawidłowy.
.
Language=Romanian
The LAN adapter number is invalid.
.
Language=Russian
The LAN adapter number is invalid.
.
Language=Spanish
The LAN adapter number is invalid.
.
Language=Turkish
The LAN adapter number is invalid.
.
Language=Chinese
LAN 适配器号无效。
.
Language=Taiwanese
LAN 介面卡編號無效。
.

MessageId=2401
Severity=Success
Facility=System
SymbolicName=NERR_OpenFiles
Language=English
There are open files on the connection.
.
Language=Polish
W tym połączeniu są otwarte pliki.
.
Language=Romanian
There are open files on the connection.
.
Language=Russian
There are open files on the connection.
.
Language=Spanish
There are open files on the connection.
.
Language=Turkish
There are open files on the connection.
.
Language=Chinese
该连接上有打开的文件。
.
Language=Taiwanese
此連線上有開啟的檔案。
.

MessageId=2402
Severity=Success
Facility=System
SymbolicName=NERR_ActiveConns
Language=English
Active connections still exist.
.
Language=Polish
Nadal istnieją aktywne połączenia.
.
Language=Romanian
Active connections still exist.
.
Language=Russian
Active connections still exist.
.
Language=Spanish
Active connections still exist.
.
Language=Turkish
Active connections still exist.
.
Language=Chinese
仍然存在活动连接。
.
Language=Taiwanese
仍有作用中的連線。
.

MessageId=2403
Severity=Success
Facility=System
SymbolicName=NERR_BadPasswordCore
Language=English
This share name or password is invalid.
.
Language=Polish
Ta nazwa sieciowa lub hasło są nieprawidłowe.
.
Language=Romanian
This share name or password is invalid.
.
Language=Russian
This share name or password is invalid.
.
Language=Spanish
This share name or password is invalid.
.
Language=Turkish
This share name or password is invalid.
.
Language=Chinese
此共享名或密码无效。
.
Language=Taiwanese
此共用名稱或密碼無效。
.

MessageId=2404
Severity=Success
Facility=System
SymbolicName=NERR_DevInUse
Language=English
The device is being accessed by an active process.
.
Language=Polish
Z urządzenia korzysta właśnie pewien aktywny proces.
.
Language=Romanian
The device is being accessed by an active process.
.
Language=Russian
The device is being accessed by an active process.
.
Language=Spanish
The device is being accessed by an active process.
.
Language=Turkish
The device is being accessed by an active process.
.
Language=Chinese
活动进程正在访问该设备。
.
Language=Taiwanese
作用中的處理程序正在存取此裝置。
.

MessageId=2405
Severity=Success
Facility=System
SymbolicName=NERR_LocalDrive
Language=English
The drive letter is in use locally.
.
Language=Polish
Litera dysku jest już używana lokalnie.
.
Language=Romanian
The drive letter is in use locally.
.
Language=Russian
The drive letter is in use locally.
.
Language=Spanish
The drive letter is in use locally.
.
Language=Turkish
The drive letter is in use locally.
.
Language=Chinese
该驱动器号正在本地使用。
.
Language=Taiwanese
本機正在使用此磁碟機代號。
.

MessageId=2430
Severity=Success
Facility=System
SymbolicName=NERR_AlertExists
Language=English
The specified client is already registered for the specified event.
.
Language=Polish
Określony klient został już zarejestrowany dla określonego zdarzenia.
.
Language=Romanian
The specified client is already registered for the specified event.
.
Language=Russian
The specified client is already registered for the specified event.
.
Language=Spanish
The specified client is already registered for the specified event.
.
Language=Turkish
The specified client is already registered for the specified event.
.
Language=Chinese
指定的客户端已注册了指定的事件。
.
Language=Taiwanese
指定的用戶端已經註冊指定的事件。
.

MessageId=2431
Severity=Success
Facility=System
SymbolicName=NERR_TooManyAlerts
Language=English
The alert table is full.
.
Language=Polish
Tabela alertów jest zapełniona.
.
Language=Romanian
The alert table is full.
.
Language=Russian
The alert table is full.
.
Language=Spanish
The alert table is full.
.
Language=Turkish
The alert table is full.
.
Language=Chinese
警报表已满。
.
Language=Taiwanese
警示表已滿。
.

MessageId=2432
Severity=Success
Facility=System
SymbolicName=NERR_NoSuchAlert
Language=English
An invalid or nonexistent alert name was raised.
.
Language=Polish
Użyto nieprawidłowej lub nie istniejącej nazwy alertu.
.
Language=Romanian
An invalid or nonexistent alert name was raised.
.
Language=Russian
An invalid or nonexistent alert name was raised.
.
Language=Spanish
An invalid or nonexistent alert name was raised.
.
Language=Turkish
An invalid or nonexistent alert name was raised.
.
Language=Chinese
发出了无效或不存在的警报名称。
.
Language=Taiwanese
引發了無效或不存在的警示名稱。
.

MessageId=2433
Severity=Success
Facility=System
SymbolicName=NERR_BadRecipient
Language=English
The alert recipient is invalid.
.
Language=Polish
Adresat alertu jest nieprawidłowy.
.
Language=Romanian
The alert recipient is invalid.
.
Language=Russian
The alert recipient is invalid.
.
Language=Spanish
The alert recipient is invalid.
.
Language=Turkish
The alert recipient is invalid.
.
Language=Chinese
警报接收者无效。
.
Language=Taiwanese
警示收件者無效。
.

MessageId=2434
Severity=Success
Facility=System
SymbolicName=NERR_AcctLimitExceeded
Language=English
A user's session with this server has been deleted
because the user's logon hours are no longer valid.
.
Language=Polish
Sesja użytkownika na tym serwerze została usunięta,\nponieważ nie są to już godziny logowania dozwolone dla tego użytkownika.
.
Language=Romanian
A user's session with this server has been deleted
because the user's logon hours are no longer valid.
.
Language=Russian
A user's session with this server has been deleted
because the user's logon hours are no longer valid.
.
Language=Spanish
A user's session with this server has been deleted
because the user's logon hours are no longer valid.
.
Language=Turkish
A user's session with this server has been deleted
because the user's logon hours are no longer valid.
.
Language=Chinese
用户与此服务器的会话已被删除，\n因为用户的登录时间已不再有效。
.
Language=Taiwanese
已刪除使用者與此伺服器的工作階段，\n因為使用者的登入時間已不再有效。
.

MessageId=2440
Severity=Success
Facility=System
SymbolicName=NERR_InvalidLogSeek
Language=English
The log file does not contain the requested record number.
.
Language=Polish
Plik dziennika nie zawiera żądanego numeru rekordu.
.
Language=Romanian
The log file does not contain the requested record number.
.
Language=Russian
The log file does not contain the requested record number.
.
Language=Spanish
The log file does not contain the requested record number.
.
Language=Turkish
The log file does not contain the requested record number.
.
Language=Chinese
日志文件不包含所请求的记录号。
.
Language=Taiwanese
記錄檔不包含所要求的記錄編號。
.

MessageId=2450
Severity=Success
Facility=System
SymbolicName=NERR_BadUasConfig
Language=English
The user accounts database is not configured correctly.
.
Language=Polish
Baza danych o kontach użytkowników nie jest poprawnie skonfigurowana.
.
Language=Romanian
The user accounts database is not configured correctly.
.
Language=Russian
The user accounts database is not configured correctly.
.
Language=Spanish
The user accounts database is not configured correctly.
.
Language=Turkish
The user accounts database is not configured correctly.
.
Language=Chinese
用户帐户数据库配置不正确。
.
Language=Taiwanese
使用者帳戶資料庫設定不正確。
.

MessageId=2451
Severity=Success
Facility=System
SymbolicName=NERR_InvalidUASOp
Language=English
This operation is not permitted when the Netlogon service is running.
.
Language=Polish
Ta operacja nie jest dozwolona, gdy działa usługa Netlogon.
.
Language=Romanian
This operation is not permitted when the Netlogon service is running.
.
Language=Russian
This operation is not permitted when the Netlogon service is running.
.
Language=Spanish
This operation is not permitted when the Netlogon service is running.
.
Language=Turkish
This operation is not permitted when the Netlogon service is running.
.
Language=Chinese
当 Netlogon 服务正在运行时，不允许进行此操作。
.
Language=Taiwanese
Netlogon 服務執行中不允許此作業。
.

MessageId=2452
Severity=Success
Facility=System
SymbolicName=NERR_LastAdmin
Language=English
This operation is not allowed on the last administrative account.
.
Language=Polish
Ta operacja nie jest dozwolona na ostatnim koncie administracyjnym.
.
Language=Romanian
This operation is not allowed on the last administrative account.
.
Language=Russian
This operation is not allowed on the last administrative account.
.
Language=Spanish
This operation is not allowed on the last administrative account.
.
Language=Turkish
This operation is not allowed on the last administrative account.
.
Language=Chinese
不允许对最后一个管理帐户执行此操作。
.
Language=Taiwanese
不允許對最後一個管理帳戶執行此作業。
.

MessageId=2453
Severity=Success
Facility=System
SymbolicName=NERR_DCNotFound
Language=English
Could not find domain controller for this domain.
.
Language=Polish
Nie można odnaleźć kontrolera tej domeny.
.
Language=Romanian
Could not find domain controller for this domain.
.
Language=Russian
Could not find domain controller for this domain.
.
Language=Spanish
Could not find domain controller for this domain.
.
Language=Turkish
Could not find domain controller for this domain.
.
Language=Chinese
找不到此域的域控制器。
.
Language=Taiwanese
找不到此網域的網域控制站。
.

MessageId=2454
Severity=Success
Facility=System
SymbolicName=NERR_LogonTrackingError
Language=English
Could not set logon information for this user.
.
Language=Polish
Nie można ustawić danych logowania dla tego użytkownika.
.
Language=Romanian
Could not set logon information for this user.
.
Language=Russian
Could not set logon information for this user.
.
Language=Spanish
Could not set logon information for this user.
.
Language=Turkish
Could not set logon information for this user.
.
Language=Chinese
无法设置此用户的登录信息。
.
Language=Taiwanese
無法設定此使用者的登入資訊。
.

MessageId=2455
Severity=Success
Facility=System
SymbolicName=NERR_NetlogonNotStarted
Language=English
The Netlogon service has not been started.
.
Language=Polish
Usługa Netlogon nie została uruchomiona.
.
Language=Romanian
The Netlogon service has not been started.
.
Language=Russian
The Netlogon service has not been started.
.
Language=Spanish
The Netlogon service has not been started.
.
Language=Turkish
The Netlogon service has not been started.
.
Language=Chinese
Netlogon 服务尚未启动。
.
Language=Taiwanese
尚未啟動 Netlogon 服務。
.

MessageId=2456
Severity=Success
Facility=System
SymbolicName=NERR_CanNotGrowUASFile
Language=English
Unable to add to the user accounts database.
.
Language=Polish
Nie można dodać elementu do bazy danych kont użytkowników.
.
Language=Romanian
Unable to add to the user accounts database.
.
Language=Russian
Unable to add to the user accounts database.
.
Language=Spanish
Unable to add to the user accounts database.
.
Language=Turkish
Unable to add to the user accounts database.
.
Language=Chinese
无法添加到用户帐户数据库。
.
Language=Taiwanese
無法新增至使用者帳戶資料庫。
.

MessageId=2457
Severity=Success
Facility=System
SymbolicName=NERR_TimeDiffAtDC
Language=English
This server's clock is not synchronized with the primary domain controller's clock.
.
Language=Polish
Zegar tego komputera nie jest zsynchronizowany z zegarem podstawowego kontrolera domeny.
.
Language=Romanian
This server's clock is not synchronized with the primary domain controller's clock.
.
Language=Russian
This server's clock is not synchronized with the primary domain controller's clock.
.
Language=Spanish
This server's clock is not synchronized with the primary domain controller's clock.
.
Language=Turkish
This server's clock is not synchronized with the primary domain controller's clock.
.
Language=Chinese
此服务器的时钟与主域控制器的时钟不同步。
.
Language=Taiwanese
此伺服器的時鐘與主網域控制站的時鐘不同步。
.

MessageId=2458
Severity=Success
Facility=System
SymbolicName=NERR_PasswordMismatch
Language=English
A password mismatch has been detected.
.
Language=Polish
Wykryto niedopasowanie hasła.
.
Language=Romanian
A password mismatch has been detected.
.
Language=Russian
A password mismatch has been detected.
.
Language=Spanish
A password mismatch has been detected.
.
Language=Turkish
A password mismatch has been detected.
.
Language=Chinese
检测到密码不匹配。
.
Language=Taiwanese
偵測到密碼不符。
.

MessageId=2460
Severity=Success
Facility=System
SymbolicName=NERR_NoSuchServer
Language=English
The server identification does not specify a valid server.
.
Language=Polish
Identyfikacja serwera nie określa prawidłowego serwera.
.
Language=Romanian
The server identification does not specify a valid server.
.
Language=Russian
The server identification does not specify a valid server.
.
Language=Spanish
The server identification does not specify a valid server.
.
Language=Turkish
The server identification does not specify a valid server.
.
Language=Chinese
服务器标识未指定有效的服务器。
.
Language=Taiwanese
伺服器識別碼未指定有效的伺服器。
.

MessageId=2461
Severity=Success
Facility=System
SymbolicName=NERR_NoSuchSession
Language=English
The session identification does not specify a valid session.
.
Language=Polish
Identyfikacja sesji nie określa prawidłowej sesji.
.
Language=Romanian
The session identification does not specify a valid session.
.
Language=Russian
The session identification does not specify a valid session.
.
Language=Spanish
The session identification does not specify a valid session.
.
Language=Turkish
The session identification does not specify a valid session.
.
Language=Chinese
会话标识未指定有效的会话。
.
Language=Taiwanese
工作階段識別碼未指定有效的工作階段。
.

MessageId=2462
Severity=Success
Facility=System
SymbolicName=NERR_NoSuchConnection
Language=English
The connection identification does not specify a valid connection.
.
Language=Polish
Identyfikacja połączenia nie określa prawidłowego połączenia.
.
Language=Romanian
The connection identification does not specify a valid connection.
.
Language=Russian
The connection identification does not specify a valid connection.
.
Language=Spanish
The connection identification does not specify a valid connection.
.
Language=Turkish
The connection identification does not specify a valid connection.
.
Language=Chinese
连接标识未指定有效的连接。
.
Language=Taiwanese
連線識別碼未指定有效的連線。
.

MessageId=2463
Severity=Success
Facility=System
SymbolicName=NERR_TooManyServers
Language=English
There is no space for another entry in the table of available servers.
.
Language=Polish
Nie ma miejsca na kolejny wpis w tabeli dostępnych serwerów.
.
Language=Romanian
There is no space for another entry in the table of available servers.
.
Language=Russian
There is no space for another entry in the table of available servers.
.
Language=Spanish
There is no space for another entry in the table of available servers.
.
Language=Turkish
There is no space for another entry in the table of available servers.
.
Language=Chinese
可用服务器表中没有足够的空间容纳另一项。
.
Language=Taiwanese
可用伺服器表格中沒有空間可容納另一個項目。
.

MessageId=2464
Severity=Success
Facility=System
SymbolicName=NERR_TooManySessions
Language=English
The server has reached the maximum number of sessions it supports.
.
Language=Polish
Ten serwer osiągnął maksymalną liczbę obsługiwanych sesji.
.
Language=Romanian
The server has reached the maximum number of sessions it supports.
.
Language=Russian
The server has reached the maximum number of sessions it supports.
.
Language=Spanish
The server has reached the maximum number of sessions it supports.
.
Language=Turkish
The server has reached the maximum number of sessions it supports.
.
Language=Chinese
服务器已达到它所支持的最大会话数。
.
Language=Taiwanese
伺服器已達到其支援的最大工作階段數。
.

MessageId=2465
Severity=Success
Facility=System
SymbolicName=NERR_TooManyConnections
Language=English
The server has reached the maximum number of connections it supports.
.
Language=Polish
Ten serwer osiągnął maksymalną liczbę obsługiwanych połączeń.
.
Language=Romanian
The server has reached the maximum number of connections it supports.
.
Language=Russian
The server has reached the maximum number of connections it supports.
.
Language=Spanish
The server has reached the maximum number of connections it supports.
.
Language=Turkish
The server has reached the maximum number of connections it supports.
.
Language=Chinese
服务器已达到它所支持的最大连接数。
.
Language=Taiwanese
伺服器已達到其支援的最大連線數。
.

MessageId=2466
Severity=Success
Facility=System
SymbolicName=NERR_TooManyFiles
Language=English
The server cannot open more files because it has reached its maximum number.
.
Language=Polish
Ten serwer nie może otworzyć więcej plików, ponieważ osiągnął już maksymalną dopuszczalną dla siebie liczbę.
.
Language=Romanian
The server cannot open more files because it has reached its maximum number.
.
Language=Russian
The server cannot open more files because it has reached its maximum number.
.
Language=Spanish
The server cannot open more files because it has reached its maximum number.
.
Language=Turkish
The server cannot open more files because it has reached its maximum number.
.
Language=Chinese
由于已达到最大数量，服务器无法打开更多文件。
.
Language=Taiwanese
因為已達到最大數目，伺服器無法開啟更多檔案。
.

MessageId=2467
Severity=Success
Facility=System
SymbolicName=NERR_NoAlternateServers
Language=English
There are no alternate servers registered on this server.
.
Language=Polish
Na tym serwerze nie zarejestrowano serwerów alternatywnych.
.
Language=Romanian
There are no alternate servers registered on this server.
.
Language=Russian
There are no alternate servers registered on this server.
.
Language=Spanish
There are no alternate servers registered on this server.
.
Language=Turkish
There are no alternate servers registered on this server.
.
Language=Chinese
此服务器上没有注册备用服务器。
.
Language=Taiwanese
此伺服器上沒有註冊備用伺服器。
.

MessageId=2470
Severity=Success
Facility=System
SymbolicName=NERR_TryDownLevel
Language=English
Try down-level (remote admin protocol) version of API instead.
.
Language=Polish
Spróbuj użyć innego interfejsu API: wersji niskiego poziomu (protokołu administracji zdalnej).
.
Language=Romanian
Try down-level (remote admin protocol) version of API instead.
.
Language=Russian
Try down-level (remote admin protocol) version of API instead.
.
Language=Spanish
Try down-level (remote admin protocol) version of API instead.
.
Language=Turkish
Try down-level (remote admin protocol) version of API instead.
.
Language=Chinese
请改用低级别(远程管理协议)版本的 API。
.
Language=Taiwanese
請改用下層(遠端管理通訊協定)版本的 API。
.

MessageId=2480
Severity=Success
Facility=System
SymbolicName=NERR_UPSDriverNotStarted
Language=English
The UPS driver could not be accessed by the UPS service.
.
Language=Polish
Usługa UPS nie może uzyskać dostępu do sterownika UPS.
.
Language=Romanian
The UPS driver could not be accessed by the UPS service.
.
Language=Russian
The UPS driver could not be accessed by the UPS service.
.
Language=Spanish
The UPS driver could not be accessed by the UPS service.
.
Language=Turkish
The UPS driver could not be accessed by the UPS service.
.
Language=Chinese
UPS 服务无法访问 UPS 驱动程序。
.
Language=Taiwanese
UPS 服務無法存取 UPS 驅動程式。
.

MessageId=2481
Severity=Success
Facility=System
SymbolicName=NERR_UPSInvalidConfig
Language=English
The UPS service is not configured correctly.
.
Language=Polish
Usługa UPS nie została prawidłowo skonfigurowana.
.
Language=Romanian
The UPS service is not configured correctly.
.
Language=Russian
The UPS service is not configured correctly.
.
Language=Spanish
The UPS service is not configured correctly.
.
Language=Turkish
The UPS service is not configured correctly.
.
Language=Chinese
UPS 服务配置不正确。
.
Language=Taiwanese
UPS 服務設定不正確。
.

MessageId=2482
Severity=Success
Facility=System
SymbolicName=NERR_UPSInvalidCommPort
Language=English
The UPS service could not access the specified Comm Port.
.
Language=Polish
Usługa UPS nie może uzyskać dostępu do określonego portu Comm.
.
Language=Romanian
The UPS service could not access the specified Comm Port.
.
Language=Russian
The UPS service could not access the specified Comm Port.
.
Language=Spanish
The UPS service could not access the specified Comm Port.
.
Language=Turkish
The UPS service could not access the specified Comm Port.
.
Language=Chinese
UPS 服务无法访问指定的通讯端口。
.
Language=Taiwanese
UPS 服務無法存取指定的通訊埠。
.

MessageId=2483
Severity=Success
Facility=System
SymbolicName=NERR_UPSSignalAsserted
Language=English
The UPS indicated a line fail or low battery situation. Service not started.
.
Language=Polish
Urządzenie UPS sygnalizuje awarię zasilania lub niski stan baterii. Usługa nie została uruchomiona.
.
Language=Romanian
The UPS indicated a line fail or low battery situation. Service not started.
.
Language=Russian
The UPS indicated a line fail or low battery situation. Service not started.
.
Language=Spanish
The UPS indicated a line fail or low battery situation. Service not started.
.
Language=Turkish
The UPS indicated a line fail or low battery situation. Service not started.
.
Language=Chinese
UPS 指示线路故障或电池电量不足。服务未启动。
.
Language=Taiwanese
UPS 指出線路故障或電池電量不足。服務尚未啟動。
.

MessageId=2484
Severity=Success
Facility=System
SymbolicName=NERR_UPSShutdownFailed
Language=English
The UPS service failed to perform a system shut down.
.
Language=Polish
Usługa UPS: nie powiodło się zamknięcie systemu.
.
Language=Romanian
The UPS service failed to perform a system shut down.
.
Language=Russian
The UPS service failed to perform a system shut down.
.
Language=Spanish
The UPS service failed to perform a system shut down.
.
Language=Turkish
The UPS service failed to perform a system shut down.
.
Language=Chinese
UPS 服务未能执行系统关机。
.
Language=Taiwanese
UPS 服務無法執行系統關機。
.

MessageId=2500
Severity=Success
Facility=System
SymbolicName=NERR_BadDosRetCode
Language=English
The program below returned an MS-DOS error code:
.
Language=Polish
Poniższy program zwrócił kod błędu DOS:
.
Language=Romanian
The program below returned an MS-DOS error code:
.
Language=Russian
The program below returned an MS-DOS error code:
.
Language=Spanish
The program below returned an MS-DOS error code:
.
Language=Turkish
The program below returned an MS-DOS error code:
.
Language=Chinese
以下程序返回了 DOS 错误代码：
.
Language=Taiwanese
下列程式傳回 DOS 錯誤碼：
.

MessageId=2501
Severity=Success
Facility=System
SymbolicName=NERR_ProgNeedsExtraMem
Language=English
The program below needs more memory:
.
Language=Polish
Poniższy program potrzebuje więcej pamięci:
.
Language=Romanian
The program below needs more memory:
.
Language=Russian
The program below needs more memory:
.
Language=Spanish
The program below needs more memory:
.
Language=Turkish
The program below needs more memory:
.
Language=Chinese
以下程序需要更多内存：
.
Language=Taiwanese
下列程式需要更多記憶體：
.

MessageId=2502
Severity=Success
Facility=System
SymbolicName=NERR_BadDosFunction
Language=English
The program below called an unsupported MS-DOS function:
.
Language=Polish
Poniższy program wywołał nieobsługiwaną funkcję systemu DOS:
.
Language=Romanian
The program below called an unsupported MS-DOS function:
.
Language=Russian
The program below called an unsupported MS-DOS function:
.
Language=Spanish
The program below called an unsupported MS-DOS function:
.
Language=Turkish
The program below called an unsupported MS-DOS function:
.
Language=Chinese
以下程序调用了不受支持的 DOS 函数：
.
Language=Taiwanese
下列程式呼叫不支援的 DOS 函式：
.

MessageId=2503
Severity=Success
Facility=System
SymbolicName=NERR_RemoteBootFailed
Language=English
The workstation failed to boot.
.
Language=Polish
Nie powiódł się rozruch stacji roboczej.
.
Language=Romanian
The workstation failed to boot.
.
Language=Russian
The workstation failed to boot.
.
Language=Spanish
The workstation failed to boot.
.
Language=Turkish
The workstation failed to boot.
.
Language=Chinese
工作站启动失败。
.
Language=Taiwanese
工作站啟動失敗。
.

MessageId=2504
Severity=Success
Facility=System
SymbolicName=NERR_BadFileCheckSum
Language=English
The file below is corrupt.
.
Language=Polish
Poniższy plik jest uszkodzony.
.
Language=Romanian
The file below is corrupt.
.
Language=Russian
The file below is corrupt.
.
Language=Spanish
The file below is corrupt.
.
Language=Turkish
The file below is corrupt.
.
Language=Chinese
以下文件已损坏。
.
Language=Taiwanese
下列檔案已損毀。
.

MessageId=2505
Severity=Success
Facility=System
SymbolicName=NERR_NoRplBootSystem
Language=English
No loader is specified in the boot-block definition file.
.
Language=Polish
W pliku definicji bloku rozruchu nie określono programu ładującego.
.
Language=Romanian
No loader is specified in the boot-block definition file.
.
Language=Russian
No loader is specified in the boot-block definition file.
.
Language=Spanish
No loader is specified in the boot-block definition file.
.
Language=Turkish
No loader is specified in the boot-block definition file.
.
Language=Chinese
启动块定义文件中未指定加载程序。
.
Language=Taiwanese
開機區塊定義檔中未指定載入程式。
.

MessageId=2506
Severity=Success
Facility=System
SymbolicName=NERR_RplLoadrNetBiosErr
Language=English
NetBIOS returned an error: The NCB and SMB are dumped above.
.
Language=Polish
System NetBIOS zwrócił błąd: zrzut bloków NCB i SMB występuje powyżej.
.
Language=Romanian
NetBIOS returned an error: The NCB and SMB are dumped above.
.
Language=Russian
NetBIOS returned an error: The NCB and SMB are dumped above.
.
Language=Spanish
NetBIOS returned an error: The NCB and SMB are dumped above.
.
Language=Turkish
NetBIOS returned an error: The NCB and SMB are dumped above.
.
Language=Chinese
NetBIOS 返回错误：NCB 和 SMB 已在上方转储。
.
Language=Taiwanese
NetBIOS 傳回錯誤：NCB 與 SMB 已傾印於上方。
.

MessageId=2507
Severity=Success
Facility=System
SymbolicName=NERR_RplLoadrDiskErr
Language=English
A disk I/O error occurred.
.
Language=Polish
Wystąpił błąd We/Wy dysku.
.
Language=Romanian
A disk I/O error occurred.
.
Language=Russian
A disk I/O error occurred.
.
Language=Spanish
A disk I/O error occurred.
.
Language=Turkish
A disk I/O error occurred.
.
Language=Chinese
发生磁盘 I/O 错误。
.
Language=Taiwanese
發生磁碟 I/O 錯誤。
.

MessageId=2508
Severity=Success
Facility=System
SymbolicName=NERR_ImageParamErr
Language=English
Image parameter substitution failed.
.
Language=Polish
Podstawienie parametru obrazu nie powiodło się.
.
Language=Romanian
Image parameter substitution failed.
.
Language=Russian
Image parameter substitution failed.
.
Language=Spanish
Image parameter substitution failed.
.
Language=Turkish
Image parameter substitution failed.
.
Language=Chinese
映像参数替换失败。
.
Language=Taiwanese
映像參數替代失敗。
.

MessageId=2509
Severity=Success
Facility=System
SymbolicName=NERR_TooManyImageParams
Language=English
Too many image parameters cross disk sector boundaries.
.
Language=Polish
Zbyt wiele parametrów obrazu przekracza granice sektorów dysku.
.
Language=Romanian
Too many image parameters cross disk sector boundaries.
.
Language=Russian
Too many image parameters cross disk sector boundaries.
.
Language=Spanish
Too many image parameters cross disk sector boundaries.
.
Language=Turkish
Too many image parameters cross disk sector boundaries.
.
Language=Chinese
跨磁盘扇区边界的映像参数过多。
.
Language=Taiwanese
跨磁碟磁區界限的映像參數過多。
.

MessageId=2510
Severity=Success
Facility=System
SymbolicName=NERR_NonDosFloppyUsed
Language=English
The image was not generated from an MS-DOS diskette formatted with /S.
.
Language=Polish
Obraz nie został wygenerowany z dyskietki DOS sformatowanej z opcją /S.
.
Language=Romanian
The image was not generated from an MS-DOS diskette formatted with /S.
.
Language=Russian
The image was not generated from an MS-DOS diskette formatted with /S.
.
Language=Spanish
The image was not generated from an MS-DOS diskette formatted with /S.
.
Language=Turkish
The image was not generated from an MS-DOS diskette formatted with /S.
.
Language=Chinese
该映像不是从使用 /S 格式化的 DOS 软盘生成的。
.
Language=Taiwanese
此映像不是從使用 /S 格式化的 DOS 磁片產生的。
.

MessageId=2511
Severity=Success
Facility=System
SymbolicName=NERR_RplBootRestart
Language=English
Remote boot will be restarted later.
.
Language=Polish
Rozruch zdalny zostanie uruchomiony ponownie później.
.
Language=Romanian
Remote boot will be restarted later.
.
Language=Russian
Remote boot will be restarted later.
.
Language=Spanish
Remote boot will be restarted later.
.
Language=Turkish
Remote boot will be restarted later.
.
Language=Chinese
远程启动将在稍后重新启动。
.
Language=Taiwanese
遠端啟動將於稍後重新啟動。
.

MessageId=2512
Severity=Success
Facility=System
SymbolicName=NERR_RplSrvrCallFailed
Language=English
The call to the Remoteboot server failed.
.
Language=Polish
Wywołanie serwera rozruchu zdalnego nie powiodło się.
.
Language=Romanian
The call to the Remoteboot server failed.
.
Language=Russian
The call to the Remoteboot server failed.
.
Language=Spanish
The call to the Remoteboot server failed.
.
Language=Turkish
The call to the Remoteboot server failed.
.
Language=Chinese
对远程启动服务器的调用失败。
.
Language=Taiwanese
對遠端啟動伺服器的呼叫失敗。
.

MessageId=2513
Severity=Success
Facility=System
SymbolicName=NERR_CantConnectRplSrvr
Language=English
Cannot connect to the Remoteboot server.
.
Language=Polish
Nie można połączyć się z serwerem rozruchu zdalnego.
.
Language=Romanian
Cannot connect to the Remoteboot server.
.
Language=Russian
Cannot connect to the Remoteboot server.
.
Language=Spanish
Cannot connect to the Remoteboot server.
.
Language=Turkish
Cannot connect to the Remoteboot server.
.
Language=Chinese
无法连接到远程启动服务器。
.
Language=Taiwanese
無法連線至遠端啟動伺服器。
.

MessageId=2514
Severity=Success
Facility=System
SymbolicName=NERR_CantOpenImageFile
Language=English
Cannot open image file on the Remoteboot server.
.
Language=Polish
Nie można otworzyć pliku obrazu na serwerze rozruchu zdalnego.
.
Language=Romanian
Cannot open image file on the Remoteboot server.
.
Language=Russian
Cannot open image file on the Remoteboot server.
.
Language=Spanish
Cannot open image file on the Remoteboot server.
.
Language=Turkish
Cannot open image file on the Remoteboot server.
.
Language=Chinese
无法打开远程启动服务器上的映像文件。
.
Language=Taiwanese
無法開啟遠端啟動伺服器上的映像檔案。
.

MessageId=2515
Severity=Success
Facility=System
SymbolicName=NERR_CallingRplSrvr
Language=English
Connecting to the Remoteboot server...
.
Language=Polish
Trwa łączenie z serwerem rozruchu zdalnego...
.
Language=Romanian
Connecting to the Remoteboot server...
.
Language=Russian
Connecting to the Remoteboot server...
.
Language=Spanish
Connecting to the Remoteboot server...
.
Language=Turkish
Connecting to the Remoteboot server...
.
Language=Chinese
正在连接到远程启动服务器...
.
Language=Taiwanese
正在連線至遠端啟動伺服器...
.

MessageId=2516
Severity=Success
Facility=System
SymbolicName=NERR_StartingRplBoot
Language=English
Connecting to the Remoteboot server...
.
Language=Polish
Trwa łączenie z serwerem rozruchu zdalnego...
.
Language=Romanian
Connecting to the Remoteboot server...
.
Language=Russian
Connecting to the Remoteboot server...
.
Language=Spanish
Connecting to the Remoteboot server...
.
Language=Turkish
Connecting to the Remoteboot server...
.
Language=Chinese
正在连接到远程启动服务器...
.
Language=Taiwanese
正在連線至遠端啟動伺服器...
.

MessageId=2517
Severity=Success
Facility=System
SymbolicName=NERR_RplBootServiceTerm
Language=English
Remote boot service was stopped; check the error log for the cause of the problem.
.
Language=Polish
Zatrzymano usługę rozruchu zdalnego; sprawdź przyczynę problemu w dzienniku błędów.
.
Language=Romanian
Remote boot service was stopped; check the error log for the cause of the problem.
.
Language=Russian
Remote boot service was stopped; check the error log for the cause of the problem.
.
Language=Spanish
Remote boot service was stopped; check the error log for the cause of the problem.
.
Language=Turkish
Remote boot service was stopped; check the error log for the cause of the problem.
.
Language=Chinese
远程启动服务已停止；请检查错误日志以了解问题原因。
.
Language=Taiwanese
遠端啟動服務已停止；請檢查錯誤記錄以找出問題原因。
.

MessageId=2518
Severity=Success
Facility=System
SymbolicName=NERR_RplBootStartFailed
Language=English
Remote boot startup failed; check the error log for the cause of the problem.
.
Language=Polish
Uruchomienie za pomocą rozruchu zdalnego nie powiodło się; sprawdź przyczynę problemu w dzienniku błędów.
.
Language=Romanian
Remote boot startup failed; check the error log for the cause of the problem.
.
Language=Russian
Remote boot startup failed; check the error log for the cause of the problem.
.
Language=Spanish
Remote boot startup failed; check the error log for the cause of the problem.
.
Language=Turkish
Remote boot startup failed; check the error log for the cause of the problem.
.
Language=Chinese
远程启动失败；请检查错误日志以了解问题原因。
.
Language=Taiwanese
遠端啟動失敗；請檢查錯誤記錄以找出問題原因。
.

MessageId=2519
Severity=Success
Facility=System
SymbolicName=NERR_RPL_CONNECTED
Language=English
A second connection to a Remoteboot resource is not allowed.
.
Language=Polish
Drugie połączenie z zasobem rozruchu zdalnego jest niedozwolone.
.
Language=Romanian
A second connection to a Remoteboot resource is not allowed.
.
Language=Russian
A second connection to a Remoteboot resource is not allowed.
.
Language=Spanish
A second connection to a Remoteboot resource is not allowed.
.
Language=Turkish
A second connection to a Remoteboot resource is not allowed.
.
Language=Chinese
不允许对远程启动资源建立第二个连接。
.
Language=Taiwanese
不允許與遠端啟動資源建立第二個連線。
.

MessageId=2550
Severity=Success
Facility=System
SymbolicName=NERR_BrowserConfiguredToNotRun
Language=English
The browser service was configured with MaintainServerList=No.
.
Language=Polish
Usługę przeglądarki skonfigurowano z parametrem MaintainServerList=No.
.
Language=Romanian
The browser service was configured with MaintainServerList=No.
.
Language=Russian
The browser service was configured with MaintainServerList=No.
.
Language=Spanish
The browser service was configured with MaintainServerList=No.
.
Language=Turkish
The browser service was configured with MaintainServerList=No.
.
Language=Chinese
浏览器服务已配置为 MaintainServerList=No。
.
Language=Taiwanese
瀏覽器服務已設定為 MaintainServerList=No。
.

MessageId=2610
Severity=Success
Facility=System
SymbolicName=NERR_RplNoAdaptersStarted
Language=English
Service failed to start since none of the network adapters started with this service.
.
Language=Polish
Uruchomienie usługi nie powiodło się, ponieważ żadna z kart sieciowych nie została uruchomiona z tą usługą.
.
Language=Romanian
Service failed to start since none of the network adapters started with this service.
.
Language=Russian
Service failed to start since none of the network adapters started with this service.
.
Language=Spanish
Service failed to start since none of the network adapters started with this service.
.
Language=Turkish
Service failed to start since none of the network adapters started with this service.
.
Language=Chinese
服务启动失败，因为没有任何网络适配器随此服务一起启动。
.
Language=Taiwanese
服務無法啟動，因為沒有任何網路介面卡隨此服務一起啟動。
.

MessageId=2611
Severity=Success
Facility=System
SymbolicName=NERR_RplBadRegistry
Language=English
Service failed to start due to bad startup information in the registry.
.
Language=Polish
Uruchomienie usługi nie powiodło się z powodu złych informacji startowych zawartych w Rejestrze.
.
Language=Romanian
Service failed to start due to bad startup information in the registry.
.
Language=Russian
Service failed to start due to bad startup information in the registry.
.
Language=Spanish
Service failed to start due to bad startup information in the registry.
.
Language=Turkish
Service failed to start due to bad startup information in the registry.
.
Language=Chinese
由于注册表中的启动信息有误，服务启动失败。
.
Language=Taiwanese
由於登錄中的啟動資訊不正確，服務無法啟動。
.

MessageId=2612
Severity=Success
Facility=System
SymbolicName=NERR_RplBadDatabase
Language=English
Service failed to start because its database is absent or corrupt.
.
Language=Polish
Uruchomienie usługi nie powiodło się, ponieważ brak jej bazy danych lub jest ona uszkodzona.
.
Language=Romanian
Service failed to start because its database is absent or corrupt.
.
Language=Russian
Service failed to start because its database is absent or corrupt.
.
Language=Spanish
Service failed to start because its database is absent or corrupt.
.
Language=Turkish
Service failed to start because its database is absent or corrupt.
.
Language=Chinese
服务启动失败，因为其数据库不存在或已损坏。
.
Language=Taiwanese
服務無法啟動，因為其資料庫不存在或已毀損。
.

MessageId=2613
Severity=Success
Facility=System
SymbolicName=NERR_RplRplfilesShare
Language=English
Service failed to start because RPLFILES share is absent.
.
Language=Polish
Uruchomienie usługi nie powiodło się, ponieważ brak udziału RPLFILES.
.
Language=Romanian
Service failed to start because RPLFILES share is absent.
.
Language=Russian
Service failed to start because RPLFILES share is absent.
.
Language=Spanish
Service failed to start because RPLFILES share is absent.
.
Language=Turkish
Service failed to start because RPLFILES share is absent.
.
Language=Chinese
服务启动失败，因为缺少 RPLFILES 共享。
.
Language=Taiwanese
服務無法啟動，因為缺少 RPLFILES 共用。
.

MessageId=2614
Severity=Success
Facility=System
SymbolicName=NERR_RplNotRplServer
Language=English
Service failed to start because RPLUSER group is absent.
.
Language=Polish
Uruchomienie usługi nie powiodło się, ponieważ brak grupy RPLFILES.
.
Language=Romanian
Service failed to start because RPLUSER group is absent.
.
Language=Russian
Service failed to start because RPLUSER group is absent.
.
Language=Spanish
Service failed to start because RPLUSER group is absent.
.
Language=Turkish
Service failed to start because RPLUSER group is absent.
.
Language=Chinese
服务启动失败，因为缺少 RPLUSER 组。
.
Language=Taiwanese
服務無法啟動，因為缺少 RPLUSER 群組。
.

MessageId=2615
Severity=Success
Facility=System
SymbolicName=NERR_RplCannotEnum
Language=English
Cannot enumerate service records.
.
Language=Polish
Nie można wyliczyć rekordów usługi.
.
Language=Romanian
Cannot enumerate service records.
.
Language=Russian
Cannot enumerate service records.
.
Language=Spanish
Cannot enumerate service records.
.
Language=Turkish
Cannot enumerate service records.
.
Language=Chinese
无法枚举服务记录。
.
Language=Taiwanese
無法列舉服務記錄。
.

MessageId=2616
Severity=Success
Facility=System
SymbolicName=NERR_RplWkstaInfoCorrupted
Language=English
Workstation record information has been corrupted.
.
Language=Polish
Informacje rekordów stacji roboczej zostały uszkodzone.
.
Language=Romanian
Workstation record information has been corrupted.
.
Language=Russian
Workstation record information has been corrupted.
.
Language=Spanish
Workstation record information has been corrupted.
.
Language=Turkish
Workstation record information has been corrupted.
.
Language=Chinese
工作站记录信息已损坏。
.
Language=Taiwanese
工作站記錄資訊已毀損。
.

MessageId=2617
Severity=Success
Facility=System
SymbolicName=NERR_RplWkstaNotFound
Language=English
Workstation record was not found.
.
Language=Polish
Nie odnaleziono rekordu stacji roboczej.
.
Language=Romanian
Workstation record was not found.
.
Language=Russian
Workstation record was not found.
.
Language=Spanish
Workstation record was not found.
.
Language=Turkish
Workstation record was not found.
.
Language=Chinese
找不到工作站记录。
.
Language=Taiwanese
找不到工作站記錄。
.

MessageId=2618
Severity=Success
Facility=System
SymbolicName=NERR_RplWkstaNameUnavailable
Language=English
Workstation name is in use by some other workstation.
.
Language=Polish
Nazwa stacji roboczej jest używana przez inną stację roboczą.
.
Language=Romanian
Workstation name is in use by some other workstation.
.
Language=Russian
Workstation name is in use by some other workstation.
.
Language=Spanish
Workstation name is in use by some other workstation.
.
Language=Turkish
Workstation name is in use by some other workstation.
.
Language=Chinese
工作站名称已被其他工作站使用。
.
Language=Taiwanese
工作站名稱已被其他工作站使用。
.

MessageId=2619
Severity=Success
Facility=System
SymbolicName=NERR_RplProfileInfoCorrupted
Language=English
Profile record information has been corrupted.
.
Language=Polish
Informacje rekordów profilu zostały uszkodzone.
.
Language=Romanian
Profile record information has been corrupted.
.
Language=Russian
Profile record information has been corrupted.
.
Language=Spanish
Profile record information has been corrupted.
.
Language=Turkish
Profile record information has been corrupted.
.
Language=Chinese
配置文件记录信息已损坏。
.
Language=Taiwanese
設定檔記錄資訊已毀損。
.

MessageId=2620
Severity=Success
Facility=System
SymbolicName=NERR_RplProfileNotFound
Language=English
Profile record was not found.
.
Language=Polish
Nie odnaleziono rekordu profilu.
.
Language=Romanian
Profile record was not found.
.
Language=Russian
Profile record was not found.
.
Language=Spanish
Profile record was not found.
.
Language=Turkish
Profile record was not found.
.
Language=Chinese
找不到配置文件记录。
.
Language=Taiwanese
找不到設定檔記錄。
.

MessageId=2621
Severity=Success
Facility=System
SymbolicName=NERR_RplProfileNameUnavailable
Language=English
Profile name is in use by some other profile.
.
Language=Polish
Nazwa profilu jest używana przez inny profil.
.
Language=Romanian
Profile name is in use by some other profile.
.
Language=Russian
Profile name is in use by some other profile.
.
Language=Spanish
Profile name is in use by some other profile.
.
Language=Turkish
Profile name is in use by some other profile.
.
Language=Chinese
配置文件名称已被其他配置文件使用。
.
Language=Taiwanese
設定檔名稱已被其他設定檔使用。
.

MessageId=2622
Severity=Success
Facility=System
SymbolicName=NERR_RplProfileNotEmpty
Language=English
There are workstations using this profile.
.
Language=Polish
Istnieją stacje robocze używające tego profilu.
.
Language=Romanian
There are workstations using this profile.
.
Language=Russian
There are workstations using this profile.
.
Language=Spanish
There are workstations using this profile.
.
Language=Turkish
There are workstations using this profile.
.
Language=Chinese
有工作站正在使用此配置文件。
.
Language=Taiwanese
有工作站正在使用此設定檔。
.

MessageId=2623
Severity=Success
Facility=System
SymbolicName=NERR_RplConfigInfoCorrupted
Language=English
Configuration record information has been corrupted.
.
Language=Polish
Informacje dotyczące rekordów konfiguracyjnych zostały uszkodzone.
.
Language=Romanian
Configuration record information has been corrupted.
.
Language=Russian
Configuration record information has been corrupted.
.
Language=Spanish
Configuration record information has been corrupted.
.
Language=Turkish
Configuration record information has been corrupted.
.
Language=Chinese
配置记录信息已损坏。
.
Language=Taiwanese
設定記錄資訊已毀損。
.

MessageId=2624
Severity=Success
Facility=System
SymbolicName=NERR_RplConfigNotFound
Language=English
Configuration record was not found.
.
Language=Polish
Nie odnaleziono rekordu konfiguracji.
.
Language=Romanian
Configuration record was not found.
.
Language=Russian
Configuration record was not found.
.
Language=Spanish
Configuration record was not found.
.
Language=Turkish
Configuration record was not found.
.
Language=Chinese
找不到配置记录。
.
Language=Taiwanese
找不到設定記錄。
.

MessageId=2625
Severity=Success
Facility=System
SymbolicName=NERR_RplAdapterInfoCorrupted
Language=English
Adapter id record information has been corrupted.
.
Language=Polish
Informacje dotyczące rekordów identyfikatorów kart zostały uszkodzone.
.
Language=Romanian
Adapter id record information has been corrupted.
.
Language=Russian
Adapter id record information has been corrupted.
.
Language=Spanish
Adapter id record information has been corrupted.
.
Language=Turkish
Adapter id record information has been corrupted.
.
Language=Chinese
适配器 ID 记录信息已损坏。
.
Language=Taiwanese
介面卡 ID 記錄資訊已毀損。
.

MessageId=2626
Severity=Success
Facility=System
SymbolicName=NERR_RplInternal
Language=English
An internal service error has occurred.
.
Language=Polish
Wystąpił wewnętrzny błąd usługi.
.
Language=Romanian
An internal service error has occurred.
.
Language=Russian
An internal service error has occurred.
.
Language=Spanish
An internal service error has occurred.
.
Language=Turkish
An internal service error has occurred.
.
Language=Chinese
发生内部服务错误。
.
Language=Taiwanese
發生內部服務錯誤。
.

MessageId=2627
Severity=Success
Facility=System
SymbolicName=NERR_RplVendorInfoCorrupted
Language=English
Vendor id record information has been corrupted.
.
Language=Polish
Informacje w rekordach identyfikatora producenta zostały uszkodzone.
.
Language=Romanian
Vendor id record information has been corrupted.
.
Language=Russian
Vendor id record information has been corrupted.
.
Language=Spanish
Vendor id record information has been corrupted.
.
Language=Turkish
Vendor id record information has been corrupted.
.
Language=Chinese
供应商 ID 记录信息已损坏。
.
Language=Taiwanese
廠商 ID 記錄資訊已毀損。
.

MessageId=2628
Severity=Success
Facility=System
SymbolicName=NERR_RplBootInfoCorrupted
Language=English
Boot block record information has been corrupted.
.
Language=Polish
Informacje w rekordach bloków rozruchowych zostały uszkodzone.
.
Language=Romanian
Boot block record information has been corrupted.
.
Language=Russian
Boot block record information has been corrupted.
.
Language=Spanish
Boot block record information has been corrupted.
.
Language=Turkish
Boot block record information has been corrupted.
.
Language=Chinese
引导块记录信息已损坏。
.
Language=Taiwanese
開機區塊記錄資訊已毀損。
.

MessageId=2629
Severity=Success
Facility=System
SymbolicName=NERR_RplWkstaNeedsUserAcct
Language=English
The user account for this workstation record is missing.
.
Language=Polish
Brak konta użytkownika dla tego rekordu stacji roboczej.
.
Language=Romanian
The user account for this workstation record is missing.
.
Language=Russian
The user account for this workstation record is missing.
.
Language=Spanish
The user account for this workstation record is missing.
.
Language=Turkish
The user account for this workstation record is missing.
.
Language=Chinese
缺少此工作站记录的用户帐户。
.
Language=Taiwanese
缺少此工作站記錄的使用者帳戶。
.

MessageId=2630
Severity=Success
Facility=System
SymbolicName=NERR_RplNeedsRPLUSERAcct
Language=English
The RPLUSER local group could not be found.
.
Language=Polish
Nie można odnaleźć grupy lokalnej RPLUSER.
.
Language=Romanian
The RPLUSER local group could not be found.
.
Language=Russian
The RPLUSER local group could not be found.
.
Language=Spanish
The RPLUSER local group could not be found.
.
Language=Turkish
The RPLUSER local group could not be found.
.
Language=Chinese
找不到 RPLUSER 本地组。
.
Language=Taiwanese
找不到 RPLUSER 本機群組。
.

MessageId=2631
Severity=Success
Facility=System
SymbolicName=NERR_RplBootNotFound
Language=English
Boot block record was not found.
.
Language=Polish
Nie można odnaleźć rekordu bloku rozruchowego.
.
Language=Romanian
Boot block record was not found.
.
Language=Russian
Boot block record was not found.
.
Language=Spanish
Boot block record was not found.
.
Language=Turkish
Boot block record was not found.
.
Language=Chinese
找不到引导块记录。
.
Language=Taiwanese
找不到開機區塊記錄。
.

MessageId=2632
Severity=Success
Facility=System
SymbolicName=NERR_RplIncompatibleProfile
Language=English
Chosen profile is incompatible with this workstation.
.
Language=Polish
Wybrany profil jest niezgodny z tą stacją roboczą.
.
Language=Romanian
Chosen profile is incompatible with this workstation.
.
Language=Russian
Chosen profile is incompatible with this workstation.
.
Language=Spanish
Chosen profile is incompatible with this workstation.
.
Language=Turkish
Chosen profile is incompatible with this workstation.
.
Language=Chinese
所选配置文件与此工作站不兼容。
.
Language=Taiwanese
所選取的設定檔與此工作站不相容。
.

MessageId=2633
Severity=Success
Facility=System
SymbolicName=NERR_RplAdapterNameUnavailable
Language=English
Chosen network adapter id is in use by some other workstation.
.
Language=Polish
Wybrany identyfikator karty sieciowej jest używany przez inną stacją roboczą.
.
Language=Romanian
Chosen network adapter id is in use by some other workstation.
.
Language=Russian
Chosen network adapter id is in use by some other workstation.
.
Language=Spanish
Chosen network adapter id is in use by some other workstation.
.
Language=Turkish
Chosen network adapter id is in use by some other workstation.
.
Language=Chinese
所选网络适配器 ID 已被其他工作站使用。
.
Language=Taiwanese
所選取的網路介面卡 ID 已被其他工作站使用。
.

MessageId=2634
Severity=Success
Facility=System
SymbolicName=NERR_RplConfigNotEmpty
Language=English
There are profiles using this configuration.
.
Language=Polish
Istnieją profile korzystające z tej konfiguracji.
.
Language=Romanian
There are profiles using this configuration.
.
Language=Russian
There are profiles using this configuration.
.
Language=Spanish
There are profiles using this configuration.
.
Language=Turkish
There are profiles using this configuration.
.
Language=Chinese
有配置文件正在使用此配置。
.
Language=Taiwanese
有設定檔正在使用此設定。
.

MessageId=2635
Severity=Success
Facility=System
SymbolicName=NERR_RplBootInUse
Language=English
There are workstations, profiles or configurations using this boot block.
.
Language=Polish
Istnieją stacje robocze, profile lub konfiguracje korzystające z tego bloku rozruchowego.
.
Language=Romanian
There are workstations, profiles or configurations using this boot block.
.
Language=Russian
There are workstations, profiles or configurations using this boot block.
.
Language=Spanish
There are workstations, profiles or configurations using this boot block.
.
Language=Turkish
There are workstations, profiles or configurations using this boot block.
.
Language=Chinese
有工作站、配置文件或配置正在使用此引导块。
.
Language=Taiwanese
有工作站、設定檔或設定正在使用此開機區塊。
.

MessageId=2636
Severity=Success
Facility=System
SymbolicName=NERR_RplBackupDatabase
Language=English
Service failed to backup Remoteboot database.
.
Language=Polish
Zapisanie kopii zapasowej zdalnej bazy danych przez usługę nie powiodło się.
.
Language=Romanian
Service failed to backup Remoteboot database.
.
Language=Russian
Service failed to backup Remoteboot database.
.
Language=Spanish
Service failed to backup Remoteboot database.
.
Language=Turkish
Service failed to backup Remoteboot database.
.
Language=Chinese
服务备份远程启动数据库失败。
.
Language=Taiwanese
服務無法備份遠端啟動資料庫。
.

MessageId=2637
Severity=Success
Facility=System
SymbolicName=NERR_RplAdapterNotFound
Language=English
Adapter record was not found.
.
Language=Polish
Nie odnaleziono rekordu karty.
.
Language=Romanian
Adapter record was not found.
.
Language=Russian
Adapter record was not found.
.
Language=Spanish
Adapter record was not found.
.
Language=Turkish
Adapter record was not found.
.
Language=Chinese
找不到适配器记录。
.
Language=Taiwanese
找不到介面卡記錄。
.

MessageId=2638
Severity=Success
Facility=System
SymbolicName=NERR_RplVendorNotFound
Language=English
Vendor record was not found.
.
Language=Polish
Nie odnaleziono rekordu producenta.
.
Language=Romanian
Vendor record was not found.
.
Language=Russian
Vendor record was not found.
.
Language=Spanish
Vendor record was not found.
.
Language=Turkish
Vendor record was not found.
.
Language=Chinese
找不到供应商记录。
.
Language=Taiwanese
找不到廠商記錄。
.

MessageId=2639
Severity=Success
Facility=System
SymbolicName=NERR_RplVendorNameUnavailable
Language=English
Vendor name is in use by some other vendor record.
.
Language=Polish
Nazwa producenta jest używana w innym rekordzie producenta.
.
Language=Romanian
Vendor name is in use by some other vendor record.
.
Language=Russian
Vendor name is in use by some other vendor record.
.
Language=Spanish
Vendor name is in use by some other vendor record.
.
Language=Turkish
Vendor name is in use by some other vendor record.
.
Language=Chinese
供应商名称已被其他供应商记录使用。
.
Language=Taiwanese
廠商名稱已被其他廠商記錄使用。
.

MessageId=2640
Severity=Success
Facility=System
SymbolicName=NERR_RplBootNameUnavailable
Language=English
(boot name, vendor id) is in use by some other boot block record.
.
Language=Polish
(nazwa rozruchu, identyfikator producenta) jest w użyciu w innym rekordzie bloku rozruchowego.
.
Language=Romanian
(boot name, vendor id) is in use by some other boot block record.
.
Language=Russian
(boot name, vendor id) is in use by some other boot block record.
.
Language=Spanish
(boot name, vendor id) is in use by some other boot block record.
.
Language=Turkish
(boot name, vendor id) is in use by some other boot block record.
.
Language=Chinese
(引导名称，供应商 ID) 已被其他引导块记录使用。
.
Language=Taiwanese
(開機名稱，廠商 ID) 已被其他開機區塊記錄使用。
.

MessageId=2641
Severity=Success
Facility=System
SymbolicName=NERR_RplConfigNameUnavailable
Language=English
Configuration name is in use by some other configuration.
.
Language=Polish
Nazwa konfiguracji jest używana przez inną konfigurację.
.
Language=Romanian
Configuration name is in use by some other configuration.
.
Language=Russian
Configuration name is in use by some other configuration.
.
Language=Spanish
Configuration name is in use by some other configuration.
.
Language=Turkish
Configuration name is in use by some other configuration.
.
Language=Chinese
配置名称已被其他配置使用。
.
Language=Taiwanese
設定名稱已被其他設定使用。
.

MessageId=2660
Severity=Success
Facility=System
SymbolicName=NERR_DfsInternalCorruption
Language=English
The internal database maintained by the DFS service is corrupt
.
Language=Polish
Wewnętrzna baza danych obsługiwana przez usługę DFS jest uszkodzona
.
Language=Romanian
The internal database maintained by the DFS service is corrupt
.
Language=Russian
The internal database maintained by the DFS service is corrupt
.
Language=Spanish
The internal database maintained by the DFS service is corrupt
.
Language=Turkish
The internal database maintained by the DFS service is corrupt
.
Language=Chinese
DFS 服务维护的内部数据库已损坏
.
Language=Taiwanese
DFS 服務維護的內部資料庫已損毀
.

MessageId=2661
Severity=Success
Facility=System
SymbolicName=NERR_DfsVolumeDataCorrupt
Language=English
One of the records in the internal DFS database is corrupt
.
Language=Polish
Jeden z rekordów wewnętrznej bazy danych DFS jest uszkodzony
.
Language=Romanian
One of the records in the internal DFS database is corrupt
.
Language=Russian
One of the records in the internal DFS database is corrupt
.
Language=Spanish
One of the records in the internal DFS database is corrupt
.
Language=Turkish
One of the records in the internal DFS database is corrupt
.
Language=Chinese
内部 DFS 数据库中的一条记录已损坏
.
Language=Taiwanese
內部 DFS 資料庫中的其中一筆記錄已損毀
.

MessageId=2662
Severity=Success
Facility=System
SymbolicName=NERR_DfsNoSuchVolume
Language=English
There is no DFS name whose entry path matches the input Entry Path
.
Language=Polish
Nie ma nazwy systemu plików DFS o ścieżce wejściowej, która pasowałaby do ścieżki wprowadzonej
.
Language=Romanian
There is no DFS name whose entry path matches the input Entry Path
.
Language=Russian
There is no DFS name whose entry path matches the input Entry Path
.
Language=Spanish
There is no DFS name whose entry path matches the input Entry Path
.
Language=Turkish
There is no DFS name whose entry path matches the input Entry Path
.
Language=Chinese
没有入口路径与输入的入口路径匹配的 DFS 名称
.
Language=Taiwanese
沒有進入路徑與輸入的進入路徑相符的 DFS 名稱
.

MessageId=2663
Severity=Success
Facility=System
SymbolicName=NERR_DfsVolumeAlreadyExists
Language=English
A root or link with the given name already exists
.
Language=Polish
Katalog główny lub łącze o podanej nazwie już istnieje
.
Language=Romanian
A root or link with the given name already exists
.
Language=Russian
A root or link with the given name already exists
.
Language=Spanish
A root or link with the given name already exists
.
Language=Turkish
A root or link with the given name already exists
.
Language=Chinese
具有指定名称的根或链接已存在
.
Language=Taiwanese
具有指定名稱的根或連結已存在
.

MessageId=2664
Severity=Success
Facility=System
SymbolicName=NERR_DfsAlreadyShared
Language=English
The server share specified is already shared in the DFS
.
Language=Polish
Podany udział serwera jest już udostępniony w usłudze DFS
.
Language=Romanian
The server share specified is already shared in the DFS
.
Language=Russian
The server share specified is already shared in the DFS
.
Language=Spanish
The server share specified is already shared in the DFS
.
Language=Turkish
The server share specified is already shared in the DFS
.
Language=Chinese
指定的服务器共享已在 DFS 中共享
.
Language=Taiwanese
指定的伺服器共用已在 DFS 中共用
.

MessageId=2665
Severity=Success
Facility=System
SymbolicName=NERR_DfsNoSuchShare
Language=English
The indicated server share does not support the indicated DFS namespace
.
Language=Polish
Wskazany udział serwera nie obsługuje wskazanego obszaru nazw systemu plików DFS
.
Language=Romanian
The indicated server share does not support the indicated DFS namespace
.
Language=Russian
The indicated server share does not support the indicated DFS namespace
.
Language=Spanish
The indicated server share does not support the indicated DFS namespace
.
Language=Turkish
The indicated server share does not support the indicated DFS namespace
.
Language=Chinese
指定的服务器共享不支持指定的 DFS 命名空间
.
Language=Taiwanese
指定的伺服器共用不支援指定的 DFS 命名空間
.

MessageId=2666
Severity=Success
Facility=System
SymbolicName=NERR_DfsNotALeafVolume
Language=English
The operation is not valid on this portion of the namespace
.
Language=Polish
Ta operacja nie jest prawidłowa dla tej części obszaru nazw
.
Language=Romanian
The operation is not valid on this portion of the namespace
.
Language=Russian
The operation is not valid on this portion of the namespace
.
Language=Spanish
The operation is not valid on this portion of the namespace
.
Language=Turkish
The operation is not valid on this portion of the namespace
.
Language=Chinese
此操作在命名空间的这一部分无效
.
Language=Taiwanese
此作業在命名空間的這一部分無效
.

MessageId=2667
Severity=Success
Facility=System
SymbolicName=NERR_DfsLeafVolume
Language=English
The operation is not valid on this portion of the namespace
.
Language=Polish
Ta operacja nie jest prawidłowa dla tej części obszaru nazw
.
Language=Romanian
The operation is not valid on this portion of the namespace
.
Language=Russian
The operation is not valid on this portion of the namespace
.
Language=Spanish
The operation is not valid on this portion of the namespace
.
Language=Turkish
The operation is not valid on this portion of the namespace
.
Language=Chinese
此操作在命名空间的这一部分无效
.
Language=Taiwanese
此作業在命名空間的這一部分無效
.

MessageId=2668
Severity=Success
Facility=System
SymbolicName=NERR_DfsVolumeHasMultipleServers
Language=English
The operation is ambiguous because the link has multiple servers
.
Language=Polish
Ta operacja jest niejednoznaczna, ponieważ to łącze dotyczy kilku serwerów
.
Language=Romanian
The operation is ambiguous because the link has multiple servers
.
Language=Russian
The operation is ambiguous because the link has multiple servers
.
Language=Spanish
The operation is ambiguous because the link has multiple servers
.
Language=Turkish
The operation is ambiguous because the link has multiple servers
.
Language=Chinese
因为链接有多个服务器，所以该操作不明确
.
Language=Taiwanese
因為該連結有多部伺服器，所以此作業不明確
.

MessageId=2669
Severity=Success
Facility=System
SymbolicName=NERR_DfsCantCreateJunctionPoint
Language=English
Unable to create a link
.
Language=Polish
Nie można utworzyć łącza
.
Language=Romanian
Unable to create a link
.
Language=Russian
Unable to create a link
.
Language=Spanish
Unable to create a link
.
Language=Turkish
Unable to create a link
.
Language=Chinese
无法创建链接
.
Language=Taiwanese
無法建立連結
.

MessageId=2670
Severity=Success
Facility=System
SymbolicName=NERR_DfsServerNotDfsAware
Language=English
The server is not DFS Aware
.
Language=Polish
Ten serwer nie rozpoznaje usługi DFS
.
Language=Romanian
The server is not DFS Aware
.
Language=Russian
The server is not DFS Aware
.
Language=Spanish
The server is not DFS Aware
.
Language=Turkish
The server is not DFS Aware
.
Language=Chinese
服务器无法识别 DFS
.
Language=Taiwanese
伺服器無法識別 DFS
.

MessageId=2671
Severity=Success
Facility=System
SymbolicName=NERR_DfsBadRenamePath
Language=English
The specified rename target path is invalid
.
Language=Polish
Ścieżka docelowa podana dla operacji zmiany nazwy nie jest prawidłowa
.
Language=Romanian
The specified rename target path is invalid
.
Language=Russian
The specified rename target path is invalid
.
Language=Spanish
The specified rename target path is invalid
.
Language=Turkish
The specified rename target path is invalid
.
Language=Chinese
指定的重命名目标路径无效
.
Language=Taiwanese
指定的重新命名目標路徑無效
.

MessageId=2672
Severity=Success
Facility=System
SymbolicName=NERR_DfsVolumeIsOffline
Language=English
The specified DFS link is offline
.
Language=Polish
Określone łącze systemu plików DFS jest w trybie offline
.
Language=Romanian
The specified DFS link is offline
.
Language=Russian
The specified DFS link is offline
.
Language=Spanish
The specified DFS link is offline
.
Language=Turkish
The specified DFS link is offline
.
Language=Chinese
指定的 DFS 链接处于脱机状态
.
Language=Taiwanese
指定的 DFS 連結處於離線狀態
.

MessageId=2673
Severity=Success
Facility=System
SymbolicName=NERR_DfsNoSuchServer
Language=English
The specified server is not a server for this link
.
Language=Polish
Określony serwer nie jest serwerem tego łącza
.
Language=Romanian
The specified server is not a server for this link
.
Language=Russian
The specified server is not a server for this link
.
Language=Spanish
The specified server is not a server for this link
.
Language=Turkish
The specified server is not a server for this link
.
Language=Chinese
指定的服务器不是此链接的服务器
.
Language=Taiwanese
指定的伺服器不是此連結的伺服器
.

MessageId=2674
Severity=Success
Facility=System
SymbolicName=NERR_DfsCyclicalName
Language=English
A cycle in the DFS name was detected
.
Language=Polish
Wykryto cykl w nazwie DFS
.
Language=Romanian
A cycle in the DFS name was detected
.
Language=Russian
A cycle in the DFS name was detected
.
Language=Spanish
A cycle in the DFS name was detected
.
Language=Turkish
A cycle in the DFS name was detected
.
Language=Chinese
检测到 DFS 名称中存在循环
.
Language=Taiwanese
偵測到 DFS 名稱中存在循環
.

MessageId=2675
Severity=Success
Facility=System
SymbolicName=NERR_DfsNotSupportedInServerDfs
Language=English
The operation is not supported on a server-based DFS
.
Language=Polish
Operacja nie jest obsługiwana na DFS opartym na serwerze
.
Language=Romanian
The operation is not supported on a server-based DFS
.
Language=Russian
The operation is not supported on a server-based DFS
.
Language=Spanish
The operation is not supported on a server-based DFS
.
Language=Turkish
The operation is not supported on a server-based DFS
.
Language=Chinese
基于服务器的 DFS 不支持此操作
.
Language=Taiwanese
以伺服器為基礎的 DFS 不支援此作業
.

MessageId=2676
Severity=Success
Facility=System
SymbolicName=NERR_DfsDuplicateService
Language=English
This link is already supported by the specified server-share
.
Language=Polish
To łącze jest już obsługiwane przez określony udział serwera
.
Language=Romanian
This link is already supported by the specified server-share
.
Language=Russian
This link is already supported by the specified server-share
.
Language=Spanish
This link is already supported by the specified server-share
.
Language=Turkish
This link is already supported by the specified server-share
.
Language=Chinese
指定的服务器共享已支持此链接
.
Language=Taiwanese
指定的伺服器共用已支援此連結
.

MessageId=2677
Severity=Success
Facility=System
SymbolicName=NERR_DfsCantRemoveLastServerShare
Language=English
Can't remove the last server-share supporting this root or link
.
Language=Polish
Nie można usunąć ostatniego udziału serwera obsługującego ten katalog główny lub łącze
.
Language=Romanian
Can't remove the last server-share supporting this root or link
.
Language=Russian
Can't remove the last server-share supporting this root or link
.
Language=Spanish
Can't remove the last server-share supporting this root or link
.
Language=Turkish
Can't remove the last server-share supporting this root or link
.
Language=Chinese
无法删除支持此根或链接的最后一个服务器共享
.
Language=Taiwanese
無法移除支援此根或連結的最後一個伺服器共用
.

MessageId=2678
Severity=Success
Facility=System
SymbolicName=NERR_DfsVolumeIsInterDfs
Language=English
The operation is not supported for an Inter-DFS link
.
Language=Polish
Operacja nie jest obsługiwana dla wewnętrznego łącza systemu plików DFS
.
Language=Romanian
The operation is not supported for an Inter-DFS link
.
Language=Russian
The operation is not supported for an Inter-DFS link
.
Language=Spanish
The operation is not supported for an Inter-DFS link
.
Language=Turkish
The operation is not supported for an Inter-DFS link
.
Language=Chinese
DFS 间链接不支持此操作
.
Language=Taiwanese
DFS 間連結不支援此作業
.

MessageId=2679
Severity=Success
Facility=System
SymbolicName=NERR_DfsInconsistent
Language=English
The internal state of the DFS Service has become inconsistent
.
Language=Polish
Stan wewnętrzny usługi DFS stał się niespójny
.
Language=Romanian
The internal state of the DFS Service has become inconsistent
.
Language=Russian
The internal state of the DFS Service has become inconsistent
.
Language=Spanish
The internal state of the DFS Service has become inconsistent
.
Language=Turkish
The internal state of the DFS Service has become inconsistent
.
Language=Chinese
DFS 服务的内部状态已变得不一致
.
Language=Taiwanese
DFS 服務的內部狀態已變成不一致
.

MessageId=2680
Severity=Success
Facility=System
SymbolicName=NERR_DfsServerUpgraded
Language=English
The DFS Service has been installed on the specified server
.
Language=Polish
Usługa DFS została zainstalowana na podanym serwerze
.
Language=Romanian
The DFS Service has been installed on the specified server
.
Language=Russian
The DFS Service has been installed on the specified server
.
Language=Spanish
The DFS Service has been installed on the specified server
.
Language=Turkish
The DFS Service has been installed on the specified server
.
Language=Chinese
DFS 服务已安装在指定的服务器上
.
Language=Taiwanese
DFS 服務已安裝在指定的伺服器上
.

MessageId=2681
Severity=Success
Facility=System
SymbolicName=NERR_DfsDataIsIdentical
Language=English
The DFS data being reconciled is identical
.
Language=Polish
Uzgadniane dane systemu plików DFS są identyczne
.
Language=Romanian
The DFS data being reconciled is identical
.
Language=Russian
The DFS data being reconciled is identical
.
Language=Spanish
The DFS data being reconciled is identical
.
Language=Turkish
The DFS data being reconciled is identical
.
Language=Chinese
正在协调的 DFS 数据相同
.
Language=Taiwanese
正在協調的 DFS 資料相同
.

MessageId=2682
Severity=Success
Facility=System
SymbolicName=NERR_DfsCantRemoveDfsRoot
Language=English
The DFS root cannot be deleted - Uninstall DFS if required
.
Language=Polish
Nie można usunąć katalogu głównego systemu plików DFS - w razie potrzeby odinstaluj system plików DFS
.
Language=Romanian
The DFS root cannot be deleted - Uninstall DFS if required
.
Language=Russian
The DFS root cannot be deleted - Uninstall DFS if required
.
Language=Spanish
The DFS root cannot be deleted - Uninstall DFS if required
.
Language=Turkish
The DFS root cannot be deleted - Uninstall DFS if required
.
Language=Chinese
无法删除 DFS 根 - 如有需要，请卸载 DFS
.
Language=Taiwanese
無法刪除 DFS 根 - 如有需要，請解除安裝 DFS
.

MessageId=2683
Severity=Success
Facility=System
SymbolicName=NERR_DfsChildOrParentInDfs
Language=English
A child or parent directory of the share is already in a DFS
.
Language=Polish
Katalog podrzędny lub nadrzędny udziału jest już w systemie plików DFS
.
Language=Romanian
A child or parent directory of the share is already in a DFS
.
Language=Russian
A child or parent directory of the share is already in a DFS
.
Language=Spanish
A child or parent directory of the share is already in a DFS
.
Language=Turkish
A child or parent directory of the share is already in a DFS
.
Language=Chinese
该共享的子目录或父目录已在 DFS 中
.
Language=Taiwanese
該共用的子目錄或父目錄已在 DFS 中
.

MessageId=2690
Severity=Success
Facility=System
SymbolicName=NERR_DfsInternalError
Language=English
DFS internal error
.
Language=Polish
Błąd wewnętrzny DFS
.
Language=Romanian
DFS internal error
.
Language=Russian
DFS internal error
.
Language=Spanish
DFS internal error
.
Language=Turkish
DFS internal error
.
Language=Chinese
DFS 内部错误
.
Language=Taiwanese
DFS 內部錯誤
.

MessageId=2691
Severity=Success
Facility=System
SymbolicName=NERR_SetupAlreadyJoined
Language=English
This machine is already joined to a domain.
.
Language=Polish
Ten komputer jest już dołączony do domeny.
.
Language=Romanian
This machine is already joined to a domain.
.
Language=Russian
This machine is already joined to a domain.
.
Language=Spanish
This machine is already joined to a domain.
.
Language=Turkish
This machine is already joined to a domain.
.
Language=Chinese
此计算机已加入域。
.
Language=Taiwanese
這部電腦已加入網域。
.

MessageId=2692
Severity=Success
Facility=System
SymbolicName=NERR_SetupNotJoined
Language=English
This machine is not currently joined to a domain.
.
Language=Polish
Ten komputer nie jest obecnie dołączony do domeny.
.
Language=Romanian
This machine is not currently joined to a domain.
.
Language=Russian
This machine is not currently joined to a domain.
.
Language=Spanish
This machine is not currently joined to a domain.
.
Language=Turkish
This machine is not currently joined to a domain.
.
Language=Chinese
此计算机当前未加入域。
.
Language=Taiwanese
這部電腦目前未加入網域。
.

MessageId=2693
Severity=Success
Facility=System
SymbolicName=NERR_SetupDomainController
Language=English
This machine is a domain controller and cannot be unjoined from a domain.
.
Language=Polish
Ten komputer jest kontrolerem domeny i nie może być odłączony od domeny.
.
Language=Romanian
This machine is a domain controller and cannot be unjoined from a domain.
.
Language=Russian
This machine is a domain controller and cannot be unjoined from a domain.
.
Language=Spanish
This machine is a domain controller and cannot be unjoined from a domain.
.
Language=Turkish
This machine is a domain controller and cannot be unjoined from a domain.
.
Language=Chinese
此计算机是域控制器，无法退出域。
.
Language=Taiwanese
這部電腦是網域控制站，無法退出網域。
.

MessageId=2694
Severity=Success
Facility=System
SymbolicName=NERR_DefaultJoinRequired
Language=English
The destination domain controller does not support creating machine accounts in OUs.
.
Language=Polish
Kontroler domeny docelowej nie obsługuje tworzenia kont komputerów w OU.
.
Language=Romanian
The destination domain controller does not support creating machine accounts in OUs.
.
Language=Russian
The destination domain controller does not support creating machine accounts in OUs.
.
Language=Spanish
The destination domain controller does not support creating machine accounts in OUs.
.
Language=Turkish
The destination domain controller does not support creating machine accounts in OUs.
.
Language=Chinese
目标域控制器不支持在组织单位（OU）中创建计算机帐户。
.
Language=Taiwanese
目的網域控制站不支援在組織單位（OU）中建立電腦帳戶。
.

MessageId=2695
Severity=Success
Facility=System
SymbolicName=NERR_InvalidWorkgroupName
Language=English
The specified workgroup name is invalid.
.
Language=Polish
Określona nazwa grupy roboczej jest nieprawidłowa.
.
Language=Romanian
The specified workgroup name is invalid.
.
Language=Russian
The specified workgroup name is invalid.
.
Language=Spanish
The specified workgroup name is invalid.
.
Language=Turkish
The specified workgroup name is invalid.
.
Language=Chinese
指定的工作组名称无效。
.
Language=Taiwanese
指定的工作群組名稱無效。
.

MessageId=2696
Severity=Success
Facility=System
SymbolicName=NERR_NameUsesIncompatibleCodePage
Language=English
The specified computer name is incompatible with the default language used on the domain controller.
.
Language=Polish
Określona nazwa komputera jest niezgodna z językiem domyślnym używanym na kontrolerze domeny.
.
Language=Romanian
The specified computer name is incompatible with the default language used on the domain controller.
.
Language=Russian
The specified computer name is incompatible with the default language used on the domain controller.
.
Language=Spanish
The specified computer name is incompatible with the default language used on the domain controller.
.
Language=Turkish
The specified computer name is incompatible with the default language used on the domain controller.
.
Language=Chinese
指定的计算机名称与域控制器上使用的默认语言不兼容。
.
Language=Taiwanese
指定的電腦名稱與網域控制站上使用的預設語言不相容。
.

MessageId=2697
Severity=Success
Facility=System
SymbolicName=NERR_ComputerAccountNotFound
Language=English
The specified computer account could not be found. Contact an administrator to verify the account is in the domain. If the account has been deleted unjoin, reboot, and rejoin the domain.
.
Language=Polish
Odnalezienie określonego konta komputera było niemożliwe.
.
Language=Romanian
The specified computer account could not be found. Contact an administrator to verify the account is in the domain. If the account has been deleted unjoin, reboot, and rejoin the domain.
.
Language=Russian
The specified computer account could not be found. Contact an administrator to verify the account is in the domain. If the account has been deleted unjoin, reboot, and rejoin the domain.
.
Language=Spanish
The specified computer account could not be found. Contact an administrator to verify the account is in the domain. If the account has been deleted unjoin, reboot, and rejoin the domain.
.
Language=Turkish
The specified computer account could not be found. Contact an administrator to verify the account is in the domain. If the account has been deleted unjoin, reboot, and rejoin the domain.
.
Language=Chinese
找不到指定的计算机帐户。
.
Language=Taiwanese
找不到指定的電腦帳戶。
.

MessageId=2698
Severity=Success
Facility=System
SymbolicName=NERR_PersonalSku
Language=English
This version of LiberNT cannot be joined to a domain.
.
Language=Polish
Tej wersji systemu LiberNT nie można przyłączyć do domeny.
.
Language=Romanian
This version of LiberNT cannot be joined to a domain.
.
Language=Russian
This version of LiberNT cannot be joined to a domain.
.
Language=Spanish
This version of LiberNT cannot be joined to a domain.
.
Language=Turkish
This version of LiberNT cannot be joined to a domain.
.
Language=Chinese
此版本的操作系统无法加入域。
.
Language=Taiwanese
這個版本的作業系統無法加入網域。
.

MessageId=2699
Severity=Success
Facility=System
Language=English
An attempt to resolve the DNS name of a domain controller in the domain being joined has failed.  Please verify this client is configured to reach a DNS server that can resolve DNS names in the target domain. For information about network troubleshooting, see Windows Help.
.
Language=Polish
An attempt to resolve the DNS name of a domain controller in the domain being joined has failed.  Please verify this client is configured to reach a DNS server that can resolve DNS names in the target domain. For information about network troubleshooting, see Windows Help.
.
Language=Romanian
An attempt to resolve the DNS name of a domain controller in the domain being joined has failed.  Please verify this client is configured to reach a DNS server that can resolve DNS names in the target domain. For information about network troubleshooting, see Windows Help.
.
Language=Russian
An attempt to resolve the DNS name of a domain controller in the domain being joined has failed.  Please verify this client is configured to reach a DNS server that can resolve DNS names in the target domain. For information about network troubleshooting, see Windows Help.
.
Language=Spanish
An attempt to resolve the DNS name of a domain controller in the domain being joined has failed.  Please verify this client is configured to reach a DNS server that can resolve DNS names in the target domain. For information about network troubleshooting, see Windows Help.
.
Language=Turkish
An attempt to resolve the DNS name of a domain controller in the domain being joined has failed.  Please verify this client is configured to reach a DNS server that can resolve DNS names in the target domain. For information about network troubleshooting, see Windows Help.
.
Language=Chinese
An attempt to resolve the DNS name of a domain controller in the domain being joined has failed.  Please verify this client is configured to reach a DNS server that can resolve DNS names in the target domain. For information about network troubleshooting, see Windows Help.
.
Language=Taiwanese
An attempt to resolve the DNS name of a domain controller in the domain being joined has failed.  Please verify this client is configured to reach a DNS server that can resolve DNS names in the target domain. For information about network troubleshooting, see Windows Help.
.

MessageId=2700
Severity=Success
Facility=System
Language=English
This device is joined to Azure AD. To join an Active Directory domain, you must first go to settings and choose to disconnect your device from your work or school.
.
Language=Polish
This device is joined to Azure AD. To join an Active Directory domain, you must first go to settings and choose to disconnect your device from your work or school.
.
Language=Romanian
This device is joined to Azure AD. To join an Active Directory domain, you must first go to settings and choose to disconnect your device from your work or school.
.
Language=Russian
This device is joined to Azure AD. To join an Active Directory domain, you must first go to settings and choose to disconnect your device from your work or school.
.
Language=Spanish
This device is joined to Azure AD. To join an Active Directory domain, you must first go to settings and choose to disconnect your device from your work or school.
.
Language=Turkish
This device is joined to Azure AD. To join an Active Directory domain, you must first go to settings and choose to disconnect your device from your work or school.
.
Language=Chinese
This device is joined to Azure AD. To join an Active Directory domain, you must first go to settings and choose to disconnect your device from your work or school.
.
Language=Taiwanese
This device is joined to Azure AD. To join an Active Directory domain, you must first go to settings and choose to disconnect your device from your work or school.
.

MessageId=2701
Severity=Success
Facility=System
SymbolicName=NERR_PasswordMustChange
Language=English
Password must change at next logon
.
Language=Polish
Hasło musi zostać zmienione przy następnym logowaniu
.
Language=Romanian
Password must change at next logon
.
Language=Russian
Password must change at next logon
.
Language=Spanish
Password must change at next logon
.
Language=Turkish
Password must change at next logon
.
Language=Chinese
下次登录时必须更改密码
.
Language=Taiwanese
下次登入時必須變更密碼
.

MessageId=2702
Severity=Success
Facility=System
SymbolicName=NERR_AccountLockedOut
Language=English
Account is locked out
.
Language=Polish
Konto jest zablokowane
.
Language=Romanian
Account is locked out
.
Language=Russian
Account is locked out
.
Language=Spanish
Account is locked out
.
Language=Turkish
Account is locked out
.
Language=Chinese
帐户已锁定
.
Language=Taiwanese
帳戶已鎖定
.

MessageId=2703
Severity=Success
Facility=System
SymbolicName=NERR_PasswordTooLong
Language=English
Password is too long
.
Language=Polish
Hasło jest za długie
.
Language=Romanian
Password is too long
.
Language=Russian
Password is too long
.
Language=Spanish
Password is too long
.
Language=Turkish
Password is too long
.
Language=Chinese
密码太长
.
Language=Taiwanese
密碼太長
.

MessageId=2704
Severity=Success
Facility=System
SymbolicName=NERR_PasswordNotComplexEnough
Language=English
Password doesn't meet the complexity policy
.
Language=Polish
Hasło nie spełnia zasady złożoności
.
Language=Romanian
Password doesn't meet the complexity policy
.
Language=Russian
Password doesn't meet the complexity policy
.
Language=Spanish
Password doesn't meet the complexity policy
.
Language=Turkish
Password doesn't meet the complexity policy
.
Language=Chinese
密码不符合复杂性策略
.
Language=Taiwanese
密碼不符合複雜性原則
.

MessageId=2705
Severity=Success
Facility=System
SymbolicName=NERR_PasswordFilterError
Language=English
Password doesn't meet the requirements of the filter dll's
.
Language=Polish
Hasło nie spełnia wymagań biblioteki dll filtra
.
Language=Romanian
Password doesn't meet the requirements of the filter dll's
.
Language=Russian
Password doesn't meet the requirements of the filter dll's
.
Language=Spanish
Password doesn't meet the requirements of the filter dll's
.
Language=Turkish
Password doesn't meet the requirements of the filter dll's
.
Language=Chinese
密码不符合筛选器 DLL 的要求
.
Language=Taiwanese
密碼不符合篩選器 DLL 的需求
.

MessageId=2709
Severity=Success
Facility=System
Language=English
Offline join completion information was not found.
.
Language=Polish
Offline join completion information was not found.
.
Language=Romanian
Offline join completion information was not found.
.
Language=Russian
Offline join completion information was not found.
.
Language=Spanish
Offline join completion information was not found.
.
Language=Turkish
Offline join completion information was not found.
.
Language=Chinese
Offline join completion information was not found.
.
Language=Taiwanese
Offline join completion information was not found.
.

MessageId=2710
Severity=Success
Facility=System
Language=English
The offline join completion information was bad.
.
Language=Polish
The offline join completion information was bad.
.
Language=Romanian
The offline join completion information was bad.
.
Language=Russian
The offline join completion information was bad.
.
Language=Spanish
The offline join completion information was bad.
.
Language=Turkish
The offline join completion information was bad.
.
Language=Chinese
The offline join completion information was bad.
.
Language=Taiwanese
The offline join completion information was bad.
.

MessageId=2711
Severity=Success
Facility=System
Language=English
Unable to create offline join information. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Polish
Unable to create offline join information. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Romanian
Unable to create offline join information. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Russian
Unable to create offline join information. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Spanish
Unable to create offline join information. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Turkish
Unable to create offline join information. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Chinese
Unable to create offline join information. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Taiwanese
Unable to create offline join information. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.

MessageId=2712
Severity=Success
Facility=System
Language=English
The domain join info being saved was incomplete or bad.
.
Language=Polish
The domain join info being saved was incomplete or bad.
.
Language=Romanian
The domain join info being saved was incomplete or bad.
.
Language=Russian
The domain join info being saved was incomplete or bad.
.
Language=Spanish
The domain join info being saved was incomplete or bad.
.
Language=Turkish
The domain join info being saved was incomplete or bad.
.
Language=Chinese
The domain join info being saved was incomplete or bad.
.
Language=Taiwanese
The domain join info being saved was incomplete or bad.
.

MessageId=2713
Severity=Success
Facility=System
Language=English
Offline join operation successfully completed but a restart is needed.
.
Language=Polish
Offline join operation successfully completed but a restart is needed.
.
Language=Romanian
Offline join operation successfully completed but a restart is needed.
.
Language=Russian
Offline join operation successfully completed but a restart is needed.
.
Language=Spanish
Offline join operation successfully completed but a restart is needed.
.
Language=Turkish
Offline join operation successfully completed but a restart is needed.
.
Language=Chinese
Offline join operation successfully completed but a restart is needed.
.
Language=Taiwanese
Offline join operation successfully completed but a restart is needed.
.

MessageId=2714
Severity=Success
Facility=System
Language=English
There was no offline join operation pending.
.
Language=Polish
There was no offline join operation pending.
.
Language=Romanian
There was no offline join operation pending.
.
Language=Russian
There was no offline join operation pending.
.
Language=Spanish
There was no offline join operation pending.
.
Language=Turkish
There was no offline join operation pending.
.
Language=Chinese
There was no offline join operation pending.
.
Language=Taiwanese
There was no offline join operation pending.
.

MessageId=2715
Severity=Success
Facility=System
Language=English
Unable to set one or more requested machine or domain name values on the local computer.
.
Language=Polish
Unable to set one or more requested machine or domain name values on the local computer.
.
Language=Romanian
Unable to set one or more requested machine or domain name values on the local computer.
.
Language=Russian
Unable to set one or more requested machine or domain name values on the local computer.
.
Language=Spanish
Unable to set one or more requested machine or domain name values on the local computer.
.
Language=Turkish
Unable to set one or more requested machine or domain name values on the local computer.
.
Language=Chinese
Unable to set one or more requested machine or domain name values on the local computer.
.
Language=Taiwanese
Unable to set one or more requested machine or domain name values on the local computer.
.

MessageId=2716
Severity=Success
Facility=System
Language=English
Could not verify the current machine's hostname against the saved value in the join completion information.
.
Language=Polish
Could not verify the current machine's hostname against the saved value in the join completion information.
.
Language=Romanian
Could not verify the current machine's hostname against the saved value in the join completion information.
.
Language=Russian
Could not verify the current machine's hostname against the saved value in the join completion information.
.
Language=Spanish
Could not verify the current machine's hostname against the saved value in the join completion information.
.
Language=Turkish
Could not verify the current machine's hostname against the saved value in the join completion information.
.
Language=Chinese
Could not verify the current machine's hostname against the saved value in the join completion information.
.
Language=Taiwanese
Could not verify the current machine's hostname against the saved value in the join completion information.
.

MessageId=2717
Severity=Success
Facility=System
Language=English
Unable to load the specified offline registry hive. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Polish
Unable to load the specified offline registry hive. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Romanian
Unable to load the specified offline registry hive. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Russian
Unable to load the specified offline registry hive. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Spanish
Unable to load the specified offline registry hive. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Turkish
Unable to load the specified offline registry hive. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Chinese
Unable to load the specified offline registry hive. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.
Language=Taiwanese
Unable to load the specified offline registry hive. Please ensure you have access to the specified path location and permissions to modify its contents. Running as an elevated administrator may be required.
.

MessageId=2718
Severity=Success
Facility=System
Language=English
The minimum session security requirements for this operation were not met.
.
Language=Polish
The minimum session security requirements for this operation were not met.
.
Language=Romanian
The minimum session security requirements for this operation were not met.
.
Language=Russian
The minimum session security requirements for this operation were not met.
.
Language=Spanish
The minimum session security requirements for this operation were not met.
.
Language=Turkish
The minimum session security requirements for this operation were not met.
.
Language=Chinese
The minimum session security requirements for this operation were not met.
.
Language=Taiwanese
The minimum session security requirements for this operation were not met.
.

MessageId=2719
Severity=Success
Facility=System
Language=English
Computer account provisioning blob version is not supported.
.
Language=Polish
Computer account provisioning blob version is not supported.
.
Language=Romanian
Computer account provisioning blob version is not supported.
.
Language=Russian
Computer account provisioning blob version is not supported.
.
Language=Spanish
Computer account provisioning blob version is not supported.
.
Language=Turkish
Computer account provisioning blob version is not supported.
.
Language=Chinese
Computer account provisioning blob version is not supported.
.
Language=Taiwanese
Computer account provisioning blob version is not supported.
.

MessageId=2720
Severity=Success
Facility=System
Language=English
The specified domain controller does not meet the version requirement for this operation. Please select a domain controller capable of issuing claims.
.
Language=Polish
The specified domain controller does not meet the version requirement for this operation. Please select a domain controller capable of issuing claims.
.
Language=Romanian
The specified domain controller does not meet the version requirement for this operation. Please select a domain controller capable of issuing claims.
.
Language=Russian
The specified domain controller does not meet the version requirement for this operation. Please select a domain controller capable of issuing claims.
.
Language=Spanish
The specified domain controller does not meet the version requirement for this operation. Please select a domain controller capable of issuing claims.
.
Language=Turkish
The specified domain controller does not meet the version requirement for this operation. Please select a domain controller capable of issuing claims.
.
Language=Chinese
The specified domain controller does not meet the version requirement for this operation. Please select a domain controller capable of issuing claims.
.
Language=Taiwanese
The specified domain controller does not meet the version requirement for this operation. Please select a domain controller capable of issuing claims.
.

MessageId=2721
Severity=Success
Facility=System
Language=English
This operation requires a domain controller which supports LDAP. Please select an LDAP-capable domain controller.
.
Language=Polish
This operation requires a domain controller which supports LDAP. Please select an LDAP-capable domain controller.
.
Language=Romanian
This operation requires a domain controller which supports LDAP. Please select an LDAP-capable domain controller.
.
Language=Russian
This operation requires a domain controller which supports LDAP. Please select an LDAP-capable domain controller.
.
Language=Spanish
This operation requires a domain controller which supports LDAP. Please select an LDAP-capable domain controller.
.
Language=Turkish
This operation requires a domain controller which supports LDAP. Please select an LDAP-capable domain controller.
.
Language=Chinese
This operation requires a domain controller which supports LDAP. Please select an LDAP-capable domain controller.
.
Language=Taiwanese
This operation requires a domain controller which supports LDAP. Please select an LDAP-capable domain controller.
.

MessageId=2722
Severity=Success
Facility=System
Language=English
A domain controller which meets the version requirement for this operation could not be located. Please ensure that a domain controller capable of issuing claims is available.
.
Language=Polish
A domain controller which meets the version requirement for this operation could not be located. Please ensure that a domain controller capable of issuing claims is available.
.
Language=Romanian
A domain controller which meets the version requirement for this operation could not be located. Please ensure that a domain controller capable of issuing claims is available.
.
Language=Russian
A domain controller which meets the version requirement for this operation could not be located. Please ensure that a domain controller capable of issuing claims is available.
.
Language=Spanish
A domain controller which meets the version requirement for this operation could not be located. Please ensure that a domain controller capable of issuing claims is available.
.
Language=Turkish
A domain controller which meets the version requirement for this operation could not be located. Please ensure that a domain controller capable of issuing claims is available.
.
Language=Chinese
A domain controller which meets the version requirement for this operation could not be located. Please ensure that a domain controller capable of issuing claims is available.
.
Language=Taiwanese
A domain controller which meets the version requirement for this operation could not be located. Please ensure that a domain controller capable of issuing claims is available.
.

MessageId=2723
Severity=Success
Facility=System
Language=English
The Windows version of the specified image does not support provisioning.
.
Language=Polish
The Windows version of the specified image does not support provisioning.
.
Language=Romanian
The Windows version of the specified image does not support provisioning.
.
Language=Russian
The Windows version of the specified image does not support provisioning.
.
Language=Spanish
The Windows version of the specified image does not support provisioning.
.
Language=Turkish
The Windows version of the specified image does not support provisioning.
.
Language=Chinese
The Windows version of the specified image does not support provisioning.
.
Language=Taiwanese
The Windows version of the specified image does not support provisioning.
.

MessageId=2724
Severity=Success
Facility=System
Language=English
The machine name is blocked from joining the domain.
.
Language=Polish
The machine name is blocked from joining the domain.
.
Language=Romanian
The machine name is blocked from joining the domain.
.
Language=Russian
The machine name is blocked from joining the domain.
.
Language=Spanish
The machine name is blocked from joining the domain.
.
Language=Turkish
The machine name is blocked from joining the domain.
.
Language=Chinese
The machine name is blocked from joining the domain.
.
Language=Taiwanese
The machine name is blocked from joining the domain.
.

MessageId=2725
Severity=Success
Facility=System
Language=English
The domain controller does not meet the version requirement for this operation. See http://go.microsoft.com/fwlink/?LinkId=294288 for more information.
.
Language=Polish
The domain controller does not meet the version requirement for this operation. See http://go.microsoft.com/fwlink/?LinkId=294288 for more information.
.
Language=Romanian
The domain controller does not meet the version requirement for this operation. See http://go.microsoft.com/fwlink/?LinkId=294288 for more information.
.
Language=Russian
The domain controller does not meet the version requirement for this operation. See http://go.microsoft.com/fwlink/?LinkId=294288 for more information.
.
Language=Spanish
The domain controller does not meet the version requirement for this operation. See http://go.microsoft.com/fwlink/?LinkId=294288 for more information.
.
Language=Turkish
The domain controller does not meet the version requirement for this operation. See http://go.microsoft.com/fwlink/?LinkId=294288 for more information.
.
Language=Chinese
The domain controller does not meet the version requirement for this operation. See http://go.microsoft.com/fwlink/?LinkId=294288 for more information.
.
Language=Taiwanese
The domain controller does not meet the version requirement for this operation. See http://go.microsoft.com/fwlink/?LinkId=294288 for more information.
.

MessageId=2726
Severity=Success
Facility=System
Language=English
The local machine does not allow querying of LSA secrets in plain-text.
.
Language=Polish
The local machine does not allow querying of LSA secrets in plain-text.
.
Language=Romanian
The local machine does not allow querying of LSA secrets in plain-text.
.
Language=Russian
The local machine does not allow querying of LSA secrets in plain-text.
.
Language=Spanish
The local machine does not allow querying of LSA secrets in plain-text.
.
Language=Turkish
The local machine does not allow querying of LSA secrets in plain-text.
.
Language=Chinese
The local machine does not allow querying of LSA secrets in plain-text.
.
Language=Taiwanese
The local machine does not allow querying of LSA secrets in plain-text.
.

MessageId=2727
Severity=Success
Facility=System
Language=English
Unable to leave the Azure AD domain that this machine is joined to. Check the event log for detailed error information.
.
Language=Polish
Unable to leave the Azure AD domain that this machine is joined to. Check the event log for detailed error information.
.
Language=Romanian
Unable to leave the Azure AD domain that this machine is joined to. Check the event log for detailed error information.
.
Language=Russian
Unable to leave the Azure AD domain that this machine is joined to. Check the event log for detailed error information.
.
Language=Spanish
Unable to leave the Azure AD domain that this machine is joined to. Check the event log for detailed error information.
.
Language=Turkish
Unable to leave the Azure AD domain that this machine is joined to. Check the event log for detailed error information.
.
Language=Chinese
Unable to leave the Azure AD domain that this machine is joined to. Check the event log for detailed error information.
.
Language=Taiwanese
Unable to leave the Azure AD domain that this machine is joined to. Check the event log for detailed error information.
.

MessageId=2728
Severity=Success
Facility=System
Language=English
The host name could not be updated in the cloud directory. The event log has the details.
.
Language=Polish
Unable to update hostname in Azure AD. Check the event log for detailed error information.
.
Language=Romanian
Unable to update hostname in Azure AD. Check the event log for detailed error information.
.
Language=Russian
Unable to update hostname in Azure AD. Check the event log for detailed error information.
.
Language=Spanish
Unable to update hostname in Azure AD. Check the event log for detailed error information.
.
Language=Turkish
Unable to update hostname in Azure AD. Check the event log for detailed error information.
.
Language=Chinese
Unable to update hostname in Azure AD. Check the event log for detailed error information.
.
Language=Taiwanese
Unable to update hostname in Azure AD. Check the event log for detailed error information.
.

MessageId=2729
Severity=Success
Facility=System
Language=English
Another device already uses this host name.
.
Language=Polish
The hostname is already taken by another device.
.
Language=Romanian
The hostname is already taken by another device.
.
Language=Russian
The hostname is already taken by another device.
.
Language=Spanish
The hostname is already taken by another device.
.
Language=Turkish
The hostname is already taken by another device.
.
Language=Chinese
The hostname is already taken by another device.
.
Language=Taiwanese
The hostname is already taken by another device.
.

MessageId=2730
Severity=Success
Facility=System
Language=English
The host name has too many characters.
.
Language=Polish
The hostname is too long.
.
Language=Romanian
The hostname is too long.
.
Language=Russian
The hostname is too long.
.
Language=Spanish
The hostname is too long.
.
Language=Turkish
The hostname is too long.
.
Language=Chinese
The hostname is too long.
.
Language=Taiwanese
The hostname is too long.
.

MessageId=2731
Severity=Success
Facility=System
Language=English
The device was given more host names than it can have.
.
Language=Polish
Too many hostnames specified for the device.
.
Language=Romanian
Too many hostnames specified for the device.
.
Language=Russian
Too many hostnames specified for the device.
.
Language=Spanish
Too many hostnames specified for the device.
.
Language=Turkish
Too many hostnames specified for the device.
.
Language=Chinese
Too many hostnames specified for the device.
.
Language=Taiwanese
Too many hostnames specified for the device.
.

MessageId=2732
Severity=Success
Facility=System
Language=English
The directory already has an account with this name, and a security policy forbids using it again.
.
Language=Polish
An account with the same name exists in Active Directory. Re-using the account was blocked by security policy.
.
Language=Romanian
An account with the same name exists in Active Directory. Re-using the account was blocked by security policy.
.
Language=Russian
An account with the same name exists in Active Directory. Re-using the account was blocked by security policy.
.
Language=Spanish
An account with the same name exists in Active Directory. Re-using the account was blocked by security policy.
.
Language=Turkish
An account with the same name exists in Active Directory. Re-using the account was blocked by security policy.
.
Language=Chinese
An account with the same name exists in Active Directory. Re-using the account was blocked by security policy.
.
Language=Taiwanese
An account with the same name exists in Active Directory. Re-using the account was blocked by security policy.
.

MessageId=2999
Severity=Success
Facility=System
SymbolicName=MAX_NERR
Language=English
This is the last error in NERR range.
.
Language=Polish
To jest ostatni błąd w zakresie NERR.
.
Language=Romanian
This is the last error in NERR range.
.
Language=Russian
This is the last error in NERR range.
.
Language=Spanish
This is the last error in NERR range.
.
Language=Turkish
This is the last error in NERR range.
.
Language=Chinese
这是 NERR 范围中的最后一个错误。
.
Language=Taiwanese
這是 NERR 範圍中的最後一個錯誤。
.


;
; alertmsg.h (non-public) message definitions (3000 - 3049 ALERT_BASE)
;

MessageId=3000
Severity=Success
Facility=System
SymbolicName=ALERT_3000
Language=English
Drive %1 is nearly full. %2 bytes are available.\n
Please warn users and delete unneeded files.
.
Language=Polish
Dysk %1 jest prawie zapełniony. Liczba dostępnych bajtów: %2.\n
Ostrzeż użytkowników i usuń zbędne pliki.
.
Language=Romanian
Drive %1 is nearly full. %2 bytes are available.\n
Please warn users and delete unneeded files.
.
Language=Russian
Drive %1 is nearly full. %2 bytes are available.\n
Please warn users and delete unneeded files.
.
Language=Spanish
Drive %1 is nearly full. %2 bytes are available.\n
Please warn users and delete unneeded files.
.
Language=Turkish
Drive %1 is nearly full. %2 bytes are available.\n
Please warn users and delete unneeded files.
.
Language=Chinese
驱动器 %1 几乎已满。还有 %2 字节可用。

请警告用户并删除不需要的文件。
.
Language=Taiwanese
磁碟機 %1 幾乎已滿。剩餘 %2 位元組可用。

請警告使用者並刪除不需要的檔案。
.

MessageId=3001
Severity=Success
Facility=System
SymbolicName=ALERT_3001
Language=English
%1 errors were logged in the last %2 minutes.\n
Please review the server's error log.
.
Language=Polish
W ciągu ostatnich %2 min zarejestrowano błędów: %1.\n
Przejrzyj dziennik błędów na serwerze.
.
Language=Romanian
%1 errors were logged in the last %2 minutes.\n
Please review the server's error log.
.
Language=Russian
%1 errors were logged in the last %2 minutes.\n
Please review the server's error log.
.
Language=Spanish
%1 errors were logged in the last %2 minutes.\n
Please review the server's error log.
.
Language=Turkish
%1 errors were logged in the last %2 minutes.\n
Please review the server's error log.
.
Language=Chinese
在过去 %2 分钟内记录了 %1 个错误。

请查看服务器的错误日志。
.
Language=Taiwanese
在過去 %2 分鐘內記錄了 %1 個錯誤。

請檢閱伺服器的錯誤記錄。
.

MessageId=3002
Severity=Success
Facility=System
SymbolicName=ALERT_3002
Language=English
%1 network errors occurred in the last %2 minutes.\n
Please review the server's error log.  The server and/or\n
network hardware may need service.
.
Language=Polish
W ciągu ostatnich %2 min pojawiło się błędów sieciowych: %1.\n
Przejrzyj dziennik błędów na serwerze. Serwer lub urządzenia sieciowe\n
mogą wymagać naprawy.
.
Language=Romanian
%1 network errors occurred in the last %2 minutes.\n
Please review the server's error log.  The server and/or\n
network hardware may need service.
.
Language=Russian
%1 network errors occurred in the last %2 minutes.\n
Please review the server's error log.  The server and/or\n
network hardware may need service.
.
Language=Spanish
%1 network errors occurred in the last %2 minutes.\n
Please review the server's error log.  The server and/or\n
network hardware may need service.
.
Language=Turkish
%1 network errors occurred in the last %2 minutes.\n
Please review the server's error log.  The server and/or\n
network hardware may need service.
.
Language=Chinese
在过去 %2 分钟内发生了 %1 个网络错误。

请查看服务器的错误日志。服务器和/或

网络硬件可能需要维修。
.
Language=Taiwanese
在過去 %2 分鐘內發生了 %1 個網路錯誤。

請檢閱伺服器的錯誤記錄。伺服器及/或

網路硬體可能需要維修。
.

MessageId=3003
Severity=Success
Facility=System
SymbolicName=ALERT_3003
Language=English
There were %1 bad password attempts in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Polish
W ciągu ostatnich %2 min podjęto prób złego użycia hasła: %1.\n
Przejrzyj dziennik inspekcji na serwerze.
.
Language=Romanian
There were %1 bad password attempts in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Russian
There were %1 bad password attempts in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Spanish
There were %1 bad password attempts in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Turkish
There were %1 bad password attempts in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Chinese
在过去 %2 分钟内发生了 %1 次错误密码尝试。

请查看服务器的审核跟踪。
.
Language=Taiwanese
在過去 %2 分鐘內發生了 %1 次不正確的密碼嘗試。

請檢閱伺服器的稽核追蹤。
.

MessageId=3004
Severity=Success
Facility=System
SymbolicName=ALERT_3004
Language=English
There were %1 access-denied errors in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Polish
W ciągu ostatnich %2 min pojawiło się błędów odmowy dostępu: %1.\n
Przejrzyj dziennik inspekcji na serwerze.
.
Language=Romanian
There were %1 access-denied errors in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Russian
There were %1 access-denied errors in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Spanish
There were %1 access-denied errors in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Turkish
There were %1 access-denied errors in the last %2 minutes.\n
Please review the server's audit trail.
.
Language=Chinese
在过去 %2 分钟内发生了 %1 次拒绝访问错误。

请查看服务器的审核跟踪。
.
Language=Taiwanese
在過去 %2 分鐘內發生了 %1 次存取被拒錯誤。

請檢閱伺服器的稽核追蹤。
.

MessageId=3006
Severity=Success
Facility=System
SymbolicName=ALERT_3006
Language=English
The error log is full.  No errors will be logged until\n
the file is cleared or the limit is raised.
.
Language=Polish
Dziennik błędów jest zapełniony. Błędy nie będą rejestrowane, dopóki plik nie zostanie\n
wyczyszczony lub nie zostanie zwiększony limit jego rozmiaru.
.
Language=Romanian
The error log is full.  No errors will be logged until\n
the file is cleared or the limit is raised.
.
Language=Russian
The error log is full.  No errors will be logged until\n
the file is cleared or the limit is raised.
.
Language=Spanish
The error log is full.  No errors will be logged until\n
the file is cleared or the limit is raised.
.
Language=Turkish
The error log is full.  No errors will be logged until\n
the file is cleared or the limit is raised.
.
Language=Chinese
错误日志已满。在清除该文件或提高限制之前，

将不会记录任何错误。
.
Language=Taiwanese
錯誤記錄已滿。在清除檔案或提高限制之前，

將不會記錄任何錯誤。
.

MessageId=3007
Severity=Success
Facility=System
SymbolicName=ALERT_3007
Language=English
The error log is 80%% full.
.
Language=Polish
Dziennik błędów jest zapełniony w 80%%.
.
Language=Romanian
The error log is 80%% full.
.
Language=Russian
The error log is 80%% full.
.
Language=Spanish
The error log is 80%% full.
.
Language=Turkish
The error log is 80%% full.
.
Language=Chinese
错误日志已满 80%%。
.
Language=Taiwanese
錯誤記錄已滿 80%%。
.

MessageId=3008
Severity=Success
Facility=System
SymbolicName=ALERT_3008
Language=English
The audit log is full.  No audit entries will be logged\n
until the file is cleared or the limit is raised.
.
Language=Polish
Dziennik inspekcji jest zapełniony. Wpisy inspekcji nie będą rejestrowane, dopóki plik\n
nie zostanie wyczyszczony lub nie zostanie zwiększony limit jego rozmiaru.
.
Language=Romanian
The audit log is full.  No audit entries will be logged\n
until the file is cleared or the limit is raised.
.
Language=Russian
The audit log is full.  No audit entries will be logged\n
until the file is cleared or the limit is raised.
.
Language=Spanish
The audit log is full.  No audit entries will be logged\n
until the file is cleared or the limit is raised.
.
Language=Turkish
The audit log is full.  No audit entries will be logged\n
until the file is cleared or the limit is raised.
.
Language=Chinese
审核日志已满。在清除该文件或提高限制之前，

将不会记录任何审核条目。
.
Language=Taiwanese
稽核記錄已滿。在清除檔案或提高限制之前，

將不會記錄任何稽核項目。
.

MessageId=3009
Severity=Success
Facility=System
SymbolicName=ALERT_3009
Language=English
The audit log is 80%% full.
.
Language=Polish
Dziennik inspekcji jest zapełniony w 80%%.
.
Language=Romanian
The audit log is 80%% full.
.
Language=Russian
The audit log is 80%% full.
.
Language=Spanish
The audit log is 80%% full.
.
Language=Turkish
The audit log is 80%% full.
.
Language=Chinese
审核日志已满 80%%。
.
Language=Taiwanese
稽核記錄已滿 80%%。
.

MessageId=3010
Severity=Success
Facility=System
SymbolicName=ALERT_3010
Language=English
An error occurred closing file %1.\n
Please check the file to make sure it is not corrupted.
.
Language=Polish
Wystąpił błąd podczas zamykania pliku %1.\n
Sprawdź, czy plik nie jest uszkodzony.
.
Language=Romanian
An error occurred closing file %1.\n
Please check the file to make sure it is not corrupted.
.
Language=Russian
An error occurred closing file %1.\n
Please check the file to make sure it is not corrupted.
.
Language=Spanish
An error occurred closing file %1.\n
Please check the file to make sure it is not corrupted.
.
Language=Turkish
An error occurred closing file %1.\n
Please check the file to make sure it is not corrupted.
.
Language=Chinese
关闭文件 %1 时发生错误。

请检查该文件以确保其未损坏。
.
Language=Taiwanese
關閉檔案 %1 時發生錯誤。

請檢查檔案以確定其未損毀。
.

MessageId=3011
Severity=Success
Facility=System
SymbolicName=ALERT_3011
Language=English
The administrator has closed %1.
.
Language=Polish
Administrator zamknął %1.
.
Language=Romanian
The administrator has closed %1.
.
Language=Russian
The administrator has closed %1.
.
Language=Spanish
The administrator has closed %1.
.
Language=Turkish
The administrator has closed %1.
.
Language=Chinese
管理员已关闭 %1。
.
Language=Taiwanese
系統管理員已關閉 %1。
.

MessageId=3012
Severity=Success
Facility=System
SymbolicName=ALERT_3012
Language=English
There were %1 access-denied errors in the last %2 minutes.
.
Language=Polish
W ciągu ostatnich %2 min pojawiło się błędów odmowy dostępu: %1.
.
Language=Romanian
There were %1 access-denied errors in the last %2 minutes.
.
Language=Russian
There were %1 access-denied errors in the last %2 minutes.
.
Language=Spanish
There were %1 access-denied errors in the last %2 minutes.
.
Language=Turkish
There were %1 access-denied errors in the last %2 minutes.
.
Language=Chinese
在过去 %2 分钟内发生了 %1 次拒绝访问错误。
.
Language=Taiwanese
在過去 %2 分鐘內發生了 %1 次存取被拒錯誤。
.

MessageId=3020
Severity=Success
Facility=System
SymbolicName=ALERT_3020
Language=English
A power failure was detected at %1.  The server has been paused.
.
Language=Polish
Wykryto awarię zasilania na %1. Wstrzymano pracę serwera.
.
Language=Romanian
A power failure was detected at %1.  The server has been paused.
.
Language=Russian
A power failure was detected at %1.  The server has been paused.
.
Language=Spanish
A power failure was detected at %1.  The server has been paused.
.
Language=Turkish
A power failure was detected at %1.  The server has been paused.
.
Language=Chinese
在 %1 检测到电源故障。服务器已暂停。
.
Language=Taiwanese
在 %1 偵測到電源故障。伺服器已暫停。
.

MessageId=3021
Severity=Success
Facility=System
SymbolicName=ALERT_3021
Language=English
Power has been restored at %1.  The server is no longer paused.
.
Language=Polish
Przywrócono zasilanie dla %1. Serwer nie jest już wstrzymany.
.
Language=Romanian
Power has been restored at %1.  The server is no longer paused.
.
Language=Russian
Power has been restored at %1.  The server is no longer paused.
.
Language=Spanish
Power has been restored at %1.  The server is no longer paused.
.
Language=Turkish
Power has been restored at %1.  The server is no longer paused.
.
Language=Chinese
电源已于 %1 恢复。服务器已解除暂停。
.
Language=Taiwanese
電源已於 %1 恢復。伺服器已取消暫停。
.

MessageId=3022
Severity=Success
Facility=System
SymbolicName=ALERT_3022
Language=English
The UPS service is starting shut down at %1 due to low battery.
.
Language=Polish
Usługa UPS rozpoczyna zamykanie systemu na %1 z powodu niskiego stanu baterii.
.
Language=Romanian
The UPS service is starting shut down at %1 due to low battery.
.
Language=Russian
The UPS service is starting shut down at %1 due to low battery.
.
Language=Spanish
The UPS service is starting shut down at %1 due to low battery.
.
Language=Turkish
The UPS service is starting shut down at %1 due to low battery.
.
Language=Chinese
由于电池电量低，UPS 服务正在于 %1 开始关机。
.
Language=Taiwanese
由於電池電力不足，UPS 服務正在於 %1 開始關機。
.

MessageId=3023
Severity=Success
Facility=System
SymbolicName=ALERT_3023
Language=English
There is a problem with a configuration of user specified\n
shut down command file.  The UPS service started anyway.
.
Language=Polish
Wystąpił problem z konfiguracją określonego przez użytkownika pliku poleceń\n
zamykania systemu. Mimo to usługa UPS została uruchomiona.
.
Language=Romanian
There is a problem with a configuration of user specified\n
shut down command file.  The UPS service started anyway.
.
Language=Russian
There is a problem with a configuration of user specified\n
shut down command file.  The UPS service started anyway.
.
Language=Spanish
There is a problem with a configuration of user specified\n
shut down command file.  The UPS service started anyway.
.
Language=Turkish
There is a problem with a configuration of user specified\n
shut down command file.  The UPS service started anyway.
.
Language=Chinese
用户指定的关机命令文件的配置存在问题。

UPS 服务仍已启动。
.
Language=Taiwanese
使用者指定的關機命令檔組態發生問題。

UPS 服務仍已啟動。
.

MessageId=3025
Severity=Success
Facility=System
SymbolicName=ALERT_3025
Language=English
A defective sector on drive %1 has been replaced (hotfixed).\n
No data was lost.  You should run CHKDSK soon to restore full\n
performance and replenish the volume's spare sector pool.\n\n
The hotfix occurred while processing a remote request.
.
Language=Polish
Uszkodzony sektor na dysku %1 został zamieniony (naprawiony).\n
Nie utracono żadnych danych.  Należy wkrótce uruchomić program CHKDSK, aby przywrócić\n
pełną wydajność i uzupełnić pulę sektorów zapasowych tego woluminu.\n\n
Naprawy (hotfix) dokonano podczas przetwarzania zdalnego żądania.
.
Language=Romanian
A defective sector on drive %1 has been replaced (hotfixed).\n
No data was lost.  You should run CHKDSK soon to restore full\n
performance and replenish the volume's spare sector pool.\n\n
The hotfix occurred while processing a remote request.
.
Language=Russian
A defective sector on drive %1 has been replaced (hotfixed).\n
No data was lost.  You should run CHKDSK soon to restore full\n
performance and replenish the volume's spare sector pool.\n\n
The hotfix occurred while processing a remote request.
.
Language=Spanish
A defective sector on drive %1 has been replaced (hotfixed).\n
No data was lost.  You should run CHKDSK soon to restore full\n
performance and replenish the volume's spare sector pool.\n\n
The hotfix occurred while processing a remote request.
.
Language=Turkish
A defective sector on drive %1 has been replaced (hotfixed).\n
No data was lost.  You should run CHKDSK soon to restore full\n
performance and replenish the volume's spare sector pool.\n\n
The hotfix occurred while processing a remote request.
.
Language=Chinese
驱动器 %1 上的坏扇区已替换（热修复）。

未丢失任何数据。您应尽快运行 CHKDSK 以恢复全部

性能并补充该卷的备用扇区池。


此热修复是在处理远程请求时发生的。
.
Language=Taiwanese
磁碟機 %1 上的損壞磁區已取代（即時修正）。

未遺失任何資料。您應盡快執行 CHKDSK 以還原完整

效能並補充該磁碟區的備用磁區集區。


此即時修正是在處理遠端要求時發生的。
.

MessageId=3026
Severity=Success
Facility=System
SymbolicName=ALERT_3026
Language=English
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Polish
Na woluminie HPFS w stacji %1 wystąpił błąd.\n
Błąd wystąpił podczas przetwarzania zdalnego żądania.
.
Language=Romanian
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Russian
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Spanish
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Turkish
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Chinese
驱动器 %1 上的 HPFS 卷发生磁盘错误。

该错误是在处理远程请求时发生的。
.
Language=Taiwanese
磁碟機 %1 中的 HPFS 磁碟區發生磁碟錯誤。

該錯誤是在處理遠端要求時發生的。
.

MessageId=3027
Severity=Success
Facility=System
SymbolicName=ALERT_3027
Language=English
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Polish
Baza danych o kontach użytkowników (NET.ACC) jest uszkodzona. Lokalny system\n
zabezpieczeń zastępuje uszkodzoną bazę (NET.ACC) kopią zapasową\n
wykonaną w dniu %1 o godzinie %2.\n
Wszelkie zmiany aktualizujące dokonane później w bazie danych zostaną utracone.\n
.
Language=Romanian
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Russian
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Spanish
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Turkish
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Chinese
用户帐户数据库（NET.ACC）已损坏。本地安全

系统正在使用 %1 %2 创建的备份

替换损坏的 NET.ACC。

在此时间之后对该数据库所做的任何更新都将丢失。

.
Language=Taiwanese
使用者帳戶資料庫（NET.ACC）已損毀。本機安全性

系統正在使用 %1 %2 建立的備份

取代損毀的 NET.ACC。

在此時間之後對該資料庫所做的任何更新都將遺失。

.

MessageId=3028
Severity=Success
Facility=System
SymbolicName=ALERT_3028
Language=English
The user accounts database (NET.ACC) is missing. The local
security system is restoring the backup database
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Polish
Brak bazy danych o kontach użytkowników (NET.ACC). Lokalny system\n
zabezpieczeń przywraca zapasową bazę danych\n
wykonaną w dniu %1 o godzinie %2.\n
Wszelkie zmiany aktualizujące dokonane później w bazie danych zostaną utracone.\n
.
Language=Romanian
The user accounts database (NET.ACC) is missing. The local
security system is restoring the backup database
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Russian
The user accounts database (NET.ACC) is missing. The local
security system is restoring the backup database
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Spanish
The user accounts database (NET.ACC) is missing. The local
security system is restoring the backup database
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Turkish
The user accounts database (NET.ACC) is missing. The local
security system is restoring the backup database
made on %1 at %2.
Any updates made to the database after this time are lost.

.
Language=Chinese
找不到用户帐户数据库（NET.ACC）。本地

安全系统正在还原 %1 %2 创建的

备份数据库。

在此时间之后对该数据库所做的任何更新都将丢失。

.
Language=Taiwanese
找不到使用者帳戶資料庫（NET.ACC）。本機

安全性系統正在還原 %1 %2 建立的

備份資料庫。

在此時間之後對該資料庫所做的任何更新都將遺失。

.

MessageId=3029
Severity=Success
Facility=System
SymbolicName=ALERT_3029
Language=English
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.

.
Language=Polish
Nie można uruchomić lokalnego systemu zabezpieczeń, ponieważ brak\n
bazy danych o kontach użytkowników (NET.ACC) lub jest ona uszkodzona\n
a nie ma zdatnej do użytku kopii zapasowej.\n\n
SYSTEM NIE JEST BEZPIECZNY.\n"
.
Language=Romanian
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.

.
Language=Russian
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.

.
Language=Spanish
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.

.
Language=Turkish
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.

.
Language=Chinese
无法启动本地安全，因为用户帐户数据库

（NET.ACC）缺失或已损坏，且没有可用的

备份数据库。


系统不安全。

.
Language=Taiwanese
無法啟動本機安全性，因為使用者帳戶資料庫

（NET.ACC）遺失或已損毀，且沒有可用的

備份資料庫。


系統不安全。

.

MessageId=3030
Severity=Success
Facility=System
SymbolicName=ALERT_3030
Language=English
The server cannot export directory %1, to client %2.
It is exported from another server.
.
Language=Polish
Serwer nie może wyeksportować katalogu %1 do klienta %2.\n
Katalog ten jest eksportowany z innego serwera.
.
Language=Romanian
The server cannot export directory %1, to client %2.
It is exported from another server.
.
Language=Russian
The server cannot export directory %1, to client %2.
It is exported from another server.
.
Language=Spanish
The server cannot export directory %1, to client %2.
It is exported from another server.
.
Language=Turkish
The server cannot export directory %1, to client %2.
It is exported from another server.
.
Language=Chinese
服务器无法将目录 %1 导出到客户端 %2。

它已从另一台服务器导出。
.
Language=Taiwanese
伺服器無法將目錄 %1 匯出至用戶端 %2。

該目錄已從另一部伺服器匯出。
.

MessageId=3031
Severity=Success
Facility=System
SymbolicName=ALERT_3031
Language=English
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Polish
Serwer replikacji nie mógł zaktualizować katalogu %2 ze źródła\n
na %3 z powodu błędu %1.
.
Language=Romanian
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Russian
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Spanish
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Turkish
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Chinese
由于错误 %1，复制服务器无法从 %3 上的源

更新目录 %2。
.
Language=Taiwanese
由於錯誤 %1，複寫伺服器無法從 %3 上的來源

更新目錄 %2。
.

MessageId=3032
Severity=Success
Facility=System
SymbolicName=ALERT_3032
Language=English
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Polish
Serwer główny %1 nie wysłał powiadomienia aktualizującego dla katalogu %2\n
w oczekiwanym czasie.
.
Language=Romanian
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Russian
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Spanish
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Turkish
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Chinese
主服务器 %1 未在预期时间内发送目录 %2 的

更新通知。
.
Language=Taiwanese
主伺服器 %1 未在預期時間內傳送目錄 %2 的

更新通知。
.

MessageId=3033
Severity=Success
Facility=System
SymbolicName=ALERT_3033
Language=English
User %1 has exceeded account limitation %2 on server %3.
.
Language=Polish
Użytkownik %1 przekroczył ograniczenia konta %2 na serwerze %3.
.
Language=Romanian
User %1 has exceeded account limitation %2 on server %3.
.
Language=Russian
User %1 has exceeded account limitation %2 on server %3.
.
Language=Spanish
User %1 has exceeded account limitation %2 on server %3.
.
Language=Turkish
User %1 has exceeded account limitation %2 on server %3.
.
Language=Chinese
用户 %1 已超出服务器 %3 上的帐户限制 %2。
.
Language=Taiwanese
使用者 %1 已超過伺服器 %3 上的帳戶限制 %2。
.

MessageId=3034
Severity=Success
Facility=System
SymbolicName=ALERT_3034
Language=English
The primary domain controller for domain %1 failed.
.
Language=Polish
Nie powiodła się operacja podstawowego kontrolera domeny dla domeny %1.
.
Language=Romanian
The primary domain controller for domain %1 failed.
.
Language=Russian
The primary domain controller for domain %1 failed.
.
Language=Spanish
The primary domain controller for domain %1 failed.
.
Language=Turkish
The primary domain controller for domain %1 failed.
.
Language=Chinese
域 %1 的主域控制器发生故障。
.
Language=Taiwanese
網域 %1 的主網域控制站發生故障。
.

MessageId=3035
Severity=Success
Facility=System
SymbolicName=ALERT_3035
Language=English
Failed to authenticate with %2, a Windows Domain Controller for
domain %1.
.
Language=Polish
Nie powiodło się uwierzytelnienie przez %2 - kontroler domeny Windows NT lub Windows 2000\n
dla domeny %1.
.
Language=Romanian
Failed to authenticate with %2, a Windows Domain Controller for
domain %1.
.
Language=Russian
Failed to authenticate with %2, a Windows Domain Controller for
domain %1.
.
Language=Spanish
Failed to authenticate with %2, a Windows Domain Controller for
domain %1.
.
Language=Turkish
Failed to authenticate with %2, a Windows Domain Controller for
domain %1.
.
Language=Chinese
未能与域 %1 的 Windows NT 或 Windows 2000 域控制器

%2 进行身份验证。
.
Language=Taiwanese
無法向網域 %1 的 Windows NT 或 Windows 2000 網域控制站

%2 進行驗證。
.

MessageId=3036
Severity=Success
Facility=System
SymbolicName=ALERT_3036
Language=English
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Polish
Replikator podjął próbę zalogowania się na %2 jako %1; próba ta nie powiodła się.
.
Language=Romanian
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Russian
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Spanish
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Turkish
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Chinese
复制器尝试以 %1 身份在 %2 上登录，但失败。
.
Language=Taiwanese
複寫器嘗試以 %1 的身分在 %2 上登入，但失敗。
.

MessageId=3037
Severity=Success
Facility=System
SymbolicName=ALERT_3037
Language=English
@I *LOGON HOURS %0
.
Language=Polish
@I *GODZINY LOGOWANIA %0
.
Language=Romanian
@I *LOGON HOURS %0
.
Language=Russian
@I *LOGON HOURS %0
.
Language=Spanish
@I *LOGON HOURS %0
.
Language=Turkish
@I *LOGON HOURS %0
.
Language=Chinese
@I *登录时间 %0
.
Language=Taiwanese
@I *登入時間 %0
.

MessageId=3038
Severity=Success
Facility=System
SymbolicName=ALERT_3038
Language=English
Replicator could not access %2
on %3 due to system error %1.
.
Language=Polish
Replikator nie uzyskał dostępu do %2\n
na %3 z powodu błędu systemu %1.
.
Language=Romanian
Replicator could not access %2
on %3 due to system error %1.
.
Language=Russian
Replicator could not access %2
on %3 due to system error %1.
.
Language=Spanish
Replicator could not access %2
on %3 due to system error %1.
.
Language=Turkish
Replicator could not access %2
on %3 due to system error %1.
.
Language=Chinese
由于系统错误 %1，复制器无法访问 %3 上的

%2。
.
Language=Taiwanese
由於系統錯誤 %1，複寫器無法存取 %3 上的

%2。
.

MessageId=3039
Severity=Success
Facility=System
SymbolicName=ALERT_3039
Language=English
Replicator limit for files in a directory has been exceeded.
.
Language=Polish
Przekroczono limit replikatora związany z liczbą plików w katalogu.
.
Language=Romanian
Replicator limit for files in a directory has been exceeded.
.
Language=Russian
Replicator limit for files in a directory has been exceeded.
.
Language=Spanish
Replicator limit for files in a directory has been exceeded.
.
Language=Turkish
Replicator limit for files in a directory has been exceeded.
.
Language=Chinese
已超出复制器对目录中文件数的限制。
.
Language=Taiwanese
已超過複寫器對目錄中檔案數的限制。
.

MessageId=3040
Severity=Success
Facility=System
SymbolicName=ALERT_3040
Language=English
Replicator limit for tree depth has been exceeded.
.
Language=Polish
Przekroczono limit replikatora związany z głębokością drzewa.
.
Language=Romanian
Replicator limit for tree depth has been exceeded.
.
Language=Russian
Replicator limit for tree depth has been exceeded.
.
Language=Spanish
Replicator limit for tree depth has been exceeded.
.
Language=Turkish
Replicator limit for tree depth has been exceeded.
.
Language=Chinese
已超出复制器对目录树深度的限制。
.
Language=Taiwanese
已超過複寫器對目錄樹深度的限制。
.

MessageId=3041
Severity=Success
Facility=System
SymbolicName=ALERT_3041
Language=English
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Polish
Replikator nie może zaktualizować katalogu %1. Ma on integralność drzewa\n
i jest katalogiem bieżącym dla pewnego procesu.
.
Language=Romanian
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Russian
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Spanish
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Turkish
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Chinese
复制器无法更新目录 %1。它具有目录树完整性，

并且是某个进程的当前目录。
.
Language=Taiwanese
複寫器無法更新目錄 %1。它具有目錄樹完整性，

而且是某個處理程序的目前目錄。
.

MessageId=3042
Severity=Success
Facility=System
SymbolicName=ALERT_3042
Language=English
Network error %1 occurred.
.
Language=Polish
Wystąpił błąd sieciowy %1.
.
Language=Romanian
Network error %1 occurred.
.
Language=Russian
Network error %1 occurred.
.
Language=Spanish
Network error %1 occurred.
.
Language=Turkish
Network error %1 occurred.
.
Language=Chinese
发生网络错误 %1。
.
Language=Taiwanese
發生網路錯誤 %1。
.

MessageId=3045
Severity=Success
Facility=System
SymbolicName=ALERT_3045
Language=English
System error %1 occurred.
.
Language=Polish
Wystąpił błąd systemu %1.
.
Language=Romanian
System error %1 occurred.
.
Language=Russian
System error %1 occurred.
.
Language=Spanish
System error %1 occurred.
.
Language=Turkish
System error %1 occurred.
.
Language=Chinese
发生系统错误 %1。
.
Language=Taiwanese
發生系統錯誤 %1。
.

MessageId=3046
Severity=Success
Facility=System
SymbolicName=ALERT_3046
Language=English
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Polish
Nie można się zalogować. Użytkownik jest obecnie zalogowany, a argument TRYUSER\n
ma wartość NO.
.
Language=Romanian
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Russian
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Spanish
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Turkish
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Chinese
无法登录。用户当前已登录，且参数 TRYUSER

设置为 NO。
.
Language=Taiwanese
無法登入。使用者目前已登入，且引數 TRYUSER

設為 NO。
.

MessageId=3047
Severity=Success
Facility=System
SymbolicName=ALERT_3047
Language=English
IMPORT path %1 cannot be found.
.
Language=Polish
Nie można odnaleźć ścieżki IMPORT %1.
.
Language=Romanian
IMPORT path %1 cannot be found.
.
Language=Russian
IMPORT path %1 cannot be found.
.
Language=Spanish
IMPORT path %1 cannot be found.
.
Language=Turkish
IMPORT path %1 cannot be found.
.
Language=Chinese
找不到 IMPORT 路径 %1。
.
Language=Taiwanese
找不到 IMPORT 路徑 %1。
.

MessageId=3048
Severity=Success
Facility=System
SymbolicName=ALERT_3048
Language=English
EXPORT path %1 cannot be found.
.
Language=Polish
Nie można odnaleźć ścieżki EXPORT %1.
.
Language=Romanian
EXPORT path %1 cannot be found.
.
Language=Russian
EXPORT path %1 cannot be found.
.
Language=Spanish
EXPORT path %1 cannot be found.
.
Language=Turkish
EXPORT path %1 cannot be found.
.
Language=Chinese
找不到 EXPORT 路径 %1。
.
Language=Taiwanese
找不到 EXPORT 路徑 %1。
.

MessageId=3049
Severity=Success
Facility=System
SymbolicName=ALERT_3049
Language=English
Replicated data has changed in directory %1.
.
Language=Polish
Zreplikowane dane w katalogu %1 uległy zmianie.
.
Language=Romanian
Replicated data has changed in directory %1.
.
Language=Russian
Replicated data has changed in directory %1.
.
Language=Spanish
Replicated data has changed in directory %1.
.
Language=Turkish
Replicated data has changed in directory %1.
.
Language=Chinese
目录 %1 中已复制的数据已更改。
.
Language=Taiwanese
目錄 %1 中的複寫資料已變更。
.

MessageId=3050
Severity=Success
Facility=System
SymbolicName=ALERT_3050
Language=English
Replicator failed to update signal file in directory %2 due to\n
%1 system error.
.
Language=Polish
Replikator nie może zaktualizować pliku sygnału w katalogu %2 z powodu\n
błędu systemu %1.
.
Language=Romanian
Replicator failed to update signal file in directory %2 due to\n
%1 system error.
.
Language=Russian
Replicator failed to update signal file in directory %2 due to\n
%1 system error.
.
Language=Spanish
Replicator failed to update signal file in directory %2 due to\n
%1 system error.
.
Language=Turkish
Replicator failed to update signal file in directory %2 due to\n
%1 system error.
.
Language=Chinese
由于系统错误 %1，复制器未能更新目录 %2 中的

信号文件。
.
Language=Taiwanese
由於系統錯誤 %1，複寫器無法更新目錄 %2 中的

訊號檔案。
.


;
; lmsvc.h message definitions (3050 - 3099 SERVICE_BASE)
;

MessageId=3051
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_BADPARMVAL
Language=English
The Registry or the information you just typed includes an illegal
value for "%1".
.
Language=Polish
Rejestr albo wpisane właśnie dane zawierają niedozwoloną\n
wartość dla \"%1\".
.
Language=Romanian
The Registry or the information you just typed includes an illegal
value for "%1".
.
Language=Russian
The Registry or the information you just typed includes an illegal
value for "%1".
.
Language=Spanish
The Registry or the information you just typed includes an illegal
value for "%1".
.
Language=Turkish
The Registry or the information you just typed includes an illegal
value for "%1".
.
Language=Chinese
注册表或您刚键入的信息中包含 \"%1\" 的

非法值。
.
Language=Taiwanese
登錄或您剛才輸入的資訊中包含 \"%1\" 的

無效值。
.

MessageId=3052
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_MISSPARM
Language=English
The required parameter was not provided on the command
line or in the configuration file.
.
Language=Polish
Nie podano wymaganego parametru w wierszu polecenia\nani w pliku konfiguracyjnym.
.
Language=Romanian
The required parameter was not provided on the command
line or in the configuration file.
.
Language=Russian
The required parameter was not provided on the command
line or in the configuration file.
.
Language=Spanish
The required parameter was not provided on the command
line or in the configuration file.
.
Language=Turkish
The required parameter was not provided on the command
line or in the configuration file.
.
Language=Chinese
未在命令行或配置文件中\n提供所需的参数。
.
Language=Taiwanese
未在命令列或組態檔中\n提供所需的參數。
.

MessageId=3053
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_UNKPARM
Language=English
LAN Manager does not recognize "%1" as a valid option.
.
Language=Polish
LAN Manager nie rozpoznaje \"%1\" jako prawidłowej opcji.
.
Language=Romanian
LAN Manager does not recognize "%1" as a valid option.
.
Language=Russian
LAN Manager does not recognize "%1" as a valid option.
.
Language=Spanish
LAN Manager does not recognize "%1" as a valid option.
.
Language=Turkish
LAN Manager does not recognize "%1" as a valid option.
.
Language=Chinese
LAN Manager 无法将 \"%1\" 识别为有效选项。
.
Language=Taiwanese
LAN Manager 無法將 \"%1\" 辨識為有效選項。
.

MessageId=3054
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_RESOURCE
Language=English
A request for resource could not be satisfied.
.
Language=Polish
Nie można spełnić żądania zasobów.
.
Language=Romanian
A request for resource could not be satisfied.
.
Language=Russian
A request for resource could not be satisfied.
.
Language=Spanish
A request for resource could not be satisfied.
.
Language=Turkish
A request for resource could not be satisfied.
.
Language=Chinese
无法满足对资源的请求。
.
Language=Taiwanese
無法滿足資源的要求。
.

MessageId=3055
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_CONFIG
Language=English
A problem exists with the system configuration.
.
Language=Polish
Istnieje problem z konfiguracją systemu.
.
Language=Romanian
A problem exists with the system configuration.
.
Language=Russian
A problem exists with the system configuration.
.
Language=Spanish
A problem exists with the system configuration.
.
Language=Turkish
A problem exists with the system configuration.
.
Language=Chinese
系统配置存在问题。
.
Language=Taiwanese
系統組態有問題。
.

MessageId=3056
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_SYSTEM
Language=English
A system error has occurred.
.
Language=Polish
Wystąpił błąd systemu.
.
Language=Romanian
A system error has occurred.
.
Language=Russian
A system error has occurred.
.
Language=Spanish
A system error has occurred.
.
Language=Turkish
A system error has occurred.
.
Language=Chinese
发生系统错误。
.
Language=Taiwanese
發生系統錯誤。
.

MessageId=3057
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_INTERNAL
Language=English
An internal consistency error has occurred.
.
Language=Polish
Wystąpił wewnętrzny błąd zgodności.
.
Language=Romanian
An internal consistency error has occurred.
.
Language=Russian
An internal consistency error has occurred.
.
Language=Spanish
An internal consistency error has occurred.
.
Language=Turkish
An internal consistency error has occurred.
.
Language=Chinese
发生内部一致性错误。
.
Language=Taiwanese
發生內部一致性錯誤。
.

MessageId=3058
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_AMBIGPARM
Language=English
The configuration file or the command line has an ambiguous option.
.
Language=Polish
Plik konfiguracyjny lub wiersz polecenia zawiera niejednoznaczną opcję.
.
Language=Romanian
The configuration file or the command line has an ambiguous option.
.
Language=Russian
The configuration file or the command line has an ambiguous option.
.
Language=Spanish
The configuration file or the command line has an ambiguous option.
.
Language=Turkish
The configuration file or the command line has an ambiguous option.
.
Language=Chinese
配置文件或命令行包含不明确的选项。
.
Language=Taiwanese
組態檔或命令列包含不明確的選項。
.

MessageId=3059
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_DUPPARM
Language=English
The configuration file or the command line has a duplicate parameter.
.
Language=Polish
Plik konfiguracyjny lub wiersz polecenia zawiera zduplikowany parametr.
.
Language=Romanian
The configuration file or the command line has a duplicate parameter.
.
Language=Russian
The configuration file or the command line has a duplicate parameter.
.
Language=Spanish
The configuration file or the command line has a duplicate parameter.
.
Language=Turkish
The configuration file or the command line has a duplicate parameter.
.
Language=Chinese
配置文件或命令行包含重复的参数。
.
Language=Taiwanese
組態檔或命令列包含重複的參數。
.

MessageId=3060
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_KILL
Language=English
The service did not respond to control and was stopped with\nthe DosKillProc function.
.
Language=Polish
Usługa nie odpowiedziała na operację sterowania i została zatrzymana przy\nużyciu funkcji DosKillProc.
.
Language=Romanian
The service did not respond to control and was stopped with\nthe DosKillProc function.
.
Language=Russian
The service did not respond to control and was stopped with\nthe DosKillProc function.
.
Language=Spanish
The service did not respond to control and was stopped with\nthe DosKillProc function.
.
Language=Turkish
The service did not respond to control and was stopped with\nthe DosKillProc function.
.
Language=Chinese
服务未响应控制，已使用\nDosKillProc 函数将其停止。
.
Language=Taiwanese
服務未回應控制，已使用\nDosKillProc 函式將其停止。
.

MessageId=3061
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_EXEC
Language=English
An error occurred when attempting to run the service program.
.
Language=Polish
Wystąpił błąd podczas próby uruchomienia programu usługi.
.
Language=Romanian
An error occurred when attempting to run the service program.
.
Language=Russian
An error occurred when attempting to run the service program.
.
Language=Spanish
An error occurred when attempting to run the service program.
.
Language=Turkish
An error occurred when attempting to run the service program.
.
Language=Chinese
尝试运行服务程序时出错。
.
Language=Taiwanese
嘗試執行服務程式時發生錯誤。
.

MessageId=3062
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_SUBSERV
Language=English
The sub-service failed to start.
.
Language=Polish
Uruchomienie usługi podrzędnej nie powiodło się.
.
Language=Romanian
The sub-service failed to start.
.
Language=Russian
The sub-service failed to start.
.
Language=Spanish
The sub-service failed to start.
.
Language=Turkish
The sub-service failed to start.
.
Language=Chinese
子服务未能启动。
.
Language=Taiwanese
子服務無法啟動。
.

MessageId=3063
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_CONFLPARM
Language=English
There is a conflict in the value or use of these options: %1.
.
Language=Polish
W wartości lub wykorzystaniu tych opcji wystąpił konflikt: %1.
.
Language=Romanian
There is a conflict in the value or use of these options: %1.
.
Language=Russian
There is a conflict in the value or use of these options: %1.
.
Language=Spanish
There is a conflict in the value or use of these options: %1.
.
Language=Turkish
There is a conflict in the value or use of these options: %1.
.
Language=Chinese
这些选项的值或用法存在冲突：%1。
.
Language=Taiwanese
這些選項的值或用法發生衝突：%1。
.

MessageId=3064
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_FILE
Language=English
There is a problem with the file.
.
Language=Polish
Wystąpił problem z tym plikiem.
.
Language=Romanian
There is a problem with the file.
.
Language=Russian
There is a problem with the file.
.
Language=Spanish
There is a problem with the file.
.
Language=Turkish
There is a problem with the file.
.
Language=Chinese
文件存在问题。
.
Language=Taiwanese
檔案發生問題。
.

MessageId=3070
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_MEMORY
Language=English
memory
.
Language=Polish
pamięć
.
Language=Romanian
memory
.
Language=Russian
memory
.
Language=Spanish
memory
.
Language=Turkish
memory
.
Language=Chinese
内存
.
Language=Taiwanese
記憶體
.

MessageId=3071
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_DISK
Language=English
disk space
.
Language=Polish
miejsce na dysku
.
Language=Romanian
disk space
.
Language=Russian
disk space
.
Language=Spanish
disk space
.
Language=Turkish
disk space
.
Language=Chinese
磁盘空间
.
Language=Taiwanese
磁碟空間
.

MessageId=3072
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_THREADS
Language=English
thread
.
Language=Polish
wątek
.
Language=Romanian
thread
.
Language=Russian
thread
.
Language=Spanish
thread
.
Language=Turkish
thread
.
Language=Chinese
线程
.
Language=Taiwanese
執行緒
.

MessageId=3073
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_PROCESSES
Language=English
process
.
Language=Polish
proces
.
Language=Romanian
process
.
Language=Russian
process
.
Language=Spanish
process
.
Language=Turkish
process
.
Language=Chinese
进程
.
Language=Taiwanese
處理程序
.

MessageId=3074
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_SECURITY
Language=English
Security Failure. %0
.
Language=Polish
Błąd zabezpieczeń. %0
.
Language=Romanian
Security Failure. %0
.
Language=Russian
Security Failure. %0
.
Language=Spanish
Security Failure. %0
.
Language=Turkish
Security Failure. %0
.
Language=Chinese
安全失败。 %0
.
Language=Taiwanese
安全性失敗。 %0
.

MessageId=3075
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_LANROOT
Language=English
Bad or missing LAN Manager root directory.
.
Language=Polish
Nieobecny lub zły katalog główny LAN Manager.
.
Language=Romanian
Bad or missing LAN Manager root directory.
.
Language=Russian
Bad or missing LAN Manager root directory.
.
Language=Spanish
Bad or missing LAN Manager root directory.
.
Language=Turkish
Bad or missing LAN Manager root directory.
.
Language=Chinese
LAN Manager 根目录无效或缺失。
.
Language=Taiwanese
LAN Manager 根目錄無效或遺失。
.

MessageId=3076
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_REDIR
Language=English
The network software is not installed.
.
Language=Polish
Nie zainstalowano oprogramowania sieciowego.
.
Language=Romanian
The network software is not installed.
.
Language=Russian
The network software is not installed.
.
Language=Spanish
The network software is not installed.
.
Language=Turkish
The network software is not installed.
.
Language=Chinese
未安装网络软件。
.
Language=Taiwanese
未安裝網路軟體。
.

MessageId=3077
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_SERVER
Language=English
The server is not started.
.
Language=Polish
Serwer nie został uruchomiony.
.
Language=Romanian
The server is not started.
.
Language=Russian
The server is not started.
.
Language=Spanish
The server is not started.
.
Language=Turkish
The server is not started.
.
Language=Chinese
服务器尚未启动。
.
Language=Taiwanese
伺服器尚未啟動。
.

MessageId=3078
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_SEC_FILE_ERR
Language=English
The server cannot access the user accounts database (NET.ACC).
.
Language=Polish
Serwer nie może uzyskać dostępu do bazy danych o kontach użytkowników (NET.ACC).
.
Language=Romanian
The server cannot access the user accounts database (NET.ACC).
.
Language=Russian
The server cannot access the user accounts database (NET.ACC).
.
Language=Spanish
The server cannot access the user accounts database (NET.ACC).
.
Language=Turkish
The server cannot access the user accounts database (NET.ACC).
.
Language=Chinese
服务器无法访问用户帐户数据库 (NET.ACC)。
.
Language=Taiwanese
伺服器無法存取使用者帳戶資料庫 (NET.ACC)。
.

MessageId=3079
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_FILES
Language=English
Incompatible files are installed in the LANMAN tree.
.
Language=Polish
W drzewie LANMAN zainstalowano niezgodne pliki.
.
Language=Romanian
Incompatible files are installed in the LANMAN tree.
.
Language=Russian
Incompatible files are installed in the LANMAN tree.
.
Language=Spanish
Incompatible files are installed in the LANMAN tree.
.
Language=Turkish
Incompatible files are installed in the LANMAN tree.
.
Language=Chinese
LANMAN 目录树中安装了不兼容的文件。
.
Language=Taiwanese
LANMAN 目錄樹中安裝了不相容的檔案。
.

MessageId=3080
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_LOGS
Language=English
The LANMAN\\LOGS directory is invalid.
.
Language=Polish
Katalog LANMAN\\LOGS jest nieprawidłowy.
.
Language=Romanian
The LANMAN\\LOGS directory is invalid.
.
Language=Russian
The LANMAN\\LOGS directory is invalid.
.
Language=Spanish
The LANMAN\\LOGS directory is invalid.
.
Language=Turkish
The LANMAN\\LOGS directory is invalid.
.
Language=Chinese
LANMAN\\LOGS 目录无效。
.
Language=Taiwanese
LANMAN\\LOGS 目錄無效。
.

MessageId=3081
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_LANGROUP
Language=English
The domain specified could not be used.
.
Language=Polish
Nie można użyć określonej domeny.
.
Language=Romanian
The domain specified could not be used.
.
Language=Russian
The domain specified could not be used.
.
Language=Spanish
The domain specified could not be used.
.
Language=Turkish
The domain specified could not be used.
.
Language=Chinese
无法使用指定的域。
.
Language=Taiwanese
無法使用指定的網域。
.

MessageId=3082
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_MSGNAME
Language=English
The computer name is being used as a message alias on another computer.
.
Language=Polish
Ta nazwa komputera jest używana jako alias komunikatu na innym komputerze.
.
Language=Romanian
The computer name is being used as a message alias on another computer.
.
Language=Russian
The computer name is being used as a message alias on another computer.
.
Language=Spanish
The computer name is being used as a message alias on another computer.
.
Language=Turkish
The computer name is being used as a message alias on another computer.
.
Language=Chinese
此计算机名称正被用作另一台计算机上的消息别名。
.
Language=Taiwanese
這部電腦名稱正被當作另一部電腦上的訊息別名使用。
.

MessageId=3083
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_ANNOUNCE
Language=English
The announcement of the server name failed.
.
Language=Polish
Anons nazwy serwera nie powiódł się.
.
Language=Romanian
The announcement of the server name failed.
.
Language=Russian
The announcement of the server name failed.
.
Language=Spanish
The announcement of the server name failed.
.
Language=Turkish
The announcement of the server name failed.
.
Language=Chinese
通告服务器名称失败。
.
Language=Taiwanese
宣告伺服器名稱失敗。
.

MessageId=3084
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_UAS
Language=English
The user accounts database is not configured correctly.
.
Language=Polish
Baza danych o kontach użytkowników nie jest poprawnie skonfigurowana.
.
Language=Romanian
The user accounts database is not configured correctly.
.
Language=Russian
The user accounts database is not configured correctly.
.
Language=Spanish
The user accounts database is not configured correctly.
.
Language=Turkish
The user accounts database is not configured correctly.
.
Language=Chinese
用户帐户数据库配置不正确。
.
Language=Taiwanese
使用者帳戶資料庫設定不正確。
.

MessageId=3085
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_SERVER_SEC_ERR
Language=English
The server is not running with user-level security.
.
Language=Polish
Ten serwer nie jest uruchomiony z zabezpieczeniami na poziomie użytkownika.
.
Language=Romanian
The server is not running with user-level security.
.
Language=Russian
The server is not running with user-level security.
.
Language=Spanish
The server is not running with user-level security.
.
Language=Turkish
The server is not running with user-level security.
.
Language=Chinese
服务器未在用户级安全模式下运行。
.
Language=Taiwanese
伺服器未以使用者層級安全性執行。
.

MessageId=3087
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_WKSTA
Language=English
The workstation is not configured properly.
.
Language=Polish
Stacja robocza nie jest skonfigurowana poprawnie.
.
Language=Romanian
The workstation is not configured properly.
.
Language=Russian
The workstation is not configured properly.
.
Language=Spanish
The workstation is not configured properly.
.
Language=Turkish
The workstation is not configured properly.
.
Language=Chinese
工作站配置不正确。
.
Language=Taiwanese
工作站設定不正確。
.

MessageId=3088
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_ERRLOG
Language=English
View your error log for details.
.
Language=Polish
Aby uzyskać szczegółowe informacje, przejrzyj dziennik błędów.
.
Language=Romanian
View your error log for details.
.
Language=Russian
View your error log for details.
.
Language=Spanish
View your error log for details.
.
Language=Turkish
View your error log for details.
.
Language=Chinese
请查看错误日志以了解详细信息。
.
Language=Taiwanese
請檢視您的錯誤記錄以取得詳細資料。
.

MessageId=3089
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_FILE_UW
Language=English
Unable to write to this file.
.
Language=Polish
Nie można przeprowadzić zapisywania w tym pliku.
.
Language=Romanian
Unable to write to this file.
.
Language=Russian
Unable to write to this file.
.
Language=Spanish
Unable to write to this file.
.
Language=Turkish
Unable to write to this file.
.
Language=Chinese
无法写入此文件。
.
Language=Taiwanese
無法寫入這個檔案。
.

MessageId=3090
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_ADDPAK
Language=English
ADDPAK file is corrupted.  Delete LANMAN\NETPROG\ADDPAK.SER
and reapply all ADDPAKs.
.
Language=Polish
Plik ADDPAK jest uszkodzony. Usuń plik LANMAN\\NETPROG\\ADDPAK.SER\n
i ponownie zastosuj wszystkie elementy ADDPAK.
.
Language=Romanian
ADDPAK file is corrupted.  Delete LANMAN\NETPROG\ADDPAK.SER
and reapply all ADDPAKs.
.
Language=Russian
ADDPAK file is corrupted.  Delete LANMAN\NETPROG\ADDPAK.SER
and reapply all ADDPAKs.
.
Language=Spanish
ADDPAK file is corrupted.  Delete LANMAN\NETPROG\ADDPAK.SER
and reapply all ADDPAKs.
.
Language=Turkish
ADDPAK file is corrupted.  Delete LANMAN\NETPROG\ADDPAK.SER
and reapply all ADDPAKs.
.
Language=Chinese
ADDPAK 文件已损坏。请删除 LANMAN\\NETPROG\\ADDPAK.SER

并重新应用所有 ADDPAK。
.
Language=Taiwanese
ADDPAK 檔案已損毀。請刪除 LANMAN\\NETPROG\\ADDPAK.SER

並重新套用所有 ADDPAK。
.

MessageId=3091
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_LAZY
Language=English
The LM386 server cannot be started because CACHE.EXE is not running.
.
Language=Polish
Nie można uruchomić serwera LM386, ponieważ nie jest uruchomiony program CACHE.EXE.
.
Language=Romanian
The LM386 server cannot be started because CACHE.EXE is not running.
.
Language=Russian
The LM386 server cannot be started because CACHE.EXE is not running.
.
Language=Spanish
The LM386 server cannot be started because CACHE.EXE is not running.
.
Language=Turkish
The LM386 server cannot be started because CACHE.EXE is not running.
.
Language=Chinese
无法启动 LM386 服务器，因为 CACHE.EXE 未在运行。
.
Language=Taiwanese
無法啟動 LM386 伺服器，因為 CACHE.EXE 未在執行。
.

MessageId=3092
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_UAS_MACHINE_ACCT
Language=English
There is no account for this computer in the security database.
.
Language=Polish
Dla tego komputera brak konta w bazie danych zabezpieczeń.
.
Language=Romanian
There is no account for this computer in the security database.
.
Language=Russian
There is no account for this computer in the security database.
.
Language=Spanish
There is no account for this computer in the security database.
.
Language=Turkish
There is no account for this computer in the security database.
.
Language=Chinese
安全数据库中没有此计算机的帐户。
.
Language=Taiwanese
安全性資料庫中沒有此電腦的帳戶。
.

MessageId=3093
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_UAS_SERVERS_NMEMB
Language=English
This computer is not a member of the group SERVERS.
.
Language=Polish
Ten komputer nie jest członkiem grupy SERWERY.
.
Language=Romanian
This computer is not a member of the group SERVERS.
.
Language=Russian
This computer is not a member of the group SERVERS.
.
Language=Spanish
This computer is not a member of the group SERVERS.
.
Language=Turkish
This computer is not a member of the group SERVERS.
.
Language=Chinese
此计算机不是 SERVERS 组的成员。
.
Language=Taiwanese
此電腦不是 SERVERS 群組的成員。
.

MessageId=3094
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_UAS_SERVERS_NOGRP
Language=English
The group SERVERS is not present in the local security database.
.
Language=Polish
Grupa SERWERY nie jest obecna w lokalnej bazie danych zabezpieczeń.
.
Language=Romanian
The group SERVERS is not present in the local security database.
.
Language=Russian
The group SERVERS is not present in the local security database.
.
Language=Spanish
The group SERVERS is not present in the local security database.
.
Language=Turkish
The group SERVERS is not present in the local security database.
.
Language=Chinese
本地安全数据库中不存在 SERVERS 组。
.
Language=Taiwanese
本機安全性資料庫中不存在 SERVERS 群組。
.

MessageId=3095
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_UAS_INVALID_ROLE
Language=English
This computer is configured as a member of a workgroup, not as
a member of a domain. The Netlogon service does not need to run in this
configuration.
.
Language=Polish
Ten komputer jest skonfigurowany jako członek grupy roboczej, a nie\n
domeny. W tej konfiguracji usługa Netlogon nie musi być\n
uruchamiana.
.
Language=Romanian
This computer is configured as a member of a workgroup, not as
a member of a domain. The Netlogon service does not need to run in this
configuration.
.
Language=Russian
This computer is configured as a member of a workgroup, not as
a member of a domain. The Netlogon service does not need to run in this
configuration.
.
Language=Spanish
This computer is configured as a member of a workgroup, not as
a member of a domain. The Netlogon service does not need to run in this
configuration.
.
Language=Turkish
This computer is configured as a member of a workgroup, not as
a member of a domain. The Netlogon service does not need to run in this
configuration.
.
Language=Chinese
此计算机配置为工作组成员，而不是

域成员。在此配置中，Netlogon 服务无需

运行。
.
Language=Taiwanese
此電腦設定為工作群組成員，而非

網域成員。在此設定中，Netlogon 服務不需

執行。
.

MessageId=3096
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_NETLOGON_NO_DC
Language=English
The primary Domain Controller for this domain could not be located.
.
Language=Polish
Nie można zlokalizować podstawowego kontrolera domeny dla tej domeny.
.
Language=Romanian
The primary Domain Controller for this domain could not be located.
.
Language=Russian
The primary Domain Controller for this domain could not be located.
.
Language=Spanish
The primary Domain Controller for this domain could not be located.
.
Language=Turkish
The primary Domain Controller for this domain could not be located.
.
Language=Chinese
找不到此域的主域控制器。
.
Language=Taiwanese
找不到此網域的主網域控制站。
.

MessageId=3097
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_NETLOGON_DC_CFLCT
Language=English
This computer is configured to be the primary domain controller of its domain.
However, the computer %1 is currently claiming to be the primary domain controller
of the domain.
.
Language=Polish
Ten komputer jest skonfigurowany jako podstawowy kontroler domeny\n
w swojej własnej domenie. Jednakże obecnie komputer %1 jest zatwierdzony jako podstawowy kontroler domeny\n
w domenie.
.
Language=Romanian
This computer is configured to be the primary domain controller of its domain.
However, the computer %1 is currently claiming to be the primary domain controller
of the domain.
.
Language=Russian
This computer is configured to be the primary domain controller of its domain.
However, the computer %1 is currently claiming to be the primary domain controller
of the domain.
.
Language=Spanish
This computer is configured to be the primary domain controller of its domain.
However, the computer %1 is currently claiming to be the primary domain controller
of the domain.
.
Language=Turkish
This computer is configured to be the primary domain controller of its domain.
However, the computer %1 is currently claiming to be the primary domain controller
of the domain.
.
Language=Chinese
此计算机已配置为其所在域的主域控制器。

但是，计算机 %1 当前正声称是该域的

主域控制器。
.
Language=Taiwanese
此電腦已設定為其所在網域的主網域控制站。

不過，電腦 %1 目前宣稱是該網域的

主網域控制站。
.

MessageId=3098
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_NETLOGON_AUTH
Language=English
The service failed to authenticate with the primary domain controller.
.
Language=Polish
Uwierzytelnienie usługi przez podstawowy kontroler domeny nie powiodło się.
.
Language=Romanian
The service failed to authenticate with the primary domain controller.
.
Language=Russian
The service failed to authenticate with the primary domain controller.
.
Language=Spanish
The service failed to authenticate with the primary domain controller.
.
Language=Turkish
The service failed to authenticate with the primary domain controller.
.
Language=Chinese
服务未能向主域控制器进行身份验证。
.
Language=Taiwanese
服務無法向主網域控制站進行驗證。
.

MessageId=3099
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_UAS_PROLOG
Language=English
There is a problem with the security database creation date or serial number.
.
Language=Polish
Wystąpił problem z datą utworzenia lub numerem seryjnym bazy danych zabezpieczeń.
.
Language=Romanian
There is a problem with the security database creation date or serial number.
.
Language=Russian
There is a problem with the security database creation date or serial number.
.
Language=Spanish
There is a problem with the security database creation date or serial number.
.
Language=Turkish
There is a problem with the security database creation date or serial number.
.
Language=Chinese
安全数据库的创建日期或序列号存在问题。
.
Language=Taiwanese
安全性資料庫的建立日期或序號有問題。
.


;
; lmerrlog.h messages definitions (3100 - 3299 ERRLOG_BASE)
;

MessageId=3100
Severity=Success
Facility=System
SymbolicName=NELOG_Internal_Error
Language=English
The operation failed because a network software error occurred.
.
Language=Polish
Operacja nie powiodła się, ponieważ wystąpił sieciowy błąd oprogramowania.
.
Language=Romanian
The operation failed because a network software error occurred.
.
Language=Russian
The operation failed because a network software error occurred.
.
Language=Spanish
The operation failed because a network software error occurred.
.
Language=Turkish
The operation failed because a network software error occurred.
.
Language=Chinese
操作失败，因为发生了网络软件错误。
.
Language=Taiwanese
作業失敗，因為發生網路軟體錯誤。
.

MessageId=3101
Severity=Success
Facility=System
SymbolicName=NELOG_Resource_Shortage
Language=English
The system ran out of a resource controlled by the %1 option.
.
Language=Polish
W systemie wyczerpały się zasoby kontrolowane przez opcję %1.
.
Language=Romanian
The system ran out of a resource controlled by the %1 option.
.
Language=Russian
The system ran out of a resource controlled by the %1 option.
.
Language=Spanish
The system ran out of a resource controlled by the %1 option.
.
Language=Turkish
The system ran out of a resource controlled by the %1 option.
.
Language=Chinese
系统已耗尽由 %1 选项控制的资源。
.
Language=Taiwanese
系統已用盡由 %1 選項控制的資源。
.

MessageId=3102
Severity=Success
Facility=System
SymbolicName=NELOG_Unable_To_Lock_Segment
Language=English
The service failed to obtain a long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Polish
Nie powiodło się uzyskanie przez usługę długoterminowej blokady\nsegmentu dla bloków sterowania siecią (NCB). Przedstawione dane to kod błędu.
.
Language=Romanian
The service failed to obtain a long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Russian
The service failed to obtain a long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Spanish
The service failed to obtain a long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Turkish
The service failed to obtain a long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Chinese
服务无法获取网络控制块 (NCB) \n段的长期锁定。数据即为错误代码。
.
Language=Taiwanese
服務無法取得網路控制區塊 (NCB) \n區段的長期鎖定。資料即為錯誤碼。
.

MessageId=3103
Severity=Success
Facility=System
SymbolicName=NELOG_Unable_To_Unlock_Segment
Language=English
The service failed to release the long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Polish
Nie powiodło się zwolnienie przez usługę długoterminowej blokady\nsegmentu dla bloków sterowania siecią (NCB). Przedstawione dane to kod błędu.
.
Language=Romanian
The service failed to release the long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Russian
The service failed to release the long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Spanish
The service failed to release the long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Turkish
The service failed to release the long-term lock on the
segment for network control blocks (NCBs). The error code is the data.
.
Language=Chinese
服务无法释放网络控制块 (NCB) \n段的长期锁定。数据即为错误代码。
.
Language=Taiwanese
服務無法釋放網路控制區塊 (NCB) \n區段的長期鎖定。資料即為錯誤碼。
.

MessageId=3104
Severity=Success
Facility=System
SymbolicName=NELOG_Uninstall_Service
Language=English
There was an error stopping service %1.
The error code from NetServiceControl is the data.
.
Language=Polish
Podczas zatrzymywania usługi %1 wystąpił błąd.\nPrzedstawione dane to kod błędu z NetServiceControl.
.
Language=Romanian
There was an error stopping service %1.
The error code from NetServiceControl is the data.
.
Language=Russian
There was an error stopping service %1.
The error code from NetServiceControl is the data.
.
Language=Spanish
There was an error stopping service %1.
The error code from NetServiceControl is the data.
.
Language=Turkish
There was an error stopping service %1.
The error code from NetServiceControl is the data.
.
Language=Chinese
停止服务 %1 时出错。\n数据即为来自 NetServiceControl 的错误代码。
.
Language=Taiwanese
停止服務 %1 時發生錯誤。\n資料即為來自 NetServiceControl 的錯誤碼。
.

MessageId=3105
Severity=Success
Facility=System
SymbolicName=NELOG_Init_Exec_Fail
Language=English
Initialization failed because of a system execution failure on
path %1. The system error code is the data.
.
Language=Polish
Zainicjowanie nie powiodło się, ponieważ wystąpił systemowy błąd wykonywania na\nścieżce %1. Przedstawione dane to kod błędu systemowego.
.
Language=Romanian
Initialization failed because of a system execution failure on
path %1. The system error code is the data.
.
Language=Russian
Initialization failed because of a system execution failure on
path %1. The system error code is the data.
.
Language=Spanish
Initialization failed because of a system execution failure on
path %1. The system error code is the data.
.
Language=Turkish
Initialization failed because of a system execution failure on
path %1. The system error code is the data.
.
Language=Chinese
初始化失败，因为在路径 %1 上发生\n系统执行失败。数据即为系统错误代码。
.
Language=Taiwanese
初始化失敗，因為在路徑 %1 上發生\n系統執行失敗。資料即為系統錯誤碼。
.

MessageId=3106
Severity=Success
Facility=System
SymbolicName=NELOG_Ncb_Error
Language=English
An unexpected network control block (NCB) was received. The NCB is the data.
.
Language=Polish
Odebrano nieoczekiwany blok sterowania siecią (NCB). Przedstawione dane to blok NCB.
.
Language=Romanian
An unexpected network control block (NCB) was received. The NCB is the data.
.
Language=Russian
An unexpected network control block (NCB) was received. The NCB is the data.
.
Language=Spanish
An unexpected network control block (NCB) was received. The NCB is the data.
.
Language=Turkish
An unexpected network control block (NCB) was received. The NCB is the data.
.
Language=Chinese
收到意外的网络控制块 (NCB)。数据即为该 NCB。
.
Language=Taiwanese
收到未預期的網路控制區塊 (NCB)。資料即為該 NCB。
.

MessageId=3107
Severity=Success
Facility=System
SymbolicName=NELOG_Net_Not_Started
Language=English
The network is not started.
.
Language=Polish
Sieć nie została uruchomiona.
.
Language=Romanian
The network is not started.
.
Language=Russian
The network is not started.
.
Language=Spanish
The network is not started.
.
Language=Turkish
The network is not started.
.
Language=Chinese
网络尚未启动。
.
Language=Taiwanese
網路尚未啟動。
.

MessageId=3108
Severity=Success
Facility=System
SymbolicName=NELOG_Ioctl_Error
Language=English
A DosDevIoctl or DosFsCtl to NETWKSTA.SYS failed.
The data shown is in this format:
DWORD  approx CS:IP of call to ioctl or fsctl
WORD   error code
WORD   ioctl or fsctl number
.
Language=Polish
Operacja DosDevIoctl lub DosFsCtl na NETWKSTA.SYS nie powiodła się.\nDane są przedstawiane w następującym formacie:\nDWORD  w przybliżeniu CS:IP wywołania do ioctl lub fsctl\nWORD   kod błędu\nWORD   numer ioctl lub fsctl
.
Language=Romanian
A DosDevIoctl or DosFsCtl to NETWKSTA.SYS failed.
The data shown is in this format:
DWORD  approx CS:IP of call to ioctl or fsctl
WORD   error code
WORD   ioctl or fsctl number
.
Language=Russian
A DosDevIoctl or DosFsCtl to NETWKSTA.SYS failed.
The data shown is in this format:
DWORD  approx CS:IP of call to ioctl or fsctl
WORD   error code
WORD   ioctl or fsctl number
.
Language=Spanish
A DosDevIoctl or DosFsCtl to NETWKSTA.SYS failed.
The data shown is in this format:
DWORD  approx CS:IP of call to ioctl or fsctl
WORD   error code
WORD   ioctl or fsctl number
.
Language=Turkish
A DosDevIoctl or DosFsCtl to NETWKSTA.SYS failed.
The data shown is in this format:
DWORD  approx CS:IP of call to ioctl or fsctl
WORD   error code
WORD   ioctl or fsctl number
.
Language=Chinese
向 NETWKSTA.SYS 发出的 DosDevIoctl 或 DosFsCtl 失败。\n显示的数据采用以下格式：\nDWORD  调用 ioctl 或 fsctl 的近似 CS:IP\nWORD   错误代码\nWORD   ioctl 或 fsctl 编号
.
Language=Taiwanese
對 NETWKSTA.SYS 執行的 DosDevIoctl 或 DosFsCtl 失敗。\n顯示的資料格式如下：\nDWORD  呼叫 ioctl 或 fsctl 的約略 CS:IP\nWORD   錯誤碼\nWORD   ioctl 或 fsctl 編號
.

MessageId=3109
Severity=Success
Facility=System
SymbolicName=NELOG_System_Semaphore
Language=English
Unable to create or open system semaphore %1.
The error code is the data.
.
Language=Polish
Nie można utworzyć lub otworzyć semafora systemowego %1.\nPrzedstawione dane to kod błędu.
.
Language=Romanian
Unable to create or open system semaphore %1.
The error code is the data.
.
Language=Russian
Unable to create or open system semaphore %1.
The error code is the data.
.
Language=Spanish
Unable to create or open system semaphore %1.
The error code is the data.
.
Language=Turkish
Unable to create or open system semaphore %1.
The error code is the data.
.
Language=Chinese
无法创建或打开系统信号量 %1。\n数据即为错误代码。
.
Language=Taiwanese
無法建立或開啟系統號誌 %1。\n資料即為錯誤碼。
.

MessageId=3110
Severity=Success
Facility=System
SymbolicName=NELOG_Init_OpenCreate_Err
Language=English
Initialization failed because of an open/create error on the
file %1. The system error code is the data.
.
Language=Polish
Zainicjowanie nie powiodło się z powodu błędu otwarcia/utworzenia\npliku %1. Przedstawione dane to kod błędu systemu.
.
Language=Romanian
Initialization failed because of an open/create error on the
file %1. The system error code is the data.
.
Language=Russian
Initialization failed because of an open/create error on the
file %1. The system error code is the data.
.
Language=Spanish
Initialization failed because of an open/create error on the
file %1. The system error code is the data.
.
Language=Turkish
Initialization failed because of an open/create error on the
file %1. The system error code is the data.
.
Language=Chinese
初始化失败，因为在文件 %1 上发生\n打开/创建错误。数据即为系统错误代码。
.
Language=Taiwanese
初始化失敗，因為在檔案 %1 上發生\n開啟/建立錯誤。資料即為系統錯誤碼。
.

MessageId=3111
Severity=Success
Facility=System
SymbolicName=NELOG_NetBios
Language=English
An unexpected NetBIOS error occurred.
The error code is the data.
.
Language=Polish
Wystąpił nieoczekiwany błąd NetBIOS.\nPrzedstawione dane to kod błędu.
.
Language=Romanian
An unexpected NetBIOS error occurred.
The error code is the data.
.
Language=Russian
An unexpected NetBIOS error occurred.
The error code is the data.
.
Language=Spanish
An unexpected NetBIOS error occurred.
The error code is the data.
.
Language=Turkish
An unexpected NetBIOS error occurred.
The error code is the data.
.
Language=Chinese
发生意外的 NetBIOS 错误。\n数据即为错误代码。
.
Language=Taiwanese
發生未預期的 NetBIOS 錯誤。\n資料即為錯誤碼。
.

MessageId=3112
Severity=Success
Facility=System
SymbolicName=NELOG_SMB_Illegal
Language=English
An illegal server message block (SMB) was received.
The SMB is the data.
.
Language=Polish
Odebrano niedozwolony blok komunikatów serwera (SMB).\nPrzedstawione dane to ten blok SMB.
.
Language=Romanian
An illegal server message block (SMB) was received.
The SMB is the data.
.
Language=Russian
An illegal server message block (SMB) was received.
The SMB is the data.
.
Language=Spanish
An illegal server message block (SMB) was received.
The SMB is the data.
.
Language=Turkish
An illegal server message block (SMB) was received.
The SMB is the data.
.
Language=Chinese
收到非法的服务器消息块 (SMB)。\n数据即为该 SMB。
.
Language=Taiwanese
收到不合法的伺服器訊息區塊 (SMB)。\n資料即為該 SMB。
.

MessageId=3113
Severity=Success
Facility=System
SymbolicName=NELOG_Service_Fail
Language=English
Initialization failed because the requested service %1
could not be started.
.
Language=Polish
Nie powiodło się inicjowanie, ponieważ nie można uruchomić\nżądanej usługi %1.
.
Language=Romanian
Initialization failed because the requested service %1
could not be started.
.
Language=Russian
Initialization failed because the requested service %1
could not be started.
.
Language=Spanish
Initialization failed because the requested service %1
could not be started.
.
Language=Turkish
Initialization failed because the requested service %1
could not be started.
.
Language=Chinese
初始化失败，因为无法启动请求的\n服务 %1。
.
Language=Taiwanese
初始化失敗，因為無法啟動要求的\n服務 %1。
.

MessageId=3114
Severity=Success
Facility=System
SymbolicName=NELOG_Entries_Lost
Language=English
Some entries in the error log were lost because of a buffer
overflow.
.
Language=Polish
Utracono niektóre wpisy dziennika błędów z powodu przepełnienia\nbuforu.
.
Language=Romanian
Some entries in the error log were lost because of a buffer
overflow.
.
Language=Russian
Some entries in the error log were lost because of a buffer
overflow.
.
Language=Spanish
Some entries in the error log were lost because of a buffer
overflow.
.
Language=Turkish
Some entries in the error log were lost because of a buffer
overflow.
.
Language=Chinese
由于缓冲区溢出，错误日志中的部分条目\n已丢失。
.
Language=Taiwanese
因為緩衝區溢位，錯誤記錄檔中的部分項目\n已遺失。
.

MessageId=3120
Severity=Success
Facility=System
SymbolicName=NELOG_Init_Seg_Overflow
Language=English
Initialization parameters controlling resource usage other
than net buffers are sized so that too much memory is needed.
.
Language=Polish
Parametry inicjowania kontrolujące wykorzystanie zasobów inne\nniż bufory sieci są skonfigurowane tak, że potrzebne jest za dużo pamięci.
.
Language=Romanian
Initialization parameters controlling resource usage other
than net buffers are sized so that too much memory is needed.
.
Language=Russian
Initialization parameters controlling resource usage other
than net buffers are sized so that too much memory is needed.
.
Language=Spanish
Initialization parameters controlling resource usage other
than net buffers are sized so that too much memory is needed.
.
Language=Turkish
Initialization parameters controlling resource usage other
than net buffers are sized so that too much memory is needed.
.
Language=Chinese
控制网络缓冲区以外的资源使用情况的\n初始化参数设置过大，导致需要过多内存。
.
Language=Taiwanese
控制網路緩衝區以外資源使用量的初始化\n參數設定過大，導致需要過多記憶體。
.

MessageId=3121
Severity=Success
Facility=System
SymbolicName=NELOG_Srv_No_Mem_Grow
Language=English
The server cannot increase the size of a memory segment.
.
Language=Polish
Serwer nie może zwiększyć rozmiaru segmentu pamięci.
.
Language=Romanian
The server cannot increase the size of a memory segment.
.
Language=Russian
The server cannot increase the size of a memory segment.
.
Language=Spanish
The server cannot increase the size of a memory segment.
.
Language=Turkish
The server cannot increase the size of a memory segment.
.
Language=Chinese
服务器无法增加内存段的大小。
.
Language=Taiwanese
伺服器無法增加記憶體區段的大小。
.

MessageId=3122
Severity=Success
Facility=System
SymbolicName=NELOG_Access_File_Bad
Language=English
Initialization failed because account file %1 is either incorrect
or not present.
.
Language=Polish
Zainicjowanie nie powiodło się, ponieważ plik konta %1 jest niepoprawny\nlub nieobecny.
.
Language=Romanian
Initialization failed because account file %1 is either incorrect
or not present.
.
Language=Russian
Initialization failed because account file %1 is either incorrect
or not present.
.
Language=Spanish
Initialization failed because account file %1 is either incorrect
or not present.
.
Language=Turkish
Initialization failed because account file %1 is either incorrect
or not present.
.
Language=Chinese
初始化失败，因为帐户文件 %1 不正确\n或不存在。
.
Language=Taiwanese
初始化失敗，因為帳戶檔案 %1 不正確\n或不存在。
.

MessageId=3123
Severity=Success
Facility=System
SymbolicName=NELOG_Srvnet_Not_Started
Language=English
Initialization failed because network %1 was not started.
.
Language=Polish
Zainicjowanie nie powiodło się, ponieważ nie uruchomiono sieci %1.
.
Language=Romanian
Initialization failed because network %1 was not started.
.
Language=Russian
Initialization failed because network %1 was not started.
.
Language=Spanish
Initialization failed because network %1 was not started.
.
Language=Turkish
Initialization failed because network %1 was not started.
.
Language=Chinese
初始化失败，因为网络 %1 未启动。
.
Language=Taiwanese
初始化失敗，因為網路 %1 未啟動。
.

MessageId=3124
Severity=Success
Facility=System
SymbolicName=NELOG_Init_Chardev_Err
Language=English
The server failed to start. Either all three chdev
parameters must be zero or all three must be nonzero.
.
Language=Polish
Uruchomienie serwera nie powiodło się. Trzy parametry chdev muszą\nbyć albo wszystkie równe zero, albo wszystkie różne od zera.
.
Language=Romanian
The server failed to start. Either all three chdev
parameters must be zero or all three must be nonzero.
.
Language=Russian
The server failed to start. Either all three chdev
parameters must be zero or all three must be nonzero.
.
Language=Spanish
The server failed to start. Either all three chdev
parameters must be zero or all three must be nonzero.
.
Language=Turkish
The server failed to start. Either all three chdev
parameters must be zero or all three must be nonzero.
.
Language=Chinese
服务器启动失败。所有三个 chdev 参数\n必须全为零或全为非零。
.
Language=Taiwanese
伺服器啟動失敗。三個 chdev 參數\n必須全部為零或全部為非零。
.

MessageId=3125
Severity=Success
Facility=System
SymbolicName=NELOG_Remote_API
Language=English
A remote API request was halted due to the following
invalid description string: %1.
.
Language=Polish
Zatrzymano zdalne żądanie API z powodu następującego\nnieprawidłowego ciągu opisu:: %1.
.
Language=Romanian
A remote API request was halted due to the following
invalid description string: %1.
.
Language=Russian
A remote API request was halted due to the following
invalid description string: %1.
.
Language=Spanish
A remote API request was halted due to the following
invalid description string: %1.
.
Language=Turkish
A remote API request was halted due to the following
invalid description string: %1.
.
Language=Chinese
由于以下无效的描述字符串，远程 API 请求\n已停止：%1。
.
Language=Taiwanese
由於下列無效的描述字串，遠端 API 要求\n已停止：%1。
.

MessageId=3126
Severity=Success
Facility=System
SymbolicName=NELOG_Ncb_TooManyErr
Language=English
The network %1 ran out of network control blocks (NCBs).  You may need to increase NCBs
for this network.  The following information includes the
number of NCBs submitted by the server when this error occurred:
.
Language=Polish
W sieci %1 wyczerpały się bloki sterowania siecią (NCB).  Może okazać się\nkonieczne zwiększenie liczby bloków NCB dla tej sieci. Przedstawione informacje\nzawierają liczbę bloków NCB zgłoszonych przez serwer po wystąpieniu tego błędu:
.
Language=Romanian
The network %1 ran out of network control blocks (NCBs).  You may need to increase NCBs
for this network.  The following information includes the
number of NCBs submitted by the server when this error occurred:
.
Language=Russian
The network %1 ran out of network control blocks (NCBs).  You may need to increase NCBs
for this network.  The following information includes the
number of NCBs submitted by the server when this error occurred:
.
Language=Spanish
The network %1 ran out of network control blocks (NCBs).  You may need to increase NCBs
for this network.  The following information includes the
number of NCBs submitted by the server when this error occurred:
.
Language=Turkish
The network %1 ran out of network control blocks (NCBs).  You may need to increase NCBs
for this network.  The following information includes the
number of NCBs submitted by the server when this error occurred:
.
Language=Chinese
网络 %1 的网络控制块（NCB）已耗尽。您可能需要增加此网络的\nNCB 数量。以下信息包含发生此错误时\n服务器提交的 NCB 数量：
.
Language=Taiwanese
網路 %1 的網路控制區塊（NCB）已用盡。您可能需要增加此網路的\nNCB 數量。下列資訊包含發生此錯誤時\n伺服器所提交的 NCB 數量：
.

MessageId=3127
Severity=Success
Facility=System
SymbolicName=NELOG_Mailslot_err
Language=English
The server cannot create the %1 mailslot needed to send
the ReleaseMemory alert message.  The error received is:
.
Language=Polish
Serwer nie może utworzyć skrzynki mailslot %1 niezbędnej do wysłania\nkomunikatu alertu ReleaseMemory. Odebrany błąd to:
.
Language=Romanian
The server cannot create the %1 mailslot needed to send
the ReleaseMemory alert message.  The error received is:
.
Language=Russian
The server cannot create the %1 mailslot needed to send
the ReleaseMemory alert message.  The error received is:
.
Language=Spanish
The server cannot create the %1 mailslot needed to send
the ReleaseMemory alert message.  The error received is:
.
Language=Turkish
The server cannot create the %1 mailslot needed to send
the ReleaseMemory alert message.  The error received is:
.
Language=Chinese
服务器无法创建发送 ReleaseMemory 警报消息\n所需的 %1 邮槽。收到的错误为：
.
Language=Taiwanese
伺服器無法建立傳送 ReleaseMemory 警示訊息\n所需的 %1 郵件槽。收到的錯誤為：
.

MessageId=3128
Severity=Success
Facility=System
SymbolicName=NELOG_ReleaseMem_Alert
Language=English
The server failed to register for the ReleaseMemory alert,
with recipient %1. The error code from
NetAlertStart is the data.
.
Language=Polish
Nie powiodło się zarejestrowanie przez serwer do stosowania alarmu,\nReleaseMemory, dla odbiorcy %1.\nPrzedstawione dane to kod błędu z NetAlertStart.
.
Language=Romanian
The server failed to register for the ReleaseMemory alert,
with recipient %1. The error code from
NetAlertStart is the data.
.
Language=Russian
The server failed to register for the ReleaseMemory alert,
with recipient %1. The error code from
NetAlertStart is the data.
.
Language=Spanish
The server failed to register for the ReleaseMemory alert,
with recipient %1. The error code from
NetAlertStart is the data.
.
Language=Turkish
The server failed to register for the ReleaseMemory alert,
with recipient %1. The error code from
NetAlertStart is the data.
.
Language=Chinese
服务器为收件人 %1 注册 ReleaseMemory 警报\n失败。来自 NetAlertStart 的错误代码\n即为数据。
.
Language=Taiwanese
伺服器為收件者 %1 註冊 ReleaseMemory 警示\n失敗。來自 NetAlertStart 的錯誤碼\n即為資料。
.

MessageId=3129
Severity=Success
Facility=System
SymbolicName=NELOG_AT_cannot_write
Language=English
The server cannot update the AT schedule file. The file
is corrupted.
.
Language=Polish
Serwer nie może zaktualizować pliku harmonogramu AT.\nPlik jest uszkodzony.
.
Language=Romanian
The server cannot update the AT schedule file. The file
is corrupted.
.
Language=Russian
The server cannot update the AT schedule file. The file
is corrupted.
.
Language=Spanish
The server cannot update the AT schedule file. The file
is corrupted.
.
Language=Turkish
The server cannot update the AT schedule file. The file
is corrupted.
.
Language=Chinese
服务器无法更新 AT 计划文件。该文件\n已损坏。
.
Language=Taiwanese
伺服器無法更新 AT 排程檔案。該檔案\n已損毀。
.

MessageId=3130
Severity=Success
Facility=System
SymbolicName=NELOG_Cant_Make_Msg_File
Language=English
The server encountered an error when calling
NetIMakeLMFileName. The error code is the data.
.
Language=Polish
Serwer napotkał błąd podczas wywoływania funkcji NetIMakeLMFileName.\nPrzedstawione dane to kod błędu.
.
Language=Romanian
The server encountered an error when calling
NetIMakeLMFileName. The error code is the data.
.
Language=Russian
The server encountered an error when calling
NetIMakeLMFileName. The error code is the data.
.
Language=Spanish
The server encountered an error when calling
NetIMakeLMFileName. The error code is the data.
.
Language=Turkish
The server encountered an error when calling
NetIMakeLMFileName. The error code is the data.
.
Language=Chinese
服务器在调用 NetIMakeLMFileName 时遇到错误。\n错误代码即为数据。
.
Language=Taiwanese
伺服器在呼叫 NetIMakeLMFileName 時發生錯誤。\n錯誤碼即為資料。
.

MessageId=3131
Severity=Success
Facility=System
SymbolicName=NELOG_Exec_Netservr_NoMem
Language=English
Initialization failed because of a system execution failure on
path %1. There is not enough memory to start the process.
The system error code is the data.
.
Language=Polish
Zainicjowanie nie powiodło się z powodu systemowego błędu wykonywania na\nścieżce %1. Za mało pamięci do uruchomienia tego procesu.\nPrzedstawione dane to kod błędu systemu.
.
Language=Romanian
Initialization failed because of a system execution failure on
path %1. There is not enough memory to start the process.
The system error code is the data.
.
Language=Russian
Initialization failed because of a system execution failure on
path %1. There is not enough memory to start the process.
The system error code is the data.
.
Language=Spanish
Initialization failed because of a system execution failure on
path %1. There is not enough memory to start the process.
The system error code is the data.
.
Language=Turkish
Initialization failed because of a system execution failure on
path %1. There is not enough memory to start the process.
The system error code is the data.
.
Language=Chinese
由于路径 %1 上的系统执行失败，\n初始化失败。没有足够的内存来启动该进程。\n系统错误代码即为数据。
.
Language=Taiwanese
由於路徑 %1 上的系統執行失敗，\n初始化失敗。沒有足夠的記憶體來啟動該處理程序。\n系統錯誤碼即為資料。
.

MessageId=3132
Severity=Success
Facility=System
SymbolicName=NELOG_Server_Lock_Failure
Language=English
Longterm lock of the server buffers failed.
Check swap disk's free space and restart the system to start the server.
.
Language=Polish
Długoterminowa blokada buforów serwera nie powiodła się.\nSprawdź, jaka jest ilość wolnego miejsca na dysku wymiany i ponownie uruchom system, aby uruchomić serwer.
.
Language=Romanian
Longterm lock of the server buffers failed.
Check swap disk's free space and restart the system to start the server.
.
Language=Russian
Longterm lock of the server buffers failed.
Check swap disk's free space and restart the system to start the server.
.
Language=Spanish
Longterm lock of the server buffers failed.
Check swap disk's free space and restart the system to start the server.
.
Language=Turkish
Longterm lock of the server buffers failed.
Check swap disk's free space and restart the system to start the server.
.
Language=Chinese
长期锁定服务器缓冲区失败。\n请检查交换磁盘的可用空间，并重启系统以启动服务器。
.
Language=Taiwanese
長期鎖定伺服器緩衝區失敗。\n請檢查交換磁碟的可用空間，並重新啟動系統以啟動伺服器。
.

MessageId=3140
Severity=Success
Facility=System
SymbolicName=NELOG_Msg_Shutdown
Language=English
The service has stopped due to repeated consecutive
occurrences of a network control block (NCB) error.  The last bad NCB follows
in raw data.
.
Language=Polish
Usługa została zatrzymana z powodu powtarzających się wystąpień błędu\nbloków sterowania siecią (NCB). Dalej przedstawiono nieprzetworzone dane\nostatniego złego bloku NCB.
.
Language=Romanian
The service has stopped due to repeated consecutive
occurrences of a network control block (NCB) error.  The last bad NCB follows
in raw data.
.
Language=Russian
The service has stopped due to repeated consecutive
occurrences of a network control block (NCB) error.  The last bad NCB follows
in raw data.
.
Language=Spanish
The service has stopped due to repeated consecutive
occurrences of a network control block (NCB) error.  The last bad NCB follows
in raw data.
.
Language=Turkish
The service has stopped due to repeated consecutive
occurrences of a network control block (NCB) error.  The last bad NCB follows
in raw data.
.
Language=Chinese
由于连续多次发生网络控制块（NCB）错误，\n服务已停止。最后一个错误的 NCB 随附于\n原始数据中。
.
Language=Taiwanese
由於連續重複發生網路控制區塊（NCB）錯誤，\n服務已停止。最後一個錯誤的 NCB 位於\n原始資料中。
.

MessageId=3141
Severity=Success
Facility=System
SymbolicName=NELOG_Msg_Sem_Shutdown
Language=English
The Message server has stopped due to a lock on the
Message server shared data segment.
.
Language=Polish
Serwer komunikatów został zatrzymany z powodu blokady na segmencie\nudostępnionych danych tego serwera.
.
Language=Romanian
The Message server has stopped due to a lock on the
Message server shared data segment.
.
Language=Russian
The Message server has stopped due to a lock on the
Message server shared data segment.
.
Language=Spanish
The Message server has stopped due to a lock on the
Message server shared data segment.
.
Language=Turkish
The Message server has stopped due to a lock on the
Message server shared data segment.
.
Language=Chinese
由于消息服务器共享数据段被锁定，\n消息服务器已停止。
.
Language=Taiwanese
由於訊息伺服器共用資料區段遭到鎖定，\n訊息伺服器已停止。
.

MessageId=3150
Severity=Success
Facility=System
SymbolicName=NELOG_Msg_Log_Err
Language=English
A file system error occurred while opening or writing to the
system message log file %1. Message logging has been
switched off due to the error. The error code is the data.
.
Language=Polish
Podczas otwierania lub zapisywania w pliku\nsystemowego dziennika komunikatów %1 wystąpił błąd systemu plików. Z powodu tego błędu wyłączono\nrejestrowanie komunikatów. Przedstawione dane to kod błędu.
.
Language=Romanian
A file system error occurred while opening or writing to the
system message log file %1. Message logging has been
switched off due to the error. The error code is the data.
.
Language=Russian
A file system error occurred while opening or writing to the
system message log file %1. Message logging has been
switched off due to the error. The error code is the data.
.
Language=Spanish
A file system error occurred while opening or writing to the
system message log file %1. Message logging has been
switched off due to the error. The error code is the data.
.
Language=Turkish
A file system error occurred while opening or writing to the
system message log file %1. Message logging has been
switched off due to the error. The error code is the data.
.
Language=Chinese
打开或写入系统消息日志文件 %1 时发生\n文件系统错误。由于此错误，消息日志记录\n已关闭。错误代码即为数据。
.
Language=Taiwanese
開啟或寫入系統訊息記錄檔 %1 時發生\n檔案系統錯誤。由於此錯誤，訊息記錄功能\n已關閉。錯誤碼即為資料。
.

MessageId=3151
Severity=Success
Facility=System
SymbolicName=NELOG_VIO_POPUP_ERR
Language=English
Unable to display message POPUP due to system VIO call error.
The error code is the data.
.
Language=Polish
Nie można wyświetlić komunikatu POPUP z powodu błędu systemowego wywołania VIO.\nPrzedstawione dane to kod błędu.
.
Language=Romanian
Unable to display message POPUP due to system VIO call error.
The error code is the data.
.
Language=Russian
Unable to display message POPUP due to system VIO call error.
The error code is the data.
.
Language=Spanish
Unable to display message POPUP due to system VIO call error.
The error code is the data.
.
Language=Turkish
Unable to display message POPUP due to system VIO call error.
The error code is the data.
.
Language=Chinese
由于系统 VIO 调用错误，无法显示消息弹出窗口。\n错误代码即为数据。
.
Language=Taiwanese
由於系統 VIO 呼叫錯誤，無法顯示訊息快顯視窗。\n錯誤碼即為資料。
.

MessageId=3152
Severity=Success
Facility=System
SymbolicName=NELOG_Msg_Unexpected_SMB_Type
Language=English
An illegal server message block (SMB) was received.  The SMB is the data.
.
Language=Polish
Odebrano niedozwolony blok komunikatów serwera (SMB).  Przedstawione dane to ten blok SMB.
.
Language=Romanian
An illegal server message block (SMB) was received.  The SMB is the data.
.
Language=Russian
An illegal server message block (SMB) was received.  The SMB is the data.
.
Language=Spanish
An illegal server message block (SMB) was received.  The SMB is the data.
.
Language=Turkish
An illegal server message block (SMB) was received.  The SMB is the data.
.
Language=Chinese
收到非法的服务器消息块（SMB）。该 SMB 即为数据。
.
Language=Taiwanese
收到不合法的伺服器訊息區塊（SMB）。該 SMB 即為資料。
.

MessageId=3160
Severity=Success
Facility=System
SymbolicName=NELOG_Wksta_Infoseg
Language=English
The workstation information segment is bigger than 64K.
The size follows, in DWORD format:
.
Language=Polish
Segment informacji stacji roboczej jest większy niż 64 KB.\nDalej jest przedstawiony rozmiar w formacie DWORD:
.
Language=Romanian
The workstation information segment is bigger than 64K.
The size follows, in DWORD format:
.
Language=Russian
The workstation information segment is bigger than 64K.
The size follows, in DWORD format:
.
Language=Spanish
The workstation information segment is bigger than 64K.
The size follows, in DWORD format:
.
Language=Turkish
The workstation information segment is bigger than 64K.
The size follows, in DWORD format:
.
Language=Chinese
工作站信息段大于 64K。\n大小如下所示（DWORD 格式）：
.
Language=Taiwanese
工作站資訊區段大於 64K。\n大小如下（DWORD 格式）：
.

MessageId=3161
Severity=Success
Facility=System
SymbolicName=NELOG_Wksta_Compname
Language=English
The workstation was unable to get the name-number of the computer.
.
Language=Polish
Stacja robocza nie może uzyskać nazwy-numeru komputera.
.
Language=Romanian
The workstation was unable to get the name-number of the computer.
.
Language=Russian
The workstation was unable to get the name-number of the computer.
.
Language=Spanish
The workstation was unable to get the name-number of the computer.
.
Language=Turkish
The workstation was unable to get the name-number of the computer.
.
Language=Chinese
工作站无法获取计算机的名称编号。
.
Language=Taiwanese
工作站無法取得電腦的名稱編號。
.

MessageId=3162
Severity=Success
Facility=System
SymbolicName=NELOG_Wksta_BiosThreadFailure
Language=English
The workstation could not initialize the Async NetBIOS Thread.
The error code is the data.
.
Language=Polish
Stacja robocza nie może zainicjować asynchronicznego wątku NetBIOS.\nPrzedstawione dane to kod błędu.
.
Language=Romanian
The workstation could not initialize the Async NetBIOS Thread.
The error code is the data.
.
Language=Russian
The workstation could not initialize the Async NetBIOS Thread.
The error code is the data.
.
Language=Spanish
The workstation could not initialize the Async NetBIOS Thread.
The error code is the data.
.
Language=Turkish
The workstation could not initialize the Async NetBIOS Thread.
The error code is the data.
.
Language=Chinese
工作站无法初始化异步 NetBIOS 线程。\n错误代码即为数据。
.
Language=Taiwanese
工作站無法初始化非同步 NetBIOS 執行緒。\n錯誤碼即為資料。
.

MessageId=3163
Severity=Success
Facility=System
SymbolicName=NELOG_Wksta_IniSeg
Language=English
The workstation could not open the initial shared segment.
The error code is the data.
.
Language=Polish
Stacja robocza nie może otworzyć początkowego segmentu współużytkowanego.\nPrzedstawione dane to kod błędu.
.
Language=Romanian
The workstation could not open the initial shared segment.
The error code is the data.
.
Language=Russian
The workstation could not open the initial shared segment.
The error code is the data.
.
Language=Spanish
The workstation could not open the initial shared segment.
The error code is the data.
.
Language=Turkish
The workstation could not open the initial shared segment.
The error code is the data.
.
Language=Chinese
工作站无法打开初始共享段。\n错误代码即为数据。
.
Language=Taiwanese
工作站無法開啟初始共用區段。\n錯誤碼即為資料。
.

MessageId=3164
Severity=Success
Facility=System
SymbolicName=NELOG_Wksta_HostTab_Full
Language=English
The workstation host table is full.
.
Language=Polish
Tabela hostów stacji roboczych jest zapełniona.
.
Language=Romanian
The workstation host table is full.
.
Language=Russian
The workstation host table is full.
.
Language=Spanish
The workstation host table is full.
.
Language=Turkish
The workstation host table is full.
.
Language=Chinese
工作站主机表已满。
.
Language=Taiwanese
工作站主機表已滿。
.

MessageId=3165
Severity=Success
Facility=System
SymbolicName=NELOG_Wksta_Bad_Mailslot_SMB
Language=English
A bad mailslot server message block (SMB) was received.  The SMB is the data.
.
Language=Polish
Odebrano zły blok komunikatów serwera skrzynki mailslot (SMB).  Przedstawione dane to ten blok SMB.
.
Language=Romanian
A bad mailslot server message block (SMB) was received.  The SMB is the data.
.
Language=Russian
A bad mailslot server message block (SMB) was received.  The SMB is the data.
.
Language=Spanish
A bad mailslot server message block (SMB) was received.  The SMB is the data.
.
Language=Turkish
A bad mailslot server message block (SMB) was received.  The SMB is the data.
.
Language=Chinese
收到错误的邮槽服务器消息块（SMB）。该 SMB 即为数据。
.
Language=Taiwanese
收到錯誤的郵件槽伺服器訊息區塊（SMB）。該 SMB 即為資料。
.

MessageId=3166
Severity=Success
Facility=System
SymbolicName=NELOG_Wksta_UASInit
Language=English
The workstation encountered an error while trying to start the user accounts database.
The error code is the data.
.
Language=Polish
W stacji roboczej wystąpił błąd podczas próby uruchomienia bazy danych o kontach użytkowników.\nPrzedstawione dane to kod błędu.
.
Language=Romanian
The workstation encountered an error while trying to start the user accounts database.
The error code is the data.
.
Language=Russian
The workstation encountered an error while trying to start the user accounts database.
The error code is the data.
.
Language=Spanish
The workstation encountered an error while trying to start the user accounts database.
The error code is the data.
.
Language=Turkish
The workstation encountered an error while trying to start the user accounts database.
The error code is the data.
.
Language=Chinese
工作站在尝试启动用户帐户数据库时遇到错误。\n错误代码在数据中。
.
Language=Taiwanese
工作站在嘗試啟動使用者帳戶資料庫時發生錯誤。\n錯誤碼在資料中。
.

MessageId=3167
Severity=Success
Facility=System
SymbolicName=NELOG_Wksta_SSIRelogon
Language=English
The workstation encountered an error while responding to an SSI revalidation request.
The function code and the error codes are the data.
.
Language=Polish
W stacji roboczej wystąpił błąd podczas odpowiedzi na żądanie ponownego sprawdzania\npoprawności SSI. Przedstawione dane to kod funkcji i kody błędów.
.
Language=Romanian
The workstation encountered an error while responding to an SSI revalidation request.
The function code and the error codes are the data.
.
Language=Russian
The workstation encountered an error while responding to an SSI revalidation request.
The function code and the error codes are the data.
.
Language=Spanish
The workstation encountered an error while responding to an SSI revalidation request.
The function code and the error codes are the data.
.
Language=Turkish
The workstation encountered an error while responding to an SSI revalidation request.
The function code and the error codes are the data.
.
Language=Chinese
工作站在响应 SSI 重新验证请求时遇到错误。\n功能代码和错误代码在数据中。
.
Language=Taiwanese
工作站在回應 SSI 重新驗證要求時發生錯誤。\n函式碼與錯誤碼在資料中。
.

MessageId=3170
Severity=Success
Facility=System
SymbolicName=NELOG_Build_Name
Language=English
The Alerter service had a problem creating the list of
alert recipients.  The error code is %1.
.
Language=Polish
Usługa alarmowania Alerter napotkała na problem przy tworzeniu\nlisty odbiorców alertu. Kod błędu to %1.
.
Language=Romanian
The Alerter service had a problem creating the list of
alert recipients.  The error code is %1.
.
Language=Russian
The Alerter service had a problem creating the list of
alert recipients.  The error code is %1.
.
Language=Spanish
The Alerter service had a problem creating the list of
alert recipients.  The error code is %1.
.
Language=Turkish
The Alerter service had a problem creating the list of
alert recipients.  The error code is %1.
.
Language=Chinese
Alerter 服务在创建\n警报收件人列表时出现问题。错误代码为 %1。
.
Language=Taiwanese
Alerter 服務在建立\n警示收件者清單時發生問題。錯誤碼為 %1。
.

MessageId=3171
Severity=Success
Facility=System
SymbolicName=NELOG_Name_Expansion
Language=English
There was an error expanding %1 as a group name. Try
splitting the group into two or more smaller groups.
.
Language=Polish
Wystąpił błąd podczas rozwijania %1 jako nazwy grupy.\nSpróbuj podzielić tę grupę na mniejsze grupy.
.
Language=Romanian
There was an error expanding %1 as a group name. Try
splitting the group into two or more smaller groups.
.
Language=Russian
There was an error expanding %1 as a group name. Try
splitting the group into two or more smaller groups.
.
Language=Spanish
There was an error expanding %1 as a group name. Try
splitting the group into two or more smaller groups.
.
Language=Turkish
There was an error expanding %1 as a group name. Try
splitting the group into two or more smaller groups.
.
Language=Chinese
将 %1 作为组名展开时出错。请尝试\n将该组拆分为两个或更多较小的组。
.
Language=Taiwanese
將 %1 展開為群組名稱時發生錯誤。請嘗試\n將群組分割為兩個或多個較小的群組。
.

MessageId=3172
Severity=Success
Facility=System
SymbolicName=NELOG_Message_Send
Language=English
There was an error sending %2 the alert message -
(
%3 )
The error code is %1.
.
Language=Polish
Wystąpił błąd przy wysyłaniu komunikatu alertu %2 -\n(\n%3 )\nKod błędu to %1.
.
Language=Romanian
There was an error sending %2 the alert message -
(
%3 )
The error code is %1.
.
Language=Russian
There was an error sending %2 the alert message -
(
%3 )
The error code is %1.
.
Language=Spanish
There was an error sending %2 the alert message -
(
%3 )
The error code is %1.
.
Language=Turkish
There was an error sending %2 the alert message -
(
%3 )
The error code is %1.
.
Language=Chinese
向 %2 发送警报消息时出错 -\n(\n%3 )\n错误代码为 %1。
.
Language=Taiwanese
傳送警示訊息至 %2 時發生錯誤 -\n(\n%3 )\n錯誤碼為 %1。
.

MessageId=3173
Severity=Success
Facility=System
SymbolicName=NELOG_Mail_Slt_Err
Language=English
There was an error in creating or reading the alerter mailslot.
The error code is %1.
.
Language=Polish
Wystąpił błąd podczas tworzenia lub odczytywania skrzynki mailslot\nurządzenia alarmowego. Kod błędu to %1.
.
Language=Romanian
There was an error in creating or reading the alerter mailslot.
The error code is %1.
.
Language=Russian
There was an error in creating or reading the alerter mailslot.
The error code is %1.
.
Language=Spanish
There was an error in creating or reading the alerter mailslot.
The error code is %1.
.
Language=Turkish
There was an error in creating or reading the alerter mailslot.
The error code is %1.
.
Language=Chinese
创建或读取警报器邮槽时出错。\n错误代码为 %1。
.
Language=Taiwanese
建立或讀取警示器郵件槽時發生錯誤。\n錯誤碼為 %1。
.

MessageId=3174
Severity=Success
Facility=System
SymbolicName=NELOG_AT_cannot_read
Language=English
The server could not read the AT schedule file.
.
Language=Polish
Serwer nie może odczytać pliku harmonogramu AT.
.
Language=Romanian
The server could not read the AT schedule file.
.
Language=Russian
The server could not read the AT schedule file.
.
Language=Spanish
The server could not read the AT schedule file.
.
Language=Turkish
The server could not read the AT schedule file.
.
Language=Chinese
服务器无法读取 AT 计划文件。
.
Language=Taiwanese
伺服器無法讀取 AT 排程檔案。
.

MessageId=3175
Severity=Success
Facility=System
SymbolicName=NELOG_AT_sched_err
Language=English
The server found an invalid AT schedule record.
.
Language=Polish
Serwer znalazł nieprawidłowy rekord harmonogramu AT.
.
Language=Romanian
The server found an invalid AT schedule record.
.
Language=Russian
The server found an invalid AT schedule record.
.
Language=Spanish
The server found an invalid AT schedule record.
.
Language=Turkish
The server found an invalid AT schedule record.
.
Language=Chinese
服务器发现无效的 AT 计划记录。
.
Language=Taiwanese
伺服器發現無效的 AT 排程記錄。
.

MessageId=3176
Severity=Success
Facility=System
SymbolicName=NELOG_AT_schedule_file_created
Language=English
The server could not find an AT schedule file so it created one.
.
Language=Polish
Serwer nie mógł odnaleźć pliku harmonogramu AT, więc taki plik został utworzony.
.
Language=Romanian
The server could not find an AT schedule file so it created one.
.
Language=Russian
The server could not find an AT schedule file so it created one.
.
Language=Spanish
The server could not find an AT schedule file so it created one.
.
Language=Turkish
The server could not find an AT schedule file so it created one.
.
Language=Chinese
服务器找不到 AT 计划文件，因此已创建一个。
.
Language=Taiwanese
伺服器找不到 AT 排程檔案，因此已建立一個。
.

MessageId=3177
Severity=Success
Facility=System
SymbolicName=NELOG_Srvnet_NB_Open
Language=English
The server could not access the %1 network with NetBiosOpen.
.
Language=Polish
Serwer nie mógł uzyskać dostępu do sieci %1 przy użyciu procedury NetBiosOpen.
.
Language=Romanian
The server could not access the %1 network with NetBiosOpen.
.
Language=Russian
The server could not access the %1 network with NetBiosOpen.
.
Language=Spanish
The server could not access the %1 network with NetBiosOpen.
.
Language=Turkish
The server could not access the %1 network with NetBiosOpen.
.
Language=Chinese
服务器无法使用 NetBiosOpen 访问 %1 网络。
.
Language=Taiwanese
伺服器無法使用 NetBiosOpen 存取 %1 網路。
.

MessageId=3178
Severity=Success
Facility=System
SymbolicName=NELOG_AT_Exec_Err
Language=English
The AT command processor could not run %1.
.
Language=Polish
Procesor poleceń AT nie może uruchomić %1.
.
Language=Romanian
The AT command processor could not run %1.
.
Language=Russian
The AT command processor could not run %1.
.
Language=Spanish
The AT command processor could not run %1.
.
Language=Turkish
The AT command processor could not run %1.
.
Language=Chinese
AT 命令处理器无法运行 %1。
.
Language=Taiwanese
AT 命令處理器無法執行 %1。
.

MessageId=3180
Severity=Success
Facility=System
SymbolicName=NELOG_Lazy_Write_Err
Language=English
WARNING:  Because of a lazy-write error, drive %1 now
contains some corrupted data.  The cache is stopped.
.
Language=Polish
OSTRZEŻENIE:  Z powodu błędu powolnego zapisu dysk %1 zawiera obecnie\nuszkodzone dane.  Buforowanie zostało zatrzymane.
.
Language=Romanian
WARNING:  Because of a lazy-write error, drive %1 now
contains some corrupted data.  The cache is stopped.
.
Language=Russian
WARNING:  Because of a lazy-write error, drive %1 now
contains some corrupted data.  The cache is stopped.
.
Language=Spanish
WARNING:  Because of a lazy-write error, drive %1 now
contains some corrupted data.  The cache is stopped.
.
Language=Turkish
WARNING:  Because of a lazy-write error, drive %1 now
contains some corrupted data.  The cache is stopped.
.
Language=Chinese
警告：由于延迟写入错误，驱动器 %1 现在\n包含某些损坏的数据。缓存已停止。
.
Language=Taiwanese
警告：由於延遲寫入錯誤，磁碟機 %1 目前\n包含部分損毀的資料。快取已停止。
.

MessageId=3181
Severity=Success
Facility=System
SymbolicName=NELOG_HotFix
Language=English
A defective sector on drive %1 has been replaced (hotfixed).
No data was lost.  You should run CHKDSK soon to restore full
performance and replenish the volume's spare sector pool.

The hotfix occurred while processing a remote request.
.
Language=Polish
Uszkodzony sektor na dysku %1 został zamieniony (naprawiony). Nie utracono żadnych danych.\nNależy wkrótce uruchomić program CHKDSK, aby przywrócić pełną wydajność\ni uzupełnić pulę sektorów zapasowych tego woluminu.\n\nNaprawy (hotfix) dokonano podczas przetwarzania zdalnego żądania.
.
Language=Romanian
A defective sector on drive %1 has been replaced (hotfixed).
No data was lost.  You should run CHKDSK soon to restore full
performance and replenish the volume's spare sector pool.

The hotfix occurred while processing a remote request.
.
Language=Russian
A defective sector on drive %1 has been replaced (hotfixed).
No data was lost.  You should run CHKDSK soon to restore full
performance and replenish the volume's spare sector pool.

The hotfix occurred while processing a remote request.
.
Language=Spanish
A defective sector on drive %1 has been replaced (hotfixed).
No data was lost.  You should run CHKDSK soon to restore full
performance and replenish the volume's spare sector pool.

The hotfix occurred while processing a remote request.
.
Language=Turkish
A defective sector on drive %1 has been replaced (hotfixed).
No data was lost.  You should run CHKDSK soon to restore full
performance and replenish the volume's spare sector pool.

The hotfix occurred while processing a remote request.
.
Language=Chinese
已替换（热修复）驱动器 %1 上的缺陷扇区。\n未丢失任何数据。应尽快运行 CHKDSK 以恢复全部\n性能并补充该卷的备用扇区池。\n\n该热修复是在处理远程请求时发生的。
.
Language=Taiwanese
已取代（熱修復）磁碟機 %1 上的損壞磁區。\n沒有資料遺失。您應儘快執行 CHKDSK 以還原完整\n效能，並補充磁碟區的備用磁區集區。\n\n熱修復是在處理遠端要求時發生的。
.

MessageId=3182
Severity=Success
Facility=System
SymbolicName=NELOG_HardErr_From_Server
Language=English
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Polish
Na woluminie HPFS w stacji %1 wystąpił błąd.\nBłąd wystąpił podczas przetwarzania zdalnego żądania.
.
Language=Romanian
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Russian
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Spanish
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Turkish
A disk error occurred on the HPFS volume in drive %1.
The error occurred while processing a remote request.
.
Language=Chinese
驱动器 %1 中的 HPFS 卷上发生磁盘错误。\n该错误是在处理远程请求时发生的。
.
Language=Taiwanese
磁碟機 %1 中的 HPFS 磁碟區發生磁碟錯誤。\n錯誤是在處理遠端要求時發生的。
.

MessageId=3183
Severity=Success
Facility=System
SymbolicName=NELOG_LocalSecFail1
Language=English
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made at %1.
Any updates made to the database after this time are lost.

.
Language=Polish
Baza danych o kontach użytkowników (NET.ACC) jest uszkodzona.  Lokalny system\nzabezpieczeń zastępuje uszkodzoną bazę (NET.ACC) kopią zapasową\nwykonaną o godzinie %1.\nWszelkie zmiany aktualizujące dokonane w bazie danych później zostaną utracone.\n
.
Language=Romanian
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made at %1.
Any updates made to the database after this time are lost.

.
Language=Russian
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made at %1.
Any updates made to the database after this time are lost.

.
Language=Spanish
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made at %1.
Any updates made to the database after this time are lost.

.
Language=Turkish
The user accounts database (NET.ACC) is corrupted.  The local security
system is replacing the corrupted NET.ACC with the backup
made at %1.
Any updates made to the database after this time are lost.

.
Language=Chinese
用户帐户数据库（NET.ACC）已损坏。本地安全\n系统正在使用在 %1 创建的备份替换\n损坏的 NET.ACC。\n在此时间之后对该数据库所做的任何更新都将丢失。\n
.
Language=Taiwanese
使用者帳戶資料庫（NET.ACC）已損毀。本機安全性\n系統正在以於 %1 建立的備份取代\n損毀的 NET.ACC。\n在此時間之後對資料庫所做的任何更新都會遺失。\n
.

MessageId=3184
Severity=Success
Facility=System
SymbolicName=NELOG_LocalSecFail2
Language=English
The user accounts database (NET.ACC) is missing.  The local
security system is restoring the backup database
made at %1.
Any updates made to the database made after this time are lost.

.
Language=Polish
Brak bazy danych o kontach użytkowników (NET.ACC).  Lokalny system\nzabezpieczeń przywraca bazę danych używając kopii zapasowej\nwykonanej o godzinie %1.\nWszelkie zmiany aktualizujące dokonane w bazie danych później zostaną utracone.\n
.
Language=Romanian
The user accounts database (NET.ACC) is missing.  The local
security system is restoring the backup database
made at %1.
Any updates made to the database made after this time are lost.

.
Language=Russian
The user accounts database (NET.ACC) is missing.  The local
security system is restoring the backup database
made at %1.
Any updates made to the database made after this time are lost.

.
Language=Spanish
The user accounts database (NET.ACC) is missing.  The local
security system is restoring the backup database
made at %1.
Any updates made to the database made after this time are lost.

.
Language=Turkish
The user accounts database (NET.ACC) is missing.  The local
security system is restoring the backup database
made at %1.
Any updates made to the database made after this time are lost.

.
Language=Chinese
找不到用户帐户数据库（NET.ACC）。本地\n安全系统正在还原在 %1 创建的\n备份数据库。\n在此时间之后对该数据库所做的任何更新都将丢失。\n
.
Language=Taiwanese
遺失使用者帳戶資料庫（NET.ACC）。本機\n安全性系統正在還原於 %1 建立的\n備份資料庫。\n在此時間之後對資料庫所做的任何更新都會遺失。\n
.

MessageId=3185
Severity=Success
Facility=System
SymbolicName=NELOG_LocalSecFail3
Language=English
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.
.
Language=Polish
Nie można uruchomić lokalnego systemu zabezpieczeń, ponieważ brak\nbazy danych o kontach użytkowników (NET.ACC) lub jest ona uszkodzona\na nie ma zdatnej do użytku kopii zapasowej.\n\nSYSTEM NIE JEST BEZPIECZNY.
.
Language=Romanian
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.
.
Language=Russian
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.
.
Language=Spanish
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.
.
Language=Turkish
Local security could not be started because the user accounts database
(NET.ACC) was missing or corrupted, and no usable backup
database was present.

THE SYSTEM IS NOT SECURE.
.
Language=Chinese
无法启动本地安全，因为用户帐户数据库\n（NET.ACC）丢失或已损坏，且没有可用的\n备份数据库。\n\n系统不安全。
.
Language=Taiwanese
無法啟動本機安全性，因為使用者帳戶資料庫\n（NET.ACC）遺失或已損毀，且沒有可用的\n備份資料庫。\n\n系統不安全。
.

MessageId=3186
Severity=Success
Facility=System
SymbolicName=NELOG_LocalSecGeneralFail
Language=English
Local security could not be started because an error
occurred during initialization. The error code returned is %1.

THE SYSTEM IS NOT SECURE.

.
Language=Polish
Nie można uruchomić lokalnego systemu zabezpieczeń, ponieważ\npodczas inicjowania wystąpił błąd. Zwrócony kod błędu to %1.\n\nSYSTEM NIE JEST BEZPIECZNY.\n
.
Language=Romanian
Local security could not be started because an error
occurred during initialization. The error code returned is %1.

THE SYSTEM IS NOT SECURE.

.
Language=Russian
Local security could not be started because an error
occurred during initialization. The error code returned is %1.

THE SYSTEM IS NOT SECURE.

.
Language=Spanish
Local security could not be started because an error
occurred during initialization. The error code returned is %1.

THE SYSTEM IS NOT SECURE.

.
Language=Turkish
Local security could not be started because an error
occurred during initialization. The error code returned is %1.

THE SYSTEM IS NOT SECURE.

.
Language=Chinese
无法启动本地安全，因为在初始化期间\n发生错误。返回的错误代码为 %1。\n\n系统不安全。\n
.
Language=Taiwanese
無法啟動本機安全性，因為在初始化期間\n發生錯誤。傳回的錯誤碼為 %1。\n\n系統不安全。\n
.

MessageId=3190
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_Internal_Error
Language=English
A NetWksta internal error has occurred:\n%1
.
Language=Polish
Wystąpił wewnętrzny błąd NetWksta:\n%1
.
Language=Romanian
A NetWksta internal error has occurred:\n%1
.
Language=Russian
A NetWksta internal error has occurred:\n%1
.
Language=Spanish
A NetWksta internal error has occurred:\n%1
.
Language=Turkish
A NetWksta internal error has occurred:\n%1
.
Language=Chinese
发生 NetWksta 内部错误：\n%1
.
Language=Taiwanese
發生 NetWksta 內部錯誤：\n%1
.

MessageId=3191
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_No_Resource
Language=English
The redirector is out of a resource: %1.
.
Language=Polish
Zabrakło następujących zasobów readresatora: %1.
.
Language=Romanian
The redirector is out of a resource: %1.
.
Language=Russian
The redirector is out of a resource: %1.
.
Language=Spanish
The redirector is out of a resource: %1.
.
Language=Turkish
The redirector is out of a resource: %1.
.
Language=Chinese
重定向器资源不足：%1。
.
Language=Taiwanese
重新導向器資源不足：%1。
.

MessageId=3192
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_SMB_Err
Language=English
A server message block (SMB) error occurred on the connection to %1.\nThe SMB header is the data.
.
Language=Polish
Wystąpił błąd bloku komunikatów serwera (SMB) podczas  połączenia z %1.\nPrzedstawione dane to nagłówek SMB.
.
Language=Romanian
A server message block (SMB) error occurred on the connection to %1.\nThe SMB header is the data.
.
Language=Russian
A server message block (SMB) error occurred on the connection to %1.\nThe SMB header is the data.
.
Language=Spanish
A server message block (SMB) error occurred on the connection to %1.\nThe SMB header is the data.
.
Language=Turkish
A server message block (SMB) error occurred on the connection to %1.\nThe SMB header is the data.
.
Language=Chinese
在到 %1 的连接上发生服务器消息块（SMB）错误。\nSMB 标头在数据中。
.
Language=Taiwanese
在連線至 %1 時發生伺服器訊息區塊（SMB）錯誤。\nSMB 標頭在資料中。
.

MessageId=3193
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_VC_Err
Language=English
A virtual circuit error occurred on the session to %1.\nThe network control block (NCB) command and return code is the data.
.
Language=Polish
Wystąpił błąd obwodu wirtualnego w sesji z %1.\nPrzedstawione dane to polecenie bloku sterowania siecią (NCB) i zwrócony kod.
.
Language=Romanian
A virtual circuit error occurred on the session to %1.\nThe network control block (NCB) command and return code is the data.
.
Language=Russian
A virtual circuit error occurred on the session to %1.\nThe network control block (NCB) command and return code is the data.
.
Language=Spanish
A virtual circuit error occurred on the session to %1.\nThe network control block (NCB) command and return code is the data.
.
Language=Turkish
A virtual circuit error occurred on the session to %1.\nThe network control block (NCB) command and return code is the data.
.
Language=Chinese
在连接到 %1 的会话上发生虚拟电路错误。\n数据为网络控制块 (NCB) 命令和返回代码。
.
Language=Taiwanese
連線到 %1 的工作階段發生虛擬電路錯誤。\n資料為網路控制區塊 (NCB) 命令與傳回碼。
.

MessageId=3194
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_Stuck_VC_Err
Language=English
Hanging up a stuck session to %1.
.
Language=Polish
Zawieszanie zablokowanej sesji z %1.
.
Language=Romanian
Hanging up a stuck session to %1.
.
Language=Russian
Hanging up a stuck session to %1.
.
Language=Spanish
Hanging up a stuck session to %1.
.
Language=Turkish
Hanging up a stuck session to %1.
.
Language=Chinese
正在挂断连接到 %1 的停滞会话。
.
Language=Taiwanese
正在掛斷連線到 %1 的停滯工作階段。
.

MessageId=3195
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_NCB_Err
Language=English
A network control block (NCB) error occurred (%1).\nThe NCB is the data.
.
Language=Polish
Wystąpił błąd bloku sterowania siecią (NCB) (%1).\nPrzedstawione dane to blok NCB.
.
Language=Romanian
A network control block (NCB) error occurred (%1).\nThe NCB is the data.
.
Language=Russian
A network control block (NCB) error occurred (%1).\nThe NCB is the data.
.
Language=Spanish
A network control block (NCB) error occurred (%1).\nThe NCB is the data.
.
Language=Turkish
A network control block (NCB) error occurred (%1).\nThe NCB is the data.
.
Language=Chinese
发生网络控制块 (NCB) 错误 (%1)。\n数据为 NCB。
.
Language=Taiwanese
發生網路控制區塊 (NCB) 錯誤 (%1)。\n資料為 NCB。
.

MessageId=3196
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_Write_Behind_Err
Language=English
A write operation to %1 failed.\nData may have been lost.
.
Language=Polish
Nie powiodła się operacja zapisu na %1.\nDane mogły zostać utracone.
.
Language=Romanian
A write operation to %1 failed.\nData may have been lost.
.
Language=Russian
A write operation to %1 failed.\nData may have been lost.
.
Language=Spanish
A write operation to %1 failed.\nData may have been lost.
.
Language=Turkish
A write operation to %1 failed.\nData may have been lost.
.
Language=Chinese
对 %1 的写入操作失败。\n数据可能已丢失。
.
Language=Taiwanese
寫入 %1 的作業失敗。\n資料可能已經遺失。
.

MessageId=3197
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_Reset_Err
Language=English
Reset of driver %1 failed to complete the network control block (NCB).\nThe NCB is the data.
.
Language=Polish
Podczas resetowania sterownika %1 nie powiodło się zakończenie bloku sterowania siecią (NCB).\nPrzedstawione dane to blok NCB.
.
Language=Romanian
Reset of driver %1 failed to complete the network control block (NCB).\nThe NCB is the data.
.
Language=Russian
Reset of driver %1 failed to complete the network control block (NCB).\nThe NCB is the data.
.
Language=Spanish
Reset of driver %1 failed to complete the network control block (NCB).\nThe NCB is the data.
.
Language=Turkish
Reset of driver %1 failed to complete the network control block (NCB).\nThe NCB is the data.
.
Language=Chinese
重置驱动程序 %1 未能完成网络控制块 (NCB)。\n数据为 NCB。
.
Language=Taiwanese
重設驅動程式 %1 無法完成網路控制區塊 (NCB)。\n資料為 NCB。
.

MessageId=3198
Severity=Success
Facility=System
SymbolicName=NELOG_NetWkSta_Too_Many
Language=English
The amount of resource %1 requested was more\nthan the maximum. The maximum amount was allocated.
.
Language=Polish
Żądana wielkość zasobu %1 wynosiła więcej niż maksimum\nPrzydzielono maksymalną ilość.
.
Language=Romanian
The amount of resource %1 requested was more\nthan the maximum. The maximum amount was allocated.
.
Language=Russian
The amount of resource %1 requested was more\nthan the maximum. The maximum amount was allocated.
.
Language=Spanish
The amount of resource %1 requested was more\nthan the maximum. The maximum amount was allocated.
.
Language=Turkish
The amount of resource %1 requested was more\nthan the maximum. The maximum amount was allocated.
.
Language=Chinese
请求的资源 %1 数量超过了\n最大值。已分配最大数量。
.
Language=Taiwanese
要求的資源 %1 數量超過\n最大值。已配置最大值。
.

MessageId=3204
Severity=Success
Facility=System
SymbolicName=NELOG_Srv_Thread_Failure
Language=English
The server could not create a thread.
The THREADS parameter in the CONFIG.SYS file should be increased.
.
Language=Polish
Serwer nie może utworzyć wątku.\nNależy zwiększyć wartość parametru THREADS w pliku CONFIG.SYS.
.
Language=Romanian
The server could not create a thread.
The THREADS parameter in the CONFIG.SYS file should be increased.
.
Language=Russian
The server could not create a thread.
The THREADS parameter in the CONFIG.SYS file should be increased.
.
Language=Spanish
The server could not create a thread.
The THREADS parameter in the CONFIG.SYS file should be increased.
.
Language=Turkish
The server could not create a thread.
The THREADS parameter in the CONFIG.SYS file should be increased.
.
Language=Chinese
服务器无法创建线程。\n应增大 CONFIG.SYS 文件中的 THREADS 参数。
.
Language=Taiwanese
伺服器無法建立執行緒。\n應增加 CONFIG.SYS 檔案中的 THREADS 參數。
.

MessageId=3205
Severity=Success
Facility=System
SymbolicName=NELOG_Srv_Close_Failure
Language=English
The server could not close %1.
The file is probably corrupted.
.
Language=Polish
Serwer nie może zamknąć %1.\nPlik jest prawdopodobnie uszkodzony.
.
Language=Romanian
The server could not close %1.
The file is probably corrupted.
.
Language=Russian
The server could not close %1.
The file is probably corrupted.
.
Language=Spanish
The server could not close %1.
The file is probably corrupted.
.
Language=Turkish
The server could not close %1.
The file is probably corrupted.
.
Language=Chinese
服务器无法关闭 %1。\n该文件可能已损坏。
.
Language=Taiwanese
伺服器無法關閉 %1。\n檔案可能已損毀。
.

MessageId=3206
Severity=Success
Facility=System
SymbolicName=NELOG_ReplUserCurDir
Language=English
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Polish
Replikator nie może zaktualizować katalogu %1. Ma on\nintegralność drzewa i jest katalogiem bieżącym dla pewnego procesu.
.
Language=Romanian
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Russian
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Spanish
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Turkish
The replicator cannot update directory %1. It has tree integrity
and is the current directory for some process.
.
Language=Chinese
复制器无法更新目录 %1。它具有树完整性，\n并且是某个进程的当前目录。
.
Language=Taiwanese
複寫器無法更新目錄 %1。它具有樹狀結構完整性，\n且為某個處理程序的目前目錄。
.

MessageId=3207
Severity=Success
Facility=System
SymbolicName=NELOG_ReplCannotMasterDir
Language=English
The server cannot export directory %1 to client %2.
It is exported from another server.
.
Language=Polish
Serwer nie może wyeksportować katalogu %1 do klienta %2.\nKatalog ten jest eksportowany z innego serwera.
.
Language=Romanian
The server cannot export directory %1 to client %2.
It is exported from another server.
.
Language=Russian
The server cannot export directory %1 to client %2.
It is exported from another server.
.
Language=Spanish
The server cannot export directory %1 to client %2.
It is exported from another server.
.
Language=Turkish
The server cannot export directory %1 to client %2.
It is exported from another server.
.
Language=Chinese
服务器无法将目录 %1 导出到客户端 %2。\n该目录是从另一台服务器导出的。
.
Language=Taiwanese
伺服器無法將目錄 %1 匯出至用戶端 %2。\n該目錄是由另一部伺服器匯出的。
.

MessageId=3208
Severity=Success
Facility=System
SymbolicName=NELOG_ReplUpdateError
Language=English
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Polish
Serwer replikacji nie mógł zaktualizować katalogu %2 ze źródła\nna %3 z powodu błędu %1.
.
Language=Romanian
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Russian
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Spanish
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Turkish
The replication server could not update directory %2 from the source
on %3 due to error %1.
.
Language=Chinese
由于错误 %1，复制服务器无法从 %3 上的源\n更新目录 %2。
.
Language=Taiwanese
由於錯誤 %1，複寫伺服器無法從 %3 上的來源\n更新目錄 %2。
.

MessageId=3209
Severity=Success
Facility=System
SymbolicName=NELOG_ReplLostMaster
Language=English
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Polish
Serwer główny %1 nie wysłał powiadomienia aktualizującego dla katalogu %2\nw oczekiwanym czasie.
.
Language=Romanian
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Russian
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Spanish
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Turkish
Master %1 did not send an update notice for directory %2 at the expected
time.
.
Language=Chinese
主服务器 %1 未在预期时间发送目录 %2 的\n更新通知。
.
Language=Taiwanese
主伺服器 %1 未在預期的時間傳送目錄 %2 的\n更新通知。
.

MessageId=3210
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonAuthDCFail
Language=English
This computer could not authenticate with %2, a Windows domain controller
for domain %1, and therefore this computer might deny logon requests.
This inability to authenticate might be caused by another computer on the
same network using the same name or the password for this computer account
is not recognized. If this message appears again, contact your system
administrator.
.
Language=Polish
Nie powiodło się uwierzytelnienie tego komputera przez %2 - kontroler domeny\n
LiberNT dla domeny %1, i dlatego ten komputer może odmawiać żądaniom logowania.\n
Ta niezdolność do uwierzytelnienia może być spowodowana używaniem tej samej\n
nazwy przez inny komputer znajdujący się w tej samej sieci lub nierozpoznaniem\n
hasła dla konta tego komputera. Jeśli ten komunikat będzie się powtarzał\n
skontaktuj się z administratorem.
.
Language=Romanian
This computer could not authenticate with %2, a Windows domain controller
for domain %1, and therefore this computer might deny logon requests.
This inability to authenticate might be caused by another computer on the
same network using the same name or the password for this computer account
is not recognized. If this message appears again, contact your system
administrator.
.
Language=Russian
This computer could not authenticate with %2, a Windows domain controller
for domain %1, and therefore this computer might deny logon requests.
This inability to authenticate might be caused by another computer on the
same network using the same name or the password for this computer account
is not recognized. If this message appears again, contact your system
administrator.
.
Language=Spanish
This computer could not authenticate with %2, a Windows domain controller
for domain %1, and therefore this computer might deny logon requests.
This inability to authenticate might be caused by another computer on the
same network using the same name or the password for this computer account
is not recognized. If this message appears again, contact your system
administrator.
.
Language=Turkish
This computer could not authenticate with %2, a Windows domain controller
for domain %1, and therefore this computer might deny logon requests.
This inability to authenticate might be caused by another computer on the
same network using the same name or the password for this computer account
is not recognized. If this message appears again, contact your system
administrator.
.
Language=Chinese
此计算机无法与域 %1 的域控制器 %2

进行身份验证，因此此计算机可能会拒绝登录请求。

无法进行身份验证的原因可能是同一网络上的

另一台计算机使用了相同的名称，或者无法识别

此计算机帐户的密码。如果再次出现此消息，请联系您的

系统管理员。
.
Language=Taiwanese
此電腦無法向網域 %1 的網域控制站 %2

進行驗證，因此此電腦可能會拒絕登入要求。

無法驗證可能是因為相同網路上的另一部電腦

使用相同的名稱，或無法辨識此電腦帳戶的

密碼。如果再次出現此訊息，請連絡您的

系統管理員。
.

MessageId=3211
Severity=Success
Facility=System
SymbolicName=NELOG_ReplLogonFailed
Language=English
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Polish
Replikator podjął próbę zalogowania się na %2 jako %1; próba ta nie powiodła się.
.
Language=Romanian
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Russian
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Spanish
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Turkish
The replicator attempted to log on at %2 as %1 and failed.
.
Language=Chinese
复制器尝试以 %1 身份在 %2 登录失败。
.
Language=Taiwanese
複寫器嘗試以 %1 的身分登入 %2 但失敗。
.

MessageId=3212
Severity=Success
Facility=System
SymbolicName=NELOG_ReplNetErr
Language=English
Network error %1 occurred.
.
Language=Polish
Wystąpił błąd sieciowy %1.
.
Language=Romanian
Network error %1 occurred.
.
Language=Russian
Network error %1 occurred.
.
Language=Spanish
Network error %1 occurred.
.
Language=Turkish
Network error %1 occurred.
.
Language=Chinese
发生网络错误 %1。
.
Language=Taiwanese
發生網路錯誤 %1。
.

MessageId=3213
Severity=Success
Facility=System
SymbolicName=NELOG_ReplMaxFiles
Language=English
Replicator limit for files in a directory has been exceeded.
.
Language=Polish
Przekroczono limit replikatora związany z liczbą plików w katalogu.
.
Language=Romanian
Replicator limit for files in a directory has been exceeded.
.
Language=Russian
Replicator limit for files in a directory has been exceeded.
.
Language=Spanish
Replicator limit for files in a directory has been exceeded.
.
Language=Turkish
Replicator limit for files in a directory has been exceeded.
.
Language=Chinese
已超出目录中文件的复制器限制。
.
Language=Taiwanese
已超過目錄中檔案的複寫器限制。
.

MessageId=3214
Severity=Success
Facility=System
SymbolicName=NELOG_ReplMaxTreeDepth
Language=English
Replicator limit for tree depth has been exceeded.
.
Language=Polish
Przekroczono limit replikatora związany z głębokością drzewa.
.
Language=Romanian
Replicator limit for tree depth has been exceeded.
.
Language=Russian
Replicator limit for tree depth has been exceeded.
.
Language=Spanish
Replicator limit for tree depth has been exceeded.
.
Language=Turkish
Replicator limit for tree depth has been exceeded.
.
Language=Chinese
已超出目录树深度的复制器限制。
.
Language=Taiwanese
已超過樹狀結構深度的複寫器限制。
.

MessageId=3215
Severity=Success
Facility=System
SymbolicName=NELOG_ReplBadMsg
Language=English
Unrecognized message received in mailslot.
.
Language=Polish
W skrzynce mailslot odebrano nierozpoznany komunikat.
.
Language=Romanian
Unrecognized message received in mailslot.
.
Language=Russian
Unrecognized message received in mailslot.
.
Language=Spanish
Unrecognized message received in mailslot.
.
Language=Turkish
Unrecognized message received in mailslot.
.
Language=Chinese
在邮槽中收到无法识别的消息。
.
Language=Taiwanese
在郵件槽中收到無法辨識的訊息。
.

MessageId=3216
Severity=Success
Facility=System
SymbolicName=NELOG_ReplSysErr
Language=English
System error %1 occurred.
.
Language=Polish
Wystąpił błąd systemu %1.
.
Language=Romanian
System error %1 occurred.
.
Language=Russian
System error %1 occurred.
.
Language=Spanish
System error %1 occurred.
.
Language=Turkish
System error %1 occurred.
.
Language=Chinese
发生系统错误 %1。
.
Language=Taiwanese
發生系統錯誤 %1。
.

MessageId=3217
Severity=Success
Facility=System
SymbolicName=NELOG_ReplUserLoged
Language=English
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Polish
Nie można się zalogować. Użytkownik jest obecnie zalogowany,\na argument TRYUSER ma wartość NO.
.
Language=Romanian
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Russian
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Spanish
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Turkish
Cannot log on. User is currently logged on and argument TRYUSER
is set to NO.
.
Language=Chinese
无法登录。用户当前已登录，且参数 TRYUSER\n设置为 NO。
.
Language=Taiwanese
無法登入。使用者目前已登入，且引數 TRYUSER\n設定為 NO。
.

MessageId=3218
Severity=Success
Facility=System
SymbolicName=NELOG_ReplBadImport
Language=English
IMPORT path %1 cannot be found.
.
Language=Polish
Nie można odnaleźć ścieżki IMPORT %1.
.
Language=Romanian
IMPORT path %1 cannot be found.
.
Language=Russian
IMPORT path %1 cannot be found.
.
Language=Spanish
IMPORT path %1 cannot be found.
.
Language=Turkish
IMPORT path %1 cannot be found.
.
Language=Chinese
找不到 IMPORT 路径 %1。
.
Language=Taiwanese
找不到 IMPORT 路徑 %1。
.

MessageId=3219
Severity=Success
Facility=System
SymbolicName=NELOG_ReplBadExport
Language=English
EXPORT path %1 cannot be found.
.
Language=Polish
Nie można odnaleźć ścieżki EXPORT %1.
.
Language=Romanian
EXPORT path %1 cannot be found.
.
Language=Russian
EXPORT path %1 cannot be found.
.
Language=Spanish
EXPORT path %1 cannot be found.
.
Language=Turkish
EXPORT path %1 cannot be found.
.
Language=Chinese
找不到 EXPORT 路径 %1。
.
Language=Taiwanese
找不到 EXPORT 路徑 %1。
.

MessageId=3220
Severity=Success
Facility=System
SymbolicName=NELOG_ReplSignalFileErr
Language=English
Replicator failed to update signal file in directory %2 due to
%1 system error.
.
Language=Polish
Replikator nie może zaktualizować pliku sygnału w katalogu %2\nz powodu błędu systemu %1.
.
Language=Romanian
Replicator failed to update signal file in directory %2 due to
%1 system error.
.
Language=Russian
Replicator failed to update signal file in directory %2 due to
%1 system error.
.
Language=Spanish
Replicator failed to update signal file in directory %2 due to
%1 system error.
.
Language=Turkish
Replicator failed to update signal file in directory %2 due to
%1 system error.
.
Language=Chinese
由于系统错误 %1，复制器未能更新\n目录 %2 中的信号文件。
.
Language=Taiwanese
由於系統錯誤 %1，複寫器無法更新\n目錄 %2 中的訊號檔案。
.

MessageId=3221
Severity=Success
Facility=System
SymbolicName=NELOG_DiskFT
Language=English
Disk Fault Tolerance Error

%1
.
Language=Polish
Błąd odporności na awarie dysku\n\n%1
.
Language=Romanian
Disk Fault Tolerance Error

%1
.
Language=Russian
Disk Fault Tolerance Error

%1
.
Language=Spanish
Disk Fault Tolerance Error

%1
.
Language=Turkish
Disk Fault Tolerance Error

%1
.
Language=Chinese
磁盘容错错误\n\n%1
.
Language=Taiwanese
磁碟容錯錯誤\n\n%1
.

MessageId=3222
Severity=Success
Facility=System
SymbolicName=NELOG_ReplAccessDenied
Language=English
Replicator could not access %2
on %3 due to system error %1.
.
Language=Polish
Replikator nie uzyskał dostępu do %2\nna %3 z powodu błędu systemu %1.
.
Language=Romanian
Replicator could not access %2
on %3 due to system error %1.
.
Language=Russian
Replicator could not access %2
on %3 due to system error %1.
.
Language=Spanish
Replicator could not access %2
on %3 due to system error %1.
.
Language=Turkish
Replicator could not access %2
on %3 due to system error %1.
.
Language=Chinese
由于系统错误 %1，复制器无法访问\n%3 上的 %2。
.
Language=Taiwanese
由於系統錯誤 %1，複寫器無法存取\n%3 上的 %2。
.

MessageId=3223
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedPrimary
Language=English
The primary domain controller for domain %1 has apparently failed.
.
Language=Polish
Prawdopodobnie nie powiodła się operacja podstawowego kontrolera domeny dla domeny %1.
.
Language=Romanian
The primary domain controller for domain %1 has apparently failed.
.
Language=Russian
The primary domain controller for domain %1 has apparently failed.
.
Language=Spanish
The primary domain controller for domain %1 has apparently failed.
.
Language=Turkish
The primary domain controller for domain %1 has apparently failed.
.
Language=Chinese
域 %1 的主域控制器似乎已出现故障。
.
Language=Taiwanese
網域 %1 的主要網域控制站似乎已失敗。
.

MessageId=3224
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonPasswdSetFailed
Language=English
Changing machine account password for account %1 failed with
the following error: 
%2
.
Language=Polish
Zmiana hasła konta komputera dla konta %1 nie powiodła się z powodu następującego błędu: %n%2
.
Language=Romanian
Changing machine account password for account %1 failed with
the following error: 
%2
.
Language=Russian
Changing machine account password for account %1 failed with
the following error: 
%2
.
Language=Spanish
Changing machine account password for account %1 failed with
the following error: 
%2
.
Language=Turkish
Changing machine account password for account %1 failed with
the following error: 
%2
.
Language=Chinese
更改帐户 %1 的计算机帐户密码失败，\n出现以下错误：%n%2
.
Language=Taiwanese
變更帳戶 %1 的電腦帳戶密碼失敗，\n發生下列錯誤：%n%2
.

MessageId=3225
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonTrackingError
Language=English
An error occurred while updating the logon or logoff information for %1.
.
Language=Polish
Podczas aktualizacji informacji logowania lub wylogowywania dla %1 wystąpił błąd.
.
Language=Romanian
An error occurred while updating the logon or logoff information for %1.
.
Language=Russian
An error occurred while updating the logon or logoff information for %1.
.
Language=Spanish
An error occurred while updating the logon or logoff information for %1.
.
Language=Turkish
An error occurred while updating the logon or logoff information for %1.
.
Language=Chinese
更新 %1 的登录或注销信息时出错。
.
Language=Taiwanese
更新 %1 的登入或登出資訊時發生錯誤。
.

MessageId=3226
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonSyncError
Language=English
An error occurred while synchronizing with primary domain controller %1
.
Language=Polish
Podczas synchronizacji z podstawowym kontrolerem domeny %1 wystąpił błąd
.
Language=Romanian
An error occurred while synchronizing with primary domain controller %1
.
Language=Russian
An error occurred while synchronizing with primary domain controller %1
.
Language=Spanish
An error occurred while synchronizing with primary domain controller %1
.
Language=Turkish
An error occurred while synchronizing with primary domain controller %1
.
Language=Chinese
与主域控制器 %1 同步时出错
.
Language=Taiwanese
與主要網域控制站 %1 同步時發生錯誤
.

MessageId=3227
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonRequireSignOrSealError
Language=English
The session setup to the Windows Domain Controller %1 for the domain %2
failed because %1 does not support signing or sealing the Netlogon
session.

Either upgrade the Domain controller or set the RequireSignOrSeal
registry entry on this machine to 0.
.
Language=Polish
Ustawienie sesji kontrolera %1 domeny Windows NT lub Windows 2000 dla domeny %2\n
nie powiodło się, ponieważ %1 nie obsługuje podpisywania lub pieczętowania sesji Netlogon.\n\n
Uaktualnij kontroler domeny albo ustaw wpis rejestru\n
RequireSignOrSeal na tym komputerze na 0.
.
Language=Romanian
The session setup to the Windows Domain Controller %1 for the domain %2
failed because %1 does not support signing or sealing the Netlogon
session.

Either upgrade the Domain controller or set the RequireSignOrSeal
registry entry on this machine to 0.
.
Language=Russian
The session setup to the Windows Domain Controller %1 for the domain %2
failed because %1 does not support signing or sealing the Netlogon
session.

Either upgrade the Domain controller or set the RequireSignOrSeal
registry entry on this machine to 0.
.
Language=Spanish
The session setup to the Windows Domain Controller %1 for the domain %2
failed because %1 does not support signing or sealing the Netlogon
session.

Either upgrade the Domain controller or set the RequireSignOrSeal
registry entry on this machine to 0.
.
Language=Turkish
The session setup to the Windows Domain Controller %1 for the domain %2
failed because %1 does not support signing or sealing the Netlogon
session.

Either upgrade the Domain controller or set the RequireSignOrSeal
registry entry on this machine to 0.
.
Language=Chinese
与域 %2 的域控制器 %1 的会话设置失败，

因为 %1 不支持对 Netlogon 会话进行签名或密封。


请升级该域控制器，或者将此计算机上的 RequireSignOrSeal

注册表项设置为 0。
.
Language=Taiwanese
對網域 %2 的網域控制站 %1 進行工作階段設定失敗，

因為 %1 不支援簽章或密封 Netlogon 工作階段。


請升級網域控制站，或將此電腦上的 RequireSignOrSeal

登錄項目設為 0。
.

MessageId=3230
Severity=Success
Facility=System
SymbolicName=NELOG_UPS_PowerOut
Language=English
A power failure was detected at the server.
.
Language=Polish
Na serwerze wykryto awarię zasilania.
.
Language=Romanian
A power failure was detected at the server.
.
Language=Russian
A power failure was detected at the server.
.
Language=Spanish
A power failure was detected at the server.
.
Language=Turkish
A power failure was detected at the server.
.
Language=Chinese
在服务器上检测到电源故障。
.
Language=Taiwanese
在伺服器偵測到電源故障。
.

MessageId=3231
Severity=Success
Facility=System
SymbolicName=NELOG_UPS_Shutdown
Language=English
The UPS service performed server shut down.
.
Language=Polish
Usługa UPS przeprowadziła zamknięcie serwera.
.
Language=Romanian
The UPS service performed server shut down.
.
Language=Russian
The UPS service performed server shut down.
.
Language=Spanish
The UPS service performed server shut down.
.
Language=Turkish
The UPS service performed server shut down.
.
Language=Chinese
UPS 服务已执行服务器关机。
.
Language=Taiwanese
UPS 服務已執行伺服器關機。
.

MessageId=3232
Severity=Success
Facility=System
SymbolicName=NELOG_UPS_CmdFileError
Language=English
The UPS service did not complete execution of the
user specified shut down command file.
.
Language=Polish
Usługa UPS nie zakończyła wykonywania określonego przez użytkownika\npliku poleceń zamykania systemu.
.
Language=Romanian
The UPS service did not complete execution of the
user specified shut down command file.
.
Language=Russian
The UPS service did not complete execution of the
user specified shut down command file.
.
Language=Spanish
The UPS service did not complete execution of the
user specified shut down command file.
.
Language=Turkish
The UPS service did not complete execution of the
user specified shut down command file.
.
Language=Chinese
UPS 服务未能完成执行\n用户指定的关机命令文件。
.
Language=Taiwanese
UPS 服務未完成執行\n使用者指定的關機命令檔案。
.

MessageId=3233
Severity=Success
Facility=System
SymbolicName=NELOG_UPS_CannotOpenDriver
Language=English
The UPS driver could not be opened.  The error code is
the data.
.
Language=Polish
Nie można otworzyć sterownika UPS.  Przedstawione dane to\nkod błędu.
.
Language=Romanian
The UPS driver could not be opened.  The error code is
the data.
.
Language=Russian
The UPS driver could not be opened.  The error code is
the data.
.
Language=Spanish
The UPS driver could not be opened.  The error code is
the data.
.
Language=Turkish
The UPS driver could not be opened.  The error code is
the data.
.
Language=Chinese
无法打开 UPS 驱动程序。错误代码在\n数据中。
.
Language=Taiwanese
無法開啟 UPS 驅動程式。錯誤碼在\n資料中。
.

MessageId=3234
Severity=Success
Facility=System
SymbolicName=NELOG_UPS_PowerBack
Language=English
Power has been restored.
.
Language=Polish
Przywrócono zasilanie.
.
Language=Romanian
Power has been restored.
.
Language=Russian
Power has been restored.
.
Language=Spanish
Power has been restored.
.
Language=Turkish
Power has been restored.
.
Language=Chinese
电源已恢复。
.
Language=Taiwanese
電源已恢復。
.

MessageId=3235
Severity=Success
Facility=System
SymbolicName=NELOG_UPS_CmdFileConfig
Language=English
There is a problem with a configuration of user specified
shut down command file.
.
Language=Polish
Wystąpił problem z konfiguracją określonego przez użytkownika pliku\npoleceń zamykania systemu.
.
Language=Romanian
There is a problem with a configuration of user specified
shut down command file.
.
Language=Russian
There is a problem with a configuration of user specified
shut down command file.
.
Language=Spanish
There is a problem with a configuration of user specified
shut down command file.
.
Language=Turkish
There is a problem with a configuration of user specified
shut down command file.
.
Language=Chinese
用户指定的关机命令文件的\n配置存在问题。
.
Language=Taiwanese
使用者指定的關機命令檔案\n設定有問題。
.

MessageId=3236
Severity=Success
Facility=System
SymbolicName=NELOG_UPS_CmdFileExec
Language=English
The UPS service failed to execute a user specified shutdown
command file %1.  The error code is the data.
.
Language=Polish
Usługa UPS: nie powiodło się wykonanie określonego przez użytkownika\npliku poleceń zamykania systemu %1.  Przedstawione dane to kod błędu.
.
Language=Romanian
The UPS service failed to execute a user specified shutdown
command file %1.  The error code is the data.
.
Language=Russian
The UPS service failed to execute a user specified shutdown
command file %1.  The error code is the data.
.
Language=Spanish
The UPS service failed to execute a user specified shutdown
command file %1.  The error code is the data.
.
Language=Turkish
The UPS service failed to execute a user specified shutdown
command file %1.  The error code is the data.
.
Language=Chinese
UPS 服务无法执行用户指定的关机\n命令文件 %1。错误代码在数据中。
.
Language=Taiwanese
UPS 服務無法執行使用者指定的關機\n命令檔案 %1。錯誤碼在資料中。
.

MessageId=3250
Severity=Success
Facility=System
SymbolicName=NELOG_Missing_Parameter
Language=English
Initialization failed because of an invalid or missing
parameter in the configuration file %1.
.
Language=Polish
Zainicjowanie nie powiodło się z powodu nieprawidłowego lub nieobecnego\nparametru w pliku konfiguracyjnym %1.
.
Language=Romanian
Initialization failed because of an invalid or missing
parameter in the configuration file %1.
.
Language=Russian
Initialization failed because of an invalid or missing
parameter in the configuration file %1.
.
Language=Spanish
Initialization failed because of an invalid or missing
parameter in the configuration file %1.
.
Language=Turkish
Initialization failed because of an invalid or missing
parameter in the configuration file %1.
.
Language=Chinese
由于配置文件 %1 中的参数无效或\n缺失，初始化失败。
.
Language=Taiwanese
因為設定檔 %1 中的參數無效或\n遺失，所以初始化失敗。
.

MessageId=3251
Severity=Success
Facility=System
SymbolicName=NELOG_Invalid_Config_Line
Language=English
Initialization failed because of an invalid line in the
configuration file %1. The invalid line is the data.
.
Language=Polish
Zainicjowanie nie powiodło się z powodu nieprawidłowego wiersza w pliku\nkonfiguracyjnym %1.  Przedstawione dane to nieprawidłowy wiersz.
.
Language=Romanian
Initialization failed because of an invalid line in the
configuration file %1. The invalid line is the data.
.
Language=Russian
Initialization failed because of an invalid line in the
configuration file %1. The invalid line is the data.
.
Language=Spanish
Initialization failed because of an invalid line in the
configuration file %1. The invalid line is the data.
.
Language=Turkish
Initialization failed because of an invalid line in the
configuration file %1. The invalid line is the data.
.
Language=Chinese
由于配置文件 %1 中存在无效行，\n初始化失败。该无效行在数据中。
.
Language=Taiwanese
因為設定檔 %1 中有無效的行，\n所以初始化失敗。該無效行在資料中。
.

MessageId=3252
Severity=Success
Facility=System
SymbolicName=NELOG_Invalid_Config_File
Language=English
Initialization failed because of an error in the configuration
file %1.
.
Language=Polish
Zainicjowanie nie powiodło się z powodu błędu\nw pliku konfiguracyjnym %1.
.
Language=Romanian
Initialization failed because of an error in the configuration
file %1.
.
Language=Russian
Initialization failed because of an error in the configuration
file %1.
.
Language=Spanish
Initialization failed because of an error in the configuration
file %1.
.
Language=Turkish
Initialization failed because of an error in the configuration
file %1.
.
Language=Chinese
由于配置文件 %1 中存在错误，\n初始化失败。
.
Language=Taiwanese
因為設定檔 %1 中有錯誤，\n所以初始化失敗。
.

MessageId=3253
Severity=Success
Facility=System
SymbolicName=NELOG_File_Changed
Language=English
The file %1 has been changed after initialization.
The boot-block loading was temporarily terminated.
.
Language=Polish
Plik %1 został zmieniony po zainicjowaniu.\nŁadowanie bloku rozruchu zostało tymczasowo zakończone.
.
Language=Romanian
The file %1 has been changed after initialization.
The boot-block loading was temporarily terminated.
.
Language=Russian
The file %1 has been changed after initialization.
The boot-block loading was temporarily terminated.
.
Language=Spanish
The file %1 has been changed after initialization.
The boot-block loading was temporarily terminated.
.
Language=Turkish
The file %1 has been changed after initialization.
The boot-block loading was temporarily terminated.
.
Language=Chinese
文件 %1 在初始化后已被更改。\n引导块加载已暂时终止。
.
Language=Taiwanese
檔案 %1 在初始化後已變更。\n開機區塊載入已暫時終止。
.

MessageId=3254
Severity=Success
Facility=System
SymbolicName=NELOG_Files_Dont_Fit
Language=English
The files do not fit to the boot-block configuration
file %1. Change the BASE and ORG definitions or the order
of the files.
.
Language=Polish
Te pliki nie pasują do pliku konfiguracyjnego bloku rozruchu %1.\nZmień definicje BASE i ORG albo kolejność tych plików.
.
Language=Romanian
The files do not fit to the boot-block configuration
file %1. Change the BASE and ORG definitions or the order
of the files.
.
Language=Russian
The files do not fit to the boot-block configuration
file %1. Change the BASE and ORG definitions or the order
of the files.
.
Language=Spanish
The files do not fit to the boot-block configuration
file %1. Change the BASE and ORG definitions or the order
of the files.
.
Language=Turkish
The files do not fit to the boot-block configuration
file %1. Change the BASE and ORG definitions or the order
of the files.
.
Language=Chinese
这些文件不符合引导块配置\n文件 %1。请更改 BASE 和 ORG 定义或\n文件的顺序。
.
Language=Taiwanese
檔案不符合開機區塊設定\n檔案 %1。請變更 BASE 和 ORG 定義或\n檔案順序。
.

MessageId=3255
Severity=Success
Facility=System
SymbolicName=NELOG_Wrong_DLL_Version
Language=English
Initialization failed because the dynamic-link
library %1 returned an incorrect version number.
.
Language=Polish
Zainicjowanie nie powiodło się, ponieważ biblioteka dołączana\ndynamicznie %1 zwróciła nieprawidłowy numer wersji.
.
Language=Romanian
Initialization failed because the dynamic-link
library %1 returned an incorrect version number.
.
Language=Russian
Initialization failed because the dynamic-link
library %1 returned an incorrect version number.
.
Language=Spanish
Initialization failed because the dynamic-link
library %1 returned an incorrect version number.
.
Language=Turkish
Initialization failed because the dynamic-link
library %1 returned an incorrect version number.
.
Language=Chinese
由于动态链接库 %1 返回了\n不正确的版本号，初始化失败。
.
Language=Taiwanese
因為動態連結程式庫 %1 傳回了\n不正確的版本號碼，所以初始化失敗。
.

MessageId=3256
Severity=Success
Facility=System
SymbolicName=NELOG_Error_in_DLL
Language=English
There was an unrecoverable error in the dynamic-
link library of the service.
.
Language=Polish
W dynamicznie dołączanej bibliotece (DLL) tej usługi\nwystąpił nieodwracalny błąd.
.
Language=Romanian
There was an unrecoverable error in the dynamic-
link library of the service.
.
Language=Russian
There was an unrecoverable error in the dynamic-
link library of the service.
.
Language=Spanish
There was an unrecoverable error in the dynamic-
link library of the service.
.
Language=Turkish
There was an unrecoverable error in the dynamic-
link library of the service.
.
Language=Chinese
服务的动态链接库中发生\n不可恢复的错误。
.
Language=Taiwanese
服務的動態連結程式庫中發生\n無法復原的錯誤。
.

MessageId=3257
Severity=Success
Facility=System
SymbolicName=NELOG_System_Error
Language=English
The system returned an unexpected error code.
The error code is the data.
.
Language=Polish
System zwrócił nieoczekiwany kod błędu.\nPrzedstawione dane to kod błędu.
.
Language=Romanian
The system returned an unexpected error code.
The error code is the data.
.
Language=Russian
The system returned an unexpected error code.
The error code is the data.
.
Language=Spanish
The system returned an unexpected error code.
The error code is the data.
.
Language=Turkish
The system returned an unexpected error code.
The error code is the data.
.
Language=Chinese
系统返回了意外的错误代码。\n错误代码在数据中。
.
Language=Taiwanese
系統傳回了未預期的錯誤碼。\n錯誤碼在資料中。
.

MessageId=3258
Severity=Success
Facility=System
SymbolicName=NELOG_FT_ErrLog_Too_Large
Language=English
The fault-tolerance error log file, LANROOT\LOGS\FT.LOG,
is more than 64K.
.
Language=Polish
Plik dziennika odporności na awarie, LANROOT\\LOGS\\FT.LOG,\njest większy niż 64 KB.
.
Language=Romanian
The fault-tolerance error log file, LANROOT\LOGS\FT.LOG,
is more than 64K.
.
Language=Russian
The fault-tolerance error log file, LANROOT\LOGS\FT.LOG,
is more than 64K.
.
Language=Spanish
The fault-tolerance error log file, LANROOT\LOGS\FT.LOG,
is more than 64K.
.
Language=Turkish
The fault-tolerance error log file, LANROOT\LOGS\FT.LOG,
is more than 64K.
.
Language=Chinese
容错错误日志文件 LANROOT\\LOGS\\FT.LOG\n已超过 64K。
.
Language=Taiwanese
容錯錯誤記錄檔 LANROOT\\LOGS\\FT.LOG\n已超過 64K。
.

MessageId=3259
Severity=Success
Facility=System
SymbolicName=NELOG_FT_Update_In_Progress
Language=English
The fault-tolerance error-log file, LANROOT\LOGS\FT.LOG, had the
update in progress bit set upon opening, which means that the
system crashed while working on the error log.
.
Language=Polish
W pliku dziennika odporności na awarie, LANROOT\\LOGS\\FT.LOG,\n
miał w chwili otwarcia ustawiony bit trwającej aktualizacji, co oznacza\n
że podczas operacji na dzienniku błędów nastąpiła awaria systemu.
.
Language=Romanian
The fault-tolerance error-log file, LANROOT\LOGS\FT.LOG, had the
update in progress bit set upon opening, which means that the
system crashed while working on the error log.
.
Language=Russian
The fault-tolerance error-log file, LANROOT\LOGS\FT.LOG, had the
update in progress bit set upon opening, which means that the
system crashed while working on the error log.
.
Language=Spanish
The fault-tolerance error-log file, LANROOT\LOGS\FT.LOG, had the
update in progress bit set upon opening, which means that the
system crashed while working on the error log.
.
Language=Turkish
The fault-tolerance error-log file, LANROOT\LOGS\FT.LOG, had the
update in progress bit set upon opening, which means that the
system crashed while working on the error log.
.
Language=Chinese
容错错误日志文件 LANROOT\\LOGS\\FT.LOG 在打开时

设置了“正在更新”位，这意味着系统在处理

该错误日志时崩溃。
.
Language=Taiwanese
容錯錯誤記錄檔 LANROOT\\LOGS\\FT.LOG 在開啟時

已設定「正在更新」位元，這表示系統在處理

該錯誤記錄時當機。
.

MessageId=3260
Severity=Success
Facility=System
SymbolicName=NELOG_Joined_Domain
Language=English
This computer has been successfully joined to domain '%1'.
.
Language=Polish
Ten komputer został pomyślnie przyłączony do domeny '%1'.
.
Language=Romanian
This computer has been successfully joined to domain '%1'.
.
Language=Russian
This computer has been successfully joined to domain '%1'.
.
Language=Spanish
This computer has been successfully joined to domain '%1'.
.
Language=Turkish
This computer has been successfully joined to domain '%1'.
.
Language=Chinese
此计算机已成功加入域 '%1'。
.
Language=Taiwanese
此電腦已成功加入網域 '%1'。
.

MessageId=3261
Severity=Success
Facility=System
SymbolicName=NELOG_Joined_Workgroup
Language=English
This computer has been successfully joined to workgroup '%1'.
.
Language=Polish
Ten komputer został pomyślnie przyłączony do grupy roboczej '%1'.
.
Language=Romanian
This computer has been successfully joined to workgroup '%1'.
.
Language=Russian
This computer has been successfully joined to workgroup '%1'.
.
Language=Spanish
This computer has been successfully joined to workgroup '%1'.
.
Language=Turkish
This computer has been successfully joined to workgroup '%1'.
.
Language=Chinese
此计算机已成功加入工作组 '%1'。
.
Language=Taiwanese
此電腦已成功加入工作群組 '%1'。
.

MessageId=3299
Severity=Success
Facility=System
SymbolicName=NELOG_OEM_Code
Language=English
%1 %2 %3 %4 %5 %6 %7 %8 %9.
.
Language=Polish
%1 %2 %3 %4 %5 %6 %7 %8 %9.
.
Language=Romanian
%1 %2 %3 %4 %5 %6 %7 %8 %9.
.
Language=Russian
%1 %2 %3 %4 %5 %6 %7 %8 %9.
.
Language=Spanish
%1 %2 %3 %4 %5 %6 %7 %8 %9.
.
Language=Turkish
%1 %2 %3 %4 %5 %6 %7 %8 %9.
.
Language=Chinese
%1 %2 %3 %4 %5 %6 %7 %8 %9.
.
Language=Taiwanese
%1 %2 %3 %4 %5 %6 %7 %8 %9.
.


;
; msgtext.h (non-public) message definitions (3300 - 3499 MTXT_BASE)
;

MessageId=3301
Severity=Success
Facility=System
SymbolicName=MTXT_3301
Language=English
Remote IPC %0
.
Language=Polish
Zdalne wywołanie IPC %0
.
Language=Romanian
Remote IPC %0
.
Language=Russian
Remote IPC %0
.
Language=Spanish
Remote IPC %0
.
Language=Turkish
Remote IPC %0
.
Language=Chinese
远程 IPC %0
.
Language=Taiwanese
遠端 IPC %0
.

MessageId=3302
Severity=Success
Facility=System
SymbolicName=MTXT_3302
Language=English
Remote Admin %0
.
Language=Polish
Administracja zdalna %0
.
Language=Romanian
Remote Admin %0
.
Language=Russian
Remote Admin %0
.
Language=Spanish
Remote Admin %0
.
Language=Turkish
Remote Admin %0
.
Language=Chinese
远程管理 %0
.
Language=Taiwanese
遠端管理 %0
.

MessageId=3303
Severity=Success
Facility=System
SymbolicName=MTXT_3303
Language=English
Logon server share %0
.
Language=Polish
Udział serwera logowania %0
.
Language=Romanian
Logon server share %0
.
Language=Russian
Logon server share %0
.
Language=Spanish
Logon server share %0
.
Language=Turkish
Logon server share %0
.
Language=Chinese
登录服务器共享 %0
.
Language=Taiwanese
登入伺服器共用 %0
.

MessageId=3304
Severity=Success
Facility=System
SymbolicName=MTXT_3304
Language=English
A network error occurred. %0
.
Language=Polish
Wystąpił błąd sieciowy. %0
.
Language=Romanian
A network error occurred. %0
.
Language=Russian
A network error occurred. %0
.
Language=Spanish
A network error occurred. %0
.
Language=Turkish
A network error occurred. %0
.
Language=Chinese
发生网络错误。%0
.
Language=Taiwanese
發生網路錯誤。%0
.

MessageId=3400
Severity=Success
Facility=System
SymbolicName=MTXT_3400
Language=English
There is not enough memory to start the Workstation service.
.
Language=Polish
Za mało dostępnej pamięci do uruchomienia usługi Stacja robocza.
.
Language=Romanian
There is not enough memory to start the Workstation service.
.
Language=Russian
There is not enough memory to start the Workstation service.
.
Language=Spanish
There is not enough memory to start the Workstation service.
.
Language=Turkish
There is not enough memory to start the Workstation service.
.
Language=Chinese
没有足够的内存来启动 Workstation 服务。
.
Language=Taiwanese
記憶體不足，無法啟動 Workstation 服務。
.

MessageId=3401
Severity=Success
Facility=System
SymbolicName=MTXT_3401
Language=English
An error occurred when reading the NETWORKS entry in the LANMAN.INI file.
.
Language=Polish
Wystąpił błąd podczas odczytywania wpisu NETWORKS w pliku LANMAN.INI.
.
Language=Romanian
An error occurred when reading the NETWORKS entry in the LANMAN.INI file.
.
Language=Russian
An error occurred when reading the NETWORKS entry in the LANMAN.INI file.
.
Language=Spanish
An error occurred when reading the NETWORKS entry in the LANMAN.INI file.
.
Language=Turkish
An error occurred when reading the NETWORKS entry in the LANMAN.INI file.
.
Language=Chinese
读取 LANMAN.INI 文件中的 NETWORKS 项时出错。
.
Language=Taiwanese
讀取 LANMAN.INI 檔案中的 NETWORKS 項目時發生錯誤。
.

MessageId=3402
Severity=Success
Facility=System
SymbolicName=MTXT_3402
Language=English
This is an invalid argument: %1.
.
Language=Polish
To jest nieprawidłowy argument: %1.
.
Language=Romanian
This is an invalid argument: %1.
.
Language=Russian
This is an invalid argument: %1.
.
Language=Spanish
This is an invalid argument: %1.
.
Language=Turkish
This is an invalid argument: %1.
.
Language=Chinese
这是一个无效参数：%1。
.
Language=Taiwanese
這是無效的引數：%1。
.

MessageId=3403
Severity=Success
Facility=System
SymbolicName=MTXT_3403
Language=English
The %1 NETWORKS entry in the LANMAN.INI file has a
syntax error and will be ignored.
.
Language=Polish
We wpisie %1 NETWORKS w pliku LANMAN.INI występuje\nbłąd składniowy; wpis ten zostanie zignorowany.
.
Language=Romanian
The %1 NETWORKS entry in the LANMAN.INI file has a
syntax error and will be ignored.
.
Language=Russian
The %1 NETWORKS entry in the LANMAN.INI file has a
syntax error and will be ignored.
.
Language=Spanish
The %1 NETWORKS entry in the LANMAN.INI file has a
syntax error and will be ignored.
.
Language=Turkish
The %1 NETWORKS entry in the LANMAN.INI file has a
syntax error and will be ignored.
.
Language=Chinese
LANMAN.INI 文件中的 %1 NETWORKS 项存在\n语法错误，将被忽略。
.
Language=Taiwanese
LANMAN.INI 檔案中的 %1 NETWORKS 項目有\n語法錯誤，將會被忽略。
.

MessageId=3404
Severity=Success
Facility=System
SymbolicName=MTXT_3404
Language=English
There are too many NETWORKS entries in the LANMAN.INI file.
.
Language=Polish
W pliku LANMAN.INI jest za dużo wpisów NETWORKS.
.
Language=Romanian
There are too many NETWORKS entries in the LANMAN.INI file.
.
Language=Russian
There are too many NETWORKS entries in the LANMAN.INI file.
.
Language=Spanish
There are too many NETWORKS entries in the LANMAN.INI file.
.
Language=Turkish
There are too many NETWORKS entries in the LANMAN.INI file.
.
Language=Chinese
LANMAN.INI 文件中的 NETWORKS 项过多。
.
Language=Taiwanese
LANMAN.INI 檔案中的 NETWORKS 項目過多。
.

MessageId=3406
Severity=Success
Facility=System
SymbolicName=MTXT_3406
Language=English
An error occurred when opening network
device driver %1 = %2.
.
Language=Polish
Wystąpił błąd podczas otwierania\nsterownika urządzenia sieciowego %1 = %2.
.
Language=Romanian
An error occurred when opening network
device driver %1 = %2.
.
Language=Russian
An error occurred when opening network
device driver %1 = %2.
.
Language=Spanish
An error occurred when opening network
device driver %1 = %2.
.
Language=Turkish
An error occurred when opening network
device driver %1 = %2.
.
Language=Chinese
打开网络设备驱动程序\n%1 = %2 时出错。
.
Language=Taiwanese
開啟網路裝置驅動程式\n%1 = %2 時發生錯誤。
.

MessageId=3407
Severity=Success
Facility=System
SymbolicName=MTXT_3407
Language=English
Device driver %1 sent a bad BiosLinkage response.
.
Language=Polish
Sterownik urządzenia %1 wysłał złą odpowiedź BiosLinkage.
.
Language=Romanian
Device driver %1 sent a bad BiosLinkage response.
.
Language=Russian
Device driver %1 sent a bad BiosLinkage response.
.
Language=Spanish
Device driver %1 sent a bad BiosLinkage response.
.
Language=Turkish
Device driver %1 sent a bad BiosLinkage response.
.
Language=Chinese
设备驱动程序 %1 发送了错误的 BiosLinkage 响应。
.
Language=Taiwanese
裝置驅動程式 %1 傳送了錯誤的 BiosLinkage 回應。
.

MessageId=3408
Severity=Success
Facility=System
SymbolicName=MTXT_3408
Language=English
The program cannot be used with this operating system.
.
Language=Polish
Nie można użyć tego programu w tym systemie operacyjnym.
.
Language=Romanian
The program cannot be used with this operating system.
.
Language=Russian
The program cannot be used with this operating system.
.
Language=Spanish
The program cannot be used with this operating system.
.
Language=Turkish
The program cannot be used with this operating system.
.
Language=Chinese
此程序不能用于这个操作系统。
.
Language=Taiwanese
此程式不能用於這個作業系統。
.

MessageId=3409
Severity=Success
Facility=System
SymbolicName=MTXT_3409
Language=English
The redirector is already installed.
.
Language=Polish
Readresator jest już zainstalowany.
.
Language=Romanian
The redirector is already installed.
.
Language=Russian
The redirector is already installed.
.
Language=Spanish
The redirector is already installed.
.
Language=Turkish
The redirector is already installed.
.
Language=Chinese
已安装重定向程序。
.
Language=Taiwanese
已經安裝重導向器。
.

MessageId=3410
Severity=Success
Facility=System
SymbolicName=MTXT_3410
Language=English
Installing NETWKSTA.SYS Version %1.%2.%3  (%4)

.
Language=Polish
Instalowanie NETWKSTA.SYS wersja %1.%2.%3  (%4)\n
.
Language=Romanian
Installing NETWKSTA.SYS Version %1.%2.%3  (%4)

.
Language=Russian
Installing NETWKSTA.SYS Version %1.%2.%3  (%4)

.
Language=Spanish
Installing NETWKSTA.SYS Version %1.%2.%3  (%4)

.
Language=Turkish
Installing NETWKSTA.SYS Version %1.%2.%3  (%4)

.
Language=Chinese
正在安装 NETWKSTA.SYS 版本 %1.%2.%3  (%4)\n
.
Language=Taiwanese
正在安裝 NETWKSTA.SYS 版本 %1.%2.%3  (%4)\n
.

MessageId=3411
Severity=Success
Facility=System
SymbolicName=MTXT_3411
Language=English
There was an error installing NETWKSTA.SYS.

Press ENTER to continue.
.
Language=Polish
Wystąpił błąd podczas instalowania pliku NETWKSTA.SYS.\n\n
Naciśnij klawisz ENTER, aby kontynuować.
.
Language=Romanian
There was an error installing NETWKSTA.SYS.

Press ENTER to continue.
.
Language=Russian
There was an error installing NETWKSTA.SYS.

Press ENTER to continue.
.
Language=Spanish
There was an error installing NETWKSTA.SYS.

Press ENTER to continue.
.
Language=Turkish
There was an error installing NETWKSTA.SYS.

Press ENTER to continue.
.
Language=Chinese
安装 NETWKSTA.SYS 时出错。


按 ENTER 键继续。
.
Language=Taiwanese
安裝 NETWKSTA.SYS 時發生錯誤。


請按 ENTER 繼續。
.

MessageId=3412
Severity=Success
Facility=System
SymbolicName=MTXT_3412
Language=English
Resolver linkage problem.
.
Language=Polish
Problem z połączeniem programu rozpoznawania nazw.
.
Language=Romanian
Resolver linkage problem.
.
Language=Russian
Resolver linkage problem.
.
Language=Spanish
Resolver linkage problem.
.
Language=Turkish
Resolver linkage problem.
.
Language=Chinese
解析程序链接问题。
.
Language=Taiwanese
解析器連結問題。
.

MessageId=3413
Severity=Success
Facility=System
SymbolicName=MTXT_3413
Language=English
Your logon time at %1 ends at %2.
Please clean up and log off.
.
Language=Polish
Czas logowania na %1 kończy się o %2.\n
Zakończ pracę programów i wyloguj się.
.
Language=Romanian
Your logon time at %1 ends at %2.
Please clean up and log off.
.
Language=Russian
Your logon time at %1 ends at %2.
Please clean up and log off.
.
Language=Spanish
Your logon time at %1 ends at %2.
Please clean up and log off.
.
Language=Turkish
Your logon time at %1 ends at %2.
Please clean up and log off.
.
Language=Chinese
您在 %1 的登录时间将在 %2 结束。

请进行清理并注销。
.
Language=Taiwanese
您在 %1 的登入時間將於 %2 結束。

請進行清理並登出。
.

MessageId=3414
Severity=Success
Facility=System
SymbolicName=MTXT_3414
Language=English
You will be automatically disconnected at %1.
.
Language=Polish
Nastąpi automatyczne odłączenie o %1.
.
Language=Romanian
You will be automatically disconnected at %1.
.
Language=Russian
You will be automatically disconnected at %1.
.
Language=Spanish
You will be automatically disconnected at %1.
.
Language=Turkish
You will be automatically disconnected at %1.
.
Language=Chinese
您将在 %1 被自动断开连接。
.
Language=Taiwanese
您將於 %1 自動中斷連線。
.

MessageId=3415
Severity=Success
Facility=System
SymbolicName=MTXT_3415
Language=English
Your logon time at %1 has ended.
.
Language=Polish
Czas logowania na %1 zakończył się.
.
Language=Romanian
Your logon time at %1 has ended.
.
Language=Russian
Your logon time at %1 has ended.
.
Language=Spanish
Your logon time at %1 has ended.
.
Language=Turkish
Your logon time at %1 has ended.
.
Language=Chinese
您在 %1 的登录时间已结束。
.
Language=Taiwanese
您在 %1 的登入時間已經結束。
.

MessageId=3416
Severity=Success
Facility=System
SymbolicName=MTXT_3416
Language=English
Your logon time at %1 ended at %2.
.
Language=Polish
Czas logowania na %1 zakończył się o %2.
.
Language=Romanian
Your logon time at %1 ended at %2.
.
Language=Russian
Your logon time at %1 ended at %2.
.
Language=Spanish
Your logon time at %1 ended at %2.
.
Language=Turkish
Your logon time at %1 ended at %2.
.
Language=Chinese
您在 %1 的登录时间已于 %2 结束。
.
Language=Taiwanese
您在 %1 的登入時間已於 %2 結束。
.

MessageId=3417
Severity=Success
Facility=System
SymbolicName=MTXT_3417
Language=English
WARNING: You have until %1 to logoff. If you
have not logged off at this time, your session will be
disconnected, and any open files or devices you
have open may lose data.
.
Language=Polish
OSTRZEŻENIE: Masz czas na wylogowanie się do %1. Jeśli tego\n
nie zrobisz, sesja zostanie odłączona, a dane we wszystkich\n
otwartych plikach i urządzeniach mogą być utracone.
.
Language=Romanian
WARNING: You have until %1 to logoff. If you
have not logged off at this time, your session will be
disconnected, and any open files or devices you
have open may lose data.
.
Language=Russian
WARNING: You have until %1 to logoff. If you
have not logged off at this time, your session will be
disconnected, and any open files or devices you
have open may lose data.
.
Language=Spanish
WARNING: You have until %1 to logoff. If you
have not logged off at this time, your session will be
disconnected, and any open files or devices you
have open may lose data.
.
Language=Turkish
WARNING: You have until %1 to logoff. If you
have not logged off at this time, your session will be
disconnected, and any open files or devices you
have open may lose data.
.
Language=Chinese
警告：您必须在 %1 之前注销。如果到时您

尚未注销，您的会话将被断开连接，

您打开的任何文件或设备

都可能丢失数据。
.
Language=Taiwanese
警告：您必須在 %1 之前登出。如果在

此時尚未登出，您的工作階段將會

中斷連線，且任何開啟的檔案或裝置

都可能會遺失資料。
.

MessageId=3418
Severity=Success
Facility=System
SymbolicName=MTXT_3418
Language=English
WARNING: You must log off at %1 now.  You have
two minutes to log off, or you will be disconnected.
.
Language=Polish
OSTRZEŻENIE: Musisz wylogować się o %1. Masz na to jeszcze\n
dwie minuty, w przeciwnym razie odłączenie nastąpi samoczynnie.
.
Language=Romanian
WARNING: You must log off at %1 now.  You have
two minutes to log off, or you will be disconnected.
.
Language=Russian
WARNING: You must log off at %1 now.  You have
two minutes to log off, or you will be disconnected.
.
Language=Spanish
WARNING: You must log off at %1 now.  You have
two minutes to log off, or you will be disconnected.
.
Language=Turkish
WARNING: You must log off at %1 now.  You have
two minutes to log off, or you will be disconnected.
.
Language=Chinese
警告：您现在必须在 %1 注销。您有

两分钟时间注销，否则将被断开连接。
.
Language=Taiwanese
警告：您現在必須在 %1 登出。您有

兩分鐘的時間可以登出，否則將會中斷連線。
.

MessageId=3419
Severity=Success
Facility=System
SymbolicName=MTXT_3419
Language=English
You have open files or devices, and a forced
disconnection may cause you to lose data.
.
Language=Polish
Masz otwarte pliki lub urządzenia, a wymuszone odłączenie\n
może spowodować utratę danych.
.
Language=Romanian
You have open files or devices, and a forced
disconnection may cause you to lose data.
.
Language=Russian
You have open files or devices, and a forced
disconnection may cause you to lose data.
.
Language=Spanish
You have open files or devices, and a forced
disconnection may cause you to lose data.
.
Language=Turkish
You have open files or devices, and a forced
disconnection may cause you to lose data.
.
Language=Chinese
您有打开的文件或设备，强制断开连接

可能会导致您丢失数据。
.
Language=Taiwanese
您有開啟的檔案或裝置，強制中斷

連線可能會導致您遺失資料。
.

MessageId=3420
Severity=Success
Facility=System
SymbolicName=MTXT_3420
Language=English
Default Share for Internal Use %0
.
Language=Polish
Domyślny udział do użytku wewnętrznego %0
.
Language=Romanian
Default Share for Internal Use %0
.
Language=Russian
Default Share for Internal Use %0
.
Language=Spanish
Default Share for Internal Use %0
.
Language=Turkish
Default Share for Internal Use %0
.
Language=Chinese
供内部使用的默认共享 %0
.
Language=Taiwanese
內部使用的預設共用 %0
.

MessageId=3421
Severity=Success
Facility=System
SymbolicName=MTXT_3421
Language=English
Messenger Service %0
.
Language=Polish
Usługa Posłaniec %0
.
Language=Romanian
Messenger Service %0
.
Language=Russian
Messenger Service %0
.
Language=Spanish
Messenger Service %0
.
Language=Turkish
Messenger Service %0
.
Language=Chinese
信使服务 %0
.
Language=Taiwanese
信差服務 %0
.


;
; apperr.h (non-public) message definitions (3500 - 3999 APPERR_BASE)
;

MessageId=3500
Severity=Success
Facility=System
SymbolicName=APPERR_3500
Language=English
The command completed successfully.
.
Language=Polish
Polecenie zostało wykonane pomyślnie.
.
Language=Romanian
Comanda a fost executată cu succes.
.
Language=Russian
Команда успешно выполнена.
.
Language=Spanish
The command completed successfully.
.
Language=Turkish
Komut başarılı bir şekilde çalıştırıldı.
.
Language=Chinese
命令执行成功。
.
Language=Taiwanese
命令已經成功完成。
.

MessageId=3501
Severity=Success
Facility=System
SymbolicName=APPERR_3501
Language=English
You used an invalid option.
.
Language=Polish
Została użyta nieprawidłowa opcja.
.
Language=Romanian
You used an invalid option.
.
Language=Russian
You used an invalid option.
.
Language=Spanish
You used an invalid option.
.
Language=Turkish
You used an invalid option.
.
Language=Chinese
您使用了无效的选项。
.
Language=Taiwanese
您使用了無效的選項。
.

MessageId=3502
Severity=Success
Facility=System
SymbolicName=APPERR_3502
Language=English
System error %1 has occurred.
.
Language=Polish
Wystąpił błąd systemu %1.
.
Language=Romanian
A survenit eroarea de sistem %1.
.
Language=Russian
Произошла системная ошибка: %1.
.
Language=Spanish
System error %1 has occurred.
.
Language=Turkish
%1 sistem hatâsı oldu.
.
Language=Chinese
发生了系统错误 %1。
.
Language=Taiwanese
發生系統錯誤 %1。
.

MessageId=3503
Severity=Success
Facility=System
SymbolicName=APPERR_3503
Language=English
The command contains an invalid number of arguments.
.
Language=Polish
Polecenie zawiera nieprawidłową liczbę argumentów.
.
Language=Romanian
The command contains an invalid number of arguments.
.
Language=Russian
The command contains an invalid number of arguments.
.
Language=Spanish
The command contains an invalid number of arguments.
.
Language=Turkish
The command contains an invalid number of arguments.
.
Language=Chinese
此命令包含无效的参数个数。
.
Language=Taiwanese
命令包含無效的引數數目。
.

MessageId=3504
Severity=Success
Facility=System
SymbolicName=APPERR_3504
Language=English
The command completed with one or more errors.
.
Language=Polish
Zakończono wykonywanie polecenia, przy czym wystąpił przynajmniej jeden błąd.
.
Language=Romanian
The command completed with one or more errors.
.
Language=Russian
The command completed with one or more errors.
.
Language=Spanish
The command completed with one or more errors.
.
Language=Turkish
The command completed with one or more errors.
.
Language=Chinese
命令已完成，但出现一个或多个错误。
.
Language=Taiwanese
命令完成，但發生一個或多個錯誤。
.

MessageId=3505
Severity=Success
Facility=System
SymbolicName=APPERR_3505
Language=English
You used an option with an invalid value.
.
Language=Polish
Użyto opcji o nieprawidłowej wartości.
.
Language=Romanian
You used an option with an invalid value.
.
Language=Russian
You used an option with an invalid value.
.
Language=Spanish
You used an option with an invalid value.
.
Language=Turkish
You used an option with an invalid value.
.
Language=Chinese
您使用了带有无效值的选项。
.
Language=Taiwanese
您使用了一個具有無效值的選項。
.

MessageId=3506
Severity=Success
Facility=System
SymbolicName=APPERR_3506
Language=English
The option %1 is unknown.
.
Language=Polish
Opcja %1 jest nieznana.
.
Language=Romanian
The option %1 is unknown.
.
Language=Russian
The option %1 is unknown.
.
Language=Spanish
The option %1 is unknown.
.
Language=Turkish
The option %1 is unknown.
.
Language=Chinese
选项 %1 未知。
.
Language=Taiwanese
選項 %1 不明。
.

MessageId=3507
Severity=Success
Facility=System
SymbolicName=APPERR_3507
Language=English
Option %1 is ambiguous.
.
Language=Polish
Opcja %1 jest niejednoznaczna.
.
Language=Romanian
Option %1 is ambiguous.
.
Language=Russian
Option %1 is ambiguous.
.
Language=Spanish
Option %1 is ambiguous.
.
Language=Turkish
Option %1 is ambiguous.
.
Language=Chinese
选项 %1 不明确。
.
Language=Taiwanese
選項 %1 不明確。
.

MessageId=3510
Severity=Success
Facility=System
SymbolicName=APPERR_3510
Language=English
A command was used with conflicting switches.
.
Language=Polish
Zostało użyte polecenie o sprzecznych przełącznikach.
.
Language=Romanian
A command was used with conflicting switches.
.
Language=Russian
A command was used with conflicting switches.
.
Language=Spanish
A command was used with conflicting switches.
.
Language=Turkish
A command was used with conflicting switches.
.
Language=Chinese
命令使用了相互冲突的开关。
.
Language=Taiwanese
命令使用了互相衝突的開關。
.

MessageId=3511
Severity=Success
Facility=System
SymbolicName=APPERR_3511
Language=English
Could not find subprogram %1.
.
Language=Polish
Nie można odnaleźć podprogramu %1.
.
Language=Romanian
Could not find subprogram %1.
.
Language=Russian
Could not find subprogram %1.
.
Language=Spanish
Could not find subprogram %1.
.
Language=Turkish
Could not find subprogram %1.
.
Language=Chinese
找不到子程序 %1。
.
Language=Taiwanese
找不到子程式 %1。
.

MessageId=3512
Severity=Success
Facility=System
SymbolicName=APPERR_3512
Language=English
The software requires a newer version of the operating
system.
.
Language=Polish
To oprogramowanie wymaga nowszej wersji systemu\noperacyjnego.
.
Language=Romanian
The software requires a newer version of the operating
system.
.
Language=Russian
The software requires a newer version of the operating
system.
.
Language=Spanish
The software requires a newer version of the operating
system.
.
Language=Turkish
The software requires a newer version of the operating
system.
.
Language=Chinese
该软件需要更高版本的\n操作系统。
.
Language=Taiwanese
此軟體需要較新版本的\n作業系統。
.

MessageId=3513
Severity=Success
Facility=System
SymbolicName=APPERR_3513
Language=English
More data is available than can be returned by LiberNT.
.
Language=Polish
Dostępnych jest więcej danych niż może zwrócić system LiberNT.
.
Language=Romanian
More data is available than can be returned by LiberNT.
.
Language=Russian
More data is available than can be returned by LiberNT.
.
Language=Spanish
More data is available than can be returned by LiberNT.
.
Language=Turkish
More data is available than can be returned by LiberNT.
.
Language=Chinese
可用数据超出了操作系统可\n返回的范围。
.
Language=Taiwanese
可用的資料超過作業系統所能\n傳回的資料量。
.

MessageId=3514
Severity=Success
Facility=System
SymbolicName=APPERR_3514
Language=English
More help is available by typing NET HELPMSG %1.
.
Language=Polish
Dostępne są dalsze informacje Pomocy; aby je uzyskać, wpisz NET HELPMSG %1.
.
Language=Romanian
More help is available by typing NET HELPMSG %1.
.
Language=Russian
More help is available by typing NET HELPMSG %1.
.
Language=Spanish
More help is available by typing NET HELPMSG %1.
.
Language=Turkish
More help is available by typing NET HELPMSG %1.
.
Language=Chinese
请键入 NET HELPMSG %1 以获得更多帮助。
.
Language=Taiwanese
請輸入 NET HELPMSG %1 以取得其他說明。
.

MessageId=3515
Severity=Success
Facility=System
SymbolicName=APPERR_3515
Language=English
This command can be used only on a Windows Domain Controller.
.
Language=Polish
Tego polecenia można używać tylko na kontrolerze domeny systemu LiberNT.
.
Language=Romanian
This command can be used only on a Windows Domain Controller.
.
Language=Russian
This command can be used only on a Windows Domain Controller.
.
Language=Spanish
This command can be used only on a Windows Domain Controller.
.
Language=Turkish
This command can be used only on a Windows Domain Controller.
.
Language=Chinese
此命令只能在域控制器上使用。
.
Language=Taiwanese
此命令只能用於網域控制站。
.

MessageId=3516
Severity=Success
Facility=System
SymbolicName=APPERR_3516
Language=English
This command cannot be used on a Windows Domain Controller.
.
Language=Polish
Tego polecenia nie można używać na kontrolerze domeny systemu LiberNT.
.
Language=Romanian
This command cannot be used on a Windows Domain Controller.
.
Language=Russian
This command cannot be used on a Windows Domain Controller.
.
Language=Spanish
This command cannot be used on a Windows Domain Controller.
.
Language=Turkish
This command cannot be used on a Windows Domain Controller.
.
Language=Chinese
此命令不能用于域控制器。
.
Language=Taiwanese
此命令無法用於網域控制站。
.

MessageId=3520
Severity=Success
Facility=System
SymbolicName=APPERR_3520
Language=English
These LiberNT services are started:
.
Language=Polish
Uruchomiono następujące usługi systemu LiberNT:
.
Language=Romanian
These LiberNT services are started:
.
Language=Russian
These LiberNT services are started:
.
Language=Spanish
These LiberNT services are started:
.
Language=Turkish
These LiberNT services are started:
.
Language=Chinese
这些服务已经启动：
.
Language=Taiwanese
已啟動下列服務：
.

MessageId=3521
Severity=Success
Facility=System
SymbolicName=APPERR_3521
Language=English
The %1 service is not started.
.
Language=Polish
Usługa %1 nie została uruchomiona.
.
Language=Romanian
The %1 service is not started.
.
Language=Russian
The %1 service is not started.
.
Language=Spanish
The %1 service is not started.
.
Language=Turkish
The %1 service is not started.
.
Language=Chinese
%1 服务尚未启动。
.
Language=Taiwanese
%1 服務尚未啟動。
.

MessageId=3522
Severity=Success
Facility=System
SymbolicName=APPERR_3522
Language=English
The %1 service is starting%0
.
Language=Polish
Usługa %1 jest właśnie uruchamiana%0
.
Language=Romanian
The %1 service is starting%0
.
Language=Russian
The %1 service is starting%0
.
Language=Spanish
The %1 service is starting%0
.
Language=Turkish
The %1 service is starting%0
.
Language=Chinese
%1 服务正在启动%0
.
Language=Taiwanese
%1 服務正在啟動%0
.

MessageId=3523
Severity=Success
Facility=System
SymbolicName=APPERR_3523
Language=English
The %1 service could not be started.
.
Language=Polish
Nie można uruchomić usługi %1.
.
Language=Romanian
The %1 service could not be started.
.
Language=Russian
The %1 service could not be started.
.
Language=Spanish
The %1 service could not be started.
.
Language=Turkish
The %1 service could not be started.
.
Language=Chinese
无法启动 %1 服务。
.
Language=Taiwanese
無法啟動 %1 服務。
.

MessageId=3524
Severity=Success
Facility=System
SymbolicName=APPERR_3524
Language=English
The %1 service was started successfully.
.
Language=Polish
Pomyślnie uruchomiono usługę %1.
.
Language=Romanian
The %1 service was started successfully.
.
Language=Russian
The %1 service was started successfully.
.
Language=Spanish
The %1 service was started successfully.
.
Language=Turkish
The %1 service was started successfully.
.
Language=Chinese
%1 服务已经启动成功。
.
Language=Taiwanese
%1 服務已經成功啟動。
.

MessageId=3525
Severity=Success
Facility=System
SymbolicName=APPERR_3525
Language=English
Stopping the Workstation service also stops the Server service.
.
Language=Polish
Zatrzymanie usługi Stacja robocza spowoduje także zatrzymanie usługi Serwer.
.
Language=Romanian
Stopping the Workstation service also stops the Server service.
.
Language=Russian
Stopping the Workstation service also stops the Server service.
.
Language=Spanish
Stopping the Workstation service also stops the Server service.
.
Language=Turkish
Stopping the Workstation service also stops the Server service.
.
Language=Chinese
停止 Workstation 服务也会停止 Server 服务。
.
Language=Taiwanese
停止 Workstation 服務也會同時停止 Server 服務。
.

MessageId=3526
Severity=Success
Facility=System
SymbolicName=APPERR_3526
Language=English
The workstation has open files.
.
Language=Polish
Na stacji roboczej są otwarte pliki.
.
Language=Romanian
The workstation has open files.
.
Language=Russian
The workstation has open files.
.
Language=Spanish
The workstation has open files.
.
Language=Turkish
The workstation has open files.
.
Language=Chinese
工作站上有打开的文件。
.
Language=Taiwanese
工作站上有開啟的檔案。
.

MessageId=3527
Severity=Success
Facility=System
SymbolicName=APPERR_3527
Language=English
The %1 service is stopping%0
.
Language=Polish
Usługa %1 jest właśnie zatrzymywana%0
.
Language=Romanian
The %1 service is stopping%0
.
Language=Russian
The %1 service is stopping%0
.
Language=Spanish
The %1 service is stopping%0
.
Language=Turkish
The %1 service is stopping%0
.
Language=Chinese
%1 服务正在停止%0
.
Language=Taiwanese
%1 服務正在停止%0
.

MessageId=3528
Severity=Success
Facility=System
SymbolicName=APPERR_3528
Language=English
The %1 service could not be stopped.
.
Language=Polish
Nie można zatrzymać usługi %1.
.
Language=Romanian
The %1 service could not be stopped.
.
Language=Russian
The %1 service could not be stopped.
.
Language=Spanish
The %1 service could not be stopped.
.
Language=Turkish
The %1 service could not be stopped.
.
Language=Chinese
无法停止 %1 服务。
.
Language=Taiwanese
無法停止 %1 服務。
.

MessageId=3529
Severity=Success
Facility=System
SymbolicName=APPERR_3529
Language=English
The %1 service was stopped successfully.
.
Language=Polish
Usługa %1 została zatrzymana pomyślnie.
.
Language=Romanian
The %1 service was stopped successfully.
.
Language=Russian
The %1 service was stopped successfully.
.
Language=Spanish
The %1 service was stopped successfully.
.
Language=Turkish
The %1 service was stopped successfully.
.
Language=Chinese
%1 服务已成功停止。
.
Language=Taiwanese
%1 服務已經成功停止。
.

MessageId=3530
Severity=Success
Facility=System
SymbolicName=APPERR_3530
Language=English
The following services are dependent on the %1 service.
Stopping the %1 service will also stop these services.
.
Language=Polish
Następujące usługi są zależne od usługi %1.\nZatrzymanie usługi %1 spowoduje także zatrzymanie tych usług.
.
Language=Romanian
The following services are dependent on the %1 service.
Stopping the %1 service will also stop these services.
.
Language=Russian
The following services are dependent on the %1 service.
Stopping the %1 service will also stop these services.
.
Language=Spanish
The following services are dependent on the %1 service.
Stopping the %1 service will also stop these services.
.
Language=Turkish
The following services are dependent on the %1 service.
Stopping the %1 service will also stop these services.
.
Language=Chinese
以下服务依赖于 %1 服务。\n停止 %1 服务也会停止这些服务。
.
Language=Taiwanese
下列服務相依於 %1 服務。\n停止 %1 服務也會同時停止這些服務。
.

MessageId=3533
Severity=Success
Facility=System
SymbolicName=APPERR_3533
Language=English
The service is starting or stopping.  Please try again later.
.
Language=Polish
Usługa jest właśnie uruchamiana lub zatrzymywana.  Spróbuj ponownie później.
.
Language=Romanian
The service is starting or stopping.  Please try again later.
.
Language=Russian
The service is starting or stopping.  Please try again later.
.
Language=Spanish
The service is starting or stopping.  Please try again later.
.
Language=Turkish
The service is starting or stopping.  Please try again later.
.
Language=Chinese
服务正在启动或停止，请稍后再试。
.
Language=Taiwanese
服務正在啟動或停止中。請稍後再試。
.

MessageId=3534
Severity=Success
Facility=System
SymbolicName=APPERR_3534
Language=English
The service did not report an error.
.
Language=Polish
Usługa nie zaraportowała błędu.
.
Language=Romanian
The service did not report an error.
.
Language=Russian
The service did not report an error.
.
Language=Spanish
The service did not report an error.
.
Language=Turkish
The service did not report an error.
.
Language=Chinese
服务没有报告任何错误。
.
Language=Taiwanese
服務沒有回報任何錯誤。
.

MessageId=3535
Severity=Success
Facility=System
SymbolicName=APPERR_3535
Language=English
An error occurred controlling the device.
.
Language=Polish
Podczas sterowania urządzeniem wystąpił błąd.
.
Language=Romanian
An error occurred controlling the device.
.
Language=Russian
An error occurred controlling the device.
.
Language=Spanish
An error occurred controlling the device.
.
Language=Turkish
An error occurred controlling the device.
.
Language=Chinese
控制设备时出错。
.
Language=Taiwanese
控制裝置時發生錯誤。
.

MessageId=3536
Severity=Success
Facility=System
SymbolicName=APPERR_3536
Language=English
The %1 service was continued successfully.
.
Language=Polish
Pomyślnie kontynuowano działanie usługi %1.
.
Language=Romanian
The %1 service was continued successfully.
.
Language=Russian
The %1 service was continued successfully.
.
Language=Spanish
The %1 service was continued successfully.
.
Language=Turkish
The %1 service was continued successfully.
.
Language=Chinese
已成功继续 %1 服务。
.
Language=Taiwanese
已成功繼續 %1 服務。
.

MessageId=3537
Severity=Success
Facility=System
SymbolicName=APPERR_3537
Language=English
The %1 service was paused successfully.
.
Language=Polish
Pomyślnie wstrzymano działanie usługi %1.
.
Language=Romanian
The %1 service was paused successfully.
.
Language=Russian
The %1 service was paused successfully.
.
Language=Spanish
The %1 service was paused successfully.
.
Language=Turkish
The %1 service was paused successfully.
.
Language=Chinese
已成功暂停 %1 服务。
.
Language=Taiwanese
已成功暫停 %1 服務。
.

MessageId=3538
Severity=Success
Facility=System
SymbolicName=APPERR_3538
Language=English
The %1 service failed to resume.
.
Language=Polish
Wznowienie działania usługi %1 nie powiodło się.
.
Language=Romanian
The %1 service failed to resume.
.
Language=Russian
The %1 service failed to resume.
.
Language=Spanish
The %1 service failed to resume.
.
Language=Turkish
The %1 service failed to resume.
.
Language=Chinese
%1 服务恢复失败。
.
Language=Taiwanese
%1 服務恢復失敗。
.

MessageId=3539
Severity=Success
Facility=System
SymbolicName=APPERR_3539
Language=English
The %1 service failed to pause.
.
Language=Polish
Wstrzymanie działania usługi %1 nie powiodło się.
.
Language=Romanian
The %1 service failed to pause.
.
Language=Russian
The %1 service failed to pause.
.
Language=Spanish
The %1 service failed to pause.
.
Language=Turkish
The %1 service failed to pause.
.
Language=Chinese
%1 服务暂停失败。
.
Language=Taiwanese
%1 服務暫停失敗。
.

MessageId=3540
Severity=Success
Facility=System
SymbolicName=APPERR_3540
Language=English
The %1 service continue is pending%0
.
Language=Polish
Trwa oczekiwanie na wznowienie działania usługi %1%0
.
Language=Romanian
The %1 service continue is pending%0
.
Language=Russian
The %1 service continue is pending%0
.
Language=Spanish
The %1 service continue is pending%0
.
Language=Turkish
The %1 service continue is pending%0
.
Language=Chinese
%1 服务正在等待继续%0
.
Language=Taiwanese
%1 服務正等待繼續%0
.

MessageId=3541
Severity=Success
Facility=System
SymbolicName=APPERR_3541
Language=English
The %1 service pause is pending%0
.
Language=Polish
Trwa oczekiwanie na wstrzymanie działania usługi %1%0
.
Language=Romanian
The %1 service pause is pending%0
.
Language=Russian
The %1 service pause is pending%0
.
Language=Spanish
The %1 service pause is pending%0
.
Language=Turkish
The %1 service pause is pending%0
.
Language=Chinese
%1 服务正在等待暂停%0
.
Language=Taiwanese
%1 服務正等待暫停%0
.

MessageId=3542
Severity=Success
Facility=System
SymbolicName=APPERR_3542
Language=English
%1 was continued successfully.
.
Language=Polish
Pomyślnie wznowiono działanie usługi %1.
.
Language=Romanian
%1 was continued successfully.
.
Language=Russian
%1 was continued successfully.
.
Language=Spanish
%1 was continued successfully.
.
Language=Turkish
%1 was continued successfully.
.
Language=Chinese
已成功继续 %1。
.
Language=Taiwanese
已成功繼續 %1。
.

MessageId=3543
Severity=Success
Facility=System
SymbolicName=APPERR_3543
Language=English
%1 was paused successfully.
.
Language=Polish
Pomyślnie wstrzymano działanie usługi %1.
.
Language=Romanian
%1 was paused successfully.
.
Language=Russian
%1 was paused successfully.
.
Language=Spanish
%1 was paused successfully.
.
Language=Turkish
%1 was paused successfully.
.
Language=Chinese
已成功暂停 %1。
.
Language=Taiwanese
已成功暫停 %1。
.

MessageId=3544
Severity=Success
Facility=System
SymbolicName=APPERR_3544
Language=English
The %1 service has been started by another process and is pending.%0
.
Language=Polish
Usługa %1 została uruchomiona przez inny proces i jest w stanie oczekiwania.%0
.
Language=Romanian
The %1 service has been started by another process and is pending.%0
.
Language=Russian
The %1 service has been started by another process and is pending.%0
.
Language=Spanish
The %1 service has been started by another process and is pending.%0
.
Language=Turkish
The %1 service has been started by another process and is pending.%0
.
Language=Chinese
%1 服务已由另一个进程启动，目前正处于挂起状态。%0
.
Language=Taiwanese
%1 服務已由另一個處理程序啟動，目前正處於擱置狀態。%0
.

MessageId=3547
Severity=Success
Facility=System
SymbolicName=APPERR_3547
Language=English
A service specific error occurred: %1.
.
Language=Polish
Wystąpił błąd specyficzny dla usługi: %1.
.
Language=Romanian
A service specific error occurred: %1.
.
Language=Russian
A service specific error occurred: %1.
.
Language=Spanish
A service specific error occurred: %1.
.
Language=Turkish
A service specific error occurred: %1.
.
Language=Chinese
发生特定于服务的错误：%1。
.
Language=Taiwanese
發生服務特定錯誤：%1。
.


MessageId=3660
Severity=Success
Facility=System
SymbolicName=APPERR_3660
Language=English
These workstations have sessions on this server:
.
Language=Polish
Te stacje robocze mają sesje na tym serwerze:
.
Language=Romanian
These workstations have sessions on this server:
.
Language=Russian
These workstations have sessions on this server:
.
Language=Spanish
These workstations have sessions on this server:
.
Language=Turkish
These workstations have sessions on this server:
.
Language=Chinese
这些工作站在此服务器上有会话：
.
Language=Taiwanese
這些工作站在這部伺服器上有工作階段：
.

MessageId=3661
Severity=Success
Facility=System
SymbolicName=APPERR_3661
Language=English
These workstations have sessions with open files on this server:
.
Language=Polish
Te stacje robocze mają sesje z otwartymi plikami na tym serwerze:
.
Language=Romanian
These workstations have sessions with open files on this server:
.
Language=Russian
These workstations have sessions with open files on this server:
.
Language=Spanish
These workstations have sessions with open files on this server:
.
Language=Turkish
These workstations have sessions with open files on this server:
.
Language=Chinese
这些工作站在此服务器上有打开文件的会话：
.
Language=Taiwanese
這些工作站在這部伺服器上有開啟檔案的工作階段：
.

MessageId=3666
Severity=Success
Facility=System
SymbolicName=APPERR_3666
Language=English
The message alias is forwarded.
.
Language=Polish
Alias komunikatu został przesłany dalej.
.
Language=Romanian
The message alias is forwarded.
.
Language=Russian
The message alias is forwarded.
.
Language=Spanish
The message alias is forwarded.
.
Language=Turkish
The message alias is forwarded.
.
Language=Chinese
消息别名已被转发。
.
Language=Taiwanese
訊息別名已轉寄。
.

MessageId=3670
Severity=Success
Facility=System
SymbolicName=APPERR_3670
Language=English
You have these remote connections:
.
Language=Polish
Masz następujące połączenia zdalne:
.
Language=Romanian
You have these remote connections:
.
Language=Russian
You have these remote connections:
.
Language=Spanish
You have these remote connections:
.
Language=Turkish
You have these remote connections:
.
Language=Chinese
您有下列远程连接：
.
Language=Taiwanese
您有下列遠端連線：
.

MessageId=3671
Severity=Success
Facility=System
SymbolicName=APPERR_3671
Language=English
Continuing will cancel the connections.
.
Language=Polish
Kontynuowanie działania spowoduje anulowanie tych połączeń.
.
Language=Romanian
Continuing will cancel the connections.
.
Language=Russian
Continuing will cancel the connections.
.
Language=Spanish
Continuing will cancel the connections.
.
Language=Turkish
Continuing will cancel the connections.
.
Language=Chinese
继续操作将取消这些连接。
.
Language=Taiwanese
繼續操作將會取消連線。
.

MessageId=3675
Severity=Success
Facility=System
SymbolicName=APPERR_3675
Language=English
The session from %1 has open files.
.
Language=Polish
Sesja z %1 ma otwarte pliki.
.
Language=Romanian
The session from %1 has open files.
.
Language=Russian
The session from %1 has open files.
.
Language=Spanish
The session from %1 has open files.
.
Language=Turkish
The session from %1 has open files.
.
Language=Chinese
来自 %1 的会话有打开的文件。
.
Language=Taiwanese
來自 %1 的工作階段有開啟的檔案。
.

MessageId=3676
Severity=Success
Facility=System
SymbolicName=APPERR_3676
Language=English
New connections will be remembered.
.
Language=Polish
Nowe połączenia zostaną zapamiętane.
.
Language=Romanian
New connections will be remembered.
.
Language=Russian
New connections will be remembered.
.
Language=Spanish
New connections will be remembered.
.
Language=Turkish
New connections will be remembered.
.
Language=Chinese
将记住新连接。
.
Language=Taiwanese
將會記住新的連線。
.

MessageId=3677
Severity=Success
Facility=System
SymbolicName=APPERR_3677
Language=English
New connections will not be remembered.
.
Language=Polish
Nowe połączenia nie zostaną zapamiętane.
.
Language=Romanian
New connections will not be remembered.
.
Language=Russian
New connections will not be remembered.
.
Language=Spanish
New connections will not be remembered.
.
Language=Turkish
New connections will not be remembered.
.
Language=Chinese
将不记住新连接。
.
Language=Taiwanese
將不會記住新的連線。
.

MessageId=3678
Severity=Success
Facility=System
SymbolicName=APPERR_3678
Language=English
An error occurred while saving your profile : Access Denied. The state of your remembered connections has not changed.
.
Language=Polish
Wystąpił błąd podczas zapisywania profilu. Stan zapamiętanych połączeń nie zmienił się.
.
Language=Romanian
An error occurred while saving your profile : Access Denied. The state of your remembered connections has not changed.
.
Language=Russian
An error occurred while saving your profile : Access Denied. The state of your remembered connections has not changed.
.
Language=Spanish
An error occurred while saving your profile : Access Denied. The state of your remembered connections has not changed.
.
Language=Turkish
An error occurred while saving your profile : Access Denied. The state of your remembered connections has not changed.
.
Language=Chinese
保存您的配置文件时发生错误。已记住的连接状态未更改。
.
Language=Taiwanese
儲存您的設定檔時發生錯誤。所記住的連線狀態並未變更。
.

MessageId=3679
Severity=Success
Facility=System
SymbolicName=APPERR_3679
Language=English
An error occurred while reading your profile.
.
Language=Polish
Wystąpił błąd podczas odczytywania profilu.
.
Language=Romanian
An error occurred while reading your profile.
.
Language=Russian
An error occurred while reading your profile.
.
Language=Spanish
An error occurred while reading your profile.
.
Language=Turkish
An error occurred while reading your profile.
.
Language=Chinese
读取您的配置文件时发生错误。
.
Language=Taiwanese
讀取您的設定檔時發生錯誤。
.

MessageId=3680
Severity=Success
Facility=System
SymbolicName=APPERR_3680
Language=English
An error occurred while restoring the connection to %1.
.
Language=Polish
Wystąpił błąd podczas odtwarzania połączenia z %1.
.
Language=Romanian
An error occurred while restoring the connection to %1.
.
Language=Russian
An error occurred while restoring the connection to %1.
.
Language=Spanish
An error occurred while restoring the connection to %1.
.
Language=Turkish
An error occurred while restoring the connection to %1.
.
Language=Chinese
还原到 %1 的连接时发生错误。
.
Language=Taiwanese
還原到 %1 的連線時發生錯誤。
.

MessageId=3682
Severity=Success
Facility=System
SymbolicName=APPERR_3682
Language=English
No network services are started.
.
Language=Polish
Nie uruchomiono żadnych usług sieciowych.
.
Language=Romanian
No network services are started.
.
Language=Russian
No network services are started.
.
Language=Spanish
No network services are started.
.
Language=Turkish
No network services are started.
.
Language=Chinese
没有启动任何网络服务。
.
Language=Taiwanese
沒有啟動任何網路服務。
.

MessageId=3683
Severity=Success
Facility=System
SymbolicName=APPERR_3683
Language=English
There are no entries in the list.
.
Language=Polish
Na liście nie ma żadnych wpisów.
.
Language=Romanian
There are no entries in the list.
.
Language=Russian
There are no entries in the list.
.
Language=Spanish
There are no entries in the list.
.
Language=Turkish
There are no entries in the list.
.
Language=Chinese
列表中没有项目。
.
Language=Taiwanese
清單中沒有項目。
.

MessageId=3688
Severity=Success
Facility=System
SymbolicName=APPERR_3688
Language=English
Users have open files on %1.  Continuing the operation will force the files closed.
.
Language=Polish
Użytkownicy mają na %1 otwarte pliki.  Kontynuowanie tej operacji wymusi zamknięcie tych plików.
.
Language=Romanian
Users have open files on %1.  Continuing the operation will force the files closed.
.
Language=Russian
Users have open files on %1.  Continuing the operation will force the files closed.
.
Language=Spanish
Users have open files on %1.  Continuing the operation will force the files closed.
.
Language=Turkish
Users have open files on %1.  Continuing the operation will force the files closed.
.
Language=Chinese
用户在 %1 上有打开的文件。继续操作将强制关闭这些文件。
.
Language=Taiwanese
使用者在 %1 上有開啟的檔案。繼續進行操作會強制關閉檔案。
.

MessageId=3689
Severity=Success
Facility=System
SymbolicName=APPERR_3689
Language=English
The Workstation service is already running. LiberNT will ignore command options for the workstation.
.
Language=Polish
Usługa Stacja robocza jest już uruchomiona.  System LiberNT będzie ignorował opcje poleceń dla stacji roboczej.
.
Language=Romanian
The Workstation service is already running. LiberNT will ignore command options for the workstation.
.
Language=Russian
The Workstation service is already running. LiberNT will ignore command options for the workstation.
.
Language=Spanish
The Workstation service is already running. LiberNT will ignore command options for the workstation.
.
Language=Turkish
The Workstation service is already running. LiberNT will ignore command options for the workstation.
.
Language=Chinese
Workstation 服务已在运行。操作系统将忽略工作站的命令选项。
.
Language=Taiwanese
Workstation 服務已在執行。作業系統將會忽略工作站的命令選項。
.

MessageId=3691
Severity=Success
Facility=System
SymbolicName=APPERR_3691
Language=English
There are open files and/or incomplete directory searches pending on the connection to %1.
.
Language=Polish
W połączeniu z %1 są otwarte pliki i/lub oczekujące na dokończenie operacje przeszukiwania katalogów.
.
Language=Romanian
There are open files and/or incomplete directory searches pending on the connection to %1.
.
Language=Russian
There are open files and/or incomplete directory searches pending on the connection to %1.
.
Language=Spanish
There are open files and/or incomplete directory searches pending on the connection to %1.
.
Language=Turkish
There are open files and/or incomplete directory searches pending on the connection to %1.
.
Language=Chinese
到 %1 的连接上有打开的文件和/或未完成的目录搜索处于挂起状态。
.
Language=Taiwanese
在到 %1 的連線上還有開啟的檔案及/或未完成的目錄搜尋。
.

MessageId=3693
Severity=Success
Facility=System
SymbolicName=APPERR_3693
Language=English
The request will be processed at a domain controller for domain %1.
.
Language=Polish
Żądanie będzie przetwarzane na kontrolerze domeny dla domeny %1.
.
Language=Romanian
The request will be processed at a domain controller for domain %1.
.
Language=Russian
The request will be processed at a domain controller for domain %1.
.
Language=Spanish
The request will be processed at a domain controller for domain %1.
.
Language=Turkish
The request will be processed at a domain controller for domain %1.
.
Language=Chinese
该请求将在域 %1 的域控制器上处理。
.
Language=Taiwanese
這個要求將會在網域 %1 的網域控制站上處理。
.

MessageId=3694
Severity=Success
Facility=System
SymbolicName=APPERR_3694
Language=English
The shared queue cannot be deleted while a print job is being spooled to the queue.
.
Language=Polish
Nie można usunąć udostępnionej kolejki, gdy jest do niej buforowane zadanie drukowania.
.
Language=Romanian
The shared queue cannot be deleted while a print job is being spooled to the queue.
.
Language=Russian
The shared queue cannot be deleted while a print job is being spooled to the queue.
.
Language=Spanish
The shared queue cannot be deleted while a print job is being spooled to the queue.
.
Language=Turkish
The shared queue cannot be deleted while a print job is being spooled to the queue.
.
Language=Chinese
正在将打印作业后台处理到共享队列时，无法删除该共享队列。
.
Language=Taiwanese
正在將列印工作多工緩衝處理到共用佇列時，無法刪除該共用佇列。
.

MessageId=3695
Severity=Success
Facility=System
SymbolicName=APPERR_3695
Language=English
%1 has a remembered connection to %2.
.
Language=Polish
Połączenie z %1 do %2 jest zapamiętane.
.
Language=Romanian
%1 has a remembered connection to %2.
.
Language=Russian
%1 has a remembered connection to %2.
.
Language=Spanish
%1 has a remembered connection to %2.
.
Language=Turkish
%1 has a remembered connection to %2.
.
Language=Chinese
%1 存在已记住的到 %2 的连接。
.
Language=Taiwanese
%1 有一個到 %2 的已記住連線。
.

MessageId=3710
Severity=Success
Facility=System
SymbolicName=APPERR_3710
Language=English
An error occurred while opening the Help file.
.
Language=Polish
Wystąpił błąd podczas otwierania pliku Pomocy.
.
Language=Romanian
An error occurred while opening the Help file.
.
Language=Russian
An error occurred while opening the Help file.
.
Language=Spanish
An error occurred while opening the Help file.
.
Language=Turkish
An error occurred while opening the Help file.
.
Language=Chinese
打开帮助文件时发生错误。
.
Language=Taiwanese
開啟說明檔案時發生錯誤。
.

MessageId=3711
Severity=Success
Facility=System
SymbolicName=APPERR_3711
Language=English
The Help file is empty.
.
Language=Polish
Plik Pomocy jest pusty.
.
Language=Romanian
The Help file is empty.
.
Language=Russian
The Help file is empty.
.
Language=Spanish
The Help file is empty.
.
Language=Turkish
The Help file is empty.
.
Language=Chinese
帮助文件为空。
.
Language=Taiwanese
說明檔案是空的。
.

MessageId=3712
Severity=Success
Facility=System
SymbolicName=APPERR_3712
Language=English
The Help file is corrupted.
.
Language=Polish
Plik Pomocy jest uszkodzony.
.
Language=Romanian
The Help file is corrupted.
.
Language=Russian
The Help file is corrupted.
.
Language=Spanish
The Help file is corrupted.
.
Language=Turkish
The Help file is corrupted.
.
Language=Chinese
帮助文件已损坏。
.
Language=Taiwanese
說明檔案已損毀。
.

MessageId=3713
Severity=Success
Facility=System
SymbolicName=APPERR_3713
Language=English
Could not find a domain controller for domain %1.
.
Language=Polish
Nie można odnaleźć podstawowego kontrolera domeny dla domeny %1.
.
Language=Romanian
Could not find a domain controller for domain %1.
.
Language=Russian
Could not find a domain controller for domain %1.
.
Language=Spanish
Could not find a domain controller for domain %1.
.
Language=Turkish
Could not find a domain controller for domain %1.
.
Language=Chinese
找不到域 %1 的域控制器。
.
Language=Taiwanese
找不到網域 %1 的網域控制站。
.

MessageId=3714
Severity=Success
Facility=System
SymbolicName=APPERR_3714
Language=English
This operation is privileged on systems with earlier
versions of the software.
.
Language=Polish
Ta operacja jest uprzywilejowana na komputerach z wcześniejszymi\nwersjami tego oprogramowania.
.
Language=Romanian
This operation is privileged on systems with earlier
versions of the software.
.
Language=Russian
This operation is privileged on systems with earlier
versions of the software.
.
Language=Spanish
This operation is privileged on systems with earlier
versions of the software.
.
Language=Turkish
This operation is privileged on systems with earlier
versions of the software.
.
Language=Chinese
在装有该软件较早版本的系统上，\n此操作需要特权。
.
Language=Taiwanese
在安裝較早版本此軟體的系統上，\n此操作需要特殊權限。
.

MessageId=3716
Severity=Success
Facility=System
SymbolicName=APPERR_3716
Language=English
The device type is unknown.
.
Language=Polish
Typ urządzenia jest nieznany.
.
Language=Romanian
The device type is unknown.
.
Language=Russian
The device type is unknown.
.
Language=Spanish
The device type is unknown.
.
Language=Turkish
The device type is unknown.
.
Language=Chinese
设备类型未知。
.
Language=Taiwanese
裝置類型不明。
.

MessageId=3717
Severity=Success
Facility=System
SymbolicName=APPERR_3717
Language=English
The log file has been corrupted.
.
Language=Polish
Plik dziennika jest uszkodzony.
.
Language=Romanian
The log file has been corrupted.
.
Language=Russian
The log file has been corrupted.
.
Language=Spanish
The log file has been corrupted.
.
Language=Turkish
The log file has been corrupted.
.
Language=Chinese
日志文件已损坏。
.
Language=Taiwanese
記錄檔已損毀。
.

MessageId=3718
Severity=Success
Facility=System
SymbolicName=APPERR_3718
Language=English
Program filenames must end with .EXE.
.
Language=Polish
Nazwy plików programów muszą kończyć się rozszerzeniem .EXE.
.
Language=Romanian
Program filenames must end with .EXE.
.
Language=Russian
Program filenames must end with .EXE.
.
Language=Spanish
Program filenames must end with .EXE.
.
Language=Turkish
Program filenames must end with .EXE.
.
Language=Chinese
程序文件名必须以 .EXE 结尾。
.
Language=Taiwanese
程式檔案名稱必須以 .EXE 結尾。
.

MessageId=3719
Severity=Success
Facility=System
SymbolicName=APPERR_3719
Language=English
A matching share could not be found so nothing was deleted.
.
Language=Polish
Nie znaleziono pasującego udziału, dlatego niczego nie usunięto.
.
Language=Romanian
A matching share could not be found so nothing was deleted.
.
Language=Russian
A matching share could not be found so nothing was deleted.
.
Language=Spanish
A matching share could not be found so nothing was deleted.
.
Language=Turkish
A matching share could not be found so nothing was deleted.
.
Language=Chinese
找不到匹配的共享，因此未删除任何内容。
.
Language=Taiwanese
找不到符合的共用，因此未刪除任何項目。
.

MessageId=3720
Severity=Success
Facility=System
SymbolicName=APPERR_3720
Language=English
A bad value is in the units-per-week field of the user record.
.
Language=Polish
W polu „jednostki na tydzień” rekordu użytkownika znajduje się zła wartość.
.
Language=Romanian
A bad value is in the units-per-week field of the user record.
.
Language=Russian
A bad value is in the units-per-week field of the user record.
.
Language=Spanish
A bad value is in the units-per-week field of the user record.
.
Language=Turkish
A bad value is in the units-per-week field of the user record.
.
Language=Chinese
用户记录的每周单位字段中存在错误值。
.
Language=Taiwanese
使用者記錄的每週單位欄位中有錯誤的值。
.

MessageId=3721
Severity=Success
Facility=System
SymbolicName=APPERR_3721
Language=English
The password is invalid for %1.
.
Language=Polish
Hasło dla %1 jest nieprawidłowe.
.
Language=Romanian
The password is invalid for %1.
.
Language=Russian
The password is invalid for %1.
.
Language=Spanish
The password is invalid for %1.
.
Language=Turkish
The password is invalid for %1.
.
Language=Chinese
%1 的密码无效。
.
Language=Taiwanese
%1 的密碼無效。
.

MessageId=3722
Severity=Success
Facility=System
SymbolicName=APPERR_3722
Language=English
An error occurred while sending a message to %1.
.
Language=Polish
Wystąpił błąd podczas wysyłania komunikatu do %1.
.
Language=Romanian
An error occurred while sending a message to %1.
.
Language=Russian
An error occurred while sending a message to %1.
.
Language=Spanish
An error occurred while sending a message to %1.
.
Language=Turkish
An error occurred while sending a message to %1.
.
Language=Chinese
向 %1 发送消息时发生错误。
.
Language=Taiwanese
傳送訊息到 %1 時發生錯誤。
.

MessageId=3723
Severity=Success
Facility=System
SymbolicName=APPERR_3723
Language=English
The password or user name is invalid for %1.
.
Language=Polish
Hasło lub nazwa użytkownika dla %1 są nieprawidłowe.
.
Language=Romanian
The password or user name is invalid for %1.
.
Language=Russian
The password or user name is invalid for %1.
.
Language=Spanish
The password or user name is invalid for %1.
.
Language=Turkish
The password or user name is invalid for %1.
.
Language=Chinese
%1 的密码或用户名无效。
.
Language=Taiwanese
%1 的密碼或使用者名稱無效。
.

MessageId=3725
Severity=Success
Facility=System
SymbolicName=APPERR_3725
Language=English
An error occurred when the share was deleted.
.
Language=Polish
Wystąpił błąd podczas usuwania udziału.
.
Language=Romanian
An error occurred when the share was deleted.
.
Language=Russian
An error occurred when the share was deleted.
.
Language=Spanish
An error occurred when the share was deleted.
.
Language=Turkish
An error occurred when the share was deleted.
.
Language=Chinese
删除共享时发生错误。
.
Language=Taiwanese
刪除共用時發生錯誤。
.

MessageId=3726
Severity=Success
Facility=System
SymbolicName=APPERR_3726
Language=English
The user name is invalid.
.
Language=Polish
Nazwa użytkownika jest nieprawidłowa.
.
Language=Romanian
The user name is invalid.
.
Language=Russian
The user name is invalid.
.
Language=Spanish
The user name is invalid.
.
Language=Turkish
The user name is invalid.
.
Language=Chinese
用户名无效。
.
Language=Taiwanese
使用者名稱無效。
.

MessageId=3727
Severity=Success
Facility=System
SymbolicName=APPERR_3727
Language=English
The password is invalid.
.
Language=Polish
Hasło jest nieprawidłowe.
.
Language=Romanian
The password is invalid.
.
Language=Russian
The password is invalid.
.
Language=Spanish
The password is invalid.
.
Language=Turkish
The password is invalid.
.
Language=Chinese
密码无效。
.
Language=Taiwanese
密碼無效。
.

MessageId=3728
Severity=Success
Facility=System
SymbolicName=APPERR_3728
Language=English
The passwords do not match.
.
Language=Polish
Hasła nie pasują do siebie.
.
Language=Romanian
Parolele diferă.
.
Language=Russian
Пароли не совпадают.
.
Language=Spanish
Las contraseñas no coinciden.
.
Language=Turkish
Şifreler uyuşmuyor.
.
Language=Chinese
密码不匹配！.
.
Language=Taiwanese
密碼不匹配.
.

MessageId=3729
Severity=Success
Facility=System
SymbolicName=APPERR_3729
Language=English
Your persistent connections were not all restored.
.
Language=Polish
Nie wszystkie trwałe połączenia zostały przywrócone.
.
Language=Romanian
Your persistent connections were not all restored.
.
Language=Russian
Your persistent connections were not all restored.
.
Language=Spanish
Your persistent connections were not all restored.
.
Language=Turkish
Your persistent connections were not all restored.
.
Language=Chinese
您的永久连接并未全部还原。
.
Language=Taiwanese
您的持續連線並未全部還原。
.

MessageId=3730
Severity=Success
Facility=System
SymbolicName=APPERR_3730
Language=English
This is not a valid computer name or domain name.
.
Language=Polish
To nie jest prawidłowa nazwa komputera lub domeny.
.
Language=Romanian
This is not a valid computer name or domain name.
.
Language=Russian
This is not a valid computer name or domain name.
.
Language=Spanish
This is not a valid computer name or domain name.
.
Language=Turkish
This is not a valid computer name or domain name.
.
Language=Chinese
这不是有效的计算机名或域名。
.
Language=Taiwanese
這不是有效的電腦名稱或網域名稱。
.

MessageId=3732
Severity=Success
Facility=System
SymbolicName=APPERR_3732
Language=English
Default permissions cannot be set for that resource.
.
Language=Polish
Dla tego zasobu nie można ustawić uprawnień domyślnych.
.
Language=Romanian
Default permissions cannot be set for that resource.
.
Language=Russian
Default permissions cannot be set for that resource.
.
Language=Spanish
Default permissions cannot be set for that resource.
.
Language=Turkish
Default permissions cannot be set for that resource.
.
Language=Chinese
无法为该资源设置默认权限。
.
Language=Taiwanese
無法為該資源設定預設權限。
.

MessageId=3734
Severity=Success
Facility=System
SymbolicName=APPERR_3734
Language=English
A valid password was not entered.
.
Language=Polish
Nie wprowadzono prawidłowego hasła.
.
Language=Romanian
A valid password was not entered.
.
Language=Russian
A valid password was not entered.
.
Language=Spanish
A valid password was not entered.
.
Language=Turkish
A valid password was not entered.
.
Language=Chinese
未输入有效的密码。
.
Language=Taiwanese
未輸入有效的密碼。
.

MessageId=3735
Severity=Success
Facility=System
SymbolicName=APPERR_3735
Language=English
A valid name was not entered.
.
Language=Polish
Nie wprowadzono prawidłowej nazwy.
.
Language=Romanian
A valid name was not entered.
.
Language=Russian
A valid name was not entered.
.
Language=Spanish
A valid name was not entered.
.
Language=Turkish
A valid name was not entered.
.
Language=Chinese
未输入有效的名称。
.
Language=Taiwanese
未輸入有效的名稱。
.

MessageId=3736
Severity=Success
Facility=System
SymbolicName=APPERR_3736
Language=English
The resource named cannot be shared.
.
Language=Polish
Nie można udostępnić wymienionego zasobu.
.
Language=Romanian
The resource named cannot be shared.
.
Language=Russian
The resource named cannot be shared.
.
Language=Spanish
The resource named cannot be shared.
.
Language=Turkish
The resource named cannot be shared.
.
Language=Chinese
无法共享指定的资源。
.
Language=Taiwanese
無法共用指定的資源。
.

MessageId=3737
Severity=Success
Facility=System
SymbolicName=APPERR_3737
Language=English
The permissions string contains invalid permissions.
.
Language=Polish
Ciąg uprawnień zawiera nieprawidłowe uprawnienia.
.
Language=Romanian
The permissions string contains invalid permissions.
.
Language=Russian
The permissions string contains invalid permissions.
.
Language=Spanish
The permissions string contains invalid permissions.
.
Language=Turkish
The permissions string contains invalid permissions.
.
Language=Chinese
权限字符串包含无效权限。
.
Language=Taiwanese
權限字串包含無效的權限。
.

MessageId=3738
Severity=Success
Facility=System
SymbolicName=APPERR_3738
Language=English
You can only perform this operation on printers and communication devices.
.
Language=Polish
Tę operację można wykonywać tylko na drukarkach i urządzeniach komunikacyjnych.
.
Language=Romanian
You can only perform this operation on printers and communication devices.
.
Language=Russian
You can only perform this operation on printers and communication devices.
.
Language=Spanish
You can only perform this operation on printers and communication devices.
.
Language=Turkish
You can only perform this operation on printers and communication devices.
.
Language=Chinese
您只能对打印机和通信设备执行此操作。
.
Language=Taiwanese
您只能對印表機和通訊裝置執行這個操作。
.

MessageId=3742
Severity=Success
Facility=System
SymbolicName=APPERR_3742
Language=English
%1 is an invalid user or group name.
.
Language=Polish
%1 jest nieprawidłową nazwą użytkownika lub grupy.
.
Language=Romanian
%1 is an invalid user or group name.
.
Language=Russian
%1 is an invalid user or group name.
.
Language=Spanish
%1 is an invalid user or group name.
.
Language=Turkish
%1 is an invalid user or group name.
.
Language=Chinese
%1 是无效的用户名或组名。
.
Language=Taiwanese
%1 是無效的使用者或群組名稱。
.

MessageId=3743
Severity=Success
Facility=System
SymbolicName=APPERR_3743
Language=English
The server is not configured for remote administration.
.
Language=Polish
Serwer nie jest skonfigurowany dla administracji zdalnej.
.
Language=Romanian
The server is not configured for remote administration.
.
Language=Russian
The server is not configured for remote administration.
.
Language=Spanish
The server is not configured for remote administration.
.
Language=Turkish
The server is not configured for remote administration.
.
Language=Chinese
服务器未配置为支持远程管理。
.
Language=Taiwanese
伺服器未設定為可供遠端管理。
.

MessageId=3752
Severity=Success
Facility=System
SymbolicName=APPERR_3752
Language=English
No users have sessions with this server.
.
Language=Polish
Żaden użytkownik nie ma sesji z tym serwerem.
.
Language=Romanian
No users have sessions with this server.
.
Language=Russian
No users have sessions with this server.
.
Language=Spanish
No users have sessions with this server.
.
Language=Turkish
No users have sessions with this server.
.
Language=Chinese
没有用户在此服务器上有会话。
.
Language=Taiwanese
沒有使用者與這部伺服器建立工作階段。
.

MessageId=3753
Severity=Success
Facility=System
SymbolicName=APPERR_3753
Language=English
User %1 is not a member of group %2.
.
Language=Polish
Użytkownik %1 nie jest członkiem grupy %2.
.
Language=Romanian
User %1 is not a member of group %2.
.
Language=Russian
User %1 is not a member of group %2.
.
Language=Spanish
User %1 is not a member of group %2.
.
Language=Turkish
User %1 is not a member of group %2.
.
Language=Chinese
用户 %1 不是组 %2 的成员。
.
Language=Taiwanese
使用者 %1 不是群組 %2 的成員。
.

MessageId=3754
Severity=Success
Facility=System
SymbolicName=APPERR_3754
Language=English
User %1 is already a member of group %2.
.
Language=Polish
Użytkownik %1 jest już członkiem grupy %2.
.
Language=Romanian
User %1 is already a member of group %2.
.
Language=Russian
User %1 is already a member of group %2.
.
Language=Spanish
User %1 is already a member of group %2.
.
Language=Turkish
User %1 is already a member of group %2.
.
Language=Chinese
用户 %1 已经是组 %2 的成员。
.
Language=Taiwanese
使用者 %1 已經是群組 %2 的成員。
.

MessageId=3755
Severity=Success
Facility=System
SymbolicName=APPERR_3755
Language=English
There is no such user: %1.
.
Language=Polish
Nie ma takiego użytkownika: %1.
.
Language=Romanian
There is no such user: %1.
.
Language=Russian
There is no such user: %1.
.
Language=Spanish
There is no such user: %1.
.
Language=Turkish
There is no such user: %1.
.
Language=Chinese
没有此用户：%1。
.
Language=Taiwanese
沒有此使用者：%1。
.

MessageId=3756
Severity=Success
Facility=System
SymbolicName=APPERR_3756
Language=English
This is an invalid response.
.
Language=Polish
Ta odpowiedź jest nieprawidłowa.
.
Language=Romanian
This is an invalid response.
.
Language=Russian
This is an invalid response.
.
Language=Spanish
This is an invalid response.
.
Language=Turkish
This is an invalid response.
.
Language=Chinese
这是无效响应。
.
Language=Taiwanese
這是無效的回應。
.

MessageId=3757
Severity=Success
Facility=System
SymbolicName=APPERR_3757
Language=English
No valid response was provided.
.
Language=Polish
Nie udzielono prawidłowej odpowiedzi.
.
Language=Romanian
No valid response was provided.
.
Language=Russian
No valid response was provided.
.
Language=Spanish
No valid response was provided.
.
Language=Turkish
No valid response was provided.
.
Language=Chinese
未提供有效响应。
.
Language=Taiwanese
未提供有效的回應。
.

MessageId=3758
Severity=Success
Facility=System
SymbolicName=APPERR_3758
Language=English
The destination list provided does not match the destination list of the printer queue.
.
Language=Polish
Podana lista docelowa nie pasuje do listy docelowej kolejki wydruku.
.
Language=Romanian
The destination list provided does not match the destination list of the printer queue.
.
Language=Russian
The destination list provided does not match the destination list of the printer queue.
.
Language=Spanish
The destination list provided does not match the destination list of the printer queue.
.
Language=Turkish
The destination list provided does not match the destination list of the printer queue.
.
Language=Chinese
提供的目标列表与打印机队列的目标列表不匹配。
.
Language=Taiwanese
提供的目的地清單與印表機佇列的目的地清單不符。
.

MessageId=3759
Severity=Success
Facility=System
SymbolicName=APPERR_3759
Language=English
Your password cannot be changed until %1.
.
Language=Polish
Nie można zmienić hasła aż do %1.
.
Language=Romanian
Your password cannot be changed until %1.
.
Language=Russian
Your password cannot be changed until %1.
.
Language=Spanish
Your password cannot be changed until %1.
.
Language=Turkish
Your password cannot be changed until %1.
.
Language=Chinese
在 %1 之前无法更改您的密码。
.
Language=Taiwanese
在 %1 之前無法變更您的密碼。
.

MessageId=3760
Severity=Success
Facility=System
SymbolicName=APPERR_3760
Language=English
%1 is not a recognized day of the week.
.
Language=Polish
Wartość %1 nie jest rozpoznawana jako dzień tygodnia.
.
Language=Romanian
%1 is not a recognized day of the week.
.
Language=Russian
%1 is not a recognized day of the week.
.
Language=Spanish
%1 is not a recognized day of the week.
.
Language=Turkish
%1 is not a recognized day of the week.
.
Language=Chinese
%1 不是可识别的星期几。
.
Language=Taiwanese
%1 不是可識別的星期幾。
.

MessageId=3761
Severity=Success
Facility=System
SymbolicName=APPERR_3761
Language=English
The time range specified ends before it starts.
.
Language=Polish
Podany okres czasu kończy się przed rozpoczęciem.
.
Language=Romanian
The time range specified ends before it starts.
.
Language=Russian
The time range specified ends before it starts.
.
Language=Spanish
The time range specified ends before it starts.
.
Language=Turkish
The time range specified ends before it starts.
.
Language=Chinese
指定的时间范围结束时间早于开始时间。
.
Language=Taiwanese
指定的時間範圍結束時間早於開始時間。
.

MessageId=3762
Severity=Success
Facility=System
SymbolicName=APPERR_3762
Language=English
%1 is not a recognized hour.
.
Language=Polish
Wartość %1 nie jest rozpoznawana jako godzina.
.
Language=Romanian
%1 is not a recognized hour.
.
Language=Russian
%1 is not a recognized hour.
.
Language=Spanish
%1 is not a recognized hour.
.
Language=Turkish
%1 is not a recognized hour.
.
Language=Chinese
%1 不是可识别的小时。
.
Language=Taiwanese
%1 不是可識別的小時。
.

MessageId=3763
Severity=Success
Facility=System
SymbolicName=APPERR_3763
Language=English
%1 is not a valid specification for minutes.
.
Language=Polish
Wartość %1 nie jest prawidłowym określeniem minut.
.
Language=Romanian
%1 is not a valid specification for minutes.
.
Language=Russian
%1 is not a valid specification for minutes.
.
Language=Spanish
%1 is not a valid specification for minutes.
.
Language=Turkish
%1 is not a valid specification for minutes.
.
Language=Chinese
%1 不是有效的分钟规范。
.
Language=Taiwanese
%1 不是有效的分鐘規格。
.

MessageId=3764
Severity=Success
Facility=System
SymbolicName=APPERR_3764
Language=English
Time supplied is not exactly on the hour.
.
Language=Polish
Podany czas nie odpowiada pełnej godzinie.
.
Language=Romanian
Time supplied is not exactly on the hour.
.
Language=Russian
Time supplied is not exactly on the hour.
.
Language=Spanish
Time supplied is not exactly on the hour.
.
Language=Turkish
Time supplied is not exactly on the hour.
.
Language=Chinese
提供的时间不是整点。
.
Language=Taiwanese
提供的時間不是整點。
.

MessageId=3765
Severity=Success
Facility=System
SymbolicName=APPERR_3765
Language=English
12 and 24 hour time formats may not be mixed.
.
Language=Polish
Mieszanie formatów 12- i 24-godzinnego nie jest dozwolone.
.
Language=Romanian
12 and 24 hour time formats may not be mixed.
.
Language=Russian
12 and 24 hour time formats may not be mixed.
.
Language=Spanish
12 and 24 hour time formats may not be mixed.
.
Language=Turkish
12 and 24 hour time formats may not be mixed.
.
Language=Chinese
不能混用 12 小时和 24 小时时间格式。
.
Language=Taiwanese
不可混用 12 小時與 24 小時時間格式。
.

MessageId=3766
Severity=Success
Facility=System
SymbolicName=APPERR_3766
Language=English
%1 is not a valid 12-hour suffix.
.
Language=Polish
%1 nie jest prawidłowym sufiksem formatu 12-godzinnego.
.
Language=Romanian
%1 is not a valid 12-hour suffix.
.
Language=Russian
%1 is not a valid 12-hour suffix.
.
Language=Spanish
%1 is not a valid 12-hour suffix.
.
Language=Turkish
%1 is not a valid 12-hour suffix.
.
Language=Chinese
%1 不是有效的 12 小时制后缀。
.
Language=Taiwanese
%1 不是有效的 12 小時制尾碼。
.

MessageId=3767
Severity=Success
Facility=System
SymbolicName=APPERR_3767
Language=English
An illegal date format has been supplied.
.
Language=Polish
Podano niedozwolony format daty.
.
Language=Romanian
An illegal date format has been supplied.
.
Language=Russian
An illegal date format has been supplied.
.
Language=Spanish
An illegal date format has been supplied.
.
Language=Turkish
An illegal date format has been supplied.
.
Language=Chinese
提供了非法的日期格式。
.
Language=Taiwanese
提供了不合法的日期格式。
.

MessageId=3768
Severity=Success
Facility=System
SymbolicName=APPERR_3768
Language=English
An illegal day range has been supplied.
.
Language=Polish
Podano niedozwolony zakres dni.
.
Language=Romanian
An illegal day range has been supplied.
.
Language=Russian
An illegal day range has been supplied.
.
Language=Spanish
An illegal day range has been supplied.
.
Language=Turkish
An illegal day range has been supplied.
.
Language=Chinese
提供了非法的日期范围。
.
Language=Taiwanese
提供了不合法的日期範圍。
.

MessageId=3769
Severity=Success
Facility=System
SymbolicName=APPERR_3769
Language=English
An illegal time range has been supplied.
.
Language=Polish
Podano niedozwolony zakres godzin.
.
Language=Romanian
An illegal time range has been supplied.
.
Language=Russian
An illegal time range has been supplied.
.
Language=Spanish
An illegal time range has been supplied.
.
Language=Turkish
An illegal time range has been supplied.
.
Language=Chinese
提供了非法的时间范围。
.
Language=Taiwanese
提供了不合法的時間範圍。
.

MessageId=3770
Severity=Success
Facility=System
SymbolicName=APPERR_3770
Language=English
Arguments to NET USER are invalid. Check the minimum password
length and/or arguments supplied.
.
Language=Polish
Argumenty przekazane do NET USER są nieprawidłowe. Sprawdź, jakie są\n
minimalna długość hasła i/lub podane argumenty.
.
Language=Romanian
Arguments to NET USER are invalid. Check the minimum password
length and/or arguments supplied.
.
Language=Russian
Arguments to NET USER are invalid. Check the minimum password
length and/or arguments supplied.
.
Language=Spanish
Arguments to NET USER are invalid. Check the minimum password
length and/or arguments supplied.
.
Language=Turkish
Arguments to NET USER are invalid. Check the minimum password
length and/or arguments supplied.
.
Language=Chinese
NET USER 的参数无效。\
\
请检查最小密码长度和/或提供的参数。
.
Language=Taiwanese
NET USER 的引數無效。\
\
請檢查最小密碼長度和/或提供的引數。
.

MessageId=3771
Severity=Success
Facility=System
SymbolicName=APPERR_3771
Language=English
The value for ENABLESCRIPT must be YES.
.
Language=Polish
Wartością ENABLESCRIPT musi być TAK.
.
Language=Romanian
The value for ENABLESCRIPT must be YES.
.
Language=Russian
The value for ENABLESCRIPT must be YES.
.
Language=Spanish
The value for ENABLESCRIPT must be YES.
.
Language=Turkish
The value for ENABLESCRIPT must be YES.
.
Language=Chinese
ENABLESCRIPT 的值必须为 YES。
.
Language=Taiwanese
ENABLESCRIPT 的值必須為 YES。
.

MessageId=3773
Severity=Success
Facility=System
SymbolicName=APPERR_3773
Language=English
An illegal country/region code has been supplied.
.
Language=Polish
Podano niedozwolony kod kraju.
.
Language=Romanian
An illegal country/region code has been supplied.
.
Language=Russian
An illegal country/region code has been supplied.
.
Language=Spanish
An illegal country/region code has been supplied.
.
Language=Turkish
An illegal country/region code has been supplied.
.
Language=Chinese
提供了非法的国家/地区代码。
.
Language=Taiwanese
提供了不合法的國家/地區代碼。
.

MessageId=3774
Severity=Success
Facility=System
SymbolicName=APPERR_3774
Language=English
The user was successfully created but could not be added
to the USERS local group.
.
Language=Polish
Użytkownik został utworzony pomyślnie, ale nie można dodać go\n
do grupy lokalnej UŻYTKOWNICY.
.
Language=Romanian
The user was successfully created but could not be added
to the USERS local group.
.
Language=Russian
The user was successfully created but could not be added
to the USERS local group.
.
Language=Spanish
The user was successfully created but could not be added
to the USERS local group.
.
Language=Turkish
The user was successfully created but could not be added
to the USERS local group.
.
Language=Chinese
已成功创建用户，\
\
但无法将其添加到 USERS 本地组。
.
Language=Taiwanese
已成功建立使用者，\
\
但無法將其新增至 USERS 本機群組。
.

MessageId=3775
Severity=Success
Facility=System
SymbolicName=APPERR_3775
Language=English
The user context supplied is invalid.
.
Language=Polish
Podany kontekst użytkownika jest nieprawidłowy.
.
Language=Romanian
The user context supplied is invalid.
.
Language=Russian
The user context supplied is invalid.
.
Language=Spanish
The user context supplied is invalid.
.
Language=Turkish
The user context supplied is invalid.
.
Language=Chinese
提供的用户上下文无效。
.
Language=Taiwanese
提供的使用者內容無效。
.

MessageId=3776
Severity=Success
Facility=System
SymbolicName=APPERR_3776
Language=English
The dynamic-link library %1 could not be loaded, or an error
occurred while trying to use it.
.
Language=Polish
Załadowanie biblioteki dołączanej dynamicznie (DLL) %1 nie powiodło się lub wystąpił\n
błąd przy próbie jej użycia.
.
Language=Romanian
The dynamic-link library %1 could not be loaded, or an error
occurred while trying to use it.
.
Language=Russian
The dynamic-link library %1 could not be loaded, or an error
occurred while trying to use it.
.
Language=Spanish
The dynamic-link library %1 could not be loaded, or an error
occurred while trying to use it.
.
Language=Turkish
The dynamic-link library %1 could not be loaded, or an error
occurred while trying to use it.
.
Language=Chinese
无法加载动态链接库 %1，\
\
或在尝试使用它时发生错误。
.
Language=Taiwanese
無法載入動態連結程式庫 %1，\
\
或在嘗試使用它時發生錯誤。
.

MessageId=3777
Severity=Success
Facility=System
SymbolicName=APPERR_3777
Language=English
Sending files is no longer supported.
.
Language=Polish
Wysyłanie plików nie jest już obsługiwane.
.
Language=Romanian
Sending files is no longer supported.
.
Language=Russian
Sending files is no longer supported.
.
Language=Spanish
Sending files is no longer supported.
.
Language=Turkish
Sending files is no longer supported.
.
Language=Chinese
不再支持发送文件。
.
Language=Taiwanese
不再支援傳送檔案。
.

MessageId=3778
Severity=Success
Facility=System
SymbolicName=APPERR_3778
Language=English
You may not specify paths for ADMIN$ and IPC$ shares.
.
Language=Polish
Użytkownik nie może określać ścieżek dla udziałów ADMIN$ i IPC$.
.
Language=Romanian
You may not specify paths for ADMIN$ and IPC$ shares.
.
Language=Russian
You may not specify paths for ADMIN$ and IPC$ shares.
.
Language=Spanish
You may not specify paths for ADMIN$ and IPC$ shares.
.
Language=Turkish
You may not specify paths for ADMIN$ and IPC$ shares.
.
Language=Chinese
不能为 ADMIN$ 和 IPC$ 共享指定路径。
.
Language=Taiwanese
不可為 ADMIN$ 和 IPC$ 共用指定路徑。
.

MessageId=3779
Severity=Success
Facility=System
SymbolicName=APPERR_3779
Language=English
User or group %1 is already a member of local group %2.
.
Language=Polish
Użytkownik lub grupa %1 jest już członkiem grupy lokalnej %2.
.
Language=Romanian
User or group %1 is already a member of local group %2.
.
Language=Russian
User or group %1 is already a member of local group %2.
.
Language=Spanish
User or group %1 is already a member of local group %2.
.
Language=Turkish
User or group %1 is already a member of local group %2.
.
Language=Chinese
用户或组 %1 已经是本地组 %2 的成员。
.
Language=Taiwanese
使用者或群組 %1 已經是本機群組 %2 的成員。
.

MessageId=3780
Severity=Success
Facility=System
SymbolicName=APPERR_3780
Language=English
There is no such user or group: %1.
.
Language=Polish
Nie ma takiego użytkownika lub grupy: %1.
.
Language=Romanian
There is no such user or group: %1.
.
Language=Russian
There is no such user or group: %1.
.
Language=Spanish
There is no such user or group: %1.
.
Language=Turkish
There is no such user or group: %1.
.
Language=Chinese
没有此用户或组：%1。
.
Language=Taiwanese
沒有此使用者或群組：%1。
.

MessageId=3781
Severity=Success
Facility=System
SymbolicName=APPERR_3781
Language=English
There is no such computer: %1.
.
Language=Polish
Nie ma takiego komputera: %1.
.
Language=Romanian
There is no such computer: %1.
.
Language=Russian
There is no such computer: %1.
.
Language=Spanish
There is no such computer: %1.
.
Language=Turkish
There is no such computer: %1.
.
Language=Chinese
没有此计算机：%1。
.
Language=Taiwanese
沒有此電腦：%1。
.

MessageId=3782
Severity=Success
Facility=System
SymbolicName=APPERR_3782
Language=English
The computer %1 already exists.
.
Language=Polish
Komputer %1 już istnieje.
.
Language=Romanian
The computer %1 already exists.
.
Language=Russian
The computer %1 already exists.
.
Language=Spanish
The computer %1 already exists.
.
Language=Turkish
The computer %1 already exists.
.
Language=Chinese
计算机 %1 已存在。
.
Language=Taiwanese
電腦 %1 已經存在。
.

MessageId=3783
Severity=Success
Facility=System
SymbolicName=APPERR_3783
Language=English
There is no such global user or group: %1.
.
Language=Polish
Nie ma takiego globalnego użytkownika lub grupy: %1.
.
Language=Romanian
There is no such global user or group: %1.
.
Language=Russian
There is no such global user or group: %1.
.
Language=Spanish
There is no such global user or group: %1.
.
Language=Turkish
There is no such global user or group: %1.
.
Language=Chinese
没有此全局用户或组：%1。
.
Language=Taiwanese
沒有此全域使用者或群組：%1。
.

MessageId=3784
Severity=Success
Facility=System
SymbolicName=APPERR_3784
Language=English
Only disk shares can be marked as cacheable
.
Language=Polish
Jedynie udziały dyskowe mogą być oznaczane jako buforowalne
.
Language=Romanian
Only disk shares can be marked as cacheable
.
Language=Russian
Only disk shares can be marked as cacheable
.
Language=Spanish
Only disk shares can be marked as cacheable
.
Language=Turkish
Only disk shares can be marked as cacheable
.
Language=Chinese
只有磁盘共享才能标记为可缓存
.
Language=Taiwanese
只有磁碟共用可以標記為可快取
.

MessageId=3790
Severity=Success
Facility=System
SymbolicName=APPERR_3790
Language=English
The system could not find message: %1.
.
Language=Polish
System nie może odnaleźć komunikatu: %1.
.
Language=Romanian
The system could not find message: %1.
.
Language=Russian
The system could not find message: %1.
.
Language=Spanish
The system could not find message: %1.
.
Language=Turkish
The system could not find message: %1.
.
Language=Chinese
系统找不到消息：%1。
.
Language=Taiwanese
系統找不到訊息：%1。
.

MessageId=3802
Severity=Success
Facility=System
SymbolicName=APPERR_3802
Language=English
This schedule date is invalid.
.
Language=Polish
Ta planowana data jest nieprawidłowa.
.
Language=Romanian
This schedule date is invalid.
.
Language=Russian
This schedule date is invalid.
.
Language=Spanish
This schedule date is invalid.
.
Language=Turkish
This schedule date is invalid.
.
Language=Chinese
此计划日期无效。
.
Language=Taiwanese
此排程日期無效。
.

MessageId=3803
Severity=Success
Facility=System
SymbolicName=APPERR_3803
Language=English
The LANMAN root directory is unavailable.
.
Language=Polish
Katalog główny LANMAN jest niedostępny.
.
Language=Romanian
The LANMAN root directory is unavailable.
.
Language=Russian
The LANMAN root directory is unavailable.
.
Language=Spanish
The LANMAN root directory is unavailable.
.
Language=Turkish
The LANMAN root directory is unavailable.
.
Language=Chinese
LANMAN 根目录不可用。
.
Language=Taiwanese
LANMAN 根目錄無法使用。
.

MessageId=3804
Severity=Success
Facility=System
SymbolicName=APPERR_3804
Language=English
The SCHED.LOG file could not be opened.
.
Language=Polish
Nie można otworzyć pliku SCHED.LOG.
.
Language=Romanian
The SCHED.LOG file could not be opened.
.
Language=Russian
The SCHED.LOG file could not be opened.
.
Language=Spanish
The SCHED.LOG file could not be opened.
.
Language=Turkish
The SCHED.LOG file could not be opened.
.
Language=Chinese
无法打开 SCHED.LOG 文件。
.
Language=Taiwanese
無法開啟 SCHED.LOG 檔案。
.

MessageId=3805
Severity=Success
Facility=System
SymbolicName=APPERR_3805
Language=English
The Server service has not been started.
.
Language=Polish
Usługa Serwer nie została uruchomiona.
.
Language=Romanian
The Server service has not been started.
.
Language=Russian
The Server service has not been started.
.
Language=Spanish
The Server service has not been started.
.
Language=Turkish
The Server service has not been started.
.
Language=Chinese
Server 服务尚未启动。
.
Language=Taiwanese
Server 服務尚未啟動。
.

MessageId=3806
Severity=Success
Facility=System
SymbolicName=APPERR_3806
Language=English
The AT job ID does not exist.
.
Language=Polish
Identyfikator zadania AT nie istnieje.
.
Language=Romanian
The AT job ID does not exist.
.
Language=Russian
The AT job ID does not exist.
.
Language=Spanish
The AT job ID does not exist.
.
Language=Turkish
The AT job ID does not exist.
.
Language=Chinese
AT 作业 ID 不存在。
.
Language=Taiwanese
AT 工作 ID 不存在。
.

MessageId=3807
Severity=Success
Facility=System
SymbolicName=APPERR_3807
Language=English
The AT schedule file is corrupted.
.
Language=Polish
Plik harmonogramu AT jest uszkodzony.
.
Language=Romanian
The AT schedule file is corrupted.
.
Language=Russian
The AT schedule file is corrupted.
.
Language=Spanish
The AT schedule file is corrupted.
.
Language=Turkish
The AT schedule file is corrupted.
.
Language=Chinese
AT 计划文件已损坏。
.
Language=Taiwanese
AT 排程檔案已損毀。
.

MessageId=3808
Severity=Success
Facility=System
SymbolicName=APPERR_3808
Language=English
The delete failed due to a problem with the AT schedule file.
.
Language=Polish
Usunięcie nie powiodło się z powodu problemu z plikiem harmonogramu AT.
.
Language=Romanian
The delete failed due to a problem with the AT schedule file.
.
Language=Russian
The delete failed due to a problem with the AT schedule file.
.
Language=Spanish
The delete failed due to a problem with the AT schedule file.
.
Language=Turkish
The delete failed due to a problem with the AT schedule file.
.
Language=Chinese
由于 AT 计划文件出现问题，删除失败。
.
Language=Taiwanese
由於 AT 排程檔案發生問題，刪除失敗。
.

MessageId=3809
Severity=Success
Facility=System
SymbolicName=APPERR_3809
Language=English
The command line cannot exceed 259 characters.
.
Language=Polish
Długość wiersza polecenia nie może przekraczać 259 znaków.
.
Language=Romanian
The command line cannot exceed 259 characters.
.
Language=Russian
The command line cannot exceed 259 characters.
.
Language=Spanish
The command line cannot exceed 259 characters.
.
Language=Turkish
The command line cannot exceed 259 characters.
.
Language=Chinese
命令行不能超过 259 个字符。
.
Language=Taiwanese
命令列不能超過 259 個字元。
.

MessageId=3810
Severity=Success
Facility=System
SymbolicName=APPERR_3810
Language=English
The AT schedule file could not be updated because the disk is full.
.
Language=Polish
Nie można zaktualizować pliku harmonogramu AT, ponieważ dysk jest zapełniony.
.
Language=Romanian
The AT schedule file could not be updated because the disk is full.
.
Language=Russian
The AT schedule file could not be updated because the disk is full.
.
Language=Spanish
The AT schedule file could not be updated because the disk is full.
.
Language=Turkish
The AT schedule file could not be updated because the disk is full.
.
Language=Chinese
由于磁盘已满，无法更新 AT 计划文件。
.
Language=Taiwanese
因為磁碟已滿，所以無法更新 AT 排程檔案。
.

MessageId=3812
Severity=Success
Facility=System
SymbolicName=APPERR_3812
Language=English
The AT schedule file is invalid.  Please delete the file and create a new one.
.
Language=Polish
Plik harmonogramu AT jest nieprawidłowy. Usuń ten plik i utwórz nowy.
.
Language=Romanian
The AT schedule file is invalid.  Please delete the file and create a new one.
.
Language=Russian
The AT schedule file is invalid.  Please delete the file and create a new one.
.
Language=Spanish
The AT schedule file is invalid.  Please delete the file and create a new one.
.
Language=Turkish
The AT schedule file is invalid.  Please delete the file and create a new one.
.
Language=Chinese
AT 计划文件无效。请删除该文件并创建一个新文件。
.
Language=Taiwanese
AT 排程檔案無效。請刪除該檔案並建立新檔案。
.

MessageId=3813
Severity=Success
Facility=System
SymbolicName=APPERR_3813
Language=English
The AT schedule file was deleted.
.
Language=Polish
Plik harmonogramu AT został usunięty.
.
Language=Romanian
The AT schedule file was deleted.
.
Language=Russian
The AT schedule file was deleted.
.
Language=Spanish
The AT schedule file was deleted.
.
Language=Turkish
The AT schedule file was deleted.
.
Language=Chinese
已删除 AT 计划文件。
.
Language=Taiwanese
已刪除 AT 排程檔案。
.

MessageId=3814
Severity=Success
Facility=System
SymbolicName=APPERR_3814
Language=English
The syntax of this command is:

AT [id] [/DELETE]
AT time [/EVERY:date | /NEXT:date] command

The AT command schedules a program command to run at a
later date and time on a server.  It also displays the
list of programs and commands scheduled to be run.

You can specify the date as M,T,W,Th,F,Sa,Su or 1-31
for the day of the month.

You can specify the time in the 24 hour HH:MM format.
.
Language=Polish
Składnia tego polecenia jest następująca:\n\n
AT [identyfikator] [/DELETE]\n
AT godzina [/EVERY:data | /NEXT:data] polecenie\n\n
Polecenie AT służy do planowania wykonania programu lub polecenia na serwerze\n
o określonej godzinie i w określonym dniu. Pozwala ono też wyświetlić listę\n
programów i poleceń zaplanowanych do wykonania.\n\n
Datę można określić jako Pn,Wt,Sr,Cz,Pt,So,N lub 1-31\n
(dzień miesiąca).\n\n
Godzinę można określić w formacie 24-godzinnym: HH:MM.
.
Language=Romanian
The syntax of this command is:

AT [id] [/DELETE]
AT time [/EVERY:date | /NEXT:date] command

The AT command schedules a program command to run at a
later date and time on a server.  It also displays the
list of programs and commands scheduled to be run.

You can specify the date as M,T,W,Th,F,Sa,Su or 1-31
for the day of the month.

You can specify the time in the 24 hour HH:MM format.
.
Language=Russian
The syntax of this command is:

AT [id] [/DELETE]
AT time [/EVERY:date | /NEXT:date] command

The AT command schedules a program command to run at a
later date and time on a server.  It also displays the
list of programs and commands scheduled to be run.

You can specify the date as M,T,W,Th,F,Sa,Su or 1-31
for the day of the month.

You can specify the time in the 24 hour HH:MM format.
.
Language=Spanish
The syntax of this command is:

AT [id] [/DELETE]
AT time [/EVERY:date | /NEXT:date] command

The AT command schedules a program command to run at a
later date and time on a server.  It also displays the
list of programs and commands scheduled to be run.

You can specify the date as M,T,W,Th,F,Sa,Su or 1-31
for the day of the month.

You can specify the time in the 24 hour HH:MM format.
.
Language=Turkish
The syntax of this command is:

AT [id] [/DELETE]
AT time [/EVERY:date | /NEXT:date] command

The AT command schedules a program command to run at a
later date and time on a server.  It also displays the
list of programs and commands scheduled to be run.

You can specify the date as M,T,W,Th,F,Sa,Su or 1-31
for the day of the month.

You can specify the time in the 24 hour HH:MM format.
.
Language=Chinese
此命令的语法是：


AT [id] [/DELETE]

AT time [/EVERY:date | /NEXT:date] command


AT 命令安排程序命令在服务器上的

稍后日期和时间运行。它还会显示已安排

运行的程序和命令的列表。


可以将日期指定为 M,T,W,Th,F,Sa,Su，或指定为 1-31

表示每月的第几天。


可以使用 24 小时 HH:MM 格式指定时间。
.
Language=Taiwanese
此命令的語法是：


AT [id] [/DELETE]

AT time [/EVERY:date | /NEXT:date] command


AT 命令會排程程式命令於伺服器上的

稍後日期與時間執行。它也會顯示已排程

要執行的程式和命令清單。


您可以將日期指定為 M,T,W,Th,F,Sa,Su，或指定為 1-31

代表每月的日期。


您可以用 24 小時制 HH:MM 格式來指定時間。
.

MessageId=3815
Severity=Success
Facility=System
SymbolicName=APPERR_3815
Language=English
The AT command has timed-out.
Please try again later.
.
Language=Polish
Upłynął limit czasu polecenia AT.\n
Spróbuj ponownie później.
.
Language=Romanian
The AT command has timed-out.
Please try again later.
.
Language=Russian
The AT command has timed-out.
Please try again later.
.
Language=Spanish
The AT command has timed-out.
Please try again later.
.
Language=Turkish
The AT command has timed-out.
Please try again later.
.
Language=Chinese
AT 命令已超时。

请稍后再试。
.
Language=Taiwanese
AT 命令已逾時。

請稍後再試。
.

MessageId=3816
Severity=Success
Facility=System
SymbolicName=APPERR_3816
Language=English
The minimum password age for user accounts cannot be greater
than the maximum password age.
.
Language=Polish
Minimalny okres ważności hasła dla kont użytkowników nie może być większy niż\n
maksymalny okres ważności hasła.
.
Language=Romanian
The minimum password age for user accounts cannot be greater
than the maximum password age.
.
Language=Russian
The minimum password age for user accounts cannot be greater
than the maximum password age.
.
Language=Spanish
The minimum password age for user accounts cannot be greater
than the maximum password age.
.
Language=Turkish
The minimum password age for user accounts cannot be greater
than the maximum password age.
.
Language=Chinese
用户帐户的密码最短使用期限不能大于

密码最长使用期限。
.
Language=Taiwanese
使用者帳戶的密碼最短使用期限不能大於

密碼最長使用期限。
.

MessageId=3817
Severity=Success
Facility=System
SymbolicName=APPERR_3817
Language=English
You have specified a value that is incompatible
with servers with down-level software. Please specify a lower value.
.
Language=Polish
Określono wartość, która nie jest zgodna z serwerami wyposażonymi\n
w oprogramowanie niskiego poziomu. Określ mniejszą wartość.
.
Language=Romanian
You have specified a value that is incompatible
with servers with down-level software. Please specify a lower value.
.
Language=Russian
You have specified a value that is incompatible
with servers with down-level software. Please specify a lower value.
.
Language=Spanish
You have specified a value that is incompatible
with servers with down-level software. Please specify a lower value.
.
Language=Turkish
You have specified a value that is incompatible
with servers with down-level software. Please specify a lower value.
.
Language=Chinese
您指定的值与运行旧版软件的服务器

不兼容。请指定一个较小的值。
.
Language=Taiwanese
您指定的值與使用舊版軟體的伺服器

不相容。請指定較小的值。
.

MessageId=3870
Severity=Success
Facility=System
SymbolicName=APPERR_3870
Language=English
%1 is not a valid computer name.
.
Language=Polish
%1 nie jest prawidłową nazwą komputera.
.
Language=Romanian
%1 is not a valid computer name.
.
Language=Russian
%1 is not a valid computer name.
.
Language=Spanish
%1 is not a valid computer name.
.
Language=Turkish
%1 is not a valid computer name.
.
Language=Chinese
%1 不是有效的计算机名。
.
Language=Taiwanese
%1 不是有效的電腦名稱。
.

MessageId=3871
Severity=Success
Facility=System
SymbolicName=APPERR_3871
Language=English
%1 is not a valid Windows network message number.
.
Language=Polish
%1 nie jest prawidłowym numerem komunikatu sieciowego systemu LiberNT.
.
Language=Romanian
%1 is not a valid Windows network message number.
.
Language=Russian
%1 is not a valid Windows network message number.
.
Language=Spanish
%1 is not a valid Windows network message number.
.
Language=Turkish
%1 is not a valid Windows network message number.
.
Language=Chinese
%1 不是有效的 Windows 网络消息编号。
.
Language=Taiwanese
%1 不是有效的 Windows 網路訊息編號。
.

MessageId=3900
Severity=Success
Facility=System
SymbolicName=APPERR_3900
Language=English
Message from %1 to %2 on %3
.
Language=Polish
Komunikat od %1 dla %2 wysłany %3
.
Language=Romanian
Message from %1 to %2 on %3
.
Language=Russian
Message from %1 to %2 on %3
.
Language=Spanish
Message from %1 to %2 on %3
.
Language=Turkish
Message from %1 to %2 on %3
.
Language=Chinese
来自 %1 发往 %2 的消息（位于 %3）
.
Language=Taiwanese
來自 %1 傳給 %2 的訊息（位於 %3）
.

MessageId=3901
Severity=Success
Facility=System
SymbolicName=APPERR_3901
Language=English
****
.
Language=Polish
****
.
Language=Romanian
****
.
Language=Russian
****
.
Language=Spanish
****
.
Language=Turkish
****
.
Language=Chinese
****
.
Language=Taiwanese
****
.

MessageId=3902
Severity=Success
Facility=System
SymbolicName=APPERR_3902
Language=English
**** unexpected end of message ****
.
Language=Polish
**** nieoczekiwany koniec komunikatu ****
.
Language=Romanian
**** unexpected end of message ****
.
Language=Russian
**** unexpected end of message ****
.
Language=Spanish
**** unexpected end of message ****
.
Language=Turkish
**** unexpected end of message ****
.
Language=Chinese
**** 消息意外结束 ****
.
Language=Taiwanese
**** 訊息非預期結束 ****
.

MessageId=3905
Severity=Success
Facility=System
SymbolicName=APPERR_3905
Language=English
Press ESC to exit
.
Language=Polish
Aby zakończyć, naciśnij klawisz ESC
.
Language=Romanian
Press ESC to exit
.
Language=Russian
Press ESC to exit
.
Language=Spanish
Press ESC to exit
.
Language=Turkish
Press ESC to exit
.
Language=Chinese
按 ESC 键退出
.
Language=Taiwanese
按 ESC 鍵結束
.

MessageId=3906
Severity=Success
Facility=System
SymbolicName=APPERR_3906
Language=English
...
.
Language=Polish
...
.
Language=Romanian
...
.
Language=Russian
...
.
Language=Spanish
...
.
Language=Turkish
...
.
Language=Chinese
...
.
Language=Taiwanese
...
.

MessageId=3910
Severity=Success
Facility=System
SymbolicName=APPERR_3910
Language=English
Current time at %1 is %2
.
Language=Polish
Bieżąca godzina na %1 to %2
.
Language=Romanian
Current time at %1 is %2
.
Language=Russian
Current time at %1 is %2
.
Language=Spanish
Current time at %1 is %2
.
Language=Turkish
Current time at %1 is %2
.
Language=Chinese
%1 的当前时间是 %2
.
Language=Taiwanese
%1 目前的時間是 %2
.

MessageId=3911
Severity=Success
Facility=System
SymbolicName=APPERR_3911
Language=English
The current local clock is %1
Do you want to set the local computer's time to match the
time at %2? %3: %0
.
Language=Polish
Bieżący zegar lokalny wskazuje %1\n
Czy chcesz ustawić czas lokalnego komputera, aby zgadzał się\n
z czasem na %2? %3: %0
.
Language=Romanian
The current local clock is %1
Do you want to set the local computer's time to match the
time at %2? %3: %0
.
Language=Russian
Do you want to set the local computer's time to match the\n
time at %2? %3: %0
.
Language=Spanish
The current local clock is %1
Do you want to set the local computer's time to match the
time at %2? %3: %0
.
Language=Turkish
The current local clock is %1
Do you want to set the local computer's time to match the
time at %2? %3: %0
.
Language=Chinese
当前本地时钟是 %1

是否要将本地计算机的时间设置为与

%2 的时间匹配？%3：%0
.
Language=Taiwanese
目前的本機時鐘為 %1

您要設定本機電腦的時間以符合

%2 的時間嗎？%3：%0
.

MessageId=3912
Severity=Success
Facility=System
SymbolicName=APPERR_3912
Language=English
Could not locate a time-server.
.
Language=Polish
Nie można zlokalizować serwera czasu.
.
Language=Romanian
Could not locate a time-server.
.
Language=Russian
Could not locate a time-server.
.
Language=Spanish
Could not locate a time-server.
.
Language=Turkish
Could not locate a time-server.
.
Language=Chinese
找不到时间服务器。
.
Language=Taiwanese
找不到時間伺服器。
.

MessageId=3913
Severity=Success
Facility=System
SymbolicName=APPERR_3913
Language=English
Could not find the domain controller for domain %1.
.
Language=Polish
Nie można odnaleźć kontrolera domeny dla domeny %1.
.
Language=Romanian
Could not find the domain controller for domain %1.
.
Language=Russian
Could not find the domain controller for domain %1.
.
Language=Spanish
Could not find the domain controller for domain %1.
.
Language=Turkish
Could not find the domain controller for domain %1.
.
Language=Chinese
找不到域 %1 的域控制器。
.
Language=Taiwanese
找不到網域 %1 的網域控制站。
.

MessageId=3914
Severity=Success
Facility=System
SymbolicName=APPERR_3914
Language=English
Local time (GMT%3) at %1 is %2
.
Language=Polish
Czas lokalny (GMT%3) o %1 to %2
.
Language=Romanian
Local time (GMT%3) at %1 is %2
.
Language=Russian
Local time (GMT%3) at %1 is %2
.
Language=Spanish
Local time (GMT%3) at %1 is %2
.
Language=Turkish
Local time (GMT%3) at %1 is %2
.
Language=Chinese
%1 的当地时间（GMT%3）是 %2
.
Language=Taiwanese
%1 的當地時間（GMT%3）為 %2
.

MessageId=3915
Severity=Success
Facility=System
SymbolicName=APPERR_3915
Language=English
The user's home directory could not be determined.
.
Language=Polish
Nie można określić katalogu macierzystego użytkownika.
.
Language=Romanian
The user's home directory could not be determined.
.
Language=Russian
The user's home directory could not be determined.
.
Language=Spanish
The user's home directory could not be determined.
.
Language=Turkish
The user's home directory could not be determined.
.
Language=Chinese
无法确定用户的主目录。
.
Language=Taiwanese
無法判斷使用者的主目錄。
.

MessageId=3916
Severity=Success
Facility=System
SymbolicName=APPERR_3916
Language=English
The user's home directory has not been specified.
.
Language=Polish
Nie określono katalogu macierzystego użytkownika.
.
Language=Romanian
The user's home directory has not been specified.
.
Language=Russian
The user's home directory has not been specified.
.
Language=Spanish
The user's home directory has not been specified.
.
Language=Turkish
The user's home directory has not been specified.
.
Language=Chinese
尚未指定用户的主目录。
.
Language=Taiwanese
尚未指定使用者的主目錄。
.

MessageId=3917
Severity=Success
Facility=System
SymbolicName=APPERR_3917
Language=English
The name specified for the user's home directory (%1) is not a universal naming convention (UNC) name.
.
Language=Polish
Nazwa podana dla katalogu macierzystego użytkownika (%1) nie jest nazwą konwencji UNC.
.
Language=Romanian
The name specified for the user's home directory (%1) is not a universal naming convention (UNC) name.
.
Language=Russian
The name specified for the user's home directory (%1) is not a universal naming convention (UNC) name.
.
Language=Spanish
The name specified for the user's home directory (%1) is not a universal naming convention (UNC) name.
.
Language=Turkish
The name specified for the user's home directory (%1) is not a universal naming convention (UNC) name.
.
Language=Chinese
为用户的主目录（%1）指定的名称不是通用命名约定（UNC）名称。
.
Language=Taiwanese
為使用者主目錄指定的名稱（%1）不是通用命名慣例（UNC）名稱。
.

MessageId=3918
Severity=Success
Facility=System
SymbolicName=APPERR_3918
Language=English
Drive %1 is now connected to %2. Your home directory is %3\%4.
.
Language=Polish
Dysk %1 jest obecnie podłączony do %2. Katalog macierzysty użytkownika to %3\\%4.
.
Language=Romanian
Drive %1 is now connected to %2. Your home directory is %3\%4.
.
Language=Russian
Drive %1 is now connected to %2. Your home directory is %3\%4.
.
Language=Spanish
Drive %1 is now connected to %2. Your home directory is %3\%4.
.
Language=Turkish
Drive %1 is now connected to %2. Your home directory is %3\%4.
.
Language=Chinese
驱动器 %1 现在已连接到 %2。您的主目录是 %3\\%4。
.
Language=Taiwanese
磁碟機 %1 現在已連線到 %2。您的主目錄是 %3\\%4。
.

MessageId=3919
Severity=Success
Facility=System
SymbolicName=APPERR_3919
Language=English
Drive %1 is now connected to %2.
.
Language=Polish
Dysk %1 jest obecnie podłączony do %2.
.
Language=Romanian
Conectarea %1 la %2 a fost realizată.
.
Language=Russian
%1 сейчас подключен к %2.
.
Language=Spanish
Drive %1 is now connected to %2.
.
Language=Turkish
%1 şuna bağlandı: %2
.
Language=Chinese
%1 现在连接到 %2.
.
Language=Taiwanese
磁碟機 %1 現在已連線到 %2。
.

; Language=Italian
; %1 è ora connesso con %2.
; .

MessageId=3920
Severity=Success
Facility=System
SymbolicName=APPERR_3920
Language=English
There are no available drive letters left.
.
Language=Polish
Nie pozostały już żadne dostępne litery dysku.
.
Language=Romanian
There are no available drive letters left.
.
Language=Russian
There are no available drive letters left.
.
Language=Spanish
There are no available drive letters left.
.
Language=Turkish
There are no available drive letters left.
.
Language=Chinese
没有可用的驱动器号了。
.
Language=Taiwanese
已沒有可用的磁碟機代號。
.

MessageId=3932
Severity=Success
Facility=System
SymbolicName=APPERR_3932
Language=English
%1 is not a valid domain or workgroup name.
.
Language=Polish
%1 nie jest prawidłową nazwą domeny lub grupy roboczej.
.
Language=Romanian
%1 is not a valid domain or workgroup name.
.
Language=Russian
%1 is not a valid domain or workgroup name.
.
Language=Spanish
%1 is not a valid domain or workgroup name.
.
Language=Turkish
%1 is not a valid domain or workgroup name.
.
Language=Chinese
%1 不是有效的域或工作组名称。
.
Language=Taiwanese
%1 不是有效的網域或工作群組名稱。
.

MessageId=3935
Severity=Success
Facility=System
SymbolicName=APPERR_3935
Language=English
The current SNTP value is: %1
.
Language=Polish
Bieżąca wartość SNTP to: %1
.
Language=Romanian
The current SNTP value is: %1
.
Language=Russian
The current SNTP value is: %1
.
Language=Spanish
The current SNTP value is: %1
.
Language=Turkish
The current SNTP value is: %1
.
Language=Chinese
当前的 SNTP 值是：%1
.
Language=Taiwanese
目前的 SNTP 值是：%1
.

MessageId=3936
Severity=Success
Facility=System
SymbolicName=APPERR_3936
Language=English
This computer is not currently configured to use a specific SNTP server.
.
Language=Polish
Ten komputer nie jest obecnie skonfigurowany do używania określonego serwera SNTP.
.
Language=Romanian
This computer is not currently configured to use a specific SNTP server.
.
Language=Russian
This computer is not currently configured to use a specific SNTP server.
.
Language=Spanish
This computer is not currently configured to use a specific SNTP server.
.
Language=Turkish
This computer is not currently configured to use a specific SNTP server.
.
Language=Chinese
此计算机当前未配置为使用特定的 SNTP 服务器。
.
Language=Taiwanese
這部電腦目前未設定為使用特定的 SNTP 伺服器。
.

MessageId=3937
Severity=Success
Facility=System
SymbolicName=APPERR_3937
Language=English
This current autoconfigured SNTP value is: %1
.
Language=Polish
Tą bieżącą skonfigurowaną automatycznie wartością SNTP jest: %1
.
Language=Romanian
This current autoconfigured SNTP value is: %1
.
Language=Russian
This current autoconfigured SNTP value is: %1
.
Language=Spanish
This current autoconfigured SNTP value is: %1
.
Language=Turkish
This current autoconfigured SNTP value is: %1
.
Language=Chinese
当前自动配置的 SNTP 值是：%1
.
Language=Taiwanese
目前自動設定的 SNTP 值是：%1
.

MessageId=3951
Severity=Success
Facility=System
SymbolicName=APPERR_3951
Language=English
You specified too many values for the %1 option.
.
Language=Polish
Określono zbyt wiele wartości dla opcji %1.
.
Language=Romanian
You specified too many values for the %1 option.
.
Language=Russian
You specified too many values for the %1 option.
.
Language=Spanish
You specified too many values for the %1 option.
.
Language=Turkish
You specified too many values for the %1 option.
.
Language=Chinese
您为 %1 选项指定了过多的值。
.
Language=Taiwanese
您為 %1 選項指定了過多的值。
.

MessageId=3952
Severity=Success
Facility=System
SymbolicName=APPERR_3952
Language=English
You entered an invalid value for the %1 option.
.
Language=Polish
Wprowadzono nieprawidłową wartość dla opcji %1.
.
Language=Romanian
Ați introdus o valoare nevalidă pentru opțiunea %1.
.
Language=Russian
Вы ввели неверный данные для данной опции %1.
.
Language=Spanish
El valor para la opción %1 no es válido.
.
Language=Turkish
%1 seçeneği için geçersiz bir değer girdiniz.
.
Language=Chinese
您输入了 %1 选项的无效的值。
.
Language=Taiwanese
您輸入了無效的值為 %1 選項。
.

MessageId=3953
Severity=Success
Facility=System
SymbolicName=APPERR_3953
Language=English
The syntax is incorrect.
.
Language=Polish
Składnia jest niepoprawna.
.
Language=Romanian
The syntax is incorrect.
.
Language=Russian
The syntax is incorrect.
.
Language=Spanish
The syntax is incorrect.
.
Language=Turkish
The syntax is incorrect.
.
Language=Chinese
语法不正确。
.
Language=Taiwanese
語法不正確。
.

MessageId=3960
Severity=Success
Facility=System
SymbolicName=APPERR_3960
Language=English
You specified an invalid file number.
.
Language=Polish
Określono nieprawidłowy numer pliku.
.
Language=Romanian
You specified an invalid file number.
.
Language=Russian
You specified an invalid file number.
.
Language=Spanish
You specified an invalid file number.
.
Language=Turkish
You specified an invalid file number.
.
Language=Chinese
您指定了无效的文件编号。
.
Language=Taiwanese
您指定了無效的檔案編號。
.

MessageId=3961
Severity=Success
Facility=System
SymbolicName=APPERR_3961
Language=English
You specified an invalid print job number.
.
Language=Polish
Określono nieprawidłowy numer zadania drukowania.
.
Language=Romanian
You specified an invalid print job number.
.
Language=Russian
You specified an invalid print job number.
.
Language=Spanish
You specified an invalid print job number.
.
Language=Turkish
You specified an invalid print job number.
.
Language=Chinese
您指定了无效的打印作业编号。
.
Language=Taiwanese
您指定了無效的列印工作編號。
.

MessageId=3963
Severity=Success
Facility=System
SymbolicName=APPERR_3963
Language=English
The user or group account specified cannot be found.
.
Language=Polish
Nie można odnaleźć określonego konta użytkownika lub grupy.
.
Language=Romanian
The user or group account specified cannot be found.
.
Language=Russian
The user or group account specified cannot be found.
.
Language=Spanish
The user or group account specified cannot be found.
.
Language=Turkish
The user or group account specified cannot be found.
.
Language=Chinese
找不到指定的用户或组帐户。
.
Language=Taiwanese
找不到指定的使用者或群組帳戶。
.

MessageId=3965
Severity=Success
Facility=System
SymbolicName=APPERR_3965
Language=English
The user was added but could not be enabled for File and Print
Services for NetWare.
.
Language=Polish
Dodano użytkownika, ale nie można włączyć dla niego obsługi plików\n
i drukowania w systemie NetWare.
.
Language=Romanian
The user was added but could not be enabled for File and Print
Services for NetWare.
.
Language=Russian
The user was added but could not be enabled for File and Print
Services for NetWare.
.
Language=Spanish
The user was added but could not be enabled for File and Print
Services for NetWare.
.
Language=Turkish
The user was added but could not be enabled for File and Print
Services for NetWare.
.
Language=Chinese
已添加该用户，但无法为其启用

适用于 NetWare 的文件和打印服务。
.
Language=Taiwanese
已新增該使用者，但無法為其啟用

NetWare 檔案及列印服務。
.

MessageId=3966
Severity=Success
Facility=System
SymbolicName=APPERR_3966
Language=English
File and Print Services for NetWare is not installed.
.
Language=Polish
Nie zainstalowano obsługi plików i drukowania w systemie NetWare.
.
Language=Romanian
File and Print Services for NetWare is not installed.
.
Language=Russian
File and Print Services for NetWare is not installed.
.
Language=Spanish
File and Print Services for NetWare is not installed.
.
Language=Turkish
File and Print Services for NetWare is not installed.
.
Language=Chinese
未安装适用于 NetWare 的文件和打印服务。
.
Language=Taiwanese
尚未安裝 NetWare 檔案及列印服務。
.

MessageId=3967
Severity=Success
Facility=System
SymbolicName=APPERR_3967
Language=English
Cannot set user properties for File and Print Services for NetWare.
.
Language=Polish
Nie można ustawić właściwości użytkownika dla obsługi plików i drukowania w systemie NetWare.
.
Language=Romanian
Cannot set user properties for File and Print Services for NetWare.
.
Language=Russian
Cannot set user properties for File and Print Services for NetWare.
.
Language=Spanish
Cannot set user properties for File and Print Services for NetWare.
.
Language=Turkish
Cannot set user properties for File and Print Services for NetWare.
.
Language=Chinese
无法为“适用于 NetWare 的文件和打印服务”设置用户属性。
.
Language=Taiwanese
無法設定「NetWare 檔案及列印服務」的使用者內容。
.

MessageId=3968
Severity=Success
Facility=System
SymbolicName=APPERR_3968
Language=English
Password for %1 is: %2
.
Language=Polish
Hasło dla %1 to: %2
.
Language=Romanian
Password for %1 is: %2
.
Language=Russian
Password for %1 is: %2
.
Language=Spanish
Password for %1 is: %2
.
Language=Turkish
Password for %1 is: %2
.
Language=Chinese
%1 的密码是：%2
.
Language=Taiwanese
%1 的密碼是：%2
.

MessageId=3969
Severity=Success
Facility=System
SymbolicName=APPERR_3969
Language=English
NetWare compatible logon
.
Language=Polish
Logowanie zgodne z systemem NetWare
.
Language=Romanian
NetWare compatible logon
.
Language=Russian
NetWare compatible logon
.
Language=Spanish
NetWare compatible logon
.
Language=Turkish
NetWare compatible logon
.
Language=Chinese
兼容 NetWare 的登录
.
Language=Taiwanese
與 NetWare 相容的登入
.


;
; apperr2.h (non-public) message definitions (4300 - 5299 APPERR2_BASE)
;

MessageId=4300
Severity=Success
Facility=System
SymbolicName=APPERR2_4300
Language=English
Yes%0
.
Language=Polish
Tak%0
.
Language=Romanian
Da%0
.
Language=Russian
Да%0
.
Language=Spanish
Sí%0
.
Language=Turkish
Evet%0
.
Language=Chinese
是%0
.
Language=Taiwanese
是%0
.

MessageId=4301
Severity=Success
Facility=System
SymbolicName=APPERR2_4301
Language=English
No%0
.
Language=Polish
Nie%0
.
Language=Romanian
Nu%0
.
Language=Russian
Нет%0
.
Language=Spanish
No%0
.
Language=Turkish
Hayır%0
.
Language=Chinese
否%0
.
Language=Taiwanese
否%0
.

MessageId=4302
Severity=Success
Facility=System
SymbolicName=APPERR2_4302
Language=English
All%0
.
Language=Polish
Wszystkie%0
.
Language=Romanian
Toate%0
.
Language=Russian
Все%0
.
Language=Spanish
Todos%0
.
Language=Turkish
Tümü%0
.
Language=Chinese
所有%0
.
Language=Taiwanese
所有%0
.

MessageId=4303
Severity=Success
Facility=System
SymbolicName=APPERR2_4303
Language=English
None%0
.
Language=Polish
Brak%0
.
Language=Romanian
Nespecificat%0
.
Language=Russian
Нет%0
.
Language=Spanish
Ninguno%0
.
Language=Turkish
Yok%0
.
Language=Chinese
无%0
.
Language=Taiwanese
無%0
.

MessageId=4304
Severity=Success
Facility=System
SymbolicName=APPERR2_4304
Language=English
Always%0
.
Language=Polish
Zawsze%0
.
Language=Romanian
Always%0
.
Language=Russian
Always%0
.
Language=Spanish
Always%0
.
Language=Turkish
Always%0
.
Language=Chinese
总是%0
.
Language=Taiwanese
永遠%0
.

MessageId=4305
Severity=Success
Facility=System
SymbolicName=APPERR2_4305
Language=English
Never%0
.
Language=Polish
Nigdy%0
.
Language=Romanian
Niciodată%0
.
Language=Russian
Никогда%0
.
Language=Spanish
Nunca%0
.
Language=Turkish
Hiçbir Zaman%0
.
Language=Chinese
永不%0
.
Language=Taiwanese
永不%0
.

MessageId=4306
Severity=Success
Facility=System
SymbolicName=APPERR2_4306
Language=English
Unlimited%0
.
Language=Polish
Bez ograniczeń%0
.
Language=Romanian
Nelimitat%0
.
Language=Russian
Не ограничено%0
.
Language=Spanish
Unlimited%0
.
Language=Turkish
Unlimited%0
.
Language=Chinese
无限制%0
.
Language=Taiwanese
無限制%0
.

MessageId=4307
Severity=Success
Facility=System
SymbolicName=APPERR2_4307
Language=English
Sunday%0
.
Language=Polish
Niedziela%0
.
Language=Romanian
Sunday%0
.
Language=Russian
Sunday%0
.
Language=Spanish
Sunday%0
.
Language=Turkish
Sunday%0
.
Language=Chinese
星期日%0
.
Language=Taiwanese
星期日%0
.

MessageId=4308
Severity=Success
Facility=System
SymbolicName=APPERR2_4308
Language=English
Monday%0
.
Language=Polish
Poniedzialek%0
.
Language=Romanian
Monday%0
.
Language=Russian
Monday%0
.
Language=Spanish
Monday%0
.
Language=Turkish
Monday%0
.
Language=Chinese
星期一%0
.
Language=Taiwanese
星期一%0
.

MessageId=4309
Severity=Success
Facility=System
SymbolicName=APPERR2_4309
Language=English
Tuesday%0
.
Language=Polish
Wtorek%0
.
Language=Romanian
Tuesday%0
.
Language=Russian
Tuesday%0
.
Language=Spanish
Tuesday%0
.
Language=Turkish
Tuesday%0
.
Language=Chinese
星期二%0
.
Language=Taiwanese
星期二%0
.

MessageId=4310
Severity=Success
Facility=System
SymbolicName=APPERR2_4310
Language=English
Wednesday%0
.
Language=Polish
Sroda%0
.
Language=Romanian
Wednesday%0
.
Language=Russian
Wednesday%0
.
Language=Spanish
Wednesday%0
.
Language=Turkish
Wednesday%0
.
Language=Chinese
星期三%0
.
Language=Taiwanese
星期三%0
.

MessageId=4311
Severity=Success
Facility=System
SymbolicName=APPERR2_4311
Language=English
Thursday%0
.
Language=Polish
Czwartek%0
.
Language=Romanian
Thursday%0
.
Language=Russian
Thursday%0
.
Language=Spanish
Thursday%0
.
Language=Turkish
Thursday%0
.
Language=Chinese
星期四%0
.
Language=Taiwanese
星期四%0
.

MessageId=4312
Severity=Success
Facility=System
SymbolicName=APPERR2_4312
Language=English
Friday%0
.
Language=Polish
Piatek%0
.
Language=Romanian
Friday%0
.
Language=Russian
Friday%0
.
Language=Spanish
Friday%0
.
Language=Turkish
Friday%0
.
Language=Chinese
星期五%0
.
Language=Taiwanese
星期五%0
.

MessageId=4313
Severity=Success
Facility=System
SymbolicName=APPERR2_4313
Language=English
Saturday%0
.
Language=Polish
Sobota%0
.
Language=Romanian
Saturday%0
.
Language=Russian
Saturday%0
.
Language=Spanish
Saturday%0
.
Language=Turkish
Saturday%0
.
Language=Chinese
星期六%0
.
Language=Taiwanese
星期六%0
.

MessageId=4314
Severity=Success
Facility=System
SymbolicName=APPERR2_4314
Language=English
Su%0
.
Language=Polish
N%0
.
Language=Romanian
Su%0
.
Language=Russian
Su%0
.
Language=Spanish
Su%0
.
Language=Turkish
Su%0
.
Language=Chinese
Su%0
.
Language=Taiwanese
Su%0
.

MessageId=4315
Severity=Success
Facility=System
SymbolicName=APPERR2_4315
Language=English
M%0
.
Language=Polish
Pn%0
.
Language=Romanian
M%0
.
Language=Russian
M%0
.
Language=Spanish
M%0
.
Language=Turkish
M%0
.
Language=Chinese
M%0
.
Language=Taiwanese
M%0
.

MessageId=4316
Severity=Success
Facility=System
SymbolicName=APPERR2_4316
Language=English
T%0
.
Language=Polish
Wt%0
.
Language=Romanian
T%0
.
Language=Russian
T%0
.
Language=Spanish
T%0
.
Language=Turkish
T%0
.
Language=Chinese
T%0
.
Language=Taiwanese
T%0
.

MessageId=4317
Severity=Success
Facility=System
SymbolicName=APPERR2_4317
Language=English
W%0
.
Language=Polish
Sr%0
.
Language=Romanian
W%0
.
Language=Russian
W%0
.
Language=Spanish
W%0
.
Language=Turkish
W%0
.
Language=Chinese
W%0
.
Language=Taiwanese
W%0
.

MessageId=4318
Severity=Success
Facility=System
SymbolicName=APPERR2_4318
Language=English
Th%0
.
Language=Polish
Cz%0
.
Language=Romanian
Th%0
.
Language=Russian
Th%0
.
Language=Spanish
Th%0
.
Language=Turkish
Th%0
.
Language=Chinese
Th%0
.
Language=Taiwanese
Th%0
.

MessageId=4319
Severity=Success
Facility=System
SymbolicName=APPERR2_4319
Language=English
F%0
.
Language=Polish
Pt%0
.
Language=Romanian
F%0
.
Language=Russian
F%0
.
Language=Spanish
F%0
.
Language=Turkish
F%0
.
Language=Chinese
F%0
.
Language=Taiwanese
F%0
.

MessageId=4320
Severity=Success
Facility=System
SymbolicName=APPERR2_4320
Language=English
S%0
.
Language=Polish
So%0
.
Language=Romanian
S%0
.
Language=Russian
S%0
.
Language=Spanish
S%0
.
Language=Turkish
S%0
.
Language=Chinese
S%0
.
Language=Taiwanese
S%0
.

MessageId=4321
Severity=Success
Facility=System
SymbolicName=APPERR2_4321
Language=English
Unknown%0
.
Language=Polish
Brak danych%0
.
Language=Romanian
Unknown%0
.
Language=Russian
Unknown%0
.
Language=Spanish
Unknown%0
.
Language=Turkish
Unknown%0
.
Language=Chinese
未知%0
.
Language=Taiwanese
不明%0
.

MessageId=4322
Severity=Success
Facility=System
SymbolicName=APPERR2_4322
Language=English
AM%0
.
Language=Polish
AM%0
.
Language=Romanian
AM%0
.
Language=Russian
AM%0
.
Language=Spanish
AM%0
.
Language=Turkish
AM%0
.
Language=Chinese
AM%0
.
Language=Taiwanese
AM%0
.

MessageId=4323
Severity=Success
Facility=System
SymbolicName=APPERR2_4323
Language=English
A.M.%0
.
Language=Polish
A.M.%0
.
Language=Romanian
A.M.%0
.
Language=Russian
A.M.%0
.
Language=Spanish
A.M.%0
.
Language=Turkish
A.M.%0
.
Language=Chinese
A.M.%0
.
Language=Taiwanese
A.M.%0
.

MessageId=4324
Severity=Success
Facility=System
SymbolicName=APPERR2_4324
Language=English
PM%0
.
Language=Polish
PM%0
.
Language=Romanian
PM%0
.
Language=Russian
PM%0
.
Language=Spanish
PM%0
.
Language=Turkish
PM%0
.
Language=Chinese
PM%0
.
Language=Taiwanese
PM%0
.

MessageId=4325
Severity=Success
Facility=System
SymbolicName=APPERR2_4325
Language=English
P.M.%0
.
Language=Polish
P.M.%0
.
Language=Romanian
P.M.%0
.
Language=Russian
P.M.%0
.
Language=Spanish
P.M.%0
.
Language=Turkish
P.M.%0
.
Language=Chinese
P.M.%0
.
Language=Taiwanese
P.M.%0
.

MessageId=4326
Severity=Success
Facility=System
SymbolicName=APPERR2_4326
Language=English
Server%0
.
Language=Polish
Serwer%0
.
Language=Romanian
Server%0
.
Language=Russian
Server%0
.
Language=Spanish
Server%0
.
Language=Turkish
Server%0
.
Language=Chinese
服务器%0
.
Language=Taiwanese
伺服器%0
.

MessageId=4327
Severity=Success
Facility=System
SymbolicName=APPERR2_4327
Language=English
Redirector%0
.
Language=Polish
Readresator%0
.
Language=Romanian
Redirector%0
.
Language=Russian
Redirector%0
.
Language=Spanish
Redirector%0
.
Language=Turkish
Redirector%0
.
Language=Chinese
重定向器%0
.
Language=Taiwanese
重新導向器%0
.

MessageId=4328
Severity=Success
Facility=System
SymbolicName=APPERR2_4328
Language=English
Application%0
.
Language=Polish
Aplikacja%0
.
Language=Romanian
Application%0
.
Language=Russian
Application%0
.
Language=Spanish
Application%0
.
Language=Turkish
Application%0
.
Language=Chinese
应用程序%0
.
Language=Taiwanese
應用程式%0
.

MessageId=4329
Severity=Success
Facility=System
SymbolicName=APPERR2_4329
Language=English
Total%0
.
Language=Polish
Razem%0
.
Language=Romanian
Total%0
.
Language=Russian
Total%0
.
Language=Spanish
Total%0
.
Language=Turkish
Total%0
.
Language=Chinese
总计%0
.
Language=Taiwanese
總計%0
.

MessageId=4330
Severity=Success
Facility=System
SymbolicName=APPERR2_4330
Language=English
? %1 %0
.
Language=Polish
? %1 %0
.
Language=Romanian
? %1 %0
.
Language=Russian
? %1 %0
.
Language=Spanish
? %1 %0
.
Language=Turkish
? %1 %0
.
Language=Chinese
? %1 %0
.
Language=Taiwanese
? %1 %0
.

MessageId=4331
Severity=Success
Facility=System
SymbolicName=APPERR2_4331
Language=English
K%0
.
Language=Polish
K%0
.
Language=Romanian
K%0
.
Language=Russian
K%0
.
Language=Spanish
K%0
.
Language=Turkish
K%0
.
Language=Chinese
K%0
.
Language=Taiwanese
K%0
.

MessageId=4332
Severity=Success
Facility=System
SymbolicName=APPERR2_4332
Language=English
(none)%0
.
Language=Polish
(brak)%0
.
Language=Romanian
(none)%0
.
Language=Russian
(none)%0
.
Language=Spanish
(none)%0
.
Language=Turkish
(none)%0
.
Language=Chinese
(无)%0
.
Language=Taiwanese
(無)%0
.

MessageId=4333
Severity=Success
Facility=System
SymbolicName=APPERR2_4333
Language=English
Device%0
.
Language=Polish
Urządzenie%0
.
Language=Romanian
Device%0
.
Language=Russian
Device%0
.
Language=Spanish
Device%0
.
Language=Turkish
Device%0
.
Language=Chinese
设备%0
.
Language=Taiwanese
裝置%0
.

MessageId=4334
Severity=Success
Facility=System
SymbolicName=APPERR2_4334
Language=English
Remark%0
.
Language=Polish
Uwaga%0
.
Language=Romanian
Remark%0
.
Language=Russian
Remark%0
.
Language=Spanish
Remark%0
.
Language=Turkish
Remark%0
.
Language=Chinese
注释%0
.
Language=Taiwanese
備註%0
.

MessageId=4335
Severity=Success
Facility=System
SymbolicName=APPERR2_4335
Language=English
At%0
.
Language=Polish
Na%0
.
Language=Romanian
At%0
.
Language=Russian
At%0
.
Language=Spanish
At%0
.
Language=Turkish
At%0
.
Language=Chinese
At%0
.
Language=Taiwanese
At%0
.

MessageId=4336
Severity=Success
Facility=System
SymbolicName=APPERR2_4336
Language=English
Queue%0
.
Language=Polish
Kolejka%0
.
Language=Romanian
Queue%0
.
Language=Russian
Queue%0
.
Language=Spanish
Queue%0
.
Language=Turkish
Queue%0
.
Language=Chinese
队列%0
.
Language=Taiwanese
佇列%0
.

MessageId=4337
Severity=Success
Facility=System
SymbolicName=APPERR2_4337
Language=English
Queues%0
.
Language=Polish
Kolejki%0
.
Language=Romanian
Queues%0
.
Language=Russian
Queues%0
.
Language=Spanish
Queues%0
.
Language=Turkish
Queues%0
.
Language=Chinese
队列%0
.
Language=Taiwanese
佇列%0
.

MessageId=4338
Severity=Success
Facility=System
SymbolicName=APPERR2_4338
Language=English
User name%0
.
Language=Polish
Nazwa użytkownika%0
.
Language=Romanian
User name%0
.
Language=Russian
User name%0
.
Language=Spanish
User name%0
.
Language=Turkish
User name%0
.
Language=Chinese
用户名%0
.
Language=Taiwanese
使用者名稱%0
.

MessageId=4339
Severity=Success
Facility=System
SymbolicName=APPERR2_4339
Language=English
Path%0
.
Language=Polish
Ścieżka%0
.
Language=Romanian
Path%0
.
Language=Russian
Path%0
.
Language=Spanish
Path%0
.
Language=Turkish
Path%0
.
Language=Chinese
路径%0
.
Language=Taiwanese
路徑%0
.

MessageId=4340
Severity=Success
Facility=System
SymbolicName=APPERR2_4340
Language=English
(Y/N) [Y]%0
.
Language=Polish
(T/N) [T]%0
.
Language=Romanian
(Y/N) [Y]%0
.
Language=Russian
(Y/N) [Y]%0
.
Language=Spanish
(Y/N) [Y]%0
.
Language=Turkish
(Y/N) [Y]%0
.
Language=Chinese
(Y/N) [Y]%0
.
Language=Taiwanese
(Y/N) [Y]%0
.

MessageId=4341
Severity=Success
Facility=System
SymbolicName=APPERR2_4341
Language=English
(Y/N) [N]%0
.
Language=Polish
(T/N) [N]%0
.
Language=Romanian
(Y/N) [N]%0
.
Language=Russian
(Y/N) [N]%0
.
Language=Spanish
(Y/N) [N]%0
.
Language=Turkish
(Y/N) [N]%0
.
Language=Chinese
(Y/N) [N]%0
.
Language=Taiwanese
(Y/N) [N]%0
.

MessageId=4342
Severity=Success
Facility=System
SymbolicName=APPERR2_4342
Language=English
Error%0
.
Language=Polish
Błąd%0
.
Language=Romanian
Error%0
.
Language=Russian
Error%0
.
Language=Spanish
Error%0
.
Language=Turkish
Error%0
.
Language=Chinese
错误%0
.
Language=Taiwanese
錯誤%0
.

MessageId=4343
Severity=Success
Facility=System
SymbolicName=APPERR2_4343
Language=English
OK%0
.
Language=Polish
OK%0
.
Language=Romanian
OK%0
.
Language=Russian
OK%0
.
Language=Spanish
OK%0
.
Language=Turkish
OK%0
.
Language=Chinese
正常%0
.
Language=Taiwanese
正常%0
.

MessageId=4344
Severity=Success
Facility=System
SymbolicName=APPERR2_4344
Language=English
Y%0
.
Language=Polish
T%0
.
Language=Romanian
Y%0
.
Language=Russian
Y%0
.
Language=Spanish
Y%0
.
Language=Turkish
Y%0
.
Language=Chinese
Y%0
.
Language=Taiwanese
Y%0
.

MessageId=4345
Severity=Success
Facility=System
SymbolicName=APPERR2_4345
Language=English
N%0
.
Language=Polish
N%0
.
Language=Romanian
N%0
.
Language=Russian
N%0
.
Language=Spanish
N%0
.
Language=Turkish
N%0
.
Language=Chinese
N%0
.
Language=Taiwanese
N%0
.

MessageId=4346
Severity=Success
Facility=System
SymbolicName=APPERR2_4346
Language=English
Any%0
.
Language=Polish
Każde%0
.
Language=Romanian
Any%0
.
Language=Russian
Any%0
.
Language=Spanish
Any%0
.
Language=Turkish
Any%0
.
Language=Chinese
任何%0
.
Language=Taiwanese
任何%0
.

MessageId=4347
Severity=Success
Facility=System
SymbolicName=APPERR2_4347
Language=English
A%0
.
Language=Polish
A%0
.
Language=Romanian
A%0
.
Language=Russian
A%0
.
Language=Spanish
A%0
.
Language=Turkish
A%0
.
Language=Chinese
A%0
.
Language=Taiwanese
A%0
.

MessageId=4348
Severity=Success
Facility=System
SymbolicName=APPERR2_4348
Language=English
P%0
.
Language=Polish
P%0
.
Language=Romanian
P%0
.
Language=Russian
P%0
.
Language=Spanish
P%0
.
Language=Turkish
P%0
.
Language=Chinese
P%0
.
Language=Taiwanese
P%0
.

MessageId=4349
Severity=Success
Facility=System
SymbolicName=APPERR2_4349
Language=English
(not found)%0
.
Language=Polish
(nie znaleziono)%0
.
Language=Romanian
(not found)%0
.
Language=Russian
(not found)%0
.
Language=Spanish
(not found)%0
.
Language=Turkish
(not found)%0
.
Language=Chinese
（未找到）%0
.
Language=Taiwanese
（找不到）%0
.

MessageId=4350
Severity=Success
Facility=System
SymbolicName=APPERR2_4350
Language=English
(unknown)%0
.
Language=Polish
(nieznane)%0
.
Language=Romanian
(unknown)%0
.
Language=Russian
(unknown)%0
.
Language=Spanish
(unknown)%0
.
Language=Turkish
(unknown)%0
.
Language=Chinese
（未知）%0
.
Language=Taiwanese
（不明）%0
.

MessageId=4351
Severity=Success
Facility=System
SymbolicName=APPERR2_4351
Language=English
For help on %1 type NET HELP %1
.
Language=Polish
Aby uzyskać Pomoc dla %1, wpisz NET HELP %1
.
Language=Romanian
For help on %1 type NET HELP %1
.
Language=Russian
For help on %1 type NET HELP %1
.
Language=Spanish
For help on %1 type NET HELP %1
.
Language=Turkish
For help on %1 type NET HELP %1
.
Language=Chinese
有关 %1 的帮助，请键入 NET HELP %1
.
Language=Taiwanese
如需 %1 的說明，請輸入 NET HELP %1
.

MessageId=4352
Severity=Success
Facility=System
SymbolicName=APPERR2_4352
Language=English
Grant%0
.
Language=Polish
Grant%0
.
Language=Romanian
Grant%0
.
Language=Russian
Grant%0
.
Language=Spanish
Grant%0
.
Language=Turkish
Grant%0
.
Language=Chinese
授权%0
.
Language=Taiwanese
授與%0
.

MessageId=4353
Severity=Success
Facility=System
SymbolicName=APPERR2_4353
Language=English
Read%0
.
Language=Polish
Read%0
.
Language=Romanian
Read%0
.
Language=Russian
Read%0
.
Language=Spanish
Read%0
.
Language=Turkish
Read%0
.
Language=Chinese
读取%0
.
Language=Taiwanese
讀取%0
.

MessageId=4354
Severity=Success
Facility=System
SymbolicName=APPERR2_4354
Language=English
Change%0
.
Language=Polish
Change%0
.
Language=Romanian
Change%0
.
Language=Russian
Change%0
.
Language=Spanish
Change%0
.
Language=Turkish
Change%0
.
Language=Chinese
更改%0
.
Language=Taiwanese
變更%0
.

MessageId=4355
Severity=Success
Facility=System
SymbolicName=APPERR2_4355
Language=English
Full%0
.
Language=Polish
Full%0
.
Language=Romanian
Full%0
.
Language=Russian
Full%0
.
Language=Spanish
Full%0
.
Language=Turkish
Full%0
.
Language=Chinese
完全%0
.
Language=Taiwanese
完全%0
.

MessageId=4356
Severity=Success
Facility=System
SymbolicName=APPERR2_4356
Language=English
Please type the password: %0
.
Language=Polish
Wpisz hasło: %0
.
Language=Romanian
Please type the password: %0
.
Language=Russian
Please type the password: %0
.
Language=Spanish
Please type the password: %0
.
Language=Turkish
Please type the password: %0
.
Language=Chinese
请键入密码：%0
.
Language=Taiwanese
請輸入密碼：%0
.

MessageId=4357
Severity=Success
Facility=System
SymbolicName=APPERR2_4357
Language=English
Type the password for %1: %0
.
Language=Polish
Wpisz hasło dla %1: %0
.
Language=Romanian
Type the password for %1: %0
.
Language=Russian
Type the password for %1: %0
.
Language=Spanish
Type the password for %1: %0
.
Language=Turkish
Type the password for %1: %0
.
Language=Chinese
请键入 %1 的密码：%0
.
Language=Taiwanese
請輸入 %1 的密碼：%0
.

MessageId=4358
Severity=Success
Facility=System
SymbolicName=APPERR2_4358
Language=English
Type a password for the user: %0
.
Language=Polish
Wpisz hasło dla użytkownika: %0
.
Language=Romanian
Type a password for the user: %0
.
Language=Russian
Type a password for the user: %0
.
Language=Spanish
Type a password for the user: %0
.
Language=Turkish
Type a password for the user: %0
.
Language=Chinese
请键入用户的密码：%0
.
Language=Taiwanese
請輸入使用者的密碼：%0
.

MessageId=4359
Severity=Success
Facility=System
SymbolicName=APPERR2_4359
Language=English
Type the password for the shared resource: %0
.
Language=Polish
Wpisz hasło dla zasobu udostępnionego: %0
.
Language=Romanian
Type the password for the shared resource: %0
.
Language=Russian
Type the password for the shared resource: %0
.
Language=Spanish
Type the password for the shared resource: %0
.
Language=Turkish
Type the password for the shared resource: %0
.
Language=Chinese
请键入共享资源的密码：%0
.
Language=Taiwanese
請輸入共用資源的密碼：%0
.

MessageId=4360
Severity=Success
Facility=System
SymbolicName=APPERR2_4360
Language=English
Type your password: %0
.
Language=Polish
Wpisz swoje hasło: %0
.
Language=Romanian
Type your password: %0
.
Language=Russian
Type your password: %0
.
Language=Spanish
Type your password: %0
.
Language=Turkish
Type your password: %0
.
Language=Chinese
请键入您的密码：%0
.
Language=Taiwanese
請輸入您的密碼：%0
.

MessageId=4361
Severity=Success
Facility=System
SymbolicName=APPERR2_4361
Language=English
Retype the password to confirm: %0
.
Language=Polish
Wpisz hasło ponownie w celu potwierdzenia: %0
.
Language=Romanian
Retype the password to confirm: %0
.
Language=Russian
Retype the password to confirm: %0
.
Language=Spanish
Retype the password to confirm: %0
.
Language=Turkish
Retype the password to confirm: %0
.
Language=Chinese
请再次键入密码以确认：%0
.
Language=Taiwanese
請重新輸入密碼以確認：%0
.

MessageId=4362
Severity=Success
Facility=System
SymbolicName=APPERR2_4362
Language=English
Type the user's old password: %0
.
Language=Polish
Wpisz stare hasło użytkownika: %0
.
Language=Romanian
Type the user's old password: %0
.
Language=Russian
Type the user's old password: %0
.
Language=Spanish
Type the user's old password: %0
.
Language=Turkish
Type the user's old password: %0
.
Language=Chinese
请键入用户的旧密码：%0
.
Language=Taiwanese
請輸入使用者的舊密碼：%0
.

MessageId=4363
Severity=Success
Facility=System
SymbolicName=APPERR2_4363
Language=English
Type the user's new password: %0
.
Language=Polish
Wpisz nowe hasło użytkownika: %0
.
Language=Romanian
Type the user's new password: %0
.
Language=Russian
Type the user's new password: %0
.
Language=Spanish
Type the user's new password: %0
.
Language=Turkish
Type the user's new password: %0
.
Language=Chinese
请键入用户的新密码：%0
.
Language=Taiwanese
請輸入使用者的新密碼：%0
.

MessageId=4364
Severity=Success
Facility=System
SymbolicName=APPERR2_4364
Language=English
Type your new password: %0
.
Language=Polish
Wpisz nowe hasło: %0
.
Language=Romanian
Type your new password: %0
.
Language=Russian
Type your new password: %0
.
Language=Spanish
Type your new password: %0
.
Language=Turkish
Type your new password: %0
.
Language=Chinese
请键入您的新密码：%0
.
Language=Taiwanese
請輸入您的新密碼：%0
.

MessageId=4365
Severity=Success
Facility=System
SymbolicName=APPERR2_4365
Language=English
Type the Replicator service password: %0
.
Language=Polish
Wpisz hasło usługi Replikator: %0
.
Language=Romanian
Type the Replicator service password: %0
.
Language=Russian
Type the Replicator service password: %0
.
Language=Spanish
Type the Replicator service password: %0
.
Language=Turkish
Type the Replicator service password: %0
.
Language=Chinese
请键入 Replicator 服务密码：%0
.
Language=Taiwanese
請輸入 Replicator 服務密碼：%0
.

MessageId=4366
Severity=Success
Facility=System
SymbolicName=APPERR2_4366
Language=English
Type your user name, or press ENTER if it is %1: %0
.
Language=Polish
Wpisz swoją nazwę użytkownika, albo naciśnij klawisz ENTER, jeśli jest to %1: %0
.
Language=Romanian
Type your user name, or press ENTER if it is %1: %0
.
Language=Russian
Type your user name, or press ENTER if it is %1: %0
.
Language=Spanish
Type your user name, or press ENTER if it is %1: %0
.
Language=Turkish
Type your user name, or press ENTER if it is %1: %0
.
Language=Chinese
请键入您的用户名，如果是 %1，请按 ENTER：%0
.
Language=Taiwanese
請輸入您的使用者名稱，如果是 %1，請按 ENTER：%0
.

MessageId=4367
Severity=Success
Facility=System
SymbolicName=APPERR2_4367
Language=English
Type the domain or server where you want to change a password, or
press ENTER if it is for domain %1: %0
.
Language=Polish
Wpisz nazwę domeny lub serwera, na którym chcesz zmienić hasło, albo\n
naciśnij klawisz ENTER, jeśli jest to hasło dla domeny %1: %0.
.
Language=Romanian
Type the domain or server where you want to change a password, or
press ENTER if it is for domain %1: %0
.
Language=Russian
Type the domain or server where you want to change a password, or
press ENTER if it is for domain %1: %0
.
Language=Spanish
Type the domain or server where you want to change a password, or
press ENTER if it is for domain %1: %0
.
Language=Turkish
Type the domain or server where you want to change a password, or
press ENTER if it is for domain %1: %0
.
Language=Chinese
请键入要更改密码的域或服务器，\
\
如果要更改域 %1 的密码，请按 ENTER：%0.
.
Language=Taiwanese
請輸入您要變更密碼的網域或伺服器，\
\
如果是網域 %1，請按 ENTER：%0.
.

MessageId=4368
Severity=Success
Facility=System
SymbolicName=APPERR2_4368
Language=English
Type your user name: %0
.
Language=Polish
Wpisz swoją nazwę użytkownika: %0
.
Language=Romanian
Type your user name: %0
.
Language=Russian
Type your user name: %0
.
Language=Spanish
Type your user name: %0
.
Language=Turkish
Type your user name: %0
.
Language=Chinese
请键入您的用户名：%0
.
Language=Taiwanese
請輸入您的使用者名稱：%0
.

MessageId=4369
Severity=Success
Facility=System
SymbolicName=APPERR2_4369
Language=English
Network statistics for \\%1
.
Language=Polish
Statystyki sieciowe dla \\%1
.
Language=Romanian
Network statistics for \\%1
.
Language=Russian
Network statistics for \\%1
.
Language=Spanish
Network statistics for \\%1
.
Language=Turkish
Network statistics for \\%1
.
Language=Chinese
\\\\%1 的网络统计信息
.
Language=Taiwanese
\\\\%1 的網路統計資訊
.

MessageId=4370
Severity=Success
Facility=System
SymbolicName=APPERR2_4370
Language=English
Printing options for %1
.
Language=Polish
Opcje drukowania dla %1
.
Language=Romanian
Printing options for %1
.
Language=Russian
Printing options for %1
.
Language=Spanish
Printing options for %1
.
Language=Turkish
Printing options for %1
.
Language=Chinese
%1 的打印选项
.
Language=Taiwanese
%1 的列印選項
.

MessageId=4371
Severity=Success
Facility=System
SymbolicName=APPERR2_4371
Language=English
Communication-device queues accessing %1
.
Language=Polish
Kolejki urządzeń komunikacyjnych korzystające z %1
.
Language=Romanian
Communication-device queues accessing %1
.
Language=Russian
Communication-device queues accessing %1
.
Language=Spanish
Communication-device queues accessing %1
.
Language=Turkish
Communication-device queues accessing %1
.
Language=Chinese
正在访问 %1 的通信设备队列
.
Language=Taiwanese
正在存取 %1 的通訊裝置佇列
.

MessageId=4372
Severity=Success
Facility=System
SymbolicName=APPERR2_4372
Language=English
Print job detail
.
Language=Polish
Szczegóły zadania drukowania
.
Language=Romanian
Print job detail
.
Language=Russian
Print job detail
.
Language=Spanish
Print job detail
.
Language=Turkish
Print job detail
.
Language=Chinese
打印作业详细信息
.
Language=Taiwanese
列印工作詳細資料
.

MessageId=4373
Severity=Success
Facility=System
SymbolicName=APPERR2_4373
Language=English
Communication-device queues at \\%1
.
Language=Polish
Kolejki urządzeń komunikacyjnych na \\%1
.
Language=Romanian
Communication-device queues at \\%1
.
Language=Russian
Communication-device queues at \\%1
.
Language=Spanish
Communication-device queues at \\%1
.
Language=Turkish
Communication-device queues at \\%1
.
Language=Chinese
\\\\%1 上的通信设备队列
.
Language=Taiwanese
\\\\%1 上的通訊裝置佇列
.

MessageId=4374
Severity=Success
Facility=System
SymbolicName=APPERR2_4374
Language=English
Printers at %1
.
Language=Polish
Drukarki na %1
.
Language=Romanian
Printers at %1
.
Language=Russian
Printers at %1
.
Language=Spanish
Printers at %1
.
Language=Turkish
Printers at %1
.
Language=Chinese
%1 上的打印机
.
Language=Taiwanese
%1 上的印表機
.

MessageId=4375
Severity=Success
Facility=System
SymbolicName=APPERR2_4375
Language=English
Printers accessing %1
.
Language=Polish
Drukarki korzystające z %1
.
Language=Romanian
Printers accessing %1
.
Language=Russian
Printers accessing %1
.
Language=Spanish
Printers accessing %1
.
Language=Turkish
Printers accessing %1
.
Language=Chinese
正在访问 %1 的打印机
.
Language=Taiwanese
正在存取 %1 的印表機
.

MessageId=4376
Severity=Success
Facility=System
SymbolicName=APPERR2_4376
Language=English
Print jobs at %1:
.
Language=Polish
Zadania drukowania na %1:
.
Language=Romanian
Print jobs at %1:
.
Language=Russian
Print jobs at %1:
.
Language=Spanish
Print jobs at %1:
.
Language=Turkish
Print jobs at %1:
.
Language=Chinese
%1 上的打印作业：
.
Language=Taiwanese
%1 上的列印工作：
.

MessageId=4377
Severity=Success
Facility=System
SymbolicName=APPERR2_4377
Language=English
Shared resources at %1
.
Language=Polish
Zasoby udostępnione na %1
.
Language=Romanian
Shared resources at %1
.
Language=Russian
Shared resources at %1
.
Language=Spanish
Shared resources at %1
.
Language=Turkish
Shared resources at %1
.
Language=Chinese
%1 上的共享资源
.
Language=Taiwanese
%1 上的共用資源
.

MessageId=4378
Severity=Success
Facility=System
SymbolicName=APPERR2_4378
Language=English
The following running services can be controlled:
.
Language=Polish
Można sterować następującymi uruchomionymi obecnie usługami:
.
Language=Romanian
Controlabile sunt următoarele servicii curente:
.
Language=Russian
Можно управлять следующими выполняющимися службами:
.
Language=Spanish
The following running services can be controlled:
.
Language=Turkish
The following running services can be controlled:
.
Language=Chinese
可以控制以下正在运行的服务：
.
Language=Taiwanese
可以控制下列執行中的服務：
.

MessageId=4379
Severity=Success
Facility=System
SymbolicName=APPERR2_4379
Language=English
Statistics are available for the following running services:
.
Language=Polish
Dostępne są statystyki dla następujących uruchomionych obecnie usług:
.
Language=Romanian
Statistici disponibile pentru următoarele servicii:
.
Language=Russian
Статистика доступна для следующих выполняющихся служб:
.
Language=Spanish
Statistics are available for the following running services:
.
Language=Turkish
Statistics are available for the following running services:
.
Language=Chinese
以下正在运行的服务有统计信息：
.
Language=Taiwanese
下列執行中的服務有統計資訊：
.

MessageId=4380
Severity=Success
Facility=System
SymbolicName=APPERR2_4380
Language=English
User accounts for \\%1
.
Language=Polish
Konta użytkowników dla \\%1
.
Language=Romanian
User accounts for \\%1
.
Language=Russian
User accounts for \\%1
.
Language=Spanish
User accounts for \\%1
.
Language=Turkish
User accounts for \\%1
.
Language=Chinese
\\\\%1 的用户帐户
.
Language=Taiwanese
\\\\%1 的使用者帳戶
.

MessageId=4381
Severity=Success
Facility=System
SymbolicName=APPERR2_4381
Language=English
The syntax of this command is:
.
Language=Polish
Składnia tego polecenia jest następująca:
.
Language=Romanian
Sintaxa acestei comenzi:
.
Language=Russian
Синтаксис данной команды:
.
Language=Spanish
The syntax of this command is:
.
Language=Turkish
The syntax of this command is:
.
Language=Chinese
此命令的语法是：
.
Language=Taiwanese
這個命令的語法是：
.

MessageId=4382
Severity=Success
Facility=System
SymbolicName=APPERR2_4382
Language=English
The options of this command are:
.
Language=Polish
Opcje dla tego polecenia:
.
Language=Romanian
The options of this command are:
.
Language=Russian
The options of this command are:
.
Language=Spanish
The options of this command are:
.
Language=Turkish
The options of this command are:
.
Language=Chinese
此命令的选项是：
.
Language=Taiwanese
這個命令的選項是：
.

MessageId=4383
Severity=Success
Facility=System
SymbolicName=APPERR2_4383
Language=English
Please enter the name of the Primary Domain Controller: %0
.
Language=Polish
Wpisz nazwę podstawowego kontrolera domeny: %0
.
Language=Romanian
Please enter the name of the Primary Domain Controller: %0
.
Language=Russian
Please enter the name of the Primary Domain Controller: %0
.
Language=Spanish
Please enter the name of the Primary Domain Controller: %0
.
Language=Turkish
Please enter the name of the Primary Domain Controller: %0
.
Language=Chinese
请键入主域控制器的名称：%0
.
Language=Taiwanese
請輸入主網域控制站的名稱：%0
.

MessageId=4384
Severity=Success
Facility=System
SymbolicName=APPERR2_4384
Language=English
The string you have entered is too long. The maximum
is %1, please reenter. %0
.
Language=Polish
Wpisany ciąg jest za długi. Maksymalna długość\n
to %1, wpisz ciąg jeszcze raz. %0
.
Language=Romanian
The string you have entered is too long. The maximum
is %1, please reenter. %0
.
Language=Russian
The string you have entered is too long. The maximum
is %1, please reenter. %0
.
Language=Spanish
The string you have entered is too long. The maximum
is %1, please reenter. %0
.
Language=Turkish
The string you have entered is too long. The maximum
is %1, please reenter. %0
.
Language=Chinese
您键入的字符串太长。最大长度\
\
为 %1，请重新键入。%0
.
Language=Taiwanese
您輸入的字串太長。最大長度\
\
為 %1，請重新輸入。%0
.

MessageId=4385
Severity=Success
Facility=System
SymbolicName=APPERR2_4385
Language=English
Sunday%0
.
Language=Polish
Niedziela%0
.
Language=Romanian
Sunday%0
.
Language=Russian
Sunday%0
.
Language=Spanish
Sunday%0
.
Language=Turkish
Sunday%0
.
Language=Chinese
星期日%0
.
Language=Taiwanese
星期日%0
.

MessageId=4386
Severity=Success
Facility=System
SymbolicName=APPERR2_4386
Language=English
Monday%0
.
Language=Polish
Poniedzialek%0
.
Language=Romanian
Monday%0
.
Language=Russian
Monday%0
.
Language=Spanish
Monday%0
.
Language=Turkish
Monday%0
.
Language=Chinese
星期一%0
.
Language=Taiwanese
星期一%0
.

MessageId=4387
Severity=Success
Facility=System
SymbolicName=APPERR2_4387
Language=English
Tuesday%0
.
Language=Polish
Wtorek%0
.
Language=Romanian
Tuesday%0
.
Language=Russian
Tuesday%0
.
Language=Spanish
Tuesday%0
.
Language=Turkish
Tuesday%0
.
Language=Chinese
星期二%0
.
Language=Taiwanese
星期二%0
.

MessageId=4388
Severity=Success
Facility=System
SymbolicName=APPERR2_4388
Language=English
Wednesday%0
.
Language=Polish
Sroda%0
.
Language=Romanian
Wednesday%0
.
Language=Russian
Wednesday%0
.
Language=Spanish
Wednesday%0
.
Language=Turkish
Wednesday%0
.
Language=Chinese
星期三%0
.
Language=Taiwanese
星期三%0
.

MessageId=4389
Severity=Success
Facility=System
SymbolicName=APPERR2_4389
Language=English
Thursday%0
.
Language=Polish
Czwartek%0
.
Language=Romanian
Thursday%0
.
Language=Russian
Thursday%0
.
Language=Spanish
Thursday%0
.
Language=Turkish
Thursday%0
.
Language=Chinese
星期四%0
.
Language=Taiwanese
星期四%0
.

MessageId=4390
Severity=Success
Facility=System
SymbolicName=APPERR2_4390
Language=English
Friday%0
.
Language=Polish
Piatek%0
.
Language=Romanian
Friday%0
.
Language=Russian
Friday%0
.
Language=Spanish
Friday%0
.
Language=Turkish
Friday%0
.
Language=Chinese
星期五%0
.
Language=Taiwanese
星期五%0
.

MessageId=4391
Severity=Success
Facility=System
SymbolicName=APPERR2_4391
Language=English
Saturday%0
.
Language=Polish
Sobota%0
.
Language=Romanian
Saturday%0
.
Language=Russian
Saturday%0
.
Language=Spanish
Saturday%0
.
Language=Turkish
Saturday%0
.
Language=Chinese
星期六%0
.
Language=Taiwanese
星期六%0
.

MessageId=4392
Severity=Success
Facility=System
SymbolicName=APPERR2_4392
Language=English
Su%0
.
Language=Polish
N%0
.
Language=Romanian
Su%0
.
Language=Russian
Su%0
.
Language=Spanish
Su%0
.
Language=Turkish
Su%0
.
Language=Chinese
Su%0
.
Language=Taiwanese
Su%0
.

MessageId=4393
Severity=Success
Facility=System
SymbolicName=APPERR2_4393
Language=English
M%0
.
Language=Polish
Pn%0
.
Language=Romanian
M%0
.
Language=Russian
M%0
.
Language=Spanish
M%0
.
Language=Turkish
M%0
.
Language=Chinese
M%0
.
Language=Taiwanese
M%0
.

MessageId=4394
Severity=Success
Facility=System
SymbolicName=APPERR2_4394
Language=English
T%0
.
Language=Polish
Wt%0
.
Language=Romanian
T%0
.
Language=Russian
T%0
.
Language=Spanish
T%0
.
Language=Turkish
T%0
.
Language=Chinese
T%0
.
Language=Taiwanese
T%0
.

MessageId=4395
Severity=Success
Facility=System
SymbolicName=APPERR2_4395
Language=English
W%0
.
Language=Polish
Sr%0
.
Language=Romanian
W%0
.
Language=Russian
W%0
.
Language=Spanish
W%0
.
Language=Turkish
W%0
.
Language=Chinese
W%0
.
Language=Taiwanese
W%0
.

MessageId=4396
Severity=Success
Facility=System
SymbolicName=APPERR2_4396
Language=English
Th%0
.
Language=Polish
Cz%0
.
Language=Romanian
Th%0
.
Language=Russian
Th%0
.
Language=Spanish
Th%0
.
Language=Turkish
Th%0
.
Language=Chinese
Th%0
.
Language=Taiwanese
Th%0
.

MessageId=4397
Severity=Success
Facility=System
SymbolicName=APPERR2_4397
Language=English
F%0
.
Language=Polish
Pt%0
.
Language=Romanian
F%0
.
Language=Russian
F%0
.
Language=Spanish
F%0
.
Language=Turkish
F%0
.
Language=Chinese
F%0
.
Language=Taiwanese
F%0
.

MessageId=4398
Severity=Success
Facility=System
SymbolicName=APPERR2_4398
Language=English
S%0
.
Language=Polish
So%0
.
Language=Romanian
S%0
.
Language=Russian
S%0
.
Language=Spanish
S%0
.
Language=Turkish
S%0
.
Language=Chinese
S%0
.
Language=Taiwanese
S%0
.

MessageId=4399
Severity=Success
Facility=System
SymbolicName=APPERR2_4399
Language=English
Sa%0
.
Language=Polish
Sa%0
.
Language=Romanian
Sa%0
.
Language=Russian
Sa%0
.
Language=Spanish
Sa%0
.
Language=Turkish
Sa%0
.
Language=Chinese
Sa%0
.
Language=Taiwanese
Sa%0
.

MessageId=4400
Severity=Success
Facility=System
SymbolicName=APPERR2_4400
Language=English
Group Accounts for \\%1
.
Language=Polish
Konta grupowe dla \\%1
.
Language=Romanian
Conturile de grup pentru \\%1
.
Language=Russian
Учетные записи групп для \\%1
.
Language=Spanish
Group Accounts for \\%1
.
Language=Turkish
Group Accounts for \\%1
.
Language=Chinese
\\\\%1 的组帐户
.
Language=Taiwanese
\\\\%1 的群組帳戶
.

MessageId=4401
Severity=Success
Facility=System
SymbolicName=APPERR2_4401
Language=English
Group name%0
.
Language=Polish
Nazwa grupy%0
.
Language=Romanian
Nume de grup%0
.
Language=Russian
Имя группы%0
.
Language=Spanish
Group name%0
.
Language=Turkish
Group name%0
.
Language=Chinese
组名%0
.
Language=Taiwanese
群組名稱%0
.

MessageId=4402
Severity=Success
Facility=System
SymbolicName=APPERR2_4402
Language=English
Comment%0
.
Language=Polish
Komentarz%0
.
Language=Romanian
Comentariu%0
.
Language=Russian
Комментарий%0
.
Language=Spanish
Comentario%0
.
Language=Turkish
Açıklama%0
.
Language=Chinese
注释%0
.
Language=Taiwanese
評論%0
.

MessageId=4403
Severity=Success
Facility=System
SymbolicName=APPERR2_4403
Language=English
Members
.
Language=Polish
Członkowie
.
Language=Romanian
Membri
.
Language=Russian
Члены
.
Language=Spanish
Miembros
.
Language=Turkish
Üyeler
.
Language=Chinese
成员
.
Language=Taiwanese
成員
.

MessageId=4405
Severity=Success
Facility=System
SymbolicName=APPERR2_4405
Language=English
Aliases for \\%1
.
Language=Polish
Aliasy dla \\%1
.
Language=Romanian
Alias pentru \\%1
.
Language=Russian
Псевдонимы для \\%1
.
Language=Spanish
Alias de \\%1
.
Language=Turkish
\\%1 için başka adlar
.
Language=Chinese
\\%1 的别名
.
Language=Taiwanese
別名 \\%1
.

MessageId=4406
Severity=Success
Facility=System
SymbolicName=APPERR2_4406
Language=English
Alias name%0
.
Language=Polish
Nazwa aliasu%0
.
Language=Romanian
Nume alias%0
.
Language=Russian
Имя псевдонима%0
.
Language=Spanish
Nombre del alias%0
.
Language=Turkish
Başka ad%0
.
Language=Chinese
别名名称%0
.
Language=Taiwanese
別名名稱%0
.

MessageId=4407
Severity=Success
Facility=System
SymbolicName=APPERR2_4407
Language=English
Comment%0
.
Language=Polish
Komentarz%0
.
Language=Romanian
Comentariu%0
.
Language=Russian
Комментарий%0
.
Language=Spanish
Comentario%0
.
Language=Turkish
Açıklama%0
.
Language=Chinese
注释%0
.
Language=Taiwanese
評論%0
.

MessageId=4408
Severity=Success
Facility=System
SymbolicName=APPERR2_4408
Language=English
Members
.
Language=Polish
Członkowie
.
Language=Romanian
Membri
.
Language=Russian
Члены
.
Language=Spanish
Miembros
.
Language=Turkish
Üyeler
.
Language=Chinese
成员
.
Language=Taiwanese
成員
.

MessageId=4410
Severity=Success
Facility=System
SymbolicName=APPERR2_4410
Language=English
User Accounts for \\%1
.
Language=Polish
Konta użytkowników dla \\%1
.
Language=Romanian
Conturi de utilizator pentru \\%1
.
Language=Russian
Учетные записи пользователей для \\%1
.
Language=Spanish
Cuentas de usuario en \\%1
.
Language=Turkish
\\%1 için kullanıcı hesapları
.
Language=Chinese
\\%1 的用户帐户
.
Language=Taiwanese
使用者帳戶 \\%1
.

MessageId=4411
Severity=Success
Facility=System
SymbolicName=APPERR2_4411
Language=English
User name%0
.
Language=Polish
Nazwa użytkownika%0
.
Language=Romanian
Nume utilizator%0
.
Language=Russian
Имя пользователя%0
.
Language=Spanish
Nombre de usuario%0
.
Language=Turkish
Kullanıcı adı%0
.
Language=Chinese
用户名%0
.
Language=Taiwanese
使用者名稱%0
.

MessageId=4412
Severity=Success
Facility=System
SymbolicName=APPERR2_4412
Language=English
Full Name%0
.
Language=Polish
Pełna nazwa%0
.
Language=Romanian
Nume complet%0
.
Language=Russian
Полное имя%0
.
Language=Spanish
Nombre completo%0
.
Language=Turkish
Tüm ad%0
.
Language=Chinese
全名%0
.
Language=Taiwanese
全名%0
.

MessageId=4413
Severity=Success
Facility=System
SymbolicName=APPERR2_4413
Language=English
Comment%0
.
Language=Polish
Komentarz%0
.
Language=Romanian
Comentariu%0
.
Language=Russian
Комментарий%0
.
Language=Spanish
Comentario%0
.
Language=Turkish
Açıklama%0
.
Language=Chinese
注释%0
.
Language=Taiwanese
評論%0
.

MessageId=4414
Severity=Success
Facility=System
SymbolicName=APPERR2_4414
Language=English
User's comment%0
.
Language=Polish
Komentarz użytkownika%0
.
Language=Romanian
Comentariu de utilizator%0
.
Language=Russian
Комментарий пользователя%0
.
Language=Spanish
Comentario de usuario%0
.
Language=Turkish
Kullanıcı açıklaması%0
.
Language=Chinese
用户注释%0
.
Language=Taiwanese
使用者註釋%0
.

MessageId=4415
Severity=Success
Facility=System
SymbolicName=APPERR2_4415
Language=English
Parameters%0
.
Language=Polish
Parametry%0
.
Language=Romanian
Parameters%0
.
Language=Russian
Parameters%0
.
Language=Spanish
Parameters%0
.
Language=Turkish
Parameters%0
.
Language=Chinese
参数%0
.
Language=Taiwanese
參數%0
.

MessageId=4416
Severity=Success
Facility=System
SymbolicName=APPERR2_4416
Language=English
Country/region code%0
.
Language=Polish
Kod kraju%0
.
Language=Romanian
Cod de țară%0
.
Language=Russian
Код страны%0
.
Language=Spanish
Código de país%0
.
Language=Turkish
Ülke kodu%0
.
Language=Chinese
国家/地区代码%0
.
Language=Taiwanese
國家/地區程式碼%0
.

MessageId=4417
Severity=Success
Facility=System
SymbolicName=APPERR2_4417
Language=English
Privilege level%0
.
Language=Polish
Poziom uprzywilejowania%0
.
Language=Romanian
Privilege level%0
.
Language=Russian
Privilege level%0
.
Language=Spanish
Privilege level%0
.
Language=Turkish
Privilege level%0
.
Language=Chinese
特权级别%0
.
Language=Taiwanese
權限層級%0
.

MessageId=4418
Severity=Success
Facility=System
SymbolicName=APPERR2_4418
Language=English
Operator privileges%0
.
Language=Polish
Przywileje operatora%0
.
Language=Romanian
Operator privileges%0
.
Language=Russian
Operator privileges%0
.
Language=Spanish
Operator privileges%0
.
Language=Turkish
Operator privileges%0
.
Language=Chinese
操作员特权%0
.
Language=Taiwanese
操作員權限%0
.

MessageId=4419
Severity=Success
Facility=System
SymbolicName=APPERR2_4419
Language=English
Account active%0
.
Language=Polish
Konto jest aktywne%0
.
Language=Romanian
Cont activ%0
.
Language=Russian
Учетная запись активна%0
.
Language=Spanish
Cuenta activa%0
.
Language=Turkish
Hesap etkin%0
.
Language=Chinese
帐户活动%0
.
Language=Taiwanese
帳戶活動%0
.

MessageId=4420
Severity=Success
Facility=System
SymbolicName=APPERR2_4420
Language=English
Account expires%0
.
Language=Polish
Wygasanie konta%0
.
Language=Romanian
Cont expiră%0
.
Language=Russian
Учетная запись просрочена%0
.
Language=Spanish
Fecha de expiración%0
.
Language=Turkish
Hesap süresi bitimi%0
.
Language=Chinese
帐户过期%0
.
Language=Taiwanese
帳戶過期%0
.

MessageId=4421
Severity=Success
Facility=System
SymbolicName=APPERR2_4421
Language=English
Password last set%0
.
Language=Polish
Hasło ostatnio ustawiano%0
.
Language=Romanian
Parolă recent instituită%0
.
Language=Russian
Последний пароль задан%0
.
Language=Spanish
La contraseña se cambió por última vez%0
.
Language=Turkish
Şifre son ayarlama%0
.
Language=Chinese
上次设置的密码%0
.
Language=Taiwanese
上次設定的密碼%0
.

MessageId=4422
Severity=Success
Facility=System
SymbolicName=APPERR2_4422
Language=English
Password expires%0
.
Language=Polish
Ważność hasła wygasa%0
.
Language=Romanian
Parolă expiră%0
.
Language=Russian
Действие пароля завершается%0
.
Language=Spanish
La contraseña expira%0
.
Language=Turkish
Şifre süresi bitimi%0
.
Language=Chinese
密码过期%0
.
Language=Taiwanese
密碼過期%0
.

MessageId=4423
Severity=Success
Facility=System
SymbolicName=APPERR2_4423
Language=English
Password changeable%0
.
Language=Polish
Hasło może być zmieniane%0
.
Language=Romanian
Parolă modificabilă%0
.
Language=Russian
Пароль допускает изменение%0
.
Language=Spanish
La contraseña se puede cambiar%0
.
Language=Turkish
Şifre değiştirilebilir%0
.
Language=Chinese
密码可更改%0
.
Language=Taiwanese
密碼多變%0
.

MessageId=4424
Severity=Success
Facility=System
SymbolicName=APPERR2_4424
Language=English
Workstations allowed%0
.
Language=Polish
Dozwolone stacje robocze%0
.
Language=Romanian
Stații de lucru permise%0
.
Language=Russian
Разрешенные рабочие станции%0
.
Language=Spanish
Se permiten estaciones de trabajo%0
.
Language=Turkish
İzin verilen iş istsyonları%0
.
Language=Chinese
允许的工作站%0
.
Language=Taiwanese
允許的工作站%0
.

MessageId=4425
Severity=Success
Facility=System
SymbolicName=APPERR2_4425
Language=English
Maximum disk space%0
.
Language=Polish
Maksymalny rozmiar miejsca na dysku%0
.
Language=Romanian
Maximum disk space%0
.
Language=Russian
Maximum disk space%0
.
Language=Spanish
Maximum disk space%0
.
Language=Turkish
Maximum disk space%0
.
Language=Chinese
最大磁盘空间%0
.
Language=Taiwanese
最大磁碟空間%0
.

MessageId=4426
Severity=Success
Facility=System
SymbolicName=APPERR2_4426
Language=English
Unlimited%0
.
Language=Polish
Bez ograniczeń%0
.
Language=Romanian
Unlimited%0
.
Language=Russian
Unlimited%0
.
Language=Spanish
Unlimited%0
.
Language=Turkish
Unlimited%0
.
Language=Chinese
无限制%0
.
Language=Taiwanese
無限制%0
.

MessageId=4427
Severity=Success
Facility=System
SymbolicName=APPERR2_4427
Language=English
Local Group Memberships%0
.
Language=Polish
Członkostwa grup lokalnych%0
.
Language=Romanian
Apartenență grup local%0
.
Language=Russian
Членство в локальных группах%0
.
Language=Spanish
Miembro de los grupos locales%0
.
Language=Turkish
Yerli takım üyelikleri%0
.
Language=Chinese
本地组成员身份%0
.
Language=Taiwanese
本地組成員身份%0
.

MessageId=4428
Severity=Success
Facility=System
SymbolicName=APPERR2_4428
Language=English
Domain controller%0
.
Language=Polish
Kontroler domeny%0
.
Language=Romanian
Domain controller%0
.
Language=Russian
Domain controller%0
.
Language=Spanish
Domain controller%0
.
Language=Turkish
Domain controller%0
.
Language=Chinese
域控制器%0
.
Language=Taiwanese
網域控制站%0
.

MessageId=4429
Severity=Success
Facility=System
SymbolicName=APPERR2_4429
Language=English
Logon script%0
.
Language=Polish
Skrypt logowania%0
.
Language=Romanian
Script de autentificare%0
.
Language=Russian
Сценарий входа%0
.
Language=Spanish
Script de inicio%0
.
Language=Turkish
Oturum açma betiği%0
.
Language=Chinese
登录脚本%0
.
Language=Taiwanese
登入指令碼%0
.

MessageId=4430
Severity=Success
Facility=System
SymbolicName=APPERR2_4430
Language=English
Last logon%0
.
Language=Polish
Ostatnie logowanie%0
.
Language=Romanian
Ultimă autentificare%0
.
Language=Russian
Последний вход%0
.
Language=Spanish
Último inicio de sesión%0
.
Language=Turkish
Son oturum açma%0
.
Language=Chinese
最后一次登录%0
.
Language=Taiwanese
最後一次登入%0
.

MessageId=4431
Severity=Success
Facility=System
SymbolicName=APPERR2_4431
Language=English
Global Group memberships%0
.
Language=Polish
Członkostwa grup globalnych%0
.
Language=Romanian
Apartenență grup global%0
.
Language=Russian
Членство в глобальных группах%0
.
Language=Spanish
Miembro de los grupos globales%0
.
Language=Turkish
Genel takım üyelikleri%0
.
Language=Chinese
全局组成员身份%0
.
Language=Taiwanese
全局組成員身份%0
.

MessageId=4432
Severity=Success
Facility=System
SymbolicName=APPERR2_4432
Language=English
Logon hours allowed%0
.
Language=Polish
Dozwolone godziny logowania%0
.
Language=Romanian
Ore de autentificare permise%0
.
Language=Russian
Разрешенные часы входа%0
.
Language=Spanish
Horas de inicio permitidas%0
.
Language=Turkish
İzin verilen oturum açma saatleri%0
.
Language=Chinese
允许的登录的时常 (以小时为单位)%0
.
Language=Taiwanese
幾個小時允許的登入%0
.

MessageId=4433
Severity=Success
Facility=System
SymbolicName=APPERR2_4433
Language=English
All%0
.
Language=Polish
Wszystko%0
.
Language=Romanian
All%0
.
Language=Russian
All%0
.
Language=Spanish
All%0
.
Language=Turkish
All%0
.
Language=Chinese
全部%0
.
Language=Taiwanese
全部%0
.

MessageId=4434
Severity=Success
Facility=System
SymbolicName=APPERR2_4434
Language=English
None%0
.
Language=Polish
Brak%0
.
Language=Romanian
None%0
.
Language=Russian
None%0
.
Language=Spanish
None%0
.
Language=Turkish
None%0
.
Language=Chinese
无%0
.
Language=Taiwanese
無%0
.

MessageId=4435
Severity=Success
Facility=System
SymbolicName=APPERR2_4435
Language=English
Daily %1 - %2%0
.
Language=Polish
Codziennie %1 - %2%0
.
Language=Romanian
Daily %1 - %2%0
.
Language=Russian
Daily %1 - %2%0
.
Language=Spanish
Daily %1 - %2%0
.
Language=Turkish
Daily %1 - %2%0
.
Language=Chinese
每日 %1 - %2%0
.
Language=Taiwanese
每日 %1 - %2%0
.

MessageId=4436
Severity=Success
Facility=System
SymbolicName=APPERR2_4436
Language=English
Home directory%0
.
Language=Polish
Katalog macierzysty%0
.
Language=Romanian
Director personal%0
.
Language=Russian
Основной каталог%0
.
Language=Spanish
Carpeta raíz%0
.
Language=Turkish
Ev dizini%0
.
Language=Chinese
主目录%0
.
Language=Taiwanese
主目錄%0
.

MessageId=4437
Severity=Success
Facility=System
SymbolicName=APPERR2_4437
Language=English
Password required%0
.
Language=Polish
Wymagane jest hasło%0
.
Language=Romanian
Parolă necesară%0
.
Language=Russian
Требуется пароль%0
.
Language=Spanish
Se necesita contraseña%0
.
Language=Turkish
Şifre gerekli%0
.
Language=Chinese
需要密码%0
.
Language=Taiwanese
需要密碼%0
.

MessageId=4438
Severity=Success
Facility=System
SymbolicName=APPERR2_4438
Language=English
User may change password%0
.
Language=Polish
Użytkownik może zmieniać hasło%0
.
Language=Romanian
Utilizatorul poate schimba parola%0
.
Language=Russian
Пользователь может изменить пароль%0
.
Language=Spanish
El usuario puede cambiar la contraseña%0
.
Language=Turkish
Kullanıcı şifre değiştirebilir%0
.
Language=Chinese
用户可以更改密码%0
.
Language=Taiwanese
使用者可以更改密碼%0
.

MessageId=4439
Severity=Success
Facility=System
SymbolicName=APPERR2_4439
Language=English
User profile%0
.
Language=Polish
Profil użytkownika%0
.
Language=Romanian
Profil de utilizator%0
.
Language=Russian
Конфигурация пользователя%0
.
Language=Spanish
Perfil de usuario%0
.
Language=Turkish
Kullanıcı profili%0
.
Language=Chinese
用户配置文件%0
.
Language=Taiwanese
使用者配置檔案%0
.

MessageId=4440
Severity=Success
Facility=System
SymbolicName=APPERR2_4440
Language=English
Locked%0
.
Language=Polish
Zablokowane%0
.
Language=Romanian
Blocat%0
.
Language=Russian
Заблокировано%0
.
Language=Spanish
Bloqueado%0
.
Language=Turkish
Kilitli%0
.
Language=Chinese
锁定%0
.
Language=Taiwanese
鎖定%0
.

MessageId=4450
Severity=Success
Facility=System
SymbolicName=APPERR2_4450
Language=English
Computer name%0
.
Language=Polish
Nazwa komputera%0
.
Language=Romanian
Nume de calculator%0
.
Language=Russian
Имя компьютера%0
.
Language=Spanish
Computer name%0
.
Language=Turkish
Computer name%0
.
Language=Chinese
计算机名%0
.
Language=Taiwanese
電腦名稱%0
.

MessageId=4451
Severity=Success
Facility=System
SymbolicName=APPERR2_4451
Language=English
User name%0
.
Language=Polish
Nazwa użytkownika%0
.
Language=Romanian
Nume de utilizator%0
.
Language=Russian
Имя пользователя%0
.
Language=Spanish
User name%0
.
Language=Turkish
User name%0
.
Language=Chinese
用户名%0
.
Language=Taiwanese
使用者名稱%0
.

MessageId=4452
Severity=Success
Facility=System
SymbolicName=APPERR2_4452
Language=English
Software version%0
.
Language=Polish
Wersja oprogramowania%0
.
Language=Romanian
Versiune de program%0
.
Language=Russian
Версия программы%0
.
Language=Spanish
Software version%0
.
Language=Turkish
Software version%0
.
Language=Chinese
软件版本%0
.
Language=Taiwanese
軟體版本%0
.

MessageId=4453
Severity=Success
Facility=System
SymbolicName=APPERR2_4453
Language=English
Workstation active on%0
.
Language=Polish
Stacja robocza jest aktywna na%0
.
Language=Romanian
Stație de lucru activă pe%0
.
Language=Russian
Активная рабочая станция на%0
.
Language=Spanish
Workstation active on%0
.
Language=Turkish
Workstation active on%0
.
Language=Chinese
工作站活动于%0
.
Language=Taiwanese
工作站作用於%0
.

MessageId=4454
Severity=Success
Facility=System
SymbolicName=APPERR2_4454
Language=English
LiberNT root directory%0
.
Language=Polish
Katalog główny systemu LiberNT%0
.
Language=Romanian
LiberNT root directory%0
.
Language=Russian
LiberNT root directory%0
.
Language=Spanish
LiberNT root directory%0
.
Language=Turkish
LiberNT root directory%0
.
Language=Chinese
LiberNT 根目录%0
.
Language=Taiwanese
LiberNT 根目錄%0
.

MessageId=4455
Severity=Success
Facility=System
SymbolicName=APPERR2_4455
Language=English
Workstation domain%0
.
Language=Polish
Domena stacji roboczej%0
.
Language=Romanian
Domeniu de calculator%0
.
Language=Russian
Домен рабочей станции%0
.
Language=Spanish
Workstation domain%0
.
Language=Turkish
Workstation domain%0
.
Language=Chinese
工作站域%0
.
Language=Taiwanese
工作站網域%0
.

MessageId=4456
Severity=Success
Facility=System
SymbolicName=APPERR2_4456
Language=English
Logon domain%0
.
Language=Polish
Domena logowania%0
.
Language=Romanian
Domeniu de autentificare%0
.
Language=Russian
Домен входа%0
.
Language=Spanish
Logon domain%0
.
Language=Turkish
Logon domain%0
.
Language=Chinese
登录域%0
.
Language=Taiwanese
登入網域%0
.

MessageId=4457
Severity=Success
Facility=System
SymbolicName=APPERR2_4457
Language=English
Other domain(s)%0
.
Language=Polish
Inne domeny%0
.
Language=Romanian
Other domain(s)%0
.
Language=Russian
Other domain(s)%0
.
Language=Spanish
Other domain(s)%0
.
Language=Turkish
Other domain(s)%0
.
Language=Chinese
其他域%0
.
Language=Taiwanese
其他網域%0
.

MessageId=4458
Severity=Success
Facility=System
SymbolicName=APPERR2_4458
Language=English
COM Open Timeout (sec)%0
.
Language=Polish
Limit czasu otwierania portu COM (s)%0
.
Language=Romanian
COM Open Timeout (sec)%0
.
Language=Russian
COM Open Timeout (sec)%0
.
Language=Spanish
COM Open Timeout (sec)%0
.
Language=Turkish
COM Open Timeout (sec)%0
.
Language=Chinese
COM 打开超时（秒）%0
.
Language=Taiwanese
COM 開啟逾時（秒）%0
.

MessageId=4459
Severity=Success
Facility=System
SymbolicName=APPERR2_4459
Language=English
COM Send Count (byte)%0
.
Language=Polish
Liczba operacji wysyłania przez port COM (bajty)%0
.
Language=Romanian
COM Send Count (byte)%0
.
Language=Russian
COM Send Count (byte)%0
.
Language=Spanish
COM Send Count (byte)%0
.
Language=Turkish
COM Send Count (byte)%0
.
Language=Chinese
COM 发送计数（字节）%0
.
Language=Taiwanese
COM 傳送計數（位元組）%0
.

MessageId=4460
Severity=Success
Facility=System
SymbolicName=APPERR2_4460
Language=English
COM Send Timeout (msec)%0
.
Language=Polish
Limit czasu wysyłania przez port COM (ms)%0
.
Language=Romanian
COM Send Timeout (msec)%0
.
Language=Russian
COM Send Timeout (msec)%0
.
Language=Spanish
COM Send Timeout (msec)%0
.
Language=Turkish
COM Send Timeout (msec)%0
.
Language=Chinese
COM 发送超时（毫秒）%0
.
Language=Taiwanese
COM 傳送逾時（毫秒）%0
.

MessageId=4461
Severity=Success
Facility=System
SymbolicName=APPERR2_4461
Language=English
DOS session print time-out (sec)%0
.
Language=Polish
Limit czasu drukowania sesji DOS (s)%0
.
Language=Romanian
DOS session print time-out (sec)%0
.
Language=Russian
DOS session print time-out (sec)%0
.
Language=Spanish
DOS session print time-out (sec)%0
.
Language=Turkish
DOS session print time-out (sec)%0
.
Language=Chinese
DOS 会话打印超时（秒）%0
.
Language=Taiwanese
DOS 工作階段列印逾時（秒）%0
.

MessageId=4462
Severity=Success
Facility=System
SymbolicName=APPERR2_4462
Language=English
Maximum error log size (K)%0
.
Language=Polish
Maksymalny rozmiar dziennika błędów (KB)%0
.
Language=Romanian
Maximum error log size (K)%0
.
Language=Russian
Maximum error log size (K)%0
.
Language=Spanish
Maximum error log size (K)%0
.
Language=Turkish
Maximum error log size (K)%0
.
Language=Chinese
最大错误日志大小（K）%0
.
Language=Taiwanese
錯誤記錄大小上限（K）%0
.

MessageId=4463
Severity=Success
Facility=System
SymbolicName=APPERR2_4463
Language=English
Maximum cache memory (K)%0
.
Language=Polish
Maksymalny rozmiar pamięci buforującej (KB)%0
.
Language=Romanian
Maximum cache memory (K)%0
.
Language=Russian
Maximum cache memory (K)%0
.
Language=Spanish
Maximum cache memory (K)%0
.
Language=Turkish
Maximum cache memory (K)%0
.
Language=Chinese
最大缓存内存（K）%0
.
Language=Taiwanese
快取記憶體上限（K）%0
.

MessageId=4464
Severity=Success
Facility=System
SymbolicName=APPERR2_4464
Language=English
Number of network buffers%0
.
Language=Polish
Liczba buforów sieciowych%0
.
Language=Romanian
Number of network buffers%0
.
Language=Russian
Number of network buffers%0
.
Language=Spanish
Number of network buffers%0
.
Language=Turkish
Number of network buffers%0
.
Language=Chinese
网络缓冲区数%0
.
Language=Taiwanese
網路緩衝區數目%0
.

MessageId=4465
Severity=Success
Facility=System
SymbolicName=APPERR2_4465
Language=English
Number of character buffers%0
.
Language=Polish
Liczba buforów znakowych%0
.
Language=Romanian
Number of character buffers%0
.
Language=Russian
Number of character buffers%0
.
Language=Spanish
Number of character buffers%0
.
Language=Turkish
Number of character buffers%0
.
Language=Chinese
字符缓冲区数%0
.
Language=Taiwanese
字元緩衝區數目%0
.

MessageId=4466
Severity=Success
Facility=System
SymbolicName=APPERR2_4466
Language=English
Size of network buffers%0
.
Language=Polish
Rozmiar buforów sieciowych%0
.
Language=Romanian
Size of network buffers%0
.
Language=Russian
Size of network buffers%0
.
Language=Spanish
Size of network buffers%0
.
Language=Turkish
Size of network buffers%0
.
Language=Chinese
网络缓冲区大小%0
.
Language=Taiwanese
網路緩衝區大小%0
.

MessageId=4467
Severity=Success
Facility=System
SymbolicName=APPERR2_4467
Language=English
Size of character buffers%0
.
Language=Polish
Rozmiar buforów znakowych%0
.
Language=Romanian
Size of character buffers%0
.
Language=Russian
Size of character buffers%0
.
Language=Spanish
Size of character buffers%0
.
Language=Turkish
Size of character buffers%0
.
Language=Chinese
字符缓冲区大小%0
.
Language=Taiwanese
字元緩衝區大小%0
.

MessageId=4468
Severity=Success
Facility=System
SymbolicName=APPERR2_4468
Language=English
Full Computer name%0
.
Language=Polish
Pełna nazwa komputera%0
.
Language=Romanian
Nume complet de calculator%0
.
Language=Russian
Полное имя компьютера%0
.
Language=Spanish
Full Computer name%0
.
Language=Turkish
Full Computer name%0
.
Language=Chinese
完整计算机名%0
.
Language=Taiwanese
完整電腦名稱%0
.

MessageId=4469
Severity=Success
Facility=System
SymbolicName=APPERR2_4469
Language=English
Workstation Domain DNS Name%0
.
Language=Polish
Nazwa DNS domeny stacji roboczej%0
.
Language=Romanian
Workstation Domain DNS Name%0
.
Language=Russian
Workstation Domain DNS Name%0
.
Language=Spanish
Workstation Domain DNS Name%0
.
Language=Turkish
Workstation Domain DNS Name%0
.
Language=Chinese
工作站域 DNS 名称%0
.
Language=Taiwanese
工作站網域 DNS 名稱%0
.

MessageId=4470
Severity=Success
Facility=System
SymbolicName=APPERR2_4470
Language=English
LiberNT%0
.
Language=Polish
LiberNT%0
.
Language=Romanian
LiberNT%0
.
Language=Russian
LiberNT%0
.
Language=Spanish
LiberNT%0
.
Language=Turkish
LiberNT%0
.
Language=Chinese
LiberNT%0
.
Language=Taiwanese
LiberNT%0
.

MessageId=4481
Severity=Success
Facility=System
SymbolicName=APPERR2_4481
Language=English
Server Name%0
.
Language=Polish
Nazwa serwera%0
.
Language=Romanian
Nume de server%0
.
Language=Russian
Имя сервера%0
.
Language=Spanish
Server Name%0
.
Language=Turkish
Server Name%0
.
Language=Chinese
服务器名称%0
.
Language=Taiwanese
伺服器名稱%0
.

MessageId=4482
Severity=Success
Facility=System
SymbolicName=APPERR2_4482
Language=English
Server Comment%0
.
Language=Polish
Komentarz serwera%0
.
Language=Romanian
Comentariu server%0
.
Language=Russian
Комментарий для сервера%0
.
Language=Spanish
Server Comment%0
.
Language=Turkish
Server Comment%0
.
Language=Chinese
服务器注释%0
.
Language=Taiwanese
伺服器註解%0
.

MessageId=4483
Severity=Success
Facility=System
SymbolicName=APPERR2_4483
Language=English
Send administrative alerts to%0
.
Language=Polish
Wyślij alerty administracyjne do%0
.
Language=Romanian
Send administrative alerts to%0
.
Language=Russian
Send administrative alerts to%0
.
Language=Spanish
Send administrative alerts to%0
.
Language=Turkish
Send administrative alerts to%0
.
Language=Chinese
将管理警报发送到%0
.
Language=Taiwanese
傳送系統管理警訊至%0
.

MessageId=4484
Severity=Success
Facility=System
SymbolicName=APPERR2_4484
Language=English
Software version%0
.
Language=Polish
Wersja oprogramowania%0
.
Language=Romanian
Versiune de program%0
.
Language=Russian
Версия программы%0
.
Language=Spanish
Software version%0
.
Language=Turkish
Software version%0
.
Language=Chinese
软件版本%0
.
Language=Taiwanese
軟體版本%0
.

MessageId=4485
Severity=Success
Facility=System
SymbolicName=APPERR2_4485
Language=English
Peer Server%0
.
Language=Polish
Serwer równorzędny%0
.
Language=Romanian
Peer Server%0
.
Language=Russian
Peer Server%0
.
Language=Spanish
Peer Server%0
.
Language=Turkish
Peer Server%0
.
Language=Chinese
对等服务器%0
.
Language=Taiwanese
對等伺服器%0
.

MessageId=4486
Severity=Success
Facility=System
SymbolicName=APPERR2_4486
Language=English
LiberNT%0
.
Language=Polish
LiberNT%0
.
Language=Romanian
LiberNT%0
.
Language=Russian
LiberNT%0
.
Language=Spanish
LiberNT%0
.
Language=Turkish
LiberNT%0
.
Language=Chinese
LiberNT%0
.
Language=Taiwanese
LiberNT%0
.

MessageId=4487
Severity=Success
Facility=System
SymbolicName=APPERR2_4487
Language=English
Server Level%0
.
Language=Polish
Poziom serwera%0
.
Language=Romanian
Server Level%0
.
Language=Russian
Server Level%0
.
Language=Spanish
Server Level%0
.
Language=Turkish
Server Level%0
.
Language=Chinese
服务器级别%0
.
Language=Taiwanese
伺服器層級%0
.

MessageId=4488
Severity=Success
Facility=System
SymbolicName=APPERR2_4488
Language=English
LiberNT Server%0
.
Language=Polish
Serwer LiberNT%0
.
Language=Romanian
LiberNT Server%0
.
Language=Russian
LiberNT Server%0
.
Language=Spanish
LiberNT Server%0
.
Language=Turkish
LiberNT Server%0
.
Language=Chinese
LiberNT 服务器%0
.
Language=Taiwanese
LiberNT 伺服器%0
.

MessageId=4489
Severity=Success
Facility=System
SymbolicName=APPERR2_4489
Language=English
Server is active on%0
.
Language=Polish
Serwer jest aktywny na%0
.
Language=Romanian
Server activ pe%0
.
Language=Russian
Активный сервер на%0
.
Language=Spanish
Server is active on%0
.
Language=Turkish
Server is active on%0
.
Language=Chinese
服务器活动于%0
.
Language=Taiwanese
伺服器作用於%0
.

MessageId=4492
Severity=Success
Facility=System
SymbolicName=APPERR2_4492
Language=English
Server hidden%0
.
Language=Polish
Serwer ukrykty%0
.
Language=Romanian
Server ascuns%0
.
Language=Russian
Скрытый сервер%0
.
Language=Spanish
Server hidden%0
.
Language=Turkish
Server hidden%0
.
Language=Chinese
服务器已隐藏%0
.
Language=Taiwanese
伺服器已隱藏%0
.

MessageId=4506
Severity=Success
Facility=System
SymbolicName=APPERR2_4506
Language=English
Maximum Logged On Users%0
.
Language=Polish
Maksymalna liczba zalogowanych użytkowników%0
.
Language=Romanian
Maxim utilizatori autentificați%0
.
Language=Russian
Максимальное число пользователей%0
.
Language=Spanish
Maximum Logged On Users%0
.
Language=Turkish
Maximum Logged On Users%0
.
Language=Chinese
最大登录用户数%0
.
Language=Taiwanese
登入使用者數目上限%0
.

MessageId=4507
Severity=Success
Facility=System
SymbolicName=APPERR2_4507
Language=English
Maximum concurrent administrators%0
.
Language=Polish
Maksymalna liczba administratorów jednoczesnych%0
.
Language=Romanian
Maximum concurrent administrators%0
.
Language=Russian
Maximum concurrent administrators%0
.
Language=Spanish
Maximum concurrent administrators%0
.
Language=Turkish
Maximum concurrent administrators%0
.
Language=Chinese
最大并发管理员数%0
.
Language=Taiwanese
並行系統管理員數目上限%0
.

MessageId=4508
Severity=Success
Facility=System
SymbolicName=APPERR2_4508
Language=English
Maximum resources shared%0
.
Language=Polish
Maksymalna liczba udostępnionych zasobów%0
.
Language=Romanian
Maximum resources shared%0
.
Language=Russian
Maximum resources shared%0
.
Language=Spanish
Maximum resources shared%0
.
Language=Turkish
Maximum resources shared%0
.
Language=Chinese
最大共享资源数%0
.
Language=Taiwanese
共用資源數目上限%0
.

MessageId=4509
Severity=Success
Facility=System
SymbolicName=APPERR2_4509
Language=English
Maximum connections to resources%0
.
Language=Polish
Maksymalna liczba połączeń do zasobów%0
.
Language=Romanian
Maximum connections to resources%0
.
Language=Russian
Maximum connections to resources%0
.
Language=Spanish
Maximum connections to resources%0
.
Language=Turkish
Maximum connections to resources%0
.
Language=Chinese
资源的最大连接数%0
.
Language=Taiwanese
資源連線數目上限%0
.

MessageId=4510
Severity=Success
Facility=System
SymbolicName=APPERR2_4510
Language=English
Maximum open files on server%0
.
Language=Polish
Maksymalna liczba otwartych plików na serwerze%0
.
Language=Romanian
Maximum open files on server%0
.
Language=Russian
Maximum open files on server%0
.
Language=Spanish
Maximum open files on server%0
.
Language=Turkish
Maximum open files on server%0
.
Language=Chinese
服务器上最大打开文件数%0
.
Language=Taiwanese
伺服器開啟檔案數目上限%0
.

MessageId=4511
Severity=Success
Facility=System
SymbolicName=APPERR2_4511
Language=English
Maximum open files per session%0
.
Language=Polish
Maksymalna liczba otwartych plików na sesję%0
.
Language=Romanian
Maxim fișiere deschise pe sesiune%0
.
Language=Russian
Максимальное число открытых файлов в сеансе%0
.
Language=Spanish
Maximum open files per session%0
.
Language=Turkish
Maximum open files per session%0
.
Language=Chinese
每个会话最大打开文件数%0
.
Language=Taiwanese
每個工作階段開啟檔案數目上限%0
.

MessageId=4512
Severity=Success
Facility=System
SymbolicName=APPERR2_4512
Language=English
Maximum file locks%0
.
Language=Polish
Maksymalna liczba blokad plików%0
.
Language=Romanian
Maximum file locks%0
.
Language=Russian
Maximum file locks%0
.
Language=Spanish
Maximum file locks%0
.
Language=Turkish
Maximum file locks%0
.
Language=Chinese
最大文件锁数%0
.
Language=Taiwanese
檔案鎖定數目上限%0
.

MessageId=4520
Severity=Success
Facility=System
SymbolicName=APPERR2_4520
Language=English
Idle session time (min)%0
.
Language=Polish
Czas bezczynności sesji (min)%0
.
Language=Romanian
Timpul sesiunii de inactivitate (min)%0
.
Language=Russian
Время простоя сеанса (мин)%0
.
Language=Spanish
Idle session time (min)%0
.
Language=Turkish
Idle session time (min)%0
.
Language=Chinese
空闲会话时间（分钟）%0
.
Language=Taiwanese
閒置工作階段時間（分鐘）%0
.

MessageId=4526
Severity=Success
Facility=System
SymbolicName=APPERR2_4526
Language=English
Share-level%0
.
Language=Polish
Poziom udziału%0
.
Language=Romanian
Share-level%0
.
Language=Russian
Share-level%0
.
Language=Spanish
Share-level%0
.
Language=Turkish
Share-level%0
.
Language=Chinese
共享级%0
.
Language=Taiwanese
共用層級%0
.

MessageId=4527
Severity=Success
Facility=System
SymbolicName=APPERR2_4527
Language=English
User-level%0
.
Language=Polish
Poziom użytkownika%0
.
Language=Romanian
User-level%0
.
Language=Russian
User-level%0
.
Language=Spanish
User-level%0
.
Language=Turkish
User-level%0
.
Language=Chinese
用户级%0
.
Language=Taiwanese
使用者層級%0
.

MessageId=4530
Severity=Success
Facility=System
SymbolicName=APPERR2_4530
Language=English
Unlimited Server%0
.
Language=Polish
Nieograniczony serwer%0
.
Language=Romanian
Unlimited Server%0
.
Language=Russian
Unlimited Server%0
.
Language=Spanish
Unlimited Server%0
.
Language=Turkish
Unlimited Server%0
.
Language=Chinese
无限制服务器%0
.
Language=Taiwanese
無限制伺服器%0
.

MessageId=4570
Severity=Success
Facility=System
SymbolicName=APPERR2_4570
Language=English
Force user logoff how long after time expires?:%0\n
.
Language=Polish
Wymuś wylogowanie po upływie:%0\n
.
Language=Romanian
Forțează deautentificarea după:%0\n
.
Language=Russian
Принудительный выход через:%0\n
.
Language=Spanish
Forzar cierre de sesión tras:%0\n
.
Language=Turkish
Sonra oturum kapatmaya zorla:%0\n
.
Language=Chinese
强制注销后:%0\n
.
Language=Taiwanese
強制登出後:%0\n
.

MessageId=4571
Severity=Success
Facility=System
SymbolicName=APPERR2_4571
Language=English
Lock out account after how many bad passwords?:%0\n
.
Language=Polish
Po ilu błędnie wprowadzonych hasłach blokować konto?:%0\n
.
Language=Romanian
Lock out account after how many bad passwords?:%0\n
.
Language=Russian
Lock out account after how many bad passwords?:%0\n
.
Language=Spanish
Lock out account after how many bad passwords?:%0\n
.
Language=Turkish
Lock out account after how many bad passwords?:%0\n
.
Language=Chinese
多少次错误密码后锁定帐户？：%0\n
.
Language=Taiwanese
多少次錯誤密碼後鎖定帳戶？：%0\n
.

MessageId=4572
Severity=Success
Facility=System
SymbolicName=APPERR2_4572
Language=English
Minimum password age (days):%0
.
Language=Polish
Minimalny okres ważności hasła (dni):%0
.
Language=Romanian
Vârsta minimă a parolei (în zile):%0
.
Language=Russian
Минимальный срок действия пароля (дней):%0
.
Language=Spanish
Validez mínima de contraseña (en días):%0
.
Language=Turkish
En az şifre yaşı (gün):%0
.
Language=Chinese
密码最短使用期限 (以天为单位):%0
.
Language=Taiwanese
密碼最短使用期限 (以天):%0
.

MessageId=4573
Severity=Success
Facility=System
SymbolicName=APPERR2_4573
Language=English
Maximum password age (days):%0
.
Language=Polish
Maksymalny okres ważności hasła (dni):%0
.
Language=Romanian
Vârsta maximă a parolei (în zile):%0
.
Language=Russian
Максимальный срок действия пароля (дней):%0
.
Language=Spanish
Validez máxima de contraseña (en días):%0
.
Language=Turkish
En çok şifre yaşı (gün):%0
.
Language=Chinese
密码最长使用期限 (以天为单位):%0
.
Language=Taiwanese
密碼最長使用期限 (以天):%0
.

MessageId=4574
Severity=Success
Facility=System
SymbolicName=APPERR2_4574
Language=English
Minimum password length:%0
.
Language=Polish
Minimalna długość hasła:%0
.
Language=Romanian
Lungimea minimă a parolei:%0
.
Language=Russian
Минимальная длина пароля:%0
.
Language=Spanish
Tamaño mínimo de contraseña:%0
.
Language=Turkish
En az şifre uzunluğu:%0
.
Language=Chinese
最小密码长度:%0
.
Language=Taiwanese
最小密碼長度:%0
.

MessageId=4575
Severity=Success
Facility=System
SymbolicName=APPERR2_4575
Language=English
Length of password history maintained:%0
.
Language=Polish
Długość zapamiętywanej historii haseł:%0
.
Language=Romanian
Lungimea istoricului parolei:%0
.
Language=Russian
Длина истории паролей:%0
.
Language=Spanish
Duración del historial de contraseñas:%0
.
Language=Turkish
Şifre geçmişi uzunluğu:%0
.
Language=Chinese
密码历史记录长度:%0
.
Language=Taiwanese
密碼歷史記錄長度:%0
.

MessageId=4576
Severity=Success
Facility=System
SymbolicName=APPERR2_4576
Language=English
Computer role:%0
.
Language=Polish
Rola komputera:%0
.
Language=Romanian
Rolul calculatorului:%0
.
Language=Russian
Роль компьютера:%0
.
Language=Spanish
Rol del equipo:%0
.
Language=Turkish
Bilgisayar görevi:%0
.
Language=Chinese
计算机角色:%0
.
Language=Taiwanese
電腦角色:%0
.

MessageId=4577
Severity=Success
Facility=System
SymbolicName=APPERR2_4577
Language=English
Primary Domain controller for workstation domain:%0
.
Language=Polish
Podstawowy kontroler domeny dla domeny stacji roboczej:%0.
.
Language=Romanian
Primary Domain controller for workstation domain:%0
.
Language=Russian
Primary Domain controller for workstation domain:%0
.
Language=Spanish
Primary Domain controller for workstation domain:%0
.
Language=Turkish
Primary Domain controller for workstation domain:%0
.
Language=Chinese
工作站域的主域控制器：%0。
.
Language=Taiwanese
工作站網域的主網域控制站：%0。
.

MessageId=4578
Severity=Success
Facility=System
SymbolicName=APPERR2_4578
Language=English
Lockout threshold:%0
.
Language=Polish
Próg blokady:%0
.
Language=Romanian
Pragul de blocare:%0
.
Language=Russian
Блокировка после ошибок ввода пароля:%0
.
Language=Spanish
Umbral de bloqueo:%0
.
Language=Turkish
Kilitleme başlangıcı:%0
.
Language=Chinese
锁定阈值:%0
.
Language=Taiwanese
鎖定閾值:%0
.

MessageId=4579
Severity=Success
Facility=System
SymbolicName=APPERR2_4579
Language=English
Lockout duration (minutes):%0
.
Language=Polish
Czas trwania blokady (minuty):%0
.
Language=Romanian
Durata de blocare (în minute):%0
.
Language=Russian
Длительность блокировки (минут):%0
.
Language=Spanish
Duración del bloqueo (en minutos):%0
.
Language=Turkish
Kilitleme süresi (dakika):%0
.
Language=Chinese
锁定时间 (以分钟为单位):%0
.
Language=Taiwanese
鎖定時間 (以分鐘為單位):%0
.

MessageId=4580
Severity=Success
Facility=System
SymbolicName=APPERR2_4580
Language=English
Lockout observation window (minutes):%0
.
Language=Polish
Okno obserwowania blokady (minuty):%0
.
Language=Romanian
Fereastra de observare a blocării (în minute):%0
.
Language=Russian
Сброс счетчика блокировок через (минут):%0
.
Language=Spanish
Ventana de cumpl. de bloqueo (en minutos):%0
.
Language=Turkish
Kilitleme gözlem penceresi (dakika):%0
.
Language=Chinese
锁定观察窗口 (以分钟为单位):%0
.
Language=Taiwanese
鎖定觀察視窗 (以分鐘為單位):%0
.

MessageId=4600
Severity=Success
Facility=System
SymbolicName=APPERR2_4600
Language=English
Statistics since%0
.
Language=Polish
Statystyka od%0
.
Language=Romanian
Statistici începând din%0
.
Language=Russian
Статистика после%0
.
Language=Spanish
Statistics since%0
.
Language=Turkish
Statistics since%0
.
Language=Chinese
统计开始于%0
.
Language=Taiwanese
統計開始於%0
.

MessageId=4601
Severity=Success
Facility=System
SymbolicName=APPERR2_4601
Language=English
Sessions accepted%0
.
Language=Polish
Zaakceptowane sesje%0
.
Language=Romanian
Sesiuni acceptate%0
.
Language=Russian
Принятые сеансы%0
.
Language=Spanish
Sessions accepted%0
.
Language=Turkish
Sessions accepted%0
.
Language=Chinese
接受的会话%0
.
Language=Taiwanese
已接受的工作階段%0
.

MessageId=4602
Severity=Success
Facility=System
SymbolicName=APPERR2_4602
Language=English
Sessions timed-out%0
.
Language=Polish
Sesje przerwane z powodu upłynięcia limitu czasu%0
.
Language=Romanian
Sesiuni expirate%0
.
Language=Russian
Сеансы с истекшим интервалом%0
.
Language=Spanish
Sessions timed-out%0
.
Language=Turkish
Sessions timed-out%0
.
Language=Chinese
超时的会话%0
.
Language=Taiwanese
已逾時的工作階段%0
.

MessageId=4603
Severity=Success
Facility=System
SymbolicName=APPERR2_4603
Language=English
Sessions errored-out%0
.
Language=Polish
Sesje przerwane z powodu wystąpienia błędu%0
.
Language=Romanian
Sesiuni eșuate%0
.
Language=Russian
Сеансы с ошибками%0
.
Language=Spanish
Sessions errored-out%0
.
Language=Turkish
Sessions errored-out%0
.
Language=Chinese
出错的会话%0
.
Language=Taiwanese
發生錯誤的工作階段%0
.

MessageId=4604
Severity=Success
Facility=System
SymbolicName=APPERR2_4604
Language=English
Kilobytes sent%0
.
Language=Polish
Wysłano kilobajtów%0
.
Language=Romanian
Kiloocteți transmiși%0
.
Language=Russian
Послано КБ%0
.
Language=Spanish
Kilobytes sent%0
.
Language=Turkish
Kilobytes sent%0
.
Language=Chinese
发送的千字节%0
.
Language=Taiwanese
已傳送的千位元組%0
.

MessageId=4605
Severity=Success
Facility=System
SymbolicName=APPERR2_4605
Language=English
Kilobytes received%0
.
Language=Polish
Odebrano kilobajtów%0
.
Language=Romanian
Kiloocteți receptați%0
.
Language=Russian
Принято КБ%0
.
Language=Spanish
Kilobytes received%0
.
Language=Turkish
Kilobytes received%0
.
Language=Chinese
接收的千字节%0
.
Language=Taiwanese
已接收的千位元組%0
.

MessageId=4606
Severity=Success
Facility=System
SymbolicName=APPERR2_4606
Language=English
Mean response time (msec)%0
.
Language=Polish
Średni czas odpowiedzi (ms)%0
.
Language=Romanian
Timpul mediu de răspuns (msec)%0
.
Language=Russian
Среднее время отклика (мс)%0
.
Language=Spanish
Mean response time (msec)%0
.
Language=Turkish
Mean response time (msec)%0
.
Language=Chinese
平均响应时间（毫秒）%0
.
Language=Taiwanese
平均回應時間（毫秒）%0
.

MessageId=4607
Severity=Success
Facility=System
SymbolicName=APPERR2_4607
Language=English
Network errors%0
.
Language=Polish
Błędy sieciowe%0
.
Language=Romanian
Network errors%0
.
Language=Russian
Network errors%0
.
Language=Spanish
Network errors%0
.
Language=Turkish
Network errors%0
.
Language=Chinese
网络错误%0
.
Language=Taiwanese
網路錯誤%0
.

MessageId=4608
Severity=Success
Facility=System
SymbolicName=APPERR2_4608
Language=English
Files accessed%0
.
Language=Polish
Wykorzystane pliki%0
.
Language=Romanian
Fișiere accesate%0
.
Language=Russian
Доступ к файлам%0
.
Language=Spanish
Files accessed%0
.
Language=Turkish
Files accessed%0
.
Language=Chinese
访问的文件%0
.
Language=Taiwanese
已存取的檔案%0
.

MessageId=4609
Severity=Success
Facility=System
SymbolicName=APPERR2_4609
Language=English
Print jobs spooled%0
.
Language=Polish
Buforowane zadania drukowania%0
.
Language=Romanian
Comenzi de imprimare cumulate%0
.
Language=Russian
Задания печати в очереди%0
.
Language=Spanish
Print jobs spooled%0
.
Language=Turkish
Print jobs spooled%0
.
Language=Chinese
假脱机的打印作业%0
.
Language=Taiwanese
已多工緩衝處理的列印工作%0
.

MessageId=4610
Severity=Success
Facility=System
SymbolicName=APPERR2_4610
Language=English
System errors%0
.
Language=Polish
Błędy systemu%0
.
Language=Romanian
Erori de sistem%0
.
Language=Russian
Системные ошибки%0
.
Language=Spanish
System errors%0
.
Language=Turkish
System errors%0
.
Language=Chinese
系统错误%0
.
Language=Taiwanese
系統錯誤%0
.

MessageId=4611
Severity=Success
Facility=System
SymbolicName=APPERR2_4611
Language=English
Password violations%0
.
Language=Polish
Naruszenia hasła%0
.
Language=Romanian
Erori la parole%0
.
Language=Russian
Нарушение паролей%0
.
Language=Spanish
Password violations%0
.
Language=Turkish
Password violations%0
.
Language=Chinese
密码违规%0
.
Language=Taiwanese
密碼違規%0
.

MessageId=4612
Severity=Success
Facility=System
SymbolicName=APPERR2_4612
Language=English
Permission violations%0
.
Language=Polish
Naruszenia uprawnień%0
.
Language=Romanian
Erori la permisiuni%0
.
Language=Russian
Нарушение разрешений%0
.
Language=Spanish
Permission violations%0
.
Language=Turkish
Permission violations%0
.
Language=Chinese
权限违规%0
.
Language=Taiwanese
權限違規%0
.

MessageId=4613
Severity=Success
Facility=System
SymbolicName=APPERR2_4613
Language=English
Communication devices accessed%0
.
Language=Polish
Wykorzystane urządzenia komunikacyjne%0
.
Language=Romanian
Dispozitive de comunicații accesate%0
.
Language=Russian
Доступ к устройствам связи%0
.
Language=Spanish
Communication devices accessed%0
.
Language=Turkish
Communication devices accessed%0
.
Language=Chinese
访问的通信设备%0
.
Language=Taiwanese
存取的通訊裝置%0
.

MessageId=4614
Severity=Success
Facility=System
SymbolicName=APPERR2_4614
Language=English
Sessions started%0
.
Language=Polish
Sesje uruchomione%0
.
Language=Romanian
Sessions started%0
.
Language=Russian
Sessions started%0
.
Language=Spanish
Sessions started%0
.
Language=Turkish
Sessions started%0
.
Language=Chinese
已启动的会话%0
.
Language=Taiwanese
已啟動的工作階段%0
.

MessageId=4615
Severity=Success
Facility=System
SymbolicName=APPERR2_4615
Language=English
Sessions reconnected%0
.
Language=Polish
Sesje ponownie podłączone%0
.
Language=Romanian
Sessions reconnected%0
.
Language=Russian
Sessions reconnected%0
.
Language=Spanish
Sessions reconnected%0
.
Language=Turkish
Sessions reconnected%0
.
Language=Chinese
已重新连接的会话%0
.
Language=Taiwanese
已重新連線的工作階段%0
.

MessageId=4616
Severity=Success
Facility=System
SymbolicName=APPERR2_4616
Language=English
Sessions starts failed%0
.
Language=Polish
Niepowodzenia uruchomień sesji%0
.
Language=Romanian
Sessions starts failed%0
.
Language=Russian
Sessions starts failed%0
.
Language=Spanish
Sessions starts failed%0
.
Language=Turkish
Sessions starts failed%0
.
Language=Chinese
启动失败的会话%0
.
Language=Taiwanese
啟動失敗的工作階段%0
.

MessageId=4617
Severity=Success
Facility=System
SymbolicName=APPERR2_4617
Language=English
Sessions disconnected%0
.
Language=Polish
Sesje odłączone%0
.
Language=Romanian
Sessions disconnected%0
.
Language=Russian
Sessions disconnected%0
.
Language=Spanish
Sessions disconnected%0
.
Language=Turkish
Sessions disconnected%0
.
Language=Chinese
已断开连接的会话%0
.
Language=Taiwanese
已中斷連線的工作階段%0
.

MessageId=4618
Severity=Success
Facility=System
SymbolicName=APPERR2_4618
Language=English
Network I/O's performed%0
.
Language=Polish
Wykonane operacje sieciowe We/Wy%0
.
Language=Romanian
Network I/O's performed%0
.
Language=Russian
Network I/O's performed%0
.
Language=Spanish
Network I/O's performed%0
.
Language=Turkish
Network I/O's performed%0
.
Language=Chinese
执行的网络 I/O%0
.
Language=Taiwanese
執行的網路 I/O%0
.

MessageId=4619
Severity=Success
Facility=System
SymbolicName=APPERR2_4619
Language=English
Files and pipes accessed%0
.
Language=Polish
Wykorzystane pliki i potoki%0
.
Language=Romanian
Files and pipes accessed%0
.
Language=Russian
Files and pipes accessed%0
.
Language=Spanish
Files and pipes accessed%0
.
Language=Turkish
Files and pipes accessed%0
.
Language=Chinese
访问的文件和管道%0
.
Language=Taiwanese
存取的檔案及管線%0
.

MessageId=4620
Severity=Success
Facility=System
SymbolicName=APPERR2_4620
Language=English
Times buffers exhausted
.
Language=Polish
Wyczerpane bufory czasomierzy
.
Language=Romanian
Momente cu limită de memorie depășită
.
Language=Russian
Исчерпанные буферы времени
.
Language=Spanish
Times buffers exhausted
.
Language=Turkish
Times buffers exhausted
.
Language=Chinese
缓冲区耗尽次数
.
Language=Taiwanese
緩衝區耗盡次數
.

MessageId=4621
Severity=Success
Facility=System
SymbolicName=APPERR2_4621
Language=English
Big buffers%0
.
Language=Polish
Duże bufory%0
.
Language=Romanian
memorii masive%0
.
Language=Russian
Большие буферы%0
.
Language=Spanish
Big buffers%0
.
Language=Turkish
Big buffers%0
.
Language=Chinese
大缓冲区%0
.
Language=Taiwanese
大型緩衝區%0
.

MessageId=4622
Severity=Success
Facility=System
SymbolicName=APPERR2_4622
Language=English
Request buffers%0
.
Language=Polish
Bufory żądań%0
.
Language=Romanian
memorii tranzitive%0
.
Language=Russian
Затребованные буферы%0
.
Language=Spanish
Request buffers%0
.
Language=Turkish
Request buffers%0
.
Language=Chinese
请求缓冲区%0
.
Language=Taiwanese
要求緩衝區%0
.

MessageId=4623
Severity=Success
Facility=System
SymbolicName=APPERR2_4623
Language=English
Workstation Statistics for \\%1
.
Language=Polish
Statystyka stacji roboczej dla \\%1
.
Language=Romanian
Statistici pentru stația de lucru \\%1
.
Language=Russian
Статистика рабочей станции для \\%1
.
Language=Spanish
Workstation Statistics for \\%1
.
Language=Turkish
Workstation Statistics for \\%1
.
Language=Chinese
\\\\%1 的工作站统计信息
.
Language=Taiwanese
\\\\%1 的工作站統計資料
.

MessageId=4624
Severity=Success
Facility=System
SymbolicName=APPERR2_4624
Language=English
Server Statistics for \\%1
.
Language=Polish
Statystyka serwera dla \\%1
.
Language=Romanian
Statistici de server pentru \\%1
.
Language=Russian
Статистика сервера для \\%1
.
Language=Spanish
Server Statistics for \\%1
.
Language=Turkish
Server Statistics for \\%1
.
Language=Chinese
\\\\%1 的服务器统计信息
.
Language=Taiwanese
\\\\%1 的伺服器統計資料
.

MessageId=4625
Severity=Success
Facility=System
SymbolicName=APPERR2_4625
Language=English
Statistics since %1
.
Language=Polish
Statystyka od czasu %1
.
Language=Romanian
Statistics since %1
.
Language=Russian
Statistics since %1
.
Language=Spanish
Statistics since %1
.
Language=Turkish
Statistics since %1
.
Language=Chinese
从 %1 开始的统计信息
.
Language=Taiwanese
自 %1 起的統計資料
.

MessageId=4626
Severity=Success
Facility=System
SymbolicName=APPERR2_4626
Language=English
Connections made%0
.
Language=Polish
Wykonane połączenia%0
.
Language=Romanian
Connections made%0
.
Language=Russian
Connections made%0
.
Language=Spanish
Connections made%0
.
Language=Turkish
Connections made%0
.
Language=Chinese
已建立的连接%0
.
Language=Taiwanese
已建立的連線%0
.

MessageId=4627
Severity=Success
Facility=System
SymbolicName=APPERR2_4627
Language=English
Connections failed%0
.
Language=Polish
Niepowodzenia połączeń%0
.
Language=Romanian
Connections failed%0
.
Language=Russian
Connections failed%0
.
Language=Spanish
Connections failed%0
.
Language=Turkish
Connections failed%0
.
Language=Chinese
失败的连接%0
.
Language=Taiwanese
失敗的連線%0
.

MessageId=4630
Severity=Success
Facility=System
SymbolicName=APPERR2_4630
Language=English
Bytes received%0
.
Language=Polish
Bajty odebrane%0
.
Language=Romanian
Octeți receptați%0
.
Language=Russian
Получено байт%0
.
Language=Spanish
Bytes received%0
.
Language=Turkish
Bytes received%0
.
Language=Chinese
接收的字节数%0
.
Language=Taiwanese
收到的位元組%0
.

MessageId=4631
Severity=Success
Facility=System
SymbolicName=APPERR2_4631
Language=English
Server Message Blocks (SMBs) received%0
.
Language=Polish
Odebrane bloki komunikatów serwera (SMB)%0
.
Language=Romanian
Blocuri Mesaje de Server (SMB) receptate%0
.
Language=Russian
Принятые блоки сообщений сервера SMB%0
.
Language=Spanish
Server Message Blocks (SMBs) received%0
.
Language=Turkish
Server Message Blocks (SMBs) received%0
.
Language=Chinese
接收的服务器消息块 (SMB)%0
.
Language=Taiwanese
收到的伺服器訊息區塊 (SMB)%0
.

MessageId=4632
Severity=Success
Facility=System
SymbolicName=APPERR2_4632
Language=English
Bytes transmitted%0
.
Language=Polish
Bajty przesłane%0
.
Language=Romanian
Octeți transmiși%0
.
Language=Russian
Передано байт%0
.
Language=Spanish
Bytes transmitted%0
.
Language=Turkish
Bytes transmitted%0
.
Language=Chinese
传输的字节数%0
.
Language=Taiwanese
傳輸的位元組%0
.

MessageId=4633
Severity=Success
Facility=System
SymbolicName=APPERR2_4633
Language=English
Server Message Blocks (SMBs) transmitted%0
.
Language=Polish
Przesłane bloki komunikatów serwera (SMB)%0
.
Language=Romanian
Blocuri Mesaje de Server (SMB) transmise%0
.
Language=Russian
Переданные блоки сообщений сервера SMB%0
.
Language=Spanish
Server Message Blocks (SMBs) transmitted%0
.
Language=Turkish
Server Message Blocks (SMBs) transmitted%0
.
Language=Chinese
传输的服务器消息块 (SMB)%0
.
Language=Taiwanese
傳輸的伺服器訊息區塊 (SMB)%0
.

MessageId=4634
Severity=Success
Facility=System
SymbolicName=APPERR2_4634
Language=English
Read operations%0
.
Language=Polish
Operacje odczytu%0
.
Language=Romanian
Operații de citire%0
.
Language=Russian
Операции чтения%0
.
Language=Spanish
Read operations%0
.
Language=Turkish
Read operations%0
.
Language=Chinese
读取操作%0
.
Language=Taiwanese
讀取作業%0
.

MessageId=4635
Severity=Success
Facility=System
SymbolicName=APPERR2_4635
Language=English
Write operations%0
.
Language=Polish
Operacje zapisu%0
.
Language=Romanian
Operații de scriere%0
.
Language=Russian
Операции записи%0
.
Language=Spanish
Write operations%0
.
Language=Turkish
Write operations%0
.
Language=Chinese
写入操作%0
.
Language=Taiwanese
寫入作業%0
.

MessageId=4636
Severity=Success
Facility=System
SymbolicName=APPERR2_4636
Language=English
Raw reads denied%0
.
Language=Polish
Odrzucone operacje odczytu bez przetwarzania%0
.
Language=Romanian
Citiri brute respinse%0
.
Language=Russian
Отказано в чтении%0
.
Language=Spanish
Raw reads denied%0
.
Language=Turkish
Raw reads denied%0
.
Language=Chinese
拒绝的原始读取%0
.
Language=Taiwanese
拒絕的原始讀取%0
.

MessageId=4637
Severity=Success
Facility=System
SymbolicName=APPERR2_4637
Language=English
Raw writes denied%0
.
Language=Polish
Odrzucone operacje zapisu bez przetwarzania%0
.
Language=Romanian
Scrieri brute respinse%0
.
Language=Russian
Отказано в записи%0
.
Language=Spanish
Raw writes denied%0
.
Language=Turkish
Raw writes denied%0
.
Language=Chinese
拒绝的原始写入%0
.
Language=Taiwanese
拒絕的原始寫入%0
.

MessageId=4638
Severity=Success
Facility=System
SymbolicName=APPERR2_4638
Language=English
Network errors%0
.
Language=Polish
Błędy sieciowe%0
.
Language=Romanian
Erori de rețea%0
.
Language=Russian
Ошибки сети%0
.
Language=Spanish
Network errors%0
.
Language=Turkish
Network errors%0
.
Language=Chinese
网络错误%0
.
Language=Taiwanese
網路錯誤%0
.

MessageId=4639
Severity=Success
Facility=System
SymbolicName=APPERR2_4639
Language=English
Connections made%0
.
Language=Polish
Wykonane połączenia%0
.
Language=Romanian
Conexiuni realizate%0
.
Language=Russian
Выполненные подключения%0
.
Language=Spanish
Connections made%0
.
Language=Turkish
Connections made%0
.
Language=Chinese
已建立的连接%0
.
Language=Taiwanese
已建立的連線%0
.

MessageId=4640
Severity=Success
Facility=System
SymbolicName=APPERR2_4640
Language=English
Reconnections made%0
.
Language=Polish
Ponownie wykonane połączenia%0
.
Language=Romanian
Reconectări realizate%0
.
Language=Russian
Повторные подключения%0
.
Language=Spanish
Reconnections made%0
.
Language=Turkish
Reconnections made%0
.
Language=Chinese
已重新建立的连接%0
.
Language=Taiwanese
已重新建立的連線%0
.

MessageId=4641
Severity=Success
Facility=System
SymbolicName=APPERR2_4641
Language=English
Server disconnects%0
.
Language=Polish
Rozłączenia serwera%0
.
Language=Romanian
Deconectări de server%0
.
Language=Russian
Отключений от сервера%0
.
Language=Spanish
Server disconnects%0
.
Language=Turkish
Server disconnects%0
.
Language=Chinese
服务器断开连接%0
.
Language=Taiwanese
伺服器中斷連線%0
.

MessageId=4642
Severity=Success
Facility=System
SymbolicName=APPERR2_4642
Language=English
Sessions started%0
.
Language=Polish
Sesje uruchomione%0
.
Language=Romanian
Sesiuni pornite%0
.
Language=Russian
Запущенные сеансы%0
.
Language=Spanish
Sessions started%0
.
Language=Turkish
Sessions started%0
.
Language=Chinese
已启动的会话%0
.
Language=Taiwanese
已啟動的工作階段%0
.

MessageId=4643
Severity=Success
Facility=System
SymbolicName=APPERR2_4643
Language=English
Hung sessions%0
.
Language=Polish
Zawieszone sesje%0
.
Language=Romanian
Sesiuni suspendate%0
.
Language=Russian
Зависание сеансов%0
.
Language=Spanish
Hung sessions%0
.
Language=Turkish
Hung sessions%0
.
Language=Chinese
挂起的会话%0
.
Language=Taiwanese
無回應的工作階段%0
.

MessageId=4644
Severity=Success
Facility=System
SymbolicName=APPERR2_4644
Language=English
Failed sessions%0
.
Language=Polish
Niepowodzenia sesji%0
.
Language=Romanian
Sesiuni eșuate%0
.
Language=Russian
Сбои в сеансах%0
.
Language=Spanish
Failed sessions%0
.
Language=Turkish
Failed sessions%0
.
Language=Chinese
失败的会话%0
.
Language=Taiwanese
失敗的工作階段%0
.

MessageId=4645
Severity=Success
Facility=System
SymbolicName=APPERR2_4645
Language=English
Failed operations%0
.
Language=Polish
Niepowodzenia operacji%0
.
Language=Romanian
Operații eșuate%0
.
Language=Russian
Сбои в операциях%0
.
Language=Spanish
Failed operations%0
.
Language=Turkish
Failed operations%0
.
Language=Chinese
失败的操作%0
.
Language=Taiwanese
失敗的作業%0
.

MessageId=4646
Severity=Success
Facility=System
SymbolicName=APPERR2_4646
Language=English
Use count%0
.
Language=Polish
Liczba pomyślnych prób użycia%0
.
Language=Romanian
Număr de utilizări%0
.
Language=Russian
Счетчик использования%0
.
Language=Spanish
Use count%0
.
Language=Turkish
Use count%0
.
Language=Chinese
使用计数%0
.
Language=Taiwanese
使用計數%0
.

MessageId=4647
Severity=Success
Facility=System
SymbolicName=APPERR2_4647
Language=English
Failed use count%0
.
Language=Polish
Liczba niepomyślnych prób użycia%0
.
Language=Romanian
Utilizări eșuate%0
.
Language=Russian
Счетчик сбоев при использовании%0
.
Language=Spanish
Failed use count%0
.
Language=Turkish
Failed use count%0
.
Language=Chinese
失败的使用计数%0
.
Language=Taiwanese
失敗的使用計數%0
.

MessageId=4650
Severity=Success
Facility=System
SymbolicName=APPERR2_4650
Language=English
%1 was deleted successfully.
.
Language=Polish
Pomyślnie usunięto %1.
.
Language=Romanian
%1 was deleted successfully.
.
Language=Russian
%1 was deleted successfully.
.
Language=Spanish
%1 was deleted successfully.
.
Language=Turkish
%1 was deleted successfully.
.
Language=Chinese
已成功删除 %1。
.
Language=Taiwanese
已成功刪除 %1。
.

MessageId=4651
Severity=Success
Facility=System
SymbolicName=APPERR2_4651
Language=English
%1 was used successfully.
.
Language=Polish
Pomyślnie użyto %1.
.
Language=Romanian
%1 was used successfully.
.
Language=Russian
%1 was used successfully.
.
Language=Spanish
%1 was used successfully.
.
Language=Turkish
%1 was used successfully.
.
Language=Chinese
已成功使用 %1。
.
Language=Taiwanese
已成功使用 %1。
.

MessageId=4652
Severity=Success
Facility=System
SymbolicName=APPERR2_4652
Language=English
The message was successfully sent to %1.
.
Language=Polish
Pomyślnie wysłano komunikat do %1.
.
Language=Romanian
The message was successfully sent to %1.
.
Language=Russian
The message was successfully sent to %1.
.
Language=Spanish
The message was successfully sent to %1.
.
Language=Turkish
The message was successfully sent to %1.
.
Language=Chinese
消息已成功发送给 %1。
.
Language=Taiwanese
已成功將訊息傳送給 %1。
.

MessageId=4653
Severity=Success
Facility=System
SymbolicName=APPERR2_4653
Language=English
The message name %1 was forwarded successfully.
.
Language=Polish
Pomyślnie przekazano nazwę komunikatu %1.
.
Language=Romanian
The message name %1 was forwarded successfully.
.
Language=Russian
The message name %1 was forwarded successfully.
.
Language=Spanish
The message name %1 was forwarded successfully.
.
Language=Turkish
The message name %1 was forwarded successfully.
.
Language=Chinese
已成功转发消息名称 %1。
.
Language=Taiwanese
已成功轉寄訊息名稱 %1。
.

MessageId=4654
Severity=Success
Facility=System
SymbolicName=APPERR2_4654
Language=English
The message name %1 was added successfully.
.
Language=Polish
Pomyślnie dodano nazwę komunikatu %1.
.
Language=Romanian
The message name %1 was added successfully.
.
Language=Russian
The message name %1 was added successfully.
.
Language=Spanish
The message name %1 was added successfully.
.
Language=Turkish
The message name %1 was added successfully.
.
Language=Chinese
已成功添加消息名称 %1。
.
Language=Taiwanese
已成功新增訊息名稱 %1。
.

MessageId=4655
Severity=Success
Facility=System
SymbolicName=APPERR2_4655
Language=English
The message name forwarding was successfully canceled.
.
Language=Polish
Pomyślnie anulowano przekazywanie nazwy komunikatu.
.
Language=Romanian
The message name forwarding was successfully canceled.
.
Language=Russian
The message name forwarding was successfully canceled.
.
Language=Spanish
The message name forwarding was successfully canceled.
.
Language=Turkish
The message name forwarding was successfully canceled.
.
Language=Chinese
已成功取消消息名称转发。
.
Language=Taiwanese
已成功取消轉寄訊息名稱。
.

MessageId=4656
Severity=Success
Facility=System
SymbolicName=APPERR2_4656
Language=English
%1 was shared successfully.
.
Language=Polish
Pomyślnie udostępniono %1.
.
Language=Romanian
%1 was shared successfully.
.
Language=Russian
%1 was shared successfully.
.
Language=Spanish
%1 was shared successfully.
.
Language=Turkish
%1 was shared successfully.
.
Language=Chinese
已成功共享 %1。
.
Language=Taiwanese
已成功共用 %1。
.

MessageId=4657
Severity=Success
Facility=System
SymbolicName=APPERR2_4657
Language=English
The server %1 successfully logged you on as %2.
.
Language=Polish
Serwer %1 pomyślnie zalogował Cię jako %2.
.
Language=Romanian
The server %1 successfully logged you on as %2.
.
Language=Russian
The server %1 successfully logged you on as %2.
.
Language=Spanish
The server %1 successfully logged you on as %2.
.
Language=Turkish
The server %1 successfully logged you on as %2.
.
Language=Chinese
服务器 %1 已成功将您登录为 %2。
.
Language=Taiwanese
伺服器 %1 已成功將您登入為 %2。
.

MessageId=4658
Severity=Success
Facility=System
SymbolicName=APPERR2_4658
Language=English
%1 was logged off successfully.
.
Language=Polish
Pomyślnie wylogowano %1.
.
Language=Romanian
%1 was logged off successfully.
.
Language=Russian
%1 was logged off successfully.
.
Language=Spanish
%1 was logged off successfully.
.
Language=Turkish
%1 was logged off successfully.
.
Language=Chinese
%1 已成功注销。
.
Language=Taiwanese
%1 已成功登出。
.

MessageId=4659
Severity=Success
Facility=System
SymbolicName=APPERR2_4659
Language=English
%1 was successfully removed from the list of shares the Server creates
on startup.
.
Language=Polish
Pomyślnie usunięto %1 z listy udziałów tworzonych przez serwer\n
przy uruchamianiu.
.
Language=Romanian
%1 was successfully removed from the list of shares the Server creates
on startup.
.
Language=Russian
%1 was successfully removed from the list of shares the Server creates
on startup.
.
Language=Spanish
%1 was successfully removed from the list of shares the Server creates
on startup.
.
Language=Turkish
%1 was successfully removed from the list of shares the Server creates
on startup.
.
Language=Chinese
已成功将 %1 从服务器启动时创建的共享\
\
列表中删除。
.
Language=Taiwanese
已成功將 %1 從伺服器在啟動時建立的共用\
\
清單中移除。
.

MessageId=4661
Severity=Success
Facility=System
SymbolicName=APPERR2_4661
Language=English
The password was changed successfully.
.
Language=Polish
Hasło zostało zmienione pomyślnie.
.
Language=Romanian
The password was changed successfully.
.
Language=Russian
The password was changed successfully.
.
Language=Spanish
The password was changed successfully.
.
Language=Turkish
The password was changed successfully.
.
Language=Chinese
已成功更改密码。
.
Language=Taiwanese
已成功變更密碼。
.

MessageId=4662
Severity=Success
Facility=System
SymbolicName=APPERR2_4662
Language=English
%1 file(s) copied.
.
Language=Polish
Liczba skopiowanych plików: %1.
.
Language=Romanian
%1 file(s) copied.
.
Language=Russian
%1 file(s) copied.
.
Language=Spanish
%1 file(s) copied.
.
Language=Turkish
%1 file(s) copied.
.
Language=Chinese
复制了 %1 个文件。
.
Language=Taiwanese
已複製 %1 個檔案。
.

MessageId=4663
Severity=Success
Facility=System
SymbolicName=APPERR2_4663
Language=English
%1 file(s) moved.
.
Language=Polish
Liczba przeniesionych plików: %1.
.
Language=Romanian
%1 file(s) moved.
.
Language=Russian
%1 file(s) moved.
.
Language=Spanish
%1 file(s) moved.
.
Language=Turkish
%1 file(s) moved.
.
Language=Chinese
移动了 %1 个文件。
.
Language=Taiwanese
已移動 %1 個檔案。
.

MessageId=4664
Severity=Success
Facility=System
SymbolicName=APPERR2_4664
Language=English
The message was successfully sent to all users of the network.
.
Language=Polish
Pomyślnie wysłano komunikat do wszystkich użytkowników sieci.
.
Language=Romanian
The message was successfully sent to all users of the network.
.
Language=Russian
The message was successfully sent to all users of the network.
.
Language=Spanish
The message was successfully sent to all users of the network.
.
Language=Turkish
The message was successfully sent to all users of the network.
.
Language=Chinese
消息已成功发送给网络中的所有用户。
.
Language=Taiwanese
已成功將訊息傳送給網路上的所有使用者。
.

MessageId=4665
Severity=Success
Facility=System
SymbolicName=APPERR2_4665
Language=English
The message was successfully sent to domain %1.
.
Language=Polish
Pomyślnie wysłano komunikat do domeny %1.
.
Language=Romanian
The message was successfully sent to domain %1.
.
Language=Russian
The message was successfully sent to domain %1.
.
Language=Spanish
The message was successfully sent to domain %1.
.
Language=Turkish
The message was successfully sent to domain %1.
.
Language=Chinese
消息已成功发送给域 %1。
.
Language=Taiwanese
已成功將訊息傳送給網域 %1。
.

MessageId=4666
Severity=Success
Facility=System
SymbolicName=APPERR2_4666
Language=English
The message was successfully sent to all users of this server.
.
Language=Polish
Pomyślnie wysłano komunikat do wszystkich użytkowników tego serwera.
.
Language=Romanian
The message was successfully sent to all users of this server.
.
Language=Russian
The message was successfully sent to all users of this server.
.
Language=Spanish
The message was successfully sent to all users of this server.
.
Language=Turkish
The message was successfully sent to all users of this server.
.
Language=Chinese
消息已成功发送给此服务器的所有用户。
.
Language=Taiwanese
已成功將訊息傳送給此伺服器的所有使用者。
.

MessageId=4667
Severity=Success
Facility=System
SymbolicName=APPERR2_4667
Language=English
The message was successfully sent to group *%1.
.
Language=Polish
Pomyślnie wysłano komunikat do grupy *%1.
.
Language=Romanian
The message was successfully sent to group *%1.
.
Language=Russian
The message was successfully sent to group *%1.
.
Language=Spanish
The message was successfully sent to group *%1.
.
Language=Turkish
The message was successfully sent to group *%1.
.
Language=Chinese
消息已成功发送给组 *%1。
.
Language=Taiwanese
已成功將訊息傳送給群組 *%1。
.

MessageId=4695
Severity=Success
Facility=System
SymbolicName=APPERR2_4695
Language=English
Microsoft LAN Manager Version %1
.
Language=Polish
Microsoft LAN Manager wersja %1
.
Language=Romanian
Microsoft LAN Manager Version %1
.
Language=Russian
Microsoft LAN Manager Version %1
.
Language=Spanish
Microsoft LAN Manager Version %1
.
Language=Turkish
Microsoft LAN Manager Version %1
.
Language=Chinese
Microsoft LAN Manager %1 版
.
Language=Taiwanese
Microsoft LAN Manager %1 版
.

MessageId=4696
Severity=Success
Facility=System
SymbolicName=APPERR2_4696
Language=English
LiberNT Server
.
Language=Polish
LiberNT Server
.
Language=Romanian
LiberNT Server
.
Language=Russian
LiberNT Server
.
Language=Spanish
LiberNT Server
.
Language=Turkish
LiberNT Server
.
Language=Chinese
LiberNT Server
.
Language=Taiwanese
LiberNT Server
.

MessageId=4697
Severity=Success
Facility=System
SymbolicName=APPERR2_4697
Language=English
LiberNT Workstation
.
Language=Polish
LiberNT Workstation
.
Language=Romanian
LiberNT Workstation
.
Language=Russian
LiberNT Workstation
.
Language=Spanish
LiberNT Workstation
.
Language=Turkish
LiberNT Workstation
.
Language=Chinese
LiberNT Workstation
.
Language=Taiwanese
LiberNT Workstation
.

MessageId=4698
Severity=Success
Facility=System
SymbolicName=APPERR2_4698
Language=English
MS-DOS Enhanced Workstation
.
Language=Polish
Stacja robocza trybu rozszerzonego MS-DOS
.
Language=Romanian
MS-DOS Enhanced Workstation
.
Language=Russian
MS-DOS Enhanced Workstation
.
Language=Spanish
MS-DOS Enhanced Workstation
.
Language=Turkish
MS-DOS Enhanced Workstation
.
Language=Chinese
MS-DOS 增强型工作站
.
Language=Taiwanese
MS-DOS 增強型工作站
.

MessageId=4699
Severity=Success
Facility=System
SymbolicName=APPERR2_4699
Language=English
Created at %1
.
Language=Polish
Utworzone o %1
.
Language=Romanian
Created at %1
.
Language=Russian
Created at %1
.
Language=Spanish
Created at %1
.
Language=Turkish
Created at %1
.
Language=Chinese
创建于 %1
.
Language=Taiwanese
建立於 %1
.

MessageId=4700
Severity=Success
Facility=System
SymbolicName=APPERR2_4700
Language=English
Server Name            Remark
.
Language=Polish
Nazwa serwera          Uwaga
.
Language=Romanian
Server Name            Remark
.
Language=Russian
Server Name            Remark
.
Language=Spanish
Server Name            Remark
.
Language=Turkish
Server Name            Remark
.
Language=Chinese
服务器名称             注解
.
Language=Taiwanese
伺服器名稱             註解
.

MessageId=4701
Severity=Success
Facility=System
Language=English
Servers can be listed only in the default compartment.
.
Language=Polish
Cannot enumerate servers in non-default compartment.
.
Language=Romanian
Cannot enumerate servers in non-default compartment.
.
Language=Russian
Cannot enumerate servers in non-default compartment.
.
Language=Spanish
Cannot enumerate servers in non-default compartment.
.
Language=Turkish
Cannot enumerate servers in non-default compartment.
.
Language=Chinese
Cannot enumerate servers in non-default compartment.
.
Language=Taiwanese
Cannot enumerate servers in non-default compartment.
.

MessageId=4702
Severity=Success
Facility=System
SymbolicName=APPERR2_4702
Language=English
(UNC)%0
.
Language=Polish
(UNC)%0
.
Language=Romanian
(UNC)%0
.
Language=Russian
(UNC)%0
.
Language=Spanish
(UNC)%0
.
Language=Turkish
(UNC)%0
.
Language=Chinese
(UNC)%0
.
Language=Taiwanese
(UNC)%0
.

MessageId=4703
Severity=Success
Facility=System
SymbolicName=APPERR2_4703
Language=English
...%0
.
Language=Polish
...%0
.
Language=Romanian
...%0
.
Language=Russian
...%0
.
Language=Spanish
...%0
.
Language=Turkish
...%0
.
Language=Chinese
...%0
.
Language=Taiwanese
...%0
.

MessageId=4704
Severity=Success
Facility=System
SymbolicName=APPERR2_4704
Language=English
Domain
.
Language=Polish
Domena
.
Language=Romanian
Domain
.
Language=Russian
Domain
.
Language=Spanish
Domain
.
Language=Turkish
Domain
.
Language=Chinese
域
.
Language=Taiwanese
網域
.

MessageId=4705
Severity=Success
Facility=System
SymbolicName=APPERR2_4705
Language=English
Resources on %1
.
Language=Polish
Zasoby na %1
.
Language=Romanian
Resources on %1
.
Language=Russian
Resources on %1
.
Language=Spanish
Resources on %1
.
Language=Turkish
Resources on %1
.
Language=Chinese
%1 上的资源
.
Language=Taiwanese
%1 上的資源
.

MessageId=4706
Severity=Success
Facility=System
SymbolicName=APPERR2_4706
Language=English
Invalid network provider.  Available networks are:
.
Language=Polish
Nieprawidłowy dostawca sieci.  Dostępne sieci to:
.
Language=Romanian
Invalid network provider.  Available networks are:
.
Language=Russian
Invalid network provider.  Available networks are:
.
Language=Spanish
Invalid network provider.  Available networks are:
.
Language=Turkish
Invalid network provider.  Available networks are:
.
Language=Chinese
无效的网络提供程序。可用的网络有：
.
Language=Taiwanese
無效的網路提供者。可用的網路為：
.

MessageId=4710
Severity=Success
Facility=System
SymbolicName=APPERR2_4710
Language=English
Disk%0
.
Language=Polish
Dysk%0
.
Language=Romanian
Disk%0
.
Language=Russian
Disk%0
.
Language=Spanish
Disk%0
.
Language=Turkish
Disk%0
.
Language=Chinese
磁盘%0
.
Language=Taiwanese
磁碟%0
.

MessageId=4711
Severity=Success
Facility=System
SymbolicName=APPERR2_4711
Language=English
Print%0
.
Language=Polish
Wydruk%0
.
Language=Romanian
Print%0
.
Language=Russian
Print%0
.
Language=Spanish
Print%0
.
Language=Turkish
Print%0
.
Language=Chinese
打印%0
.
Language=Taiwanese
列印%0
.

MessageId=4712
Severity=Success
Facility=System
SymbolicName=APPERR2_4712
Language=English
Comm%0
.
Language=Polish
Comm%0
.
Language=Romanian
Comm%0
.
Language=Russian
Comm%0
.
Language=Spanish
Comm%0
.
Language=Turkish
Comm%0
.
Language=Chinese
通信%0
.
Language=Taiwanese
通訊%0
.

MessageId=4713
Severity=Success
Facility=System
SymbolicName=APPERR2_4713
Language=English
IPC%0
.
Language=Polish
IPC%0
.
Language=Romanian
IPC%0
.
Language=Russian
IPC%0
.
Language=Spanish
IPC%0
.
Language=Turkish
IPC%0
.
Language=Chinese
IPC%0
.
Language=Taiwanese
IPC%0
.

MessageId=4714
Severity=Success
Facility=System
SymbolicName=APPERR2_4714
Language=English
Status       Local     Remote                    Network
.
Language=Polish
Stan       Lokalny     Zdalny                    Sieć
.
Language=Romanian
Status       Local     Remote                    Network
.
Language=Russian
Status       Local     Remote                    Network
.
Language=Spanish
Status       Local     Remote                    Network
.
Language=Turkish
Status       Local     Remote                    Network
.
Language=Chinese
状态         本地      远程                      网络
.
Language=Taiwanese
狀態         本機      遠端                      網路
.

MessageId=4715
Severity=Success
Facility=System
SymbolicName=APPERR2_4715
Language=English
OK%0
.
Language=Polish
OK%0
.
Language=Romanian
OK%0
.
Language=Russian
OK%0
.
Language=Spanish
OK%0
.
Language=Turkish
OK%0
.
Language=Chinese
正常%0
.
Language=Taiwanese
正常%0
.

MessageId=4716
Severity=Success
Facility=System
SymbolicName=APPERR2_4716
Language=English
Dormant%0
.
Language=Polish
Uśpiony%0
.
Language=Romanian
Dormant%0
.
Language=Russian
Dormant%0
.
Language=Spanish
Dormant%0
.
Language=Turkish
Dormant%0
.
Language=Chinese
休眠%0
.
Language=Taiwanese
休眠%0
.

MessageId=4717
Severity=Success
Facility=System
SymbolicName=APPERR2_4717
Language=English
Paused%0
.
Language=Polish
Wstrzymany%0
.
Language=Romanian
Paused%0
.
Language=Russian
Paused%0
.
Language=Spanish
Paused%0
.
Language=Turkish
Paused%0
.
Language=Chinese
已暂停%0
.
Language=Taiwanese
已暫停%0
.

MessageId=4718
Severity=Success
Facility=System
SymbolicName=APPERR2_4718
Language=English
Disconnected%0
.
Language=Polish
Rozłączony%0
.
Language=Romanian
Disconnected%0
.
Language=Russian
Disconnected%0
.
Language=Spanish
Disconnected%0
.
Language=Turkish
Disconnected%0
.
Language=Chinese
已断开连接%0
.
Language=Taiwanese
已中斷連線%0
.

MessageId=4719
Severity=Success
Facility=System
SymbolicName=APPERR2_4719
Language=English
Error%0
.
Language=Polish
Błąd%0
.
Language=Romanian
Error%0
.
Language=Russian
Error%0
.
Language=Spanish
Error%0
.
Language=Turkish
Error%0
.
Language=Chinese
错误%0
.
Language=Taiwanese
錯誤%0
.

MessageId=4720
Severity=Success
Facility=System
SymbolicName=APPERR2_4720
Language=English
Connecting%0
.
Language=Polish
Łączenie%0
.
Language=Romanian
Connecting%0
.
Language=Russian
Connecting%0
.
Language=Spanish
Connecting%0
.
Language=Turkish
Connecting%0
.
Language=Chinese
正在连接%0
.
Language=Taiwanese
正在連線%0
.

MessageId=4721
Severity=Success
Facility=System
SymbolicName=APPERR2_4721
Language=English
Reconnecting%0
.
Language=Polish
Rozłączanie%0
.
Language=Romanian
Reconnecting%0
.
Language=Russian
Reconnecting%0
.
Language=Spanish
Reconnecting%0
.
Language=Turkish
Reconnecting%0
.
Language=Chinese
正在重新连接%0
.
Language=Taiwanese
正在重新連線%0
.

MessageId=4722
Severity=Success
Facility=System
SymbolicName=APPERR2_4722
Language=English
Status%0
.
Language=Polish
Stan%0
.
Language=Romanian
Status%0
.
Language=Russian
Status%0
.
Language=Spanish
Status%0
.
Language=Turkish
Status%0
.
Language=Chinese
状态%0
.
Language=Taiwanese
狀態%0
.

MessageId=4723
Severity=Success
Facility=System
SymbolicName=APPERR2_4723
Language=English
Local name%0
.
Language=Polish
Nazwa lokalna%0
.
Language=Romanian
Local name%0
.
Language=Russian
Local name%0
.
Language=Spanish
Local name%0
.
Language=Turkish
Local name%0
.
Language=Chinese
本地名称%0
.
Language=Taiwanese
本機名稱%0
.

MessageId=4724
Severity=Success
Facility=System
SymbolicName=APPERR2_4724
Language=English
Remote name%0
.
Language=Polish
Nazwa zdalna%0
.
Language=Romanian
Remote name%0
.
Language=Russian
Remote name%0
.
Language=Spanish
Remote name%0
.
Language=Turkish
Remote name%0
.
Language=Chinese
远程名称%0
.
Language=Taiwanese
遠端名稱%0
.

MessageId=4725
Severity=Success
Facility=System
SymbolicName=APPERR2_4725
Language=English
Resource type%0
.
Language=Polish
Typ zasobu%0
.
Language=Romanian
Resource type%0
.
Language=Russian
Resource type%0
.
Language=Spanish
Resource type%0
.
Language=Turkish
Resource type%0
.
Language=Chinese
资源类型%0
.
Language=Taiwanese
資源類型%0
.

MessageId=4726
Severity=Success
Facility=System
SymbolicName=APPERR2_4726
Language=English
# Opens%0
.
Language=Polish
# Liczba otwarć%0
.
Language=Romanian
# Opens%0
.
Language=Russian
# Opens%0
.
Language=Spanish
# Opens%0
.
Language=Turkish
# Opens%0
.
Language=Chinese
打开数%0
.
Language=Taiwanese
開啟數%0
.

MessageId=4727
Severity=Success
Facility=System
SymbolicName=APPERR2_4727
Language=English
# Connections%0
.
Language=Polish
# Liczba połączeń%0
.
Language=Romanian
# Connections%0
.
Language=Russian
# Connections%0
.
Language=Spanish
# Connections%0
.
Language=Turkish
# Connections%0
.
Language=Chinese
连接数%0
.
Language=Taiwanese
連線數%0
.

MessageId=4728
Severity=Success
Facility=System
SymbolicName=APPERR2_4728
Language=English
Unavailable%0
.
Language=Polish
Brak dostępu%0
.
Language=Romanian
Unavailable%0
.
Language=Russian
Unavailable%0
.
Language=Spanish
Unavailable%0
.
Language=Turkish
Unavailable%0
.
Language=Chinese
不可用%0
.
Language=Taiwanese
無法使用%0
.

MessageId=4730
Severity=Success
Facility=System
SymbolicName=APPERR2_4730
Language=English
Share name   Resource                        Remark
.
Language=Polish
Udział       Zasób                           Uwaga
.
Language=Romanian
Share name   Resource                        Remark
.
Language=Russian
Share name   Resource                        Remark
.
Language=Spanish
Share name   Resource                        Remark
.
Language=Turkish
Share name   Resource                        Remark
.
Language=Chinese
共享名       资源                            注解
.
Language=Taiwanese
共用名稱     資源                            註解
.

MessageId=4731
Severity=Success
Facility=System
SymbolicName=APPERR2_4731
Language=English
Share name%0
.
Language=Polish
Nazwa udziału%0
.
Language=Romanian
Share name%0
.
Language=Russian
Share name%0
.
Language=Spanish
Share name%0
.
Language=Turkish
Share name%0
.
Language=Chinese
共享名%0
.
Language=Taiwanese
共用名稱%0
.

MessageId=4732
Severity=Success
Facility=System
SymbolicName=APPERR2_4732
Language=English
Resource%0
.
Language=Polish
Zasób%0
.
Language=Romanian
Resource%0
.
Language=Russian
Resource%0
.
Language=Spanish
Resource%0
.
Language=Turkish
Resource%0
.
Language=Chinese
资源%0
.
Language=Taiwanese
資源%0
.

MessageId=4733
Severity=Success
Facility=System
SymbolicName=APPERR2_4733
Language=English
Spooled%0
.
Language=Polish
Buforowane%0
.
Language=Romanian
Spooled%0
.
Language=Russian
Spooled%0
.
Language=Spanish
Spooled%0
.
Language=Turkish
Spooled%0
.
Language=Chinese
已后台打印%0
.
Language=Taiwanese
已多工緩衝處理%0
.

MessageId=4734
Severity=Success
Facility=System
SymbolicName=APPERR2_4734
Language=English
Permission%0
.
Language=Polish
Uprawnienie%0
.
Language=Romanian
Permission%0
.
Language=Russian
Permission%0
.
Language=Spanish
Permission%0
.
Language=Turkish
Permission%0
.
Language=Chinese
权限%0
.
Language=Taiwanese
權限%0
.

MessageId=4735
Severity=Success
Facility=System
SymbolicName=APPERR2_4735
Language=English
Maximum users%0
.
Language=Polish
Maksymalna liczba użytkowników%0
.
Language=Romanian
Maximum users%0
.
Language=Russian
Maximum users%0
.
Language=Spanish
Maximum users%0
.
Language=Turkish
Maximum users%0
.
Language=Chinese
最大用户数%0
.
Language=Taiwanese
最大使用者數%0
.

MessageId=4736
Severity=Success
Facility=System
SymbolicName=APPERR2_4736
Language=English
No limit%0
.
Language=Polish
Bez ograniczeń%0
.
Language=Romanian
No limit%0
.
Language=Russian
No limit%0
.
Language=Spanish
No limit%0
.
Language=Turkish
No limit%0
.
Language=Chinese
无限制%0
.
Language=Taiwanese
無限制%0
.

MessageId=4737
Severity=Success
Facility=System
SymbolicName=APPERR2_4737
Language=English
Users%0
.
Language=Polish
Użytkownicy%0
.
Language=Romanian
Users%0
.
Language=Russian
Users%0
.
Language=Spanish
Users%0
.
Language=Turkish
Users%0
.
Language=Chinese
用户%0
.
Language=Taiwanese
使用者%0
.

MessageId=4738
Severity=Success
Facility=System
SymbolicName=APPERR2_4738
Language=English
The share name entered may not be accessible from some MS-DOS workstations.
Are you sure you want to use this share name? %1: %0
.
Language=Polish
Wpisana nazwa udziału może nie być dostępna z niektórych stacji roboczych MS-DOS.\n
Czy na pewno chcesz użyć tej nazwy udziału? %1: %0
.
Language=Romanian
The share name entered may not be accessible from some MS-DOS workstations.
Are you sure you want to use this share name? %1: %0
.
Language=Russian
The share name entered may not be accessible from some MS-DOS workstations.
Are you sure you want to use this share name? %1: %0
.
Language=Spanish
The share name entered may not be accessible from some MS-DOS workstations.
Are you sure you want to use this share name? %1: %0
.
Language=Turkish
The share name entered may not be accessible from some MS-DOS workstations.
Are you sure you want to use this share name? %1: %0
.
Language=Chinese
某些 MS-DOS 工作站可能无法访问输入的共享名。

确实要使用此共享名吗？%1: %0
.
Language=Taiwanese
部分 MS-DOS 工作站可能無法存取輸入的共用名稱。

確定要使用此共用名稱嗎？%1: %0
.

MessageId=4739
Severity=Success
Facility=System
SymbolicName=APPERR2_4739
Language=English
Caching%0
.
Language=Polish
Buforowanie%0
.
Language=Romanian
Caching%0
.
Language=Russian
Caching%0
.
Language=Spanish
Caching%0
.
Language=Turkish
Caching%0
.
Language=Chinese
缓存%0
.
Language=Taiwanese
快取%0
.

MessageId=4740
Severity=Success
Facility=System
SymbolicName=APPERR2_4740
Language=English
ID         Path                                    User name            # Locks
.
Language=Polish
ID        Ścieżka                             Nazwa użytkownika   Liczba blokad
.
Language=Romanian
ID         Path                                    User name            # Locks
.
Language=Russian
ID         Path                                    User name            # Locks
.
Language=Spanish
ID         Path                                    User name            # Locks
.
Language=Turkish
ID         Path                                    User name            # Locks
.
Language=Chinese
ID         路径                                    用户名               锁定数
.
Language=Taiwanese
ID         路徑                                    使用者名稱           鎖定數
.

MessageId=4741
Severity=Success
Facility=System
SymbolicName=APPERR2_4741
Language=English
File ID%0
.
Language=Polish
Identyfikator pliku%0
.
Language=Romanian
File ID%0
.
Language=Russian
File ID%0
.
Language=Spanish
File ID%0
.
Language=Turkish
File ID%0
.
Language=Chinese
文件 ID%0
.
Language=Taiwanese
檔案 ID%0
.

MessageId=4742
Severity=Success
Facility=System
SymbolicName=APPERR2_4742
Language=English
Locks%0
.
Language=Polish
Blokady%0
.
Language=Romanian
Locks%0
.
Language=Russian
Locks%0
.
Language=Spanish
Locks%0
.
Language=Turkish
Locks%0
.
Language=Chinese
锁定%0
.
Language=Taiwanese
鎖定%0
.

MessageId=4743
Severity=Success
Facility=System
SymbolicName=APPERR2_4743
Language=English
Permissions%0
.
Language=Polish
Uprawnienia%0
.
Language=Romanian
Permissions%0
.
Language=Russian
Permissions%0
.
Language=Spanish
Permissions%0
.
Language=Turkish
Permissions%0
.
Language=Chinese
权限%0
.
Language=Taiwanese
權限%0
.

MessageId=4744
Severity=Success
Facility=System
SymbolicName=APPERR2_4744
Language=English
Share name%0
.
Language=Polish
Nazwa udziału%0
.
Language=Romanian
Share name%0
.
Language=Russian
Share name%0
.
Language=Spanish
Share name%0
.
Language=Turkish
Share name%0
.
Language=Chinese
共享名%0
.
Language=Taiwanese
共用名稱%0
.

MessageId=4745
Severity=Success
Facility=System
SymbolicName=APPERR2_4745
Language=English
Type%0
.
Language=Polish
Typ%0
.
Language=Romanian
Type%0
.
Language=Russian
Type%0
.
Language=Spanish
Type%0
.
Language=Turkish
Type%0
.
Language=Chinese
类型%0
.
Language=Taiwanese
類型%0
.

MessageId=4746
Severity=Success
Facility=System
SymbolicName=APPERR2_4746
Language=English
Used as%0
.
Language=Polish
Używany jako%0
.
Language=Romanian
Used as%0
.
Language=Russian
Used as%0
.
Language=Spanish
Used as%0
.
Language=Turkish
Used as%0
.
Language=Chinese
用作%0
.
Language=Taiwanese
使用為%0
.

MessageId=4747
Severity=Success
Facility=System
SymbolicName=APPERR2_4747
Language=English
Comment%0
.
Language=Polish
Komentarz%0
.
Language=Romanian
Comment%0
.
Language=Russian
Comment%0
.
Language=Spanish
Comment%0
.
Language=Turkish
Comment%0
.
Language=Chinese
注释%0
.
Language=Taiwanese
註解%0
.

MessageId=4750
Severity=Success
Facility=System
SymbolicName=APPERR2_4750
Language=English
Computer               User name            Client Type       Opens Idle time
.
Language=Polish
Komputer              Nazwa użytkownika     Klient Typ      Otwarcia Czas bezcz.
.
Language=Romanian
Computer               User name            Client Type       Opens Idle time
.
Language=Russian
Computer               User name            Client Type       Opens Idle time
.
Language=Spanish
Computer               User name            Client Type       Opens Idle time
.
Language=Turkish
Computer               User name            Client Type       Opens Idle time
.
Language=Chinese
计算机                 用户名               客户端类型        打开数 空闲时间
.
Language=Taiwanese
電腦                   使用者名稱           用戶端類型        開啟數 閒置時間
.

MessageId=4751
Severity=Success
Facility=System
SymbolicName=APPERR2_4751
Language=English
Computer%0
.
Language=Polish
Komputer%0
.
Language=Romanian
Computer%0
.
Language=Russian
Computer%0
.
Language=Spanish
Computer%0
.
Language=Turkish
Computer%0
.
Language=Chinese
计算机%0
.
Language=Taiwanese
電腦%0
.

MessageId=4752
Severity=Success
Facility=System
SymbolicName=APPERR2_4752
Language=English
Sess time%0
.
Language=Polish
Czas sesji%0
.
Language=Romanian
Sess time%0
.
Language=Russian
Sess time%0
.
Language=Spanish
Sess time%0
.
Language=Turkish
Sess time%0
.
Language=Chinese
会话时间%0
.
Language=Taiwanese
工作階段時間%0
.

MessageId=4753
Severity=Success
Facility=System
SymbolicName=APPERR2_4753
Language=English
Idle time%0
.
Language=Polish
Czas bezczynności%0
.
Language=Romanian
Idle time%0
.
Language=Russian
Idle time%0
.
Language=Spanish
Idle time%0
.
Language=Turkish
Idle time%0
.
Language=Chinese
空闲时间%0
.
Language=Taiwanese
閒置時間%0
.

MessageId=4754
Severity=Success
Facility=System
SymbolicName=APPERR2_4754
Language=English
Share name     Type     # Opens
.
Language=Polish
Nazwa udziału     Typ   # Liczba otwarć
.
Language=Romanian
Share name     Type     # Opens
.
Language=Russian
Share name     Type     # Opens
.
Language=Spanish
Share name     Type     # Opens
.
Language=Turkish
Share name     Type     # Opens
.
Language=Chinese
共享名         类型     打开数
.
Language=Taiwanese
共用名稱       類型     開啟數
.

MessageId=4755
Severity=Success
Facility=System
SymbolicName=APPERR2_4755
Language=English
Client type%0
.
Language=Polish
Typ klienta%0
.
Language=Romanian
Client type%0
.
Language=Russian
Client type%0
.
Language=Spanish
Client type%0
.
Language=Turkish
Client type%0
.
Language=Chinese
客户端类型%0
.
Language=Taiwanese
用戶端類型%0
.

MessageId=4756
Severity=Success
Facility=System
SymbolicName=APPERR2_4756
Language=English
Guest logon%0
.
Language=Polish
Logowanie jako gość%0
.
Language=Romanian
Guest logon%0
.
Language=Russian
Guest logon%0
.
Language=Spanish
Guest logon%0
.
Language=Turkish
Guest logon%0
.
Language=Chinese
来宾登录%0
.
Language=Taiwanese
來賓登入%0
.

MessageId=4770
Severity=Success
Facility=System
SymbolicName=APPERR2_4770
Language=English
Manual caching of documents%0
.
Language=Polish
Ręczne buforowanie dokumentów%0
.
Language=Romanian
Manual caching of documents%0
.
Language=Russian
Manual caching of documents%0
.
Language=Spanish
Manual caching of documents%0
.
Language=Turkish
Manual caching of documents%0
.
Language=Chinese
手动缓存文档%0
.
Language=Taiwanese
手動快取文件%0
.

MessageId=4771
Severity=Success
Facility=System
SymbolicName=APPERR2_4771
Language=English
Automatic caching of documents%0
.
Language=Polish
Automatyczne buforowanie dokumentów%0
.
Language=Romanian
Automatic caching of documents%0
.
Language=Russian
Automatic caching of documents%0
.
Language=Spanish
Automatic caching of documents%0
.
Language=Turkish
Automatic caching of documents%0
.
Language=Chinese
自动缓存文档%0
.
Language=Taiwanese
自動快取文件%0
.

MessageId=4772
Severity=Success
Facility=System
SymbolicName=APPERR2_4772
Language=English
Automatic caching of programs and documents%0
.
Language=Polish
Automatyczne buforowanie programów i dokumentów%0
.
Language=Romanian
Automatic caching of programs and documents%0
.
Language=Russian
Automatic caching of programs and documents%0
.
Language=Spanish
Automatic caching of programs and documents%0
.
Language=Turkish
Automatic caching of programs and documents%0
.
Language=Chinese
自动缓存程序和文档%0
.
Language=Taiwanese
自動快取程式與文件%0
.

MessageId=4773
Severity=Success
Facility=System
SymbolicName=APPERR2_4773
Language=English
Manual caching of documents with BranchCache enabled%0
.
Language=Polish
Manual caching of documents with BranchCache enabled%0
.
Language=Romanian
Manual caching of documents with BranchCache enabled%0
.
Language=Russian
Manual caching of documents with BranchCache enabled%0
.
Language=Spanish
Manual caching of documents with BranchCache enabled%0
.
Language=Turkish
Manual caching of documents with BranchCache enabled%0
.
Language=Chinese
Manual caching of documents with BranchCache enabled%0
.
Language=Taiwanese
Manual caching of documents with BranchCache enabled%0
.

MessageId=4774
Severity=Success
Facility=System
SymbolicName=APPERR2_4774
Language=English
Caching disabled%0
.
Language=Polish
Buforowanie wyłączone%0
.
Language=Romanian
Caching disabled%0
.
Language=Russian
Caching disabled%0
.
Language=Spanish
Caching disabled%0
.
Language=Turkish
Caching disabled%0
.
Language=Chinese
缓存已禁用%0
.
Language=Taiwanese
已停用快取%0
.

MessageId=4775
Severity=Success
Facility=System
SymbolicName=APPERR2_4775
Language=English
Automatic%0
.
Language=Polish
Automatic%0
.
Language=Romanian
Automatic%0
.
Language=Russian
Automatic%0
.
Language=Spanish
Automatic%0
.
Language=Turkish
Automatic%0
.
Language=Chinese
自动%0
.
Language=Taiwanese
自動%0
.

MessageId=4776
Severity=Success
Facility=System
SymbolicName=APPERR2_4776
Language=English
Manual%0
.
Language=Polish
Manual%0
.
Language=Romanian
Manual%0
.
Language=Russian
Manual%0
.
Language=Spanish
Manual%0
.
Language=Turkish
Manual%0
.
Language=Chinese
手动%0
.
Language=Taiwanese
手動%0
.

MessageId=4777
Severity=Success
Facility=System
SymbolicName=APPERR2_4777
Language=English
Documents%0
.
Language=Polish
Documents%0
.
Language=Romanian
Documents%0
.
Language=Russian
Documents%0
.
Language=Spanish
Documents%0
.
Language=Turkish
Documents%0
.
Language=Chinese
文档%0
.
Language=Taiwanese
文件%0
.

MessageId=4778
Severity=Success
Facility=System
SymbolicName=APPERR2_4778
Language=English
Programs%0
.
Language=Polish
Programs%0
.
Language=Romanian
Programs%0
.
Language=Russian
Programs%0
.
Language=Spanish
Programs%0
.
Language=Turkish
Programs%0
.
Language=Chinese
程序%0
.
Language=Taiwanese
程式%0
.

MessageId=4779
Severity=Success
Facility=System
Language=English
BranchCache%0
.
Language=Polish
BranchCache%0
.
Language=Romanian
BranchCache%0
.
Language=Russian
BranchCache%0
.
Language=Spanish
BranchCache%0
.
Language=Turkish
BranchCache%0
.
Language=Chinese
BranchCache%0
.
Language=Taiwanese
BranchCache%0
.

MessageId=4780
Severity=Success
Facility=System
Language=English
None%0
.
Language=Polish
None%0
.
Language=Romanian
None%0
.
Language=Russian
None%0
.
Language=Spanish
None%0
.
Language=Turkish
None%0
.
Language=Chinese
None%0
.
Language=Taiwanese
None%0
.

MessageId=4800
Severity=Success
Facility=System
SymbolicName=APPERR2_4800
Language=English
Name%0
.
Language=Polish
Nazwa%0
.
Language=Romanian
Name%0
.
Language=Russian
Name%0
.
Language=Spanish
Name%0
.
Language=Turkish
Name%0
.
Language=Chinese
名称%0
.
Language=Taiwanese
名稱%0
.

MessageId=4801
Severity=Success
Facility=System
SymbolicName=APPERR2_4801
Language=English
Forwarded to%0
.
Language=Polish
Przekazane do%0
.
Language=Romanian
Forwarded to%0
.
Language=Russian
Forwarded to%0
.
Language=Spanish
Forwarded to%0
.
Language=Turkish
Forwarded to%0
.
Language=Chinese
已转发到%0
.
Language=Taiwanese
已轉寄至%0
.

MessageId=4802
Severity=Success
Facility=System
SymbolicName=APPERR2_4802
Language=English
Forwarded to you from%0
.
Language=Polish
Przekazane do Ciebie z%0
.
Language=Romanian
Forwarded to you from%0
.
Language=Russian
Forwarded to you from%0
.
Language=Spanish
Forwarded to you from%0
.
Language=Turkish
Forwarded to you from%0
.
Language=Chinese
转发给您，来自%0
.
Language=Taiwanese
轉寄給您，來自%0
.

MessageId=4803
Severity=Success
Facility=System
SymbolicName=APPERR2_4803
Language=English
Users of this server%0
.
Language=Polish
Użytkownicy tego serwera%0
.
Language=Romanian
Users of this server%0
.
Language=Russian
Users of this server%0
.
Language=Spanish
Users of this server%0
.
Language=Turkish
Users of this server%0
.
Language=Chinese
此服务器的用户%0
.
Language=Taiwanese
這部伺服器的使用者%0
.

MessageId=4804
Severity=Success
Facility=System
SymbolicName=APPERR2_4804
Language=English
Net Send has been interrupted by a Ctrl+Break from the user.
.
Language=Polish
Operacja Net Send została przerwana przez użytkownika w wyniku naciśnięcia klawiszy Ctrl+Break.
.
Language=Romanian
Net Send has been interrupted by a Ctrl+Break from the user.
.
Language=Russian
Net Send has been interrupted by a Ctrl+Break from the user.
.
Language=Spanish
Net Send has been interrupted by a Ctrl+Break from the user.
.
Language=Turkish
Net Send has been interrupted by a Ctrl+Break from the user.
.
Language=Chinese
用户按 Ctrl+Break 中断了 Net Send。
.
Language=Taiwanese
使用者按 Ctrl+Break 中斷了 Net Send。
.

MessageId=4810
Severity=Success
Facility=System
SymbolicName=APPERR2_4810
Language=English
Name                         Job #      Size            Status
.
Language=Polish
Nazwa                   Numer zadania  Rozmiar           Stan
.
Language=Romanian
Name                         Job #      Size            Status
.
Language=Russian
Name                         Job #      Size            Status
.
Language=Spanish
Name                         Job #      Size            Status
.
Language=Turkish
Name                         Job #      Size            Status
.
Language=Chinese
名称                         作业号     大小            状态
.
Language=Taiwanese
名稱                         工作編號   大小            狀態
.

MessageId=4811
Severity=Success
Facility=System
SymbolicName=APPERR2_4811
Language=English
jobs%0
.
Language=Polish
zadania%0
.
Language=Romanian
jobs%0
.
Language=Russian
jobs%0
.
Language=Spanish
jobs%0
.
Language=Turkish
jobs%0
.
Language=Chinese
个作业%0
.
Language=Taiwanese
個工作%0
.

MessageId=4812
Severity=Success
Facility=System
SymbolicName=APPERR2_4812
Language=English
Print%0
.
Language=Polish
Wydruk%0
.
Language=Romanian
Print%0
.
Language=Russian
Print%0
.
Language=Spanish
Print%0
.
Language=Turkish
Print%0
.
Language=Chinese
打印%0
.
Language=Taiwanese
列印%0
.

MessageId=4813
Severity=Success
Facility=System
SymbolicName=APPERR2_4813
Language=English
Name%0
.
Language=Polish
Nazwa%0
.
Language=Romanian
Name%0
.
Language=Russian
Name%0
.
Language=Spanish
Name%0
.
Language=Turkish
Name%0
.
Language=Chinese
名称%0
.
Language=Taiwanese
名稱%0
.

MessageId=4814
Severity=Success
Facility=System
SymbolicName=APPERR2_4814
Language=English
Job #%0
.
Language=Polish
Zadanie nr%0
.
Language=Romanian
Job #%0
.
Language=Russian
Job #%0
.
Language=Spanish
Job #%0
.
Language=Turkish
Job #%0
.
Language=Chinese
作业号%0
.
Language=Taiwanese
工作編號%0
.

MessageId=4815
Severity=Success
Facility=System
SymbolicName=APPERR2_4815
Language=English
Size%0
.
Language=Polish
Rozmiar%0
.
Language=Romanian
Size%0
.
Language=Russian
Size%0
.
Language=Spanish
Size%0
.
Language=Turkish
Size%0
.
Language=Chinese
大小%0
.
Language=Taiwanese
大小%0
.

MessageId=4816
Severity=Success
Facility=System
SymbolicName=APPERR2_4816
Language=English
Status%0
.
Language=Polish
Stan%0
.
Language=Romanian
Status%0
.
Language=Russian
Status%0
.
Language=Spanish
Status%0
.
Language=Turkish
Status%0
.
Language=Chinese
状态%0
.
Language=Taiwanese
狀態%0
.

MessageId=4817
Severity=Success
Facility=System
SymbolicName=APPERR2_4817
Language=English
Separator file%0
.
Language=Polish
Plik separatora%0
.
Language=Romanian
Separator file%0
.
Language=Russian
Separator file%0
.
Language=Spanish
Separator file%0
.
Language=Turkish
Separator file%0
.
Language=Chinese
分隔文件%0
.
Language=Taiwanese
分隔檔案%0
.

MessageId=4818
Severity=Success
Facility=System
SymbolicName=APPERR2_4818
Language=English
Comment%0
.
Language=Polish
Komentarz%0
.
Language=Romanian
Comment%0
.
Language=Russian
Comment%0
.
Language=Spanish
Comment%0
.
Language=Turkish
Comment%0
.
Language=Chinese
注释%0
.
Language=Taiwanese
註解%0
.

MessageId=4819
Severity=Success
Facility=System
SymbolicName=APPERR2_4819
Language=English
Priority%0
.
Language=Polish
Priorytet%0
.
Language=Romanian
Priority%0
.
Language=Russian
Priority%0
.
Language=Spanish
Priority%0
.
Language=Turkish
Priority%0
.
Language=Chinese
优先级%0
.
Language=Taiwanese
優先順序%0
.

MessageId=4820
Severity=Success
Facility=System
SymbolicName=APPERR2_4820
Language=English
Print after%0
.
Language=Polish
Drukowanie po%0
.
Language=Romanian
Print after%0
.
Language=Russian
Print after%0
.
Language=Spanish
Print after%0
.
Language=Turkish
Print after%0
.
Language=Chinese
在此时间后打印%0
.
Language=Taiwanese
在此時間之後列印%0
.

MessageId=4821
Severity=Success
Facility=System
SymbolicName=APPERR2_4821
Language=English
Print until%0
.
Language=Polish
Drukowanie do%0
.
Language=Romanian
Print until%0
.
Language=Russian
Print until%0
.
Language=Spanish
Print until%0
.
Language=Turkish
Print until%0
.
Language=Chinese
在此时间前打印%0
.
Language=Taiwanese
在此時間之前列印%0
.

MessageId=4822
Severity=Success
Facility=System
SymbolicName=APPERR2_4822
Language=English
Print processor%0
.
Language=Polish
Procesor wydruku%0
.
Language=Romanian
Print processor%0
.
Language=Russian
Print processor%0
.
Language=Spanish
Print processor%0
.
Language=Turkish
Print processor%0
.
Language=Chinese
打印处理器%0
.
Language=Taiwanese
列印處理器%0
.

MessageId=4823
Severity=Success
Facility=System
SymbolicName=APPERR2_4823
Language=English
Additional info%0
.
Language=Polish
Informacje dodatkowe%0
.
Language=Romanian
Additional info%0
.
Language=Russian
Additional info%0
.
Language=Spanish
Additional info%0
.
Language=Turkish
Additional info%0
.
Language=Chinese
附加信息%0
.
Language=Taiwanese
其他資訊%0
.

MessageId=4824
Severity=Success
Facility=System
SymbolicName=APPERR2_4824
Language=English
Parameters%0
.
Language=Polish
Parametry%0
.
Language=Romanian
Parameters%0
.
Language=Russian
Parameters%0
.
Language=Spanish
Parameters%0
.
Language=Turkish
Parameters%0
.
Language=Chinese
参数%0
.
Language=Taiwanese
參數%0
.

MessageId=4825
Severity=Success
Facility=System
SymbolicName=APPERR2_4825
Language=English
Print Devices%0
.
Language=Polish
Urządzenia drukujące%0
.
Language=Romanian
Print Devices%0
.
Language=Russian
Print Devices%0
.
Language=Spanish
Print Devices%0
.
Language=Turkish
Print Devices%0
.
Language=Chinese
打印设备%0
.
Language=Taiwanese
列印裝置%0
.

MessageId=4826
Severity=Success
Facility=System
SymbolicName=APPERR2_4826
Language=English
Printer Active%0
.
Language=Polish
Drukarka aktywna%0
.
Language=Romanian
Printer Active%0
.
Language=Russian
Printer Active%0
.
Language=Spanish
Printer Active%0
.
Language=Turkish
Printer Active%0
.
Language=Chinese
打印机处于活动状态%0
.
Language=Taiwanese
印表機使用中%0
.

MessageId=4827
Severity=Success
Facility=System
SymbolicName=APPERR2_4827
Language=English
Printer held%0
.
Language=Polish
Drukarka przetrzymywana%0
.
Language=Romanian
Printer held%0
.
Language=Russian
Printer held%0
.
Language=Spanish
Printer held%0
.
Language=Turkish
Printer held%0
.
Language=Chinese
打印机已保留%0
.
Language=Taiwanese
印表機已保留%0
.

MessageId=4828
Severity=Success
Facility=System
SymbolicName=APPERR2_4828
Language=English
Printer error%0
.
Language=Polish
Błąd drukarki%0
.
Language=Romanian
Printer error%0
.
Language=Russian
Printer error%0
.
Language=Spanish
Printer error%0
.
Language=Turkish
Printer error%0
.
Language=Chinese
打印机错误%0
.
Language=Taiwanese
印表機錯誤%0
.

MessageId=4829
Severity=Success
Facility=System
SymbolicName=APPERR2_4829
Language=English
Printer being deleted%0
.
Language=Polish
Drukarka jest właśnie usuwana%0
.
Language=Romanian
Printer being deleted%0
.
Language=Russian
Printer being deleted%0
.
Language=Spanish
Printer being deleted%0
.
Language=Turkish
Printer being deleted%0
.
Language=Chinese
正在删除打印机%0
.
Language=Taiwanese
正在刪除印表機%0
.

MessageId=4830
Severity=Success
Facility=System
SymbolicName=APPERR2_4830
Language=English
Printer status unknown%0
.
Language=Polish
Stan drukarki jest nieznany%0
.
Language=Romanian
Printer status unknown%0
.
Language=Russian
Printer status unknown%0
.
Language=Spanish
Printer status unknown%0
.
Language=Turkish
Printer status unknown%0
.
Language=Chinese
打印机状态未知%0
.
Language=Taiwanese
印表機狀態不明%0
.

MessageId=4840
Severity=Success
Facility=System
SymbolicName=APPERR2_4840
Language=English
Held until %1%0
.
Language=Polish
Przetrzymywane do %1%0
.
Language=Romanian
Held until %1%0
.
Language=Russian
Held until %1%0
.
Language=Spanish
Held until %1%0
.
Language=Turkish
Held until %1%0
.
Language=Chinese
保留至 %1%0
.
Language=Taiwanese
保留至 %1%0
.

MessageId=4841
Severity=Success
Facility=System
SymbolicName=APPERR2_4841
Language=English
Job #%0
.
Language=Polish
Zadanie nr%0
.
Language=Romanian
Job #%0
.
Language=Russian
Job #%0
.
Language=Spanish
Job #%0
.
Language=Turkish
Job #%0
.
Language=Chinese
作业号%0
.
Language=Taiwanese
工作編號%0
.

MessageId=4842
Severity=Success
Facility=System
SymbolicName=APPERR2_4842
Language=English
Submitting user%0
.
Language=Polish
Przesyłanie danych użytkownika%0
.
Language=Romanian
Submitting user%0
.
Language=Russian
Submitting user%0
.
Language=Spanish
Submitting user%0
.
Language=Turkish
Submitting user%0
.
Language=Chinese
提交用户%0
.
Language=Taiwanese
提交使用者%0
.

MessageId=4843
Severity=Success
Facility=System
SymbolicName=APPERR2_4843
Language=English
Notify%0
.
Language=Polish
Powiadom%0
.
Language=Romanian
Notify%0
.
Language=Russian
Notify%0
.
Language=Spanish
Notify%0
.
Language=Turkish
Notify%0
.
Language=Chinese
通知%0
.
Language=Taiwanese
通知%0
.

MessageId=4844
Severity=Success
Facility=System
SymbolicName=APPERR2_4844
Language=English
Job data type%0
.
Language=Polish
Typ danych zadania%0
.
Language=Romanian
Job data type%0
.
Language=Russian
Job data type%0
.
Language=Spanish
Job data type%0
.
Language=Turkish
Job data type%0
.
Language=Chinese
作业数据类型%0
.
Language=Taiwanese
工作資料類型%0
.

MessageId=4845
Severity=Success
Facility=System
SymbolicName=APPERR2_4845
Language=English
Job parameters%0
.
Language=Polish
Parametry zadania%0
.
Language=Romanian
Job parameters%0
.
Language=Russian
Job parameters%0
.
Language=Spanish
Job parameters%0
.
Language=Turkish
Job parameters%0
.
Language=Chinese
作业参数%0
.
Language=Taiwanese
工作參數%0
.

MessageId=4846
Severity=Success
Facility=System
SymbolicName=APPERR2_4846
Language=English
Waiting%0
.
Language=Polish
Oczekiwanie%0
.
Language=Romanian
Waiting%0
.
Language=Russian
Waiting%0
.
Language=Spanish
Waiting%0
.
Language=Turkish
Waiting%0
.
Language=Chinese
正在等待%0
.
Language=Taiwanese
等待中%0
.

MessageId=4847
Severity=Success
Facility=System
SymbolicName=APPERR2_4847
Language=English
Held in queue%0
.
Language=Polish
Przetrzymywane w kolejce%0
.
Language=Romanian
Held in queue%0
.
Language=Russian
Held in queue%0
.
Language=Spanish
Held in queue%0
.
Language=Turkish
Held in queue%0
.
Language=Chinese
在队列中保留%0
.
Language=Taiwanese
在佇列中保留%0
.

MessageId=4848
Severity=Success
Facility=System
SymbolicName=APPERR2_4848
Language=English
Spooling%0
.
Language=Polish
Buforowanie%0
.
Language=Romanian
Spooling%0
.
Language=Russian
Spooling%0
.
Language=Spanish
Spooling%0
.
Language=Turkish
Spooling%0
.
Language=Chinese
正在后台打印%0
.
Language=Taiwanese
正在多工緩衝處理%0
.

MessageId=4849
Severity=Success
Facility=System
SymbolicName=APPERR2_4849
Language=English
Paused%0
.
Language=Polish
Wstrzymane%0
.
Language=Romanian
Paused%0
.
Language=Russian
Paused%0
.
Language=Spanish
Paused%0
.
Language=Turkish
Paused%0
.
Language=Chinese
已暂停%0
.
Language=Taiwanese
已暫停%0
.

MessageId=4850
Severity=Success
Facility=System
SymbolicName=APPERR2_4850
Language=English
Offline%0
.
Language=Polish
Offline%0
.
Language=Romanian
Offline%0
.
Language=Russian
Offline%0
.
Language=Spanish
Offline%0
.
Language=Turkish
Offline%0
.
Language=Chinese
脱机%0
.
Language=Taiwanese
離線%0
.

MessageId=4851
Severity=Success
Facility=System
SymbolicName=APPERR2_4851
Language=English
Error%0
.
Language=Polish
Błąd%0
.
Language=Romanian
Error%0
.
Language=Russian
Error%0
.
Language=Spanish
Error%0
.
Language=Turkish
Error%0
.
Language=Chinese
错误%0
.
Language=Taiwanese
錯誤%0
.

MessageId=4852
Severity=Success
Facility=System
SymbolicName=APPERR2_4852
Language=English
Out of paper%0
.
Language=Polish
Brak papieru%0
.
Language=Romanian
Out of paper%0
.
Language=Russian
Out of paper%0
.
Language=Spanish
Out of paper%0
.
Language=Turkish
Out of paper%0
.
Language=Chinese
缺纸%0
.
Language=Taiwanese
缺紙%0
.

MessageId=4853
Severity=Success
Facility=System
SymbolicName=APPERR2_4853
Language=English
Intervention required%0
.
Language=Polish
Potrzebna interwencja%0
.
Language=Romanian
Intervention required%0
.
Language=Russian
Intervention required%0
.
Language=Spanish
Intervention required%0
.
Language=Turkish
Intervention required%0
.
Language=Chinese
需要人工干预%0
.
Language=Taiwanese
需要使用者介入%0
.

MessageId=4854
Severity=Success
Facility=System
SymbolicName=APPERR2_4854
Language=English
Printing%0
.
Language=Polish
Drukowanie%0
.
Language=Romanian
Printing%0
.
Language=Russian
Printing%0
.
Language=Spanish
Printing%0
.
Language=Turkish
Printing%0
.
Language=Chinese
正在打印%0
.
Language=Taiwanese
正在列印%0
.

MessageId=4855
Severity=Success
Facility=System
SymbolicName=APPERR2_4855
Language=English
on %0
.
Language=Polish
na %0
.
Language=Romanian
on %0
.
Language=Russian
on %0
.
Language=Spanish
on %0
.
Language=Turkish
on %0
.
Language=Chinese
on %0
.
Language=Taiwanese
on %0
.

MessageId=4856
Severity=Success
Facility=System
SymbolicName=APPERR2_4856
Language=English
Paused on %1%0
.
Language=Polish
Wstrzymano na %1%0
.
Language=Romanian
Paused on %1%0
.
Language=Russian
Paused on %1%0
.
Language=Spanish
Paused on %1%0
.
Language=Turkish
Paused on %1%0
.
Language=Chinese
在 %1 上已暂停%0
.
Language=Taiwanese
已在 %1 上暫停%0
.

MessageId=4857
Severity=Success
Facility=System
SymbolicName=APPERR2_4857
Language=English
Offline on %1%0
.
Language=Polish
Offline na %1%0
.
Language=Romanian
Offline on %1%0
.
Language=Russian
Offline on %1%0
.
Language=Spanish
Offline on %1%0
.
Language=Turkish
Offline on %1%0
.
Language=Chinese
在 %1 上脱机%0
.
Language=Taiwanese
在 %1 上離線%0
.

MessageId=4858
Severity=Success
Facility=System
SymbolicName=APPERR2_4858
Language=English
Error on%1%0
.
Language=Polish
Błąd na%1%0
.
Language=Romanian
Error on%1%0
.
Language=Russian
Error on%1%0
.
Language=Spanish
Error on%1%0
.
Language=Turkish
Error on%1%0
.
Language=Chinese
在 %1 上出错%0
.
Language=Taiwanese
在 %1 上發生錯誤%0
.

MessageId=4859
Severity=Success
Facility=System
SymbolicName=APPERR2_4859
Language=English
Out of Paper on %1%0
.
Language=Polish
Brak papieru na %1%0
.
Language=Romanian
Out of Paper on %1%0
.
Language=Russian
Out of Paper on %1%0
.
Language=Spanish
Out of Paper on %1%0
.
Language=Turkish
Out of Paper on %1%0
.
Language=Chinese
在 %1 上缺纸%0
.
Language=Taiwanese
在 %1 上缺紙%0
.

MessageId=4860
Severity=Success
Facility=System
SymbolicName=APPERR2_4860
Language=English
Check printer on %1%0
.
Language=Polish
Sprawdź drukarkę na %1%0
.
Language=Romanian
Check printer on %1%0
.
Language=Russian
Check printer on %1%0
.
Language=Spanish
Check printer on %1%0
.
Language=Turkish
Check printer on %1%0
.
Language=Chinese
请检查 %1 上的打印机%0
.
Language=Taiwanese
請檢查 %1 上的印表機%0
.

MessageId=4861
Severity=Success
Facility=System
SymbolicName=APPERR2_4861
Language=English
Printing on %1%0
.
Language=Polish
Drukowanie na %1%0
.
Language=Romanian
Printing on %1%0
.
Language=Russian
Printing on %1%0
.
Language=Spanish
Printing on %1%0
.
Language=Turkish
Printing on %1%0
.
Language=Chinese
正在 %1 上打印%0
.
Language=Taiwanese
正在 %1 上列印%0
.

MessageId=4862
Severity=Success
Facility=System
SymbolicName=APPERR2_4862
Language=English
Driver%0
.
Language=Polish
Sterownik%0
.
Language=Romanian
Driver%0
.
Language=Russian
Driver%0
.
Language=Spanish
Driver%0
.
Language=Turkish
Driver%0
.
Language=Chinese
驱动程序%0
.
Language=Taiwanese
驅動程式%0
.

MessageId=4930
Severity=Success
Facility=System
SymbolicName=APPERR2_4930
Language=English
User name              Type                 Date%0
.
Language=Polish
Nazwa użytkownika              Typ                 Data%0
.
Language=Romanian
User name              Type                 Date%0
.
Language=Russian
User name              Type                 Date%0
.
Language=Spanish
User name              Type                 Date%0
.
Language=Turkish
User name              Type                 Date%0
.
Language=Chinese
用户名                 类型                 日期%0
.
Language=Taiwanese
使用者名稱             類型                 日期%0
.

MessageId=4931
Severity=Success
Facility=System
SymbolicName=APPERR2_4931
Language=English
Lockout%0
.
Language=Polish
Blokada%0
.
Language=Romanian
Lockout%0
.
Language=Russian
Lockout%0
.
Language=Spanish
Lockout%0
.
Language=Turkish
Lockout%0
.
Language=Chinese
锁定%0
.
Language=Taiwanese
鎖定%0
.

MessageId=4932
Severity=Success
Facility=System
SymbolicName=APPERR2_4932
Language=English
Service%0
.
Language=Polish
Usługa%0
.
Language=Romanian
Service%0
.
Language=Russian
Service%0
.
Language=Spanish
Service%0
.
Language=Turkish
Service%0
.
Language=Chinese
服务%0
.
Language=Taiwanese
服務%0
.

MessageId=4933
Severity=Success
Facility=System
SymbolicName=APPERR2_4933
Language=English
Server%0
.
Language=Polish
Serwer%0
.
Language=Romanian
Server%0
.
Language=Russian
Server%0
.
Language=Spanish
Server%0
.
Language=Turkish
Server%0
.
Language=Chinese
服务器%0
.
Language=Taiwanese
伺服器%0
.

MessageId=4934
Severity=Success
Facility=System
SymbolicName=APPERR2_4934
Language=English
Server started%0
.
Language=Polish
Serwer został uruchomiony%0
.
Language=Romanian
Server started%0
.
Language=Russian
Server started%0
.
Language=Spanish
Server started%0
.
Language=Turkish
Server started%0
.
Language=Chinese
服务器已启动%0
.
Language=Taiwanese
伺服器已啟動%0
.

MessageId=4935
Severity=Success
Facility=System
SymbolicName=APPERR2_4935
Language=English
Server paused%0
.
Language=Polish
Serwer został wstrzymany%0
.
Language=Romanian
Server paused%0
.
Language=Russian
Server paused%0
.
Language=Spanish
Server paused%0
.
Language=Turkish
Server paused%0
.
Language=Chinese
服务器已暂停%0
.
Language=Taiwanese
伺服器已暫停%0
.

MessageId=4936
Severity=Success
Facility=System
SymbolicName=APPERR2_4936
Language=English
Server continued%0
.
Language=Polish
Działanie serwera jest kontynuowane%0
.
Language=Romanian
Server continued%0
.
Language=Russian
Server continued%0
.
Language=Spanish
Server continued%0
.
Language=Turkish
Server continued%0
.
Language=Chinese
服务器已继续%0
.
Language=Taiwanese
伺服器已繼續%0
.

MessageId=4937
Severity=Success
Facility=System
SymbolicName=APPERR2_4937
Language=English
Server stopped%0
.
Language=Polish
Serwer został zatrzymany%0
.
Language=Romanian
Server stopped%0
.
Language=Russian
Server stopped%0
.
Language=Spanish
Server stopped%0
.
Language=Turkish
Server stopped%0
.
Language=Chinese
服务器已停止%0
.
Language=Taiwanese
伺服器已停止%0
.

MessageId=4938
Severity=Success
Facility=System
SymbolicName=APPERR2_4938
Language=English
Session%0
.
Language=Polish
Sesja%0
.
Language=Romanian
Session%0
.
Language=Russian
Session%0
.
Language=Spanish
Session%0
.
Language=Turkish
Session%0
.
Language=Chinese
会话%0
.
Language=Taiwanese
工作階段%0
.

MessageId=4939
Severity=Success
Facility=System
SymbolicName=APPERR2_4939
Language=English
Logon Guest%0
.
Language=Polish
Logowanie jako gość%0
.
Language=Romanian
Logon Guest%0
.
Language=Russian
Logon Guest%0
.
Language=Spanish
Logon Guest%0
.
Language=Turkish
Logon Guest%0
.
Language=Chinese
来宾登录%0
.
Language=Taiwanese
訪客登入%0
.

MessageId=4940
Severity=Success
Facility=System
SymbolicName=APPERR2_4940
Language=English
Logon User%0
.
Language=Polish
Logowanie jako użytkownik%0
.
Language=Romanian
Logon User%0
.
Language=Russian
Logon User%0
.
Language=Spanish
Logon User%0
.
Language=Turkish
Logon User%0
.
Language=Chinese
用户登录%0
.
Language=Taiwanese
使用者登入%0
.

MessageId=4941
Severity=Success
Facility=System
SymbolicName=APPERR2_4941
Language=English
Logon Administrator%0
.
Language=Polish
Administrator logowania%0
.
Language=Romanian
Logon Administrator%0
.
Language=Russian
Logon Administrator%0
.
Language=Spanish
Logon Administrator%0
.
Language=Turkish
Logon Administrator%0
.
Language=Chinese
管理员登录%0
.
Language=Taiwanese
系統管理員登入%0
.

MessageId=4942
Severity=Success
Facility=System
SymbolicName=APPERR2_4942
Language=English
Logoff normal%0
.
Language=Polish
Wylogowanie normalne%0
.
Language=Romanian
Logoff normal%0
.
Language=Russian
Logoff normal%0
.
Language=Spanish
Logoff normal%0
.
Language=Turkish
Logoff normal%0
.
Language=Chinese
正常注销%0
.
Language=Taiwanese
正常登出%0
.

MessageId=4943
Severity=Success
Facility=System
SymbolicName=APPERR2_4943
Language=English
Logon%0
.
Language=Polish
Logowanie%0
.
Language=Romanian
Logon%0
.
Language=Russian
Logon%0
.
Language=Spanish
Logon%0
.
Language=Turkish
Logon%0
.
Language=Chinese
登录%0
.
Language=Taiwanese
登入%0
.

MessageId=4944
Severity=Success
Facility=System
SymbolicName=APPERR2_4944
Language=English
Logoff error%0
.
Language=Polish
Błąd wylogowywania%0
.
Language=Romanian
Logoff error%0
.
Language=Russian
Logoff error%0
.
Language=Spanish
Logoff error%0
.
Language=Turkish
Logoff error%0
.
Language=Chinese
注销错误%0
.
Language=Taiwanese
登出錯誤%0
.

MessageId=4945
Severity=Success
Facility=System
SymbolicName=APPERR2_4945
Language=English
Logoff auto-disconnect%0
.
Language=Polish
Wylogowanie - rozłączanie automatyczne%0
.
Language=Romanian
Logoff auto-disconnect%0
.
Language=Russian
Logoff auto-disconnect%0
.
Language=Spanish
Logoff auto-disconnect%0
.
Language=Turkish
Logoff auto-disconnect%0
.
Language=Chinese
自动断开连接注销%0
.
Language=Taiwanese
自動中斷連線登出%0
.

MessageId=4946
Severity=Success
Facility=System
SymbolicName=APPERR2_4946
Language=English
Logoff administrator-disconnect%0
.
Language=Polish
Wylogowanie - rozłączanie przez administratora%0
.
Language=Romanian
Logoff administrator-disconnect%0
.
Language=Russian
Logoff administrator-disconnect%0
.
Language=Spanish
Logoff administrator-disconnect%0
.
Language=Turkish
Logoff administrator-disconnect%0
.
Language=Chinese
管理员断开连接注销%0
.
Language=Taiwanese
系統管理員中斷連線登出%0
.

MessageId=4947
Severity=Success
Facility=System
SymbolicName=APPERR2_4947
Language=English
Logoff forced by logon restrictions%0
.
Language=Polish
Wylogowanie wymuszone przez ograniczenia logowania%0
.
Language=Romanian
Logoff forced by logon restrictions%0
.
Language=Russian
Logoff forced by logon restrictions%0
.
Language=Spanish
Logoff forced by logon restrictions%0
.
Language=Turkish
Logoff forced by logon restrictions%0
.
Language=Chinese
因登录限制而被强制注销%0
.
Language=Taiwanese
因登入限制而被強制登出%0
.

MessageId=4948
Severity=Success
Facility=System
SymbolicName=APPERR2_4948
Language=English
Service%0
.
Language=Polish
Usługa%0
.
Language=Romanian
Service%0
.
Language=Russian
Service%0
.
Language=Spanish
Service%0
.
Language=Turkish
Service%0
.
Language=Chinese
服务%0
.
Language=Taiwanese
服務%0
.

MessageId=4949
Severity=Success
Facility=System
SymbolicName=APPERR2_4949
Language=English
%1 Installed%0
.
Language=Polish
%1 Zainstalowano%0
.
Language=Romanian
%1 Installed%0
.
Language=Russian
%1 Installed%0
.
Language=Spanish
%1 Installed%0
.
Language=Turkish
%1 Installed%0
.
Language=Chinese
%1 已安装%0
.
Language=Taiwanese
%1 已安裝%0
.

MessageId=4950
Severity=Success
Facility=System
SymbolicName=APPERR2_4950
Language=English
%1 Install Pending%0
.
Language=Polish
Oczekiwanie na instalację %1 %0
.
Language=Romanian
%1 Install Pending%0
.
Language=Russian
%1 Install Pending%0
.
Language=Spanish
%1 Install Pending%0
.
Language=Turkish
%1 Install Pending%0
.
Language=Chinese
%1 安装挂起%0
.
Language=Taiwanese
%1 安裝擱置%0
.

MessageId=4951
Severity=Success
Facility=System
SymbolicName=APPERR2_4951
Language=English
%1 Paused%0
.
Language=Polish
Wstrzymano %1 %0
.
Language=Romanian
%1 Paused%0
.
Language=Russian
%1 Paused%0
.
Language=Spanish
%1 Paused%0
.
Language=Turkish
%1 Paused%0
.
Language=Chinese
%1 已暂停%0
.
Language=Taiwanese
%1 已暫停%0
.

MessageId=4952
Severity=Success
Facility=System
SymbolicName=APPERR2_4952
Language=English
%1 Pause Pending%0
.
Language=Polish
Oczekiwanie na wstrzymanie %1%0
.
Language=Romanian
%1 Pause Pending%0
.
Language=Russian
%1 Pause Pending%0
.
Language=Spanish
%1 Pause Pending%0
.
Language=Turkish
%1 Pause Pending%0
.
Language=Chinese
%1 暂停挂起%0
.
Language=Taiwanese
%1 暫停擱置%0
.

MessageId=4953
Severity=Success
Facility=System
SymbolicName=APPERR2_4953
Language=English
%1 Continued%0
.
Language=Polish
Operacja jest kontynuowana %1%0
.
Language=Romanian
%1 Continued%0
.
Language=Russian
%1 Continued%0
.
Language=Spanish
%1 Continued%0
.
Language=Turkish
%1 Continued%0
.
Language=Chinese
%1 已继续%0
.
Language=Taiwanese
%1 已繼續%0
.

MessageId=4954
Severity=Success
Facility=System
SymbolicName=APPERR2_4954
Language=English
%1 Continue Pending%0
.
Language=Polish
Oczekiwanie na kontynuację %1%0
.
Language=Romanian
%1 Continue Pending%0
.
Language=Russian
%1 Continue Pending%0
.
Language=Spanish
%1 Continue Pending%0
.
Language=Turkish
%1 Continue Pending%0
.
Language=Chinese
%1 继续挂起%0
.
Language=Taiwanese
%1 繼續擱置%0
.

MessageId=4955
Severity=Success
Facility=System
SymbolicName=APPERR2_4955
Language=English
%1 Stopped%0
.
Language=Polish
Zatrzymano %1%0
.
Language=Romanian
%1 Stopped%0
.
Language=Russian
%1 Stopped%0
.
Language=Spanish
%1 Stopped%0
.
Language=Turkish
%1 Stopped%0
.
Language=Chinese
%1 已停止%0
.
Language=Taiwanese
%1 已停止%0
.

MessageId=4956
Severity=Success
Facility=System
SymbolicName=APPERR2_4956
Language=English
%1 Stop Pending%0
.
Language=Polish
Oczekiwanie na zatrzymanie %1%0
.
Language=Romanian
%1 Stop Pending%0
.
Language=Russian
%1 Stop Pending%0
.
Language=Spanish
%1 Stop Pending%0
.
Language=Turkish
%1 Stop Pending%0
.
Language=Chinese
%1 停止挂起%0
.
Language=Taiwanese
%1 停止擱置%0
.

MessageId=4957
Severity=Success
Facility=System
SymbolicName=APPERR2_4957
Language=English
Account%0
.
Language=Polish
Konto%0
.
Language=Romanian
Account%0
.
Language=Russian
Account%0
.
Language=Spanish
Account%0
.
Language=Turkish
Account%0
.
Language=Chinese
帐户%0
.
Language=Taiwanese
帳戶%0
.

MessageId=4958
Severity=Success
Facility=System
SymbolicName=APPERR2_4958
Language=English
User account %1 was modified.%0
.
Language=Polish
Zmodyfikowano konto użytkownika %1.%0
.
Language=Romanian
User account %1 was modified.%0
.
Language=Russian
User account %1 was modified.%0
.
Language=Spanish
User account %1 was modified.%0
.
Language=Turkish
User account %1 was modified.%0
.
Language=Chinese
用户帐户 %1 已修改。%0
.
Language=Taiwanese
使用者帳戶 %1 已修改。%0
.

MessageId=4959
Severity=Success
Facility=System
SymbolicName=APPERR2_4959
Language=English
Group account %1 was modified.%0
.
Language=Polish
Zmodyfikowano konto grupy %1.%0
.
Language=Romanian
Group account %1 was modified.%0
.
Language=Russian
Group account %1 was modified.%0
.
Language=Spanish
Group account %1 was modified.%0
.
Language=Turkish
Group account %1 was modified.%0
.
Language=Chinese
组帐户 %1 已修改。%0
.
Language=Taiwanese
群組帳戶 %1 已修改。%0
.

MessageId=4960
Severity=Success
Facility=System
SymbolicName=APPERR2_4960
Language=English
User account %1 was deleted%0
.
Language=Polish
Usunięto konto użytkownika %1.%0
.
Language=Romanian
User account %1 was deleted%0
.
Language=Russian
User account %1 was deleted%0
.
Language=Spanish
User account %1 was deleted%0
.
Language=Turkish
User account %1 was deleted%0
.
Language=Chinese
用户帐户 %1 已删除%0
.
Language=Taiwanese
使用者帳戶 %1 已刪除%0
.

MessageId=4961
Severity=Success
Facility=System
SymbolicName=APPERR2_4961
Language=English
Group account %1 was deleted%0
.
Language=Polish
Usunięto konto grupy %1.%0
.
Language=Romanian
Group account %1 was deleted%0
.
Language=Russian
Group account %1 was deleted%0
.
Language=Spanish
Group account %1 was deleted%0
.
Language=Turkish
Group account %1 was deleted%0
.
Language=Chinese
组帐户 %1 已删除%0
.
Language=Taiwanese
群組帳戶 %1 已刪除%0
.

MessageId=4962
Severity=Success
Facility=System
SymbolicName=APPERR2_4962
Language=English
User account %1 was added%0
.
Language=Polish
Dodano konto użytkownika %1.%0
.
Language=Romanian
User account %1 was added%0
.
Language=Russian
User account %1 was added%0
.
Language=Spanish
User account %1 was added%0
.
Language=Turkish
User account %1 was added%0
.
Language=Chinese
用户帐户 %1 已添加%0
.
Language=Taiwanese
使用者帳戶 %1 已新增%0
.

MessageId=4963
Severity=Success
Facility=System
SymbolicName=APPERR2_4963
Language=English
Group account %1 was added%0
.
Language=Polish
Dodano konto grupy %1.%0
.
Language=Romanian
Group account %1 was added%0
.
Language=Russian
Group account %1 was added%0
.
Language=Spanish
Group account %1 was added%0
.
Language=Turkish
Group account %1 was added%0
.
Language=Chinese
组帐户 %1 已添加%0
.
Language=Taiwanese
群組帳戶 %1 已新增%0
.

MessageId=4964
Severity=Success
Facility=System
SymbolicName=APPERR2_4964
Language=English
Account system settings were modified%0
.
Language=Polish
Zmodyfikowano ustawienia konta systemowego %0
.
Language=Romanian
Account system settings were modified%0
.
Language=Russian
Account system settings were modified%0
.
Language=Spanish
Account system settings were modified%0
.
Language=Turkish
Account system settings were modified%0
.
Language=Chinese
帐户系统设置已修改%0
.
Language=Taiwanese
帳戶系統設定已修改%0
.

MessageId=4965
Severity=Success
Facility=System
SymbolicName=APPERR2_4965
Language=English
Logon restriction%0
.
Language=Polish
Ograniczenie logowania%0
.
Language=Romanian
Logon restriction%0
.
Language=Russian
Logon restriction%0
.
Language=Spanish
Logon restriction%0
.
Language=Turkish
Logon restriction%0
.
Language=Chinese
登录限制%0
.
Language=Taiwanese
登入限制%0
.

MessageId=4966
Severity=Success
Facility=System
SymbolicName=APPERR2_4966
Language=English
Limit exceeded:  UNKNOWN%0
.
Language=Polish
Przekroczony limit: BRAK DANYCH%0
.
Language=Romanian
Limit exceeded:  UNKNOWN%0
.
Language=Russian
Limit exceeded:  UNKNOWN%0
.
Language=Spanish
Limit exceeded:  UNKNOWN%0
.
Language=Turkish
Limit exceeded:  UNKNOWN%0
.
Language=Chinese
超出限制：未知%0
.
Language=Taiwanese
超過限制：未知%0
.

MessageId=4967
Severity=Success
Facility=System
SymbolicName=APPERR2_4967
Language=English
Limit exceeded:  Logon hours%0
.
Language=Polish
Przekroczono limit: godziny logowania%0
.
Language=Romanian
Limit exceeded:  Logon hours%0
.
Language=Russian
Limit exceeded:  Logon hours%0
.
Language=Spanish
Limit exceeded:  Logon hours%0
.
Language=Turkish
Limit exceeded:  Logon hours%0
.
Language=Chinese
超出限制：登录时间%0
.
Language=Taiwanese
超過限制：登入時間%0
.

MessageId=4968
Severity=Success
Facility=System
SymbolicName=APPERR2_4968
Language=English
Limit exceeded:  Account expired%0
.
Language=Polish
Przekroczono limit: wygasła ważność konta%0
.
Language=Romanian
Limit exceeded:  Account expired%0
.
Language=Russian
Limit exceeded:  Account expired%0
.
Language=Spanish
Limit exceeded:  Account expired%0
.
Language=Turkish
Limit exceeded:  Account expired%0
.
Language=Chinese
超出限制：帐户已过期%0
.
Language=Taiwanese
超過限制：帳戶已過期%0
.

MessageId=4969
Severity=Success
Facility=System
SymbolicName=APPERR2_4969
Language=English
Limit exceeded:  Workstation ID invalid%0
.
Language=Polish
Przekroczono limit: nieprawidłowy identyfikator stacji roboczej%0
.
Language=Romanian
Limit exceeded:  Workstation ID invalid%0
.
Language=Russian
Limit exceeded:  Workstation ID invalid%0
.
Language=Spanish
Limit exceeded:  Workstation ID invalid%0
.
Language=Turkish
Limit exceeded:  Workstation ID invalid%0
.
Language=Chinese
超出限制：工作站 ID 无效%0
.
Language=Taiwanese
超過限制：工作站 ID 無效%0
.

MessageId=4970
Severity=Success
Facility=System
SymbolicName=APPERR2_4970
Language=English
Limit exceeded:  Account disabled%0
.
Language=Polish
Przekroczono limit: wyłączono konto%0
.
Language=Romanian
Limit exceeded:  Account disabled%0
.
Language=Russian
Limit exceeded:  Account disabled%0
.
Language=Spanish
Limit exceeded:  Account disabled%0
.
Language=Turkish
Limit exceeded:  Account disabled%0
.
Language=Chinese
超出限制：帐户已禁用%0
.
Language=Taiwanese
超過限制：帳戶已停用%0
.

MessageId=4971
Severity=Success
Facility=System
SymbolicName=APPERR2_4971
Language=English
Limit exceeded:  Account deleted%0
.
Language=Polish
Przekroczono limit: usunięto konto%0
.
Language=Romanian
Limit exceeded:  Account deleted%0
.
Language=Russian
Limit exceeded:  Account deleted%0
.
Language=Spanish
Limit exceeded:  Account deleted%0
.
Language=Turkish
Limit exceeded:  Account deleted%0
.
Language=Chinese
超出限制：帐户已删除%0
.
Language=Taiwanese
超過限制：帳戶已刪除%0
.

MessageId=4972
Severity=Success
Facility=System
SymbolicName=APPERR2_4972
Language=English
Share%0
.
Language=Polish
Udział%0
.
Language=Romanian
Share%0
.
Language=Russian
Share%0
.
Language=Spanish
Share%0
.
Language=Turkish
Share%0
.
Language=Chinese
共享%0
.
Language=Taiwanese
共用%0
.

MessageId=4973
Severity=Success
Facility=System
SymbolicName=APPERR2_4973
Language=English
Use %1%0
.
Language=Polish
Użycie %1%0
.
Language=Romanian
Use %1%0
.
Language=Russian
Use %1%0
.
Language=Spanish
Use %1%0
.
Language=Turkish
Use %1%0
.
Language=Chinese
使用 %1%0
.
Language=Taiwanese
使用 %1%0
.

MessageId=4974
Severity=Success
Facility=System
SymbolicName=APPERR2_4974
Language=English
Unuse %1%0
.
Language=Polish
Brak użycia %1%0
.
Language=Romanian
Unuse %1%0
.
Language=Russian
Unuse %1%0
.
Language=Spanish
Unuse %1%0
.
Language=Turkish
Unuse %1%0
.
Language=Chinese
停止使用 %1%0
.
Language=Taiwanese
停止使用 %1%0
.

MessageId=4975
Severity=Success
Facility=System
SymbolicName=APPERR2_4975
Language=English
User's session disconnected %1%0
.
Language=Polish
Odłączono sesję użytkownika %1%0
.
Language=Romanian
User's session disconnected %1%0
.
Language=Russian
User's session disconnected %1%0
.
Language=Spanish
User's session disconnected %1%0
.
Language=Turkish
User's session disconnected %1%0
.
Language=Chinese
用户的会话已断开连接 %1%0
.
Language=Taiwanese
使用者的工作階段已中斷連線 %1%0
.

MessageId=4976
Severity=Success
Facility=System
SymbolicName=APPERR2_4976
Language=English
Administrator stopped sharing resource %1%0
.
Language=Polish
Administrator zatrzymał udostępnianie zasobu %1%0
.
Language=Romanian
Administrator stopped sharing resource %1%0
.
Language=Russian
Administrator stopped sharing resource %1%0
.
Language=Spanish
Administrator stopped sharing resource %1%0
.
Language=Turkish
Administrator stopped sharing resource %1%0
.
Language=Chinese
管理员已停止共享资源 %1%0
.
Language=Taiwanese
系統管理員已停止共用資源 %1%0
.

MessageId=4977
Severity=Success
Facility=System
SymbolicName=APPERR2_4977
Language=English
User reached limit for %1%0
.
Language=Polish
Użytkownik osiągnął limit dla %1%0
.
Language=Romanian
User reached limit for %1%0
.
Language=Russian
User reached limit for %1%0
.
Language=Spanish
User reached limit for %1%0
.
Language=Turkish
User reached limit for %1%0
.
Language=Chinese
用户已达到 %1 的限制%0
.
Language=Taiwanese
使用者已達到 %1 的限制%0
.

MessageId=4978
Severity=Success
Facility=System
SymbolicName=APPERR2_4978
Language=English
Bad password%0
.
Language=Polish
Złe hasło%0
.
Language=Romanian
Bad password%0
.
Language=Russian
Bad password%0
.
Language=Spanish
Bad password%0
.
Language=Turkish
Bad password%0
.
Language=Chinese
密码错误%0
.
Language=Taiwanese
密碼錯誤%0
.

MessageId=4979
Severity=Success
Facility=System
SymbolicName=APPERR2_4979
Language=English
Administrator privilege required%0
.
Language=Polish
Wymagany przywilej administratora%0
.
Language=Romanian
Administrator privilege required%0
.
Language=Russian
Administrator privilege required%0
.
Language=Spanish
Administrator privilege required%0
.
Language=Turkish
Administrator privilege required%0
.
Language=Chinese
需要管理员权限%0
.
Language=Taiwanese
需要系統管理員權限%0
.

MessageId=4980
Severity=Success
Facility=System
SymbolicName=APPERR2_4980
Language=English
Access%0
.
Language=Polish
Dostęp%0
.
Language=Romanian
Access%0
.
Language=Russian
Access%0
.
Language=Spanish
Access%0
.
Language=Turkish
Access%0
.
Language=Chinese
访问%0
.
Language=Taiwanese
存取%0
.

MessageId=4981
Severity=Success
Facility=System
SymbolicName=APPERR2_4981
Language=English
%1 permissions added%0
.
Language=Polish
Dodane uprawnienia %1%0
.
Language=Romanian
%1 permissions added%0
.
Language=Russian
%1 permissions added%0
.
Language=Spanish
%1 permissions added%0
.
Language=Turkish
%1 permissions added%0
.
Language=Chinese
已添加 %1 权限%0
.
Language=Taiwanese
已新增 %1 權限%0
.

MessageId=4982
Severity=Success
Facility=System
SymbolicName=APPERR2_4982
Language=English
%1 permissions modified%0
.
Language=Polish
Zmodyfikowane uprawnienia %1%0
.
Language=Romanian
%1 permissions modified%0
.
Language=Russian
%1 permissions modified%0
.
Language=Spanish
%1 permissions modified%0
.
Language=Turkish
%1 permissions modified%0
.
Language=Chinese
已修改 %1 权限%0
.
Language=Taiwanese
已修改 %1 權限%0
.

MessageId=4983
Severity=Success
Facility=System
SymbolicName=APPERR2_4983
Language=English
%1 permissions deleted%0
.
Language=Polish
Usunięte uprawnienia %1%0
.
Language=Romanian
%1 permissions deleted%0
.
Language=Russian
%1 permissions deleted%0
.
Language=Spanish
%1 permissions deleted%0
.
Language=Turkish
%1 permissions deleted%0
.
Language=Chinese
已删除 %1 权限%0
.
Language=Taiwanese
已刪除 %1 權限%0
.

MessageId=4984
Severity=Success
Facility=System
SymbolicName=APPERR2_4984
Language=English
Access denied%0
.
Language=Polish
Odmowa dostępu%0
.
Language=Romanian
Access denied%0
.
Language=Russian
Access denied%0
.
Language=Spanish
Access denied%0
.
Language=Turkish
Access denied%0
.
Language=Chinese
拒绝访问%0
.
Language=Taiwanese
拒絕存取%0
.

MessageId=4985
Severity=Success
Facility=System
SymbolicName=APPERR2_4985
Language=English
Unknown%0
.
Language=Polish
Brak danych%0
.
Language=Romanian
Unknown%0
.
Language=Russian
Unknown%0
.
Language=Spanish
Unknown%0
.
Language=Turkish
Unknown%0
.
Language=Chinese
未知%0
.
Language=Taiwanese
未知%0
.

MessageId=4986
Severity=Success
Facility=System
SymbolicName=APPERR2_4986
Language=English
Other%0
.
Language=Polish
Inne%0
.
Language=Romanian
Other%0
.
Language=Russian
Other%0
.
Language=Spanish
Other%0
.
Language=Turkish
Other%0
.
Language=Chinese
其他%0
.
Language=Taiwanese
其他%0
.

MessageId=4987
Severity=Success
Facility=System
SymbolicName=APPERR2_4987
Language=English
Duration:%0
.
Language=Polish
Czas trwania:%0
.
Language=Romanian
Duration:%0
.
Language=Russian
Duration:%0
.
Language=Spanish
Duration:%0
.
Language=Turkish
Duration:%0
.
Language=Chinese
持续时间：%0
.
Language=Taiwanese
持續時間：%0
.

MessageId=4988
Severity=Success
Facility=System
SymbolicName=APPERR2_4988
Language=English
Duration: Not available%0
.
Language=Polish
Czas trwania: brak dostępu%0
.
Language=Romanian
Duration: Not available%0
.
Language=Russian
Duration: Not available%0
.
Language=Spanish
Duration: Not available%0
.
Language=Turkish
Duration: Not available%0
.
Language=Chinese
持续时间：不可用%0
.
Language=Taiwanese
持續時間：無法使用%0
.

MessageId=4989
Severity=Success
Facility=System
SymbolicName=APPERR2_4989
Language=English
Duration: Less than one second%0
.
Language=Polish
Czas trwania: mniej niż jedna sekunda%0
.
Language=Romanian
Duration: Less than one second%0
.
Language=Russian
Duration: Less than one second%0
.
Language=Spanish
Duration: Less than one second%0
.
Language=Turkish
Duration: Less than one second%0
.
Language=Chinese
持续时间：少于一秒%0
.
Language=Taiwanese
持續時間：少於一秒%0
.

MessageId=4990
Severity=Success
Facility=System
SymbolicName=APPERR2_4990
Language=English
(none)%0
.
Language=Polish
(brak)%0
.
Language=Romanian
(none)%0
.
Language=Russian
(none)%0
.
Language=Spanish
(none)%0
.
Language=Turkish
(none)%0
.
Language=Chinese
（无）%0
.
Language=Taiwanese
（無）%0
.

MessageId=4991
Severity=Success
Facility=System
SymbolicName=APPERR2_4991
Language=English
Closed %1%0
.
Language=Polish
Zamknięte %1%0
.
Language=Romanian
Closed %1%0
.
Language=Russian
Closed %1%0
.
Language=Spanish
Closed %1%0
.
Language=Turkish
Closed %1%0
.
Language=Chinese
已关闭 %1%0
.
Language=Taiwanese
已關閉 %1%0
.

MessageId=4992
Severity=Success
Facility=System
SymbolicName=APPERR2_4992
Language=English
Closed %1 (disconnected)%0
.
Language=Polish
Zamknięte %1 (odłączone)%0
.
Language=Romanian
Closed %1 (disconnected)%0
.
Language=Russian
Closed %1 (disconnected)%0
.
Language=Spanish
Closed %1 (disconnected)%0
.
Language=Turkish
Closed %1 (disconnected)%0
.
Language=Chinese
已关闭 %1（已断开连接）%0
.
Language=Taiwanese
已關閉 %1（已中斷連線）%0
.

MessageId=4993
Severity=Success
Facility=System
SymbolicName=APPERR2_4993
Language=English
Administrator closed %1%0
.
Language=Polish
Administrator zamknął %1%0
.
Language=Romanian
Administrator closed %1%0
.
Language=Russian
Administrator closed %1%0
.
Language=Spanish
Administrator closed %1%0
.
Language=Turkish
Administrator closed %1%0
.
Language=Chinese
管理员已关闭 %1%0
.
Language=Taiwanese
系統管理員已關閉 %1%0
.

MessageId=4994
Severity=Success
Facility=System
SymbolicName=APPERR2_4994
Language=English
Access ended%0
.
Language=Polish
Zakończono dostęp%0
.
Language=Romanian
Access ended%0
.
Language=Russian
Access ended%0
.
Language=Spanish
Access ended%0
.
Language=Turkish
Access ended%0
.
Language=Chinese
访问已结束%0
.
Language=Taiwanese
存取已結束%0
.

MessageId=4995
Severity=Success
Facility=System
SymbolicName=APPERR2_4995
Language=English
Log on to network%0
.
Language=Polish
Logowanie do sieci%0
.
Language=Romanian
Log on to network%0
.
Language=Russian
Log on to network%0
.
Language=Spanish
Log on to network%0
.
Language=Turkish
Log on to network%0
.
Language=Chinese
登录到网络%0
.
Language=Taiwanese
登入網路%0
.

MessageId=4996
Severity=Success
Facility=System
SymbolicName=APPERR2_4996
Language=English
Logon denied%0
.
Language=Polish
Odmowa logowania%0
.
Language=Romanian
Logon denied%0
.
Language=Russian
Logon denied%0
.
Language=Spanish
Logon denied%0
.
Language=Turkish
Logon denied%0
.
Language=Chinese
拒绝登录%0
.
Language=Taiwanese
拒絕登入%0
.

MessageId=4997
Severity=Success
Facility=System
SymbolicName=APPERR2_4997
Language=English
Program             Message             Time%0
.
Language=Polish
Program             Komunikat             Czas%0
.
Language=Romanian
Program             Message             Time%0
.
Language=Russian
Program             Message             Time%0
.
Language=Spanish
Program             Message             Time%0
.
Language=Turkish
Program             Message             Time%0
.
Language=Chinese
程序                消息                时间%0
.
Language=Taiwanese
程式                訊息                時間%0
.

MessageId=4998
Severity=Success
Facility=System
SymbolicName=APPERR2_4998
Language=English
Account locked due to %1 bad passwords%0
.
Language=Polish
Konto zostało zablokowane z powodu %1 złych haseł%0
.
Language=Romanian
Account locked due to %1 bad passwords%0
.
Language=Russian
Account locked due to %1 bad passwords%0
.
Language=Spanish
Account locked due to %1 bad passwords%0
.
Language=Turkish
Account locked due to %1 bad passwords%0
.
Language=Chinese
由于 %1 次错误密码，帐户已锁定%0
.
Language=Taiwanese
由於 %1 次錯誤密碼，帳戶已鎖定%0
.

MessageId=4999
Severity=Success
Facility=System
SymbolicName=APPERR2_4999
Language=English
Account unlocked by administrator%0
.
Language=Polish
Konto zostało odblokowane przez administratora%0
.
Language=Romanian
Account unlocked by administrator%0
.
Language=Russian
Account unlocked by administrator%0
.
Language=Spanish
Account unlocked by administrator%0
.
Language=Turkish
Account unlocked by administrator%0
.
Language=Chinese
管理员已解锁帐户%0
.
Language=Taiwanese
系統管理員已解除鎖定帳戶%0
.

MessageId=5000
Severity=Success
Facility=System
SymbolicName=APPERR2_5000
Language=English
Log off network%0
.
Language=Polish
Wylogowanie się z sieci%0
.
Language=Romanian
Log off network%0
.
Language=Russian
Log off network%0
.
Language=Spanish
Log off network%0
.
Language=Turkish
Log off network%0
.
Language=Chinese
从网络注销%0
.
Language=Taiwanese
從網路登出%0
.

MessageId=5009
Severity=Success
Facility=System
SymbolicName=APPERR2_5009
Language=English

.
Language=Polish

.
Language=Romanian

.
Language=Russian

.
Language=Spanish

.
Language=Turkish

.
Language=Chinese

.
Language=Taiwanese

.

MessageId=5010
Severity=Success
Facility=System
SymbolicName=APPERR2_5010
Language=English
Subj:   ** ADMINISTRATOR ALERT **
.
Language=Polish
Temat:   ** ALERT ADMINISTRATORA **
.
Language=Romanian
Subj:   ** ADMINISTRATOR ALERT **
.
Language=Russian
Subj:   ** ADMINISTRATOR ALERT **
.
Language=Spanish
Subj:   ** ADMINISTRATOR ALERT **
.
Language=Turkish
Subj:   ** ADMINISTRATOR ALERT **
.
Language=Chinese
主题：  ** 管理员警报 **
.
Language=Taiwanese
主旨：  ** 系統管理員警示 **
.

MessageId=5011
Severity=Success
Facility=System
SymbolicName=APPERR2_5011
Language=English
Subj:   ** PRINTING NOTIFICATION **
.
Language=Polish
Temat:   ** POWIADOMIENIE O DRUKOWANIU **
.
Language=Romanian
Subj:   ** PRINTING NOTIFICATION **
.
Language=Russian
Subj:   ** PRINTING NOTIFICATION **
.
Language=Spanish
Subj:   ** PRINTING NOTIFICATION **
.
Language=Turkish
Subj:   ** PRINTING NOTIFICATION **
.
Language=Chinese
主题：  ** 打印通知 **
.
Language=Taiwanese
主旨：  ** 列印通知 **
.

MessageId=5012
Severity=Success
Facility=System
SymbolicName=APPERR2_5012
Language=English
Subj:   ** USER NOTIFICATION **
.
Language=Polish
Temat:   ** POWIADOMIENIE UŻYTKOWNIKA **
.
Language=Romanian
Subj:   ** USER NOTIFICATION **
.
Language=Russian
Subj:   ** USER NOTIFICATION **
.
Language=Spanish
Subj:   ** USER NOTIFICATION **
.
Language=Turkish
Subj:   ** USER NOTIFICATION **
.
Language=Chinese
主题：  ** 用户通知 **
.
Language=Taiwanese
主旨：  ** 使用者通知 **
.

MessageId=5013
Severity=Success
Facility=System
SymbolicName=APPERR2_5013
Language=English
From:   %1 at \\%2
.
Language=Polish
Od:   %1 na \\%2
.
Language=Romanian
From:   %1 at \\%2
.
Language=Russian
From:   %1 at \\%2
.
Language=Spanish
From:   %1 at \\%2
.
Language=Turkish
From:   %1 at \\%2
.
Language=Chinese
来自：  %1（位于 \\%2）
.
Language=Taiwanese
來自：  %1（位於 \\%2）
.

MessageId=5014
Severity=Success
Facility=System
SymbolicName=APPERR2_5014
Language=English
Print job %1 has been canceled while printing on %2.
.
Language=Polish
Anulowano zadanie drukowania %1 podczas drukowania na %2.
.
Language=Romanian
Print job %1 has been canceled while printing on %2.
.
Language=Russian
Print job %1 has been canceled while printing on %2.
.
Language=Spanish
Print job %1 has been canceled while printing on %2.
.
Language=Turkish
Print job %1 has been canceled while printing on %2.
.
Language=Chinese
打印作业 %1 在 %2 上打印时已被取消。
.
Language=Taiwanese
列印工作 %1 在 %2 上列印時已取消。
.

MessageId=5015
Severity=Success
Facility=System
SymbolicName=APPERR2_5015
Language=English
Print job %1 has been deleted and will not print.
.
Language=Polish
Usunięto zadanie drukowania %1 - wydruk nie zostanie wykonany.
.
Language=Romanian
Print job %1 has been deleted and will not print.
.
Language=Russian
Print job %1 has been deleted and will not print.
.
Language=Spanish
Print job %1 has been deleted and will not print.
.
Language=Turkish
Print job %1 has been deleted and will not print.
.
Language=Chinese
打印作业 %1 已被删除，将不会打印。
.
Language=Taiwanese
列印工作 %1 已被刪除，將不會列印。
.

MessageId=5016
Severity=Success
Facility=System
SymbolicName=APPERR2_5016
Language=English
Printing Complete\n\n
%1 printed successfully on %2.
.
Language=Polish
Zadanie drukowania\n\n
%1 zakończyło się drukowanie na %2.
.
Language=Romanian
Printing Complete\n\n
%1 printed successfully on %2.
.
Language=Russian
%1 printed successfully on %2.
.
Language=Spanish
%1 printed successfully on %2.
.
Language=Turkish
%1 printed successfully on %2.
.
Language=Chinese
%1 printed successfully on %2.
.
Language=Taiwanese
%1 printed successfully on %2.
.

MessageId=5017
Severity=Success
Facility=System
SymbolicName=APPERR2_5017
Language=English
Print job %1 has not completed printing on %2.
.
Language=Polish
Zadanie drukowania %1: nie zakończyło się drukowanie na %2.
.
Language=Romanian
Print job %1 has not completed printing on %2.
.
Language=Russian
Print job %1 has not completed printing on %2.
.
Language=Spanish
Print job %1 has not completed printing on %2.
.
Language=Turkish
Print job %1 has not completed printing on %2.
.
Language=Chinese
打印作业 %1 尚未在 %2 上完成打印。
.
Language=Taiwanese
列印工作 %1 尚未在 %2 上完成列印。
.

MessageId=5018
Severity=Success
Facility=System
SymbolicName=APPERR2_5018
Language=English
Print job %1 has paused printing on %2.
.
Language=Polish
Zadanie drukowania %1: wstrzymano drukowanie na %2.
.
Language=Romanian
Print job %1 has paused printing on %2.
.
Language=Russian
Print job %1 has paused printing on %2.
.
Language=Spanish
Print job %1 has paused printing on %2.
.
Language=Turkish
Print job %1 has paused printing on %2.
.
Language=Chinese
打印作业 %1 已暂停在 %2 上打印。
.
Language=Taiwanese
列印工作 %1 已暫停在 %2 上列印。
.

MessageId=5019
Severity=Success
Facility=System
SymbolicName=APPERR2_5019
Language=English
Print job %1 is now printing on %2.
.
Language=Polish
Zadanie drukowania %1: trwa drukowanie na %2.
.
Language=Romanian
Print job %1 is now printing on %2.
.
Language=Russian
Print job %1 is now printing on %2.
.
Language=Spanish
Print job %1 is now printing on %2.
.
Language=Turkish
Print job %1 is now printing on %2.
.
Language=Chinese
打印作业 %1 正在 %2 上打印。
.
Language=Taiwanese
列印工作 %1 正在 %2 上列印。
.

MessageId=5020
Severity=Success
Facility=System
SymbolicName=APPERR2_5020
Language=English
The printer is out of paper.
.
Language=Polish
W drukarce zabrakło papieru.
.
Language=Romanian
The printer is out of paper.
.
Language=Russian
The printer is out of paper.
.
Language=Spanish
The printer is out of paper.
.
Language=Turkish
The printer is out of paper.
.
Language=Chinese
打印机缺纸。
.
Language=Taiwanese
印表機缺紙。
.

MessageId=5021
Severity=Success
Facility=System
SymbolicName=APPERR2_5021
Language=English
The printer is offline.
.
Language=Polish
Drukarka jest w trybie offline.
.
Language=Romanian
The printer is offline.
.
Language=Russian
The printer is offline.
.
Language=Spanish
The printer is offline.
.
Language=Turkish
The printer is offline.
.
Language=Chinese
打印机脱机。
.
Language=Taiwanese
印表機已離線。
.

MessageId=5022
Severity=Success
Facility=System
SymbolicName=APPERR2_5022
Language=English
Printing errors occurred.
.
Language=Polish
Wystąpiły błędy drukowania.
.
Language=Romanian
Printing errors occurred.
.
Language=Russian
Printing errors occurred.
.
Language=Spanish
Printing errors occurred.
.
Language=Turkish
Printing errors occurred.
.
Language=Chinese
发生打印错误。
.
Language=Taiwanese
發生列印錯誤。
.

MessageId=5023
Severity=Success
Facility=System
SymbolicName=APPERR2_5023
Language=English
There is a problem with the printer; please check it.
.
Language=Polish
Wystąpił problem z drukarką; sprawdź drukarkę.
.
Language=Romanian
There is a problem with the printer; please check it.
.
Language=Russian
There is a problem with the printer; please check it.
.
Language=Spanish
There is a problem with the printer; please check it.
.
Language=Turkish
There is a problem with the printer; please check it.
.
Language=Chinese
打印机出现问题，请检查。
.
Language=Taiwanese
印表機發生問題，請檢查印表機。
.

MessageId=5024
Severity=Success
Facility=System
SymbolicName=APPERR2_5024
Language=English
Print job %1 is being held from printing.
.
Language=Polish
Wstrzymano zadanie drukowania %1.
.
Language=Romanian
Print job %1 is being held from printing.
.
Language=Russian
Print job %1 is being held from printing.
.
Language=Spanish
Print job %1 is being held from printing.
.
Language=Turkish
Print job %1 is being held from printing.
.
Language=Chinese
打印作业 %1 已被保留，暂停打印。
.
Language=Taiwanese
列印工作 %1 已被保留，暫停列印。
.

MessageId=5025
Severity=Success
Facility=System
SymbolicName=APPERR2_5025
Language=English
Print job %1 is queued for printing.
.
Language=Polish
Zadanie drukowania %1 jest skierowane do kolejki drukowania.
.
Language=Romanian
Print job %1 is queued for printing.
.
Language=Russian
Print job %1 is queued for printing.
.
Language=Spanish
Print job %1 is queued for printing.
.
Language=Turkish
Print job %1 is queued for printing.
.
Language=Chinese
打印作业 %1 已排队等待打印。
.
Language=Taiwanese
列印工作 %1 已排入列印佇列。
.

MessageId=5026
Severity=Success
Facility=System
SymbolicName=APPERR2_5026
Language=English
Print job %1 is being spooled.
.
Language=Polish
Trwa buforowanie zadania drukowania %1.
.
Language=Romanian
Print job %1 is being spooled.
.
Language=Russian
Print job %1 is being spooled.
.
Language=Spanish
Print job %1 is being spooled.
.
Language=Turkish
Print job %1 is being spooled.
.
Language=Chinese
打印作业 %1 正在后台打印。
.
Language=Taiwanese
列印工作 %1 正在進行多工緩衝處理。
.

MessageId=5027
Severity=Success
Facility=System
SymbolicName=APPERR2_5027
Language=English
Job was queued to %1 on %2
.
Language=Polish
Zadanie skierowano do kolejki %1 na %2
.
Language=Romanian
Job was queued to %1 on %2
.
Language=Russian
Job was queued to %1 on %2
.
Language=Spanish
Job was queued to %1 on %2
.
Language=Turkish
Job was queued to %1 on %2
.
Language=Chinese
作业已排队到 %2 上的 %1
.
Language=Taiwanese
工作已排入 %2 上的 %1 佇列
.

MessageId=5028
Severity=Success
Facility=System
SymbolicName=APPERR2_5028
Language=English
Size of job is %1 bytes.
.
Language=Polish
Rozmiar zadania w bajtach: %1.
.
Language=Romanian
Size of job is %1 bytes.
.
Language=Russian
Size of job is %1 bytes.
.
Language=Spanish
Size of job is %1 bytes.
.
Language=Turkish
Size of job is %1 bytes.
.
Language=Chinese
作业大小为 %1 字节。
.
Language=Taiwanese
工作大小為 %1 位元組。
.

MessageId=5030
Severity=Success
Facility=System
SymbolicName=APPERR2_5030
Language=English
To:     %1
.
Language=Polish
Do:     %1
.
Language=Romanian
To:     %1
.
Language=Russian
To:     %1
.
Language=Spanish
To:     %1
.
Language=Turkish
To:     %1
.
Language=Chinese
To:     %1
.
Language=Taiwanese
To:     %1
.

MessageId=5031
Severity=Success
Facility=System
SymbolicName=APPERR2_5031
Language=English
Date:   %1
.
Language=Polish
Data:   %1
.
Language=Romanian
Date:   %1
.
Language=Russian
Date:   %1
.
Language=Spanish
Date:   %1
.
Language=Turkish
Date:   %1
.
Language=Chinese
日期：  %1
.
Language=Taiwanese
日期：  %1
.

MessageId=5032
Severity=Success
Facility=System
SymbolicName=APPERR2_5032
Language=English
The error code is %1.\n
There was an error retrieving the message. Make sure the file\n
NET.MSG is available.
.
Language=Polish
Kod błędu %1.\n
Przy pobieraniu komunikatu wystąpił błąd. Sprawdź, czy plik\n
NET.MSG jest dostępny.
.
Language=Romanian
The error code is %1.\n
There was an error retrieving the message. Make sure the file\n
NET.MSG is available.
.
Language=Russian
The error code is %1.\n
There was an error retrieving the message. Make sure the file\n
NET.MSG is available.
.
Language=Spanish
The error code is %1.\n
There was an error retrieving the message. Make sure the file\n
NET.MSG is available.
.
Language=Turkish
The error code is %1.\n
There was an error retrieving the message. Make sure the file\n
NET.MSG is available.
.
Language=Chinese
错误代码为 %1。

检索消息时出错。请确保文件

NET.MSG 可用。
.
Language=Taiwanese
錯誤碼為 %1。

擷取訊息時發生錯誤。請確定檔案

NET.MSG 可供使用。
.

MessageId=5033
Severity=Success
Facility=System
SymbolicName=APPERR2_5033
Language=English
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.\n\n
For more help use the print troubleshooter.
.
Language=Polish
Nieudane drukowanie\n\n
\"%1\" nie można wydrukować na %2 na %3.\n\n
Dodatkową pomoc można znaleźć w pomocy dotyczącej rozwiązywania problemów z drukowaniem.
.
Language=Romanian
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.\n\n
For more help use the print troubleshooter.
.
Language=Russian
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.\n\n
For more help use the print troubleshooter.
.
Language=Spanish
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.\n\n
For more help use the print troubleshooter.
.
Language=Turkish
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.\n\n
For more help use the print troubleshooter.
.
Language=Chinese
打印失败


\"%1\" 无法在 %3 上的 %2 打印。


有关详细信息，请使用打印疑难解答。
.
Language=Taiwanese
列印失敗


\"%1\" 無法在 %3 上的 %2 列印。


如需詳細說明，請使用列印疑難排解員。
.

MessageId=5034
Severity=Success
Facility=System
SymbolicName=APPERR2_5034
Language=English
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.  The Printer is %4.\n\n
For more help use the print troubleshooter.
.
Language=Polish
Nieudane drukowanie\n\n
\"%1\" nie można wydrukować na %2 na %3. Drukarką jest %4.\n\n
Dodatkową pomoc można znaleźć w pomocy dotyczącej rozwiązywania problemów z drukowaniem.
.
Language=Romanian
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.  The Printer is %4.\n\n
For more help use the print troubleshooter.
.
Language=Russian
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.  The Printer is %4.\n\n
For more help use the print troubleshooter.
.
Language=Spanish
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.  The Printer is %4.\n\n
For more help use the print troubleshooter.
.
Language=Turkish
Printing Failed\n\n
\"%1\" failed to print on %2 on %3.  The Printer is %4.\n\n
For more help use the print troubleshooter.
.
Language=Chinese
打印失败


\"%1\" 无法在 %3 上的 %2 打印。打印机状态为 %4。


有关详细信息，请使用打印疑难解答。
.
Language=Taiwanese
列印失敗


\"%1\" 無法在 %3 上的 %2 列印。印表機為 %4。


如需詳細說明，請使用列印疑難排解員。
.

MessageId=5035
Severity=Success
Facility=System
SymbolicName=APPERR2_5035
Language=English
Printing Complete\n\n
\"%1\" printed successfully on %2 on %3.
.
Language=Polish
Drukowanie zakończone\n\n
\"%1\" zakończyło się drukowanie na %2 na %3.
.
Language=Romanian
Printing Complete\n\n
\"%1\" printed successfully on %2 on %3.
.
Language=Russian
Printing Complete\n\n
\"%1\" printed successfully on %2 on %3.
.
Language=Spanish
Printing Complete\n\n
\"%1\" printed successfully on %2 on %3.
.
Language=Turkish
Printing Complete\n\n
\"%1\" printed successfully on %2 on %3.
.
Language=Chinese
打印完成


\"%1\" 已成功在 %3 上的 %2 打印。
.
Language=Taiwanese
列印完成


\"%1\" 已成功在 %3 上的 %2 列印。
.

MessageId=5041
Severity=Success
Facility=System
SymbolicName=APPERR2_5041
Language=English
January%0
.
Language=Polish
Styczeń%0
.
Language=Romanian
January%0
.
Language=Russian
January%0
.
Language=Spanish
January%0
.
Language=Turkish
January%0
.
Language=Chinese
一月%0
.
Language=Taiwanese
一月%0
.

MessageId=5042
Severity=Success
Facility=System
SymbolicName=APPERR2_5042
Language=English
February%0
.
Language=Polish
Luty%0
.
Language=Romanian
February%0
.
Language=Russian
February%0
.
Language=Spanish
February%0
.
Language=Turkish
February%0
.
Language=Chinese
二月%0
.
Language=Taiwanese
二月%0
.

MessageId=5043
Severity=Success
Facility=System
SymbolicName=APPERR2_5043
Language=English
March%0
.
Language=Polish
Marzec%0
.
Language=Romanian
March%0
.
Language=Russian
March%0
.
Language=Spanish
March%0
.
Language=Turkish
March%0
.
Language=Chinese
三月%0
.
Language=Taiwanese
三月%0
.

MessageId=5044
Severity=Success
Facility=System
SymbolicName=APPERR2_5044
Language=English
April%0
.
Language=Polish
Kwiecień%0
.
Language=Romanian
April%0
.
Language=Russian
April%0
.
Language=Spanish
April%0
.
Language=Turkish
April%0
.
Language=Chinese
四月%0
.
Language=Taiwanese
四月%0
.

MessageId=5045
Severity=Success
Facility=System
SymbolicName=APPERR2_5045
Language=English
May%0
.
Language=Polish
Maj%0
.
Language=Romanian
May%0
.
Language=Russian
May%0
.
Language=Spanish
May%0
.
Language=Turkish
May%0
.
Language=Chinese
五月%0
.
Language=Taiwanese
五月%0
.

MessageId=5046
Severity=Success
Facility=System
SymbolicName=APPERR2_5046
Language=English
June%0
.
Language=Polish
Czerwiec%0
.
Language=Romanian
June%0
.
Language=Russian
June%0
.
Language=Spanish
June%0
.
Language=Turkish
June%0
.
Language=Chinese
六月%0
.
Language=Taiwanese
六月%0
.

MessageId=5047
Severity=Success
Facility=System
SymbolicName=APPERR2_5047
Language=English
July%0
.
Language=Polish
Lipiec%0
.
Language=Romanian
July%0
.
Language=Russian
July%0
.
Language=Spanish
July%0
.
Language=Turkish
July%0
.
Language=Chinese
七月%0
.
Language=Taiwanese
七月%0
.

MessageId=5048
Severity=Success
Facility=System
SymbolicName=APPERR2_5048
Language=English
August%0
.
Language=Polish
Sierpień%0
.
Language=Romanian
August%0
.
Language=Russian
August%0
.
Language=Spanish
August%0
.
Language=Turkish
August%0
.
Language=Chinese
八月%0
.
Language=Taiwanese
八月%0
.

MessageId=5049
Severity=Success
Facility=System
SymbolicName=APPERR2_5049
Language=English
September%0
.
Language=Polish
Wrzesień%0
.
Language=Romanian
September%0
.
Language=Russian
September%0
.
Language=Spanish
September%0
.
Language=Turkish
September%0
.
Language=Chinese
九月%0
.
Language=Taiwanese
九月%0
.

MessageId=5050
Severity=Success
Facility=System
SymbolicName=APPERR2_5050
Language=English
October%0
.
Language=Polish
Październik%0
.
Language=Romanian
October%0
.
Language=Russian
October%0
.
Language=Spanish
October%0
.
Language=Turkish
October%0
.
Language=Chinese
十月%0
.
Language=Taiwanese
十月%0
.

MessageId=5051
Severity=Success
Facility=System
SymbolicName=APPERR2_5051
Language=English
November%0
.
Language=Polish
Listopad%0
.
Language=Romanian
November%0
.
Language=Russian
November%0
.
Language=Spanish
November%0
.
Language=Turkish
November%0
.
Language=Chinese
十一月%0
.
Language=Taiwanese
十一月%0
.

MessageId=5052
Severity=Success
Facility=System
SymbolicName=APPERR2_5052
Language=English
December%0
.
Language=Polish
Grudzień%0
.
Language=Romanian
December%0
.
Language=Russian
December%0
.
Language=Spanish
December%0
.
Language=Turkish
December%0
.
Language=Chinese
十二月%0
.
Language=Taiwanese
十二月%0
.

MessageId=5053
Severity=Success
Facility=System
SymbolicName=APPERR2_5053
Language=English
Jan%0
.
Language=Polish
Sty%0
.
Language=Romanian
Jan%0
.
Language=Russian
Jan%0
.
Language=Spanish
Jan%0
.
Language=Turkish
Jan%0
.
Language=Chinese
1月%0
.
Language=Taiwanese
1月%0
.

MessageId=5054
Severity=Success
Facility=System
SymbolicName=APPERR2_5054
Language=English
Feb%0
.
Language=Polish
Lut%0
.
Language=Romanian
Feb%0
.
Language=Russian
Feb%0
.
Language=Spanish
Feb%0
.
Language=Turkish
Feb%0
.
Language=Chinese
2月%0
.
Language=Taiwanese
2月%0
.

MessageId=5055
Severity=Success
Facility=System
SymbolicName=APPERR2_5055
Language=English
Mar%0
.
Language=Polish
Mar%0
.
Language=Romanian
Mar%0
.
Language=Russian
Mar%0
.
Language=Spanish
Mar%0
.
Language=Turkish
Mar%0
.
Language=Chinese
3月%0
.
Language=Taiwanese
3月%0
.

MessageId=5056
Severity=Success
Facility=System
SymbolicName=APPERR2_5056
Language=English
Apr%0
.
Language=Polish
Kwi%0
.
Language=Romanian
Apr%0
.
Language=Russian
Apr%0
.
Language=Spanish
Apr%0
.
Language=Turkish
Apr%0
.
Language=Chinese
4月%0
.
Language=Taiwanese
4月%0
.

MessageId=5057
Severity=Success
Facility=System
SymbolicName=APPERR2_5057
Language=English
May%0
.
Language=Polish
Maj%0
.
Language=Romanian
May%0
.
Language=Russian
May%0
.
Language=Spanish
May%0
.
Language=Turkish
May%0
.
Language=Chinese
5月%0
.
Language=Taiwanese
5月%0
.

MessageId=5058
Severity=Success
Facility=System
SymbolicName=APPERR2_5058
Language=English
Jun%0
.
Language=Polish
Cze%0
.
Language=Romanian
Jun%0
.
Language=Russian
Jun%0
.
Language=Spanish
Jun%0
.
Language=Turkish
Jun%0
.
Language=Chinese
6月%0
.
Language=Taiwanese
6月%0
.

MessageId=5059
Severity=Success
Facility=System
SymbolicName=APPERR2_5059
Language=English
Jul%0
.
Language=Polish
Lip%0
.
Language=Romanian
Jul%0
.
Language=Russian
Jul%0
.
Language=Spanish
Jul%0
.
Language=Turkish
Jul%0
.
Language=Chinese
7月%0
.
Language=Taiwanese
7月%0
.

MessageId=5060
Severity=Success
Facility=System
SymbolicName=APPERR2_5060
Language=English
Aug%0
.
Language=Polish
Sie%0
.
Language=Romanian
Aug%0
.
Language=Russian
Aug%0
.
Language=Spanish
Aug%0
.
Language=Turkish
Aug%0
.
Language=Chinese
8月%0
.
Language=Taiwanese
8月%0
.

MessageId=5061
Severity=Success
Facility=System
SymbolicName=APPERR2_5061
Language=English
Sep%0
.
Language=Polish
Wrz%0
.
Language=Romanian
Sep%0
.
Language=Russian
Sep%0
.
Language=Spanish
Sep%0
.
Language=Turkish
Sep%0
.
Language=Chinese
9月%0
.
Language=Taiwanese
9月%0
.

MessageId=5062
Severity=Success
Facility=System
SymbolicName=APPERR2_5062
Language=English
Oct%0
.
Language=Polish
Paź%0
.
Language=Romanian
Oct%0
.
Language=Russian
Oct%0
.
Language=Spanish
Oct%0
.
Language=Turkish
Oct%0
.
Language=Chinese
10月%0
.
Language=Taiwanese
10月%0
.

MessageId=5063
Severity=Success
Facility=System
SymbolicName=APPERR2_5063
Language=English
Nov%0
.
Language=Polish
Lis%0
.
Language=Romanian
Nov%0
.
Language=Russian
Nov%0
.
Language=Spanish
Nov%0
.
Language=Turkish
Nov%0
.
Language=Chinese
11月%0
.
Language=Taiwanese
11月%0
.

MessageId=5064
Severity=Success
Facility=System
SymbolicName=APPERR2_5064
Language=English
Dec%0
.
Language=Polish
Gru%0
.
Language=Romanian
Dec%0
.
Language=Russian
Dec%0
.
Language=Spanish
Dec%0
.
Language=Turkish
Dec%0
.
Language=Chinese
12月%0
.
Language=Taiwanese
12月%0
.

MessageId=5065
Severity=Success
Facility=System
SymbolicName=APPERR2_5065
Language=English
D%0
.
Language=Polish
D%0
.
Language=Romanian
D%0
.
Language=Russian
D%0
.
Language=Spanish
D%0
.
Language=Turkish
D%0
.
Language=Chinese
D%0
.
Language=Taiwanese
D%0
.

MessageId=5066
Severity=Success
Facility=System
SymbolicName=APPERR2_506
Language=English
H%0
.
Language=Polish
H%0
.
Language=Romanian
H%0
.
Language=Russian
H%0
.
Language=Spanish
H%0
.
Language=Turkish
H%0
.
Language=Chinese
H%0
.
Language=Taiwanese
H%0
.

MessageId=5067
Severity=Success
Facility=System
SymbolicName=APPERR2_5067
Language=English
M%0
.
Language=Polish
M%0
.
Language=Romanian
M%0
.
Language=Russian
M%0
.
Language=Spanish
M%0
.
Language=Turkish
M%0
.
Language=Chinese
M%0
.
Language=Taiwanese
M%0
.

MessageId=5068
Severity=Success
Facility=System
SymbolicName=APPERR2_5068
Language=English
Sa%0
.
Language=Polish
Sa%0
.
Language=Romanian
Sa%0
.
Language=Russian
Sa%0
.
Language=Spanish
Sa%0
.
Language=Turkish
Sa%0
.
Language=Chinese
Sa%0
.
Language=Taiwanese
Sa%0
.

MessageId=5070
Severity=Success
Facility=System
SymbolicName=APPERR2_5070
Language=English
PRIMARY%0.
.
Language=Polish
Serwer podstawowy%0.
.
Language=Romanian
Server primar%0.
.
Language=Russian
Основной сервер%0.
.
Language=Spanish
Servidor primario%0.
.
Language=Turkish
Birinci sunucu%0.
.
Language=Chinese
主服务器%0.
.
Language=Taiwanese
主伺服器%0.
.

MessageId=5071
Severity=Success
Facility=System
SymbolicName=APPERR2_5071
Language=English
BACKUP%0.
.
Language=Polish
Serwer zapasowy%0.
.
Language=Romanian
Server de rezervă%0.
.
Language=Russian
Резервный сервер%0.
.
Language=Spanish
Servidor de respaldo%0.
.
Language=Turkish
Yedekleme sunucusu%0.
.
Language=Chinese
备份服务器%0.
.
Language=Taiwanese
備份伺服器%0.
.

MessageId=5072
Severity=Success
Facility=System
SymbolicName=APPERR2_5072
Language=English
WORKSTATION%0.
.
Language=Polish
STACJA ROBOCZA%0.
.
Language=Romanian
Stație de lucru%0.
.
Language=Russian
Рабочая станция%0.
.
Language=Spanish
Estación de trabajo%0.
.
Language=Turkish
İş istasyonu%0.
.
Language=Chinese
工作站%0.
.
Language=Taiwanese
工作站%0.
.

MessageId=5073
Severity=Success
Facility=System
SymbolicName=APPERR2_5073
Language=English
SERVER%0.
.
Language=Polish
Serwer autonomiczny%0.
.
Language=Romanian
Server de sine stătător%0.
.
Language=Russian
Автономный сервер%0.
.
Language=Spanish
Servidor independiente%0.
.
Language=Turkish
Bağımsız sunucu%0.
.
Language=Chinese
独立服务器%0.
.
Language=Taiwanese
獨立伺服器%0.
.

MessageId=5080
Severity=Success
Facility=System
SymbolicName=APPERR2_5080
Language=English
System Default%0
.
Language=Polish
Domyślne ustawienia systemu%0
.
Language=Romanian
System Default%0
.
Language=Russian
System Default%0
.
Language=Spanish
System Default%0
.
Language=Turkish
System Default%0
.
Language=Chinese
系统默认%0
.
Language=Taiwanese
系統預設%0
.

MessageId=5081
Severity=Success
Facility=System
SymbolicName=APPERR2_5081
Language=English
United States%0
.
Language=Polish
Stany Zjednoczone%0
.
Language=Romanian
United States%0
.
Language=Russian
United States%0
.
Language=Spanish
United States%0
.
Language=Turkish
United States%0
.
Language=Chinese
美国%0
.
Language=Taiwanese
美國%0
.

MessageId=5082
Severity=Success
Facility=System
SymbolicName=APPERR2_5082
Language=English
Canada (French)%0
.
Language=Polish
Kanada (francuskojęzyczna)%0
.
Language=Romanian
Canada (French)%0
.
Language=Russian
Canada (French)%0
.
Language=Spanish
Canada (French)%0
.
Language=Turkish
Canada (French)%0
.
Language=Chinese
加拿大（法语）%0
.
Language=Taiwanese
加拿大（法文）%0
.

MessageId=5083
Severity=Success
Facility=System
SymbolicName=APPERR2_5083
Language=English
Latin America%0
.
Language=Polish
Ameryka Łacińska%0
.
Language=Romanian
Latin America%0
.
Language=Russian
Latin America%0
.
Language=Spanish
Latin America%0
.
Language=Turkish
Latin America%0
.
Language=Chinese
拉丁美洲%0
.
Language=Taiwanese
拉丁美洲%0
.

MessageId=5084
Severity=Success
Facility=System
SymbolicName=APPERR2_5084
Language=English
Netherlands%0
.
Language=Polish
Holandia%0
.
Language=Romanian
Netherlands%0
.
Language=Russian
Netherlands%0
.
Language=Spanish
Netherlands%0
.
Language=Turkish
Netherlands%0
.
Language=Chinese
荷兰%0
.
Language=Taiwanese
荷蘭%0
.

MessageId=5085
Severity=Success
Facility=System
SymbolicName=APPERR2_5085
Language=English
Belgium%0
.
Language=Polish
Belgia%0
.
Language=Romanian
Belgium%0
.
Language=Russian
Belgium%0
.
Language=Spanish
Belgium%0
.
Language=Turkish
Belgium%0
.
Language=Chinese
比利时%0
.
Language=Taiwanese
比利時%0
.

MessageId=5086
Severity=Success
Facility=System
SymbolicName=APPERR2_5086
Language=English
France%0
.
Language=Polish
Francja%0
.
Language=Romanian
France%0
.
Language=Russian
France%0
.
Language=Spanish
France%0
.
Language=Turkish
France%0
.
Language=Chinese
法国%0
.
Language=Taiwanese
法國%0
.

MessageId=5087
Severity=Success
Facility=System
SymbolicName=APPERR2_5087
Language=English
Italy%0
.
Language=Polish
Włochy%0
.
Language=Romanian
Italy%0
.
Language=Russian
Italy%0
.
Language=Spanish
Italy%0
.
Language=Turkish
Italy%0
.
Language=Chinese
意大利%0
.
Language=Taiwanese
義大利%0
.

MessageId=5088
Severity=Success
Facility=System
SymbolicName=APPERR2_5088
Language=English
Switzerland%0
.
Language=Polish
Szwajcaria%0
.
Language=Romanian
Switzerland%0
.
Language=Russian
Switzerland%0
.
Language=Spanish
Switzerland%0
.
Language=Turkish
Switzerland%0
.
Language=Chinese
瑞士%0
.
Language=Taiwanese
瑞士%0
.

MessageId=5089
Severity=Success
Facility=System
SymbolicName=APPERR2_5089
Language=English
United Kingdom%0
.
Language=Polish
Wielka Brytania%0
.
Language=Romanian
United Kingdom%0
.
Language=Russian
United Kingdom%0
.
Language=Spanish
United Kingdom%0
.
Language=Turkish
United Kingdom%0
.
Language=Chinese
英国%0
.
Language=Taiwanese
英國%0
.

MessageId=5090
Severity=Success
Facility=System
SymbolicName=APPERR2_5090
Language=English
Spain%0
.
Language=Polish
Hiszpania%0
.
Language=Romanian
Spain%0
.
Language=Russian
Spain%0
.
Language=Spanish
Spain%0
.
Language=Turkish
Spain%0
.
Language=Chinese
西班牙%0
.
Language=Taiwanese
西班牙%0
.

MessageId=5091
Severity=Success
Facility=System
SymbolicName=APPERR2_5091
Language=English
Denmark%0
.
Language=Polish
Dania%0
.
Language=Romanian
Denmark%0
.
Language=Russian
Denmark%0
.
Language=Spanish
Denmark%0
.
Language=Turkish
Denmark%0
.
Language=Chinese
丹麦%0
.
Language=Taiwanese
丹麥%0
.

MessageId=5092
Severity=Success
Facility=System
SymbolicName=APPERR2_5092
Language=English
Sweden%0
.
Language=Polish
Szwecja%0
.
Language=Romanian
Sweden%0
.
Language=Russian
Sweden%0
.
Language=Spanish
Sweden%0
.
Language=Turkish
Sweden%0
.
Language=Chinese
瑞典%0
.
Language=Taiwanese
瑞典%0
.

MessageId=5093
Severity=Success
Facility=System
SymbolicName=APPERR2_5093
Language=English
Norway%0
.
Language=Polish
Norwegia%0
.
Language=Romanian
Norway%0
.
Language=Russian
Norway%0
.
Language=Spanish
Norway%0
.
Language=Turkish
Norway%0
.
Language=Chinese
挪威%0
.
Language=Taiwanese
挪威%0
.

MessageId=5094
Severity=Success
Facility=System
SymbolicName=APPERR2_5094
Language=English
Germany%0
.
Language=Polish
Niemcy%0
.
Language=Romanian
Germany%0
.
Language=Russian
Germany%0
.
Language=Spanish
Germany%0
.
Language=Turkish
Germany%0
.
Language=Chinese
德国%0
.
Language=Taiwanese
德國%0
.

MessageId=5095
Severity=Success
Facility=System
SymbolicName=APPERR2_5095
Language=English
Australia%0
.
Language=Polish
Australia%0
.
Language=Romanian
Australia%0
.
Language=Russian
Australia%0
.
Language=Spanish
Australia%0
.
Language=Turkish
Australia%0
.
Language=Chinese
澳大利亚%0
.
Language=Taiwanese
澳洲%0
.

MessageId=5096
Severity=Success
Facility=System
SymbolicName=APPERR2_5096
Language=English
Japan%0
.
Language=Polish
Japonia%0
.
Language=Romanian
Japan%0
.
Language=Russian
Japan%0
.
Language=Spanish
Japan%0
.
Language=Turkish
Japan%0
.
Language=Chinese
日本%0
.
Language=Taiwanese
日本%0
.

MessageId=5097
Severity=Success
Facility=System
SymbolicName=APPERR2_5097
Language=English
Korea%0
.
Language=Polish
Korea%0
.
Language=Romanian
Korea%0
.
Language=Russian
Korea%0
.
Language=Spanish
Korea%0
.
Language=Turkish
Korea%0
.
Language=Chinese
韩国%0
.
Language=Taiwanese
韓國%0
.

MessageId=5098
Severity=Success
Facility=System
SymbolicName=APPERR2_5098
Language=English
China (PRC)%0
.
Language=Polish
Chiny (ChRL)%0
.
Language=Romanian
China (PRC)%0
.
Language=Russian
China (PRC)%0
.
Language=Spanish
China (PRC)%0
.
Language=Turkish
China (PRC)%0
.
Language=Chinese
中国（PRC）%0
.
Language=Taiwanese
中國（PRC）%0
.

MessageId=5099
Severity=Success
Facility=System
SymbolicName=APPERR2_5099
Language=English
Taiwan%0
.
Language=Polish
Tajwan%0
.
Language=Romanian
Taiwan%0
.
Language=Russian
Taiwan%0
.
Language=Spanish
Taiwan%0
.
Language=Turkish
Taiwan%0
.
Language=Chinese
台湾%0
.
Language=Taiwanese
台灣%0
.

MessageId=5100
Severity=Success
Facility=System
SymbolicName=APPERR2_5100
Language=English
Asia%0
.
Language=Polish
Azja%0
.
Language=Romanian
Asia%0
.
Language=Russian
Asia%0
.
Language=Spanish
Asia%0
.
Language=Turkish
Asia%0
.
Language=Chinese
亚洲%0
.
Language=Taiwanese
亞洲%0
.

MessageId=5101
Severity=Success
Facility=System
SymbolicName=APPERR2_5101
Language=English
Portugal%0
.
Language=Polish
Portugalia%0
.
Language=Romanian
Portugal%0
.
Language=Russian
Portugal%0
.
Language=Spanish
Portugal%0
.
Language=Turkish
Portugal%0
.
Language=Chinese
葡萄牙%0
.
Language=Taiwanese
葡萄牙%0
.

MessageId=5102
Severity=Success
Facility=System
SymbolicName=APPERR2_5102
Language=English
Finland%0
.
Language=Polish
Finlandia%0
.
Language=Romanian
Finland%0
.
Language=Russian
Finland%0
.
Language=Spanish
Finland%0
.
Language=Turkish
Finland%0
.
Language=Chinese
芬兰%0
.
Language=Taiwanese
芬蘭%0
.

MessageId=5103
Severity=Success
Facility=System
SymbolicName=APPERR2_5103
Language=English
Arabic%0
.
Language=Polish
Arabski%0
.
Language=Romanian
Arabic%0
.
Language=Russian
Arabic%0
.
Language=Spanish
Arabic%0
.
Language=Turkish
Arabic%0
.
Language=Chinese
阿拉伯语%0
.
Language=Taiwanese
阿拉伯文%0
.

MessageId=5104
Severity=Success
Facility=System
SymbolicName=APPERR2_5104
Language=English
Hebrew%0
.
Language=Polish
Hebrajski%0
.
Language=Romanian
Hebrew%0
.
Language=Russian
Hebrew%0
.
Language=Spanish
Hebrew%0
.
Language=Turkish
Hebrew%0
.
Language=Chinese
希伯来语%0
.
Language=Taiwanese
希伯來文%0
.

MessageId=5150
Severity=Success
Facility=System
SymbolicName=APPERR2_5150
Language=English
A power failure has occurred at %1.  Please terminate all activity with this server.
.
Language=Polish
Wystąpiła awaria zasilania na %1. Zakończ wszelkie działania na tym serwerze.
.
Language=Romanian
A power failure has occurred at %1.  Please terminate all activity with this server.
.
Language=Russian
A power failure has occurred at %1.  Please terminate all activity with this server.
.
Language=Spanish
A power failure has occurred at %1.  Please terminate all activity with this server.
.
Language=Turkish
A power failure has occurred at %1.  Please terminate all activity with this server.
.
Language=Chinese
%1 发生电源故障。请终止与此服务器的所有活动。
.
Language=Taiwanese
%1 發生電源故障。請終止與此伺服器的所有活動。
.

MessageId=5151
Severity=Success
Facility=System
SymbolicName=APPERR2_5151
Language=English
Power has been restored at %1.  Normal operations have resumed.
.
Language=Polish
Przywrócono zasilanie dla %1. Podjęto normalne działania.
.
Language=Romanian
Power has been restored at %1.  Normal operations have resumed.
.
Language=Russian
Power has been restored at %1.  Normal operations have resumed.
.
Language=Spanish
Power has been restored at %1.  Normal operations have resumed.
.
Language=Turkish
Power has been restored at %1.  Normal operations have resumed.
.
Language=Chinese
%1 的电源已恢复。已恢复正常运行。
.
Language=Taiwanese
%1 的電源已恢復。已恢復正常運作。
.

MessageId=5152
Severity=Success
Facility=System
SymbolicName=APPERR2_5152
Language=English
The UPS service is starting shut down at %1.
.
Language=Polish
Usługa UPS rozpoczyna zamykanie systemu na %1.
.
Language=Romanian
The UPS service is starting shut down at %1.
.
Language=Russian
The UPS service is starting shut down at %1.
.
Language=Spanish
The UPS service is starting shut down at %1.
.
Language=Turkish
The UPS service is starting shut down at %1.
.
Language=Chinese
UPS 服务正在 %1 开始关机。
.
Language=Taiwanese
UPS 服務正在 %1 開始關機。
.

MessageId=5153
Severity=Success
Facility=System
SymbolicName=APPERR2_5153
Language=English
The UPS service is about to perform final shut down.
.
Language=Polish
Usługa UPS za chwilę ostatecznie zamknie system.
.
Language=Romanian
The UPS service is about to perform final shut down.
.
Language=Russian
The UPS service is about to perform final shut down.
.
Language=Spanish
The UPS service is about to perform final shut down.
.
Language=Turkish
The UPS service is about to perform final shut down.
.
Language=Chinese
UPS 服务即将执行最终关机。
.
Language=Taiwanese
UPS 服務即將執行最終關機。
.

MessageId=5170
Severity=Success
Facility=System
SymbolicName=APPERR2_5170
Language=English
The Workstation must be started with the NET START command.
.
Language=Polish
Usługę Stacja robocza należy uruchamiać poleceniem NET START.
.
Language=Romanian
The Workstation must be started with the NET START command.
.
Language=Russian
The Workstation must be started with the NET START command.
.
Language=Spanish
The Workstation must be started with the NET START command.
.
Language=Turkish
The Workstation must be started with the NET START command.
.
Language=Chinese
必须使用 NET START 命令启动 Workstation。
.
Language=Taiwanese
必須使用 NET START 命令啟動 Workstation。
.

MessageId=5175
Severity=Success
Facility=System
SymbolicName=APPERR2_5175
Language=English
Remote IPC%0
.
Language=Polish
Zdalne wywołanie IPC%0
.
Language=Romanian
Remote IPC%0
.
Language=Russian
Remote IPC%0
.
Language=Spanish
Remote IPC%0
.
Language=Turkish
Remote IPC%0
.
Language=Chinese
远程 IPC%0
.
Language=Taiwanese
遠端 IPC%0
.

MessageId=5176
Severity=Success
Facility=System
SymbolicName=APPERR2_5176
Language=English
Remote Admin%0
.
Language=Polish
Administracja zdalna%0
.
Language=Romanian
Remote Admin%0
.
Language=Russian
Remote Admin%0
.
Language=Spanish
Remote Admin%0
.
Language=Turkish
Remote Admin%0
.
Language=Chinese
远程管理%0
.
Language=Taiwanese
遠端管理%0
.

MessageId=5177
Severity=Success
Facility=System
SymbolicName=APPERR2_5177
Language=English
Default share%0
.
Language=Polish
Domyślny udział%0
.
Language=Romanian
Default share%0
.
Language=Russian
Default share%0
.
Language=Spanish
Default share%0
.
Language=Turkish
Default share%0
.
Language=Chinese
默认共享%0
.
Language=Taiwanese
預設共用%0
.

MessageId=5178
Severity=Success
Facility=System
Language=English
User Profiles%0
.
Language=Polish
User Profiles%0
.
Language=Romanian
User Profiles%0
.
Language=Russian
User Profiles%0
.
Language=Spanish
User Profiles%0
.
Language=Turkish
User Profiles%0
.
Language=Chinese
User Profiles%0
.
Language=Taiwanese
User Profiles%0
.

MessageId=5280
Severity=Success
Facility=System
SymbolicName=APPERR2_5280
Language=English
The password entered is longer than 14 characters.  Computers
with Windows prior to Windows 2000 will not be able to use
this account. Do you want to continue this operation? %1: %0
.
Language=Polish
Wprowadzone hasło jest dłuższe niż 14 znaków. Komputery\n
z systemem Windows wcześniejszym niż Windows 2000 nie będą mogły używać\n
tego konta. Czy chcesz kontynuować tę operację? %1: %0
.
Language=Romanian
The password entered is longer than 14 characters.  Computers
with Windows prior to Windows 2000 will not be able to use
this account. Do you want to continue this operation? %1: %0
.
Language=Russian
The password entered is longer than 14 characters.  Computers
with Windows prior to Windows 2000 will not be able to use
this account. Do you want to continue this operation? %1: %0
.
Language=Spanish
The password entered is longer than 14 characters.  Computers
with Windows prior to Windows 2000 will not be able to use
this account. Do you want to continue this operation? %1: %0
.
Language=Turkish
The password entered is longer than 14 characters.  Computers
with Windows prior to Windows 2000 will not be able to use
this account. Do you want to continue this operation? %1: %0
.
Language=Chinese
输入的密码超过 14 个字符。运行早于 Windows 2000 的

Windows 版本的计算机将无法使用

此帐户。是否继续此操作？%1: %0
.
Language=Taiwanese
輸入的密碼超過 14 個字元。執行 Windows 2000 之前版本的

Windows 電腦將無法使用

此帳戶。是否要繼續此操作？%1: %0
.

MessageId=5281
Severity=Success
Facility=System
SymbolicName=APPERR2_5281
Language=English
%1 has a remembered connection to %2. Do you
want to overwrite the remembered connection? %3: %0
.
Language=Polish
%1 zapamiętał połączenie do %2. Czy chcesz\n
zastąpić zapamiętane połączenie? %3: %0
.
Language=Romanian
%1 has a remembered connection to %2. Do you
want to overwrite the remembered connection? %3: %0
.
Language=Russian
%1 has a remembered connection to %2. Do you
want to overwrite the remembered connection? %3: %0
.
Language=Spanish
%1 has a remembered connection to %2. Do you
want to overwrite the remembered connection? %3: %0
.
Language=Turkish
%1 has a remembered connection to %2. Do you
want to overwrite the remembered connection? %3: %0
.
Language=Chinese
%1 有一个到 %2 的已记住的连接。是否

要覆盖该已记住的连接？%3: %0
.
Language=Taiwanese
%1 已有連往 %2 的已記憶連線。您

要覆寫該已記憶連線嗎？%3: %0
.

MessageId=5282
Severity=Success
Facility=System
SymbolicName=APPERR2_5282
Language=English
Do you want to resume loading the profile?  The command which
caused the error will be ignored. %1: %0
.
Language=Polish
Czy chcesz wznowić ładowanie profilu? Polecenie, które\n
spowodowało błąd, zostanie zignorowane. %1: %0
.
Language=Romanian
Do you want to resume loading the profile?  The command which
caused the error will be ignored. %1: %0
.
Language=Russian
Do you want to resume loading the profile?  The command which
caused the error will be ignored. %1: %0
.
Language=Spanish
Do you want to resume loading the profile?  The command which
caused the error will be ignored. %1: %0
.
Language=Turkish
Do you want to resume loading the profile?  The command which
caused the error will be ignored. %1: %0
.
Language=Chinese
是否要继续加载配置文件？导致该错误的

命令将被忽略。%1: %0
.
Language=Taiwanese
是否要繼續載入設定檔？導致錯誤的

命令將被忽略。%1: %0
.

MessageId=5284
Severity=Success
Facility=System
SymbolicName=APPERR2_5284
Language=English
Do you want to continue this operation? %1: %0
.
Language=Polish
Czy chcesz kontynuować tę operację? %1: %0
.
Language=Romanian
Do you want to continue this operation? %1: %0
.
Language=Russian
Do you want to continue this operation? %1: %0
.
Language=Spanish
Do you want to continue this operation? %1: %0
.
Language=Turkish
Do you want to continue this operation? %1: %0
.
Language=Chinese
是否要继续此操作？%1: %0
.
Language=Taiwanese
是否要繼續此操作？%1: %0
.

MessageId=5285
Severity=Success
Facility=System
SymbolicName=APPERR2_5285
Language=English
Do you want to add this? %1: %0
.
Language=Polish
Czy chcesz dodać ten element? %1: %0
.
Language=Romanian
Do you want to add this? %1: %0
.
Language=Russian
Do you want to add this? %1: %0
.
Language=Spanish
Do you want to add this? %1: %0
.
Language=Turkish
Do you want to add this? %1: %0
.
Language=Chinese
是否要添加此项？%1: %0
.
Language=Taiwanese
是否要新增此項目？%1: %0
.

MessageId=5286
Severity=Success
Facility=System
SymbolicName=APPERR2_5286
Language=English
Do you want to continue this operation? %1: %0
.
Language=Polish
Czy chcesz kontynuować tę operację? %1: %0
.
Language=Romanian
Do you want to continue this operation? %1: %0
.
Language=Russian
Do you want to continue this operation? %1: %0
.
Language=Spanish
Do you want to continue this operation? %1: %0
.
Language=Turkish
Do you want to continue this operation? %1: %0
.
Language=Chinese
是否要继续此操作？%1: %0
.
Language=Taiwanese
是否要繼續此操作？%1: %0
.

MessageId=5287
Severity=Success
Facility=System
SymbolicName=APPERR2_5287
Language=English
Is it OK to start it? %1: %0
.
Language=Polish
Czy można uruchomić ten element? %1: %0
.
Language=Romanian
Is it OK to start it? %1: %0
.
Language=Russian
Is it OK to start it? %1: %0
.
Language=Spanish
Is it OK to start it? %1: %0
.
Language=Turkish
Is it OK to start it? %1: %0
.
Language=Chinese
确定要启动它吗？%1: %0
.
Language=Taiwanese
確定要啟動嗎？%1: %0
.

MessageId=5288
Severity=Success
Facility=System
SymbolicName=APPERR2_5288
Language=English
Do you want to start the Workstation service? %1: %0
.
Language=Polish
Czy chcesz uruchomić usługę Stacja robocza? %1: %0
.
Language=Romanian
Do you want to start the Workstation service? %1: %0
.
Language=Russian
Do you want to start the Workstation service? %1: %0
.
Language=Spanish
Do you want to start the Workstation service? %1: %0
.
Language=Turkish
Do you want to start the Workstation service? %1: %0
.
Language=Chinese
是否要启动 Workstation 服务？%1: %0
.
Language=Taiwanese
是否要啟動 Workstation 服務？%1: %0
.

MessageId=5289
Severity=Success
Facility=System
SymbolicName=APPERR2_5289
Language=English
Is it OK to continue disconnecting and force them closed? %1: %0
.
Language=Polish
Czy można kontynuować rozłączanie i wymusić zamknięcia? %1: %0
.
Language=Romanian
Is it OK to continue disconnecting and force them closed? %1: %0
.
Language=Russian
Is it OK to continue disconnecting and force them closed? %1: %0
.
Language=Spanish
Is it OK to continue disconnecting and force them closed? %1: %0
.
Language=Turkish
Is it OK to continue disconnecting and force them closed? %1: %0
.
Language=Chinese
确定要继续断开连接并强制关闭它们吗？%1: %0
.
Language=Taiwanese
確定要繼續中斷連線並強制關閉嗎？%1: %0
.


MessageId=5290
Severity=Success
Facility=System
SymbolicName=APPERR2_5290
Language=English
The printer does not exist.  Do you want to create it? %1: %0
.
Language=Polish
Drukarka nie istnieje.  Czy chcesz ją utworzyć? %1: %0
.
Language=Romanian
The printer does not exist.  Do you want to create it? %1: %0
.
Language=Russian
The printer does not exist.  Do you want to create it? %1: %0
.
Language=Spanish
The printer does not exist.  Do you want to create it? %1: %0
.
Language=Turkish
The printer does not exist.  Do you want to create it? %1: %0
.
Language=Chinese
该打印机不存在。是否要创建它？%1: %0
.
Language=Taiwanese
該印表機不存在。是否要建立？%1: %0
.

MessageId=5291
Severity=Success
Facility=System
SymbolicName=APPERR2_5291
Language=English
Never%0
.
Language=Polish
Nigdy%0
.
Language=Romanian
Never%0
.
Language=Russian
Never%0
.
Language=Spanish
Never%0
.
Language=Turkish
Never%0
.
Language=Chinese
从不%0
.
Language=Taiwanese
永不%0
.

MessageId=5292
Severity=Success
Facility=System
SymbolicName=APPERR2_5292
Language=English
Never%0
.
Language=Polish
Nigdy%0
.
Language=Romanian
Never%0
.
Language=Russian
Never%0
.
Language=Spanish
Never%0
.
Language=Turkish
Never%0
.
Language=Chinese
从不%0
.
Language=Taiwanese
永不%0
.

MessageId=5293
Severity=Success
Facility=System
SymbolicName=APPERR2_5293
Language=English
Never%0
.
Language=Polish
Nigdy%0
.
Language=Romanian
Never%0
.
Language=Russian
Never%0
.
Language=Spanish
Never%0
.
Language=Turkish
Never%0
.
Language=Chinese
从不%0
.
Language=Taiwanese
永不%0
.

MessageId=5295
Severity=Success
Facility=System
SymbolicName=APPERR2_5295
Language=English
NET.HLP%0
.
Language=Polish
NET.HLP%0
.
Language=Romanian
NET.HLP%0
.
Language=Russian
NET.HLP%0
.
Language=Spanish
NET.HLP%0
.
Language=Turkish
NET.HLP%0
.
Language=Chinese
NET.HLP%0
.
Language=Taiwanese
NET.HLP%0
.

MessageId=5296
Severity=Success
Facility=System
SymbolicName=APPERR2_5296
Language=English
NET.HLP%0
.
Language=Polish
NET.HLP%0
.
Language=Romanian
NET.HLP%0
.
Language=Russian
NET.HLP%0
.
Language=Spanish
NET.HLP%0
.
Language=Turkish
NET.HLP%0
.
Language=Chinese
NET.HLP%0
.
Language=Taiwanese
NET.HLP%0
.


;
; ncberr.h (non-public) message definitions (5300 - 5499 NRCERR_BASE)
;

MessageId=5297
Severity=Success
Facility=System
Language=English
Deny%0
.
Language=Polish
Deny%0
.
Language=Romanian
Deny%0
.
Language=Russian
Deny%0
.
Language=Spanish
Deny%0
.
Language=Turkish
Deny%0
.
Language=Chinese
Deny%0
.
Language=Taiwanese
Deny%0
.

MessageId=5300
Severity=Success
Facility=System
SymbolicName=NRCERR_5300
Language=English
The network control block (NCB) request completed successfully.
The NCB is the data.
.
Language=Polish
Pomyślnie zakończono żądanie bloku sterowania siecią (NCB).\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The network control block (NCB) request completed successfully.
The NCB is the data.
.
Language=Russian
The network control block (NCB) request completed successfully.
The NCB is the data.
.
Language=Spanish
The network control block (NCB) request completed successfully.
The NCB is the data.
.
Language=Turkish
The network control block (NCB) request completed successfully.
The NCB is the data.
.
Language=Chinese
网络控制块（NCB）请求已成功完成。

NCB 即为数据。
.
Language=Taiwanese
網路控制區塊（NCB）要求已成功完成。

NCB 即為資料。
.

MessageId=5301
Severity=Success
Facility=System
SymbolicName=NRCERR_5301
Language=English
Illegal network control block (NCB) buffer length on SEND DATAGRAM,
SEND BROADCAST, ADAPTER STATUS, or SESSION STATUS.
The NCB is the data.
.
Language=Polish
Niedozwolona długość buforu bloku sterowania siecią (NCB) na SEND DATAGRAM,\n
SEND BROADCAST, ADAPTER STATUS, lub SESSION STATUS.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
Illegal network control block (NCB) buffer length on SEND DATAGRAM,
SEND BROADCAST, ADAPTER STATUS, or SESSION STATUS.
The NCB is the data.
.
Language=Russian
Illegal network control block (NCB) buffer length on SEND DATAGRAM,
SEND BROADCAST, ADAPTER STATUS, or SESSION STATUS.
The NCB is the data.
.
Language=Spanish
Illegal network control block (NCB) buffer length on SEND DATAGRAM,
SEND BROADCAST, ADAPTER STATUS, or SESSION STATUS.
The NCB is the data.
.
Language=Turkish
Illegal network control block (NCB) buffer length on SEND DATAGRAM,
SEND BROADCAST, ADAPTER STATUS, or SESSION STATUS.
The NCB is the data.
.
Language=Chinese
SEND DATAGRAM、SEND BROADCAST、ADAPTER STATUS 或 SESSION STATUS 上的

网络控制块（NCB）缓冲区长度非法。

NCB 即为数据。
.
Language=Taiwanese
SEND DATAGRAM、SEND BROADCAST、ADAPTER STATUS 或 SESSION STATUS 上的

網路控制區塊（NCB）緩衝區長度不合法。

NCB 即為資料。
.

MessageId=5302
Severity=Success
Facility=System
SymbolicName=NRCERR_5302
Language=English
The data descriptor array specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Polish
Tablica deskryptorów danych określona w bloku sterowania siecią (NCB)\n
jest nieprawidłowa.  Przedstawione dane to blok NCB.
.
Language=Romanian
The data descriptor array specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Russian
The data descriptor array specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Spanish
The data descriptor array specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Turkish
The data descriptor array specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Chinese
网络控制块（NCB）中指定的数据描述符数组

无效。NCB 即为数据。
.
Language=Taiwanese
網路控制區塊（NCB）中指定的資料描述元陣列

無效。NCB 即為資料。
.

MessageId=5303
Severity=Success
Facility=System
SymbolicName=NRCERR_5303
Language=English
The command specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Polish
Polecenie określone w bloku sterowania siecią (NCB) jest niedozwolone.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The command specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Russian
The command specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Spanish
The command specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Turkish
The command specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Chinese
网络控制块（NCB）中指定的命令非法。

NCB 即为数据。
.
Language=Taiwanese
網路控制區塊（NCB）中指定的命令不合法。

NCB 即為資料。
.

MessageId=5304
Severity=Success
Facility=System
SymbolicName=NRCERR_5304
Language=English
The message correlator specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Polish
Korelator komunikatów określony w bloku sterowania siecią (NCB) jest\n
nieprawidłowy.  Przedstawione dane to blok NCB.
.
Language=Romanian
The message correlator specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Russian
The message correlator specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Spanish
The message correlator specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Turkish
The message correlator specified in the network control block (NCB) is
invalid.  The NCB is the data.
.
Language=Chinese
网络控制块（NCB）中指定的消息关联器

无效。NCB 即为数据。
.
Language=Taiwanese
網路控制區塊（NCB）中指定的訊息關聯器

無效。NCB 即為資料。
.

MessageId=5305
Severity=Success
Facility=System
SymbolicName=NRCERR_5305
Language=English
A network control block (NCB) command timed-out.  The session may have
terminated abnormally.  The NCB is the data.
.
Language=Polish
Upłynął limit czasu bloku sterowania siecią (NCB). Być może sesja\n
została zakończona w sposób niestandardowy.  Przedstawione dane to blok NCB
.
Language=Romanian
A network control block (NCB) command timed-out.  The session may have
terminated abnormally.  The NCB is the data.
.
Language=Russian
A network control block (NCB) command timed-out.  The session may have
terminated abnormally.  The NCB is the data.
.
Language=Spanish
A network control block (NCB) command timed-out.  The session may have
terminated abnormally.  The NCB is the data.
.
Language=Turkish
A network control block (NCB) command timed-out.  The session may have
terminated abnormally.  The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 命令超时。会话可能已

异常终止。NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 命令逾時。工作階段可能已

異常終止。NCB 是資料。
.

MessageId=5306
Severity=Success
Facility=System
SymbolicName=NRCERR_5306
Language=English
An incomplete network control block (NCB) message was received.
The NCB is the data.
.
Language=Polish
Odebrano niepełny komunikat bloku sterowania siecią (NCB).\n
Przedstawione dane to blok NCB.
.
Language=Romanian
An incomplete network control block (NCB) message was received.
The NCB is the data.
.
Language=Russian
An incomplete network control block (NCB) message was received.
The NCB is the data.
.
Language=Spanish
An incomplete network control block (NCB) message was received.
The NCB is the data.
.
Language=Turkish
An incomplete network control block (NCB) message was received.
The NCB is the data.
.
Language=Chinese
收到不完整的网络控制块 (NCB) 消息。

NCB 是数据。
.
Language=Taiwanese
收到不完整的網路控制區塊 (NCB) 訊息。

NCB 是資料。
.

MessageId=5307
Severity=Success
Facility=System
SymbolicName=NRCERR_5307
Language=English
The buffer address specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Polish
Adres buforu określony w bloku sterowania siecią (NCB) jest niedozwolony.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The buffer address specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Russian
The buffer address specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Spanish
The buffer address specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Turkish
The buffer address specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 中指定的缓冲区地址不合法。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 中指定的緩衝區位址不合法。

NCB 是資料。
.

MessageId=5308
Severity=Success
Facility=System
SymbolicName=NRCERR_5308
Language=English
The session number specified in the network control block (NCB) is not active.
The NCB is the data.
.
Language=Polish
Numer sesji określony w bloku sterowania siecią (NCB) nie jest aktywny.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The session number specified in the network control block (NCB) is not active.
The NCB is the data.
.
Language=Russian
The session number specified in the network control block (NCB) is not active.
The NCB is the data.
.
Language=Spanish
The session number specified in the network control block (NCB) is not active.
The NCB is the data.
.
Language=Turkish
The session number specified in the network control block (NCB) is not active.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 中指定的会话号未处于活动状态。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 中指定的工作階段編號未在使用中。

NCB 是資料。
.

MessageId=5309
Severity=Success
Facility=System
SymbolicName=NRCERR_5309
Language=English
No resource was available in the network adapter.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Na karcie sieciowej nie były dostępne żadne zasoby.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
No resource was available in the network adapter.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
No resource was available in the network adapter.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
No resource was available in the network adapter.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
No resource was available in the network adapter.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
网络适配器中没有可用资源。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
網路介面卡中沒有可用資源。

網路控制區塊 (NCB) 要求遭到拒絕。NCB 是資料。
.

MessageId=5310
Severity=Success
Facility=System
SymbolicName=NRCERR_5310
Language=English
The session specified in the network control block (NCB) was closed.
The NCB is the data.
.
Language=Polish
Sesja określona w bloku sterowania siecią (NCB) została zamknięta.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The session specified in the network control block (NCB) was closed.
The NCB is the data.
.
Language=Russian
The session specified in the network control block (NCB) was closed.
The NCB is the data.
.
Language=Spanish
The session specified in the network control block (NCB) was closed.
The NCB is the data.
.
Language=Turkish
The session specified in the network control block (NCB) was closed.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 中指定的会话已关闭。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 中指定的工作階段已關閉。

NCB 是資料。
.

MessageId=5311
Severity=Success
Facility=System
SymbolicName=NRCERR_5311
Language=English
The network control block (NCB) command was canceled.
The NCB is the data.
.
Language=Polish
Anulowano polecenie bloku sterowania siecią (NCB).\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The network control block (NCB) command was canceled.
The NCB is the data.
.
Language=Russian
The network control block (NCB) command was canceled.
The NCB is the data.
.
Language=Spanish
The network control block (NCB) command was canceled.
The NCB is the data.
.
Language=Turkish
The network control block (NCB) command was canceled.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 命令已取消。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 命令已取消。

NCB 是資料。
.

MessageId=5312
Severity=Success
Facility=System
SymbolicName=NRCERR_5312
Language=English
The message segment specified in the network control block (NCB) is
illogical.  The NCB is the data.
.
Language=Polish
Segment komunikatów określony w bloku sterowania siecią (NCB) jest\n
nielogiczny.  Przedstawione dane to blok NCB.
.
Language=Romanian
The message segment specified in the network control block (NCB) is
illogical.  The NCB is the data.
.
Language=Russian
The message segment specified in the network control block (NCB) is
illogical.  The NCB is the data.
.
Language=Spanish
The message segment specified in the network control block (NCB) is
illogical.  The NCB is the data.
.
Language=Turkish
The message segment specified in the network control block (NCB) is
illogical.  The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 中指定的消息段

不合逻辑。NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 中指定的訊息區段

不合邏輯。NCB 是資料。
.

MessageId=5313
Severity=Success
Facility=System
SymbolicName=NRCERR_5313
Language=English
The name already exists in the local adapter name table.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Ta nazwa istnieje już w tabeli nazw karty lokalnej.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
The name already exists in the local adapter name table.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
The name already exists in the local adapter name table.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
The name already exists in the local adapter name table.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
The name already exists in the local adapter name table.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
该名称已存在于本地适配器名称表中。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
該名稱已存在於本機介面卡名稱表格中。

網路控制區塊 (NCB) 要求遭到拒絕。NCB 是資料。
.

MessageId=5314
Severity=Success
Facility=System
SymbolicName=NRCERR_5314
Language=English
The network adapter name table is full.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Tabela nazw karty sieciowej jest zapełniona.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
The network adapter name table is full.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
The network adapter name table is full.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
The network adapter name table is full.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
The network adapter name table is full.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
网络适配器名称表已满。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
網路介面卡名稱表格已滿。

網路控制區塊 (NCB) 要求遭到拒絕。NCB 是資料。
.

MessageId=5315
Severity=Success
Facility=System
SymbolicName=NRCERR_5315
Language=English
The network name has active sessions and is now de-registered.
The network control block (NCB) command completed.  The NCB is the data.
.
Language=Polish
Nazwa sieciowa ma aktywne sesje i jest obecnie wyrejestrowywana.\n
Zakończono realizację polecenia bloku sterowania siecią (NCB). Przedstawione dane to blok NCB.
.
Language=Romanian
The network name has active sessions and is now de-registered.
The network control block (NCB) command completed.  The NCB is the data.
.
Language=Russian
The network name has active sessions and is now de-registered.
The network control block (NCB) command completed.  The NCB is the data.
.
Language=Spanish
The network name has active sessions and is now de-registered.
The network control block (NCB) command completed.  The NCB is the data.
.
Language=Turkish
The network name has active sessions and is now de-registered.
The network control block (NCB) command completed.  The NCB is the data.
.
Language=Chinese
该网络名称存在活动会话，现已取消注册。

网络控制块 (NCB) 命令已完成。NCB 是数据。
.
Language=Taiwanese
該網路名稱有使用中的工作階段，現在已取消註冊。

網路控制區塊 (NCB) 命令已完成。NCB 是資料。
.

MessageId=5316
Severity=Success
Facility=System
SymbolicName=NRCERR_5316
Language=English
A previously issued Receive Lookahead command is active
for this session.  The network control block (NCB) command was rejected.
The NCB is the data.
.
Language=Polish
Wcześniej wydane polecenie Receive Lookahead jest aktywne dla tej sesji\n
Odrzucono polecenie bloku sterowania siecią (NCB).\n
Przedstawione dane to blok NCB.
.
Language=Romanian
A previously issued Receive Lookahead command is active
for this session.  The network control block (NCB) command was rejected.
The NCB is the data.
.
Language=Russian
A previously issued Receive Lookahead command is active
for this session.  The network control block (NCB) command was rejected.
The NCB is the data.
.
Language=Spanish
A previously issued Receive Lookahead command is active
for this session.  The network control block (NCB) command was rejected.
The NCB is the data.
.
Language=Turkish
A previously issued Receive Lookahead command is active
for this session.  The network control block (NCB) command was rejected.
The NCB is the data.
.
Language=Chinese
之前发出的 Receive Lookahead 命令在此会话中

处于活动状态。网络控制块 (NCB) 命令被拒绝。

NCB 是数据。
.
Language=Taiwanese
先前發出的 Receive Lookahead 命令正在此工作階段中

處於使用中狀態。網路控制區塊 (NCB) 命令遭到拒絕。

NCB 是資料。
.

MessageId=5317
Severity=Success
Facility=System
SymbolicName=NRCERR_5317
Language=English
The local session table is full. The network control block (NCB) request was refused.
The NCB is the data.
.
Language=Polish
Tabela sesji lokalnej jest zapełniona. Odmówiono realizacji żądania bloku sterowania siecią (NCB).\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The local session table is full. The network control block (NCB) request was refused.
The NCB is the data.
.
Language=Russian
The local session table is full. The network control block (NCB) request was refused.
The NCB is the data.
.
Language=Spanish
The local session table is full. The network control block (NCB) request was refused.
The NCB is the data.
.
Language=Turkish
The local session table is full. The network control block (NCB) request was refused.
The NCB is the data.
.
Language=Chinese
本地会话表已满。网络控制块 (NCB) 请求被拒绝。

NCB 是数据。
.
Language=Taiwanese
本機工作階段表格已滿。網路控制區塊 (NCB) 要求遭到拒絕。

NCB 是資料。
.

MessageId=5318
Severity=Success
Facility=System
SymbolicName=NRCERR_5318
Language=English
A network control block (NCB) session open was rejected.  No LISTEN is outstanding
on the remote computer.  The NCB is the data.
.
Language=Polish
Odrzucono otwarcie sesji bloku sterowania siecią (NCB). Na zdalnym komputerze\n
nie pozostała żadna zaległa operacja LISTEN. Przedstawione dane to blok NCB.
.
Language=Romanian
A network control block (NCB) session open was rejected.  No LISTEN is outstanding
on the remote computer.  The NCB is the data.
.
Language=Russian
A network control block (NCB) session open was rejected.  No LISTEN is outstanding
on the remote computer.  The NCB is the data.
.
Language=Spanish
A network control block (NCB) session open was rejected.  No LISTEN is outstanding
on the remote computer.  The NCB is the data.
.
Language=Turkish
A network control block (NCB) session open was rejected.  No LISTEN is outstanding
on the remote computer.  The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 会话打开请求被拒绝。远程计算机上没有未完成的

LISTEN。NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 工作階段開啟遭到拒絕。遠端電腦上沒有未完成的

LISTEN。NCB 是資料。
.

MessageId=5319
Severity=Success
Facility=System
SymbolicName=NRCERR_5319
Language=English
The name number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Polish
Numer nazwy określony w bloku sterowania siecią (NCB) jest niedozwolony.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The name number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Russian
The name number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Spanish
The name number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Turkish
The name number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 中指定的名称编号不合法。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 中指定的名稱編號不合法。

NCB 是資料。
.

MessageId=5320
Severity=Success
Facility=System
SymbolicName=NRCERR_5320
Language=English
The call name specified in the network control block (NCB) cannot be found or
did not answer.  The NCB is the data.
.
Language=Polish
Nie można znaleźć nazwy wywołania określonej w bloku sterowania siecią (NCB)\n
lub wywołanie pozostało bez odpowiedzi.  Przedstawione dane to blok NCB.
.
Language=Romanian
The call name specified in the network control block (NCB) cannot be found or
did not answer.  The NCB is the data.
.
Language=Russian
The call name specified in the network control block (NCB) cannot be found or
did not answer.  The NCB is the data.
.
Language=Spanish
The call name specified in the network control block (NCB) cannot be found or
did not answer.  The NCB is the data.
.
Language=Turkish
The call name specified in the network control block (NCB) cannot be found or
did not answer.  The NCB is the data.
.
Language=Chinese
找不到网络控制块 (NCB) 中指定的呼叫名称，或

对方未应答。NCB 是数据。
.
Language=Taiwanese
找不到網路控制區塊 (NCB) 中指定的呼叫名稱，或

未回應。NCB 是資料。
.

MessageId=5321
Severity=Success
Facility=System
SymbolicName=NRCERR_5321
Language=English
The name specified in the network control block (NCB) was not found.  Cannot put '*' or
00h in the NCB name.  The NCB is the data.
.
Language=Polish
Nie znaleziono nazwy określonej w bloku sterowania siecią (NCB).\n
Nie można umieścić '*' lub 00h w nazwie NCB.  Przedstawione dane to blok NCB.
.
Language=Romanian
The name specified in the network control block (NCB) was not found.  Cannot put '*' or
00h in the NCB name.  The NCB is the data.
.
Language=Russian
The name specified in the network control block (NCB) was not found.  Cannot put '*' or
00h in the NCB name.  The NCB is the data.
.
Language=Spanish
The name specified in the network control block (NCB) was not found.  Cannot put '*' or
00h in the NCB name.  The NCB is the data.
.
Language=Turkish
The name specified in the network control block (NCB) was not found.  Cannot put '*' or
00h in the NCB name.  The NCB is the data.
.
Language=Chinese
找不到网络控制块 (NCB) 中指定的名称。不能在 NCB 名称中

放入“*”或 00h。NCB 是数据。
.
Language=Taiwanese
找不到網路控制區塊 (NCB) 中指定的名稱。無法在 NCB 名稱中

放入 '*' 或 00h。NCB 是資料。
.

MessageId=5322
Severity=Success
Facility=System
SymbolicName=NRCERR_5322
Language=English
The name specified in the network control block (NCB) is in use on a remote adapter.
The NCB is the data.
.
Language=Polish
Nazwa określona w bloku sterowania siecią (NCB) jest używana na karcie zdalnej.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The name specified in the network control block (NCB) is in use on a remote adapter.
The NCB is the data.
.
Language=Russian
The name specified in the network control block (NCB) is in use on a remote adapter.
The NCB is the data.
.
Language=Spanish
The name specified in the network control block (NCB) is in use on a remote adapter.
The NCB is the data.
.
Language=Turkish
The name specified in the network control block (NCB) is in use on a remote adapter.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 中指定的名称正在远程适配器上使用。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 中指定的名稱正在遠端介面卡上使用。

NCB 是資料。
.

MessageId=5323
Severity=Success
Facility=System
SymbolicName=NRCERR_5323
Language=English
The name specified in the network control block (NCB) has been deleted.
The NCB is the data.
.
Language=Polish
Nazwa określona w bloku sterowania siecią (NCB) została usunięta.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The name specified in the network control block (NCB) has been deleted.
The NCB is the data.
.
Language=Russian
The name specified in the network control block (NCB) has been deleted.
The NCB is the data.
.
Language=Spanish
The name specified in the network control block (NCB) has been deleted.
The NCB is the data.
.
Language=Turkish
The name specified in the network control block (NCB) has been deleted.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 中指定的名称已被删除。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 中指定的名稱已被刪除。

NCB 是資料。
.

MessageId=5324
Severity=Success
Facility=System
SymbolicName=NRCERR_5324
Language=English
The session specified in the network control block (NCB) ended abnormally.
The NCB is the data.
.
Language=Polish
Sesja określona w bloku sterowania siecią (NCB) została zakończona w sposób niestandardowy.\n
Przedstawione dane to blok sterowania siecią (NCB).
.
Language=Romanian
The session specified in the network control block (NCB) ended abnormally.
The NCB is the data.
.
Language=Russian
The session specified in the network control block (NCB) ended abnormally.
The NCB is the data.
.
Language=Spanish
The session specified in the network control block (NCB) ended abnormally.
The NCB is the data.
.
Language=Turkish
The session specified in the network control block (NCB) ended abnormally.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 中指定的会话异常结束。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 中指定的工作階段異常結束。

NCB 是資料。
.

MessageId=5325
Severity=Success
Facility=System
SymbolicName=NRCERR_5325
Language=English
The network protocol has detected two or more identical
names on the network.	The network control block (NCB) is the data.
.
Language=Polish
Protokół sieciowy wykrył w sieci przynajmniej dwie identyczne nazwy.\n
Przedstawione dane to blok sterowania siecią (NCB).
.
Language=Romanian
The network protocol has detected two or more identical
names on the network.	The network control block (NCB) is the data.
.
Language=Russian
The network protocol has detected two or more identical
names on the network.	The network control block (NCB) is the data.
.
Language=Spanish
The network protocol has detected two or more identical
names on the network.	The network control block (NCB) is the data.
.
Language=Turkish
The network protocol has detected two or more identical
names on the network.	The network control block (NCB) is the data.
.
Language=Chinese
网络协议在网络上检测到两个或更多

相同的名称。	网络控制块 (NCB) 是数据。
.
Language=Taiwanese
網路通訊協定在網路上偵測到兩個或多個

相同的名稱。	網路控制區塊 (NCB) 是資料。
.

MessageId=5326
Severity=Success
Facility=System
SymbolicName=NRCERR_5326
Language=English
An unexpected protocol packet was received.  There may be an
incompatible remote device.  The network control block (NCB) is the data.
.
Language=Polish
Odebrano nieoczekiwany pakiet protokołu. Może to oznaczać niezgodne urządzenie\n
zdalne.  Przedstawione dane to blok sterowania siecią (NCB).
.
Language=Romanian
An unexpected protocol packet was received.  There may be an
incompatible remote device.  The network control block (NCB) is the data.
.
Language=Russian
An unexpected protocol packet was received.  There may be an
incompatible remote device.  The network control block (NCB) is the data.
.
Language=Spanish
An unexpected protocol packet was received.  There may be an
incompatible remote device.  The network control block (NCB) is the data.
.
Language=Turkish
An unexpected protocol packet was received.  There may be an
incompatible remote device.  The network control block (NCB) is the data.
.
Language=Chinese
收到意外的协议数据包。可能存在

不兼容的远程设备。网络控制块 (NCB) 是数据。
.
Language=Taiwanese
收到未預期的通訊協定封包。可能存在

不相容的遠端裝置。網路控制區塊 (NCB) 是資料。
.

MessageId=5333
Severity=Success
Facility=System
SymbolicName=NRCERR_5333
Language=English
The NetBIOS interface is busy.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Interfejs NetBIOS jest zajęty.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
The NetBIOS interface is busy.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
The NetBIOS interface is busy.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
The NetBIOS interface is busy.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
The NetBIOS interface is busy.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
NetBIOS 接口正忙。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
NetBIOS 介面忙碌中。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5334
Severity=Success
Facility=System
SymbolicName=NRCERR_5334
Language=English
There are too many network control block (NCB) commands outstanding.
The NCB request was refused.  The NCB is the data.
.
Language=Polish
Jest za dużo zaległych poleceń bloków sterowania siecią (NCB).\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB). Przedstawione dane to blok NCB.
.
Language=Romanian
There are too many network control block (NCB) commands outstanding.
The NCB request was refused.  The NCB is the data.
.
Language=Russian
There are too many network control block (NCB) commands outstanding.
The NCB request was refused.  The NCB is the data.
.
Language=Spanish
There are too many network control block (NCB) commands outstanding.
The NCB request was refused.  The NCB is the data.
.
Language=Turkish
There are too many network control block (NCB) commands outstanding.
The NCB request was refused.  The NCB is the data.
.
Language=Chinese
未完成的网络控制块 (NCB) 命令过多。

NCB 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
未完成的網路控制區塊 (NCB) 命令過多。

NCB 要求已被拒絕。NCB 是資料。
.

MessageId=5335
Severity=Success
Facility=System
SymbolicName=NRCERR_5335
Language=English
The adapter number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Polish
Numer karty określony w bloku sterowania siecią (NCB) jest niedozwolony.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The adapter number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Russian
The adapter number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Spanish
The adapter number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Turkish
The adapter number specified in the network control block (NCB) is illegal.
The NCB is the data.
.
Language=Chinese
在网络控制块 (NCB) 中指定的适配器编号不合法。

NCB 是数据。
.
Language=Taiwanese
在網路控制區塊 (NCB) 中指定的介面卡編號不合法。

NCB 是資料。
.

MessageId=5336
Severity=Success
Facility=System
SymbolicName=NRCERR_5336
Language=English
The network control block (NCB) command completed while a cancel was occurring.
The NCB is the data.
.
Language=Polish
Kończono wykonywanie polecenia bloku sterowania siecią (NCB), gdy nastąpiło anulowanie.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The network control block (NCB) command completed while a cancel was occurring.
The NCB is the data.
.
Language=Russian
The network control block (NCB) command completed while a cancel was occurring.
The NCB is the data.
.
Language=Spanish
The network control block (NCB) command completed while a cancel was occurring.
The NCB is the data.
.
Language=Turkish
The network control block (NCB) command completed while a cancel was occurring.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 命令在取消过程中已完成。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 命令在進行取消時已完成。

NCB 是資料。
.

MessageId=5337
Severity=Success
Facility=System
SymbolicName=NRCERR_5337
Language=English
The name specified in the network control block (NCB) is reserved.
The NCB is the data.
.
Language=Polish
Nazwa określona w bloku sterowania siecią (NCB) jest zastrzeżona.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The name specified in the network control block (NCB) is reserved.
The NCB is the data.
.
Language=Russian
The name specified in the network control block (NCB) is reserved.
The NCB is the data.
.
Language=Spanish
The name specified in the network control block (NCB) is reserved.
The NCB is the data.
.
Language=Turkish
The name specified in the network control block (NCB) is reserved.
The NCB is the data.
.
Language=Chinese
在网络控制块 (NCB) 中指定的名称是保留名称。

NCB 是数据。
.
Language=Taiwanese
在網路控制區塊 (NCB) 中指定的名稱為保留名稱。

NCB 是資料。
.

MessageId=5338
Severity=Success
Facility=System
SymbolicName=NRCERR_5338
Language=English
The network control block (NCB) command is not valid to cancel.
The NCB is the data.
.
Language=Polish
Tego polecenia bloku sterowania siecią (NCB) nie można anulować.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The network control block (NCB) command is not valid to cancel.
The NCB is the data.
.
Language=Russian
The network control block (NCB) command is not valid to cancel.
The NCB is the data.
.
Language=Spanish
The network control block (NCB) command is not valid to cancel.
The NCB is the data.
.
Language=Turkish
The network control block (NCB) command is not valid to cancel.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 命令无效，无法取消。

NCB 是数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 命令無效，無法取消。

NCB 是資料。
.

MessageId=5351
Severity=Success
Facility=System
SymbolicName=NRCERR_5351
Language=English
There are multiple network control block (NCB) requests for the same session.
The NCB request was refused.  The NCB is the data.
.
Language=Polish
Istnieje wiele żądań bloku sterowania siecią (NCB) dla tej samej sesji.\n
Odmówiono realizacji żądania NCB.  Przedstawione dane to blok NCB.
.
Language=Romanian
There are multiple network control block (NCB) requests for the same session.
The NCB request was refused.  The NCB is the data.
.
Language=Russian
There are multiple network control block (NCB) requests for the same session.
The NCB request was refused.  The NCB is the data.
.
Language=Spanish
There are multiple network control block (NCB) requests for the same session.
The NCB request was refused.  The NCB is the data.
.
Language=Turkish
There are multiple network control block (NCB) requests for the same session.
The NCB request was refused.  The NCB is the data.
.
Language=Chinese
同一会话存在多个网络控制块 (NCB) 请求。

NCB 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
相同工作階段有多個網路控制區塊 (NCB) 要求。

NCB 要求已被拒絕。NCB 是資料。
.

MessageId=5352
Severity=Success
Facility=System
SymbolicName=NRCERR_5352
Language=English
There has been a network adapter error. The only NetBIOS
command that may be issued is an NCB RESET. The network control block (NCB) is
the data.
.
Language=Polish
Wystąpiła awaria karty sieciowej. Jedyne polecenie systemu NetBIOS, jakie można\n
wydać, to polecenie NCB RESET. Przedstawione dane to\n
blok sterowania siecią (NCB).
.
Language=Romanian
There has been a network adapter error. The only NetBIOS
command that may be issued is an NCB RESET. The network control block (NCB) is
the data.
.
Language=Russian
There has been a network adapter error. The only NetBIOS
command that may be issued is an NCB RESET. The network control block (NCB) is
the data.
.
Language=Spanish
There has been a network adapter error. The only NetBIOS
command that may be issued is an NCB RESET. The network control block (NCB) is
the data.
.
Language=Turkish
There has been a network adapter error. The only NetBIOS
command that may be issued is an NCB RESET. The network control block (NCB) is
the data.
.
Language=Chinese
发生网络适配器错误。唯一可以发出的 NetBIOS

命令是 NCB RESET。网络控制块 (NCB) 是

数据。
.
Language=Taiwanese
發生網路介面卡錯誤。唯一可發出的 NetBIOS

命令是 NCB RESET。網路控制區塊 (NCB) 是

資料。
.

MessageId=5354
Severity=Success
Facility=System
SymbolicName=NRCERR_5354
Language=English
The maximum number of applications was exceeded.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Przekroczono maksymalną liczbę aplikacji.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB). Przedstawione dane to blok NCB.
.
Language=Romanian
The maximum number of applications was exceeded.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
The maximum number of applications was exceeded.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
The maximum number of applications was exceeded.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
The maximum number of applications was exceeded.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
已超过最大应用程序数。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
已超過應用程式數量上限。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5356
Severity=Success
Facility=System
SymbolicName=NRCERR_5356
Language=English
The requested resources are not available.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Żądane zasoby nie są dostępne.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
The requested resources are not available.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
The requested resources are not available.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
The requested resources are not available.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
The requested resources are not available.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
请求的资源不可用。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
要求的資源無法使用。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5364
Severity=Success
Facility=System
SymbolicName=NRCERR_5364
Language=English
A system error has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Wystąpił błąd systemu.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
A system error has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
A system error has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
A system error has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
A system error has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
发生系统错误。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
發生系統錯誤。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5365
Severity=Success
Facility=System
SymbolicName=NRCERR_5365
Language=English
A ROM checksum failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Wystąpił błąd sumy kontrolnej ROM.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
A ROM checksum failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
A ROM checksum failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
A ROM checksum failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
A ROM checksum failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
发生 ROM 校验和失败。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
發生 ROM 總和檢查碼失敗。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5366
Severity=Success
Facility=System
SymbolicName=NRCERR_5366
Language=English
A RAM test failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Wystąpiła awaria testu pamięci RAM.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
A RAM test failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
A RAM test failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
A RAM test failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
A RAM test failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
发生 RAM 测试失败。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
發生 RAM 測試失敗。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5367
Severity=Success
Facility=System
SymbolicName=NRCERR_5367
Language=English
A digital loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Wystąpiła awaria cyfrowego sprzężenia zwrotnego.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
A digital loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
A digital loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
A digital loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
A digital loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
发生数字环回失败。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
發生數位迴路失敗。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5368
Severity=Success
Facility=System
SymbolicName=NRCERR_5368
Language=English
An analog loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Wystąpiła awaria analogowego sprzężenia zwrotnego.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB). Przedstawione dane to blok NCB.
.
Language=Romanian
An analog loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
An analog loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
An analog loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
An analog loopback failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
发生模拟环回失败。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
發生類比迴路失敗。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5369
Severity=Success
Facility=System
SymbolicName=NRCERR_5369
Language=English
An interface failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Wystąpiła awaria interfejsu.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
An interface failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
An interface failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
An interface failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
An interface failure has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
发生接口失败。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
發生介面失敗。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5370
Severity=Success
Facility=System
SymbolicName=NRCERR_5370
Language=English
An unrecognized network control block (NCB) return code was received.
The NCB is the data.
.
Language=Polish
Odebrano nierozpoznany blok sterowania siecią (NCB).\n
Przedstawione dane to blok NCB.
.
Language=Romanian
An unrecognized network control block (NCB) return code was received.
The NCB is the data.
.
Language=Russian
An unrecognized network control block (NCB) return code was received.
The NCB is the data.
.
Language=Spanish
An unrecognized network control block (NCB) return code was received.
The NCB is the data.
.
Language=Turkish
An unrecognized network control block (NCB) return code was received.
The NCB is the data.
.
Language=Chinese
收到无法识别的网络控制块 (NCB) 返回代码。

NCB 是数据。
.
Language=Taiwanese
收到無法辨識的網路控制區塊 (NCB) 傳回碼。

NCB 是資料。
.

MessageId=5380
Severity=Success
Facility=System
SymbolicName=NRCERR_5380
Language=English
A network adapter malfunction has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Polish
Wystąpiła usterka karty sieciowej.\n
Odmówiono realizacji żądania bloku sterowania siecią (NCB).  Przedstawione dane to blok NCB.
.
Language=Romanian
A network adapter malfunction has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Russian
A network adapter malfunction has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Spanish
A network adapter malfunction has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Turkish
A network adapter malfunction has occurred.
The network control block (NCB) request was refused.  The NCB is the data.
.
Language=Chinese
网络适配器发生故障。

网络控制块 (NCB) 请求被拒绝。NCB 是数据。
.
Language=Taiwanese
網路介面卡發生故障。

網路控制區塊 (NCB) 要求已被拒絕。NCB 是資料。
.

MessageId=5381
Severity=Success
Facility=System
SymbolicName=NRCERR_5381
Language=English
The network control block (NCB) command is still pending.
The NCB is the data.
.
Language=Polish
Polecenie bloku sterowania siecią (NCB) nadal oczekuje na wykonanie.\n
Przedstawione dane to blok NCB.
.
Language=Romanian
The network control block (NCB) command is still pending.
The NCB is the data.
.
Language=Russian
The network control block (NCB) command is still pending.
The NCB is the data.
.
Language=Spanish
The network control block (NCB) command is still pending.
The NCB is the data.
.
Language=Turkish
The network control block (NCB) command is still pending.
The NCB is the data.
.
Language=Chinese
网络控制块 (NCB) 命令仍处于挂起状态。

NCB 即为数据。
.
Language=Taiwanese
網路控制區塊 (NCB) 命令仍處於擱置狀態。

NCB 即為資料。
.


;
; alertmsg.h (non-public) message definitions (5500 - 5549 ALERT2_BASE)
;

MessageId=5500
Severity=Success
Facility=System
SymbolicName=ALERT2_5500
Language=English
The update log on %1 is over 80%% capacity. The primary
domain controller %2 is not retrieving the updates.
.
Language=Polish
Dziennik aktualizacji na %1 jest zapełniony w ponad 80%%. Podstawowy kontroler\n
domeny %2 nie wczytuje aktualizacji.
.
Language=Romanian
The update log on %1 is over 80%% capacity. The primary
domain controller %2 is not retrieving the updates.
.
Language=Russian
The update log on %1 is over 80%% capacity. The primary
domain controller %2 is not retrieving the updates.
.
Language=Spanish
The update log on %1 is over 80%% capacity. The primary
domain controller %2 is not retrieving the updates.
.
Language=Turkish
The update log on %1 is over 80%% capacity. The primary
domain controller %2 is not retrieving the updates.
.
Language=Chinese
%1 上的更新日志已超过 80%% 的容量。

主域控制器 %2 未检索更新。
.
Language=Taiwanese
%1 上的更新記錄檔已超過 80%% 容量。

主要網域控制站 %2 並未擷取更新。
.

MessageId=5501
Severity=Success
Facility=System
SymbolicName=ALERT2_5501
Language=English
The update log on %1 is full, and no further updates
can be added until the primary domain controller %2
retrieves the updates.
.
Language=Polish
Dziennik aktualizacji na %1 jest zapełniony; nie można dodać kolejnych aktualizacji\n
dopóki podstawowy kontroler domeny %2\n
nie pobierze aktualizacji.
.
Language=Romanian
The update log on %1 is full, and no further updates
can be added until the primary domain controller %2
retrieves the updates.
.
Language=Russian
The update log on %1 is full, and no further updates
can be added until the primary domain controller %2
retrieves the updates.
.
Language=Spanish
The update log on %1 is full, and no further updates
can be added until the primary domain controller %2
retrieves the updates.
.
Language=Turkish
The update log on %1 is full, and no further updates
can be added until the primary domain controller %2
retrieves the updates.
.
Language=Chinese
%1 上的更新日志已满，在主域控制器 %2

检索这些更新之前，

无法添加更多更新。
.
Language=Taiwanese
%1 上的更新記錄檔已滿，在主要網域控制站 %2

擷取這些更新之前，

無法新增更多更新。
.

MessageId=5502
Severity=Success
Facility=System
SymbolicName=ALERT2_5502
Language=English
The time difference with the primary domain controller %1
exceeds the maximum allowed skew of %2 seconds.
.
Language=Polish
Różnica czasu w stosunku do podstawowego kontrolera domeny %1\n
przekracza dozwolone maksimum %2 sekund.
.
Language=Romanian
The time difference with the primary domain controller %1
exceeds the maximum allowed skew of %2 seconds.
.
Language=Russian
The time difference with the primary domain controller %1
exceeds the maximum allowed skew of %2 seconds.
.
Language=Spanish
The time difference with the primary domain controller %1
exceeds the maximum allowed skew of %2 seconds.
.
Language=Turkish
The time difference with the primary domain controller %1
exceeds the maximum allowed skew of %2 seconds.
.
Language=Chinese
与主域控制器 %1 的时间差

超过了允许的最大偏差 %2 秒。
.
Language=Taiwanese
與主要網域控制站 %1 的時間差

超過允許的最大誤差 %2 秒。
.

MessageId=5503
Severity=Success
Facility=System
SymbolicName=ALERT2_5503
Language=English
The account of user %1 has been locked out on %2
due to %3 bad password attempts.
.
Language=Polish
Konto użytkownika %1 zostało zablokowane na %2\n
z powodu %3 prób użycia złego hasła.
.
Language=Romanian
The account of user %1 has been locked out on %2
due to %3 bad password attempts.
.
Language=Russian
The account of user %1 has been locked out on %2
due to %3 bad password attempts.
.
Language=Spanish
The account of user %1 has been locked out on %2
due to %3 bad password attempts.
.
Language=Turkish
The account of user %1 has been locked out on %2
due to %3 bad password attempts.
.
Language=Chinese
由于 %3 次错误密码尝试，

用户 %1 的帐户已在 %2 上被锁定。
.
Language=Taiwanese
由於嘗試錯誤密碼達 %3 次，

使用者 %1 的帳戶已在 %2 上被鎖定。
.

MessageId=5504
Severity=Success
Facility=System
SymbolicName=ALERT2_5504
Language=English
The %1 log file cannot be opened.
.
Language=Polish
Nie można otworzyć pliku dziennika %1.
.
Language=Romanian
The %1 log file cannot be opened.
.
Language=Russian
The %1 log file cannot be opened.
.
Language=Spanish
The %1 log file cannot be opened.
.
Language=Turkish
The %1 log file cannot be opened.
.
Language=Chinese
无法打开 %1 日志文件。
.
Language=Taiwanese
無法開啟 %1 記錄檔。
.

MessageId=5505
Severity=Success
Facility=System
SymbolicName=ALERT2_5505
Language=English
The %1 log file is corrupted and will be cleared.
.
Language=Polish
Plik dziennika %1 jest uszkodzony i zostanie wyczyszczony.
.
Language=Romanian
The %1 log file is corrupted and will be cleared.
.
Language=Russian
The %1 log file is corrupted and will be cleared.
.
Language=Spanish
The %1 log file is corrupted and will be cleared.
.
Language=Turkish
The %1 log file is corrupted and will be cleared.
.
Language=Chinese
%1 日志文件已损坏，将被清除。
.
Language=Taiwanese
%1 記錄檔已損毀，將會被清除。
.

MessageId=5506
Severity=Success
Facility=System
SymbolicName=ALERT2_5506
Language=English
The Application log file could not be opened.  %1 will be used as the
default log file.
.
Language=Polish
Nie można otworzyć pliku dziennika aplikacji. Jako domyślny plik\n
dziennika zostanie użyty plik %1.
.
Language=Romanian
The Application log file could not be opened.  %1 will be used as the
default log file.
.
Language=Russian
The Application log file could not be opened.  %1 will be used as the
default log file.
.
Language=Spanish
The Application log file could not be opened.  %1 will be used as the
default log file.
.
Language=Turkish
The Application log file could not be opened.  %1 will be used as the
default log file.
.
Language=Chinese
无法打开应用程序日志文件。%1 将用作

默认日志文件。
.
Language=Taiwanese
無法開啟「應用程式」記錄檔。%1 將作為

預設記錄檔。
.

MessageId=5507
Severity=Success
Facility=System
SymbolicName=ALERT2_5507
Language=English
The %1 Log is full.  If this is the first time you have seen this
message, take the following steps:

1. Click Start, click Run, type "eventvwr", and then click OK.

2. Click %1, click the Action menu, click Clear All Events, and then click No.


If this dialog reappears, contact your helpdesk or system administrator.
.
Language=Polish
Plik dziennika %1 jest zapełniony. Jeśli po raz pierwszy widzisz ten\n
komunikat, wykonaj następujące kroki:%n\n
1. Kliknij przycisk Start, kliknij polecenie Uruchom, wpisz \"eventvwr\",\n
a następnie kliknij przycisk OK.%n\n
2. Kliknij %1, kliknij menu Akcja, kliknij polecenie Wyczyść wszystkie zdarzenia, a następnie kliknij przycisk Nie.\n%n\n
Jeśli to okno dialogowe pojawi się ponownie, skontaktuj się z pomocą techniczną lub administratorem systemu.
.
Language=Romanian
The %1 Log is full.  If this is the first time you have seen this
message, take the following steps:

1. Click Start, click Run, type "eventvwr", and then click OK.

2. Click %1, click the Action menu, click Clear All Events, and then click No.


If this dialog reappears, contact your helpdesk or system administrator.
.
Language=Russian
The %1 Log is full.  If this is the first time you have seen this
message, take the following steps:

1. Click Start, click Run, type "eventvwr", and then click OK.

2. Click %1, click the Action menu, click Clear All Events, and then click No.


If this dialog reappears, contact your helpdesk or system administrator.
.
Language=Spanish
The %1 Log is full.  If this is the first time you have seen this
message, take the following steps:

1. Click Start, click Run, type "eventvwr", and then click OK.

2. Click %1, click the Action menu, click Clear All Events, and then click No.


If this dialog reappears, contact your helpdesk or system administrator.
.
Language=Turkish
The %1 Log is full.  If this is the first time you have seen this
message, take the following steps:

1. Click Start, click Run, type "eventvwr", and then click OK.

2. Click %1, click the Action menu, click Clear All Events, and then click No.


If this dialog reappears, contact your helpdesk or system administrator.
.
Language=Chinese
%1 日志已满。如果这是您首次看到此

消息，请执行以下步骤：%n

1. 单击“开始”，单击“运行”，键入 \"eventvwr\"，然后单击“确定”。%n

2. 单击“%1”，单击“操作”菜单，单击“清除所有事件”，然后单击“否”。
%n

如果此对话框再次出现，请联系技术支持或系统管理员。
.
Language=Taiwanese
%1 記錄檔已滿。如果這是您第一次看到此

訊息，請採取下列步驟：%n

1. 按一下 [開始]，按一下 [執行]，輸入 \"eventvwr\"，然後按一下 [確定]。%n

2. 按一下 [%1]，按一下 [動作] 功能表，按一下 [清除所有事件]，然後按一下 [否]。
%n

如果再次出現此對話方塊，請連絡您的技術支援人員或系統管理員。
.

MessageId=5508
Severity=Success
Facility=System
SymbolicName=ALERT2_5508
Language=English
The security database full synchronization has been initiated by the server %1.
.
Language=Polish
Serwer %1 zainicjował pełną synchronizację bazy danych zabezpieczeń.
.
Language=Romanian
The security database full synchronization has been initiated by the server %1.
.
Language=Russian
The security database full synchronization has been initiated by the server %1.
.
Language=Spanish
The security database full synchronization has been initiated by the server %1.
.
Language=Turkish
The security database full synchronization has been initiated by the server %1.
.
Language=Chinese
服务器 %1 已启动安全数据库完全同步。
.
Language=Taiwanese
伺服器 %1 已啟動安全性資料庫完整同步處理。
.

MessageId=5509
Severity=Success
Facility=System
SymbolicName=ALERT2_5509
Language=English
LiberNT could not be started as configured.
A previous working configuration was used instead.
.
Language=Polish
Nie można uruchomić systemu LiberNT zgodnie z aktualną konfiguracją.\n
Zamiast niej użyto poprzedniej działającej konfiguracji.
.
Language=Romanian
LiberNT could not be started as configured.
A previous working configuration was used instead.
.
Language=Russian
LiberNT could not be started as configured.
A previous working configuration was used instead.
.
Language=Spanish
LiberNT could not be started as configured.
A previous working configuration was used instead.
.
Language=Turkish
LiberNT could not be started as configured.
A previous working configuration was used instead.
.
Language=Chinese
无法按当前配置启动操作系统。

已改用先前的正常配置。
.
Language=Taiwanese
無法依照設定啟動作業系統。

已改用先前的正常設定。
.

MessageId=5510
Severity=Success
Facility=System
SymbolicName=ALERT2_5510
Language=English
The exception 0x%1 occurred in the application %2 at location 0x%3.
.
Language=Polish
W aplikacji %2 wystąpił wyjątek 0x%1 w lokalizacji 0x%3.
.
Language=Romanian
The exception 0x%1 occurred in the application %2 at location 0x%3.
.
Language=Russian
The exception 0x%1 occurred in the application %2 at location 0x%3.
.
Language=Spanish
The exception 0x%1 occurred in the application %2 at location 0x%3.
.
Language=Turkish
The exception 0x%1 occurred in the application %2 at location 0x%3.
.
Language=Chinese
应用程序 %2 在位置 0x%3 处发生异常 0x%1。
.
Language=Taiwanese
應用程式 %2 在位置 0x%3 發生例外狀況 0x%1。
.

MessageId=5511
Severity=Success
Facility=System
SymbolicName=ALERT2_5511
Language=English
The servers %1 and  %3 both claim to be an NT Domain Controller for
the %2 domain. One of the servers should be removed from the
domain because the servers have different security identifiers
(SID).
.
Language=Polish
Zarówno serwer %1, jak i %3 podaje, że jest kontrolerem domeny NT\n
dla domeny %2. Jeden z tych serwerów należy usunąć\n
z domeny, ponieważ mają one różne identyfikatory zabezpieczeń\n
(SID).
.
Language=Romanian
The servers %1 and  %3 both claim to be an NT Domain Controller for
the %2 domain. One of the servers should be removed from the
domain because the servers have different security identifiers
(SID).
.
Language=Russian
The servers %1 and  %3 both claim to be an NT Domain Controller for
the %2 domain. One of the servers should be removed from the
domain because the servers have different security identifiers
(SID).
.
Language=Spanish
The servers %1 and  %3 both claim to be an NT Domain Controller for
the %2 domain. One of the servers should be removed from the
domain because the servers have different security identifiers
(SID).
.
Language=Turkish
The servers %1 and  %3 both claim to be an NT Domain Controller for
the %2 domain. One of the servers should be removed from the
domain because the servers have different security identifiers
(SID).
.
Language=Chinese
服务器 %1 和 %3 都声称是 %2 域的

NT 域控制器。由于这两台服务器具有不同的

安全标识符 (SID)，因此应从域中

移除其中一台服务器。
.
Language=Taiwanese
伺服器 %1 與 %3 都宣稱自己是 %2 網域的

NT 網域控制站。由於這兩部伺服器具有不同的

安全性識別碼 (SID)，因此必須從網域中

移除其中一部伺服器。
.

MessageId=5512
Severity=Success
Facility=System
SymbolicName=ALERT2_5512
Language=English
The server %1 and %2 both claim to be the primary domain
controller for the %3 domain. One of the servers should be
demoted or removed from the domain.
.
Language=Polish
Zarówno serwer %1, jak i %2 podaje, że jest podstawowym kontrolerem domeny dla\n
domeny %3. Jeden z tych serwerów należy\n
usunąć z domeny albo zdegradować.
.
Language=Romanian
The server %1 and %2 both claim to be the primary domain
controller for the %3 domain. One of the servers should be
demoted or removed from the domain.
.
Language=Russian
The server %1 and %2 both claim to be the primary domain
controller for the %3 domain. One of the servers should be
demoted or removed from the domain.
.
Language=Spanish
The server %1 and %2 both claim to be the primary domain
controller for the %3 domain. One of the servers should be
demoted or removed from the domain.
.
Language=Turkish
The server %1 and %2 both claim to be the primary domain
controller for the %3 domain. One of the servers should be
demoted or removed from the domain.
.
Language=Chinese
服务器 %1 和 %2 都声称是 %3 域的

主域控制器。应将其中一台服务器

降级或从域中移除。
.
Language=Taiwanese
伺服器 %1 與 %2 都宣稱自己是 %3 網域的

主要網域控制站。必須將其中一部伺服器

降級或從網域中移除。
.

MessageId=5513
Severity=Success
Facility=System
SymbolicName=ALERT2_5513
Language=English
The computer %1 tried to connect to the server %2 using
the trust relationship established by the %3 domain. However, the
computer lost the correct security identifier (SID)
when the domain was reconfigured. Reestablish the trust
relationship.
.
Language=Polish
Nastąpiła próba podłączenia z komputera %1 do serwera %2 za pomocą\n
relacji zaufania ustanowionej przez domenę %3.\n
Komputer ten utracił jednak poprawny identyfikator zabezpieczeń (SID)\n
podczas zmiany konfiguracji domeny\n
Należy na nowo ustanowić relację zaufania.
.
Language=Romanian
The computer %1 tried to connect to the server %2 using
the trust relationship established by the %3 domain. However, the
computer lost the correct security identifier (SID)
when the domain was reconfigured. Reestablish the trust
relationship.
.
Language=Russian
The computer %1 tried to connect to the server %2 using
the trust relationship established by the %3 domain. However, the
computer lost the correct security identifier (SID)
when the domain was reconfigured. Reestablish the trust
relationship.
.
Language=Spanish
The computer %1 tried to connect to the server %2 using
the trust relationship established by the %3 domain. However, the
computer lost the correct security identifier (SID)
when the domain was reconfigured. Reestablish the trust
relationship.
.
Language=Turkish
The computer %1 tried to connect to the server %2 using
the trust relationship established by the %3 domain. However, the
computer lost the correct security identifier (SID)
when the domain was reconfigured. Reestablish the trust
relationship.
.
Language=Chinese
计算机 %1 尝试使用 %3 域建立的信任关系

连接到服务器 %2。但是，在重新配置

该域时，该计算机丢失了正确的

安全标识符 (SID)。请重新建立

信任关系。
.
Language=Taiwanese
電腦 %1 嘗試使用 %3 網域建立的信任關係

連線至伺服器 %2。然而，在重新設定

網域時，該電腦遺失了正確的

安全性識別碼 (SID)。請重新建立

信任關係。
.

MessageId=5514
Severity=Success
Facility=System
SymbolicName=ALERT2_5514
Language=English
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A full dump was not saved.
.
Language=Polish
Nastąpił ponowny rozruch komputera po operacji wykrywania błędów.  Wyniki tej operacji były następujące:\n
%1.\n
%2\n
Nie zapisano pełnego zrzutu.
.
Language=Romanian
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A full dump was not saved.
.
Language=Russian
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A full dump was not saved.
.
Language=Spanish
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A full dump was not saved.
.
Language=Turkish
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A full dump was not saved.
.
Language=Chinese
计算机已在错误检查后重新启动。错误检查为：

%1。

%2

未保存完整转储。
.
Language=Taiwanese
電腦已從錯誤檢查重新啟動。錯誤檢查為：

%1。

%2

未儲存完整傾印。
.

MessageId=5515
Severity=Success
Facility=System
SymbolicName=ALERT2_5515
Language=English
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A dump was saved in: %3.
.
Language=Polish
Nastąpił ponowny rozruch komputera po operacji wykrywania błędów.  Wyniki tej operacji były następujące:\n
%1.\n
%2\n
Zrzut zapisano w: %3.
.
Language=Romanian
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A dump was saved in: %3.
.
Language=Russian
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A dump was saved in: %3.
.
Language=Spanish
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A dump was saved in: %3.
.
Language=Turkish
The computer has rebooted from a bugcheck.  The bugcheck was:
%1.
%2
A dump was saved in: %3.
.
Language=Chinese
计算机已在错误检查后重新启动。错误检查为：

%1。

%2

已将转储保存在：%3。
.
Language=Taiwanese
電腦已從錯誤檢查重新啟動。錯誤檢查為：

%1。

%2

已將傾印儲存在：%3。
.

MessageId=5516
Severity=Success
Facility=System
SymbolicName=ALERT2_5516
Language=English
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %1 and %2 have the same machine security identifier
(SID).  NT should be re-installed on either %1 or %2.
.
Language=Polish
Komputer lub domena %1 ufa domenie %2. (Może to być relacja pośrednia)\n
%1 i %2 mają jednak ten sam identyfikator zabezpieczeń (SID)\n
Należy ponownie zainstalować system NT na %1 lub na %2.
.
Language=Romanian
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %1 and %2 have the same machine security identifier
(SID).  NT should be re-installed on either %1 or %2.
.
Language=Russian
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %1 and %2 have the same machine security identifier
(SID).  NT should be re-installed on either %1 or %2.
.
Language=Spanish
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %1 and %2 have the same machine security identifier
(SID).  NT should be re-installed on either %1 or %2.
.
Language=Turkish
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %1 and %2 have the same machine security identifier
(SID).  NT should be re-installed on either %1 or %2.
.
Language=Chinese
计算机或域 %1 信任域 %2。（这可能是间接

信任。）但是，%1 和 %2 具有相同的计算机安全标识符

(SID)。应在 %1 或 %2 上重新安装操作系统。
.
Language=Taiwanese
電腦或網域 %1 信任網域 %2。（這可能是間接

信任。）然而，%1 與 %2 具有相同的機器安全性識別碼

(SID)。應在 %1 或 %2 上重新安裝作業系統。
.

MessageId=5517
Severity=Success
Facility=System
SymbolicName=ALERT2_5517
Language=English
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %2 is not a valid name for a trusted domain.
The name of the trusted domain should be changed to a valid name.
.
Language=Polish
Komputer lub domena %1 ufa domenie %2. (Może być to relacja pośrednia)\n
Jednak %2 jest nieprawidłową nazwą zaufanej domeny.\n
Należy zmienić nazwę zaufanej domeny na prawidłową nazwę.
.
Language=Romanian
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %2 is not a valid name for a trusted domain.
The name of the trusted domain should be changed to a valid name.
.
Language=Russian
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %2 is not a valid name for a trusted domain.
The name of the trusted domain should be changed to a valid name.
.
Language=Spanish
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %2 is not a valid name for a trusted domain.
The name of the trusted domain should be changed to a valid name.
.
Language=Turkish
The computer or domain %1 trusts domain %2.  (This may be an indirect
trust.)  However, %2 is not a valid name for a trusted domain.
The name of the trusted domain should be changed to a valid name.
.
Language=Chinese
计算机或域 %1 信任域 %2。（这可能是间接信任。）

但是，%2 不是受信任域的有效名称。

应将受信任域的名称更改为有效名称。
.
Language=Taiwanese
電腦或網域 %1 信任網域 %2。（這可能是間接信任。）

但是，%2 不是受信任網域的有效名稱。

應該將受信任網域的名稱變更為有效名稱。
.


;
; lmsvc.h message definitions (5600 - 5699 SERVICE2_BASE)
;

MessageId=5600
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_NETLOGON_MPATH
Language=English
Could not share the User or Script path.
.
Language=Polish
Nie można udostępnić ścieżki użytkownika lub skryptu.
.
Language=Romanian
Could not share the User or Script path.
.
Language=Russian
Could not share the User or Script path.
.
Language=Spanish
Could not share the User or Script path.
.
Language=Turkish
Could not share the User or Script path.
.
Language=Chinese
无法共享用户或脚本路径。
.
Language=Taiwanese
無法共用使用者或指令碼路徑。
.

MessageId=5601
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_LSA_MACHINE_ACCT
Language=English
The password for this computer is not found in the local security
database.
.
Language=Polish
W lokalnej bazie danych zabezpieczeń nie znaleziono\nhasła użytkownika.
.
Language=Romanian
The password for this computer is not found in the local security
database.
.
Language=Russian
The password for this computer is not found in the local security
database.
.
Language=Spanish
The password for this computer is not found in the local security
database.
.
Language=Turkish
The password for this computer is not found in the local security
database.
.
Language=Chinese
在本地安全数据库中找不到\n此计算机的密码。
.
Language=Taiwanese
在本機安全性資料庫中找不到\n這台電腦的密碼。
.

MessageId=5602
Severity=Success
Facility=System
SymbolicName=SERVICE_UIC_M_DATABASE_ERROR
Language=English
An internal error occurred while accessing the computer's
local or network security database.
.
Language=Polish
Wystąpił błąd wewnętrzny przy korzystaniu z lokalnej lub sieciowej\nbazy danych zabezpieczeń komputera.
.
Language=Romanian
An internal error occurred while accessing the computer's
local or network security database.
.
Language=Russian
An internal error occurred while accessing the computer's
local or network security database.
.
Language=Spanish
An internal error occurred while accessing the computer's
local or network security database.
.
Language=Turkish
An internal error occurred while accessing the computer's
local or network security database.
.
Language=Chinese
访问计算机的本地或网络安全数据库时\n发生内部错误。
.
Language=Taiwanese
存取電腦的本機或網路安全性資料庫時\n發生內部錯誤。
.


;
; lmerrlog.h messages definitions (5700 - 5899 ERRLOG2_BASE)
;

MessageId=5700
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonSSIInitError
Language=English
The Netlogon service could not initialize the replication data
structures successfully. The service was terminated.  The following
error occurred: 
%1
.
Language=Polish
Usługa Netlogon nie może pomyślnie zainicjować\n
struktur danych replikacji. Zakończono działanie usługi\n
Wystąpił następujący błąd: %n%1
.
Language=Romanian
The Netlogon service could not initialize the replication data
structures successfully. The service was terminated.  The following
error occurred: 
%1
.
Language=Russian
The Netlogon service could not initialize the replication data
structures successfully. The service was terminated.  The following
error occurred: 
%1
.
Language=Spanish
The Netlogon service could not initialize the replication data
structures successfully. The service was terminated.  The following
error occurred: 
%1
.
Language=Turkish
The Netlogon service could not initialize the replication data
structures successfully. The service was terminated.  The following
error occurred: 
%1
.
Language=Chinese
Netlogon 服务无法成功初始化复制数据结构。

服务已终止。发生以下错误：%n%1
.
Language=Taiwanese
Netlogon 服務無法順利初始化複寫資料結構。

服務已經終止。發生下列錯誤：%n%1
.

MessageId=5701
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedToUpdateTrustList
Language=English
The Netlogon service failed to update the domain trust list.  The
following error occurred: 
%1
.
Language=Polish
Aktualizacja listy zaufań domeny przez usługę Netlogon nie powiodła się\n
Wystąpił następujący błąd: %n%1
.
Language=Romanian
The Netlogon service failed to update the domain trust list.  The
following error occurred: 
%1
.
Language=Russian
The Netlogon service failed to update the domain trust list.  The
following error occurred: 
%1
.
Language=Spanish
The Netlogon service failed to update the domain trust list.  The
following error occurred: 
%1
.
Language=Turkish
The Netlogon service failed to update the domain trust list.  The
following error occurred: 
%1
.
Language=Chinese
Netlogon 服务未能更新域信任列表。

发生以下错误：%n%1
.
Language=Taiwanese
Netlogon 服務無法更新網域信任清單。

發生下列錯誤：%n%1
.

MessageId=5702
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedToAddRpcInterface
Language=English
The Netlogon service could not add the RPC interface.  The
service was terminated. The following error occurred: 
%1
.
Language=Polish
Usługa Netlogon nie mogła dodać interfejsu RPC. Zakończono\n
działanie usługi. Wystąpił następujący błąd: %n%1
.
Language=Romanian
The Netlogon service could not add the RPC interface.  The
service was terminated. The following error occurred: 
%1
.
Language=Russian
The Netlogon service could not add the RPC interface.  The
service was terminated. The following error occurred: 
%1
.
Language=Spanish
The Netlogon service could not add the RPC interface.  The
service was terminated. The following error occurred: 
%1
.
Language=Turkish
The Netlogon service could not add the RPC interface.  The
service was terminated. The following error occurred: 
%1
.
Language=Chinese
Netlogon 服务无法添加 RPC 接口。

服务已终止。发生以下错误：%n%1
.
Language=Taiwanese
Netlogon 服務無法新增 RPC 介面。

服務已經終止。發生下列錯誤：%n%1
.

MessageId=5703
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedToReadMailslot
Language=English
The Netlogon service could not read a mailslot message from %1 due
to the following error: 
%2
.
Language=Polish
Usługa Netlogon nie może odczytać komunikatu ze skrzynki mailslot\n
z %1 z powodu następującego błędu: %n%2
.
Language=Romanian
The Netlogon service could not read a mailslot message from %1 due
to the following error: 
%2
.
Language=Russian
The Netlogon service could not read a mailslot message from %1 due
to the following error: 
%2
.
Language=Spanish
The Netlogon service could not read a mailslot message from %1 due
to the following error: 
%2
.
Language=Turkish
The Netlogon service could not read a mailslot message from %1 due
to the following error: 
%2
.
Language=Chinese
由于以下错误，Netlogon 服务无法读取来自 %1 的

邮槽消息：%n%2
.
Language=Taiwanese
因為下列錯誤，Netlogon 服務無法讀取來自 %1 的

郵件槽訊息：%n%2
.

MessageId=5704
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedToRegisterSC
Language=English
The Netlogon service failed to register the service with the
service controller. The service was terminated. The following
error occurred: 
%1
.
Language=Polish
Zarejestrowanie usługi na kontrolerze usług przez usługę Netlogon\n
nie powiodło się. Usługa została zakończona.\n
Wystąpił następujący błąd: %n%1
.
Language=Romanian
The Netlogon service failed to register the service with the
service controller. The service was terminated. The following
error occurred: 
%1
.
Language=Russian
The Netlogon service failed to register the service with the
service controller. The service was terminated. The following
error occurred: 
%1
.
Language=Spanish
The Netlogon service failed to register the service with the
service controller. The service was terminated. The following
error occurred: 
%1
.
Language=Turkish
The Netlogon service failed to register the service with the
service controller. The service was terminated. The following
error occurred: 
%1
.
Language=Chinese
Netlogon 服务未能在服务控制器中注册该服务。

服务已终止。发生以下错误：%n%1
.
Language=Taiwanese
Netlogon 服務無法在服務控制站註冊服務。

服務已經終止。發生下列錯誤：%n%1
.

MessageId=5705
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonChangeLogCorrupt
Language=English
The change log cache maintained by the Netlogon service for %1
database changes is inconsistent. The Netlogon service is resetting
the change log.
.
Language=Polish
Bufor dziennika zmian zachowywany przez usługę Netlogon\n
dla %1 zmian w bazie danych jest niespójny.\n
Usługa Netlogon resetuje dziennik zmian.
.
Language=Romanian
The change log cache maintained by the Netlogon service for %1
database changes is inconsistent. The Netlogon service is resetting
the change log.
.
Language=Russian
The change log cache maintained by the Netlogon service for %1
database changes is inconsistent. The Netlogon service is resetting
the change log.
.
Language=Spanish
The change log cache maintained by the Netlogon service for %1
database changes is inconsistent. The Netlogon service is resetting
the change log.
.
Language=Turkish
The change log cache maintained by the Netlogon service for %1
database changes is inconsistent. The Netlogon service is resetting
the change log.
.
Language=Chinese
Netlogon 服务为 %1 数据库更改维护的更改日志缓存

不一致。Netlogon 服务正在重置

更改日志。
.
Language=Taiwanese
Netlogon 服務為 %1 資料庫變更維護的變更記錄快取

不一致。Netlogon 服務正在重設

變更記錄。
.

MessageId=5706
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedToCreateShare
Language=English
The Netlogon service could not create server share %1.  The following
error occurred: 
%2
.
Language=Polish
Usługa Netlogon nie może utworzyć udziału serwera %1. Wystąpił\n
następujący błąd: %n%2
.
Language=Romanian
The Netlogon service could not create server share %1.  The following
error occurred: 
%2
.
Language=Russian
The Netlogon service could not create server share %1.  The following
error occurred: 
%2
.
Language=Spanish
The Netlogon service could not create server share %1.  The following
error occurred: 
%2
.
Language=Turkish
The Netlogon service could not create server share %1.  The following
error occurred: 
%2
.
Language=Chinese
Netlogon 服务无法创建服务器共享 %1。

发生以下错误：%n%2
.
Language=Taiwanese
Netlogon 服務無法建立伺服器共用 %1。

發生下列錯誤：%n%2
.

MessageId=5707
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDownLevelLogonFailed
Language=English
The down-level logon request for the user %1 from %2 failed.
.
Language=Polish
Nie powiodło się żądanie logowania niskiego poziomu dla użytkownika %1 z %2.
.
Language=Romanian
The down-level logon request for the user %1 from %2 failed.
.
Language=Russian
The down-level logon request for the user %1 from %2 failed.
.
Language=Spanish
The down-level logon request for the user %1 from %2 failed.
.
Language=Turkish
The down-level logon request for the user %1 from %2 failed.
.
Language=Chinese
来自 %2 的用户 %1 的下层登录请求失败。
.
Language=Taiwanese
來自 %2 的使用者 %1 的下層登入要求失敗。
.

MessageId=5708
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDownLevelLogoffFailed
Language=English
The down-level logoff request for the user %1 from %2 failed.
.
Language=Polish
Nie powiodło się żądanie wylogowania niskiego poziomu dla użytkownika %1 z %2.
.
Language=Romanian
The down-level logoff request for the user %1 from %2 failed.
.
Language=Russian
The down-level logoff request for the user %1 from %2 failed.
.
Language=Spanish
The down-level logoff request for the user %1 from %2 failed.
.
Language=Turkish
The down-level logoff request for the user %1 from %2 failed.
.
Language=Chinese
来自 %2 的用户 %1 的下层注销请求失败。
.
Language=Taiwanese
來自 %2 的使用者 %1 的下層登出要求失敗。
.

MessageId=5709
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNTLogonFailed
Language=English
The Windows NT or Windows 2000 %1 logon request for the user %2\%3 from %4 (via %5)
failed.
.
Language=Polish
Nie powiodło się żądanie zalogowania (%1) w systemie Windows NT lub Windows 2000\n
dla użytkownika %2\\%3 z %4 (przez %5).
.
Language=Romanian
The Windows NT or Windows 2000 %1 logon request for the user %2\%3 from %4 (via %5)
failed.
.
Language=Russian
The Windows NT or Windows 2000 %1 logon request for the user %2\%3 from %4 (via %5)
failed.
.
Language=Spanish
The Windows NT or Windows 2000 %1 logon request for the user %2\%3 from %4 (via %5)
failed.
.
Language=Turkish
The Windows NT or Windows 2000 %1 logon request for the user %2\%3 from %4 (via %5)
failed.
.
Language=Chinese
来自 %4（通过 %5）的用户 %2\\%3 的 Windows NT 或 Windows 2000 %1

登录请求失败。
.
Language=Taiwanese
來自 %4（透過 %5）的使用者 %2\\%3 的 Windows NT 或 Windows 2000 %1

登入要求失敗。
.

MessageId=5710
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNTLogoffFailed
Language=English
The Windows NT or Windows 2000 %1 logoff request for the user %2\%3 from %4
failed.
.
Language=Polish
Nie powiodło się żądanie wylogowania %1 z systemu Windows NT lub Windows 2000\n
dla użytkownika %2\\%3 z %4.
.
Language=Romanian
The Windows NT or Windows 2000 %1 logoff request for the user %2\%3 from %4
failed.
.
Language=Russian
The Windows NT or Windows 2000 %1 logoff request for the user %2\%3 from %4
failed.
.
Language=Spanish
The Windows NT or Windows 2000 %1 logoff request for the user %2\%3 from %4
failed.
.
Language=Turkish
The Windows NT or Windows 2000 %1 logoff request for the user %2\%3 from %4
failed.
.
Language=Chinese
来自 %4 的用户 %2\\%3 的 Windows NT 或 Windows 2000 %1

注销请求失败。
.
Language=Taiwanese
來自 %4 的使用者 %2\\%3 的 Windows NT 或 Windows 2000 %1

登出要求失敗。
.

MessageId=5711
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonPartialSyncCallSuccess
Language=English
The partial synchronization request from the server %1 completed
successfully. %2 changes(s) has(have) been returned to the
caller.
.
Language=Polish
Żądanie częściowej synchronizacji z serwera %1\n
zostało zrealizowane pomyślnie\n
Liczba zmian zwróconych wywołującemu: %2.
.
Language=Romanian
The partial synchronization request from the server %1 completed
successfully. %2 changes(s) has(have) been returned to the
caller.
.
Language=Russian
The partial synchronization request from the server %1 completed
successfully. %2 changes(s) has(have) been returned to the
caller.
.
Language=Spanish
The partial synchronization request from the server %1 completed
successfully. %2 changes(s) has(have) been returned to the
caller.
.
Language=Turkish
The partial synchronization request from the server %1 completed
successfully. %2 changes(s) has(have) been returned to the
caller.
.
Language=Chinese
来自服务器 %1 的部分同步请求已成功完成。

已向调用方返回 %2 项

更改。
.
Language=Taiwanese
來自伺服器 %1 的部分同步要求已順利完成。

已將 %2 個變更傳回給

呼叫端。
.

MessageId=5712
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonPartialSyncCallFailed
Language=English
The partial synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Polish
Żądanie częściowej synchronizacji z serwera %1 nie powiodło się\n
z powodu następującego błędu: %n%2
.
Language=Romanian
The partial synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Russian
The partial synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Spanish
The partial synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Turkish
The partial synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Chinese
来自服务器 %1 的部分同步请求失败，

发生以下错误：%n%2
.
Language=Taiwanese
來自伺服器 %1 的部分同步要求失敗，

發生下列錯誤：%n%2
.

MessageId=5713
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFullSyncCallSuccess
Language=English
The full synchronization request from the server %1 completed
successfully. %2 object(s) has(have) been returned to
the caller.
.
Language=Polish
Żądanie pełnej synchronizacji z serwera %1\n
zostało zrealizowane pomyślnie\n
Liczba obiektów zwróconych wywołującemu: %2.
.
Language=Romanian
The full synchronization request from the server %1 completed
successfully. %2 object(s) has(have) been returned to
the caller.
.
Language=Russian
The full synchronization request from the server %1 completed
successfully. %2 object(s) has(have) been returned to
the caller.
.
Language=Spanish
The full synchronization request from the server %1 completed
successfully. %2 object(s) has(have) been returned to
the caller.
.
Language=Turkish
The full synchronization request from the server %1 completed
successfully. %2 object(s) has(have) been returned to
the caller.
.
Language=Chinese
来自服务器 %1 的完全同步请求已成功完成。

已向调用方返回 %2 个

对象。
.
Language=Taiwanese
來自伺服器 %1 的完整同步要求已順利完成。

已將 %2 個物件傳回給

呼叫端。
.

MessageId=5714
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFullSyncCallFailed
Language=English
The full synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Polish
Żądanie pełnej synchronizacji z serwera %1 nie powiodło się\n
Wystąpił następujący błąd: %n%2
.
Language=Romanian
The full synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Russian
The full synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Spanish
The full synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Turkish
The full synchronization request from the server %1 failed with
the following error: 
%2
.
Language=Chinese
来自服务器 %1 的完全同步请求失败，

发生以下错误：%n%2
.
Language=Taiwanese
來自伺服器 %1 的完整同步要求失敗，

發生下列錯誤：%n%2
.

MessageId=5715
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonPartialSyncSuccess
Language=English
The partial synchronization replication of the %1 database from the
primary domain controller %2 completed successfully. %3 change(s) is(are)
applied to the database.
.
Language=Polish
Replikacja częściowej synchronizacji bazy danych %1\n
z podstawowego kontrolera domeny %2 została zakończona pomyślnie\n
Liczba zmian zastosowanych w bazie danych: %3.
.
Language=Romanian
The partial synchronization replication of the %1 database from the
primary domain controller %2 completed successfully. %3 change(s) is(are)
applied to the database.
.
Language=Russian
The partial synchronization replication of the %1 database from the
primary domain controller %2 completed successfully. %3 change(s) is(are)
applied to the database.
.
Language=Spanish
The partial synchronization replication of the %1 database from the
primary domain controller %2 completed successfully. %3 change(s) is(are)
applied to the database.
.
Language=Turkish
The partial synchronization replication of the %1 database from the
primary domain controller %2 completed successfully. %3 change(s) is(are)
applied to the database.
.
Language=Chinese
从主域控制器 %2 进行的 %1 数据库部分同步复制已成功完成。

已将 %3 项更改

应用到数据库。
.
Language=Taiwanese
從主要網域控制站 %2 進行的 %1 資料庫部分同步複寫已順利完成。

已將 %3 個變更

套用到資料庫。
.

MessageId=5716
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonPartialSyncFailed
Language=English
The partial synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Polish
Replikacja częściowej synchronizacji bazy danych %1 z podstawowego kontrolera domeny %2\n
nie powiodła się z powodu następującego błędu: %n%3
.
Language=Romanian
The partial synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Russian
The partial synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Spanish
The partial synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Turkish
The partial synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Chinese
从主域控制器 %2 部分同步复制 %1 数据库

失败，出现以下错误：%n%3
.
Language=Taiwanese
從主要網域控制站 %2 進行 %1 資料庫的

部分同步複寫失敗，發生下列錯誤：%n%3
.

MessageId=5717
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFullSyncSuccess
Language=English
The full synchronization replication of the %1 database from the
primary domain controller %2 completed successfully.
.
Language=Polish
Replikacja pełnej synchronizacji bazy danych %1\n
z podstawowego kontrolera domeny %2 została zakończona pomyślnie.
.
Language=Romanian
The full synchronization replication of the %1 database from the
primary domain controller %2 completed successfully.
.
Language=Russian
The full synchronization replication of the %1 database from the
primary domain controller %2 completed successfully.
.
Language=Spanish
The full synchronization replication of the %1 database from the
primary domain controller %2 completed successfully.
.
Language=Turkish
The full synchronization replication of the %1 database from the
primary domain controller %2 completed successfully.
.
Language=Chinese
从主域控制器 %2 完全同步复制 %1 数据库

已成功完成。
.
Language=Taiwanese
從主要網域控制站 %2 進行 %1 資料庫的

完整同步複寫已成功完成。
.

MessageId=5718
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFullSyncFailed
Language=English
The full synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Polish
Replikacja pełnej synchronizacji bazy danych %1 z podstawowego kontrolera domeny %2\n
nie powiodła się z powodu następującego błędu: %n%3
.
Language=Romanian
The full synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Russian
The full synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Spanish
The full synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Turkish
The full synchronization replication of the %1 database from the
primary domain controller %2 failed with the following error: 
%3
.
Language=Chinese
从主域控制器 %2 完全同步复制 %1 数据库

失败，出现以下错误：%n%3
.
Language=Taiwanese
從主要網域控制站 %2 進行 %1 資料庫的

完整同步複寫失敗，發生下列錯誤：%n%3
.

MessageId=5719
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonAuthNoDomainController
Language=English
This computer was not able to set up a secure session with a domain
controller in domain %1 due to the following: 
%2

This may lead to authentication problems. Make sure that this
computer is connected to the network. If the problem persists,
please contact your domain administrator.



ADDITIONAL INFO

If this computer is a domain controller for the specified domain, it
sets up the secure session to the primary domain controller emulator in the specified
domain. Otherwise, this computer sets up the secure session to any domain controller
in the specified domain.
.
Language=Polish
Ten komputer nie może skonfigurować zabezpieczonej sesji z kontrolerem\n
domeny w domenie %1 z następującego powodu: %n%2\n
%nTo może powodować problemy z uwierzytelnianiem. Upewnij się, że ten\n
komputer jest podłączony do sieci. Jeżeli problem się nie rozwiąże,\n
skontaktuj się z administratorem domeny.\n\n
%n%nINFORMACJE DODATKOWE\n
%nJeżeli ten komputer jest kontrolerem domeny dla określonej domeny, konfiguruje\n
zabezpieczoną sesję z emulatorem podstawowego kontrolera domeny w określonej\n
domenie. W przeciwnym przypadku komputer może skonfigurować zabezpieczoną sesję z dowolnym kontrolerem domeny\n
w określonej domenie.
.
Language=Romanian
This computer was not able to set up a secure session with a domain
controller in domain %1 due to the following: 
%2

This may lead to authentication problems. Make sure that this
computer is connected to the network. If the problem persists,
please contact your domain administrator.



ADDITIONAL INFO

If this computer is a domain controller for the specified domain, it
sets up the secure session to the primary domain controller emulator in the specified
domain. Otherwise, this computer sets up the secure session to any domain controller
in the specified domain.
.
Language=Russian
This computer was not able to set up a secure session with a domain
controller in domain %1 due to the following: 
%2

This may lead to authentication problems. Make sure that this
computer is connected to the network. If the problem persists,
please contact your domain administrator.



ADDITIONAL INFO

If this computer is a domain controller for the specified domain, it
sets up the secure session to the primary domain controller emulator in the specified
domain. Otherwise, this computer sets up the secure session to any domain controller
in the specified domain.
.
Language=Spanish
This computer was not able to set up a secure session with a domain
controller in domain %1 due to the following: 
%2

This may lead to authentication problems. Make sure that this
computer is connected to the network. If the problem persists,
please contact your domain administrator.



ADDITIONAL INFO

If this computer is a domain controller for the specified domain, it
sets up the secure session to the primary domain controller emulator in the specified
domain. Otherwise, this computer sets up the secure session to any domain controller
in the specified domain.
.
Language=Turkish
This computer was not able to set up a secure session with a domain
controller in domain %1 due to the following: 
%2

This may lead to authentication problems. Make sure that this
computer is connected to the network. If the problem persists,
please contact your domain administrator.



ADDITIONAL INFO

If this computer is a domain controller for the specified domain, it
sets up the secure session to the primary domain controller emulator in the specified
domain. Otherwise, this computer sets up the secure session to any domain controller
in the specified domain.
.
Language=Chinese
由于以下原因，此计算机无法与域 %1 中的域控制器

建立安全会话：%n%2

%n这可能会导致身份验证问题。请确保此

计算机已连接到网络。如果问题仍然存在，

请与您的域管理员联系。


%n%n其他信息

%n如果此计算机是指定域的域控制器，则它

会与指定域中的主域控制器仿真器建立

安全会话。否则，此计算机会与指定域中的任何域控制器

建立安全会话。
.
Language=Taiwanese
此電腦無法與網域 %1 中的網域控制站

建立安全工作階段，原因如下：%n%2

%n這可能會導致驗證問題。請確定此

電腦已連線到網路。如果問題持續發生，

請連絡您的網域系統管理員。


%n%n其他資訊

%n如果此電腦是指定網域的網域控制站，則它

會與指定網域中的主要網域控制站模擬器建立

安全工作階段。否則，此電腦會與指定網域中的任何網域控制站

建立安全工作階段。
.

MessageId=5720
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonAuthNoTrustLsaSecret
Language=English
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the computer %3 does not have a local security database account.
.
Language=Polish
Nie powiodło się ustawienie sesji kontrolera %1 domeny Windows NT lub Windows 2000\n
dla domeny %2, ponieważ komputer %3 nie ma konta lokalnej bazy danych zabezpieczeń.
.
Language=Romanian
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the computer %3 does not have a local security database account.
.
Language=Russian
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the computer %3 does not have a local security database account.
.
Language=Spanish
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the computer %3 does not have a local security database account.
.
Language=Turkish
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the computer %3 does not have a local security database account.
.
Language=Chinese
与域 %2 的域控制器 %1 建立会话

失败，因为计算机 %3 没有本地安全数据库帐户。
.
Language=Taiwanese
與網域 %2 的網域控制站 %1 建立工作階段

失敗，因為電腦 %3 沒有本機安全性資料庫帳戶。
.

MessageId=5721
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonAuthNoTrustSamAccount
Language=English
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the Domain Controller did not have an account %4
needed to set up the session by this computer %3.



ADDITIONAL DATA

If this computer is a member of or a Domain Controller in the specified domain, the
aforementioned account is a computer account for this computer in the specified domain.
Otherwise, the account is an interdomain trust account with the specified domain.
.
Language=Polish
Nie powiodło się ustawienie sesji kontrolera %1 domeny Windows NT lub Windows 2000\n
dla domeny %2, ponieważ kontroler domeny nie miał konta %4\n
potrzebnego do skonfigurowania sesji przez ten komputer %3.\n\n%n%nDANE DODATKOWE\n
%nJeśli ten komputer jest członkiem lub kontrolerem domeny w określonej domenie,\n
wyżej wymienione konto jest kontem komputera dla tego komputera w określonej domenie.\n
W przeciwnym wypadku konto jest międzydomenowym kontem zaufania z określonej domeny.
.
Language=Romanian
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the Domain Controller did not have an account %4
needed to set up the session by this computer %3.



ADDITIONAL DATA

If this computer is a member of or a Domain Controller in the specified domain, the
aforementioned account is a computer account for this computer in the specified domain.
Otherwise, the account is an interdomain trust account with the specified domain.
.
Language=Russian
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the Domain Controller did not have an account %4
needed to set up the session by this computer %3.



ADDITIONAL DATA

If this computer is a member of or a Domain Controller in the specified domain, the
aforementioned account is a computer account for this computer in the specified domain.
Otherwise, the account is an interdomain trust account with the specified domain.
.
Language=Spanish
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the Domain Controller did not have an account %4
needed to set up the session by this computer %3.



ADDITIONAL DATA

If this computer is a member of or a Domain Controller in the specified domain, the
aforementioned account is a computer account for this computer in the specified domain.
Otherwise, the account is an interdomain trust account with the specified domain.
.
Language=Turkish
The session setup to the Windows Domain Controller %1 for the domain %2
failed because the Domain Controller did not have an account %4
needed to set up the session by this computer %3.



ADDITIONAL DATA

If this computer is a member of or a Domain Controller in the specified domain, the
aforementioned account is a computer account for this computer in the specified domain.
Otherwise, the account is an interdomain trust account with the specified domain.
.
Language=Chinese
与域 %2 的域控制器 %1 建立会话

失败，因为域控制器没有此计算机 %3

建立会话所需的帐户 %4。

%n%n其他数据

%n如果此计算机是指定域的成员或域控制器，则

上述帐户是此计算机在指定域中的计算机帐户。

否则，该帐户是与指定域的域间信任帐户。
.
Language=Taiwanese
與網域 %2 的網域控制站 %1 建立工作階段

失敗，因為網域控制站沒有此電腦 %3

建立工作階段所需的帳戶 %4。

%n%n其他資料

%n如果此電腦是指定網域的成員或網域控制站，則

上述帳戶為此電腦在指定網域中的電腦帳戶。

否則，該帳戶為與指定網域的網域間信任帳戶。
.

MessageId=5722
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonServerAuthFailed
Language=English
The session setup from the computer %1 failed to authenticate.
The name(s) of the account(s) referenced in the security database is
%2.  The following error occurred: 
%3
.
Language=Polish
Nie powiodło się uwierzytelnienie instalacji sesji z komputera %1.\n
Nazwy kont, do których odwołania występują w bazie danych, to %2\n
Wystąpił następujący błąd: %n%3
.
Language=Romanian
The session setup from the computer %1 failed to authenticate.
The name(s) of the account(s) referenced in the security database is
%2.  The following error occurred: 
%3
.
Language=Russian
The session setup from the computer %1 failed to authenticate.
The name(s) of the account(s) referenced in the security database is
%2.  The following error occurred: 
%3
.
Language=Spanish
The session setup from the computer %1 failed to authenticate.
The name(s) of the account(s) referenced in the security database is
%2.  The following error occurred: 
%3
.
Language=Turkish
The session setup from the computer %1 failed to authenticate.
The name(s) of the account(s) referenced in the security database is
%2.  The following error occurred: 
%3
.
Language=Chinese
来自计算机 %1 的会话建立未能通过身份验证。

安全数据库中引用的帐户名称为

%2。发生以下错误：%n%3
.
Language=Taiwanese
來自電腦 %1 的工作階段建立無法通過驗證。

安全性資料庫中所參考的帳戶名稱為

%2。發生下列錯誤：%n%3
.

MessageId=5723
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonServerAuthNoTrustSamAccount
Language=English
The session setup from computer '%1' failed because the security database
does not contain a trust account '%2' referenced by the specified computer.



USER ACTION


If this is the first occurrence of this event for the specified computer
and account, this may be a transient issue that doesn't require any action
at this time.

If this is a Read-Only Domain Controller and '%2' is a legitimate machine
account for the computer '%1' then '%1' should be marked cacheable for this
location if appropriate or otherwise ensure connectivity to a domain controller
capable of servicing the request (for example a writable domain controller).

Otherwise, the following steps may be taken to resolve this problem:



If '%2' is a legitimate machine account for the computer '%1', then '%1'
should be rejoined to the domain.



If '%2' is a legitimate interdomain trust account, then the trust should
be recreated.



Otherwise, assuming that '%2' is not a legitimate account, the following
action should be taken on '%1':



If '%1' is a Domain Controller, then the trust associated with '%2' should be deleted.



If '%1' is not a Domain Controller, it should be disjoined from the domain.
.
Language=Polish
Sesja skonfigurowana z komputera '%1' nie powiodła się, ponieważ baza danych zabezpieczeń\n
nie zawiera zaufanego konta '%2' wymienionego przez określony komputer.\n\n
%n%nAKCJA UŻYTKOWNIKA\n\n
%nJeżeli to jest pierwsze wystąpienie tego zdarzenia dla określonego komputera\n
i konta, może to być przejściowy problem, który nie wymaga teraz\n
żadnej akcji. W przeciwnym przypadku można podjąć następujące kroki prowadzące do rozwiązania tego problemu:\n\n
%n%nJeżeli '%2' jest uprawnionym kontem komputera dla komputera '%1', komputer '%1'\n
powinien zostać przyłączony do domeny.\n\n
%n%nJeżeli '%2' jest uprawnionym kontem zaufanym międzydomenowym, zaufanie powinno zostać\n
utworzone ponownie.\n\n
%n%nW przeciwnym przypadku, zakładając że konto '%2' nie jest uprawnionym kontem, należy wykonać\n
następującą akcję na komputerze '%1':\n\n
%n%nJeżeli komputer '%1' jest kontrolerem domeny, zaufanie skojarzone z kontem '%2' powinno zostać usunięte.\n\n
%n%nJeżeli komputer '%1' nie jest kontrolerem domeny, powinien zostać odłączony od domeny.
.
Language=Romanian
The session setup from computer '%1' failed because the security database
does not contain a trust account '%2' referenced by the specified computer.



USER ACTION


If this is the first occurrence of this event for the specified computer
and account, this may be a transient issue that doesn't require any action
at this time.

If this is a Read-Only Domain Controller and '%2' is a legitimate machine
account for the computer '%1' then '%1' should be marked cacheable for this
location if appropriate or otherwise ensure connectivity to a domain controller
capable of servicing the request (for example a writable domain controller).

Otherwise, the following steps may be taken to resolve this problem:



If '%2' is a legitimate machine account for the computer '%1', then '%1'
should be rejoined to the domain.



If '%2' is a legitimate interdomain trust account, then the trust should
be recreated.



Otherwise, assuming that '%2' is not a legitimate account, the following
action should be taken on '%1':



If '%1' is a Domain Controller, then the trust associated with '%2' should be deleted.



If '%1' is not a Domain Controller, it should be disjoined from the domain.
.
Language=Russian
The session setup from computer '%1' failed because the security database
does not contain a trust account '%2' referenced by the specified computer.



USER ACTION


If this is the first occurrence of this event for the specified computer
and account, this may be a transient issue that doesn't require any action
at this time.

If this is a Read-Only Domain Controller and '%2' is a legitimate machine
account for the computer '%1' then '%1' should be marked cacheable for this
location if appropriate or otherwise ensure connectivity to a domain controller
capable of servicing the request (for example a writable domain controller).

Otherwise, the following steps may be taken to resolve this problem:



If '%2' is a legitimate machine account for the computer '%1', then '%1'
should be rejoined to the domain.



If '%2' is a legitimate interdomain trust account, then the trust should
be recreated.



Otherwise, assuming that '%2' is not a legitimate account, the following
action should be taken on '%1':



If '%1' is a Domain Controller, then the trust associated with '%2' should be deleted.



If '%1' is not a Domain Controller, it should be disjoined from the domain.
.
Language=Spanish
The session setup from computer '%1' failed because the security database
does not contain a trust account '%2' referenced by the specified computer.



USER ACTION


If this is the first occurrence of this event for the specified computer
and account, this may be a transient issue that doesn't require any action
at this time.

If this is a Read-Only Domain Controller and '%2' is a legitimate machine
account for the computer '%1' then '%1' should be marked cacheable for this
location if appropriate or otherwise ensure connectivity to a domain controller
capable of servicing the request (for example a writable domain controller).

Otherwise, the following steps may be taken to resolve this problem:



If '%2' is a legitimate machine account for the computer '%1', then '%1'
should be rejoined to the domain.



If '%2' is a legitimate interdomain trust account, then the trust should
be recreated.



Otherwise, assuming that '%2' is not a legitimate account, the following
action should be taken on '%1':



If '%1' is a Domain Controller, then the trust associated with '%2' should be deleted.



If '%1' is not a Domain Controller, it should be disjoined from the domain.
.
Language=Turkish
The session setup from computer '%1' failed because the security database
does not contain a trust account '%2' referenced by the specified computer.



USER ACTION


If this is the first occurrence of this event for the specified computer
and account, this may be a transient issue that doesn't require any action
at this time.

If this is a Read-Only Domain Controller and '%2' is a legitimate machine
account for the computer '%1' then '%1' should be marked cacheable for this
location if appropriate or otherwise ensure connectivity to a domain controller
capable of servicing the request (for example a writable domain controller).

Otherwise, the following steps may be taken to resolve this problem:



If '%2' is a legitimate machine account for the computer '%1', then '%1'
should be rejoined to the domain.



If '%2' is a legitimate interdomain trust account, then the trust should
be recreated.



Otherwise, assuming that '%2' is not a legitimate account, the following
action should be taken on '%1':



If '%1' is a Domain Controller, then the trust associated with '%2' should be deleted.



If '%1' is not a Domain Controller, it should be disjoined from the domain.
.
Language=Chinese
来自计算机 '%1' 的会话建立失败，因为安全数据库

不包含指定计算机引用的信任帐户 '%2'。


%n%n用户操作


%n如果这是指定计算机和帐户首次发生此事件，

则这可能是暂时性问题，目前无需执行任何操作。

否则，可以采取以下步骤解决此问题：


%n%n如果 '%2' 是计算机 '%1' 的合法计算机帐户，则应将 '%1'

重新加入域。


%n%n如果 '%2' 是合法的域间信任帐户，则应

重新创建该信任。


%n%n否则，假定 '%2' 不是合法帐户，则应对 '%1'

采取以下操作：


%n%n如果 '%1' 是域控制器，则应删除与 '%2' 关联的信任。


%n%n如果 '%1' 不是域控制器，则应将其从域中脱离。
.
Language=Taiwanese
來自電腦 '%1' 的工作階段建立失敗，因為安全性資料庫

不包含指定電腦所參考的信任帳戶 '%2'。


%n%n使用者動作


%n如果這是指定電腦與帳戶第一次發生此事件，

這可能是暫時性問題，目前不需要採取任何動作。

否則，您可以採取下列步驟來解決此問題：


%n%n如果 '%2' 是電腦 '%1' 的合法電腦帳戶，則應將 '%1'

重新加入網域。


%n%n如果 '%2' 是合法的網域間信任帳戶，則應

重新建立信任。


%n%n否則，假設 '%2' 不是合法帳戶，則應對 '%1'

採取下列動作：


%n%n如果 '%1' 是網域控制站，則應刪除與 '%2' 相關聯的信任。


%n%n如果 '%1' 不是網域控制站，則應將其退出網域。
.

MessageId=5724
Severity=Success
Facility=System
SymbolicName=NELOG_FailedToRegisterSC
Language=English
Could not register control handler with service controller %1.
.
Language=Polish
Nie można zarejestrować programu obsługi sterowania na kontrolerze usług %1.
.
Language=Romanian
Could not register control handler with service controller %1.
.
Language=Russian
Could not register control handler with service controller %1.
.
Language=Spanish
Could not register control handler with service controller %1.
.
Language=Turkish
Could not register control handler with service controller %1.
.
Language=Chinese
无法向服务控制器 %1 注册控制处理程序。
.
Language=Taiwanese
無法向服務控制器 %1 註冊控制處理常式。
.

MessageId=5725
Severity=Success
Facility=System
SymbolicName=NELOG_FailedToSetServiceStatus
Language=English
Could not set service status with service controller %1.
.
Language=Polish
Nie można ustawić stanu usługi na kontrolerze usług %1.
.
Language=Romanian
Could not set service status with service controller %1.
.
Language=Russian
Could not set service status with service controller %1.
.
Language=Spanish
Could not set service status with service controller %1.
.
Language=Turkish
Could not set service status with service controller %1.
.
Language=Chinese
无法向服务控制器 %1 设置服务状态。
.
Language=Taiwanese
無法向服務控制器 %1 設定服務狀態。
.

MessageId=5726
Severity=Success
Facility=System
SymbolicName=NELOG_FailedToGetComputerName
Language=English
Could not find the computer name %1.
.
Language=Polish
Nie można odnaleźć nazwy komputera %1.
.
Language=Romanian
Could not find the computer name %1.
.
Language=Russian
Could not find the computer name %1.
.
Language=Spanish
Could not find the computer name %1.
.
Language=Turkish
Could not find the computer name %1.
.
Language=Chinese
找不到计算机名 %1。
.
Language=Taiwanese
找不到電腦名稱 %1。
.

MessageId=5727
Severity=Success
Facility=System
SymbolicName=NELOG_DriverNotLoaded
Language=English
Could not load %1 device driver.
.
Language=Polish
Nie można załadować sterownika urządzenia %1.
.
Language=Romanian
Could not load %1 device driver.
.
Language=Russian
Could not load %1 device driver.
.
Language=Spanish
Could not load %1 device driver.
.
Language=Turkish
Could not load %1 device driver.
.
Language=Chinese
无法加载 %1 设备驱动程序。
.
Language=Taiwanese
無法載入 %1 裝置驅動程式。
.

MessageId=5728
Severity=Success
Facility=System
SymbolicName=NELOG_NoTranportLoaded
Language=English
Could not load any transport.
.
Language=Polish
Nie można załadować żadnego transportu.
.
Language=Romanian
Could not load any transport.
.
Language=Russian
Could not load any transport.
.
Language=Spanish
Could not load any transport.
.
Language=Turkish
Could not load any transport.
.
Language=Chinese
无法加载任何传输。
.
Language=Taiwanese
無法載入任何傳輸。
.

MessageId=5729
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedDomainDelta
Language=English
Replication of the %1 Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Polish
Replikacja obiektu domeny %1: \"%2\" z podstawowego kontrolera domeny %3\n
nie powiodła się z powodu następującego błędu: %n%4
.
Language=Romanian
Replication of the %1 Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Russian
Replication of the %1 Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Spanish
Replication of the %1 Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Turkish
Replication of the %1 Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Chinese
从主域控制器

%3 复制 %1 域对象 \"%2\" 失败，出现以下错误：%n%4
.
Language=Taiwanese
從主網域控制站

%3 複寫 %1 網域物件 \"%2\" 失敗，發生下列錯誤：%n%4
.

MessageId=5730
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedGlobalGroupDelta
Language=English
Replication of the %1 Global Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Polish
Replikacja grupy globalnej %1: \"%2\" z podstawowego kontrolera domeny %3\n
nie powiodła się z powodu następującego błędu: %n%4
.
Language=Romanian
Replication of the %1 Global Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Russian
Replication of the %1 Global Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Spanish
Replication of the %1 Global Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Turkish
Replication of the %1 Global Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Chinese
从主域控制器

%3 复制 %1 全局组 \"%2\" 失败，出现以下错误：%n%4
.
Language=Taiwanese
從主網域控制站

%3 複寫 %1 全域群組 \"%2\" 失敗，發生下列錯誤：%n%4
.

MessageId=5731
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedLocalGroupDelta
Language=English
Replication of the %1 Local Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Polish
Replikacja grupy lokalnej %1: \"%2\" z podstawowego kontrolera domeny %3\n
nie powiodła się z powodu następującego błędu: %n%4
.
Language=Romanian
Replication of the %1 Local Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Russian
Replication of the %1 Local Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Spanish
Replication of the %1 Local Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Turkish
Replication of the %1 Local Group "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Chinese
从主域控制器

%3 复制 %1 本地组 \"%2\" 失败，出现以下错误：%n%4
.
Language=Taiwanese
從主網域控制站

%3 複寫 %1 本機群組 \"%2\" 失敗，發生下列錯誤：%n%4
.

MessageId=5732
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedUserDelta
Language=English
Replication of the %1 User "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Polish
Replikacja użytkownika %1: \"%2\" z podstawowego kontrolera domeny %3\n
nie powiodła się z powodu następującego błędu: %n%4
.
Language=Romanian
Replication of the %1 User "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Russian
Replication of the %1 User "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Spanish
Replication of the %1 User "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Turkish
Replication of the %1 User "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Chinese
从主域控制器

%3 复制 %1 用户 \"%2\" 失败，出现以下错误：%n%4
.
Language=Taiwanese
從主網域控制站

%3 複寫 %1 使用者 \"%2\" 失敗，發生下列錯誤：%n%4
.

MessageId=5733
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedPolicyDelta
Language=English
Replication of the %1 Policy Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Polish
Replikacja obiektu zasad %1: \"%2\" z podstawowego kontrolera domeny %3\n
nie powiodła się z powodu następującego błędu: %n%4
.
Language=Romanian
Replication of the %1 Policy Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Russian
Replication of the %1 Policy Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Spanish
Replication of the %1 Policy Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Turkish
Replication of the %1 Policy Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Chinese
从主域控制器

%3 复制 %1 策略对象 \"%2\" 失败，出现以下错误：%n%4
.
Language=Taiwanese
從主網域控制站

%3 複寫 %1 原則物件 \"%2\" 失敗，發生下列錯誤：%n%4
.

MessageId=5734
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedTrustedDomainDelta
Language=English
Replication of the %1 Trusted Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Polish
Replikacja obiektu domeny zaufanej %1: \"%2\" z podstawowego kontrolera domeny %3\n
nie powiodła się z powodu następującego błędu: %n%4
.
Language=Romanian
Replication of the %1 Trusted Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Russian
Replication of the %1 Trusted Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Spanish
Replication of the %1 Trusted Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Turkish
Replication of the %1 Trusted Domain Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Chinese
从主域控制器

%3 复制 %1 受信任域对象 \"%2\" 失败，出现以下错误：%n%4
.
Language=Taiwanese
從主網域控制站

%3 複寫 %1 受信任網域物件 \"%2\" 失敗，發生下列錯誤：%n%4
.

MessageId=5735
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedAccountDelta
Language=English
Replication of the %1 Account Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Polish
Replikacja obiektu konta %1: \"%2\" z podstawowego kontrolera domeny %3\n
nie powiodła się z powodu następującego błędu: %n%4
.
Language=Romanian
Replication of the %1 Account Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Russian
Replication of the %1 Account Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Spanish
Replication of the %1 Account Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Turkish
Replication of the %1 Account Object "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Chinese
从主域控制器

%3 复制 %1 帐户对象 \"%2\" 失败，出现以下错误：%n%4
.
Language=Taiwanese
從主網域控制站

%3 複寫 %1 帳戶物件 \"%2\" 失敗，發生下列錯誤：%n%4
.

MessageId=5736
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedSecretDelta
Language=English
Replication of the %1 Secret "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Polish
Replikacja sekretu %1: \"%2\" z podstawowego kontrolera domeny %3\n
nie powiodła się z powodu następującego błędu: %n%4
.
Language=Romanian
Replication of the %1 Secret "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Russian
Replication of the %1 Secret "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Spanish
Replication of the %1 Secret "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Turkish
Replication of the %1 Secret "%2" from primary domain controller
%3 failed with the following error: 
%4
.
Language=Chinese
从主域控制器

%3 复制 %1 机密 \"%2\" 失败，出现以下错误：%n%4
.
Language=Taiwanese
從主網域控制站

%3 複寫 %1 機密 \"%2\" 失敗，發生下列錯誤：%n%4
.

MessageId=5737
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonSystemError
Language=English
The system returned the following unexpected error code: 
%1
.
Language=Polish
System zwrócił następujący nieoczekiwany kod błędu: %n%1
.
Language=Romanian
The system returned the following unexpected error code: 
%1
.
Language=Russian
The system returned the following unexpected error code: 
%1
.
Language=Spanish
The system returned the following unexpected error code: 
%1
.
Language=Turkish
The system returned the following unexpected error code: 
%1
.
Language=Chinese
系统返回了以下意外错误代码：%n%1
.
Language=Taiwanese
系統傳回了下列未預期的錯誤碼：%n%1
.

MessageId=5738
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDuplicateMachineAccounts
Language=English
Netlogon has detected two machine accounts for server "%1".
The server can be either a Windows 2000 Server that is a member of the
domain or the server can be a LAN Manager server with an account in the
SERVERS global group.  It cannot be both.
.
Language=Polish
Netlogon: wykryto dwa konta komputera dla serwera \"%1\".\n
Serwer może być albo serwerem Windows 2000, który jest członkiem domeny\n
albo serwerem LAN Manager z kontem w grupie globalnej SERVERS\n
Nie może być jednocześnie jednym i drugim.
.
Language=Romanian
Netlogon has detected two machine accounts for server "%1".
The server can be either a Windows 2000 Server that is a member of the
domain or the server can be a LAN Manager server with an account in the
SERVERS global group.  It cannot be both.
.
Language=Russian
Netlogon has detected two machine accounts for server "%1".
The server can be either a Windows 2000 Server that is a member of the
domain or the server can be a LAN Manager server with an account in the
SERVERS global group.  It cannot be both.
.
Language=Spanish
Netlogon has detected two machine accounts for server "%1".
The server can be either a Windows 2000 Server that is a member of the
domain or the server can be a LAN Manager server with an account in the
SERVERS global group.  It cannot be both.
.
Language=Turkish
Netlogon has detected two machine accounts for server "%1".
The server can be either a Windows 2000 Server that is a member of the
domain or the server can be a LAN Manager server with an account in the
SERVERS global group.  It cannot be both.
.
Language=Chinese
Netlogon 检测到服务器 \"%1\" 有两个计算机帐户。

该服务器可以是作为域成员的 Windows 2000 Server，

也可以是在 SERVERS 全局组中拥有帐户的 LAN Manager 服务器。

两者不可兼得。
.
Language=Taiwanese
Netlogon 偵測到伺服器 \"%1\" 有兩個電腦帳戶。

此伺服器可以是網域成員的 Windows 2000 Server，

或者是在 SERVERS 全域群組中擁有帳戶的 LAN Manager 伺服器。

兩者不可兼得。
.

MessageId=5739
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonTooManyGlobalGroups
Language=English
This domain has more global groups than can be replicated to a LanMan
BDC.  Either delete some of your global groups or remove the LanMan
BDCs from the domain.
.
Language=Polish
Ta domena ma więcej grup globalnych niż można zreplikować dla LanMan BDC\n
Usuń część grup globalnych lub usuń LanMan BDC z domeny.
.
Language=Romanian
This domain has more global groups than can be replicated to a LanMan
BDC.  Either delete some of your global groups or remove the LanMan
BDCs from the domain.
.
Language=Russian
This domain has more global groups than can be replicated to a LanMan
BDC.  Either delete some of your global groups or remove the LanMan
BDCs from the domain.
.
Language=Spanish
This domain has more global groups than can be replicated to a LanMan
BDC.  Either delete some of your global groups or remove the LanMan
BDCs from the domain.
.
Language=Turkish
This domain has more global groups than can be replicated to a LanMan
BDC.  Either delete some of your global groups or remove the LanMan
BDCs from the domain.
.
Language=Chinese
此域的全局组数量超过了可复制到 LanMan

BDC 的数量。请删除部分全局组，或从域中删除 LanMan

BDC。
.
Language=Taiwanese
此網域的全域群組數目超過可複寫到 LanMan

BDC 的數量。請刪除部分全域群組，或從網域中移除 LanMan

BDC。
.

MessageId=5740
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonBrowserDriver
Language=English
The Browser driver returned the following error to Netlogon: 
%1
.
Language=Polish
Sterownik przeglądarki zwrócił do usługi Netlogon następujący błąd: %n%1
.
Language=Romanian
The Browser driver returned the following error to Netlogon: 
%1
.
Language=Russian
The Browser driver returned the following error to Netlogon: 
%1
.
Language=Spanish
The Browser driver returned the following error to Netlogon: 
%1
.
Language=Turkish
The Browser driver returned the following error to Netlogon: 
%1
.
Language=Chinese
Browser 驱动程序向 Netlogon 返回了以下错误：%n%1
.
Language=Taiwanese
Browser 驅動程式將下列錯誤傳回給 Netlogon：%n%1
.

MessageId=5741
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonAddNameFailure
Language=English
Netlogon could not register the %1<1B> name for the following reason: 
%2
.
Language=Polish
Usługa Netlogon nie mogła zarejestrować nazwy %1<1B> z następującego powodu: %n%2
.
Language=Romanian
Netlogon could not register the %1<1B> name for the following reason: 
%2
.
Language=Russian
Netlogon could not register the %1<1B> name for the following reason: 
%2
.
Language=Spanish
Netlogon could not register the %1<1B> name for the following reason: 
%2
.
Language=Turkish
Netlogon could not register the %1<1B> name for the following reason: 
%2
.
Language=Chinese
Netlogon 无法注册 %1<1B> 名称，原因如下：%n%2
.
Language=Taiwanese
Netlogon 無法註冊 %1<1B> 名稱，原因如下：%n%2
.

MessageId=5742
Severity=Success
Facility=System
SymbolicName=NELOG_RplMessages
Language=English
Service failed to retrieve messages needed to boot remote boot clients.
.
Language=Polish
Pobranie przez usługę komunikatów niezbędnych do rozruchu klientów rozruchu zdalnego nie powiodło się.
.
Language=Romanian
Service failed to retrieve messages needed to boot remote boot clients.
.
Language=Russian
Service failed to retrieve messages needed to boot remote boot clients.
.
Language=Spanish
Service failed to retrieve messages needed to boot remote boot clients.
.
Language=Turkish
Service failed to retrieve messages needed to boot remote boot clients.
.
Language=Chinese
服务未能检索启动远程启动客户端所需的消息。
.
Language=Taiwanese
服務無法擷取啟動遠端開機用戶端所需的訊息。
.

MessageId=5743
Severity=Success
Facility=System
SymbolicName=NELOG_RplXnsBoot
Language=English
Service experienced a severe error and can no longer provide remote boot
for 3Com 3Start remote boot clients.
.
Language=Polish
Usługa napotkała poważny błąd i nie może już zapewniać rozruchu zdalnego\n
klientom rozruchu zdalnego 3Com 3Start.
.
Language=Romanian
Service experienced a severe error and can no longer provide remote boot
for 3Com 3Start remote boot clients.
.
Language=Russian
Service experienced a severe error and can no longer provide remote boot
for 3Com 3Start remote boot clients.
.
Language=Spanish
Service experienced a severe error and can no longer provide remote boot
for 3Com 3Start remote boot clients.
.
Language=Turkish
Service experienced a severe error and can no longer provide remote boot
for 3Com 3Start remote boot clients.
.
Language=Chinese
服务遇到严重错误，无法再为 3Com 3Start 远程启动客户端

提供远程启动。
.
Language=Taiwanese
服務發生嚴重錯誤，無法再為 3Com 3Start 遠端開機用戶端

提供遠端開機。
.

MessageId=5744
Severity=Success
Facility=System
SymbolicName=NELOG_RplSystem
Language=English
Service experienced a severe system error and will shut itself down.
.
Language=Polish
Usługa napotkała poważny błąd systemu i nastąpi jej zamknięcie.
.
Language=Romanian
Service experienced a severe system error and will shut itself down.
.
Language=Russian
Service experienced a severe system error and will shut itself down.
.
Language=Spanish
Service experienced a severe system error and will shut itself down.
.
Language=Turkish
Service experienced a severe system error and will shut itself down.
.
Language=Chinese
服务遇到严重系统错误，将自行关闭。
.
Language=Taiwanese
服務發生嚴重的系統錯誤，將會自行關閉。
.

MessageId=5745
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaTimeout
Language=English
Client with computer name %1 failed to acknowledge receipt of the
boot data.  Remote boot of this client was not completed.
.
Language=Polish
Klient o nazwie komputera %1 nie potwierdził odbioru danych rozruchowych\n
Zdalny rozruch tego klienta nie został zakończony.
.
Language=Romanian
Client with computer name %1 failed to acknowledge receipt of the
boot data.  Remote boot of this client was not completed.
.
Language=Russian
Client with computer name %1 failed to acknowledge receipt of the
boot data.  Remote boot of this client was not completed.
.
Language=Spanish
Client with computer name %1 failed to acknowledge receipt of the
boot data.  Remote boot of this client was not completed.
.
Language=Turkish
Client with computer name %1 failed to acknowledge receipt of the
boot data.  Remote boot of this client was not completed.
.
Language=Chinese
计算机名为 %1 的客户端未能确认已收到

启动数据。此客户端的远程启动未完成。
.
Language=Taiwanese
電腦名稱為 %1 的用戶端無法確認已收到

開機資料。此用戶端的遠端開機未完成。
.

MessageId=5746
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaFileOpen
Language=English
Client with computer name %1 was not booted due to an error in opening
file %2.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 nie powiódł się z powodu wystąpienia błędu\n
podczas otwierania pliku %2.
.
Language=Romanian
Client with computer name %1 was not booted due to an error in opening
file %2.
.
Language=Russian
Client with computer name %1 was not booted due to an error in opening
file %2.
.
Language=Spanish
Client with computer name %1 was not booted due to an error in opening
file %2.
.
Language=Turkish
Client with computer name %1 was not booted due to an error in opening
file %2.
.
Language=Chinese
由于打开文件 %2 时出错，计算机名为 %1 的客户端

未能启动。
.
Language=Taiwanese
由於開啟檔案 %2 時發生錯誤，電腦名稱為 %1 的用戶端

未能開機。
.

MessageId=5747
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaFileRead
Language=English
Client with computer name %1 was not booted due to an error in reading
file %2.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 nie powiódł się z powodu wystąpienia błędu\n
podczas odczytywania pliku %2.
.
Language=Romanian
Client with computer name %1 was not booted due to an error in reading
file %2.
.
Language=Russian
Client with computer name %1 was not booted due to an error in reading
file %2.
.
Language=Spanish
Client with computer name %1 was not booted due to an error in reading
file %2.
.
Language=Turkish
Client with computer name %1 was not booted due to an error in reading
file %2.
.
Language=Chinese
由于读取文件 %2 时出错，计算机名为 %1 的客户端

未能启动。
.
Language=Taiwanese
由於讀取檔案 %2 時發生錯誤，電腦名稱為 %1 的用戶端

未能開機。
.

MessageId=5748
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaMemory
Language=English
Client with computer name %1 was not booted due to insufficient memory
at the remote boot server.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 nie powiódł się z powodu niewystarczającej\n
ilości pamięci na serwerze rozruchu zdalnego.
.
Language=Romanian
Client with computer name %1 was not booted due to insufficient memory
at the remote boot server.
.
Language=Russian
Client with computer name %1 was not booted due to insufficient memory
at the remote boot server.
.
Language=Spanish
Client with computer name %1 was not booted due to insufficient memory
at the remote boot server.
.
Language=Turkish
Client with computer name %1 was not booted due to insufficient memory
at the remote boot server.
.
Language=Chinese
由于远程启动服务器上的内存不足，

计算机名为 %1 的客户端未能启动。
.
Language=Taiwanese
由於遠端啟動伺服器上的記憶體不足，

電腦名稱為 %1 的用戶端未能啟動。
.

MessageId=5749
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaFileChecksum
Language=English
Client with computer name %1 will be booted without using checksums
because checksum for file %2 could not be calculated.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 będzie przeprowadzony bez używania\n
sum kontrolnych, ponieważ nie można obliczyć sumy kontrolnej dla pliku %2.
.
Language=Romanian
Client with computer name %1 will be booted without using checksums
because checksum for file %2 could not be calculated.
.
Language=Russian
Client with computer name %1 will be booted without using checksums
because checksum for file %2 could not be calculated.
.
Language=Spanish
Client with computer name %1 will be booted without using checksums
because checksum for file %2 could not be calculated.
.
Language=Turkish
Client with computer name %1 will be booted without using checksums
because checksum for file %2 could not be calculated.
.
Language=Chinese
计算机名为 %1 的客户端将在不使用校验和的情况下启动，

因为无法计算文件 %2 的校验和。
.
Language=Taiwanese
電腦名稱為 %1 的用戶端將在不使用總和檢查碼的情況下啟動，

因為無法計算檔案 %2 的總和檢查碼。
.

MessageId=5750
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaFileLineCount
Language=English
Client with computer name %1 was not booted due to too many lines in
file %2.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 nie powiódł się z powodu\n
zbyt dużej liczby wierszy w pliku %2.
.
Language=Romanian
Client with computer name %1 was not booted due to too many lines in
file %2.
.
Language=Russian
Client with computer name %1 was not booted due to too many lines in
file %2.
.
Language=Spanish
Client with computer name %1 was not booted due to too many lines in
file %2.
.
Language=Turkish
Client with computer name %1 was not booted due to too many lines in
file %2.
.
Language=Chinese
由于文件 %2 中的行数过多，

计算机名为 %1 的客户端未能启动。
.
Language=Taiwanese
由於檔案 %2 中的行數過多，

電腦名稱為 %1 的用戶端未能啟動。
.

MessageId=5751
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaBbcFile
Language=English
Client with computer name %1 was not booted because the boot block
configuration file %2 for this client does not contain boot block
line and/or loader line.
.
Language=Polish
Rozruch komputera %1 nie powiódł się, ponieważ\n
plik konfiguracyjny %2 dla tego klienta nie zawiera wiersza bloku rozruchowego\n
i/lub wiersza programu ładującego.
.
Language=Romanian
Client with computer name %1 was not booted because the boot block
configuration file %2 for this client does not contain boot block
line and/or loader line.
.
Language=Russian
Client with computer name %1 was not booted because the boot block
configuration file %2 for this client does not contain boot block
line and/or loader line.
.
Language=Spanish
Client with computer name %1 was not booted because the boot block
configuration file %2 for this client does not contain boot block
line and/or loader line.
.
Language=Turkish
Client with computer name %1 was not booted because the boot block
configuration file %2 for this client does not contain boot block
line and/or loader line.
.
Language=Chinese
计算机名为 %1 的客户端未能启动，因为此客户端的启动块

配置文件 %2 中不包含启动块行

和/或加载程序行。
.
Language=Taiwanese
電腦名稱為 %1 的用戶端未能啟動，因為此用戶端的啟動區塊

設定檔 %2 中未包含啟動區塊行

及/或載入程式行。
.

MessageId=5752
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaFileSize
Language=English
Client with computer name %1 was not booted due to a bad size of
file %2.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 nie powiódł się z powodu\n
złego rozmiaru pliku %2.
.
Language=Romanian
Client with computer name %1 was not booted due to a bad size of
file %2.
.
Language=Russian
Client with computer name %1 was not booted due to a bad size of
file %2.
.
Language=Spanish
Client with computer name %1 was not booted due to a bad size of
file %2.
.
Language=Turkish
Client with computer name %1 was not booted due to a bad size of
file %2.
.
Language=Chinese
由于文件 %2 的大小不正确，

计算机名为 %1 的客户端未能启动。
.
Language=Taiwanese
由於檔案 %2 的大小不正確，

電腦名稱為 %1 的用戶端未能啟動。
.

MessageId=5753
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaInternal
Language=English
Client with computer name %1 was not booted due to remote boot
service internal error.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 nie powiódł się z powodu\n
wewnętrznego błędu usługi rozruchu zdalnego.
.
Language=Romanian
Client with computer name %1 was not booted due to remote boot
service internal error.
.
Language=Russian
Client with computer name %1 was not booted due to remote boot
service internal error.
.
Language=Spanish
Client with computer name %1 was not booted due to remote boot
service internal error.
.
Language=Turkish
Client with computer name %1 was not booted due to remote boot
service internal error.
.
Language=Chinese
由于远程启动服务内部错误，

计算机名为 %1 的客户端未能启动。
.
Language=Taiwanese
由於遠端啟動服務發生內部錯誤，

電腦名稱為 %1 的用戶端未能啟動。
.

MessageId=5754
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaWrongVersion
Language=English
Client with computer name %1 was not booted because file %2 has an
invalid boot header.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 nie powiódł się, ponieważ\n
plik %2 ma nieprawidłowy nagłówek rozruchu.
.
Language=Romanian
Client with computer name %1 was not booted because file %2 has an
invalid boot header.
.
Language=Russian
Client with computer name %1 was not booted because file %2 has an
invalid boot header.
.
Language=Spanish
Client with computer name %1 was not booted because file %2 has an
invalid boot header.
.
Language=Turkish
Client with computer name %1 was not booted because file %2 has an
invalid boot header.
.
Language=Chinese
计算机名为 %1 的客户端未能启动，因为文件 %2 具有

无效的启动头。
.
Language=Taiwanese
電腦名稱為 %1 的用戶端未能啟動，因為檔案 %2 的

啟動標頭無效。
.

MessageId=5755
Severity=Success
Facility=System
SymbolicName=NELOG_RplWkstaNetwork
Language=English
Client with computer name %1 was not booted due to network error.
.
Language=Polish
Rozruch klienta o nazwie komputera %1 nie powiódł się z powodu błędu sieciowego.
.
Language=Romanian
Client with computer name %1 was not booted due to network error.
.
Language=Russian
Client with computer name %1 was not booted due to network error.
.
Language=Spanish
Client with computer name %1 was not booted due to network error.
.
Language=Turkish
Client with computer name %1 was not booted due to network error.
.
Language=Chinese
由于网络错误，计算机名为 %1 的客户端未能启动。
.
Language=Taiwanese
由於網路錯誤，電腦名稱為 %1 的用戶端未能啟動。
.

MessageId=5756
Severity=Success
Facility=System
SymbolicName=NELOG_RplAdapterResource
Language=English
Client with adapter id %1 was not booted due to lack of resources.
.
Language=Polish
Rozruch klienta o identyfikatorze karty %1 nie powiódł się z powodu braku zasobów.
.
Language=Romanian
Client with adapter id %1 was not booted due to lack of resources.
.
Language=Russian
Client with adapter id %1 was not booted due to lack of resources.
.
Language=Spanish
Client with adapter id %1 was not booted due to lack of resources.
.
Language=Turkish
Client with adapter id %1 was not booted due to lack of resources.
.
Language=Chinese
由于资源不足，适配器 ID 为 %1 的客户端未能启动。
.
Language=Taiwanese
由於資源不足，介面卡 ID 為 %1 的用戶端未能啟動。
.

MessageId=5757
Severity=Success
Facility=System
SymbolicName=NELOG_RplFileCopy
Language=English
Service experienced error copying file or directory %1.
.
Language=Polish
Usługa napotkała błąd podczas kopiowania pliku lub katalogu %1.
.
Language=Romanian
Service experienced error copying file or directory %1.
.
Language=Russian
Service experienced error copying file or directory %1.
.
Language=Spanish
Service experienced error copying file or directory %1.
.
Language=Turkish
Service experienced error copying file or directory %1.
.
Language=Chinese
服务在复制文件或目录 %1 时出错。
.
Language=Taiwanese
服務在複製檔案或目錄 %1 時發生錯誤。
.

MessageId=5758
Severity=Success
Facility=System
SymbolicName=NELOG_RplFileDelete
Language=English
Service experienced error deleting file or directory %1.
.
Language=Polish
Usługa napotkała błąd podczas usuwania pliku lub katalogu %1.
.
Language=Romanian
Service experienced error deleting file or directory %1.
.
Language=Russian
Service experienced error deleting file or directory %1.
.
Language=Spanish
Service experienced error deleting file or directory %1.
.
Language=Turkish
Service experienced error deleting file or directory %1.
.
Language=Chinese
服务在删除文件或目录 %1 时出错。
.
Language=Taiwanese
服務在刪除檔案或目錄 %1 時發生錯誤。
.

MessageId=5759
Severity=Success
Facility=System
SymbolicName=NELOG_RplFilePerms
Language=English
Service experienced error setting permissions on file or directory %1.
.
Language=Polish
Usługa napotkała błąd podczas ustawiania uprawnień dla pliku lub katalogu %1.
.
Language=Romanian
Service experienced error setting permissions on file or directory %1.
.
Language=Russian
Service experienced error setting permissions on file or directory %1.
.
Language=Spanish
Service experienced error setting permissions on file or directory %1.
.
Language=Turkish
Service experienced error setting permissions on file or directory %1.
.
Language=Chinese
服务在设置文件或目录 %1 的权限时出错。
.
Language=Taiwanese
服務在設定檔案或目錄 %1 的權限時發生錯誤。
.

MessageId=5760
Severity=Success
Facility=System
SymbolicName=NELOG_RplCheckConfigs
Language=English
Service experienced error evaluating RPL configurations.
.
Language=Polish
Usługa napotkała błąd podczas obliczania konfiguracji RPL.
.
Language=Romanian
Service experienced error evaluating RPL configurations.
.
Language=Russian
Service experienced error evaluating RPL configurations.
.
Language=Spanish
Service experienced error evaluating RPL configurations.
.
Language=Turkish
Service experienced error evaluating RPL configurations.
.
Language=Chinese
服务在评估 RPL 配置时出错。
.
Language=Taiwanese
服務在評估 RPL 組態時發生錯誤。
.

MessageId=5761
Severity=Success
Facility=System
SymbolicName=NELOG_RplCreateProfiles
Language=English
Service experienced error creating RPL profiles for all configurations.
.
Language=Polish
Usługa napotkała błąd podczas tworzenia profilów RPL dla wszystkich konfiguracji.
.
Language=Romanian
Service experienced error creating RPL profiles for all configurations.
.
Language=Russian
Service experienced error creating RPL profiles for all configurations.
.
Language=Spanish
Service experienced error creating RPL profiles for all configurations.
.
Language=Turkish
Service experienced error creating RPL profiles for all configurations.
.
Language=Chinese
服务在为所有配置创建 RPL 配置文件时出错。
.
Language=Taiwanese
服務在為所有組態建立 RPL 設定檔時發生錯誤。
.

MessageId=5762
Severity=Success
Facility=System
SymbolicName=NELOG_RplRegistry
Language=English
Service experienced error accessing registry.
.
Language=Polish
Usługa napotkała błąd podczas próby dostępu do Rejestru.
.
Language=Romanian
Service experienced error accessing registry.
.
Language=Russian
Service experienced error accessing registry.
.
Language=Spanish
Service experienced error accessing registry.
.
Language=Turkish
Service experienced error accessing registry.
.
Language=Chinese
服务在访问注册表时出错。
.
Language=Taiwanese
服務在存取登錄時發生錯誤。
.

MessageId=5763
Severity=Success
Facility=System
SymbolicName=NELOG_RplReplaceRPLDISK
Language=English
Service experienced error replacing possibly outdated RPLDISK.SYS.
.
Language=Polish
Usługa napotkała błąd podczas zamiany prawdopodobnie zdezaktualizowanego pliku RPLDISK.SYS.
.
Language=Romanian
Service experienced error replacing possibly outdated RPLDISK.SYS.
.
Language=Russian
Service experienced error replacing possibly outdated RPLDISK.SYS.
.
Language=Spanish
Service experienced error replacing possibly outdated RPLDISK.SYS.
.
Language=Turkish
Service experienced error replacing possibly outdated RPLDISK.SYS.
.
Language=Chinese
服务在替换可能已过时的 RPLDISK.SYS 时出错。
.
Language=Taiwanese
服務在取代可能已過時的 RPLDISK.SYS 時發生錯誤。
.

MessageId=5764
Severity=Success
Facility=System
SymbolicName=NELOG_RplCheckSecurity
Language=English
Service experienced error adding security accounts or setting
file permissions.  These accounts are the RPLUSER local group
and the user accounts for the individual RPL workstations.
.
Language=Polish
Usługa napotkała błąd podczas dodawania kont zabezpieczeń lub ustawiania\n
uprawnień dla plików. Konta te są grupą lokalną RPLUSER, a konta użytkowników\n
są przeznaczone dla indywidualnych stacji roboczych RPL.
.
Language=Romanian
Service experienced error adding security accounts or setting
file permissions.  These accounts are the RPLUSER local group
and the user accounts for the individual RPL workstations.
.
Language=Russian
Service experienced error adding security accounts or setting
file permissions.  These accounts are the RPLUSER local group
and the user accounts for the individual RPL workstations.
.
Language=Spanish
Service experienced error adding security accounts or setting
file permissions.  These accounts are the RPLUSER local group
and the user accounts for the individual RPL workstations.
.
Language=Turkish
Service experienced error adding security accounts or setting
file permissions.  These accounts are the RPLUSER local group
and the user accounts for the individual RPL workstations.
.
Language=Chinese
服务在添加安全帐户或设置文件权限时出错。

这些帐户包括 RPLUSER 本地组

以及各个 RPL 工作站的用户帐户。
.
Language=Taiwanese
服務在新增安全性帳戶或設定檔案權限時發生錯誤。

這些帳戶包括 RPLUSER 本機群組

以及個別 RPL 工作站的使用者帳戶。
.

MessageId=5765
Severity=Success
Facility=System
SymbolicName=NELOG_RplBackupDatabase
Language=English
Service failed to back up its database.
.
Language=Polish
Zapisanie przez usługę kopii zapasowej jej bazy danych nie powiodło się.
.
Language=Romanian
Service failed to back up its database.
.
Language=Russian
Service failed to back up its database.
.
Language=Spanish
Service failed to back up its database.
.
Language=Turkish
Service failed to back up its database.
.
Language=Chinese
服务未能备份其数据库。
.
Language=Taiwanese
服務無法備份其資料庫。
.

MessageId=5766
Severity=Success
Facility=System
SymbolicName=NELOG_RplInitDatabase
Language=English
Service failed to initialize from its database.  The database may be
missing or corrupted.  Service will attempt restoring the database
from the backup.
.
Language=Polish
Zainicjowanie usługi z jej bazy danych nie powiodło się. Baza danych\n
może być nieobecna lub uszkodzona. Usługa podejmie próbę przywrócenia\n
bazy danych z kopii zapasowej.
.
Language=Romanian
Service failed to initialize from its database.  The database may be
missing or corrupted.  Service will attempt restoring the database
from the backup.
.
Language=Russian
Service failed to initialize from its database.  The database may be
missing or corrupted.  Service will attempt restoring the database
from the backup.
.
Language=Spanish
Service failed to initialize from its database.  The database may be
missing or corrupted.  Service will attempt restoring the database
from the backup.
.
Language=Turkish
Service failed to initialize from its database.  The database may be
missing or corrupted.  Service will attempt restoring the database
from the backup.
.
Language=Chinese
服务未能从其数据库初始化。数据库可能

丢失或已损坏。服务将尝试从备份还原

数据库。
.
Language=Taiwanese
服務無法從其資料庫初始化。資料庫可能

遺失或已損毀。服務將嘗試從備份還原

資料庫。
.

MessageId=5767
Severity=Success
Facility=System
SymbolicName=NELOG_RplRestoreDatabaseFailure
Language=English
Service failed to restore its database from the backup.  Service
will not start.
.
Language=Polish
Przywrócenie bazy danych usługi z jej kopii zapasowej\n
nie powiodło się. Usługa nie zostanie uruchomiona.
.
Language=Romanian
Service failed to restore its database from the backup.  Service
will not start.
.
Language=Russian
Service failed to restore its database from the backup.  Service
will not start.
.
Language=Spanish
Service failed to restore its database from the backup.  Service
will not start.
.
Language=Turkish
Service failed to restore its database from the backup.  Service
will not start.
.
Language=Chinese
服务未能从备份还原其数据库。

服务将无法启动。
.
Language=Taiwanese
服務無法從備份還原其資料庫。

服務將無法啟動。
.

MessageId=5768
Severity=Success
Facility=System
SymbolicName=NELOG_RplRestoreDatabaseSuccess
Language=English
Service successfully restored its database from the backup.
.
Language=Polish
Usługa pomyślnie przywróciła swoją bazę danych z kopii zapasowej.
.
Language=Romanian
Service successfully restored its database from the backup.
.
Language=Russian
Service successfully restored its database from the backup.
.
Language=Spanish
Service successfully restored its database from the backup.
.
Language=Turkish
Service successfully restored its database from the backup.
.
Language=Chinese
服务已成功从备份还原其数据库。
.
Language=Taiwanese
服務已成功從備份還原其資料庫。
.

MessageId=5769
Severity=Success
Facility=System
SymbolicName=NELOG_RplInitRestoredDatabase
Language=English
Service failed to initialize from its restored database.  Service
will not start.
.
Language=Polish
Zainicjowanie usługi z przywróconej bazy danych nie powiodło się\n
Usługa nie zostanie uruchomiona.
.
Language=Romanian
Service failed to initialize from its restored database.  Service
will not start.
.
Language=Russian
Service failed to initialize from its restored database.  Service
will not start.
.
Language=Spanish
Service failed to initialize from its restored database.  Service
will not start.
.
Language=Turkish
Service failed to initialize from its restored database.  Service
will not start.
.
Language=Chinese
服务未能从其还原的数据库初始化。

服务将无法启动。
.
Language=Taiwanese
服務無法從其還原的資料庫初始化。

服務將無法啟動。
.

MessageId=5770
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonSessionTypeWrong
Language=English
The session setup to the Windows Domain Controller %1 from computer
%2 using account %4 failed.  %2 is declared to be a BDC in domain %3.
However, %2 tried to connect as either a DC in a trusted domain,
a member workstation in domain %3, or as a server in domain %3.
Use the Active Directory Users and Computers tool or Server Manager to remove the BDC account for %2.
.
Language=Polish
Nie powiodło się ustawienie sesji kontrolera domeny Windows NT lub Windows 2000 %1 z komputera\n
%2 przy użyciu konta %4. %2 jest zadeklarowane jako BDC w domenie %3.\n
Podjęto jednak próbę podłączenia %2 jako kontrolera domeny w zaufanej domenie,\n
jako członkowskiej stacji roboczej w domenie %3 lub jako serwera w domenie %3.\n
Użyj narzędzia Użytkownicy i komputery usługi Active Directory lub Menedżera\n
serwerów, aby usunąć konto BDC dla %2.
.
Language=Romanian
The session setup to the Windows Domain Controller %1 from computer
%2 using account %4 failed.  %2 is declared to be a BDC in domain %3.
However, %2 tried to connect as either a DC in a trusted domain,
a member workstation in domain %3, or as a server in domain %3.
Use the Active Directory Users and Computers tool or Server Manager to remove the BDC account for %2.
.
Language=Russian
The session setup to the Windows Domain Controller %1 from computer
%2 using account %4 failed.  %2 is declared to be a BDC in domain %3.
However, %2 tried to connect as either a DC in a trusted domain,
a member workstation in domain %3, or as a server in domain %3.
Use the Active Directory Users and Computers tool or Server Manager to remove the BDC account for %2.
.
Language=Spanish
The session setup to the Windows Domain Controller %1 from computer
%2 using account %4 failed.  %2 is declared to be a BDC in domain %3.
However, %2 tried to connect as either a DC in a trusted domain,
a member workstation in domain %3, or as a server in domain %3.
Use the Active Directory Users and Computers tool or Server Manager to remove the BDC account for %2.
.
Language=Turkish
The session setup to the Windows Domain Controller %1 from computer
%2 using account %4 failed.  %2 is declared to be a BDC in domain %3.
However, %2 tried to connect as either a DC in a trusted domain,
a member workstation in domain %3, or as a server in domain %3.
Use the Active Directory Users and Computers tool or Server Manager to remove the BDC account for %2.
.
Language=Chinese
从计算机 %2 使用帐户 %4 到 Windows NT 或 Windows 2000 域控制器 %1 的

会话设置失败。%2 被声明为域 %3 中的 BDC。

但是，%2 试图作为受信任域中的 DC、

域 %3 中的成员工作站或域 %3 中的服务器进行连接。

请使用“Active Directory 用户和计算机”工具或“服务器管理器”删除 %2 的 BDC 帐户。
.
Language=Taiwanese
從電腦 %2 使用帳戶 %4 至 Windows NT 或 Windows 2000 網域控制站 %1 的

工作階段設定失敗。%2 宣告為網域 %3 中的 BDC。

然而，%2 嘗試以信任網域中的 DC、

網域 %3 中的成員工作站或網域 %3 中的伺服器身分進行連線。

請使用「Active Directory 使用者及電腦」工具或「伺服器管理員」移除 %2 的 BDC 帳戶。
.

MessageId=5771
Severity=Success
Facility=System
SymbolicName=NELOG_RplUpgradeDBTo40
Language=English
The Remoteboot database was in NT 3.5 / NT 3.51 format and NT is
attempting to convert it to NT 4.0 format. The JETCONV converter
will write to the Application event log when it is finished.
.
Language=Polish
Baza danych zdalnego rozruchu była w formacie NT 3.5 / NT 3.51, a system NT\n
próbuje konwersji tej bazy na format NT 4.0. Konwerter JETCONV dokona\n
zapisu do dziennika zdarzeń Aplikacje po zakończeniu konwersji.
.
Language=Romanian
The Remoteboot database was in NT 3.5 / NT 3.51 format and NT is
attempting to convert it to NT 4.0 format. The JETCONV converter
will write to the Application event log when it is finished.
.
Language=Russian
The Remoteboot database was in NT 3.5 / NT 3.51 format and NT is
attempting to convert it to NT 4.0 format. The JETCONV converter
will write to the Application event log when it is finished.
.
Language=Spanish
The Remoteboot database was in NT 3.5 / NT 3.51 format and NT is
attempting to convert it to NT 4.0 format. The JETCONV converter
will write to the Application event log when it is finished.
.
Language=Turkish
The Remoteboot database was in NT 3.5 / NT 3.51 format and NT is
attempting to convert it to NT 4.0 format. The JETCONV converter
will write to the Application event log when it is finished.
.
Language=Chinese
远程启动数据库采用的是 NT 3.5 / NT 3.51 格式，NT 正在

尝试将其转换为 NT 4.0 格式。JETCONV 转换程序

将在完成时写入应用程序事件日志。
.
Language=Taiwanese
遠端啟動資料庫為 NT 3.5 / NT 3.51 格式，NT 正在

嘗試將它轉換為 NT 4.0 格式。JETCONV 轉換程式

會在完成時寫入應用程式事件記錄檔。
.

MessageId=5772
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonLanmanBdcsNotAllowed
Language=English
Global group SERVERS exists in domain %1 and has members.
This group defines Lan Manager BDCs in the domain.
Lan Manager BDCs are not permitted in NT domains.
.
Language=Polish
W domenie %1 istnieje grupa globalna SERWERY i ma elementy.\n
Grupa ta definiuje w domenie zapasowe kontrolery domeny sieci Lan Manager.\n
Zapasowe kontrolery domeny sieci Lan Manager nie są dozwolone w domenach NT.
.
Language=Romanian
Global group SERVERS exists in domain %1 and has members.
This group defines Lan Manager BDCs in the domain.
Lan Manager BDCs are not permitted in NT domains.
.
Language=Russian
Global group SERVERS exists in domain %1 and has members.
This group defines Lan Manager BDCs in the domain.
Lan Manager BDCs are not permitted in NT domains.
.
Language=Spanish
Global group SERVERS exists in domain %1 and has members.
This group defines Lan Manager BDCs in the domain.
Lan Manager BDCs are not permitted in NT domains.
.
Language=Turkish
Global group SERVERS exists in domain %1 and has members.
This group defines Lan Manager BDCs in the domain.
Lan Manager BDCs are not permitted in NT domains.
.
Language=Chinese
域 %1 中存在全局组 SERVERS，且该组包含成员。

此组定义了域中的 Lan Manager BDC。

NT 域中不允许使用 Lan Manager BDC。
.
Language=Taiwanese
網域 %1 中存在全域群組 SERVERS 而且有成員。

這個群組定義網域中的 Lan Manager BDC。

NT 網域中不允許使用 Lan Manager BDC。
.

MessageId=5773
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNoDynamicDns
Language=English
The following DNS server that is authoritative for the DNS domain controller
locator records of this domain controller does not support dynamic DNS updates:



DNS server IP address: %1

Returned Response Code (RCODE): %2

Returned Status Code: %3



USER ACTION


Configure the DNS server to allow dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Polish
Następujący serwer DNS autorytatywny dla rekordów lokalizatora kontrolera\n
domeny DNS tego kontrolera domeny nie obsługuje dynamicznych aktualizacji DNS:\n\n
%n%nAdres IP serwera DNS: %1\n
%nZwrócony kod odpowiedzi (RCODE): %2\n
%nZwrócony kod stanu: %3\n\n
%n%nAKCJA UŻYTKOWNIKA\n\n
%nSkonfiguruj serwer DNS, aby umożliwić dynamiczne aktualizacje DNS lub ręcznie dodaj\n
rekordy DNS z pliku '%SystemRoot%\\System32\\Config\\Netlogon.dns' do bazy danych DNS.
.
Language=Romanian
The following DNS server that is authoritative for the DNS domain controller
locator records of this domain controller does not support dynamic DNS updates:



DNS server IP address: %1

Returned Response Code (RCODE): %2

Returned Status Code: %3



USER ACTION


Configure the DNS server to allow dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Russian
The following DNS server that is authoritative for the DNS domain controller
locator records of this domain controller does not support dynamic DNS updates:



DNS server IP address: %1

Returned Response Code (RCODE): %2

Returned Status Code: %3



USER ACTION


Configure the DNS server to allow dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Spanish
The following DNS server that is authoritative for the DNS domain controller
locator records of this domain controller does not support dynamic DNS updates:



DNS server IP address: %1

Returned Response Code (RCODE): %2

Returned Status Code: %3



USER ACTION


Configure the DNS server to allow dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Turkish
The following DNS server that is authoritative for the DNS domain controller
locator records of this domain controller does not support dynamic DNS updates:



DNS server IP address: %1

Returned Response Code (RCODE): %2

Returned Status Code: %3



USER ACTION


Configure the DNS server to allow dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Chinese
负责此域控制器的 DNS 域控制器定位器记录的

以下权威 DNS 服务器不支持动态 DNS 更新：


%n%nDNS 服务器 IP 地址：%1

%n返回的响应代码 (RCODE)：%2

%n返回的状态代码：%3


%n%n用户操作


%n请配置 DNS 服务器以允许动态 DNS 更新，或者手动将

文件 '%SystemRoot%\System32\Config\Netlogon.dns' 中的 DNS 记录添加到 DNS 数据库。
.
Language=Taiwanese
負責此網域控制站的 DNS 網域控制站定位器記錄的

下列授權 DNS 伺服器不支援動態 DNS 更新：


%n%nDNS 伺服器 IP 位址：%1

%n傳回的回應碼 (RCODE)：%2

%n傳回的狀態碼：%3


%n%n使用者動作


%n設定 DNS 伺服器以允許動態 DNS 更新，或手動將

檔案 '%SystemRoot%\System32\Config\Netlogon.dns' 中的 DNS 記錄新增到 DNS 資料庫。
.

MessageId=5774
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDynamicDnsRegisterFailure
Language=English
The dynamic registration of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



For computers and users to locate this domain controller, this record must be
registered in DNS.



USER ACTION


Determine what might have caused this failure, resolve the problem, and initiate
registration of the DNS records by the domain controller. To determine what might
have caused this failure, run DCDiag.exe. To learn more about DCDiag.exe, see Help
and Support Center. To initiate registration of the DNS records by this domain
controller, run 'nltest.exe /dsregdns' from the command prompt on the domain controller
or restart Net Logon service. 
  Or, you can manually add this record to DNS, but it
is not recommended.



ADDITIONAL DATA

Error Value: %2
.
Language=Polish
Dynamiczna rejestracja rekordu DNS '%1' nie powiodła się na następującym serwerze DNS:\n\n
%n%nAdres IP serwera DNS: %3\n
%nZwrócony kod odpowiedzi (RCODE): %4\n
%nZwrócony kod stanu: %5\n\n
%n%nTen rekord musi być zarejestrowany w systemie DNS, aby komputery i użytkownicy\n
mogli lokalizować ten kontroler domeny.\n\n
%n%nAKCJA UŻYTKOWNIKA\n\n
%nOkreśl przyczynę tego błędu, rozwiąż problem i zainicjuj rejestrację rekordów DNS\n
przez kontroler domeny. Aby określić przyczynę tego błędu, uruchom program\n
DCDiag.exe. Można go znaleźć na dysku instalacyjnym CD systemu LiberNT Server\n
w pliku Support\\Tools\\support.cab. Aby dowiedzieć się więcej o programie\n
DCDiag.exe, zajrzyj do Centrum pomocy i obsługi technicznej. Aby zainicjować\n
rejestrację rekordów DNS przez ten kontroler domeny, uruchom polecenie\n
'nltest.exe /dsregdns' z wiersza polecenia na kontrolerze domeny lub uruchom ponownie\n
usługę Net Logon. Program Nltest.exe jest dostępny na dysku CD Microsoft LiberNT Server\n
Resource Kit. %n  Lub można ręcznie dodać ten rekord do systemu DNS, choć nie jest to\n
zalecane.\n\n
%n%nDANE DODATKOWE\n
%nWartość błędu: %2
.
Language=Romanian
The dynamic registration of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



For computers and users to locate this domain controller, this record must be
registered in DNS.



USER ACTION


Determine what might have caused this failure, resolve the problem, and initiate
registration of the DNS records by the domain controller. To determine what might
have caused this failure, run DCDiag.exe. To learn more about DCDiag.exe, see Help
and Support Center. To initiate registration of the DNS records by this domain
controller, run 'nltest.exe /dsregdns' from the command prompt on the domain controller
or restart Net Logon service. 
  Or, you can manually add this record to DNS, but it
is not recommended.



ADDITIONAL DATA

Error Value: %2
.
Language=Russian
The dynamic registration of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



For computers and users to locate this domain controller, this record must be
registered in DNS.



USER ACTION


Determine what might have caused this failure, resolve the problem, and initiate
registration of the DNS records by the domain controller. To determine what might
have caused this failure, run DCDiag.exe. To learn more about DCDiag.exe, see Help
and Support Center. To initiate registration of the DNS records by this domain
controller, run 'nltest.exe /dsregdns' from the command prompt on the domain controller
or restart Net Logon service. 
  Or, you can manually add this record to DNS, but it
is not recommended.



ADDITIONAL DATA

Error Value: %2
.
Language=Spanish
The dynamic registration of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



For computers and users to locate this domain controller, this record must be
registered in DNS.



USER ACTION


Determine what might have caused this failure, resolve the problem, and initiate
registration of the DNS records by the domain controller. To determine what might
have caused this failure, run DCDiag.exe. To learn more about DCDiag.exe, see Help
and Support Center. To initiate registration of the DNS records by this domain
controller, run 'nltest.exe /dsregdns' from the command prompt on the domain controller
or restart Net Logon service. 
  Or, you can manually add this record to DNS, but it
is not recommended.



ADDITIONAL DATA

Error Value: %2
.
Language=Turkish
The dynamic registration of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



For computers and users to locate this domain controller, this record must be
registered in DNS.



USER ACTION


Determine what might have caused this failure, resolve the problem, and initiate
registration of the DNS records by the domain controller. To determine what might
have caused this failure, run DCDiag.exe. To learn more about DCDiag.exe, see Help
and Support Center. To initiate registration of the DNS records by this domain
controller, run 'nltest.exe /dsregdns' from the command prompt on the domain controller
or restart Net Logon service. 
  Or, you can manually add this record to DNS, but it
is not recommended.



ADDITIONAL DATA

Error Value: %2
.
Language=Chinese
DNS 记录 '%1' 在以下 DNS 服务器上的动态注册失败：


%n%nDNS 服务器 IP 地址：%3

%n返回的响应代码 (RCODE)：%4

%n返回的状态代码：%5


%n%n为了使计算机和用户能够定位此域控制器，必须在 DNS 中

注册此记录。


%n%n用户操作


%n确定可能导致此失败的原因，解决问题，并由域控制器

启动 DNS 记录的注册。要确定可能导致此失败的原因，

请运行 DCDiag.exe。您可以在 LiberNT Server 安装 CD 的

Support\Tools\support.cab 中找到此程序。要详细了解

DCDiag.exe，请参阅帮助和支持中心。要由该域控制器启动 DNS 记录的注册，

请在域控制器上的命令提示符中运行 'nltest.exe /dsregdns'，

或者重启 Net Logon 服务。Nltest.exe 位于 LiberNT Server

Resource Kit CD 中。%n  您也可以手动将此记录添加到 DNS，但不建议这样做。


%n%n其他数据

%n错误值：%2
.
Language=Taiwanese
DNS 記錄 '%1' 在下列 DNS 伺服器上的動態註冊失敗：


%n%nDNS 伺服器 IP 位址：%3

%n傳回的回應碼 (RCODE)：%4

%n傳回的狀態碼：%5


%n%n為了讓電腦和使用者能找出此網域控制站，此記錄必須

在 DNS 中註冊。


%n%n使用者動作


%n判斷造成此失敗的原因、解決問題，並由網域控制站

起始 DNS 記錄的註冊。若要判斷造成此失敗的原因，

請執行 DCDiag.exe。您可以在 LiberNT Server 安裝光碟的

Support\Tools\support.cab 中找到此程式。若要深入了解

DCDiag.exe，請參閱說明及支援中心。若要由這個網域控制站起始 DNS 記錄的註冊，

請在網域控制站上的命令提示字元執行 'nltest.exe /dsregdns'，

或重新啟動 Net Logon 服務。Nltest.exe 位於 LiberNT Server

Resource Kit 光碟中。%n  或者，您也可以手動將此記錄新增到 DNS，但不建議這樣做。


%n%n其他資料

%n錯誤值：%2
.

MessageId=5775
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDynamicDnsDeregisterFailure
Language=English
The dynamic deletion of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



USER ACTION


To prevent remote computers from connecting unnecessarily to the domain controller,
delete the record manually or troubleshoot the failure to dynamically delete the
record. To learn more about debugging DNS, see Help and Support Center.



ADDITIONAL DATA

Error Value: %2
.
Language=Polish
Dynamiczne usuwanie rekordu DNS '%1' nie powiodło się na następującym serwerze DNS:\n\n
%n%nAdres IP serwera DNS: %3\n%nZwrócony kod odpowiedzi (RCODE): %4\n
%nZwrócony kod stanu: %5\n\n
%n%nAKCJA UŻYTKOWNIKA\n\n
%nAby uchronić się przed niepotrzebnym podłączaniem komputerów zdalnych do kontrolera domeny,\n
usuń rekord ręcznie lub rozwiąż problem, aby dynamicznie usunąć\n
rekord. Aby dowiedzieć się więcej o debugowaniu systemu DNS, zajrzyj do Centrum pomocy i obsługi technicznej.\n\n
%n%nDANE DODATKOWE\n
%nWartość błędu: %2
.
Language=Romanian
The dynamic deletion of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



USER ACTION


To prevent remote computers from connecting unnecessarily to the domain controller,
delete the record manually or troubleshoot the failure to dynamically delete the
record. To learn more about debugging DNS, see Help and Support Center.



ADDITIONAL DATA

Error Value: %2
.
Language=Russian
The dynamic deletion of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



USER ACTION


To prevent remote computers from connecting unnecessarily to the domain controller,
delete the record manually or troubleshoot the failure to dynamically delete the
record. To learn more about debugging DNS, see Help and Support Center.



ADDITIONAL DATA

Error Value: %2
.
Language=Spanish
The dynamic deletion of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



USER ACTION


To prevent remote computers from connecting unnecessarily to the domain controller,
delete the record manually or troubleshoot the failure to dynamically delete the
record. To learn more about debugging DNS, see Help and Support Center.



ADDITIONAL DATA

Error Value: %2
.
Language=Turkish
The dynamic deletion of the DNS record '%1' failed on the following DNS server:



DNS server IP address: %3

Returned Response Code (RCODE): %4

Returned Status Code: %5



USER ACTION


To prevent remote computers from connecting unnecessarily to the domain controller,
delete the record manually or troubleshoot the failure to dynamically delete the
record. To learn more about debugging DNS, see Help and Support Center.



ADDITIONAL DATA

Error Value: %2
.
Language=Chinese
DNS 记录 '%1' 在以下 DNS 服务器上的动态删除失败：


%n%nDNS 服务器 IP 地址：%3

%n返回的响应代码 (RCODE)：%4

%n返回的状态代码：%5


%n%n用户操作


%n为防止远程计算机不必要地连接到域控制器，

请手动删除该记录，或者排查动态删除该记录失败的原因。

要详细了解如何调试 DNS，请参阅帮助和支持中心。


%n%n其他数据

%n错误值：%2
.
Language=Taiwanese
DNS 記錄 '%1' 在下列 DNS 伺服器上的動態刪除失敗：


%n%nDNS 伺服器 IP 位址：%3

%n傳回的回應碼 (RCODE)：%4

%n傳回的狀態碼：%5


%n%n使用者動作


%n為避免遠端電腦進行不必要的連線至網域控制站，

請手動刪除記錄，或針對動態刪除記錄失敗進行疑難排解。

若要深入了解如何偵錯 DNS，請參閱說明及支援中心。


%n%n其他資料

%n錯誤值：%2
.

MessageId=5776
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedFileCreate
Language=English
Failed to create/open file %1 with the following error: 
%2
.
Language=Polish
Nie powiodło się utworzenie/otwarcie pliku %1 z następującym błędem: %n%2
.
Language=Romanian
Failed to create/open file %1 with the following error: 
%2
.
Language=Russian
Failed to create/open file %1 with the following error: 
%2
.
Language=Spanish
Failed to create/open file %1 with the following error: 
%2
.
Language=Turkish
Failed to create/open file %1 with the following error: 
%2
.
Language=Chinese
创建/打开文件 %1 失败，出现以下错误：%n%2
.
Language=Taiwanese
無法建立/開啟檔案 %1，發生下列錯誤：%n%2
.

MessageId=5777
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonGetSubnetToSite
Language=English
Netlogon got the following error while trying to get the subnet to site
mapping information from the DS: 
%1
.
Language=Polish
Netlogon: uzyskano następujący błąd przy próbie uzyskania informacji\n
o mapowaniu podsieci do lokacji z DS: %n%1
.
Language=Romanian
Netlogon got the following error while trying to get the subnet to site
mapping information from the DS: 
%1
.
Language=Russian
Netlogon got the following error while trying to get the subnet to site
mapping information from the DS: 
%1
.
Language=Spanish
Netlogon got the following error while trying to get the subnet to site
mapping information from the DS: 
%1
.
Language=Turkish
Netlogon got the following error while trying to get the subnet to site
mapping information from the DS: 
%1
.
Language=Chinese
Netlogon 在尝试从 DS 获取子网到站点的

映射信息时收到以下错误：%n%1
.
Language=Taiwanese
Netlogon 在嘗試從 DS 取得子網路到站台的

對應資訊時收到下列錯誤：%n%1
.

MessageId=5778
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNoSiteForClient
Language=English
'%1' tried to determine its site by looking up its IP address ('%2')
in the Configuration\Sites\Subnets container in the DS.  No subnet matched
the IP address.  Consider adding a subnet object for this IP address.
.
Language=Polish
'%1' próbował ustalić swoją witrynę, sprawdzając adres ('%2')\n
w kontenerze usługi katalogowej Konfiguracja\Lokacje\Podsieci. Nie odnaleziono\n
podsieci pasującej do adresu IP. Rozważ możliwość dodania obiektu podsieci dla tego adresu IP.
.
Language=Romanian
'%1' tried to determine its site by looking up its IP address ('%2')
in the Configuration\Sites\Subnets container in the DS.  No subnet matched
the IP address.  Consider adding a subnet object for this IP address.
.
Language=Russian
'%1' tried to determine its site by looking up its IP address ('%2')
in the Configuration\Sites\Subnets container in the DS.  No subnet matched
the IP address.  Consider adding a subnet object for this IP address.
.
Language=Spanish
'%1' tried to determine its site by looking up its IP address ('%2')
in the Configuration\Sites\Subnets container in the DS.  No subnet matched
the IP address.  Consider adding a subnet object for this IP address.
.
Language=Turkish
'%1' tried to determine its site by looking up its IP address ('%2')
in the Configuration\Sites\Subnets container in the DS.  No subnet matched
the IP address.  Consider adding a subnet object for this IP address.
.
Language=Chinese
'%1' 尝试通过在 DS 的 Configuration\Sites\Subnets 容器中查找其 IP 地址（'%2'）

来确定其站点。没有子网与该 IP 地址匹配。

请考虑为此 IP 地址添加一个子网对象。
.
Language=Taiwanese
'%1' 嘗試在 DS 的 Configuration\Sites\Subnets 容器中查閱其 IP 位址（'%2'），

以判斷其站台。沒有符合該 IP 位址的子網路。

請考慮為這個 IP 位址新增一個子網路物件。
.

MessageId=5779
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonBadSiteName
Language=English
The site name for this computer is '%1'.  That site name is not a valid
site name.  A site name must be a valid DNS label.
Rename the site to be a valid name.
.
Language=Polish
Nazwą lokacji dla tego komputera jest '%1'.  Ta nazwa lokacji jest nieprawidłową\n
nazwą. Nazwa lokacji musi być prawidłową etykietą DNS.\n
Zmień nazwę lokacji na prawidłową nazwę.
.
Language=Romanian
The site name for this computer is '%1'.  That site name is not a valid
site name.  A site name must be a valid DNS label.
Rename the site to be a valid name.
.
Language=Russian
The site name for this computer is '%1'.  That site name is not a valid
site name.  A site name must be a valid DNS label.
Rename the site to be a valid name.
.
Language=Spanish
The site name for this computer is '%1'.  That site name is not a valid
site name.  A site name must be a valid DNS label.
Rename the site to be a valid name.
.
Language=Turkish
The site name for this computer is '%1'.  That site name is not a valid
site name.  A site name must be a valid DNS label.
Rename the site to be a valid name.
.
Language=Chinese
此计算机的站点名称是 '%1'。该站点名称不是有效的

站点名称。站点名称必须是有效的 DNS 标签。

请将该站点重命名为有效名称。
.
Language=Taiwanese
這部電腦的站台名稱是 '%1'。該站台名稱不是有效的

站台名稱。站台名稱必須是有效的 DNS 標籤。

請將站台重新命名為有效名稱。
.

MessageId=5780
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonBadSubnetName
Language=English
The subnet object '%1' appears in the Configuration\Sites\Subnets
container in the DS.  The name is not syntactically valid.  The valid
syntax is xx.xx.xx.xx/yy where xx.xx.xx.xx is a valid IP subnet number
and yy is the number of bits in the subnet mask.

Correct the name of the subnet object.
.
Language=Polish
Obiekt podsieci '%1' występuje w kontenerze Configuration\\Sites\\Subnets\n
w DS. Nazwa nie jest syntaktycznie prawidłowa. Prawidłową\n
składnią jest xx.xx.xx.xx/yy gdzie xx.xx.xx.xx jest prawidłowym numerem podsieci IP\n
a yy jest liczbą bitów w masce podsieci.\n\n
Popraw nazwę obiektu podsieci.
.
Language=Romanian
The subnet object '%1' appears in the Configuration\Sites\Subnets
container in the DS.  The name is not syntactically valid.  The valid
syntax is xx.xx.xx.xx/yy where xx.xx.xx.xx is a valid IP subnet number
and yy is the number of bits in the subnet mask.

Correct the name of the subnet object.
.
Language=Russian
The subnet object '%1' appears in the Configuration\Sites\Subnets
container in the DS.  The name is not syntactically valid.  The valid
syntax is xx.xx.xx.xx/yy where xx.xx.xx.xx is a valid IP subnet number
and yy is the number of bits in the subnet mask.

Correct the name of the subnet object.
.
Language=Spanish
The subnet object '%1' appears in the Configuration\Sites\Subnets
container in the DS.  The name is not syntactically valid.  The valid
syntax is xx.xx.xx.xx/yy where xx.xx.xx.xx is a valid IP subnet number
and yy is the number of bits in the subnet mask.

Correct the name of the subnet object.
.
Language=Turkish
The subnet object '%1' appears in the Configuration\Sites\Subnets
container in the DS.  The name is not syntactically valid.  The valid
syntax is xx.xx.xx.xx/yy where xx.xx.xx.xx is a valid IP subnet number
and yy is the number of bits in the subnet mask.

Correct the name of the subnet object.
.
Language=Chinese
子网对象 '%1' 出现在 DS 中的 Configuration\\Sites\\Subnets

容器中。该名称在语法上无效。有效

语法为 xx.xx.xx.xx/yy，其中 xx.xx.xx.xx 是有效的 IP 子网号，

而 yy 是子网掩码中的位数。


请更正该子网对象的名称。
.
Language=Taiwanese
子網路物件 '%1' 出現在 DS 的 Configuration\\Sites\\Subnets

容器中。該名稱的語法無效。有效

語法為 xx.xx.xx.xx/yy，其中 xx.xx.xx.xx 是有效的 IP 子網路號碼，

而 yy 是子網路遮罩中的位元數。


請更正子網路物件的名稱。
.

MessageId=5781
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDynamicDnsServerFailure
Language=English
Dynamic registration or deletion of one or more DNS records associated with DNS
domain '%1' failed.  These records are used by other computers to locate this
server as a domain controller (if the specified domain is an Active Directory
domain) or as an LDAP server (if the specified domain is an application partition).



Possible causes of failure include:


- TCP/IP properties of the network connections of this computer contain wrong IP address(es) of the preferred and alternate DNS servers

- Specified preferred and alternate DNS servers are not running

- DNS server(s) primary for the records to be registered is not running

- Preferred or alternate DNS servers are configured with wrong root hints

- Parent DNS zone contains incorrect delegation to the child zone authoritative for the DNS records that failed registration



USER ACTION


Fix possible misconfiguration(s) specified above and initiate registration or deletion of
the DNS records by running 'nltest.exe /dsregdns' from the command prompt on the domain
controller or by restarting Net Logon service on the domain controller.
.
Language=Polish
Nie można dynamicznie zarejestrować lub usunąć co najmniej jednego rekordu DNS\n
skojarzonego z domeną DNS '%1'. Te rekordy są używane przez inne komputery do lokalizowania tego\n
serwera jako kontrolera domeny (jeżeli określona domena jest domeną usługi Active Directory)\n
 lub jako serwer LDAP (jeżeli określona domena jest partycją aplikacji).\n\n
%n%nMożliwe przyczyny błędu to:\n\n
%n- Właściwości TCP/IP połączeń sieciowych tego komputera zawierają złe adresy IP preferowanych i alternatywnych serwerów DNS\n
%n- Określone preferowane i alternatywne serwery DNS nie działają\n
%n- Serwery DNS podstawowe dla rejestrowania rekordów nie działają\n
%n- Preferowane lub alternatywne serwery DNS są skonfigurowane ze złymi wskazówkami dotyczącymi serwerów głównych\n
%n- Nadrzędna strefa DNS zawiera niepoprawne delegacje dla strefy podrzędnej, autorytatywnej dla rekordów DNS, których rejestracja nie powiodła się\n\n
%n%nAKCJA UŻYTKOWNIKA\n\n
%nPopraw możliwe błędy konfiguracji określone powyżej i zainicjuj rejestrację lub usuwanie\n
rekordów DNS, uruchamiając polecenie 'nltest.exe /dsregdns' z wiersza polecenia lub uruchamiając ponownie\n
usługę Net Logon. Program Nltest.exe jest dostępny na dysku CD LiberNT Server Resource Kit.
.
Language=Romanian
Dynamic registration or deletion of one or more DNS records associated with DNS
domain '%1' failed.  These records are used by other computers to locate this
server as a domain controller (if the specified domain is an Active Directory
domain) or as an LDAP server (if the specified domain is an application partition).



Possible causes of failure include:


- TCP/IP properties of the network connections of this computer contain wrong IP address(es) of the preferred and alternate DNS servers

- Specified preferred and alternate DNS servers are not running

- DNS server(s) primary for the records to be registered is not running

- Preferred or alternate DNS servers are configured with wrong root hints

- Parent DNS zone contains incorrect delegation to the child zone authoritative for the DNS records that failed registration



USER ACTION


Fix possible misconfiguration(s) specified above and initiate registration or deletion of
the DNS records by running 'nltest.exe /dsregdns' from the command prompt on the domain
controller or by restarting Net Logon service on the domain controller.
.
Language=Russian
Dynamic registration or deletion of one or more DNS records associated with DNS
domain '%1' failed.  These records are used by other computers to locate this
server as a domain controller (if the specified domain is an Active Directory
domain) or as an LDAP server (if the specified domain is an application partition).



Possible causes of failure include:


- TCP/IP properties of the network connections of this computer contain wrong IP address(es) of the preferred and alternate DNS servers

- Specified preferred and alternate DNS servers are not running

- DNS server(s) primary for the records to be registered is not running

- Preferred or alternate DNS servers are configured with wrong root hints

- Parent DNS zone contains incorrect delegation to the child zone authoritative for the DNS records that failed registration



USER ACTION


Fix possible misconfiguration(s) specified above and initiate registration or deletion of
the DNS records by running 'nltest.exe /dsregdns' from the command prompt on the domain
controller or by restarting Net Logon service on the domain controller.
.
Language=Spanish
Dynamic registration or deletion of one or more DNS records associated with DNS
domain '%1' failed.  These records are used by other computers to locate this
server as a domain controller (if the specified domain is an Active Directory
domain) or as an LDAP server (if the specified domain is an application partition).



Possible causes of failure include:


- TCP/IP properties of the network connections of this computer contain wrong IP address(es) of the preferred and alternate DNS servers

- Specified preferred and alternate DNS servers are not running

- DNS server(s) primary for the records to be registered is not running

- Preferred or alternate DNS servers are configured with wrong root hints

- Parent DNS zone contains incorrect delegation to the child zone authoritative for the DNS records that failed registration



USER ACTION


Fix possible misconfiguration(s) specified above and initiate registration or deletion of
the DNS records by running 'nltest.exe /dsregdns' from the command prompt on the domain
controller or by restarting Net Logon service on the domain controller.
.
Language=Turkish
Dynamic registration or deletion of one or more DNS records associated with DNS
domain '%1' failed.  These records are used by other computers to locate this
server as a domain controller (if the specified domain is an Active Directory
domain) or as an LDAP server (if the specified domain is an application partition).



Possible causes of failure include:


- TCP/IP properties of the network connections of this computer contain wrong IP address(es) of the preferred and alternate DNS servers

- Specified preferred and alternate DNS servers are not running

- DNS server(s) primary for the records to be registered is not running

- Preferred or alternate DNS servers are configured with wrong root hints

- Parent DNS zone contains incorrect delegation to the child zone authoritative for the DNS records that failed registration



USER ACTION


Fix possible misconfiguration(s) specified above and initiate registration or deletion of
the DNS records by running 'nltest.exe /dsregdns' from the command prompt on the domain
controller or by restarting Net Logon service on the domain controller.
.
Language=Chinese
与 DNS 域 '%1' 关联的一个或多个 DNS 记录的动态注册或

删除失败。其他计算机使用这些记录将此服务器定位为

域控制器（如果指定的域是 Active Directory 域）或

LDAP 服务器（如果指定的域是应用程序分区）。


%n%n失败的可能原因包括：


%n- 此计算机的网络连接的 TCP/IP 属性包含错误的首选和备用 DNS 服务器 IP 地址

%n- 指定的首选和备用 DNS 服务器未运行

%n- 要注册的记录的主 DNS 服务器未运行

%n- 首选或备用 DNS 服务器配置了错误的根提示

%n- 父 DNS 区域包含指向对注册失败的 DNS 记录拥有授权的子区域的错误委派


%n%n用户操作


%n修复上面指定的可能错误配置，并通过从命令提示符运行 'nltest.exe /dsregdns' 或

重新启动 Net Logon 服务来启动 DNS 记录的注册或删除。

LiberNT Server Resource Kit CD 中提供了 Nltest.exe。
.
Language=Taiwanese
與 DNS 網域 '%1' 關聯之一或多個 DNS 記錄的動態註冊或

刪除失敗。其他電腦使用這些記錄來將此伺服器定位為

網域控制站（如果指定的網域是 Active Directory 網域）或

LDAP 伺服器（如果指定的網域是應用程式磁碟分割）。


%n%n失敗的可能原因包括：


%n- 這部電腦的網路連線 TCP/IP 內容包含錯誤的慣用和替代 DNS 伺服器 IP 位址

%n- 指定的慣用和替代 DNS 伺服器未執行

%n- 要註冊之記錄的主要 DNS 伺服器未執行

%n- 慣用或替代 DNS 伺服器設定了錯誤的根提示

%n- 上層 DNS 區域包含指向對註冊失敗之 DNS 記錄具有授權的子區域的不正確委派


%n%n使用者動作


%n修正上面指定的可能錯誤設定，然後從命令提示字元執行 'nltest.exe /dsregdns' 或

重新啟動 Net Logon 服務，以起始 DNS 記錄的註冊或刪除。

LiberNT Server Resource Kit CD 中提供 Nltest.exe。
.

MessageId=5782
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDynamicDnsFailure
Language=English
Dynamic registration or deregistration of one or more DNS records failed with the following error: 
%1
.
Language=Polish
Nie można dynamiczne zarejestrować lub wyrejestrować co najmniej jednego rekordu DNS z powodu następującego błędu: %n%1
.
Language=Romanian
Dynamic registration or deregistration of one or more DNS records failed with the following error: 
%1
.
Language=Russian
Dynamic registration or deregistration of one or more DNS records failed with the following error: 
%1
.
Language=Spanish
Dynamic registration or deregistration of one or more DNS records failed with the following error: 
%1
.
Language=Turkish
Dynamic registration or deregistration of one or more DNS records failed with the following error: 
%1
.
Language=Chinese
动态注册或注销一个或多个 DNS 记录失败，出现以下错误：%n%1
.
Language=Taiwanese
動態註冊或取消註冊一或多個 DNS 記錄失敗，發生下列錯誤：%n%1
.

MessageId=5783
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonRpcCallCancelled
Language=English
The session setup to the Windows Domain Controller %1 for the domain %2
is not responsive.  The current RPC call from Netlogon on \\%3 to %1 has been cancelled.
.
Language=Polish
Ustawienie sesji kontrolera %1 domeny Windows NT lub Windows 2000 dla domeny %2\n
nie reaguje. Bieżące wywołanie RPC z usługi Netlogon na \\%3 do %1 zostało anulowane.
.
Language=Romanian
The session setup to the Windows Domain Controller %1 for the domain %2
is not responsive.  The current RPC call from Netlogon on \\%3 to %1 has been cancelled.
.
Language=Russian
The session setup to the Windows Domain Controller %1 for the domain %2
is not responsive.  The current RPC call from Netlogon on \\%3 to %1 has been cancelled.
.
Language=Spanish
The session setup to the Windows Domain Controller %1 for the domain %2
is not responsive.  The current RPC call from Netlogon on \\%3 to %1 has been cancelled.
.
Language=Turkish
The session setup to the Windows Domain Controller %1 for the domain %2
is not responsive.  The current RPC call from Netlogon on \\%3 to %1 has been cancelled.
.
Language=Chinese
对域 %2 的 Windows NT 或 Windows 2000 域控制器 %1 的会话设置

没有响应。已取消从 \\%3 上的 Netlogon 发往 %1 的当前 RPC 调用。
.
Language=Taiwanese
對網域 %2 的 Windows NT 或 Windows 2000 網域控制站 %1 所進行的工作階段設定

沒有回應。已取消從 \\%3 上 Netlogon 對 %1 進行的目前 RPC 呼叫。
.

MessageId=5784
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDcSiteCovered
Language=English
Site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Polish
Lokacja '%2' nie ma żadnego kontrolera domeny dla domeny '%3'.\n
Kontroler domeny w lokacji '%1' został automatycznie\n
wybrany do obsługi lokacji '%2' dla domeny '%3' na podstawie\n
skonfigurowanych kosztów replikacji Serwera katalogów.
.
Language=Romanian
Site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Russian
Site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Spanish
Site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Turkish
Site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Chinese
站点 '%2' 没有任何域 '%3' 的域控制器。

根据已配置的目录服务器复制成本，已自动选择

站点 '%1' 中的域控制器来覆盖域 '%3' 的

站点 '%2'。
.
Language=Taiwanese
站台 '%2' 沒有網域 '%3' 的任何網域控制站。

根據已設定的目錄伺服器複寫成本，已自動選取

站台 '%1' 中的網域控制站來涵蓋網域 '%3' 的

站台 '%2'。
.

MessageId=5785
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDcSiteNotCovered
Language=English
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
.
Language=Polish
Ten kontroler domeny już nie uwzględnia automatycznie lokacji '%1' dla domeny '%2'.
.
Language=Romanian
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
.
Language=Russian
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
.
Language=Spanish
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
.
Language=Turkish
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
.
Language=Chinese
此域控制器不再自动覆盖域 '%2' 的站点 '%1'。
.
Language=Taiwanese
此網域控制站不再自動涵蓋網域 '%2' 的站台 '%1'。
.

MessageId=5786
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonGcSiteCovered
Language=English
Site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Polish
Lokacja '%2' nie ma żadnego serwera wykazu globalnego dla lasu '%3'.\n
Serwery wykazu globalnego w lokacji '%1' zostały automatycznie\n
wybrane do obsługi lokacji '%2' dla lasu '%3' na podstawie skonfigurowanych\n
kosztów replikacji Serwera katalogów.
.
Language=Romanian
Site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Russian
Site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Spanish
Site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Turkish
Site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Chinese
站点 '%2' 没有任何林 '%3' 的全局编录服务器。

根据已配置的目录服务器复制成本，已自动选择

站点 '%1' 中的全局编录服务器来覆盖林 '%3' 的

站点 '%2'。
.
Language=Taiwanese
站台 '%2' 沒有樹系 '%3' 的任何全域編錄伺服器。

根據已設定的目錄伺服器複寫成本，已自動選取

站台 '%1' 中的全域編錄伺服器來涵蓋樹系 '%3' 的

站台 '%2'。
.

MessageId=5787
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonGcSiteNotCovered
Language=English
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
.
Language=Polish
Ten serwer wykazu globalnego już nie uwzględnia automatycznie lokacji '%1' dla lasu '%2'.
.
Language=Romanian
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
.
Language=Russian
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
.
Language=Spanish
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
.
Language=Turkish
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
.
Language=Chinese
此全局编录服务器不再自动覆盖林 '%2' 的站点 '%1'。
.
Language=Taiwanese
此全域編錄伺服器不再為樹系 '%2' 自動涵蓋站台 '%1'。
.

MessageId=5788
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedSpnUpdate
Language=English
Attempt to update HOST Service Principal Names (SPNs) of the computer
object in Active Directory failed. The updated values were '%1' and '%2'.
The following error occurred: 
%3
.
Language=Polish
Próba aktualizacji nazw głównych usługi (SPN) HOST obiektu\n
komputera w usłudze Active Directory nie udała się. Zaktualizowanymi wartościami były '%1' i '%2'.\n
Wystąpił następujący błąd: %n%3
.
Language=Romanian
Attempt to update HOST Service Principal Names (SPNs) of the computer
object in Active Directory failed. The updated values were '%1' and '%2'.
The following error occurred: 
%3
.
Language=Russian
Attempt to update HOST Service Principal Names (SPNs) of the computer
object in Active Directory failed. The updated values were '%1' and '%2'.
The following error occurred: 
%3
.
Language=Spanish
Attempt to update HOST Service Principal Names (SPNs) of the computer
object in Active Directory failed. The updated values were '%1' and '%2'.
The following error occurred: 
%3
.
Language=Turkish
Attempt to update HOST Service Principal Names (SPNs) of the computer
object in Active Directory failed. The updated values were '%1' and '%2'.
The following error occurred: 
%3
.
Language=Chinese
尝试更新 Active Directory 中计算机对象的 HOST 服务主体名称（SPN）失败。

更新后的值为 '%1' 和 '%2'。

发生以下错误：%n%3
.
Language=Taiwanese
嘗試更新 Active Directory 中電腦物件的 HOST 服務主要名稱（SPN）失敗。

更新的值為 '%1' 和 '%2'。

發生下列錯誤：%n%3
.

MessageId=5789
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonFailedDnsHostNameUpdate
Language=English
Attempt to update DNS Host Name of the computer object
in Active Directory failed. The updated value was '%1'.
The following error occurred: 
%2
.
Language=Polish
Próba aktualizacji nazwy hosta DNS obiektu komputera\n
w usłudze Active Directory nie udała się. Zaktualizowaną wartością było '%1'.\n
Wystąpił następujący błąd: %n%2
.
Language=Romanian
Attempt to update DNS Host Name of the computer object
in Active Directory failed. The updated value was '%1'.
The following error occurred: 
%2
.
Language=Russian
Attempt to update DNS Host Name of the computer object
in Active Directory failed. The updated value was '%1'.
The following error occurred: 
%2
.
Language=Spanish
Attempt to update DNS Host Name of the computer object
in Active Directory failed. The updated value was '%1'.
The following error occurred: 
%2
.
Language=Turkish
Attempt to update DNS Host Name of the computer object
in Active Directory failed. The updated value was '%1'.
The following error occurred: 
%2
.
Language=Chinese
尝试更新 Active Directory 中计算机对象的 DNS 主机名失败。

更新后的值为 '%1'。

发生以下错误：%n%2
.
Language=Taiwanese
嘗試更新 Active Directory 中電腦物件的 DNS 主機名稱失敗。

更新的值為 '%1'。

發生下列錯誤：%n%2
.

MessageId=5790
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonAuthNoUplevelDomainController
Language=English
No suitable Domain Controller is available for domain %1.
An NT4 or older domain controller is available but it cannot
be used for authentication purposes in the Windows 2000 or newer
domain that this computer is a member of.
The following error occurred:
%2
.
Language=Polish
Brak odpowiedniego kontrolera domeny dostępnego dla domeny %1.\n
Dostępny jest kontroler domeny systemu NT4 lub starszego\n
ale nie można użyć go do celów uwierzytelniania w domenie systemu\n
Windows 2000 lub nowszego, której członkiem jest ten komputer.\n
Wystąpił następujący błąd:%n%2
.
Language=Romanian
No suitable Domain Controller is available for domain %1.
An NT4 or older domain controller is available but it cannot
be used for authentication purposes in the Windows 2000 or newer
domain that this computer is a member of.
The following error occurred:
%2
.
Language=Russian
No suitable Domain Controller is available for domain %1.
An NT4 or older domain controller is available but it cannot
be used for authentication purposes in the Windows 2000 or newer
domain that this computer is a member of.
The following error occurred:
%2
.
Language=Spanish
No suitable Domain Controller is available for domain %1.
An NT4 or older domain controller is available but it cannot
be used for authentication purposes in the Windows 2000 or newer
domain that this computer is a member of.
The following error occurred:
%2
.
Language=Turkish
No suitable Domain Controller is available for domain %1.
An NT4 or older domain controller is available but it cannot
be used for authentication purposes in the Windows 2000 or newer
domain that this computer is a member of.
The following error occurred:
%2
.
Language=Chinese
域 %1 没有可用的合适域控制器。

虽然有可用的 NT4 或更早版本的域控制器，但它不能用于此计算机所属的

Windows 2000 或更高版本域中的身份验证。

发生以下错误：%n%2
.
Language=Taiwanese
網域 %1 沒有可用的適當網域控制站。

雖然有可用的 NT4 或更舊版本的網域控制站，但無法用於此電腦所屬

Windows 2000 或更新版本網域中的驗證用途。

發生下列錯誤：%n%2
.

MessageId=5791
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonAuthDomainDowngraded
Language=English
The domain of this computer, %1 has been downgraded from Windows 2000
or newer to Windows NT4 or older. The computer cannot function properly
in this case for authentication purposes. This computer needs to rejoin
the domain.
The following error occurred:
%2
.
Language=Polish
Domena tego komputera, %1, została obniżona z systemu Windows 2000\n
lub nowszego do systemu Windows NT4 lub starszego. W tym przypadku komputer\n
nie może działać właściwie w celach uwierzytelniania. Wymagane jest ponowne\n
przyłączenie tego komputera do domeny.\n
Wystąpił następujący błąd:%n%2
.
Language=Romanian
The domain of this computer, %1 has been downgraded from Windows 2000
or newer to Windows NT4 or older. The computer cannot function properly
in this case for authentication purposes. This computer needs to rejoin
the domain.
The following error occurred:
%2
.
Language=Russian
The domain of this computer, %1 has been downgraded from Windows 2000
or newer to Windows NT4 or older. The computer cannot function properly
in this case for authentication purposes. This computer needs to rejoin
the domain.
The following error occurred:
%2
.
Language=Spanish
The domain of this computer, %1 has been downgraded from Windows 2000
or newer to Windows NT4 or older. The computer cannot function properly
in this case for authentication purposes. This computer needs to rejoin
the domain.
The following error occurred:
%2
.
Language=Turkish
The domain of this computer, %1 has been downgraded from Windows 2000
or newer to Windows NT4 or older. The computer cannot function properly
in this case for authentication purposes. This computer needs to rejoin
the domain.
The following error occurred:
%2
.
Language=Chinese
此计算机所在的域 %1 已从 Windows 2000 或更高版本降级为 Windows NT4 或更早版本。

在此情况下，此计算机无法正常进行身份验证。

此计算机需要重新加入该域。

发生以下错误：%n%2
.
Language=Taiwanese
此電腦的網域 %1 已從 Windows 2000 或更新版本降級為 Windows NT4 或更舊版本。

在此情況下，此電腦無法正常執行驗證。

此電腦必須重新加入網域。

發生下列錯誤：%n%2
.

MessageId=5792
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNdncSiteCovered
Language=English
Site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically selected to
cover site '%2' for non-domain NC '%3' based on configured
Directory Server replication costs.
.
Language=Polish
Lokacja '%2' nie ma żadnych serwerów LDAP dla NC niedomeny '%3'.\n
Serwery LDAP w lokacji '%1' zostały automatycznie wybrane do\n
obejmowania lokacji '%2' dla NC niedomeny '%3' w oparciu\n
o koszty replikacji skonfigurowanego serwera katalogu.
.
Language=Romanian
Site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically selected to
cover site '%2' for non-domain NC '%3' based on configured
Directory Server replication costs.
.
Language=Russian
Site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically selected to
cover site '%2' for non-domain NC '%3' based on configured
Directory Server replication costs.
.
Language=Spanish
Site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically selected to
cover site '%2' for non-domain NC '%3' based on configured
Directory Server replication costs.
.
Language=Turkish
Site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically selected to
cover site '%2' for non-domain NC '%3' based on configured
Directory Server replication costs.
.
Language=Chinese
站点 '%2' 没有任何用于非域 NC '%3' 的 LDAP 服务器。

已根据配置的目录服务器复制开销，自动选择站点 '%1' 中的

LDAP 服务器来覆盖站点 '%2' 的非域 NC '%3'。
.
Language=Taiwanese
站台 '%2' 沒有任何非網域 NC '%3' 的 LDAP 伺服器。

已根據設定的目錄伺服器複寫成本，自動選取站台 '%1' 中的

LDAP 伺服器，為非網域 NC '%3' 涵蓋站台 '%2'。
.

MessageId=5793
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNdncSiteNotCovered
Language=English
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
.
Language=Polish
Ten serwer LDAP nie obejmuje już automatycznie lokacji '%1' dla NC '%2' nie należącego do domeny.
.
Language=Romanian
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
.
Language=Russian
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
.
Language=Spanish
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
.
Language=Turkish
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
.
Language=Chinese
此 LDAP 服务器不再自动覆盖站点 '%1' 的非域 NC '%2'。
.
Language=Taiwanese
此 LDAP 伺服器不再為非網域 NC '%2' 自動涵蓋站台 '%1'。
.

MessageId=5794
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDcOldSiteCovered
Language=English
Site '%2' is no longer manually configured in the registry as
covered by this Domain Controller for domain '%3'. As a result,
site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Polish
Lokacja '%2' nie jest już ręcznie skonfigurowana w rejestrze jako\n
obejmowana tym kontrolerem domeny dla domeny '%3'. W rezultacie,\n
lokacja '%2' nie ma żadnych kontrolerów domeny dla domeny '%3'.\n
Kontrolery domeny w lokacji '%1' zostały automatycznie\n
wybrane do obejmowania lokacji '%2' dla domeny '%3' w oparciu\n
o koszty replikacji skonfigurowanego serwera katalogu.
.
Language=Romanian
Site '%2' is no longer manually configured in the registry as
covered by this Domain Controller for domain '%3'. As a result,
site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Russian
Site '%2' is no longer manually configured in the registry as
covered by this Domain Controller for domain '%3'. As a result,
site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Spanish
Site '%2' is no longer manually configured in the registry as
covered by this Domain Controller for domain '%3'. As a result,
site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Turkish
Site '%2' is no longer manually configured in the registry as
covered by this Domain Controller for domain '%3'. As a result,
site '%2' does not have any Domain Controllers for domain '%3'.
Domain Controllers in site '%1' have been automatically
selected to cover site '%2' for domain '%3' based on configured
Directory Server replication costs.
.
Language=Chinese
注册表中已不再将站点 '%2' 手动配置为由域 '%3' 的此域控制器覆盖。

因此，站点 '%2' 没有域 '%3' 的任何域控制器。

已根据配置的目录服务器复制开销，自动选择站点 '%1' 中的域控制器

来覆盖域 '%3' 的站点 '%2'。
.
Language=Taiwanese
登錄中已不再將站台 '%2' 手動設定為由網域 '%3' 的此網域控制站涵蓋。

因此，站台 '%2' 沒有網域 '%3' 的任何網域控制站。

已根據設定的目錄伺服器複寫成本，自動選取站台 '%1' 中的網域控制站，

為網域 '%3' 涵蓋站台 '%2'。
.

MessageId=5795
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDcSiteNotCoveredAuto
Language=English
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
However, site '%1' is still (manually) covered by this Domain Controller for
domain '%2' since this site has been manually configured in the registry.
.
Language=Polish
Ten kontroler domeny nie obejmuje już automatycznie lokacji '%1' dla domeny '%2'.\n
Lokacja '%1' jest jednak nadal (ręcznie) objęta tym kontrolerem domeny dla\n
domeny '%2' ponieważ tę lokację skonfigurowano ręcznie w rejestrze.
.
Language=Romanian
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
However, site '%1' is still (manually) covered by this Domain Controller for
domain '%2' since this site has been manually configured in the registry.
.
Language=Russian
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
However, site '%1' is still (manually) covered by this Domain Controller for
domain '%2' since this site has been manually configured in the registry.
.
Language=Spanish
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
However, site '%1' is still (manually) covered by this Domain Controller for
domain '%2' since this site has been manually configured in the registry.
.
Language=Turkish
This Domain Controller no longer automatically covers site '%1' for domain '%2'.
However, site '%1' is still (manually) covered by this Domain Controller for
domain '%2' since this site has been manually configured in the registry.
.
Language=Chinese
此域控制器不再自动覆盖域 '%2' 的站点 '%1'。

但是，由于站点 '%1' 已在注册表中手动配置，因此该站点仍由域 '%2' 的

此域控制器（手动）覆盖。
.
Language=Taiwanese
此網域控制站不再為網域 '%2' 自動涵蓋站台 '%1'。

不過，由於已在登錄中手動設定此站台，因此網域 '%2' 的此網域控制站

仍會（手動）涵蓋站台 '%1'。
.

MessageId=5796
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonGcOldSiteCovered
Language=English
Site '%2' is no longer manually configured in the registry as
covered by this Global Catalog server for forest '%3'. As a result,
site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Polish
Lokacja '%2' nie jest już ręcznie skonfigurowana w rejestrze jako\n
obejmowana tym serwerem Wykazu globalnego dla lasu '%3'. W rezultacie,\n
lokacja '%2' nie ma żadnych serwerów Wykazu globalnego dla lasu '%3'.\n
Serwery Wykazu globalnego w lokacji '%1' zostały automatycznie\n
wybrane do obejmowania lokacji '%2' dla lasu '%3' w oparciu\n
o koszty replikacji skonfigurowanego serwera katalogu.
.
Language=Romanian
Site '%2' is no longer manually configured in the registry as
covered by this Global Catalog server for forest '%3'. As a result,
site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Russian
Site '%2' is no longer manually configured in the registry as
covered by this Global Catalog server for forest '%3'. As a result,
site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Spanish
Site '%2' is no longer manually configured in the registry as
covered by this Global Catalog server for forest '%3'. As a result,
site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Turkish
Site '%2' is no longer manually configured in the registry as
covered by this Global Catalog server for forest '%3'. As a result,
site '%2' does not have any Global Catalog servers for forest '%3'.
Global Catalog servers in site '%1' have been automatically
selected to cover site '%2' for forest '%3' based on configured
Directory Server replication costs.
.
Language=Chinese
注册表中已不再将站点 '%2' 手动配置为由林 '%3' 的此全局编录服务器覆盖。

因此，站点 '%2' 没有林 '%3' 的任何全局编录服务器。

已根据配置的目录服务器复制开销，自动选择站点 '%1' 中的全局编录服务器

来覆盖林 '%3' 的站点 '%2'。
.
Language=Taiwanese
登錄中已不再將站台 '%2' 手動設定為由樹系 '%3' 的此全域編錄伺服器涵蓋。

因此，站台 '%2' 沒有樹系 '%3' 的任何全域編錄伺服器。

已根據設定的目錄伺服器複寫成本，自動選取站台 '%1' 中的全域編錄伺服器，

為樹系 '%3' 涵蓋站台 '%2'。
.

MessageId=5797
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonGcSiteNotCoveredAuto
Language=English
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
However, site '%1' is still (manually) covered by this Global catalog for
forest '%2' since this site has been manually configured in the registry.
.
Language=Polish
Ten serwer Wykazu globalnego nie obejmuje już automatycznie lokacji '%1' dla lasu '%2'.\n
Lokacja '%1' jest jednak nadal (ręcznie) objęta tym Wykazem globalnym dla\n
lasu '%2' ponieważ tę lokację skonfigurowano ręcznie w rejestrze.
.
Language=Romanian
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
However, site '%1' is still (manually) covered by this Global catalog for
forest '%2' since this site has been manually configured in the registry.
.
Language=Russian
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
However, site '%1' is still (manually) covered by this Global catalog for
forest '%2' since this site has been manually configured in the registry.
.
Language=Spanish
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
However, site '%1' is still (manually) covered by this Global catalog for
forest '%2' since this site has been manually configured in the registry.
.
Language=Turkish
This Global Catalog server no longer automatically covers site '%1' for forest '%2'.
However, site '%1' is still (manually) covered by this Global catalog for
forest '%2' since this site has been manually configured in the registry.
.
Language=Chinese
此全局编录服务器不再自动覆盖林 '%2' 的站点 '%1'。

但是，由于已在注册表中手动配置此站点，因此林 '%2' 的此全局编录仍（手动）覆盖站点 '%1'。
.
Language=Taiwanese
此全域編錄伺服器不再自動涵蓋樹系 '%2' 的站台 '%1'。

不過，由於此站台已於登錄中手動設定，樹系 '%2' 的此全域編錄仍（手動）涵蓋站台 '%1'。
.

MessageId=5798
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNdncOldSiteCovered
Language=English
Site '%2' is no longer manually configured in the registry as
covered by this LDAP server for non-domain NC '%3'. As a result,
site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically
selected to cover site '%2' for non-domain NC '%3' based on
configured Directory Server replication costs.
.
Language=Polish
Lokacja '%2' nie jest już ręcznie skonfigurowana w rejestrze jako\n
obejmowana tym serwerem LDAP dla NC niedomeny '%3'. W rezultacie,\n
lokacja '%2' nie ma żadnych serwerów LDAP domeny dla NC niedomeny '%3'.\n
Serwery LDAP w lokacji '%1' zostały automatycznie\n
wybrane do obejmowania lokacji '%2' dla NC niedomeny '%3' w oparciu\n
o koszty replikacji skonfigurowanego serwera katalogu.
.
Language=Romanian
Site '%2' is no longer manually configured in the registry as
covered by this LDAP server for non-domain NC '%3'. As a result,
site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically
selected to cover site '%2' for non-domain NC '%3' based on
configured Directory Server replication costs.
.
Language=Russian
Site '%2' is no longer manually configured in the registry as
covered by this LDAP server for non-domain NC '%3'. As a result,
site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically
selected to cover site '%2' for non-domain NC '%3' based on
configured Directory Server replication costs.
.
Language=Spanish
Site '%2' is no longer manually configured in the registry as
covered by this LDAP server for non-domain NC '%3'. As a result,
site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically
selected to cover site '%2' for non-domain NC '%3' based on
configured Directory Server replication costs.
.
Language=Turkish
Site '%2' is no longer manually configured in the registry as
covered by this LDAP server for non-domain NC '%3'. As a result,
site '%2' does not have any LDAP servers for non-domain NC '%3'.
LDAP servers in site '%1' have been automatically
selected to cover site '%2' for non-domain NC '%3' based on
configured Directory Server replication costs.
.
Language=Chinese
注册表中不再将站点 '%2' 手动配置为由非域 NC '%3' 的此 LDAP 服务器覆盖。因此，

站点 '%2' 没有任何用于非域 NC '%3' 的 LDAP 服务器。

已根据配置的目录服务器复制开销，自动选择站点 '%1' 中的 LDAP 服务器来覆盖非域 NC '%3' 的站点 '%2'。
.
Language=Taiwanese
登錄中已不再將站台 '%2' 手動設定為由非網域 NC '%3' 的此 LDAP 伺服器所涵蓋。因此，

站台 '%2' 沒有任何非網域 NC '%3' 的 LDAP 伺服器。

已根據設定的目錄伺服器複寫成本，自動選取站台 '%1' 中的 LDAP 伺服器來涵蓋非網域 NC '%3' 的站台 '%2'。
.

MessageId=5799
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNdncSiteNotCoveredAuto
Language=English
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
However, site '%1' is still (manually) covered by this LDAP server for
non-domain NC '%2' since this site has been manually configured in the registry.
.
Language=Polish
Ten serwer LDAP nie obejmuje już automatycznie lokacji '%1' dla NC '%2' nie należącego do domeny.\n
Lokacjia '%1' jest jednak nadal (ręcznie) obejmowana przez ten serwer LDAP dla\n
NC '%2' nie należącego do domeny, ponieważ lokację tę skonfigurowano ręcznie w rejestrze.
.
Language=Romanian
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
However, site '%1' is still (manually) covered by this LDAP server for
non-domain NC '%2' since this site has been manually configured in the registry.
.
Language=Russian
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
However, site '%1' is still (manually) covered by this LDAP server for
non-domain NC '%2' since this site has been manually configured in the registry.
.
Language=Spanish
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
However, site '%1' is still (manually) covered by this LDAP server for
non-domain NC '%2' since this site has been manually configured in the registry.
.
Language=Turkish
This LDAP server no longer automatically covers site '%1' for non-domain NC '%2'.
However, site '%1' is still (manually) covered by this LDAP server for
non-domain NC '%2' since this site has been manually configured in the registry.
.
Language=Chinese
此 LDAP 服务器不再自动覆盖非域 NC '%2' 的站点 '%1'。

但是，由于已在注册表中手动配置此站点，因此此 LDAP 服务器仍（手动）覆盖非域 NC '%2' 的站点 '%1'。
.
Language=Taiwanese
此 LDAP 伺服器不再自動涵蓋非網域 NC '%2' 的站台 '%1'。

不過，由於此站台已於登錄中手動設定，此 LDAP 伺服器仍（手動）涵蓋非網域 NC '%2' 的站台 '%1'。
.

MessageId=5800
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonSpnMultipleSamAccountNames
Language=English
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because the Domain Controller
'%1' had more than one account with the name '%2' corresponding to this computer.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator who may need to manually resolve the account name
collision.
.
Language=Polish
Nie powiodła się próba aktualizacji atrybutów nazw hosta DNS (DnsHostName)\n
i nazwy głównej usługi HOST (SPN) obiektu komputera w usłudze Active Directory, ponieważ kontroler domeny %1\n
miał więcej niż jedno konto o nazwie '%2' odpowiadające temu komputerowi.\n
Niezarejestrowanie nazw SPN może powodować błędy uwierzytelniania dla tego komputera.\n
Skontaktuj się z administratorem domeny, który być może będzie musiał ręcznie\n
rozwiązać kolizję nazw kont.
.
Language=Romanian
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because the Domain Controller
'%1' had more than one account with the name '%2' corresponding to this computer.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator who may need to manually resolve the account name
collision.
.
Language=Russian
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because the Domain Controller
'%1' had more than one account with the name '%2' corresponding to this computer.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator who may need to manually resolve the account name
collision.
.
Language=Spanish
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because the Domain Controller
'%1' had more than one account with the name '%2' corresponding to this computer.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator who may need to manually resolve the account name
collision.
.
Language=Turkish
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because the Domain Controller
'%1' had more than one account with the name '%2' corresponding to this computer.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator who may need to manually resolve the account name
collision.
.
Language=Chinese
尝试更新 Active Directory 中计算机对象的 DnsHostName 和 HOST 服务主体名称（SPN）属性失败，因为域控制器 '%1' 上有多个与该计算机对应的名称为 '%2' 的帐户。

未注册 SPN 可能会导致此计算机的身份验证失败。

请与您的域管理员联系，其可能需要手动解决此帐户名称冲突。
.
Language=Taiwanese
嘗試更新 Active Directory 中電腦物件的 DnsHostName 及 HOST 服務主體名稱（SPN）屬性失敗，因為網域控制站 '%1' 上有多個對應至此電腦且名稱為 '%2' 的帳戶。

未註冊 SPN 可能會導致此電腦驗證失敗。

請連絡您的網域系統管理員，他們可能需要手動解決帳戶名稱衝突。
.

MessageId=5801
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonSpnCrackNamesFailure
Language=English
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because this computer account
name, '%2' could not be mapped to the computer object on Domain Controller '%1'.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator. The following technical information may be
useful for the resolution of this failure:

DsCrackNames status = 0x%3, crack error = 0x%4.
.
Language=Polish
Nie powiodła się próba aktualizacji atrybutów nazw hosta DNS (DnsHostName)\n
 i nazwy głównej usługi HOST (SPN) obiektu komputera w usłudze Active Directory, ponieważ nazwy tego konta komputera\n
'%2' nie można zmapować do obiektu komputera w kontrolerze domeny '%1'.\n
Niezarejestrowanie nazw SPN może powodować błędy uwierzytelniania dla tego komputera.\n
Skontaktuj się z administratorem domeny. Do rozwiązania tego błędu mogą być przydatne następujące informacje techniczne:%n\n
Stan DsCrackNames = 0x%3, błąd złamania = 0x%4.
.
Language=Romanian
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because this computer account
name, '%2' could not be mapped to the computer object on Domain Controller '%1'.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator. The following technical information may be
useful for the resolution of this failure:

DsCrackNames status = 0x%3, crack error = 0x%4.
.
Language=Russian
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because this computer account
name, '%2' could not be mapped to the computer object on Domain Controller '%1'.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator. The following technical information may be
useful for the resolution of this failure:

DsCrackNames status = 0x%3, crack error = 0x%4.
.
Language=Spanish
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because this computer account
name, '%2' could not be mapped to the computer object on Domain Controller '%1'.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator. The following technical information may be
useful for the resolution of this failure:

DsCrackNames status = 0x%3, crack error = 0x%4.
.
Language=Turkish
Attempt to update DnsHostName and HOST Service Principal Name (SPN) attributes
of the computer object in Active Directory failed because this computer account
name, '%2' could not be mapped to the computer object on Domain Controller '%1'.
Not having SPNs registered may result in authentication failures for this computer.
Contact your domain administrator. The following technical information may be
useful for the resolution of this failure:

DsCrackNames status = 0x%3, crack error = 0x%4.
.
Language=Chinese
尝试更新 Active Directory 中计算机对象的 DnsHostName 和 HOST 服务主体名称（SPN）属性失败，因为此计算机帐户名称 '%2' 无法映射到域控制器 '%1' 上的计算机对象。

未注册 SPN 可能会导致此计算机的身份验证失败。

请与您的域管理员联系。以下技术信息可能有助于解决此故障：%n

DsCrackNames 状态 = 0x%3，解析错误 = 0x%4。
.
Language=Taiwanese
嘗試更新 Active Directory 中電腦物件的 DnsHostName 及 HOST 服務主體名稱（SPN）屬性失敗，因為此電腦帳戶名稱 '%2' 無法對應到網域控制站 '%1' 上的電腦物件。

未註冊 SPN 可能會導致此電腦驗證失敗。

請連絡您的網域系統管理員。下列技術資訊可能有助於解決此失敗：%n

DsCrackNames 狀態 = 0x%3，解析錯誤 = 0x%4。
.

MessageId=5802
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNoAddressToSiteMapping
Language=English
None of the IP addresses (%2) of this Domain Controller map to the configured site '%1'.
While this may be a temporary situation due to IP address changes, it is generally
recommended that the IP address of the Domain Controller (accessible to machines in
its domain) maps to the Site which it services. If the above list of IP addresses is
stable, consider moving this server to a site (or create one if it does not already
exist) such that the above IP address maps to the selected site. This may require the
creation of a new subnet object (whose range includes the above IP address) which maps
to the selected site object.
.
Language=Polish
Żaden z adresów IP (%2) tego kontrolera domeny nie jest mapowany do skonfigurowanej\n
lokacji '%1'. Choć może to być sytuacja tymczasowa wynikająca ze zmian adresu IP,\n
na ogół zaleca się, aby adres IP kontrolera domeny (dostępny dla komputerów w jego\n
domenie) był mapowany do obsługiwanej przez niego lokacji. Jeśli powyższa lista\n
adresów IP jest stabilna, rozważ przeniesienie tego serwera do takiej lokacji\n
(lub utworzenie jej, jeśli nie istnieje), w której powyższy adres IP będzie mapowany\n
do wybranej lokacji. Może to wymagać utworzenia nowego obiektu podsieci (którego\n
zakres zawiera powyższy adres IP), mapowanego do wybranego obiektu lokacji.
.
Language=Romanian
None of the IP addresses (%2) of this Domain Controller map to the configured site '%1'.
While this may be a temporary situation due to IP address changes, it is generally
recommended that the IP address of the Domain Controller (accessible to machines in
its domain) maps to the Site which it services. If the above list of IP addresses is
stable, consider moving this server to a site (or create one if it does not already
exist) such that the above IP address maps to the selected site. This may require the
creation of a new subnet object (whose range includes the above IP address) which maps
to the selected site object.
.
Language=Russian
None of the IP addresses (%2) of this Domain Controller map to the configured site '%1'.
While this may be a temporary situation due to IP address changes, it is generally
recommended that the IP address of the Domain Controller (accessible to machines in
its domain) maps to the Site which it services. If the above list of IP addresses is
stable, consider moving this server to a site (or create one if it does not already
exist) such that the above IP address maps to the selected site. This may require the
creation of a new subnet object (whose range includes the above IP address) which maps
to the selected site object.
.
Language=Spanish
None of the IP addresses (%2) of this Domain Controller map to the configured site '%1'.
While this may be a temporary situation due to IP address changes, it is generally
recommended that the IP address of the Domain Controller (accessible to machines in
its domain) maps to the Site which it services. If the above list of IP addresses is
stable, consider moving this server to a site (or create one if it does not already
exist) such that the above IP address maps to the selected site. This may require the
creation of a new subnet object (whose range includes the above IP address) which maps
to the selected site object.
.
Language=Turkish
None of the IP addresses (%2) of this Domain Controller map to the configured site '%1'.
While this may be a temporary situation due to IP address changes, it is generally
recommended that the IP address of the Domain Controller (accessible to machines in
its domain) maps to the Site which it services. If the above list of IP addresses is
stable, consider moving this server to a site (or create one if it does not already
exist) such that the above IP address maps to the selected site. This may require the
creation of a new subnet object (whose range includes the above IP address) which maps
to the selected site object.
.
Language=Chinese
此域控制器的任何 IP 地址（%2）均未映射到配置的站点 '%1'。

虽然这可能是由于 IP 地址更改导致的暂时情况，但通常建议将域控制器的 IP 地址（其域中的计算机可访问）映射到它所服务的站点。如果上述 IP 地址列表是稳定的，请考虑将此服务器移动到某个站点（如果尚不存在，请创建一个），使上述 IP 地址映射到所选站点。这可能需要创建一个新的子网对象（其范围包含上述 IP 地址），并将其映射到所选站点对象。
.
Language=Taiwanese
此網域控制站的任何 IP 位址（%2）都未對應至設定的站台 '%1'。

雖然這可能是因 IP 位址變更造成的暫時情況，但通常建議將網域控制站的 IP 位址（其網域中的電腦可存取）對應至它所服務的站台。如果上述 IP 位址清單為穩定狀態，請考慮將此伺服器移至某個站台（若尚不存在則建立一個），使上述 IP 位址對應至選取的站台。這可能需要建立新的子網路物件（其範圍包含上述 IP 位址）以對應至選取的站台物件。
.

MessageId=5803
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonInvalidGenericParameterValue
Language=English
The following error occurred while reading a parameter '%2' in the
Netlogon %1 registry section:
%3
.
Language=Polish
Wystąpił następujący błąd podczas odczytu parametru '%2'\n
w sekcji rejestru %1 polecenia Netlogon:%n%3
.
Language=Romanian
The following error occurred while reading a parameter '%2' in the
Netlogon %1 registry section:
%3
.
Language=Russian
The following error occurred while reading a parameter '%2' in the
Netlogon %1 registry section:
%3
.
Language=Spanish
The following error occurred while reading a parameter '%2' in the
Netlogon %1 registry section:
%3
.
Language=Turkish
The following error occurred while reading a parameter '%2' in the
Netlogon %1 registry section:
%3
.
Language=Chinese
在读取 Netlogon %1 注册表节中的参数 '%2' 时发生以下错误：%n%3
.
Language=Taiwanese
讀取 Netlogon %1 登錄區段中的參數 '%2' 時發生下列錯誤：%n%3
.

MessageId=5804
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonInvalidDwordParameterValue
Language=English
The Netlogon %1 registry key contains an invalid value 0x%2 for parameter '%3'.
The minimum and maximum values allowed for this parameter are 0x%4 and 0x%5, respectively.
The value of 0x%6 has been assigned to this parameter.
.
Language=Polish
Klucz rejestru %1 polecenia Netlogon zawiera nieprawidłową wartość 0x%2 dla parametru '%3'.\n
Wartości minimalna i maksymalna dozwolone dla tego parametru to, odpowiednio 0x%4 i 0x%5.\n
Temu parametrowi przypisano wartość 0x%6.
.
Language=Romanian
The Netlogon %1 registry key contains an invalid value 0x%2 for parameter '%3'.
The minimum and maximum values allowed for this parameter are 0x%4 and 0x%5, respectively.
The value of 0x%6 has been assigned to this parameter.
.
Language=Russian
The Netlogon %1 registry key contains an invalid value 0x%2 for parameter '%3'.
The minimum and maximum values allowed for this parameter are 0x%4 and 0x%5, respectively.
The value of 0x%6 has been assigned to this parameter.
.
Language=Spanish
The Netlogon %1 registry key contains an invalid value 0x%2 for parameter '%3'.
The minimum and maximum values allowed for this parameter are 0x%4 and 0x%5, respectively.
The value of 0x%6 has been assigned to this parameter.
.
Language=Turkish
The Netlogon %1 registry key contains an invalid value 0x%2 for parameter '%3'.
The minimum and maximum values allowed for this parameter are 0x%4 and 0x%5, respectively.
The value of 0x%6 has been assigned to this parameter.
.
Language=Chinese
Netlogon %1 注册表项包含参数 '%3' 的无效值 0x%2。

此参数允许的最小值和最大值分别为 0x%4 和 0x%5。

已将值 0x%6 分配给此参数。
.
Language=Taiwanese
Netlogon %1 登錄機碼包含參數 '%3' 的無效值 0x%2。

此參數允許的最小值和最大值分別為 0x%4 與 0x%5。

已將值 0x%6 指派給此參數。
.

MessageId=5805
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonServerAuthFailedNoAccount
Language=English
The session setup from the computer %1 failed to authenticate.
The following error occurred: 
%2
.
Language=Polish
Nie powiodło się uwierzytelnienie konfiguracji sesji z komputera %1.\n
Wystąpił następujący błąd: %n%2
.
Language=Romanian
The session setup from the computer %1 failed to authenticate.
The following error occurred: 
%2
.
Language=Russian
The session setup from the computer %1 failed to authenticate.
The following error occurred: 
%2
.
Language=Spanish
The session setup from the computer %1 failed to authenticate.
The following error occurred: 
%2
.
Language=Turkish
The session setup from the computer %1 failed to authenticate.
The following error occurred: 
%2
.
Language=Chinese
来自计算机 %1 的会话设置未能进行身份验证。

发生以下错误：%n%2
.
Language=Taiwanese
來自電腦 %1 的工作階段設定無法進行驗證。

發生下列錯誤：%n%2
.

MessageId=5806
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNoDynamicDnsManual
Language=English
Dynamic DNS updates have been manually disabled on this domain controller.



USER ACTION


Reconfigure this domain controller to use dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Polish
Dynamiczne aktualizacje DNS zostały ręcznie wyłączone w tym kontrolerze domeny.\n\n
%n%nAKCJA UŻYTKOWNIKA\n\n
%nKonfiguruj ponownie ten kontroler domeny, aby używał dynamicznych aktualizacji DNS lub ręcznie dodaj rekordy DNS\n
z pliku '%SystemRoot%\\System32\\Config\\Netlogon.dns' do bazy danych DNS.
.
Language=Romanian
Dynamic DNS updates have been manually disabled on this domain controller.



USER ACTION


Reconfigure this domain controller to use dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Russian
Dynamic DNS updates have been manually disabled on this domain controller.



USER ACTION


Reconfigure this domain controller to use dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Spanish
Dynamic DNS updates have been manually disabled on this domain controller.



USER ACTION


Reconfigure this domain controller to use dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Turkish
Dynamic DNS updates have been manually disabled on this domain controller.



USER ACTION


Reconfigure this domain controller to use dynamic DNS updates or manually add the DNS
records from the file '%SystemRoot%\System32\Config\Netlogon.dns' to the DNS database.
.
Language=Chinese
此域控制器上的动态 DNS 更新已被手动禁用。


%n%n用户操作


%n请重新配置此域控制器以使用动态 DNS 更新，或手动将文件

'%SystemRoot%\\System32\\Config\\Netlogon.dns' 中的 DNS 记录添加到 DNS 数据库中。
.
Language=Taiwanese
已在此網域控制站上手動停用動態 DNS 更新。


%n%n使用者動作


%n請重新設定此網域控制站以使用動態 DNS 更新，或手動將檔案

'%SystemRoot%\\System32\\Config\\Netlogon.dns' 中的 DNS 記錄新增至 DNS 資料庫。
.

MessageId=5807
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonNoSiteForClients
Language=English
During the past %1 hours there have been %2 connections to this Domain
Controller from client machines whose IP addresses don't map to any of
the existing sites in the enterprise. Those clients, therefore, have
undefined sites and may connect to any Domain Controller including
those that are in far distant locations from the clients. A client's site
is determined by the mapping of its subnet to one of the existing sites.
To move the above clients to one of the sites, please consider creating
subnet object(s) covering the above IP addresses with mapping to one of the
existing sites.  The names and IP addresses of the clients in question have
been logged on this computer in the following log file
'%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full.
The log(s) may contain additional unrelated debugging information. To filter
out the needed information, please search for lines which contain text
'NO_CLIENT_SITE:'. The first word after this string is the client name and
the second word is the client IP address. The maximum size of the log(s) is
controlled by the following registry DWORD value
'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters\LogFileMaxSize';
the default is %3 bytes.  The current maximum size is %4 bytes.  To set a
different maximum size, create the above registry value and set the desired
maximum size in bytes.
.
Language=Polish
W ciągu ostatnich %1 godzin ustanowiono %2 połączeń do tego kontrolera domeny\n
z komputerów klienckich, których adresy IP nie są mapowane\n
do żadnej z istniejących lokacji w przedsiębiorstwie. Te komputery mają\n
zatem niezdefiniowane lokacje i mogą łączyć się z dowolnym kontrolerem domeny,\n
w tym także z tymi, które znajdują się w miejscach odległych od klientów. Lokację\n
klienta określa mapowanie jej podsieci do jednej z istniejących lokacji.\n
Aby przenieść powyższych klientów do jednej z lokacji, rozważ możliwość utworzenia\n
obiektu lub obiektów podsieci obejmujących powyższe adresy IP z mapowaniem\n
do jednej z istniejących witryn. Nazwy i adresy IP klientów, o których mowa,\n
zostały zarejestrowane na tym komputerze w następującym pliku dziennika:\n
'%SystemRoot%\\debug\\netlogon.log' i, prawdopodobnie, w pliku\n
'%SystemRoot%\\debug\\netlogon.bak' utworzonym w przypadku zapełnienia poprzedniego pliku dziennika.\n
Dzienniki mogą zawierać dodatkowe, nieistotne informacje o debugowaniu. Aby wyfiltrować\n
potrzebne informacje, wyszukaj wiersze zawierające tekst\n
'NO_CLIENT_SITE:'. Pierwszy wyraz po tym ciągu stanowi nazwę klienta,\n
a drugi - adres IP klienta. Maksymalnym rozmiarem dziennika (dzienników)\n
steruje następująca wartość DWORD rejestru\n
'HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Netlogon\\Parameters\\LogFileMaxSize';\n
wartość domyślna to tyle bajtów %3.  Bieżący rozmiar maksymalny to tyle bajtów %4.  Aby ustawić\n
inny rozmiar maksymalny, utwórz powyższą wartość rejestru,\n
a potem ustaw potrzebny rozmiar maksymalny w bajtach.
.
Language=Romanian
During the past %1 hours there have been %2 connections to this Domain
Controller from client machines whose IP addresses don't map to any of
the existing sites in the enterprise. Those clients, therefore, have
undefined sites and may connect to any Domain Controller including
those that are in far distant locations from the clients. A client's site
is determined by the mapping of its subnet to one of the existing sites.
To move the above clients to one of the sites, please consider creating
subnet object(s) covering the above IP addresses with mapping to one of the
existing sites.  The names and IP addresses of the clients in question have
been logged on this computer in the following log file
'%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full.
The log(s) may contain additional unrelated debugging information. To filter
out the needed information, please search for lines which contain text
'NO_CLIENT_SITE:'. The first word after this string is the client name and
the second word is the client IP address. The maximum size of the log(s) is
controlled by the following registry DWORD value
'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters\LogFileMaxSize';
the default is %3 bytes.  The current maximum size is %4 bytes.  To set a
different maximum size, create the above registry value and set the desired
maximum size in bytes.
.
Language=Russian
During the past %1 hours there have been %2 connections to this Domain
Controller from client machines whose IP addresses don't map to any of
the existing sites in the enterprise. Those clients, therefore, have
undefined sites and may connect to any Domain Controller including
those that are in far distant locations from the clients. A client's site
is determined by the mapping of its subnet to one of the existing sites.
To move the above clients to one of the sites, please consider creating
subnet object(s) covering the above IP addresses with mapping to one of the
existing sites.  The names and IP addresses of the clients in question have
been logged on this computer in the following log file
'%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full.
The log(s) may contain additional unrelated debugging information. To filter
out the needed information, please search for lines which contain text
'NO_CLIENT_SITE:'. The first word after this string is the client name and
the second word is the client IP address. The maximum size of the log(s) is
controlled by the following registry DWORD value
'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters\LogFileMaxSize';
the default is %3 bytes.  The current maximum size is %4 bytes.  To set a
different maximum size, create the above registry value and set the desired
maximum size in bytes.
.
Language=Spanish
During the past %1 hours there have been %2 connections to this Domain
Controller from client machines whose IP addresses don't map to any of
the existing sites in the enterprise. Those clients, therefore, have
undefined sites and may connect to any Domain Controller including
those that are in far distant locations from the clients. A client's site
is determined by the mapping of its subnet to one of the existing sites.
To move the above clients to one of the sites, please consider creating
subnet object(s) covering the above IP addresses with mapping to one of the
existing sites.  The names and IP addresses of the clients in question have
been logged on this computer in the following log file
'%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full.
The log(s) may contain additional unrelated debugging information. To filter
out the needed information, please search for lines which contain text
'NO_CLIENT_SITE:'. The first word after this string is the client name and
the second word is the client IP address. The maximum size of the log(s) is
controlled by the following registry DWORD value
'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters\LogFileMaxSize';
the default is %3 bytes.  The current maximum size is %4 bytes.  To set a
different maximum size, create the above registry value and set the desired
maximum size in bytes.
.
Language=Turkish
During the past %1 hours there have been %2 connections to this Domain
Controller from client machines whose IP addresses don't map to any of
the existing sites in the enterprise. Those clients, therefore, have
undefined sites and may connect to any Domain Controller including
those that are in far distant locations from the clients. A client's site
is determined by the mapping of its subnet to one of the existing sites.
To move the above clients to one of the sites, please consider creating
subnet object(s) covering the above IP addresses with mapping to one of the
existing sites.  The names and IP addresses of the clients in question have
been logged on this computer in the following log file
'%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full.
The log(s) may contain additional unrelated debugging information. To filter
out the needed information, please search for lines which contain text
'NO_CLIENT_SITE:'. The first word after this string is the client name and
the second word is the client IP address. The maximum size of the log(s) is
controlled by the following registry DWORD value
'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters\LogFileMaxSize';
the default is %3 bytes.  The current maximum size is %4 bytes.  To set a
different maximum size, create the above registry value and set the desired
maximum size in bytes.
.
Language=Chinese
在过去的 %1 小时内，有 %2 个来自客户端计算机的连接连到此域控制器，

这些客户端的 IP 地址未映射到企业中的任何现有站点。因此，这些客户端

没有定义站点，可能会连接到任何域控制器，包括位于远离客户端的位置的

域控制器。客户端的站点由其子网到现有站点之一的映射来确定。

若要将上述客户端移动到某个站点，请考虑创建涵盖上述 IP 地址并映射到

某个现有站点的子网对象。有关客户端的名称和 IP 地址已记录在此计算机的

以下日志文件中：

'%SystemRoot%\\debug\
etlogon.log'，如果前一个日志文件已满，则可能

会记录在创建的日志文件 '%SystemRoot%\\debug\
etlogon.bak' 中。

日志可能包含其他不相关的调试信息。若要筛选出所需信息，请搜索包含文本

'NO_CLIENT_SITE:' 的行。此字符串后的第一个字词是客户端名称，

第二个字词是客户端 IP 地址。日志的最大大小由以下注册表 DWORD 值控制：

'HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Netlogon\\Parameters\\LogFileMaxSize'；

默认值为 %3 字节。当前最大大小为 %4 字节。若要设置不同的最大大小，

请创建上述注册表值并设置所需的字节最大大小。
.
Language=Taiwanese
在過去 %1 小時內，有 %2 個來自用戶端電腦的連線連至此網域控制站，

這些用戶端電腦的 IP 位址並未對應到企業中任何現有的站台。因此，這些用戶端

具有未定義的站台，可能會連線到任何網域控制站，包括距離用戶端非常遠的

網域控制站。用戶端的站台是由其子網路與現有站台之一的對應來決定。

若要將上述用戶端移至其中一個站台，請考慮建立涵蓋上述 IP 位址並對應到

現有站台之一的子網路物件。相關用戶端的名稱和 IP 位址已記錄在此電腦的

下列記錄檔中：

'%SystemRoot%\\debug\
etlogon.log'，如果前者已滿，則可能會記錄在

所建立的記錄檔 '%SystemRoot%\\debug\
etlogon.bak' 中。

記錄檔可能包含其他不相關的偵錯資訊。若要篩選出所需資訊，請搜尋包含文字

'NO_CLIENT_SITE:' 的行。此字串後的第一個單字是用戶端名稱，

第二個單字是用戶端 IP 位址。記錄檔的最大大小是由下列登錄 DWORD 值控制：

'HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Netlogon\\Parameters\\LogFileMaxSize'；

預設值為 %3 位元組。目前的最大大小為 %4 位元組。若要設定不同的最大大小，

請建立上述登錄值並設定所需的位元組最大大小。
.

MessageId=5808
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonDnsDeregAborted
Language=English
The deregistration of some DNS domain controller locator records was aborted
at the time of this domain controller demotion because the DNS deregistrations
took too long.



USER ACTION


Manually delete the DNS records listed in the file
'%SystemRoot%\System32\Config\Netlogon.dns' from the DNS database.
.
Language=Polish
Wyrejestrowanie pewnych rekordów lokalizatora kontrolera domeny DNS zostało przerwane\n
w czasie obniżania tego kontrolera domeny, ponieważ wyrejestrowania DNS\n
zabierały zbyt dużo czasu.\n\n
%n%nAKCJA UŻYTKOWNIKA\n\n
%nRęcznie usuń rekordy DNS wymienione w pliku\n
'%SystemRoot%\\System32\\Config\\Netlogon.dns' z bazy danych DNS.
.
Language=Romanian
The deregistration of some DNS domain controller locator records was aborted
at the time of this domain controller demotion because the DNS deregistrations
took too long.



USER ACTION


Manually delete the DNS records listed in the file
'%SystemRoot%\System32\Config\Netlogon.dns' from the DNS database.
.
Language=Russian
The deregistration of some DNS domain controller locator records was aborted
at the time of this domain controller demotion because the DNS deregistrations
took too long.



USER ACTION


Manually delete the DNS records listed in the file
'%SystemRoot%\System32\Config\Netlogon.dns' from the DNS database.
.
Language=Spanish
The deregistration of some DNS domain controller locator records was aborted
at the time of this domain controller demotion because the DNS deregistrations
took too long.



USER ACTION


Manually delete the DNS records listed in the file
'%SystemRoot%\System32\Config\Netlogon.dns' from the DNS database.
.
Language=Turkish
The deregistration of some DNS domain controller locator records was aborted
at the time of this domain controller demotion because the DNS deregistrations
took too long.



USER ACTION


Manually delete the DNS records listed in the file
'%SystemRoot%\System32\Config\Netlogon.dns' from the DNS database.
.
Language=Chinese
在此域控制器降级时，由于 DNS 注销花费时间过长，部分 DNS 域控制器定位器记录的

注销已中止。


%n%n用户操作


%n请手动从 DNS 数据库中删除文件

'%SystemRoot%\\System32\\Config\\Netlogon.dns' 中列出的 DNS 记录。
.
Language=Taiwanese
在此網域控制站降級時，由於 DNS 取消註冊花費過長時間，部分 DNS 網域控制站定位器記錄的

取消註冊已中止。


%n%n使用者動作


%n請手動從 DNS 資料庫中刪除檔案

'%SystemRoot%\\System32\\Config\\Netlogon.dns' 中列出的 DNS 記錄。
.

MessageId=5809
Severity=Success
Facility=System
SymbolicName=NELOG_NetlogonRpcPortRequestFailure
Language=English
The NetLogon service on this domain controller has been configured to use port %1
for incoming RPC connections over TCP/IP from remote machines. However, the
following error occurred when Netlogon attempted to register this port with the RPC
endpoint mapper service: 
%2 
This will prevent the NetLogon service on remote
machines from connecting to this domain controller over TCP/IP that may result in
authentication problems.



USER ACTION


The specified port is configured via the Group Policy or via a registry value 'DcTcpipPort'
under the 'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters'
registry key; the value configured through the Group Policy takes precedence. If the
port specified is in error, reset it to a correct value. You can also remove this
configuration for the port in which case the port will be assigned dynamically by
the endpoint mapper at the time the NetLogon service on remote machines makes RPC connections
to this domain controller. After the misconfiguration is corrected, restart the NetLogon
service on this machine and verify that this event log no longer appears.
.
Language=Polish
Usługa NetLogon na tym kontrolerze domeny została skonfigurowana do używania portu %1\n
dla przychodzących połączeń RPC przez protokół TCP/IP z komputerów zdalnych. Wystąpił jednak następujący błąd\n
gdy usługa Netlogon próbowała zarejestrować ten port przy pomocy usługi\n
mapowania punktów końcowych RPC: %n%2 %nTo uniemożliwi usłudze NetLogon na komputerach\n
zdalnych łączenie się z tym kontrolerem domeny przez protokół TCP/IP, co może powodować\n
problemy z uwierzytelnianiem.\n\n
%n%nKONTO UŻYTKOWNIKA\n\n
%nOkreślony port jest skonfigurowany przez zasady grup lub przez wartość rejestru 'DcTcpipPort'\n
w kluczu rejestru 'HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Netlogon\\Parameters'\n
wartość skonfigurowana przez zasady grup ma pierwszeństwo. Jeżeli\n
w określonym porcie występuje błąd, zresetuj go do poprawnej wartości. Można również usunąć tę\n
konfigurację dla portu, wtedy port będzie przypisany dynamicznie\n
przez usługę mapowania punktów końcowych, gdy usługa NetLogon na komputerach zdalnych utworzy połączenia RPC\n
do tego kontrolera domeny. Po poprawieniu błędu konfiguracji, uruchom ponownie usługę NetLogon\n
na tym komputerze i zweryfikuj, że ten dziennika zdarzeń już się nie pojawia.
.
Language=Romanian
The NetLogon service on this domain controller has been configured to use port %1
for incoming RPC connections over TCP/IP from remote machines. However, the
following error occurred when Netlogon attempted to register this port with the RPC
endpoint mapper service: 
%2 
This will prevent the NetLogon service on remote
machines from connecting to this domain controller over TCP/IP that may result in
authentication problems.



USER ACTION


The specified port is configured via the Group Policy or via a registry value 'DcTcpipPort'
under the 'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters'
registry key; the value configured through the Group Policy takes precedence. If the
port specified is in error, reset it to a correct value. You can also remove this
configuration for the port in which case the port will be assigned dynamically by
the endpoint mapper at the time the NetLogon service on remote machines makes RPC connections
to this domain controller. After the misconfiguration is corrected, restart the NetLogon
service on this machine and verify that this event log no longer appears.
.
Language=Russian
The NetLogon service on this domain controller has been configured to use port %1
for incoming RPC connections over TCP/IP from remote machines. However, the
following error occurred when Netlogon attempted to register this port with the RPC
endpoint mapper service: 
%2 
This will prevent the NetLogon service on remote
machines from connecting to this domain controller over TCP/IP that may result in
authentication problems.



USER ACTION


The specified port is configured via the Group Policy or via a registry value 'DcTcpipPort'
under the 'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters'
registry key; the value configured through the Group Policy takes precedence. If the
port specified is in error, reset it to a correct value. You can also remove this
configuration for the port in which case the port will be assigned dynamically by
the endpoint mapper at the time the NetLogon service on remote machines makes RPC connections
to this domain controller. After the misconfiguration is corrected, restart the NetLogon
service on this machine and verify that this event log no longer appears.
.
Language=Spanish
The NetLogon service on this domain controller has been configured to use port %1
for incoming RPC connections over TCP/IP from remote machines. However, the
following error occurred when Netlogon attempted to register this port with the RPC
endpoint mapper service: 
%2 
This will prevent the NetLogon service on remote
machines from connecting to this domain controller over TCP/IP that may result in
authentication problems.



USER ACTION


The specified port is configured via the Group Policy or via a registry value 'DcTcpipPort'
under the 'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters'
registry key; the value configured through the Group Policy takes precedence. If the
port specified is in error, reset it to a correct value. You can also remove this
configuration for the port in which case the port will be assigned dynamically by
the endpoint mapper at the time the NetLogon service on remote machines makes RPC connections
to this domain controller. After the misconfiguration is corrected, restart the NetLogon
service on this machine and verify that this event log no longer appears.
.
Language=Turkish
The NetLogon service on this domain controller has been configured to use port %1
for incoming RPC connections over TCP/IP from remote machines. However, the
following error occurred when Netlogon attempted to register this port with the RPC
endpoint mapper service: 
%2 
This will prevent the NetLogon service on remote
machines from connecting to this domain controller over TCP/IP that may result in
authentication problems.



USER ACTION


The specified port is configured via the Group Policy or via a registry value 'DcTcpipPort'
under the 'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\Netlogon\Parameters'
registry key; the value configured through the Group Policy takes precedence. If the
port specified is in error, reset it to a correct value. You can also remove this
configuration for the port in which case the port will be assigned dynamically by
the endpoint mapper at the time the NetLogon service on remote machines makes RPC connections
to this domain controller. After the misconfiguration is corrected, restart the NetLogon
service on this machine and verify that this event log no longer appears.
.
Language=Chinese
此域控制器上的 NetLogon 服务已配置为使用端口 %1

接收来自远程计算机的基于 TCP/IP 的传入 RPC 连接。但是，当 Netlogon 尝试

向 RPC 终结点映射器服务注册此端口时，发生以下错误：%n%2 %n这将阻止远程计算机上的

NetLogon 服务通过 TCP/IP 连接到此域控制器，从而可能导致身份验证问题。


%n%n用户操作


%n指定的端口是通过组策略或通过注册表项

'HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Netlogon\\Parameters' 下的

注册表值 'DcTcpipPort' 配置的；通过组策略配置的值优先。如果指定的端口有误，

请将其重置为正确的值。您也可以删除此端口配置，在这种情况下，当远程计算机上的

NetLogon 服务与此域控制器建立 RPC 连接时，终结点映射器将动态分配端口。

更正错误配置后，请重新启动此计算机上的 NetLogon 服务，并验证此事件日志不再出现。
.
Language=Taiwanese
此網域控制站上的 NetLogon 服務已設定為使用連接埠 %1，

以接收來自遠端電腦之透過 TCP/IP 的連入 RPC 連線。然而，當 Netlogon 嘗試向 RPC

端點對應程式服務註冊此連接埠時，發生下列錯誤：%n%2 %n這將導致遠端電腦上的 NetLogon 服務

無法透過 TCP/IP 連線至此網域控制站，並可能造成驗證問題。


%n%n使用者動作


%n指定的連接埠是透過群組原則或位於

'HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Netlogon\\Parameters'

登錄機碼下的登錄值 'DcTcpipPort' 所設定；透過群組原則設定的值具有較高優先順序。

如果指定的連接埠有誤，請將其重設為正確的值。您也可以移除此連接埠設定，在此情況下，

當遠端電腦上的 NetLogon 服務對此網域控制站進行 RPC 連線時，端點對應程式將會動態指派連接埠。

更正錯誤設定之後，請重新啟動此電腦上的 NetLogon 服務，並確認此事件記錄不再出現。
.

MessageId=5816
Severity=Success
Facility=System
Language=English
Netlogon has failed an authentication request of account %1 in domain %2. The request timed out before it
could be sent to domain controller %3 in domain %4. This is the first failure. If the problem continues,
consolidated events will be logged about every %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Polish
Netlogon has failed an authentication request of account %1 in domain %2. The request timed out before it
could be sent to domain controller %3 in domain %4. This is the first failure. If the problem continues,
consolidated events will be logged about every %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Romanian
Netlogon has failed an authentication request of account %1 in domain %2. The request timed out before it
could be sent to domain controller %3 in domain %4. This is the first failure. If the problem continues,
consolidated events will be logged about every %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Russian
Netlogon has failed an authentication request of account %1 in domain %2. The request timed out before it
could be sent to domain controller %3 in domain %4. This is the first failure. If the problem continues,
consolidated events will be logged about every %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Spanish
Netlogon has failed an authentication request of account %1 in domain %2. The request timed out before it
could be sent to domain controller %3 in domain %4. This is the first failure. If the problem continues,
consolidated events will be logged about every %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Turkish
Netlogon has failed an authentication request of account %1 in domain %2. The request timed out before it
could be sent to domain controller %3 in domain %4. This is the first failure. If the problem continues,
consolidated events will be logged about every %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Chinese
Netlogon has failed an authentication request of account %1 in domain %2. The request timed out before it
could be sent to domain controller %3 in domain %4. This is the first failure. If the problem continues,
consolidated events will be logged about every %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Taiwanese
Netlogon has failed an authentication request of account %1 in domain %2. The request timed out before it
could be sent to domain controller %3 in domain %4. This is the first failure. If the problem continues,
consolidated events will be logged about every %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.


MessageId=5817
Severity=Success
Facility=System
Language=English
Netlogon has failed an additional %1 authentication requests in the last %2 minutes.
The requests timed out before they could be sent to domain controller %3 in domain %4.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Polish
Netlogon has failed an additional %1 authentication requests in the last %2 minutes.
The requests timed out before they could be sent to domain controller %3 in domain %4.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Romanian
Netlogon has failed an additional %1 authentication requests in the last %2 minutes.
The requests timed out before they could be sent to domain controller %3 in domain %4.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Russian
Netlogon has failed an additional %1 authentication requests in the last %2 minutes.
The requests timed out before they could be sent to domain controller %3 in domain %4.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Spanish
Netlogon has failed an additional %1 authentication requests in the last %2 minutes.
The requests timed out before they could be sent to domain controller %3 in domain %4.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Turkish
Netlogon has failed an additional %1 authentication requests in the last %2 minutes.
The requests timed out before they could be sent to domain controller %3 in domain %4.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Chinese
Netlogon has failed an additional %1 authentication requests in the last %2 minutes.
The requests timed out before they could be sent to domain controller %3 in domain %4.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Taiwanese
Netlogon has failed an additional %1 authentication requests in the last %2 minutes.
The requests timed out before they could be sent to domain controller %3 in domain %4.
Please see http://support.microsoft.com/kb/2654097 for more information.
.


MessageId=5818
Severity=Success
Facility=System
Language=English
Netlogon took more than %1 seconds for an authentication request of account %2 in domain %3, through
domain controller %4 in domain %5. This is the first warning. If the problem persists, a recurring event will be logged
every %6 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information on this error.
.
Language=Polish
Netlogon took more than %1 seconds for an authentication request of account %2 in domain %3, through
domain controller %4 in domain %5. This is the first warning. If the problem persists, a recurring event will be logged
every %6 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information on this error.
.
Language=Romanian
Netlogon took more than %1 seconds for an authentication request of account %2 in domain %3, through
domain controller %4 in domain %5. This is the first warning. If the problem persists, a recurring event will be logged
every %6 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information on this error.
.
Language=Russian
Netlogon took more than %1 seconds for an authentication request of account %2 in domain %3, through
domain controller %4 in domain %5. This is the first warning. If the problem persists, a recurring event will be logged
every %6 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information on this error.
.
Language=Spanish
Netlogon took more than %1 seconds for an authentication request of account %2 in domain %3, through
domain controller %4 in domain %5. This is the first warning. If the problem persists, a recurring event will be logged
every %6 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information on this error.
.
Language=Turkish
Netlogon took more than %1 seconds for an authentication request of account %2 in domain %3, through
domain controller %4 in domain %5. This is the first warning. If the problem persists, a recurring event will be logged
every %6 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information on this error.
.
Language=Chinese
Netlogon took more than %1 seconds for an authentication request of account %2 in domain %3, through
domain controller %4 in domain %5. This is the first warning. If the problem persists, a recurring event will be logged
every %6 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information on this error.
.
Language=Taiwanese
Netlogon took more than %1 seconds for an authentication request of account %2 in domain %3, through
domain controller %4 in domain %5. This is the first warning. If the problem persists, a recurring event will be logged
every %6 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information on this error.
.


MessageId=5819
Severity=Success
Facility=System
Language=English
Netlogon took more than %1 seconds for %2 authentication requests through domain controller %3 in domain %4 in the last %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Polish
Netlogon took more than %1 seconds for %2 authentication requests through domain controller %3 in domain %4 in the last %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Romanian
Netlogon took more than %1 seconds for %2 authentication requests through domain controller %3 in domain %4 in the last %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Russian
Netlogon took more than %1 seconds for %2 authentication requests through domain controller %3 in domain %4 in the last %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Spanish
Netlogon took more than %1 seconds for %2 authentication requests through domain controller %3 in domain %4 in the last %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Turkish
Netlogon took more than %1 seconds for %2 authentication requests through domain controller %3 in domain %4 in the last %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Chinese
Netlogon took more than %1 seconds for %2 authentication requests through domain controller %3 in domain %4 in the last %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.
Language=Taiwanese
Netlogon took more than %1 seconds for %2 authentication requests through domain controller %3 in domain %4 in the last %5 minutes.
Please see http://support.microsoft.com/kb/2654097 for more information.
.


MessageId=5820
Severity=Success
Facility=System
Language=English
The Netlogon service could not add the AuthZ RPC interface.  The
service was terminated. The following error occurred: '%1'
.
Language=Polish
The Netlogon service could not add the AuthZ RPC interface.  The
service was terminated. The following error occurred: '%1'
.
Language=Romanian
The Netlogon service could not add the AuthZ RPC interface.  The
service was terminated. The following error occurred: '%1'
.
Language=Russian
The Netlogon service could not add the AuthZ RPC interface.  The
service was terminated. The following error occurred: '%1'
.
Language=Spanish
The Netlogon service could not add the AuthZ RPC interface.  The
service was terminated. The following error occurred: '%1'
.
Language=Turkish
The Netlogon service could not add the AuthZ RPC interface.  The
service was terminated. The following error occurred: '%1'
.
Language=Chinese
The Netlogon service could not add the AuthZ RPC interface.  The
service was terminated. The following error occurred: '%1'
.
Language=Taiwanese
The Netlogon service could not add the AuthZ RPC interface.  The
service was terminated. The following error occurred: '%1'
.


MessageId=5821
Severity=Success
Facility=System
Language=English
The Netlogon service failed to initialize the AuthZ resource manager.
The service was terminated. The following error occurred: '%1'.
.
Language=Polish
The Netlogon service failed to initialize the AuthZ resource manager.
The service was terminated. The following error occurred: '%1'.
.
Language=Romanian
The Netlogon service failed to initialize the AuthZ resource manager.
The service was terminated. The following error occurred: '%1'.
.
Language=Russian
The Netlogon service failed to initialize the AuthZ resource manager.
The service was terminated. The following error occurred: '%1'.
.
Language=Spanish
The Netlogon service failed to initialize the AuthZ resource manager.
The service was terminated. The following error occurred: '%1'.
.
Language=Turkish
The Netlogon service failed to initialize the AuthZ resource manager.
The service was terminated. The following error occurred: '%1'.
.
Language=Chinese
The Netlogon service failed to initialize the AuthZ resource manager.
The service was terminated. The following error occurred: '%1'.
.
Language=Taiwanese
The Netlogon service failed to initialize the AuthZ resource manager.
The service was terminated. The following error occurred: '%1'.
.


MessageId=5822
Severity=Success
Facility=System
Language=English
The Netlogon service failed to initialize the security descriptor
for the Netlogon RPC interface.   The service was terminated. The
following error occurred: '%1'.
.
Language=Polish
The Netlogon service failed to initialize the security descriptor
for the Netlogon RPC interface.   The service was terminated. The
following error occurred: '%1'.
.
Language=Romanian
The Netlogon service failed to initialize the security descriptor
for the Netlogon RPC interface.   The service was terminated. The
following error occurred: '%1'.
.
Language=Russian
The Netlogon service failed to initialize the security descriptor
for the Netlogon RPC interface.   The service was terminated. The
following error occurred: '%1'.
.
Language=Spanish
The Netlogon service failed to initialize the security descriptor
for the Netlogon RPC interface.   The service was terminated. The
following error occurred: '%1'.
.
Language=Turkish
The Netlogon service failed to initialize the security descriptor
for the Netlogon RPC interface.   The service was terminated. The
following error occurred: '%1'.
.
Language=Chinese
The Netlogon service failed to initialize the security descriptor
for the Netlogon RPC interface.   The service was terminated. The
following error occurred: '%1'.
.
Language=Taiwanese
The Netlogon service failed to initialize the security descriptor
for the Netlogon RPC interface.   The service was terminated. The
following error occurred: '%1'.
.


MessageId=5823
Severity=Success
Facility=System
Language=English
The system successfully changed its password on the domain controller %1.

This event is logged when the password for the computer account is
changed by the system. It is logged on the computer that changed the
password.
.
Language=Polish
The system successfully changed its password on the domain controller %1.

This event is logged when the password for the computer account is
changed by the system. It is logged on the computer that changed the
password.
.
Language=Romanian
The system successfully changed its password on the domain controller %1.

This event is logged when the password for the computer account is
changed by the system. It is logged on the computer that changed the
password.
.
Language=Russian
The system successfully changed its password on the domain controller %1.

This event is logged when the password for the computer account is
changed by the system. It is logged on the computer that changed the
password.
.
Language=Spanish
The system successfully changed its password on the domain controller %1.

This event is logged when the password for the computer account is
changed by the system. It is logged on the computer that changed the
password.
.
Language=Turkish
The system successfully changed its password on the domain controller %1.

This event is logged when the password for the computer account is
changed by the system. It is logged on the computer that changed the
password.
.
Language=Chinese
The system successfully changed its password on the domain controller %1.

This event is logged when the password for the computer account is
changed by the system. It is logged on the computer that changed the
password.
.
Language=Taiwanese
The system successfully changed its password on the domain controller %1.

This event is logged when the password for the computer account is
changed by the system. It is logged on the computer that changed the
password.
.


MessageId=5824
Severity=Success
Facility=System
Language=English
The system successfully changed the password for managed service account %1
on the domain controller %2.

This event is logged when the password for a standalone managed service
account is changed by the system. It is logged on the computer that
changed the password.
.
Language=Polish
The system successfully changed the password for managed service account %1
on the domain controller %2.

This event is logged when the password for a standalone managed service
account is changed by the system. It is logged on the computer that
changed the password.
.
Language=Romanian
The system successfully changed the password for managed service account %1
on the domain controller %2.

This event is logged when the password for a standalone managed service
account is changed by the system. It is logged on the computer that
changed the password.
.
Language=Russian
The system successfully changed the password for managed service account %1
on the domain controller %2.

This event is logged when the password for a standalone managed service
account is changed by the system. It is logged on the computer that
changed the password.
.
Language=Spanish
The system successfully changed the password for managed service account %1
on the domain controller %2.

This event is logged when the password for a standalone managed service
account is changed by the system. It is logged on the computer that
changed the password.
.
Language=Turkish
The system successfully changed the password for managed service account %1
on the domain controller %2.

This event is logged when the password for a standalone managed service
account is changed by the system. It is logged on the computer that
changed the password.
.
Language=Chinese
The system successfully changed the password for managed service account %1
on the domain controller %2.

This event is logged when the password for a standalone managed service
account is changed by the system. It is logged on the computer that
changed the password.
.
Language=Taiwanese
The system successfully changed the password for managed service account %1
on the domain controller %2.

This event is logged when the password for a standalone managed service
account is changed by the system. It is logged on the computer that
changed the password.
.


MessageId=5825
Severity=Success
Facility=System
Language=English
The host name of this computer could not be converted to lower case. Other computers may not find its domain services.

Error: %1
.
Language=Polish
The system failed to lowercase the currently configured host name. This
conversion failed with the error code below. This may affect the system's
ability to register SRV records, potentially affecting clients' ability
to locate domain controllers.

Error code: %1

More information is available at https://aka.ms/lowercasehostnamesrvrecord
.
Language=Romanian
The system failed to lowercase the currently configured host name. This
conversion failed with the error code below. This may affect the system's
ability to register SRV records, potentially affecting clients' ability
to locate domain controllers.

Error code: %1

More information is available at https://aka.ms/lowercasehostnamesrvrecord
.
Language=Russian
The system failed to lowercase the currently configured host name. This
conversion failed with the error code below. This may affect the system's
ability to register SRV records, potentially affecting clients' ability
to locate domain controllers.

Error code: %1

More information is available at https://aka.ms/lowercasehostnamesrvrecord
.
Language=Spanish
The system failed to lowercase the currently configured host name. This
conversion failed with the error code below. This may affect the system's
ability to register SRV records, potentially affecting clients' ability
to locate domain controllers.

Error code: %1

More information is available at https://aka.ms/lowercasehostnamesrvrecord
.
Language=Turkish
The system failed to lowercase the currently configured host name. This
conversion failed with the error code below. This may affect the system's
ability to register SRV records, potentially affecting clients' ability
to locate domain controllers.

Error code: %1

More information is available at https://aka.ms/lowercasehostnamesrvrecord
.
Language=Chinese
The system failed to lowercase the currently configured host name. This
conversion failed with the error code below. This may affect the system's
ability to register SRV records, potentially affecting clients' ability
to locate domain controllers.

Error code: %1

More information is available at https://aka.ms/lowercasehostnamesrvrecord
.
Language=Taiwanese
The system failed to lowercase the currently configured host name. This
conversion failed with the error code below. This may affect the system's
ability to register SRV records, potentially affecting clients' ability
to locate domain controllers.

Error code: %1

More information is available at https://aka.ms/lowercasehostnamesrvrecord
.


MessageId=5826
Severity=Success
Facility=System
Language=English
Netlogon saw a secure channel from an account that does not belong to Windows.

Account: %1
Domain: %2
Type: %3
System: %4
Build: %5
Service pack: %6
.
Language=Polish
The Netlogon service detected a non-windows account using secure RPC.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Romanian
The Netlogon service detected a non-windows account using secure RPC.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Russian
The Netlogon service detected a non-windows account using secure RPC.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Spanish
The Netlogon service detected a non-windows account using secure RPC.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Turkish
The Netlogon service detected a non-windows account using secure RPC.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Chinese
The Netlogon service detected a non-windows account using secure RPC.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Taiwanese
The Netlogon service detected a non-windows account using secure RPC.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.


MessageId=5827
Severity=Success
Facility=System
Language=English
Netlogon refused an insecure channel from a computer account.

Account: %1
Domain: %2
Type: %3
System: %4
Build: %5
Service pack: %6
.
Language=Polish
The Netlogon service denied a vulnerable Netlogon secure channel connection from a machine account.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Romanian
The Netlogon service denied a vulnerable Netlogon secure channel connection from a machine account.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Russian
The Netlogon service denied a vulnerable Netlogon secure channel connection from a machine account.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Spanish
The Netlogon service denied a vulnerable Netlogon secure channel connection from a machine account.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Turkish
The Netlogon service denied a vulnerable Netlogon secure channel connection from a machine account.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Chinese
The Netlogon service denied a vulnerable Netlogon secure channel connection from a machine account.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Taiwanese
The Netlogon service denied a vulnerable Netlogon secure channel connection from a machine account.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.


MessageId=5828
Severity=Success
Facility=System
Language=English
Netlogon refused an insecure channel from a trust account.

Type: %1
Trust: %2
Target: %3
Address: %4
.
Language=Polish
The Netlogon service denied a vulnerable Netlogon secure channel connection using a trust account.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Romanian
The Netlogon service denied a vulnerable Netlogon secure channel connection using a trust account.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Russian
The Netlogon service denied a vulnerable Netlogon secure channel connection using a trust account.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Spanish
The Netlogon service denied a vulnerable Netlogon secure channel connection using a trust account.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Turkish
The Netlogon service denied a vulnerable Netlogon secure channel connection using a trust account.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Chinese
The Netlogon service denied a vulnerable Netlogon secure channel connection using a trust account.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.
Language=Taiwanese
The Netlogon service denied a vulnerable Netlogon secure channel connection using a trust account.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4



For more information about why this was denied, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.
.


MessageId=5829
Severity=Success
Facility=System
Language=English
Netlogon accepted an insecure channel. It will be refused once enforcement is on.

Account: %1
Domain: %2
Type: %3
System: %4
Build: %5
Service pack: %6
.
Language=Polish
The Netlogon service allowed a vulnerable Netlogon secure channel connection.



Warning: This connection will be denied once the enforcement phase is released. To better understand the enforcement phase,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6

.
Language=Romanian
The Netlogon service allowed a vulnerable Netlogon secure channel connection.



Warning: This connection will be denied once the enforcement phase is released. To better understand the enforcement phase,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6

.
Language=Russian
The Netlogon service allowed a vulnerable Netlogon secure channel connection.



Warning: This connection will be denied once the enforcement phase is released. To better understand the enforcement phase,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6

.
Language=Spanish
The Netlogon service allowed a vulnerable Netlogon secure channel connection.



Warning: This connection will be denied once the enforcement phase is released. To better understand the enforcement phase,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6

.
Language=Turkish
The Netlogon service allowed a vulnerable Netlogon secure channel connection.



Warning: This connection will be denied once the enforcement phase is released. To better understand the enforcement phase,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6

.
Language=Chinese
The Netlogon service allowed a vulnerable Netlogon secure channel connection.



Warning: This connection will be denied once the enforcement phase is released. To better understand the enforcement phase,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6

.
Language=Taiwanese
The Netlogon service allowed a vulnerable Netlogon secure channel connection.



Warning: This connection will be denied once the enforcement phase is released. To better understand the enforcement phase,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Operating System: %4

 Machine Operating System Build: %5

 Machine Operating System Service Pack: %6

.


MessageId=5830
Severity=Success
Facility=System
Language=English
Netlogon accepted an insecure channel because group policy allows it for this computer account.

Account: %1
Domain: %2
Type: %3
System: %4
Build: %5
Service pack: %6
.
Language=Polish
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the machine account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose the domain-joined devices to attack. To protect your device from attack,
remove a machine account from "Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party
Netlogon client has been updated. To better understand the risk of configuring machine accounts to be allowed to use vulnerable Netlogon
secure channel connections, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Romanian
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the machine account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose the domain-joined devices to attack. To protect your device from attack,
remove a machine account from "Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party
Netlogon client has been updated. To better understand the risk of configuring machine accounts to be allowed to use vulnerable Netlogon
secure channel connections, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Russian
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the machine account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose the domain-joined devices to attack. To protect your device from attack,
remove a machine account from "Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party
Netlogon client has been updated. To better understand the risk of configuring machine accounts to be allowed to use vulnerable Netlogon
secure channel connections, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Spanish
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the machine account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose the domain-joined devices to attack. To protect your device from attack,
remove a machine account from "Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party
Netlogon client has been updated. To better understand the risk of configuring machine accounts to be allowed to use vulnerable Netlogon
secure channel connections, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Turkish
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the machine account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose the domain-joined devices to attack. To protect your device from attack,
remove a machine account from "Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party
Netlogon client has been updated. To better understand the risk of configuring machine accounts to be allowed to use vulnerable Netlogon
secure channel connections, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Chinese
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the machine account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose the domain-joined devices to attack. To protect your device from attack,
remove a machine account from "Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party
Netlogon client has been updated. To better understand the risk of configuring machine accounts to be allowed to use vulnerable Netlogon
secure channel connections, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.
Language=Taiwanese
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the machine account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose the domain-joined devices to attack. To protect your device from attack,
remove a machine account from "Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party
Netlogon client has been updated. To better understand the risk of configuring machine accounts to be allowed to use vulnerable Netlogon
secure channel connections, please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Machine SamAccountName: %1

 Domain: %2

 Account Type: %3

 Machine Os: %4

 Machine Os Build Version: %5

 Machine Os Service Pack: %6
.


MessageId=5831
Severity=Success
Facility=System
Language=English
Netlogon accepted an insecure channel because group policy allows it for this trust account.

Type: %1
Trust: %2
Target: %3
Address: %4
.
Language=Polish
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the trust account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose Active Directory forests to attack. To protect your
Active Directory forests from attack, all trusts must use secure RPC with Netlogon secure channel. Remove a trust account from
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party Netlogon client on the domain controllers
have been updated. To better understand the risk of configuring trust accounts to be allowed to use vulnerable Netlogon secure channel connections,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4
.
Language=Romanian
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the trust account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose Active Directory forests to attack. To protect your
Active Directory forests from attack, all trusts must use secure RPC with Netlogon secure channel. Remove a trust account from
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party Netlogon client on the domain controllers
have been updated. To better understand the risk of configuring trust accounts to be allowed to use vulnerable Netlogon secure channel connections,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4
.
Language=Russian
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the trust account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose Active Directory forests to attack. To protect your
Active Directory forests from attack, all trusts must use secure RPC with Netlogon secure channel. Remove a trust account from
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party Netlogon client on the domain controllers
have been updated. To better understand the risk of configuring trust accounts to be allowed to use vulnerable Netlogon secure channel connections,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4
.
Language=Spanish
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the trust account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose Active Directory forests to attack. To protect your
Active Directory forests from attack, all trusts must use secure RPC with Netlogon secure channel. Remove a trust account from
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party Netlogon client on the domain controllers
have been updated. To better understand the risk of configuring trust accounts to be allowed to use vulnerable Netlogon secure channel connections,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4
.
Language=Turkish
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the trust account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose Active Directory forests to attack. To protect your
Active Directory forests from attack, all trusts must use secure RPC with Netlogon secure channel. Remove a trust account from
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party Netlogon client on the domain controllers
have been updated. To better understand the risk of configuring trust accounts to be allowed to use vulnerable Netlogon secure channel connections,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4
.
Language=Chinese
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the trust account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose Active Directory forests to attack. To protect your
Active Directory forests from attack, all trusts must use secure RPC with Netlogon secure channel. Remove a trust account from
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party Netlogon client on the domain controllers
have been updated. To better understand the risk of configuring trust accounts to be allowed to use vulnerable Netlogon secure channel connections,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4
.
Language=Taiwanese
The Netlogon service allowed a vulnerable Netlogon secure channel connection because the trust account is allowed in the
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy.



Warning: Using vulnerable Netlogon secure channels will expose Active Directory forests to attack. To protect your
Active Directory forests from attack, all trusts must use secure RPC with Netlogon secure channel. Remove a trust account from
"Domain controller: Allow vulnerable Netlogon secure channel connections" group policy after the third-party Netlogon client on the domain controllers
have been updated. To better understand the risk of configuring trust accounts to be allowed to use vulnerable Netlogon secure channel connections,
please visit  https://go.microsoft.com/fwlink/?linkid=2133485.



 Account Type: %1

 Trust Name: %2

 Trust Target: %3

 Client IP Address: %4
.


MessageId=5832
Severity=Success
Facility=System
Language=English
Netlogon accepted insecure NTLM requests from trusted domains because an administrator allows them. This exposes the directory to attacks.

Requests accepted: %1
.
Language=Polish
The Netlogon service allowed one or more unsecure pass-through NTLM authentication requests from trusted domains and/or forests
during the most recent event throttling window. These unsecure requests would normally be blocked but were allowed to proceed
due to the current trust configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests allowed due to administrative override: %1

.
Language=Romanian
The Netlogon service allowed one or more unsecure pass-through NTLM authentication requests from trusted domains and/or forests
during the most recent event throttling window. These unsecure requests would normally be blocked but were allowed to proceed
due to the current trust configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests allowed due to administrative override: %1

.
Language=Russian
The Netlogon service allowed one or more unsecure pass-through NTLM authentication requests from trusted domains and/or forests
during the most recent event throttling window. These unsecure requests would normally be blocked but were allowed to proceed
due to the current trust configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests allowed due to administrative override: %1

.
Language=Spanish
The Netlogon service allowed one or more unsecure pass-through NTLM authentication requests from trusted domains and/or forests
during the most recent event throttling window. These unsecure requests would normally be blocked but were allowed to proceed
due to the current trust configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests allowed due to administrative override: %1

.
Language=Turkish
The Netlogon service allowed one or more unsecure pass-through NTLM authentication requests from trusted domains and/or forests
during the most recent event throttling window. These unsecure requests would normally be blocked but were allowed to proceed
due to the current trust configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests allowed due to administrative override: %1

.
Language=Chinese
The Netlogon service allowed one or more unsecure pass-through NTLM authentication requests from trusted domains and/or forests
during the most recent event throttling window. These unsecure requests would normally be blocked but were allowed to proceed
due to the current trust configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests allowed due to administrative override: %1

.
Language=Taiwanese
The Netlogon service allowed one or more unsecure pass-through NTLM authentication requests from trusted domains and/or forests
during the most recent event throttling window. These unsecure requests would normally be blocked but were allowed to proceed
due to the current trust configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests allowed due to administrative override: %1

.


MessageId=5833
Severity=Success
Facility=System
Language=English
Netlogon refused insecure NTLM requests from trusted clients or domains.

Requests refused: %1
.
Language=Polish
The Netlogon service blocked one or more unsecure pass-through NTLM authentication requests from trusted clients, domains,
and/or forests during the most recent event throttling window. For more information about this issue, including how to enable
more verbose logging, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests blocked: %1

.
Language=Romanian
The Netlogon service blocked one or more unsecure pass-through NTLM authentication requests from trusted clients, domains,
and/or forests during the most recent event throttling window. For more information about this issue, including how to enable
more verbose logging, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests blocked: %1

.
Language=Russian
The Netlogon service blocked one or more unsecure pass-through NTLM authentication requests from trusted clients, domains,
and/or forests during the most recent event throttling window. For more information about this issue, including how to enable
more verbose logging, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests blocked: %1

.
Language=Spanish
The Netlogon service blocked one or more unsecure pass-through NTLM authentication requests from trusted clients, domains,
and/or forests during the most recent event throttling window. For more information about this issue, including how to enable
more verbose logging, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests blocked: %1

.
Language=Turkish
The Netlogon service blocked one or more unsecure pass-through NTLM authentication requests from trusted clients, domains,
and/or forests during the most recent event throttling window. For more information about this issue, including how to enable
more verbose logging, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests blocked: %1

.
Language=Chinese
The Netlogon service blocked one or more unsecure pass-through NTLM authentication requests from trusted clients, domains,
and/or forests during the most recent event throttling window. For more information about this issue, including how to enable
more verbose logging, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests blocked: %1

.
Language=Taiwanese
The Netlogon service blocked one or more unsecure pass-through NTLM authentication requests from trusted clients, domains,
and/or forests during the most recent event throttling window. For more information about this issue, including how to enable
more verbose logging, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Count of unsecure requests blocked: %1

.


MessageId=5834
Severity=Success
Facility=System
Language=English
Netlogon accepted an insecure NTLM request from a trusted client or domain because the settings of the trust allow it. This exposes the directory to attacks.

Account: %1
Trust: %2
Type: %3
Address: %4
Reason: %5
Server: %6
Server in DNS: %7
Domain: %8
Domain in DNS: %9
.
Language=Polish
The Netlogon service allowed an unsecure pass-through NTLM authentication request from a trusted client, domain,
or forest. This unsecure request would normally be blocked but was allowed to proceed due to the current trust
configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Romanian
The Netlogon service allowed an unsecure pass-through NTLM authentication request from a trusted client, domain,
or forest. This unsecure request would normally be blocked but was allowed to proceed due to the current trust
configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Russian
The Netlogon service allowed an unsecure pass-through NTLM authentication request from a trusted client, domain,
or forest. This unsecure request would normally be blocked but was allowed to proceed due to the current trust
configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Spanish
The Netlogon service allowed an unsecure pass-through NTLM authentication request from a trusted client, domain,
or forest. This unsecure request would normally be blocked but was allowed to proceed due to the current trust
configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Turkish
The Netlogon service allowed an unsecure pass-through NTLM authentication request from a trusted client, domain,
or forest. This unsecure request would normally be blocked but was allowed to proceed due to the current trust
configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Chinese
The Netlogon service allowed an unsecure pass-through NTLM authentication request from a trusted client, domain,
or forest. This unsecure request would normally be blocked but was allowed to proceed due to the current trust
configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Taiwanese
The Netlogon service allowed an unsecure pass-through NTLM authentication request from a trusted client, domain,
or forest. This unsecure request would normally be blocked but was allowed to proceed due to the current trust
configuration.





Warning: Allowing unsecure pass-through authentication requests will expose your Active Directory forest to attack.
For more information about this issue please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.


MessageId=5835
Severity=Success
Facility=System
Language=English
Netlogon refused an insecure NTLM request from a trusted client or domain.

Account: %1
Trust: %2
Type: %3
Address: %4
Reason: %5
Server: %6
Server in DNS: %7
Domain: %8
Domain in DNS: %9
.
Language=Polish
The Netlogon service blocked an unsecure pass-through NTLM authentication requests from a trusted client, domain,
or forest. For more information, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Romanian
The Netlogon service blocked an unsecure pass-through NTLM authentication requests from a trusted client, domain,
or forest. For more information, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Russian
The Netlogon service blocked an unsecure pass-through NTLM authentication requests from a trusted client, domain,
or forest. For more information, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Spanish
The Netlogon service blocked an unsecure pass-through NTLM authentication requests from a trusted client, domain,
or forest. For more information, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Turkish
The Netlogon service blocked an unsecure pass-through NTLM authentication requests from a trusted client, domain,
or forest. For more information, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Chinese
The Netlogon service blocked an unsecure pass-through NTLM authentication requests from a trusted client, domain,
or forest. For more information, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.
Language=Taiwanese
The Netlogon service blocked an unsecure pass-through NTLM authentication requests from a trusted client, domain,
or forest. For more information, please visit https://go.microsoft.com/fwlink/?linkid=276811&.





Account name: %1

Trust name: %2

Trust type: %3

Client IP Address: %4

Block reason: %5

Resource server Netbios name: %6

Resource server DNS name: %7

Resource domain Netbios name: %8

Resource domain DNS name: %9

.


MessageId=5836
Severity=Success
Facility=System
Language=English
Netlogon opened its TCP port with the backlog of %1 that is configured.
.
Language=Polish
The Netlogon service was able to bind to a TCP/IP port with the configured backlog size of %1.
.
Language=Romanian
The Netlogon service was able to bind to a TCP/IP port with the configured backlog size of %1.
.
Language=Russian
The Netlogon service was able to bind to a TCP/IP port with the configured backlog size of %1.
.
Language=Spanish
The Netlogon service was able to bind to a TCP/IP port with the configured backlog size of %1.
.
Language=Turkish
The Netlogon service was able to bind to a TCP/IP port with the configured backlog size of %1.
.
Language=Chinese
The Netlogon service was able to bind to a TCP/IP port with the configured backlog size of %1.
.
Language=Taiwanese
The Netlogon service was able to bind to a TCP/IP port with the configured backlog size of %1.
.


MessageId=5837
Severity=Success
Facility=System
Language=English
Netlogon could not open its TCP port with the backlog of %1 that is configured. The Netlogon log has the details.
.
Language=Polish
The Netlogon service tried to bind to a TCP/IP port with the configured backlog size of %1 but failed. 



More information can be found in the following log file '%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full. For steps in enabling the log, please visit
https://go.microsoft.com/fwlink/?linkid=2163327
.
Language=Romanian
The Netlogon service tried to bind to a TCP/IP port with the configured backlog size of %1 but failed. 



More information can be found in the following log file '%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full. For steps in enabling the log, please visit
https://go.microsoft.com/fwlink/?linkid=2163327
.
Language=Russian
The Netlogon service tried to bind to a TCP/IP port with the configured backlog size of %1 but failed. 



More information can be found in the following log file '%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full. For steps in enabling the log, please visit
https://go.microsoft.com/fwlink/?linkid=2163327
.
Language=Spanish
The Netlogon service tried to bind to a TCP/IP port with the configured backlog size of %1 but failed. 



More information can be found in the following log file '%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full. For steps in enabling the log, please visit
https://go.microsoft.com/fwlink/?linkid=2163327
.
Language=Turkish
The Netlogon service tried to bind to a TCP/IP port with the configured backlog size of %1 but failed. 



More information can be found in the following log file '%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full. For steps in enabling the log, please visit
https://go.microsoft.com/fwlink/?linkid=2163327
.
Language=Chinese
The Netlogon service tried to bind to a TCP/IP port with the configured backlog size of %1 but failed. 



More information can be found in the following log file '%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full. For steps in enabling the log, please visit
https://go.microsoft.com/fwlink/?linkid=2163327
.
Language=Taiwanese
The Netlogon service tried to bind to a TCP/IP port with the configured backlog size of %1 but failed. 



More information can be found in the following log file '%SystemRoot%\debug\netlogon.log' and, potentially, in the log file
'%SystemRoot%\debug\netlogon.bak' created if the former log becomes full. For steps in enabling the log, please visit
https://go.microsoft.com/fwlink/?linkid=2163327
.
