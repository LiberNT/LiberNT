;
; PROJECT:     LiberNT SDK
; LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
; PURPOSE:     System error messages, Taiwanese
; COPYRIGHT:   Copyright 2026 LiberNT
;

MessageIdTypedef=ULONG

SeverityNames=(Success=0x0
               Informational=0x1
               Warning=0x2
               Error=0x3
              )

FacilityNames=(System=0x0
               F004=0x4
               F00B=0xB
              )

LanguageNames=(Taiwanese=0x404:MSG00404)

MessageId=0x0
Severity=Success
Facility=System
Language=Taiwanese
操作順利完成。
.

MessageId=0x1
Severity=Success
Facility=System
Language=Taiwanese
不正確的函式。
.

MessageId=0x2
Severity=Success
Facility=System
Language=Taiwanese
系統找不到指定的檔案。
.

MessageId=0x3
Severity=Success
Facility=System
Language=Taiwanese
系統找不到指定的路徑。
.

MessageId=0x4
Severity=Success
Facility=System
Language=Taiwanese
系統無法開啟檔案。
.

MessageId=0x5
Severity=Success
Facility=System
Language=Taiwanese
存取被拒。
.

MessageId=0x6
Severity=Success
Facility=System
Language=Taiwanese
控制代碼無效。
.

MessageId=0x7
Severity=Success
Facility=System
Language=Taiwanese
儲存體控制區塊已損毀。
.

MessageId=0x8
Severity=Success
Facility=System
Language=Taiwanese
儲存體空間不足，無法處理此命令。
.

MessageId=0x9
Severity=Success
Facility=System
Language=Taiwanese
儲存體控制區塊位址無效。
.

MessageId=0xA
Severity=Success
Facility=System
Language=Taiwanese
環境不正確。
.

MessageId=0xB
Severity=Success
Facility=System
Language=Taiwanese
嘗試載入格式錯誤的程式。
.

MessageId=0xC
Severity=Success
Facility=System
Language=Taiwanese
存取碼無效。
.

MessageId=0xD
Severity=Success
Facility=System
Language=Taiwanese
資料無效。
.

MessageId=0xE
Severity=Success
Facility=System
Language=Taiwanese
儲存空間不足，無法完成這項操作。
.

MessageId=0xF
Severity=Success
Facility=System
Language=Taiwanese
系統找不到指定的磁碟機。
.

MessageId=0x10
Severity=Success
Facility=System
Language=Taiwanese
無法移除此目錄。
.

MessageId=0x11
Severity=Success
Facility=System
Language=Taiwanese
系統無法將檔案移至不同的磁碟機。
.

MessageId=0x12
Severity=Success
Facility=System
Language=Taiwanese
沒有其他檔案。
.

MessageId=0x13
Severity=Success
Facility=System
Language=Taiwanese
媒體有寫入保護。
.

MessageId=0x14
Severity=Success
Facility=System
Language=Taiwanese
系統找不到指定的裝置。
.

MessageId=0x15
Severity=Success
Facility=System
Language=Taiwanese
裝置未就緒。
.

MessageId=0x16
Severity=Success
Facility=System
Language=Taiwanese
裝置無法辨識此命令。
.

MessageId=0x17
Severity=Success
Facility=System
Language=Taiwanese
資料錯誤（循環冗餘檢查）。
.

MessageId=0x18
Severity=Success
Facility=System
Language=Taiwanese
程式發出命令，但命令長度不正確。
.

MessageId=0x19
Severity=Success
Facility=System
Language=Taiwanese
磁碟機找不到磁碟上的特定區域或磁軌。
.

MessageId=0x1A
Severity=Success
Facility=System
Language=Taiwanese
無法存取指定的磁碟或磁片。
.

MessageId=0x1B
Severity=Success
Facility=System
Language=Taiwanese
磁碟機找不到要求的磁區。
.

MessageId=0x1C
Severity=Success
Facility=System
Language=Taiwanese
印表機缺紙。
.

MessageId=0x1D
Severity=Success
Facility=System
Language=Taiwanese
系統無法寫入指定的裝置。
.

MessageId=0x1E
Severity=Success
Facility=System
Language=Taiwanese
系統無法從指定的裝置讀取。
.

MessageId=0x1F
Severity=Success
Facility=System
Language=Taiwanese
連接到系統的裝置沒有作用。
.

MessageId=0x20
Severity=Success
Facility=System
Language=Taiwanese
處理程序無法存取檔案，因為檔案正由另一個處理程序使用。
.

MessageId=0x21
Severity=Success
Facility=System
Language=Taiwanese
處理程序無法存取檔案，因為另一個處理程序已鎖定檔案的一部分。
.

MessageId=0x22
Severity=Success
Facility=System
Language=Taiwanese
磁碟機中的磁片不正確。請將 %2（磁碟區序號：%3）插入磁碟機 %1。
.

MessageId=0x24
Severity=Success
Facility=System
Language=Taiwanese
開啟太多共用檔案。
.

MessageId=0x26
Severity=Success
Facility=System
Language=Taiwanese
已到達檔案結尾。
.

MessageId=0x27
Severity=Success
Facility=System
Language=Taiwanese
磁碟已滿。
.

MessageId=0x32
Severity=Success
Facility=System
Language=Taiwanese
不支援這個要求。
.

MessageId=0x33
Severity=Success
Facility=System
Language=Taiwanese
LiberNT 找不到網路路徑。請確認網路路徑正確，且目的地電腦並非忙碌中或已關閉。如果 LiberNT 仍然找不到網路路徑，請連絡您的網路系統管理員。
.

MessageId=0x34
Severity=Success
Facility=System
Language=Taiwanese
由於網路上有重複的名稱，所以無法連線。請移至控制台中的「系統」變更電腦名稱，然後再試一次。
.

MessageId=0x35
Severity=Success
Facility=System
Language=Taiwanese
找不到網路路徑。
.

MessageId=0x36
Severity=Success
Facility=System
Language=Taiwanese
網路忙碌中。
.

MessageId=0x37
Severity=Success
Facility=System
Language=Taiwanese
指定的網路資源或裝置已無法使用。
.

MessageId=0x38
Severity=Success
Facility=System
Language=Taiwanese
已達到網路 BIOS 命令限制。
.

MessageId=0x39
Severity=Success
Facility=System
Language=Taiwanese
發生網路介面卡硬體錯誤。
.

MessageId=0x3A
Severity=Success
Facility=System
Language=Taiwanese
指定的伺服器無法執行所要求的操作。
.

MessageId=0x3B
Severity=Success
Facility=System
Language=Taiwanese
發生未預期的網路錯誤。
.

MessageId=0x3C
Severity=Success
Facility=System
Language=Taiwanese
遠端介面卡不相容。
.

MessageId=0x3D
Severity=Success
Facility=System
Language=Taiwanese
印表機佇列已滿。
.

MessageId=0x3E
Severity=Success
Facility=System
Language=Taiwanese
伺服器上沒有空間可儲存等待列印的檔案。
.

MessageId=0x3F
Severity=Success
Facility=System
Language=Taiwanese
您等待列印的檔案已遭刪除。
.

MessageId=0x40
Severity=Success
Facility=System
Language=Taiwanese
指定的網路名稱已經無法使用。
.

MessageId=0x41
Severity=Success
Facility=System
Language=Taiwanese
拒絕網路存取。
.

MessageId=0x42
Severity=Success
Facility=System
Language=Taiwanese
網路資源類型不正確。
.

MessageId=0x43
Severity=Success
Facility=System
Language=Taiwanese
找不到網路名稱。
.

MessageId=0x44
Severity=Success
Facility=System
Language=Taiwanese
已超出本機電腦網路介面卡的名稱限制。
.

MessageId=0x45
Severity=Success
Facility=System
Language=Taiwanese
已超過網路 BIOS 工作階段限制。
.

MessageId=0x46
Severity=Success
Facility=System
Language=Taiwanese
遠端伺服器已暫停或正在啟動中。
.

MessageId=0x47
Severity=Success
Facility=System
Language=Taiwanese
目前無法再連線到此遠端電腦，因為已達到該電腦可接受的連線數上限。
.

MessageId=0x48
Severity=Success
Facility=System
Language=Taiwanese
指定的印表機或磁碟裝置已暫停。
.

MessageId=0x50
Severity=Success
Facility=System
Language=Taiwanese
檔案存在。
.

MessageId=0x52
Severity=Success
Facility=System
Language=Taiwanese
無法建立目錄或檔案。
.

MessageId=0x53
Severity=Success
Facility=System
Language=Taiwanese
INT 24 失敗。
.

MessageId=0x54
Severity=Success
Facility=System
Language=Taiwanese
沒有可用於處理此要求的儲存空間。
.

MessageId=0x55
Severity=Success
Facility=System
Language=Taiwanese
本機裝置名稱已在使用中。
.

MessageId=0x56
Severity=Success
Facility=System
Language=Taiwanese
指定的網路密碼不正確。
.

MessageId=0x57
Severity=Success
Facility=System
Language=Taiwanese
參數錯誤。
.

MessageId=0x58
Severity=Success
Facility=System
Language=Taiwanese
網路上發生寫入錯誤。
.

MessageId=0x59
Severity=Success
Facility=System
Language=Taiwanese
系統此時無法啟動另一個處理程序。
.

MessageId=0x64
Severity=Success
Facility=System
Language=Taiwanese
無法建立另一個系統號誌。
.

MessageId=0x65
Severity=Success
Facility=System
Language=Taiwanese
獨佔號誌已被另一個處理程序所擁有。
.

MessageId=0x66
Severity=Success
Facility=System
Language=Taiwanese
號誌已設定，無法關閉。
.

MessageId=0x67
Severity=Success
Facility=System
Language=Taiwanese
無法再次設定號誌。
.

MessageId=0x68
Severity=Success
Facility=System
Language=Taiwanese
無法在中斷時要求獨佔號誌。
.

MessageId=0x69
Severity=Success
Facility=System
Language=Taiwanese
此號誌先前的擁有權已結束。
.

MessageId=0x6A
Severity=Success
Facility=System
Language=Taiwanese
請插入磁碟機 %1 的磁片。
.

MessageId=0x6B
Severity=Success
Facility=System
Language=Taiwanese
程式已停止，因為沒有插入替代磁片。
.

MessageId=0x6C
Severity=Success
Facility=System
Language=Taiwanese
磁碟正在使用中或被另一個處理程序鎖定。
.

MessageId=0x6D
Severity=Success
Facility=System
Language=Taiwanese
管線已結束。
.

MessageId=0x6E
Severity=Success
Facility=System
Language=Taiwanese
系統無法開啟指定的裝置或檔案。
.

MessageId=0x6F
Severity=Success
Facility=System
Language=Taiwanese
檔案名稱太長。
.

MessageId=0x70
Severity=Success
Facility=System
Language=Taiwanese
磁碟空間不足。
.

MessageId=0x71
Severity=Success
Facility=System
Language=Taiwanese
沒有其他可用的內部檔案識別碼。
.

MessageId=0x72
Severity=Success
Facility=System
Language=Taiwanese
目標內部檔案識別碼不正確。
.

MessageId=0x75
Severity=Success
Facility=System
Language=Taiwanese
應用程式所發出的 IOCTL 呼叫不正確。
.

MessageId=0x76
Severity=Success
Facility=System
Language=Taiwanese
寫入驗證切換參數值不正確。
.

MessageId=0x77
Severity=Success
Facility=System
Language=Taiwanese
系統不支援所要求的命令。
.

MessageId=0x78
Severity=Success
Facility=System
Language=Taiwanese
這個系統不支援這個功能。
.

MessageId=0x79
Severity=Success
Facility=System
Language=Taiwanese
號誌逾時期間已到期。
.

MessageId=0x7A
Severity=Success
Facility=System
Language=Taiwanese
傳遞給系統呼叫的資料區域太小。
.

MessageId=0x7B
Severity=Success
Facility=System
Language=Taiwanese
檔案名稱、目錄名稱或磁碟區標籤語法不正確。
.

MessageId=0x7C
Severity=Success
Facility=System
Language=Taiwanese
系統呼叫層級不正確。
.

MessageId=0x7D
Severity=Success
Facility=System
Language=Taiwanese
磁碟沒有磁碟區標籤。
.

MessageId=0x7E
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的模組。
.

MessageId=0x7F
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的程序。
.

MessageId=0x80
Severity=Success
Facility=System
Language=Taiwanese
沒有要等待的子處理程序。
.

MessageId=0x81
Severity=Success
Facility=System
Language=Taiwanese
無法在 Win32 模式中執行 %1 應用程式。
.

MessageId=0x82
Severity=Success
Facility=System
Language=Taiwanese
嘗試將已開啟磁碟分割的檔案控制代碼用於原始磁碟 I/O 以外的操作。
.

MessageId=0x83
Severity=Success
Facility=System
Language=Taiwanese
嘗試將檔案指標移到檔案開頭之前。
.

MessageId=0x84
Severity=Success
Facility=System
Language=Taiwanese
無法在指定的裝置或檔案上設定檔案指標。
.

MessageId=0x85
Severity=Success
Facility=System
Language=Taiwanese
無法對包含先前已聯結磁碟機的磁碟機使用 JOIN 或 SUBST 命令。
.

MessageId=0x86
Severity=Success
Facility=System
Language=Taiwanese
嘗試在已經聯結的磁碟機上使用 JOIN 或 SUBST 命令。
.

MessageId=0x87
Severity=Success
Facility=System
Language=Taiwanese
嘗試在已被取代的磁碟機上使用 JOIN 或 SUBST 命令。
.

MessageId=0x88
Severity=Success
Facility=System
Language=Taiwanese
系統嘗試刪除未聯結磁碟機的 JOIN。
.

MessageId=0x89
Severity=Success
Facility=System
Language=Taiwanese
系統嘗試刪除未取代磁碟機的取代。
.

MessageId=0x8A
Severity=Success
Facility=System
Language=Taiwanese
系統嘗試將磁碟機聯結至已聯結磁碟機上的目錄。
.

MessageId=0x8B
Severity=Success
Facility=System
Language=Taiwanese
系統嘗試將磁碟機替代為已替代磁碟機上的目錄。
.

MessageId=0x8C
Severity=Success
Facility=System
Language=Taiwanese
系統嘗試將磁碟機聯結到已替代磁碟機上的目錄。
.

MessageId=0x8D
Severity=Success
Facility=System
Language=Taiwanese
系統嘗試將磁碟機 SUBST 至已聯結磁碟機上的目錄。
.

MessageId=0x8E
Severity=Success
Facility=System
Language=Taiwanese
系統此時無法執行 JOIN 或 SUBST。
.

MessageId=0x8F
Severity=Success
Facility=System
Language=Taiwanese
系統無法將磁碟機聯結或替代為同一磁碟機上的目錄。
.

MessageId=0x90
Severity=Success
Facility=System
Language=Taiwanese
此目錄不是根目錄的子目錄。
.

MessageId=0x91
Severity=Success
Facility=System
Language=Taiwanese
目錄不是空的。
.

MessageId=0x92
Severity=Success
Facility=System
Language=Taiwanese
指定的路徑正用於替代。
.

MessageId=0x93
Severity=Success
Facility=System
Language=Taiwanese
沒有足夠的資源可以處理此命令。
.

MessageId=0x94
Severity=Success
Facility=System
Language=Taiwanese
目前無法使用指定的路徑。
.

MessageId=0x95
Severity=Success
Facility=System
Language=Taiwanese
嘗試聯結或替代磁碟機，而該磁碟機上的目錄已是先前替代的目標。
.

MessageId=0x96
Severity=Success
Facility=System
Language=Taiwanese
您的 CONFIG.SYS 檔案中未指定系統追蹤資訊，或是不允許追蹤。
.

MessageId=0x97
Severity=Success
Facility=System
Language=Taiwanese
為 DosMuxSemWait 指定的號誌事件數目不正確。
.

MessageId=0x98
Severity=Success
Facility=System
Language=Taiwanese
DosMuxSemWait 未執行；已設定太多號誌。
.

MessageId=0x99
Severity=Success
Facility=System
Language=Taiwanese
DosMuxSemWait 清單不正確。
.

MessageId=0x9A
Severity=Success
Facility=System
Language=Taiwanese
您輸入的磁碟區標籤超過目標檔案系統的標籤字元限制。
.

MessageId=0x9B
Severity=Success
Facility=System
Language=Taiwanese
無法建立另一個執行緒。
.

MessageId=0x9C
Severity=Success
Facility=System
Language=Taiwanese
接收處理程序已拒絕該訊號。
.

MessageId=0x9D
Severity=Success
Facility=System
Language=Taiwanese
該區段已捨棄且無法鎖定。
.

MessageId=0x9E
Severity=Success
Facility=System
Language=Taiwanese
該區段已解除鎖定。
.

MessageId=0x9F
Severity=Success
Facility=System
Language=Taiwanese
執行緒識別碼的位址不正確。
.

MessageId=0xA0
Severity=Success
Facility=System
Language=Taiwanese
傳遞給 DosExecPgm 的引數字串不正確。
.

MessageId=0xA1
Severity=Success
Facility=System
Language=Taiwanese
指定的路徑無效。
.

MessageId=0xA2
Severity=Success
Facility=System
Language=Taiwanese
已有訊號擱置中。
.

MessageId=0xA4
Severity=Success
Facility=System
Language=Taiwanese
無法在系統中建立更多執行緒。
.

MessageId=0xA7
Severity=Success
Facility=System
Language=Taiwanese
無法鎖定檔案的一個區域。
.

MessageId=0xAA
Severity=Success
Facility=System
Language=Taiwanese
要求的資源正在使用中。
.

MessageId=0xAD
Severity=Success
Facility=System
Language=Taiwanese
所提供的取消區域沒有未完成的鎖定要求。
.

MessageId=0xAE
Severity=Success
Facility=System
Language=Taiwanese
檔案系統不支援對鎖定類型進行不可部分完成的變更。
.

MessageId=0xB4
Severity=Success
Facility=System
Language=Taiwanese
系統偵測到不正確的區段編號。
.

MessageId=0xB6
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xB7
Severity=Success
Facility=System
Language=Taiwanese
當檔案已存在時，無法建立該檔案。
.

MessageId=0xBA
Severity=Success
Facility=System
Language=Taiwanese
傳遞的旗標不正確。
.

MessageId=0xBB
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的系統號誌名稱。
.

MessageId=0xBC
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xBD
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xBE
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xBF
Severity=Success
Facility=System
Language=Taiwanese
無法在 Win32 模式中執行 %1。
.

MessageId=0xC0
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xC1
Severity=Success
Facility=System
Language=Taiwanese
%1 不是有效的 Win32 應用程式。
.

MessageId=0xC2
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xC3
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xC4
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行這個應用程式。
.

MessageId=0xC5
Severity=Success
Facility=System
Language=Taiwanese
作業系統目前未設定為執行這個應用程式。
.

MessageId=0xC6
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xC7
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行這個應用程式。
.

MessageId=0xC8
Severity=Success
Facility=System
Language=Taiwanese
程式碼區段不可大於或等於 64K。
.

MessageId=0xC9
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xCA
Severity=Success
Facility=System
Language=Taiwanese
作業系統無法執行 %1。
.

MessageId=0xCB
Severity=Success
Facility=System
Language=Taiwanese
系統找不到輸入的環境選項。
.

MessageId=0xCD
Severity=Success
Facility=System
Language=Taiwanese
命令子樹狀結構中沒有任何處理程序具有訊號處理常式。
.

MessageId=0xCE
Severity=Success
Facility=System
Language=Taiwanese
檔案名稱或副檔名太長。
.

MessageId=0xCF
Severity=Success
Facility=System
Language=Taiwanese
第 2 環堆疊正在使用中。
.

MessageId=0xD0
Severity=Success
Facility=System
Language=Taiwanese
全域檔案名稱字元 * 或 ? 輸入不正確，或指定了過多的全域檔案名稱字元。
.

MessageId=0xD1
Severity=Success
Facility=System
Language=Taiwanese
傳送的訊號不正確。
.

MessageId=0xD2
Severity=Success
Facility=System
Language=Taiwanese
無法設定訊號處理常式。
.

MessageId=0xD4
Severity=Success
Facility=System
Language=Taiwanese
區段已鎖定，無法重新配置。
.

MessageId=0xD6
Severity=Success
Facility=System
Language=Taiwanese
附加至此程式或動態連結模組的動態連結模組過多。
.

MessageId=0xD7
Severity=Success
Facility=System
Language=Taiwanese
無法巢狀呼叫 LoadModule。
.

MessageId=0xD8
Severity=Success
Facility=System
Language=Taiwanese
映像檔案 %1 有效，但適用於目前電腦以外的電腦類型。
.

MessageId=0xD9
Severity=Success
Facility=System
Language=Taiwanese
映像檔案 %1 已簽署，無法修改。
.

MessageId=0xDA
Severity=Success
Facility=System
Language=Taiwanese
映像檔案 %1 具有強式簽署，無法修改。
.

MessageId=0xE5
Severity=Success
Facility=System
Language=Taiwanese
管道位於本機電腦上。
.

MessageId=0xE6
Severity=Success
Facility=System
Language=Taiwanese
管線狀態無效。
.

MessageId=0xE7
Severity=Success
Facility=System
Language=Taiwanese
所有的管線執行個體都在忙碌中。
.

MessageId=0xE8
Severity=Success
Facility=System
Language=Taiwanese
正在關閉管線。
.

MessageId=0xE9
Severity=Success
Facility=System
Language=Taiwanese
管線的另一端沒有任何處理程序。
.

MessageId=0xEA
Severity=Success
Facility=System
Language=Taiwanese
有更多可用資料。
.

MessageId=0xF0
Severity=Success
Facility=System
Language=Taiwanese
工作階段已取消。
.

MessageId=0xFE
Severity=Success
Facility=System
Language=Taiwanese
指定的延伸屬性名稱無效。
.

MessageId=0xFF
Severity=Success
Facility=System
Language=Taiwanese
延伸屬性不一致。
.

MessageId=0x102
Severity=Success
Facility=System
Language=Taiwanese
等候作業逾時。
.

MessageId=0x103
Severity=Success
Facility=System
Language=Taiwanese
沒有其他可用資料。
.

MessageId=0x10A
Severity=Success
Facility=System
Language=Taiwanese
無法使用複製功能。
.

MessageId=0x10B
Severity=Success
Facility=System
Language=Taiwanese
目錄名稱無效。
.

MessageId=0x113
Severity=Success
Facility=System
Language=Taiwanese
延伸屬性無法放入緩衝區。
.

MessageId=0x114
Severity=Success
Facility=System
Language=Taiwanese
已掛接檔案系統上的延伸屬性檔案已損毀。
.

MessageId=0x115
Severity=Success
Facility=System
Language=Taiwanese
延伸屬性表檔案已滿。
.

MessageId=0x116
Severity=Success
Facility=System
Language=Taiwanese
指定的延伸屬性控制代碼無效。
.

MessageId=0x11A
Severity=Success
Facility=System
Language=Taiwanese
已掛接的檔案系統不支援延伸屬性。
.

MessageId=0x120
Severity=Success
Facility=System
Language=Taiwanese
嘗試釋放不屬於呼叫端的 Mutex。
.

MessageId=0x12A
Severity=Success
Facility=System
Language=Taiwanese
向號誌發出的張貼要求過多。
.

MessageId=0x12B
Severity=Success
Facility=System
Language=Taiwanese
僅完成部分的 ReadProcessMemory 或 WriteProcessMemory 要求。
.

MessageId=0x12C
Severity=Success
Facility=System
Language=Taiwanese
機會鎖定要求遭到拒絕。
.

MessageId=0x12D
Severity=Success
Facility=System
Language=Taiwanese
系統收到無效的 oplock 確認。
.

MessageId=0x12E
Severity=Success
Facility=System
Language=Taiwanese
磁碟區過於分散，無法完成此操作。
.

MessageId=0x12F
Severity=Success
Facility=System
Language=Taiwanese
無法開啟檔案，因為它正在刪除中。
.

MessageId=0x13D
Severity=Success
Facility=System
Language=Taiwanese
系統在 %2 的訊息檔案中找不到訊息號碼 0x%1 的訊息文字。
.

MessageId=0x13E
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的範圍。
.

MessageId=0x180
Severity=Success
Facility=System
Language=Taiwanese
伺服器僅提供過時且不安全的 SMB1 通訊協定。此電腦使用 SMB2 或更新版本進行連線。
.

MessageId=0x1E7
Severity=Success
Facility=System
Language=Taiwanese
嘗試存取無效的位址。
.

MessageId=0x216
Severity=Success
Facility=System
Language=Taiwanese
算術結果超過 32 位元。
.

MessageId=0x217
Severity=Success
Facility=System
Language=Taiwanese
管線的另一端有一個處理程序。
.

MessageId=0x218
Severity=Success
Facility=System
Language=Taiwanese
正在等待處理程序開啟管線的另一端。
.

MessageId=0x219
Severity=Success
Facility=System
Language=Taiwanese
應用程式驗證工具在目前的處理程序中發現錯誤。
.

MessageId=0x21A
Severity=Success
Facility=System
Language=Taiwanese
ABIOS 子系統發生錯誤
.

MessageId=0x21B
Severity=Success
Facility=System
Language=Taiwanese
WX86 子系統發生警告。
.

MessageId=0x21C
Severity=Success
Facility=System
Language=Taiwanese
WX86 子系統發生錯誤。
.

MessageId=0x21D
Severity=Success
Facility=System
Language=Taiwanese
嘗試取消或設定具有關聯 APC 的計時器，但主體執行緒並非原本使用關聯 APC 常式設定該計時器的執行緒。
.

MessageId=0x21E
Severity=Success
Facility=System
Language=Taiwanese
回溯例外狀況代碼。
.

MessageId=0x21F
Severity=Success
Facility=System
Language=Taiwanese
在回溯作業期間遇到無效或未對齊的堆疊。
.

MessageId=0x220
Severity=Success
Facility=System
Language=Taiwanese
在回溯作業期間遇到無效的回溯目標。
.

MessageId=0x221
Severity=Success
Facility=System
Language=Taiwanese
指定給 NtCreatePort 的物件屬性無效，或指定給 NtConnectPort 的連接埠屬性無效
.

MessageId=0x222
Severity=Success
Facility=System
Language=Taiwanese
傳遞至 NtRequestPort 或 NtRequestWaitReplyPort 的訊息長度超過連接埠允許的最大訊息長度。
.

MessageId=0x223
Severity=Success
Facility=System
Language=Taiwanese
嘗試將配額限制降低到目前使用量以下。
.

MessageId=0x224
Severity=Success
Facility=System
Language=Taiwanese
嘗試連結到已連結至其他裝置的裝置。
.

MessageId=0x225
Severity=Success
Facility=System
Language=Taiwanese
嘗試在未對齊的位址執行指令，但主機系統不支援未對齊的指令參考。
.

MessageId=0x226
Severity=Success
Facility=System
Language=Taiwanese
尚未啟動分析。
.

MessageId=0x227
Severity=Success
Facility=System
Language=Taiwanese
尚未停止分析。
.

MessageId=0x228
Severity=Success
Facility=System
Language=Taiwanese
傳遞的 ACL 未包含所需的最基本資訊。
.

MessageId=0x229
Severity=Success
Facility=System
Language=Taiwanese
作用中的分析物件數量已達上限，無法再啟動更多物件。
.

MessageId=0x22A
Severity=Success
Facility=System
Language=Taiwanese
用來指出若不因 I/O 而封鎖，作業便無法繼續。
.

MessageId=0x22B
Severity=Success
Facility=System
Language=Taiwanese
指出執行緒嘗試依預設終止自身（以 NULL 呼叫 NtTerminateThread），且該執行緒為目前處理程序中的最後一個執行緒。
.

MessageId=0x22C
Severity=Success
Facility=System
Language=Taiwanese
如果傳回的 MM 錯誤未在標準 FsRtl 篩選條件中定義，則會將其轉換為下列保證位於該篩選條件中的錯誤之一。在此情況下資訊將會遺失，但篩選條件仍會正確處理該例外狀況。
.

MessageId=0x22D
Severity=Success
Facility=System
Language=Taiwanese
如果傳回的 MM 錯誤未在標準 FsRtl 篩選條件中定義，則會將其轉換為下列保證位於該篩選條件中的錯誤之一。在此情況下資訊將會遺失，但篩選條件仍會正確處理該例外狀況。
.

MessageId=0x22E
Severity=Success
Facility=System
Language=Taiwanese
如果傳回的 MM 錯誤未在標準 FsRtl 篩選條件中定義，則會將其轉換為下列保證位於該篩選條件中的錯誤之一。在此情況下資訊將會遺失，但篩選條件仍會正確處理該例外狀況。
.

MessageId=0x22F
Severity=Success
Facility=System
Language=Taiwanese
在回溯作業期間遇到格式不正確的函式表。
.

MessageId=0x230
Severity=Success
Facility=System
Language=Taiwanese
指出嘗試指派保護給檔案系統檔案或目錄，但安全性描述元中的其中一個 SID 無法轉譯為可供檔案系統儲存的 GUID。這會導致指派保護的嘗試失敗，進而可能造成建立檔案的嘗試失敗。
.

MessageId=0x231
Severity=Success
Facility=System
Language=Taiwanese
指出嘗試藉由設定大小來擴充 LDT，或該大小不是選取器的偶數倍。
.

MessageId=0x233
Severity=Success
Facility=System
Language=Taiwanese
指出 LDT 資訊的起始值不是選取器大小的整數倍。
.

MessageId=0x234
Severity=Success
Facility=System
Language=Taiwanese
表示使用者在嘗試設定 Ldt 描述元時提供了無效的描述元。
.

MessageId=0x235
Severity=Success
Facility=System
Language=Taiwanese
表示處理程序擁有過多執行緒，無法執行所要求的動作。例如，只有當處理程序擁有零個或一個執行緒時，才能指派主要權杖。
.

MessageId=0x236
Severity=Success
Facility=System
Language=Taiwanese
嘗試對特定處理程序內的執行緒進行操作，但指定的執行緒並不在指定的處理程序中。
.

MessageId=0x237
Severity=Success
Facility=System
Language=Taiwanese
已超過分頁檔配額。
.

MessageId=0x238
Severity=Success
Facility=System
Language=Taiwanese
Netlogon 服務無法啟動，因為網域中執行的另一個 Netlogon 服務與指定的角色衝突。
.

MessageId=0x239
Severity=Success
Facility=System
Language=Taiwanese
Windows Server 上的 SAM 資料庫與網域控制站上的複本嚴重不同步。必須進行完整同步處理。
.

MessageId=0x23A
Severity=Success
Facility=System
Language=Taiwanese
NtCreateFile API 失敗。此錯誤絕不應傳回給應用程式，它是供 Windows Lan Manager 重新導向器在其內部錯誤對應常式中所使用的預留位置。
.

MessageId=0x23B
Severity=Success
Facility=System
Language=Taiwanese
無法變更處理程序的 I/O 權限。
.

MessageId=0x23C
Severity=Success
Facility=System
Language=Taiwanese
應用程式因為 CTRL+C 而終止。
.

MessageId=0x23D
Severity=Success
Facility=System
Language=Taiwanese
所需的系統檔案 %hs 已損毀或遺失。
.

MessageId=0x23E
Severity=Success
Facility=System
Language=Taiwanese
應用程式發生例外狀況 %s（0x%08lx），位置在 0x%08lx。
.

MessageId=0x23F
Severity=Success
Facility=System
Language=Taiwanese
應用程式無法正確初始化（0x%lx）。請按一下「確定」終止應用程式。
.

MessageId=0x240
Severity=Success
Facility=System
Language=Taiwanese
建立分頁檔 %hs 失敗（%lx）。要求的大小為 %ld。
.

MessageId=0x242
Severity=Success
Facility=System
Language=Taiwanese
系統設定中未指定分頁檔。
.

MessageId=0x243
Severity=Success
Facility=System
Language=Taiwanese
真實模式應用程式發出了浮點指令，但沒有浮點硬體。
.

MessageId=0x244
Severity=Success
Facility=System
Language=Taiwanese
使用了執行緒特定的用戶端/伺服器事件組物件來執行事件組同步處理操作，但沒有與該執行緒關聯的事件組物件。
.

MessageId=0x245
Severity=Success
Facility=System
Language=Taiwanese
Windows Server 的設定不正確。
.

MessageId=0x246
Severity=Success
Facility=System
Language=Taiwanese
遇到不合法的字元。對於多位元組字元集而言，這包括後方沒有尾隨位元組的前導位元組。對於 Unicode 字元集而言，這包括字元 0xFFFF 和 0xFFFE。
.

MessageId=0x247
Severity=Success
Facility=System
Language=Taiwanese
在系統上安裝的 Unicode 字元集中未定義該 Unicode 字元。
.

MessageId=0x248
Severity=Success
Facility=System
Language=Taiwanese
無法在軟碟上建立分頁檔。
.

MessageId=0x249
Severity=Success
Facility=System
Language=Taiwanese
系統 BIOS 無法將系統中斷連線至裝置或該裝置所連接的匯流排。
.

MessageId=0x24A
Severity=Success
Facility=System
Language=Taiwanese
此操作僅允許在網域的主網域控制站上執行。
.

MessageId=0x24B
Severity=Success
Facility=System
Language=Taiwanese
嘗試取得突變體，但這麼做會超過其計數上限。
.

MessageId=0x24C
Severity=Success
Facility=System
Language=Taiwanese
已存取一個磁碟區，但該磁碟區所需的檔案系統驅動程式尚未載入。
.

MessageId=0x24D
Severity=Success
Facility=System
Language=Taiwanese
登錄無法載入 Hive（檔案）：%hs 或其記錄或替代檔案。它已損毀、不存在或無法寫入。
.

MessageId=0x24E
Severity=Success
Facility=System
Language=Taiwanese
處理 DebugActiveProcess API 要求時發生未預期的失敗。您可以選擇「確定」以終止處理程序，或選擇「取消」以忽略該錯誤。
.

MessageId=0x24F
Severity=Success
Facility=System
Language=Taiwanese
%hs 系統處理程序意外終止，狀態為 0x%08x (0x%08x 0x%08x)。系統已關機。
.

MessageId=0x250
Severity=Success
Facility=System
Language=Taiwanese
TDI 用戶端無法處理指示期間收到的資料。
.

MessageId=0x251
Severity=Success
Facility=System
Language=Taiwanese
NTVDM 發生硬錯誤。
.

MessageId=0x252
Severity=Success
Facility=System
Language=Taiwanese
驅動程式 %hs 無法在分配的時間內完成已取消的 I/O 要求。
.

MessageId=0x253
Severity=Success
Facility=System
Language=Taiwanese
嘗試回覆 LPC 訊息，但訊息中用戶端 ID 所指定的執行緒並未等候該訊息。
.

MessageId=0x254
Severity=Success
Facility=System
Language=Taiwanese
LiberNT 無法為檔案 %hs 儲存所有資料。資料已經遺失。這個錯誤可能是因為您的電腦硬體或網路連線故障所造成的。請嘗試將這個檔案儲存到其他位置。
.

MessageId=0x255
Severity=Success
Facility=System
Language=Taiwanese
在用戶端/伺服器共用記憶體視窗中傳遞給伺服器的參數無效。放置在共用記憶體視窗中的資料可能太多。
.

MessageId=0x256
Severity=Success
Facility=System
Language=Taiwanese
該資料流不是微資料流。
.

MessageId=0x257
Severity=Success
Facility=System
Language=Taiwanese
此要求必須由堆疊溢位程式碼處理。
.

MessageId=0x258
Severity=Success
Facility=System
Language=Taiwanese
內部 OFS 狀態碼，指出如何處理配置作業。在移動包含的 onode 之後重試，或將範圍資料流轉換為大型資料流。
.

MessageId=0x259
Severity=Success
Facility=System
Language=Taiwanese
嘗試尋找物件時，在磁碟區上找到依 ID 相符的物件，但它超出用於此作業的控制代碼範圍。
.

MessageId=0x25A
Severity=Success
Facility=System
Language=Taiwanese
必須擴增貯體陣列。請在擴增之後重試交易。
.

MessageId=0x25B
Severity=Success
Facility=System
Language=Taiwanese
使用者/核心封送處理緩衝區已溢位。
.

MessageId=0x25C
Severity=Success
Facility=System
Language=Taiwanese
提供的變體結構包含無效資料。
.

MessageId=0x25D
Severity=Success
Facility=System
Language=Taiwanese
指定的緩衝區包含格式錯誤的資料。
.

MessageId=0x25E
Severity=Success
Facility=System
Language=Taiwanese
嘗試產生安全性稽核失敗。
.

MessageId=0x25F
Severity=Success
Facility=System
Language=Taiwanese
目前的處理程序先前未設定計時器解析度。
.

MessageId=0x260
Severity=Success
Facility=System
Language=Taiwanese
帳戶資訊不足，無法讓您登入。
.

MessageId=0x261
Severity=Success
Facility=System
Language=Taiwanese
動態連結程式庫 %hs 撰寫不正確。堆疊指標處於不一致的狀態。進入點應宣告為 WINAPI 或 STDCALL。選取「是」使 DLL 載入失敗。選取「否」繼續執行。選取「否」可能會導致應用程式無法正確運作。
.

MessageId=0x262
Severity=Success
Facility=System
Language=Taiwanese
%hs 服務撰寫不正確。堆疊指標處於不一致的狀態。回呼進入點應宣告為 WINAPI 或 STDCALL。選取「確定」將使服務繼續運作。不過，服務處理程序可能無法正確運作。
.

MessageId=0x263
Severity=Success
Facility=System
Language=Taiwanese
與網路上的另一個系統發生 IP 位址衝突
.

MessageId=0x264
Severity=Success
Facility=System
Language=Taiwanese
與網路上的另一個系統發生 IP 位址衝突
.

MessageId=0x265
Severity=Success
Facility=System
Language=Taiwanese
系統已達到登錄系統部分允許的最大大小。其他的儲存要求將會被忽略。
.

MessageId=0x266
Severity=Success
Facility=System
Language=Taiwanese
當沒有使用中的回呼時，無法執行回呼傳回系統服務。
.

MessageId=0x267
Severity=Success
Facility=System
Language=Taiwanese
提供的密碼太短，不符合您使用者帳戶的原則。請選擇較長的密碼。
.

MessageId=0x268
Severity=Success
Facility=System
Language=Taiwanese
您的使用者帳戶原則不允許您過於頻繁地變更密碼。這是為了防止使用者改回熟悉但可能已被發現的密碼。如果您覺得您的密碼已遭洩漏，請立即連絡您的系統管理員以指派新密碼。
.

MessageId=0x269
Severity=Success
Facility=System
Language=Taiwanese
您已嘗試將密碼變更為過去曾使用過的密碼。您的使用者帳戶原則不允許這樣做。請選取您先前未使用過的密碼。
.

MessageId=0x26A
Severity=Success
Facility=System
Language=Taiwanese
不支援指定的壓縮格式。
.

MessageId=0x26B
Severity=Success
Facility=System
Language=Taiwanese
指定的硬體設定檔組態無效。
.

MessageId=0x26C
Severity=Success
Facility=System
Language=Taiwanese
指定的隨插即用登錄裝置路徑無效。
.

MessageId=0x26D
Severity=Success
Facility=System
Language=Taiwanese
指定的配額清單內部與其描述元不一致。
.

MessageId=0x26E
Severity=Success
Facility=System
Language=Taiwanese
此 Windows 安裝的評估期間已過期。此系統將在 1 小時後關機。若要還原對此 Windows 安裝的存取權，請使用此產品的授權散發版本升級此安裝。
.

MessageId=0x26F
Severity=Success
Facility=System
Language=Taiwanese
系統 DLL %hs 在記憶體中重新定位。應用程式將無法正常執行。發生重新定位是因為 DLL %hs 佔用了保留給 LiberNT 系統 DLL 的位址範圍。應連絡提供該 DLL 的廠商以取得新的 DLL。
.

MessageId=0x270
Severity=Success
Facility=System
Language=Taiwanese
應用程式初始化失敗，因為視窗工作站正在關閉。
.

MessageId=0x271
Severity=Success
Facility=System
Language=Taiwanese
驗證程序需要繼續進行下一個步驟。
.

MessageId=0x272
Severity=Success
Facility=System
Language=Taiwanese
目前的索引列舉沒有其他相符項目。
.

MessageId=0x273
Severity=Success
Facility=System
Language=Taiwanese
因為發生衝突，無法將範圍新增至範圍清單。
.

MessageId=0x274
Severity=Success
Facility=System
Language=Taiwanese
伺服器處理程序正在與用戶端所需不同的 SID 下執行。
.

MessageId=0x275
Severity=Success
Facility=System
Language=Taiwanese
無法啟用標記為僅用於拒絕的群組。
.

MessageId=0x276
Severity=Success
Facility=System
Language=Taiwanese
多個浮點錯誤。
.

MessageId=0x277
Severity=Success
Facility=System
Language=Taiwanese
多個浮點設陷。
.

MessageId=0x278
Severity=Success
Facility=System
Language=Taiwanese
不支援要求的介面。
.

MessageId=0x279
Severity=Success
Facility=System
Language=Taiwanese
驅動程式 %hs 不支援待命模式。更新此驅動程式可能會讓系統進入待命模式。
.

MessageId=0x27A
Severity=Success
Facility=System
Language=Taiwanese
系統檔案 %1 已損毀並已被取代。
.

MessageId=0x27B
Severity=Success
Facility=System
Language=Taiwanese
您的系統虛擬記憶體不足。LiberNT 正在增加虛擬記憶體分頁檔的大小。在此過程中，部分應用程式的記憶體要求可能會遭到拒絕。如需詳細資訊，請參閱「說明」。
.

MessageId=0x27C
Severity=Success
Facility=System
Language=Taiwanese
已移除某個裝置，因此必須重新啟動列舉。
.

MessageId=0x27D
Severity=Success
Facility=System
Language=Taiwanese
系統映像 %s 未正確簽署。該檔案已取代為已簽署的檔案。系統已關機。
.

MessageId=0x27E
Severity=Success
Facility=System
Language=Taiwanese
如果不重新啟動，裝置將無法啟動。
.

MessageId=0x27F
Severity=Success
Facility=System
Language=Taiwanese
電源不足，無法完成要求的操作。
.

MessageId=0x281
Severity=Success
Facility=System
Language=Taiwanese
系統正在關機中。
.

MessageId=0x282
Severity=Success
Facility=System
Language=Taiwanese
嘗試移除處理程序的 DebugPort，但該處理程序尚未關聯連接埠。
.

MessageId=0x283
Severity=Success
Facility=System
Language=Taiwanese
此版本的 LiberNT 與目錄樹系、網域或網域控制站的行為版本不相容。
.

MessageId=0x284
Severity=Success
Facility=System
Language=Taiwanese
在範圍清單中找不到指定的範圍。
.

MessageId=0x286
Severity=Success
Facility=System
Language=Taiwanese
因為系統正在開機進入安全模式，所以未載入該驅動程式。
.

MessageId=0x287
Severity=Success
Facility=System
Language=Taiwanese
因為驅動程式初始化呼叫失敗，所以未載入該驅動程式。
.

MessageId=0x288
Severity=Success
Facility=System
Language=Taiwanese
\"%hs\" 在套用電源或讀取裝置設定時發生錯誤。這可能是您的硬體故障或連線不良所導致。
.

MessageId=0x289
Severity=Success
Facility=System
Language=Taiwanese
建立作業失敗，因為名稱包含至少一個掛接點，該掛接點會解析為未連結指定裝置物件的磁碟區。
.

MessageId=0x28A
Severity=Success
Facility=System
Language=Taiwanese
裝置物件參數不是有效的裝置物件，或未連結至檔案名稱所指定的磁碟區。
.

MessageId=0x28B
Severity=Success
Facility=System
Language=Taiwanese
發生電腦檢查錯誤。請查看系統事件記錄檔以取得其他資訊。
.

MessageId=0x28C
Severity=Success
Facility=System
Language=Taiwanese
處理驅動程式資料庫時發生錯誤 [%2]。
.

MessageId=0x28D
Severity=Success
Facility=System
Language=Taiwanese
系統登錄區大小已超過其限制。
.

MessageId=0x28E
Severity=Success
Facility=System
Language=Taiwanese
無法載入驅動程式，因為記憶體中仍有舊版的驅動程式。
.

MessageId=0x28F
Severity=Success
Facility=System
Language=Taiwanese
磁碟區陰影複製服務正在為磁碟區 %hs 準備休眠，請稍候。
.

MessageId=0x290
Severity=Success
Facility=System
Language=Taiwanese
系統休眠失敗（錯誤碼為 %hs）。在重新啟動系統之前，休眠將會停用。
.

MessageId=0x299
Severity=Success
Facility=System
Language=Taiwanese
由於檔案系統限制，無法完成要求的操作。
.

MessageId=0x29C
Severity=Success
Facility=System
Language=Taiwanese
發生判斷提示失敗。
.

MessageId=0x29D
Severity=Success
Facility=System
Language=Taiwanese
ACPI 子系統發生錯誤。
.

MessageId=0x29E
Severity=Success
Facility=System
Language=Taiwanese
WOW 判斷提示錯誤。
.

MessageId=0x29F
Severity=Success
Facility=System
Language=Taiwanese
系統 BIOS MPS 表格中遺漏某個裝置。將不會使用此裝置。請連絡您的系統廠商以取得系統 BIOS 更新。
.

MessageId=0x2A0
Severity=Success
Facility=System
Language=Taiwanese
轉譯器無法轉譯資源。
.

MessageId=0x2A1
Severity=Success
Facility=System
Language=Taiwanese
IRQ 轉譯器無法轉譯資源。
.

MessageId=0x2A2
Severity=Success
Facility=System
Language=Taiwanese
驅動程式 %2 傳回子裝置（%3）的無效識別碼。
.

MessageId=0x2A3
Severity=Success
Facility=System
Language=Taiwanese
系統偵錯工具已被中斷喚醒。
.

MessageId=0x2A4
Severity=Success
Facility=System
Language=Taiwanese
因要求的操作，物件的控制代碼已自動關閉。
.

MessageId=0x2A5
Severity=Success
Facility=System
Language=Taiwanese
指定的存取控制清單（ACL）包含的資訊超出預期。
.

MessageId=0x2A6
Severity=Success
Facility=System
Language=Taiwanese
此警告層級狀態表示登錄子樹狀目錄的交易狀態已經存在，但先前已中止交易認可。尚未完成認可，但也尚未回復（因此若需要仍可予以認可）。
.

MessageId=0x2A7
Severity=Success
Facility=System
Language=Taiwanese
媒體可能已變更。
.

MessageId=0x2A8
Severity=Success
Facility=System
Language=Taiwanese
在將全域識別碼 (GUID) 轉譯為 Windows 安全性識別碼 (SID) 的過程中，找不到系統管理員定義的 GUID 首碼。已改用替代首碼，這不會危害系統安全性。不過，這可能會提供比預期更嚴格的存取限制。
.

MessageId=0x2A9
Severity=Success
Facility=System
Language=Taiwanese
建立作業在到達符號連結後已停止。
.

MessageId=0x2AA
Severity=Success
Facility=System
Language=Taiwanese
已執行長距離跳躍。
.

MessageId=0x2AB
Severity=Success
Facility=System
Language=Taiwanese
隨插即用查詢作業未成功。
.

MessageId=0x2AC
Severity=Success
Facility=System
Language=Taiwanese
已執行框架合併。
.

MessageId=0x2AD
Severity=Success
Facility=System
Language=Taiwanese
登錄區 (檔案): %hs 已損毀，並已復原。部分資料可能已遺失。
.

MessageId=0x2AE
Severity=Success
Facility=System
Language=Taiwanese
應用程式正嘗試從模組 %hs 執行可執行程式碼。這可能不安全。已有替代項目 %hs 可用。應用程式是否應使用安全模組 %hs？
.

MessageId=0x2AF
Severity=Success
Facility=System
Language=Taiwanese
應用程式正在從模組 %hs 載入可執行程式碼。這是安全的，但可能與先前的作業系統版本不相容。已有替代項目 %hs 可用。應用程式是否應使用安全模組 %hs？
.

MessageId=0x2B0
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具未處理例外狀況。
.

MessageId=0x2B1
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具將於稍後回覆。
.

MessageId=0x2B2
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具無法提供控制代碼。
.

MessageId=0x2B3
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具已終止執行緒。
.

MessageId=0x2B4
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具已終止處理程序。
.

MessageId=0x2B5
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具收到 Control+C。
.

MessageId=0x2B6
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具在收到 Control+C 時列印了例外狀況。
.

MessageId=0x2B7
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具收到 RIP 例外狀況。
.

MessageId=0x2B8
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具收到 Control+Break。
.

MessageId=0x2B9
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具命令通訊例外狀況。
.

MessageId=0x2BA
Severity=Success
Facility=System
Language=Taiwanese
嘗試建立物件，但物件名稱已存在。
.

MessageId=0x2BB
Severity=Success
Facility=System
Language=Taiwanese
執行緒在暫停時發生執行緒終止。已繼續該執行緒，並進行終止。
.

MessageId=0x2BC
Severity=Success
Facility=System
Language=Taiwanese
映像檔無法對應到映像檔中指定的位址。必須對此映像執行本機修正。
.

MessageId=0x2BD
Severity=Success
Facility=System
Language=Taiwanese
此資訊層級狀態表示指定的登錄子樹交易狀態尚未存在，必須加以建立。
.

MessageId=0x2BE
Severity=Success
Facility=System
Language=Taiwanese
虛擬 DOS 機器 (VDM) 正在載入、卸載或移動 MS-DOS 或 Win16 程式區段映像。系統已引發例外狀況，讓偵錯工具可以在這些 16 位元區段內載入、卸載或追蹤符號與中斷點。
.

MessageId=0x2BF
Severity=Success
Facility=System
Language=Taiwanese
處理程序無法切換到啟動目前目錄 %hs。請選取「確定」將目前目錄設為 %hs，或選取「取消」結束。
.

MessageId=0x2C0
Severity=Success
Facility=System
Language=Taiwanese
為了滿足讀取要求，NT 容錯檔案系統已成功從備援複本讀取要求的資料。發生此情況是因為檔案系統在容錯磁碟區的某個成員上發生失敗，但無法重新指派裝置的失敗區域。
.

MessageId=0x2C1
Severity=Success
Facility=System
Language=Taiwanese
為了滿足寫入要求，NT 容錯檔案系統已成功寫入資訊的備援複本。發生此情況是因為檔案系統在容錯磁碟區的某個成員上發生失敗，但無法重新指派裝置的失敗區域。
.

MessageId=0x2C2
Severity=Success
Facility=System
Language=Taiwanese
映像檔案 %hs 有效，但適用於不同於目前電腦的電腦類型。請選取「確定」繼續，或選取「取消」使 DLL 載入失敗。
.

MessageId=0x2C3
Severity=Success
Facility=System
Language=Taiwanese
網路傳輸向其用戶端傳回了部分資料。其餘資料將於稍後傳送。
.

MessageId=0x2C4
Severity=Success
Facility=System
Language=Taiwanese
網路傳輸向其用戶端傳回了由遠端系統標記為緊急的資料。
.

MessageId=0x2C5
Severity=Success
Facility=System
Language=Taiwanese
網路傳輸向其用戶端傳回了部分資料，且此資料由遠端系統標記為緊急。其餘資料將於稍後傳送。
.

MessageId=0x2C6
Severity=Success
Facility=System
Language=Taiwanese
TDI 指示已成功完成。
.

MessageId=0x2C7
Severity=Success
Facility=System
Language=Taiwanese
TDI 指示已進入擱置狀態。
.

MessageId=0x2C8
Severity=Success
Facility=System
Language=Taiwanese
正在檢查 %wZ 上的檔案系統。
.

MessageId=0x2CA
Severity=Success
Facility=System
Language=Taiwanese
指定的登錄機碼由預先定義的控制代碼所參考。
.

MessageId=0x2CB
Severity=Success
Facility=System
Language=Taiwanese
已將鎖定分頁的分頁保護變更為「無法存取」，且該分頁已從記憶體與處理程序中解除鎖定。
.

MessageId=0x2CD
Severity=Success
Facility=System
Language=Taiwanese
要鎖定的其中一個分頁已經被鎖定。
.

MessageId=0x2D0
Severity=Success
Facility=System
Language=Taiwanese
映像檔 %hs 有效，但適用於與目前電腦不同的電腦類型。
.

MessageId=0x2D1
Severity=Success
Facility=System
Language=Taiwanese
已執行讓出執行作業，但沒有可執行的執行緒。
.

MessageId=0x2D2
Severity=Success
Facility=System
Language=Taiwanese
已忽略計時器 API 的可繼續旗標。
.

MessageId=0x2D3
Severity=Success
Facility=System
Language=Taiwanese
仲裁器已將這些資源的仲裁延後至其父系。
.

MessageId=0x2D4
Severity=Success
Facility=System
Language=Taiwanese
裝置 "%hs" 在其插槽中偵測到 CardBus 卡，但此系統上的韌體並未設定為允許 CardBus 控制器在 CardBus 模式下執行。作業系統目前在此控制器上僅接受 16 位元 (R2) PC 卡。
.

MessageId=0x2D5
Severity=Success
Facility=System
Language=Taiwanese
此多處理器系統中的 CPU 修訂層級並非完全相同。為了使用所有處理器，作業系統會將自身限制為僅使用系統中功能最弱的處理器特性。若此系統發生問題，請聯絡 CPU 製造商，確認是否支援此種處理器混用。
.

MessageId=0x2D6
Severity=Success
Facility=System
Language=Taiwanese
系統已進入休眠狀態。
.

MessageId=0x2D7
Severity=Success
Facility=System
Language=Taiwanese
系統已從休眠狀態恢復。
.

MessageId=0x2D8
Severity=Success
Facility=System
Language=Taiwanese
LiberNT 偵測到系統韌體 (BIOS) 已更新 [先前的韌體日期 = %2，目前的韌體日期 %3]。
.

MessageId=0x2D9
Severity=Success
Facility=System
Language=Taiwanese
某個裝置驅動程式正在洩漏已鎖定的 I/O 分頁，導致系統效能下降。系統已自動啟用追蹤程式碼，以嘗試找出問題來源。
.

MessageId=0x2DA
Severity=Success
Facility=System
Language=Taiwanese
系統已喚醒
.

MessageId=0x2E4
Severity=Success
Facility=System
Language=Taiwanese
要求的操作需要提高權限。
.

MessageId=0x2E5
Severity=Success
Facility=System
Language=Taiwanese
由於檔案名稱解析為符號連結，物件管理員應執行重新剖析。
.

MessageId=0x2E6
Severity=Success
Facility=System
Language=Taiwanese
在機會鎖中斷進行期間，開啟/建立作業已完成。
.

MessageId=0x2E7
Severity=Success
Facility=System
Language=Taiwanese
檔案系統已掛載新的磁碟區。
.

MessageId=0x2E8
Severity=Success
Facility=System
Language=Taiwanese
此成功層級狀態表示登錄子樹狀目錄已存在交易狀態，但先前曾中止交易認可。現在已完成認可。
.

MessageId=0x2E9
Severity=Success
Facility=System
Language=Taiwanese
這表示由於關閉了發出變更通知要求的控制代碼，變更通知要求已完成。
.

MessageId=0x2EA
Severity=Success
Facility=System
Language=Taiwanese
曾嘗試在主要傳輸上連線到遠端伺服器 %hs，但連線失敗。電腦能夠透過次要傳輸連線。
.

MessageId=0x2EB
Severity=Success
Facility=System
Language=Taiwanese
分頁錯誤為轉換錯誤。
.

MessageId=0x2EC
Severity=Success
Facility=System
Language=Taiwanese
分頁錯誤為要求歸零錯誤。
.

MessageId=0x2ED
Severity=Success
Facility=System
Language=Taiwanese
分頁錯誤為要求歸零錯誤。
.

MessageId=0x2EE
Severity=Success
Facility=System
Language=Taiwanese
分頁錯誤為要求歸零錯誤。
.

MessageId=0x2EF
Severity=Success
Facility=System
Language=Taiwanese
已透過從次要儲存裝置讀取來處理分頁錯誤。
.

MessageId=0x2F0
Severity=Success
Facility=System
Language=Taiwanese
作業期間快取分頁已鎖定。
.

MessageId=0x2F1
Severity=Success
Facility=System
Language=Taiwanese
分頁檔中存在損毀傾印。
.

MessageId=0x2F2
Severity=Success
Facility=System
Language=Taiwanese
指定的緩衝區全為零。
.

MessageId=0x2F3
Severity=Success
Facility=System
Language=Taiwanese
由於檔案名稱解析為符號連結，物件管理員應執行重新剖析。
.

MessageId=0x2F4
Severity=Success
Facility=System
Language=Taiwanese
裝置已成功完成查詢停止，且其資源需求已變更。
.

MessageId=0x2F5
Severity=Success
Facility=System
Language=Taiwanese
轉譯器已將這些資源轉譯至全域空間，不應再執行進一步的轉譯。
.

MessageId=0x2F6
Severity=Success
Facility=System
Language=Taiwanese
正在終止的處理程序沒有要終止的執行緒。
.

MessageId=0x2F7
Severity=Success
Facility=System
Language=Taiwanese
指定的處理程序不是工作的一部分。
.

MessageId=0x2F8
Severity=Success
Facility=System
Language=Taiwanese
指定的處理程序是工作的一部分。
.

MessageId=0x2F9
Severity=Success
Facility=System
Language=Taiwanese
系統現在已準備好進入休眠。
.

MessageId=0x2FA
Severity=Success
Facility=System
Language=Taiwanese
檔案系統或檔案系統篩選器驅動程式已成功完成 FsFilter 作業。
.

MessageId=0x2FB
Severity=Success
Facility=System
Language=Taiwanese
指定的中斷向量已連線。
.

MessageId=0x2FC
Severity=Success
Facility=System
Language=Taiwanese
指定的中斷向量仍處於連線狀態。
.

MessageId=0x2FD
Severity=Success
Facility=System
Language=Taiwanese
作業因等待機會鎖而遭到封鎖。
.

MessageId=0x2FE
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具已處理例外狀況。
.

MessageId=0x2FF
Severity=Success
Facility=System
Language=Taiwanese
偵錯工具已繼續
.

MessageId=0x300
Severity=Success
Facility=System
Language=Taiwanese
使用者模式回呼中發生例外狀況，應該移除核心回呼框架。
.

MessageId=0x301
Severity=Success
Facility=System
Language=Taiwanese
已對此磁碟區停用壓縮。
.

MessageId=0x302
Severity=Success
Facility=System
Language=Taiwanese
資料提供者無法在結果集中向後擷取。
.

MessageId=0x303
Severity=Success
Facility=System
Language=Taiwanese
資料提供者無法在結果集中向後捲動。
.

MessageId=0x304
Severity=Success
Facility=System
Language=Taiwanese
資料提供者要求在要求更多資料之前，先釋放先前擷取的資料。
.

MessageId=0x305
Severity=Success
Facility=System
Language=Taiwanese
資料提供者無法解譯在存取子中為資料行繫結所設定的旗標。
.

MessageId=0x306
Severity=Success
Facility=System
Language=Taiwanese
處理要求時發生一個或多個錯誤。
.

MessageId=0x307
Severity=Success
Facility=System
Language=Taiwanese
該實作無法執行此要求。
.

MessageId=0x308
Severity=Success
Facility=System
Language=Taiwanese
根據元件執行個體的狀態，元件的用戶端所要求的作業無效。
.

MessageId=0x309
Severity=Success
Facility=System
Language=Taiwanese
無法剖析版本號碼。
.

MessageId=0x30A
Severity=Success
Facility=System
Language=Taiwanese
反覆運算器的起始位置無效。
.

MessageId=0x3E2
Severity=Success
Facility=System
Language=Taiwanese
拒絕存取延伸屬性。
.

MessageId=0x3E3
Severity=Success
Facility=System
Language=Taiwanese
因為執行緒結束或應用程式要求，所以已中止 I/O 作業。
.

MessageId=0x3E4
Severity=Success
Facility=System
Language=Taiwanese
重疊的 I/O 事件不是處於通知狀態。
.

MessageId=0x3E5
Severity=Success
Facility=System
Language=Taiwanese
重疊的 I/O 操作正在進行中。
.

MessageId=0x3E6
Severity=Success
Facility=System
Language=Taiwanese
記憶體位置存取無效。
.

MessageId=0x3E7
Severity=Success
Facility=System
Language=Taiwanese
執行頁內操作時發生錯誤。
.

MessageId=0x3E9
Severity=Success
Facility=System
Language=Taiwanese
遞迴太深；堆疊溢位。
.

MessageId=0x3EA
Severity=Success
Facility=System
Language=Taiwanese
視窗無法對送出的訊息採取動作。
.

MessageId=0x3EB
Severity=Success
Facility=System
Language=Taiwanese
無法完成此功能。
.

MessageId=0x3EC
Severity=Success
Facility=System
Language=Taiwanese
無效的旗標。
.

MessageId=0x3ED
Severity=Success
Facility=System
Language=Taiwanese
磁碟區未包含可辨識的檔案系統。請確定已載入所有必要的檔案系統驅動程式，且磁碟區未損毀。
.

MessageId=0x3EE
Severity=Success
Facility=System
Language=Taiwanese
檔案所在的磁碟區已在外部變更，因此開啟的檔案不再有效。
.

MessageId=0x3EF
Severity=Success
Facility=System
Language=Taiwanese
無法在全螢幕模式下執行要求的操作。
.

MessageId=0x3F0
Severity=Success
Facility=System
Language=Taiwanese
嘗試參考不存在的權杖。
.

MessageId=0x3F1
Severity=Success
Facility=System
Language=Taiwanese
設定登錄資料庫已損毀。
.

MessageId=0x3F2
Severity=Success
Facility=System
Language=Taiwanese
設定登錄機碼無效。
.

MessageId=0x3F3
Severity=Success
Facility=System
Language=Taiwanese
無法開啟組態登錄機碼。
.

MessageId=0x3F4
Severity=Success
Facility=System
Language=Taiwanese
無法讀取組態登錄機碼。
.

MessageId=0x3F5
Severity=Success
Facility=System
Language=Taiwanese
無法寫入組態登錄機碼。
.

MessageId=0x3F6
Severity=Success
Facility=System
Language=Taiwanese
必須使用記錄檔或替代複本來復原登錄資料庫中的其中一個檔案。復原成功。
.

MessageId=0x3F7
Severity=Success
Facility=System
Language=Taiwanese
登錄已損毀。包含登錄資料的其中一個檔案結構已損毀，或該檔案的系統記憶體映像已損毀，或因為替代複本或記錄檔不存在或已損毀而無法復原該檔案。
.

MessageId=0x3F8
Severity=Success
Facility=System
Language=Taiwanese
登錄起始的 I/O 作業失敗且無法復原。登錄無法讀入、寫出或清除包含登錄系統映像的其中一個檔案。
.

MessageId=0x3F9
Severity=Success
Facility=System
Language=Taiwanese
系統已嘗試將檔案載入或還原到登錄中，但指定的檔案不是登錄檔案格式。
.

MessageId=0x3FA
Severity=Success
Facility=System
Language=Taiwanese
嘗試對已標記為刪除的登錄機碼進行不合法的操作。
.

MessageId=0x3FB
Severity=Success
Facility=System
Language=Taiwanese
系統無法在登錄記錄檔中配置所需的空間。
.

MessageId=0x3FC
Severity=Success
Facility=System
Language=Taiwanese
無法在已經有子機碼或值的登錄機碼中建立符號連結。
.

MessageId=0x3FD
Severity=Success
Facility=System
Language=Taiwanese
無法在變動父機碼下建立穩定的子機碼。
.

MessageId=0x3FE
Severity=Success
Facility=System
Language=Taiwanese
通知變更要求正在完成，且資訊未在呼叫端的緩衝區中傳回。呼叫端現在必須列舉檔案以尋找變更。
.

MessageId=0x41B
Severity=Success
Facility=System
Language=Taiwanese
已將停止控制傳送給其他正在執行的服務所相依的服務。
.

MessageId=0x41C
Severity=Success
Facility=System
Language=Taiwanese
要求的控制對此服務無效。
.

MessageId=0x41D
Severity=Success
Facility=System
Language=Taiwanese
服務並未及時回應啟動或控制要求。
.

MessageId=0x41E
Severity=Success
Facility=System
Language=Taiwanese
無法為服務建立執行緒。
.

MessageId=0x41F
Severity=Success
Facility=System
Language=Taiwanese
服務資料庫已鎖定。
.

MessageId=0x420
Severity=Success
Facility=System
Language=Taiwanese
服務的執行個體已經在執行。
.

MessageId=0x421
Severity=Success
Facility=System
Language=Taiwanese
帳戶名稱無效或不存在，或指定帳戶名稱的密碼無效。
.

MessageId=0x422
Severity=Success
Facility=System
Language=Taiwanese
無法啟動服務，可能是因為已停用，或因為沒有任何已啟用的裝置與其關聯。
.

MessageId=0x423
Severity=Success
Facility=System
Language=Taiwanese
指定了循環服務相依性。
.

MessageId=0x424
Severity=Success
Facility=System
Language=Taiwanese
指定的服務不存在為已安裝的服務。
.

MessageId=0x425
Severity=Success
Facility=System
Language=Taiwanese
服務此時無法接受控制訊息。
.

MessageId=0x426
Severity=Success
Facility=System
Language=Taiwanese
尚未啟動服務。
.

MessageId=0x427
Severity=Success
Facility=System
Language=Taiwanese
服務處理程序無法連線至服務控制站。
.

MessageId=0x428
Severity=Success
Facility=System
Language=Taiwanese
處理控制要求時，服務發生例外狀況。
.

MessageId=0x429
Severity=Success
Facility=System
Language=Taiwanese
指定的資料庫不存在。
.

MessageId=0x42A
Severity=Success
Facility=System
Language=Taiwanese
服務傳回了服務特定的錯誤碼。
.

MessageId=0x42B
Severity=Success
Facility=System
Language=Taiwanese
處理程序意外終止。
.

MessageId=0x42C
Severity=Success
Facility=System
Language=Taiwanese
相依服務或群組無法啟動。
.

MessageId=0x42D
Severity=Success
Facility=System
Language=Taiwanese
由於登入失敗，服務無法啟動。
.

MessageId=0x42E
Severity=Success
Facility=System
Language=Taiwanese
啟動後，服務停滯在擱置啟動的狀態。
.

MessageId=0x42F
Severity=Success
Facility=System
Language=Taiwanese
指定的服務資料庫鎖定無效。
.

MessageId=0x430
Severity=Success
Facility=System
Language=Taiwanese
指定的服務已標記為刪除。
.

MessageId=0x431
Severity=Success
Facility=System
Language=Taiwanese
指定的服務已經存在。
.

MessageId=0x432
Severity=Success
Facility=System
Language=Taiwanese
系統目前正使用上次的正確設定執行。
.

MessageId=0x433
Severity=Success
Facility=System
Language=Taiwanese
相依服務不存在或已標記為刪除。
.

MessageId=0x434
Severity=Success
Facility=System
Language=Taiwanese
目前的開機已被接受做為上次的正確控制組。
.

MessageId=0x435
Severity=Success
Facility=System
Language=Taiwanese
自上次開機後，尚未嘗試啟動這個服務。
.

MessageId=0x436
Severity=Success
Facility=System
Language=Taiwanese
這個名稱已經被使用作為服務名稱或服務顯示名稱。
.

MessageId=0x437
Severity=Success
Facility=System
Language=Taiwanese
指定給這個服務的帳戶不同於在相同處理程序中執行的其他服務所指定的帳戶。
.

MessageId=0x438
Severity=Success
Facility=System
Language=Taiwanese
失敗動作只能設定給 Win32 服務，不能設定給驅動程式。
.

MessageId=0x439
Severity=Success
Facility=System
Language=Taiwanese
這個服務與服務控制管理員在相同的處理程序中執行。因此，如果這個服務的處理程序意外終止，服務控制管理員將無法採取動作。
.

MessageId=0x43A
Severity=Success
Facility=System
Language=Taiwanese
尚未為這個服務設定復原程式。
.

MessageId=0x43B
Severity=Success
Facility=System
Language=Taiwanese
設定用來執行這個服務的可執行程式並未實作該服務。
.

MessageId=0x43C
Severity=Success
Facility=System
Language=Taiwanese
無法在安全模式下啟動這個服務。
.

MessageId=0x44C
Severity=Success
Facility=System
Language=Taiwanese
已到達磁帶的實體結尾。
.

MessageId=0x44D
Severity=Success
Facility=System
Language=Taiwanese
磁帶存取到達檔案標記。
.

MessageId=0x44E
Severity=Success
Facility=System
Language=Taiwanese
已到達磁帶或磁碟分割的開頭。
.

MessageId=0x44F
Severity=Success
Facility=System
Language=Taiwanese
磁帶存取到達一組檔案的結尾。
.

MessageId=0x450
Severity=Success
Facility=System
Language=Taiwanese
磁帶上沒有其他資料。
.

MessageId=0x451
Severity=Success
Facility=System
Language=Taiwanese
無法分割磁帶。
.

MessageId=0x452
Severity=Success
Facility=System
Language=Taiwanese
當存取多重磁碟區分割的新磁帶時，目前的區塊大小不正確。
.

MessageId=0x453
Severity=Success
Facility=System
Language=Taiwanese
載入磁帶時找不到磁帶磁碟分割資訊。
.

MessageId=0x454
Severity=Success
Facility=System
Language=Taiwanese
無法鎖定媒體退出機制。
.

MessageId=0x455
Severity=Success
Facility=System
Language=Taiwanese
無法卸載媒體。
.

MessageId=0x456
Severity=Success
Facility=System
Language=Taiwanese
磁碟機中的媒體可能已變更。
.

MessageId=0x457
Severity=Success
Facility=System
Language=Taiwanese
I/O 匯流排已重設。
.

MessageId=0x458
Severity=Success
Facility=System
Language=Taiwanese
磁碟機中沒有媒體。
.

MessageId=0x459
Severity=Success
Facility=System
Language=Taiwanese
在目標多位元組字碼頁中，沒有這個 Unicode 字元的對應。
.

MessageId=0x45A
Severity=Success
Facility=System
Language=Taiwanese
動態連結程式庫（DLL）初始化常式失敗。
.

MessageId=0x45B
Severity=Success
Facility=System
Language=Taiwanese
正在進行系統關機。
.

MessageId=0x45C
Severity=Success
Facility=System
Language=Taiwanese
無法中止系統關機，因為沒有正在進行中的關機。
.

MessageId=0x45D
Severity=Success
Facility=System
Language=Taiwanese
因為 I/O 裝置錯誤，無法執行該要求。
.

MessageId=0x45E
Severity=Success
Facility=System
Language=Taiwanese
沒有序列裝置成功初始化。序列驅動程式將會卸載。
.

MessageId=0x45F
Severity=Success
Facility=System
Language=Taiwanese
無法開啟與其他裝置共用中斷要求（IRQ）的裝置。至少已有一個使用該 IRQ 的其他裝置處於開啟狀態。
.

MessageId=0x460
Severity=Success
Facility=System
Language=Taiwanese
另一項對序列埠的寫入作業已完成序列 I/O 作業。（IOCTL_SERIAL_XOFF_COUNTER 已達零。）
.

MessageId=0x461
Severity=Success
Facility=System
Language=Taiwanese
因為逾時期間已過，所以序列 I/O 作業已完成。（IOCTL_SERIAL_XOFF_COUNTER 並未達零。）
.

MessageId=0x462
Severity=Success
Facility=System
Language=Taiwanese
在磁片上找不到 ID 位址標記。
.

MessageId=0x463
Severity=Success
Facility=System
Language=Taiwanese
磁片磁區 ID 欄位與磁片控制卡磁軌位址不符。
.

MessageId=0x464
Severity=Success
Facility=System
Language=Taiwanese
磁片控制卡回報了磁片驅動程式無法辨識的錯誤。
.

MessageId=0x465
Severity=Success
Facility=System
Language=Taiwanese
磁片控制卡在其暫存器中傳回不一致的結果。
.

MessageId=0x466
Severity=Success
Facility=System
Language=Taiwanese
存取硬碟時，即使在重試之後，重新校正作業仍失敗。
.

MessageId=0x467
Severity=Success
Facility=System
Language=Taiwanese
存取硬碟時，即使在重試之後，磁碟作業仍失敗。
.

MessageId=0x468
Severity=Success
Facility=System
Language=Taiwanese
存取硬碟時，需要重設磁碟控制卡，但連該作業也失敗。
.

MessageId=0x469
Severity=Success
Facility=System
Language=Taiwanese
已到達磁帶的實體結尾。
.

MessageId=0x46A
Severity=Success
Facility=System
Language=Taiwanese
沒有足夠的伺服器儲存空間可處理此命令。
.

MessageId=0x46B
Severity=Success
Facility=System
Language=Taiwanese
已偵測到潛在的死結狀況。
.

MessageId=0x46C
Severity=Success
Facility=System
Language=Taiwanese
指定的基底位址或檔案位移未正確對齊。
.

MessageId=0x474
Severity=Success
Facility=System
Language=Taiwanese
變更系統電源狀態的嘗試遭到另一個應用程式或驅動程式否決。
.

MessageId=0x475
Severity=Success
Facility=System
Language=Taiwanese
系統 BIOS 嘗試變更系統電源狀態失敗。
.

MessageId=0x476
Severity=Success
Facility=System
Language=Taiwanese
嘗試在檔案上建立超過檔案系統所支援數量的連結。
.

MessageId=0x47E
Severity=Success
Facility=System
Language=Taiwanese
指定的程式需要較新版本的 LiberNT。
.

MessageId=0x47F
Severity=Success
Facility=System
Language=Taiwanese
指定的程式不是 Windows 或 MS-DOS 程式。
.

MessageId=0x480
Severity=Success
Facility=System
Language=Taiwanese
無法啟動超過一個以上指定程式的執行個體。
.

MessageId=0x481
Severity=Success
Facility=System
Language=Taiwanese
指定的程式是針對較早版本的 LiberNT 所撰寫。
.

MessageId=0x482
Severity=Success
Facility=System
Language=Taiwanese
執行此應用程式所需的其中一個程式庫檔案已損毀。
.

MessageId=0x483
Severity=Success
Facility=System
Language=Taiwanese
沒有應用程式與此作業的指定檔案相關聯。
.

MessageId=0x484
Severity=Success
Facility=System
Language=Taiwanese
傳送命令至應用程式時發生錯誤。
.

MessageId=0x485
Severity=Success
Facility=System
Language=Taiwanese
找不到執行此應用程式所需的其中一個程式庫檔案。
.

MessageId=0x486
Severity=Success
Facility=System
Language=Taiwanese
目前的處理程序已用盡系統允許的所有視窗管理員物件控制代碼。
.

MessageId=0x487
Severity=Success
Facility=System
Language=Taiwanese
此訊息只能用於同步作業。
.

MessageId=0x488
Severity=Success
Facility=System
Language=Taiwanese
指出的來源項目沒有媒體。
.

MessageId=0x489
Severity=Success
Facility=System
Language=Taiwanese
指出的目標項目已包含媒體。
.

MessageId=0x48A
Severity=Success
Facility=System
Language=Taiwanese
指出的項目不存在。
.

MessageId=0x48B
Severity=Success
Facility=System
Language=Taiwanese
指出的項目屬於不存在的媒體匣。
.

MessageId=0x48C
Severity=Success
Facility=System
Language=Taiwanese
由於硬體錯誤，指出的裝置需要重新初始化。
.

MessageId=0x48D
Severity=Success
Facility=System
Language=Taiwanese
裝置指出必須先進行清潔，才能嘗試進一步的作業。
.

MessageId=0x48E
Severity=Success
Facility=System
Language=Taiwanese
裝置指出其艙門已開啟。
.

MessageId=0x48F
Severity=Success
Facility=System
Language=Taiwanese
裝置未連線。
.

MessageId=0x490
Severity=Success
Facility=System
Language=Taiwanese
找不到項目。
.

MessageId=0x491
Severity=Success
Facility=System
Language=Taiwanese
索引中沒有符合指定索引鍵的項目。
.

MessageId=0x492
Severity=Success
Facility=System
Language=Taiwanese
物件上不存在指定的內容集。
.

MessageId=0x493
Severity=Success
Facility=System
Language=Taiwanese
傳遞到 GetMouseMovePointsEx 的點不在緩衝區中。
.

MessageId=0x494
Severity=Success
Facility=System
Language=Taiwanese
追蹤（工作站）服務沒有執行。
.

MessageId=0x495
Severity=Success
Facility=System
Language=Taiwanese
找不到磁碟區 ID。
.

MessageId=0x497
Severity=Success
Facility=System
Language=Taiwanese
無法移除要被取代的檔案。
.

MessageId=0x498
Severity=Success
Facility=System
Language=Taiwanese
無法將取代檔案移至要被取代的檔案。要被取代的檔案仍保留其原始名稱。
.

MessageId=0x499
Severity=Success
Facility=System
Language=Taiwanese
無法將取代檔案移至要被取代的檔案。要被取代的檔案已使用備份名稱重新命名。
.

MessageId=0x49A
Severity=Success
Facility=System
Language=Taiwanese
正在刪除磁碟區變更日誌。
.

MessageId=0x49B
Severity=Success
Facility=System
Language=Taiwanese
磁碟區變更日誌不在使用中。
.

MessageId=0x49C
Severity=Success
Facility=System
Language=Taiwanese
已找到一個檔案，但可能不是正確的檔案。
.

MessageId=0x49D
Severity=Success
Facility=System
Language=Taiwanese
日誌項目已從日誌中刪除。
.

MessageId=0x4B0
Severity=Success
Facility=System
Language=Taiwanese
指定的裝置名稱無效。
.

MessageId=0x4B1
Severity=Success
Facility=System
Language=Taiwanese
裝置目前並未連線，但它是已記住的連線。
.

MessageId=0x4B2
Severity=Success
Facility=System
Language=Taiwanese
本機裝置名稱已有到另一個網路資源的已記住連線。
.

MessageId=0x4B3
Severity=Success
Facility=System
Language=Taiwanese
網路路徑輸入不正確、不存在，或網路提供者目前無法使用。請嘗試重新輸入路徑或連絡您的網路系統管理員。
.

MessageId=0x4B4
Severity=Success
Facility=System
Language=Taiwanese
指定的網路提供者名稱無效。
.

MessageId=0x4B5
Severity=Success
Facility=System
Language=Taiwanese
無法開啟網路連線設定檔。
.

MessageId=0x4B6
Severity=Success
Facility=System
Language=Taiwanese
網路連線設定檔已損毀。
.

MessageId=0x4B7
Severity=Success
Facility=System
Language=Taiwanese
無法列舉非容器。
.

MessageId=0x4B8
Severity=Success
Facility=System
Language=Taiwanese
發生擴充錯誤。
.

MessageId=0x4B9
Severity=Success
Facility=System
Language=Taiwanese
指定的群組名稱格式無效。
.

MessageId=0x4BA
Severity=Success
Facility=System
Language=Taiwanese
指定的電腦名稱格式無效。
.

MessageId=0x4BB
Severity=Success
Facility=System
Language=Taiwanese
指定的事件名稱格式無效。
.

MessageId=0x4BC
Severity=Success
Facility=System
Language=Taiwanese
指定的網域名稱格式無效。
.

MessageId=0x4BD
Severity=Success
Facility=System
Language=Taiwanese
指定的服務名稱格式無效。
.

MessageId=0x4BE
Severity=Success
Facility=System
Language=Taiwanese
指定的網路名稱格式無效。
.

MessageId=0x4BF
Severity=Success
Facility=System
Language=Taiwanese
指定的共用名稱格式無效。
.

MessageId=0x4C0
Severity=Success
Facility=System
Language=Taiwanese
指定的密碼格式無效。
.

MessageId=0x4C1
Severity=Success
Facility=System
Language=Taiwanese
指定的訊息名稱格式無效。
.

MessageId=0x4C2
Severity=Success
Facility=System
Language=Taiwanese
指定的訊息目的地格式無效。
.

MessageId=0x4C3
Severity=Success
Facility=System
Language=Taiwanese
不允許相同的使用者使用一個以上的使用者名稱，同時連線到一個伺服器或共用資源。中斷所有先前與伺服器或共用資源的連線，然後再試一次。
.

MessageId=0x4C4
Severity=Success
Facility=System
Language=Taiwanese
曾嘗試建立與網路伺服器的工作階段，但已與該伺服器建立過多工作階段。
.

MessageId=0x4C5
Severity=Success
Facility=System
Language=Taiwanese
網路上的另一部電腦已正在使用此工作群組或網域名稱。
.

MessageId=0x4C6
Severity=Success
Facility=System
Language=Taiwanese
網路不存在或尚未啟動。
.

MessageId=0x4C7
Severity=Success
Facility=System
Language=Taiwanese
操作已被使用者取消。
.

MessageId=0x4C8
Severity=Success
Facility=System
Language=Taiwanese
無法在有開啟使用者對應區段的檔案上執行所要求的操作。
.

MessageId=0x4C9
Severity=Success
Facility=System
Language=Taiwanese
遠端系統拒絕網路連線。
.

MessageId=0x4CA
Severity=Success
Facility=System
Language=Taiwanese
網路連線已正常關閉。
.

MessageId=0x4CB
Severity=Success
Facility=System
Language=Taiwanese
網路傳輸端點已有與其關聯的位址。
.

MessageId=0x4CC
Severity=Success
Facility=System
Language=Taiwanese
位址尚未與網路端點關聯。
.

MessageId=0x4CD
Severity=Success
Facility=System
Language=Taiwanese
嘗試在不存在的網路連線上進行操作。
.

MessageId=0x4CE
Severity=Success
Facility=System
Language=Taiwanese
嘗試在作用中的網路連線上進行無效的操作。
.

MessageId=0x4CF
Severity=Success
Facility=System
Language=Taiwanese
無法連線到網路位置。如需網路疑難排解的資訊，請參閱 LiberNT 說明。
.

MessageId=0x4D0
Severity=Success
Facility=System
Language=Taiwanese
無法連線到網路位置。如需網路疑難排解的資訊，請參閱 LiberNT 說明。
.

MessageId=0x4D1
Severity=Success
Facility=System
Language=Taiwanese
無法連線到網路位置。如需網路疑難排解的資訊，請參閱 LiberNT 說明。
.

MessageId=0x4D2
Severity=Success
Facility=System
Language=Taiwanese
沒有服務正在遠端系統的目的地網路端點上執行。
.

MessageId=0x4D3
Severity=Success
Facility=System
Language=Taiwanese
要求已中止。
.

MessageId=0x4D4
Severity=Success
Facility=System
Language=Taiwanese
網路連線已由本機系統中止。
.

MessageId=0x4D5
Severity=Success
Facility=System
Language=Taiwanese
無法完成操作。應該重試。
.

MessageId=0x4D6
Severity=Success
Facility=System
Language=Taiwanese
無法連線到伺服器，因為已達到此帳戶的同時連線數目限制。
.

MessageId=0x4D7
Severity=Success
Facility=System
Language=Taiwanese
嘗試在未經授權的時段以此帳戶登入。
.

MessageId=0x4D8
Severity=Success
Facility=System
Language=Taiwanese
此帳戶未被授權從這個工作站登入。
.

MessageId=0x4D9
Severity=Success
Facility=System
Language=Taiwanese
網路位址無法用於要求的操作。
.

MessageId=0x4DA
Severity=Success
Facility=System
Language=Taiwanese
此服務已經註冊。
.

MessageId=0x4DB
Severity=Success
Facility=System
Language=Taiwanese
指定的服務不存在。
.

MessageId=0x4DC
Severity=Success
Facility=System
Language=Taiwanese
未執行要求的操作，因為使用者尚未經過驗證。
.

MessageId=0x4DD
Severity=Success
Facility=System
Language=Taiwanese
未執行要求的操作，因為使用者尚未登入網路。指定的服務不存在。
.

MessageId=0x4DE
Severity=Success
Facility=System
Language=Taiwanese
繼續進行中的工作。
.

MessageId=0x4DF
Severity=Success
Facility=System
Language=Taiwanese
在初始化已完成的情況下嘗試執行初始化作業。
.

MessageId=0x4E0
Severity=Success
Facility=System
Language=Taiwanese
沒有其他本機裝置。
.

MessageId=0x4E1
Severity=Success
Facility=System
Language=Taiwanese
指定的站台不存在。
.

MessageId=0x4E2
Severity=Success
Facility=System
Language=Taiwanese
具有指定名稱的網域控制站已經存在。
.

MessageId=0x4E3
Severity=Success
Facility=System
Language=Taiwanese
只有在連線到伺服器時才支援此操作。
.

MessageId=0x4E4
Severity=Success
Facility=System
Language=Taiwanese
即使沒有變更，群組原則架構也應該呼叫延伸模組。
.

MessageId=0x4E5
Severity=Success
Facility=System
Language=Taiwanese
指定的使用者沒有有效的設定檔。
.

MessageId=0x4E6
Severity=Success
Facility=System
Language=Taiwanese
在執行 Windows Server 2003 for Small Business Server 的電腦上不支援此操作。
.

MessageId=0x4E7
Severity=Success
Facility=System
Language=Taiwanese
伺服器電腦正在關機。
.

MessageId=0x4E8
Severity=Success
Facility=System
Language=Taiwanese
遠端系統無法使用。如需網路疑難排解的資訊，請參閱 LiberNT 說明。
.

MessageId=0x4E9
Severity=Success
Facility=System
Language=Taiwanese
提供的安全性識別碼並非來自帳戶網域。
.

MessageId=0x4EA
Severity=Success
Facility=System
Language=Taiwanese
提供的安全性識別碼沒有網域元件。
.

MessageId=0x4EB
Severity=Success
Facility=System
Language=Taiwanese
AppHelp 對話方塊已取消，因此無法啟動應用程式。
.

MessageId=0x4EC
Severity=Success
Facility=System
Language=Taiwanese
LiberNT 無法開啟此程式，因為它已遭到軟體限制原則封鎖。如需詳細資訊，請開啟事件檢視器或連絡您的系統管理員。
.

MessageId=0x4ED
Severity=Success
Facility=System
Language=Taiwanese
程式嘗試使用無效的暫存器值。通常是由未初始化的暫存器所造成。這是 Itanium 特有的錯誤。
.

MessageId=0x4EE
Severity=Success
Facility=System
Language=Taiwanese
該共用目前處於離線狀態或不存在。
.

MessageId=0x4EF
Severity=Success
Facility=System
Language=Taiwanese
在智慧卡登入期間，Kerberos 通訊協定在驗證 KDC 憑證時發生錯誤。
.

MessageId=0x4F0
Severity=Success
Facility=System
Language=Taiwanese
Kerberos 通訊協定在嘗試使用智慧卡子系統時發生錯誤。
.

MessageId=0x4F1
Severity=Success
Facility=System
Language=Taiwanese
系統偵測到可能危害安全性的嘗試。請確定您可以連線到驗證您身分的伺服器。
.

MessageId=0x4F7
Severity=Success
Facility=System
Language=Taiwanese
電腦已鎖定，若未使用強制選項則無法關機。
.

MessageId=0x4F8
Severity=Success
Facility=System
Language=Taiwanese
伺服器僅以來賓身分接受該使用者，而此電腦的安全性原則不允許沒有密碼的來賓存取。
.

MessageId=0x4F9
Severity=Success
Facility=System
Language=Taiwanese
呼叫應用程式定義的回呼時，回呼提供了無效的資料。
.

MessageId=0x4FA
Severity=Success
Facility=System
Language=Taiwanese
群組原則架構應該在同步前景原則重新整理中呼叫延伸模組。
.

MessageId=0x4FB
Severity=Success
Facility=System
Language=Taiwanese
已封鎖載入此驅動程式。
.

MessageId=0x4FC
Severity=Success
Facility=System
Language=Taiwanese
動態連結程式庫 (DLL) 參考了既不是 DLL 也不是處理程序可執行檔映像的模組。
.

MessageId=0x4FD
Severity=Success
Facility=System
Language=Taiwanese
LiberNT 無法開啟此程式，因為它已被停用。
.

MessageId=0x4FE
Severity=Success
Facility=System
Language=Taiwanese
LiberNT 無法開啟此程式，因為授權強制執行系統已遭到竄改或已損毀。
.

MessageId=0x4FF
Severity=Success
Facility=System
Language=Taiwanese
交易復原失敗。
.

MessageId=0x500
Severity=Success
Facility=System
Language=Taiwanese
目前的執行緒已經轉換為纖程。
.

MessageId=0x501
Severity=Success
Facility=System
Language=Taiwanese
目前的執行緒已經從纖程轉換。
.

MessageId=0x502
Severity=Success
Facility=System
Language=Taiwanese
系統偵測到此應用程式中的堆疊式緩衝區溢位。此溢位可能會讓惡意使用者取得此應用程式的控制權。
.

MessageId=0x503
Severity=Success
Facility=System
Language=Taiwanese
其中一個參數中的資料超過函式可運作的範圍。
.

MessageId=0x504
Severity=Success
Facility=System
Language=Taiwanese
嘗試對偵錯物件執行操作失敗，因為該物件正在刪除中。
.

MessageId=0x505
Severity=Success
Facility=System
Language=Taiwanese
嘗試延遲載入 .dll 或在延遲載入的 .dll 中取得函式位址失敗。
.

MessageId=0x506
Severity=Success
Facility=System
Language=Taiwanese
%1 是 16 位元應用程式。您沒有執行 16 位元應用程式的權限。請向系統管理員查詢您的權限。
.

MessageId=0x507
Severity=Success
Facility=System
Language=Taiwanese
沒有足夠的資訊來識別失敗的原因。
.

MessageId=0x50C
Severity=Success
Facility=System
Language=Taiwanese
操作嘗試超過實作定義的限制。
.

MessageId=0x514
Severity=Success
Facility=System
Language=Taiwanese
並非所有參考的權限都已指派給呼叫端。
.

MessageId=0x515
Severity=Success
Facility=System
Language=Taiwanese
某些帳戶名稱與安全性識別碼之間的對應尚未完成。
.

MessageId=0x516
Severity=Success
Facility=System
Language=Taiwanese
沒有特別為這個帳戶設定系統配額限制。
.

MessageId=0x517
Severity=Success
Facility=System
Language=Taiwanese
沒有可用的加密金鑰。已傳回已知的加密金鑰。
.

MessageId=0x518
Severity=Success
Facility=System
Language=Taiwanese
密碼太複雜，無法轉換成 LAN Manager 密碼。傳回的 LAN Manager 密碼是 NULL 字串。
.

MessageId=0x519
Severity=Success
Facility=System
Language=Taiwanese
修訂層級不明。
.

MessageId=0x51A
Severity=Success
Facility=System
Language=Taiwanese
表示兩個修訂層級不相容。
.

MessageId=0x51B
Severity=Success
Facility=System
Language=Taiwanese
這個安全性識別碼可能無法指派為這個物件的擁有者。
.

MessageId=0x51C
Severity=Success
Facility=System
Language=Taiwanese
這個安全性識別碼可能無法指派為物件的主要群組。
.

MessageId=0x51D
Severity=Success
Facility=System
Language=Taiwanese
目前未模擬用戶端的執行緒嘗試對模擬權杖進行操作。
.

MessageId=0x51E
Severity=Success
Facility=System
Language=Taiwanese
無法停用群組。
.

MessageId=0x51F
Severity=Success
Facility=System
Language=Taiwanese
目前沒有可用的登入伺服器來處理登入要求。
.

MessageId=0x520
Severity=Success
Facility=System
Language=Taiwanese
指定的登入工作階段不存在。該工作階段可能已經終止。
.

MessageId=0x521
Severity=Success
Facility=System
Language=Taiwanese
指定的權限不存在。
.

MessageId=0x522
Severity=Success
Facility=System
Language=Taiwanese
用戶端未保有必要的權限。
.

MessageId=0x523
Severity=Success
Facility=System
Language=Taiwanese
提供的名稱不是格式正確的帳戶名稱。
.

MessageId=0x524
Severity=Success
Facility=System
Language=Taiwanese
指定的使用者已存在。
.

MessageId=0x525
Severity=Success
Facility=System
Language=Taiwanese
指定的使用者不存在。
.

MessageId=0x526
Severity=Success
Facility=System
Language=Taiwanese
指定的群組已存在。
.

MessageId=0x527
Severity=Success
Facility=System
Language=Taiwanese
指定的群組不存在。
.

MessageId=0x528
Severity=Success
Facility=System
Language=Taiwanese
指定的使用者帳戶已經是指定群組的成員，或是因為指定的群組包含成員而無法刪除。
.

MessageId=0x529
Severity=Success
Facility=System
Language=Taiwanese
指定的使用者帳戶不是指定群組帳戶的成員。
.

MessageId=0x52A
Severity=Success
Facility=System
Language=Taiwanese
無法停用或刪除最後剩下的系統管理帳戶。
.

MessageId=0x52B
Severity=Success
Facility=System
Language=Taiwanese
無法更新密碼。您所提供目前密碼的值不正確。
.

MessageId=0x52C
Severity=Success
Facility=System
Language=Taiwanese
無法更新密碼。為新密碼提供的值包含密碼中不允許的值。
.

MessageId=0x52D
Severity=Success
Facility=System
Language=Taiwanese
無法更新密碼。為新密碼提供的值不符合網域的長度、複雜性或歷程記錄需求。
.

MessageId=0x52E
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：不明的使用者名稱或錯誤的密碼。
.

MessageId=0x52F
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：使用者帳戶限制。可能的原因為不允許空白密碼、登入時數限制，或已強制執行原則限制。
.

MessageId=0x530
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：違反帳戶登入時間限制。
.

MessageId=0x531
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：使用者無法登入這部電腦。
.

MessageId=0x532
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：指定的帳戶密碼已過期。
.

MessageId=0x533
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：目前帳戶已停用。
.

MessageId=0x534
Severity=Success
Facility=System
Language=Taiwanese
帳戶名稱與安全性識別碼之間未進行任何對應。
.

MessageId=0x535
Severity=Success
Facility=System
Language=Taiwanese
一次要求過多的本機使用者識別碼（LUID）。
.

MessageId=0x536
Severity=Success
Facility=System
Language=Taiwanese
沒有其他可用的本機使用者識別碼（LUID）。
.

MessageId=0x537
Severity=Success
Facility=System
Language=Taiwanese
安全性識別碼的子授權單位部分對這個特定用途無效。
.

MessageId=0x538
Severity=Success
Facility=System
Language=Taiwanese
存取控制清單（ACL）結構無效。
.

MessageId=0x539
Severity=Success
Facility=System
Language=Taiwanese
安全性識別碼結構無效。
.

MessageId=0x53A
Severity=Success
Facility=System
Language=Taiwanese
安全性描述元結構無效。
.

MessageId=0x53C
Severity=Success
Facility=System
Language=Taiwanese
無法建置繼承的存取控制清單（ACL）或存取控制項目（ACE）。
.

MessageId=0x53D
Severity=Success
Facility=System
Language=Taiwanese
目前伺服器已停用。
.

MessageId=0x53E
Severity=Success
Facility=System
Language=Taiwanese
目前伺服器已啟用。
.

MessageId=0x53F
Severity=Success
Facility=System
Language=Taiwanese
對識別碼授權單位而言，提供的值無效。
.

MessageId=0x540
Severity=Success
Facility=System
Language=Taiwanese
沒有足夠的記憶體可供更新安全性資訊。
.

MessageId=0x541
Severity=Success
Facility=System
Language=Taiwanese
指定的屬性無效，或是與群組整體的屬性不相容。
.

MessageId=0x542
Severity=Success
Facility=System
Language=Taiwanese
未提供必要的模擬層級，或提供的模擬層級無效。
.

MessageId=0x543
Severity=Success
Facility=System
Language=Taiwanese
無法開啟匿名層級的安全性權杖。
.

MessageId=0x544
Severity=Success
Facility=System
Language=Taiwanese
要求的驗證資訊類別無效。
.

MessageId=0x545
Severity=Success
Facility=System
Language=Taiwanese
權杖的類型不適用於其嘗試的用途。
.

MessageId=0x546
Severity=Success
Facility=System
Language=Taiwanese
無法在沒有關聯安全性的物件上執行安全性作業。
.

MessageId=0x547
Severity=Success
Facility=System
Language=Taiwanese
無法從網域控制站讀取設定資訊，可能是因為電腦無法使用或存取被拒。
.

MessageId=0x548
Severity=Success
Facility=System
Language=Taiwanese
安全性帳戶管理員 (SAM) 或本機安全性授權 (LSA) 伺服器處於錯誤的狀態，無法執行安全性作業。
.

MessageId=0x549
Severity=Success
Facility=System
Language=Taiwanese
網域處於錯誤的狀態，無法執行安全性作業。
.

MessageId=0x54A
Severity=Success
Facility=System
Language=Taiwanese
只允許網域的主網域控制站執行這項作業。
.

MessageId=0x54B
Severity=Success
Facility=System
Language=Taiwanese
指定的網域不存在或無法連線。
.

MessageId=0x54C
Severity=Success
Facility=System
Language=Taiwanese
指定的網域已經存在。
.

MessageId=0x54D
Severity=Success
Facility=System
Language=Taiwanese
嘗試超過每部伺服器的網域數量上限。
.

MessageId=0x54E
Severity=Success
Facility=System
Language=Taiwanese
由於嚴重的媒體失敗或磁碟上的資料結構損毀，因此無法完成要求的作業。
.

MessageId=0x54F
Severity=Success
Facility=System
Language=Taiwanese
發生內部錯誤。
.

MessageId=0x550
Severity=Success
Facility=System
Language=Taiwanese
存取遮罩中包含應該已對應至非泛型類型的泛型存取類型。
.

MessageId=0x551
Severity=Success
Facility=System
Language=Taiwanese
安全性描述元的格式不正確（絕對或自我相對）。
.

MessageId=0x552
Severity=Success
Facility=System
Language=Taiwanese
要求的動作僅供登入處理程序使用。呼叫端處理程序尚未註冊為登入處理程序。
.

MessageId=0x553
Severity=Success
Facility=System
Language=Taiwanese
無法使用已在使用的識別碼啟動新的登入工作階段。
.

MessageId=0x554
Severity=Success
Facility=System
Language=Taiwanese
指定的驗證封裝為未知。
.

MessageId=0x555
Severity=Success
Facility=System
Language=Taiwanese
登入工作階段的狀態與要求的作業不一致。
.

MessageId=0x556
Severity=Success
Facility=System
Language=Taiwanese
登入工作階段識別碼已在使用中。
.

MessageId=0x557
Severity=Success
Facility=System
Language=Taiwanese
登入要求包含無效的登入類型值。
.

MessageId=0x558
Severity=Success
Facility=System
Language=Taiwanese
在從具名管道讀取資料之前，無法使用該管道進行模擬。
.

MessageId=0x559
Severity=Success
Facility=System
Language=Taiwanese
登錄子樹的交易狀態與要求的作業不相容。
.

MessageId=0x55A
Severity=Success
Facility=System
Language=Taiwanese
發現內部安全性資料庫損毀。
.

MessageId=0x55B
Severity=Success
Facility=System
Language=Taiwanese
無法對內建帳戶執行此作業。
.

MessageId=0x55C
Severity=Success
Facility=System
Language=Taiwanese
無法對此內建特殊群組執行此作業。
.

MessageId=0x55D
Severity=Success
Facility=System
Language=Taiwanese
無法對此內建特殊使用者執行此作業。
.

MessageId=0x55E
Severity=Success
Facility=System
Language=Taiwanese
無法從群組中移除使用者，因為該群組目前是使用者的主要群組。
.

MessageId=0x55F
Severity=Success
Facility=System
Language=Taiwanese
權杖已作為主要權杖使用中。
.

MessageId=0x560
Severity=Success
Facility=System
Language=Taiwanese
指定的本機群組不存在。
.

MessageId=0x561
Severity=Success
Facility=System
Language=Taiwanese
指定的帳戶名稱不是本機群組的成員。
.

MessageId=0x562
Severity=Success
Facility=System
Language=Taiwanese
指定的帳戶名稱已經是本機群組的成員。
.

MessageId=0x563
Severity=Success
Facility=System
Language=Taiwanese
指定的本機群組已經存在。
.

MessageId=0x564
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：尚未授與使用者在此電腦上要求登入類型的權限。
.

MessageId=0x565
Severity=Success
Facility=System
Language=Taiwanese
已超過單一系統中可儲存的機密數量上限。
.

MessageId=0x566
Severity=Success
Facility=System
Language=Taiwanese
機密的長度超過允許的最大長度。
.

MessageId=0x567
Severity=Success
Facility=System
Language=Taiwanese
本機安全性授權資料庫包含內部不一致。
.

MessageId=0x568
Severity=Success
Facility=System
Language=Taiwanese
在嘗試登入期間，使用者的安全性內容累積了太多安全性識別碼。
.

MessageId=0x569
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：使用者在此電腦上未獲授與所要求的登入類型。
.

MessageId=0x56A
Severity=Success
Facility=System
Language=Taiwanese
必須使用交叉加密的密碼才能變更使用者密碼。
.

MessageId=0x56B
Severity=Success
Facility=System
Language=Taiwanese
無法將新成員新增到本機群組或從本機群組移除，因為該成員不存在。
.

MessageId=0x56C
Severity=Success
Facility=System
Language=Taiwanese
無法將新成員新增到本機群組，因為該成員的帳戶類型錯誤。
.

MessageId=0x56D
Severity=Success
Facility=System
Language=Taiwanese
指定的安全性識別碼太多。
.

MessageId=0x56E
Severity=Success
Facility=System
Language=Taiwanese
必須使用交叉加密的密碼才能變更此使用者密碼。
.

MessageId=0x56F
Severity=Success
Facility=System
Language=Taiwanese
表示 ACL 不包含可繼承的元件。
.

MessageId=0x570
Severity=Success
Facility=System
Language=Taiwanese
檔案或目錄損毀且無法讀取。
.

MessageId=0x571
Severity=Success
Facility=System
Language=Taiwanese
磁碟結構損毀且無法讀取。
.

MessageId=0x572
Severity=Success
Facility=System
Language=Taiwanese
指定的登入工作階段沒有使用者工作階段金鑰。
.

MessageId=0x573
Severity=Success
Facility=System
Language=Taiwanese
正在存取的服務獲授權允許特定數目的連線。此時無法再連線到此服務，因為連線數目已達此服務可接受的上限。
.

MessageId=0x574
Severity=Success
Facility=System
Language=Taiwanese
登入失敗：目標帳戶名稱不正確。
.

MessageId=0x575
Severity=Success
Facility=System
Language=Taiwanese
相互驗證失敗。網域控制站上的伺服器密碼已過期。
.

MessageId=0x576
Severity=Success
Facility=System
Language=Taiwanese
用戶端與伺服器之間存在時間及/或日期差異。
.

MessageId=0x577
Severity=Success
Facility=System
Language=Taiwanese
無法在目前的網域上執行此操作。
.

MessageId=0x578
Severity=Success
Facility=System
Language=Taiwanese
無效的視窗控制代碼。
.

MessageId=0x579
Severity=Success
Facility=System
Language=Taiwanese
無效的功能表控制代碼。
.

MessageId=0x57A
Severity=Success
Facility=System
Language=Taiwanese
無效的游標控制代碼。
.

MessageId=0x57B
Severity=Success
Facility=System
Language=Taiwanese
無效的快速鍵對應表控制代碼。
.

MessageId=0x57C
Severity=Success
Facility=System
Language=Taiwanese
無效的攔截控制代碼。
.

MessageId=0x57D
Severity=Success
Facility=System
Language=Taiwanese
多重視窗位置結構的控制代碼無效。
.

MessageId=0x57E
Severity=Success
Facility=System
Language=Taiwanese
無法建立最上層子視窗。
.

MessageId=0x57F
Severity=Success
Facility=System
Language=Taiwanese
找不到視窗類別。
.

MessageId=0x580
Severity=Success
Facility=System
Language=Taiwanese
無效的視窗；它屬於其他執行緒。
.

MessageId=0x581
Severity=Success
Facility=System
Language=Taiwanese
快速鍵已註冊。
.

MessageId=0x582
Severity=Success
Facility=System
Language=Taiwanese
類別已存在。
.

MessageId=0x583
Severity=Success
Facility=System
Language=Taiwanese
類別不存在。
.

MessageId=0x584
Severity=Success
Facility=System
Language=Taiwanese
類別仍有開啟的視窗。
.

MessageId=0x585
Severity=Success
Facility=System
Language=Taiwanese
無效的索引。
.

MessageId=0x586
Severity=Success
Facility=System
Language=Taiwanese
無效的圖示控制代碼。
.

MessageId=0x587
Severity=Success
Facility=System
Language=Taiwanese
正在使用私用 DIALOG 視窗字組。
.

MessageId=0x588
Severity=Success
Facility=System
Language=Taiwanese
找不到清單方塊識別碼。
.

MessageId=0x589
Severity=Success
Facility=System
Language=Taiwanese
找不到萬用字元。
.

MessageId=0x58A
Severity=Success
Facility=System
Language=Taiwanese
執行緒未開啟剪貼簿。
.

MessageId=0x58B
Severity=Success
Facility=System
Language=Taiwanese
未註冊快速鍵。
.

MessageId=0x58C
Severity=Success
Facility=System
Language=Taiwanese
該視窗不是有效的對話方塊視窗。
.

MessageId=0x58D
Severity=Success
Facility=System
Language=Taiwanese
找不到控制項識別碼。
.

MessageId=0x58E
Severity=Success
Facility=System
Language=Taiwanese
下拉式方塊的訊息無效，因為它沒有編輯控制項。
.

MessageId=0x58F
Severity=Success
Facility=System
Language=Taiwanese
該視窗不是下拉式方塊。
.

MessageId=0x590
Severity=Success
Facility=System
Language=Taiwanese
高度必須小於 256。
.

MessageId=0x591
Severity=Success
Facility=System
Language=Taiwanese
無效的裝置內容 (DC) 控制代碼。
.

MessageId=0x592
Severity=Success
Facility=System
Language=Taiwanese
無效的攔截程序類型。
.

MessageId=0x593
Severity=Success
Facility=System
Language=Taiwanese
無效的攔截程序。
.

MessageId=0x594
Severity=Success
Facility=System
Language=Taiwanese
沒有模組控制代碼就無法設定非本機攔截。
.

MessageId=0x595
Severity=Success
Facility=System
Language=Taiwanese
此勾點程序只能全域設定。
.

MessageId=0x596
Severity=Success
Facility=System
Language=Taiwanese
已安裝日誌勾點程序。
.

MessageId=0x597
Severity=Success
Facility=System
Language=Taiwanese
未安裝勾點程序。
.

MessageId=0x598
Severity=Success
Facility=System
Language=Taiwanese
單一選取清單方塊的訊息無效。
.

MessageId=0x599
Severity=Success
Facility=System
Language=Taiwanese
LB_SETCOUNT 已傳送至非延遲清單方塊。
.

MessageId=0x59A
Severity=Success
Facility=System
Language=Taiwanese
此清單方塊不支援定位停駐點。
.

MessageId=0x59B
Severity=Success
Facility=System
Language=Taiwanese
無法終結由其他執行緒建立的物件。
.

MessageId=0x59C
Severity=Success
Facility=System
Language=Taiwanese
子視窗不能有功能表。
.

MessageId=0x59D
Severity=Success
Facility=System
Language=Taiwanese
這個視窗沒有系統功能表。
.

MessageId=0x59E
Severity=Success
Facility=System
Language=Taiwanese
無效的訊息方塊樣式。
.

MessageId=0x59F
Severity=Success
Facility=System
Language=Taiwanese
無效的系統範圍 (SPI_*) 參數。
.

MessageId=0x5A0
Severity=Success
Facility=System
Language=Taiwanese
螢幕已經鎖定。
.

MessageId=0x5A1
Severity=Success
Facility=System
Language=Taiwanese
多視窗位置結構中的所有視窗控制代碼都必須擁有相同的父代。
.

MessageId=0x5A2
Severity=Success
Facility=System
Language=Taiwanese
這個視窗不是子視窗。
.

MessageId=0x5A3
Severity=Success
Facility=System
Language=Taiwanese
無效的 GW_* 命令。
.

MessageId=0x5A4
Severity=Success
Facility=System
Language=Taiwanese
無效的執行緒識別碼。
.

MessageId=0x5A5
Severity=Success
Facility=System
Language=Taiwanese
無法處理來自非多文件介面 (MDI) 視窗的訊息。
.

MessageId=0x5A6
Severity=Success
Facility=System
Language=Taiwanese
快顯功能表已處於使用中狀態。
.

MessageId=0x5A7
Severity=Success
Facility=System
Language=Taiwanese
這個視窗沒有捲軸。
.

MessageId=0x5A8
Severity=Success
Facility=System
Language=Taiwanese
捲軸範圍不能大於 MAXLONG。
.

MessageId=0x5A9
Severity=Success
Facility=System
Language=Taiwanese
無法以指定的方式顯示或移除視窗。
.

MessageId=0x5AA
Severity=Success
Facility=System
Language=Taiwanese
系統資源不足，無法完成要求的服務。
.

MessageId=0x5AB
Severity=Success
Facility=System
Language=Taiwanese
系統資源不足，無法完成要求的服務。
.

MessageId=0x5AC
Severity=Success
Facility=System
Language=Taiwanese
系統資源不足，無法完成要求的服務。
.

MessageId=0x5AD
Severity=Success
Facility=System
Language=Taiwanese
配額不足，無法完成要求的服務。
.

MessageId=0x5AE
Severity=Success
Facility=System
Language=Taiwanese
配額不足，無法完成要求的服務。
.

MessageId=0x5AF
Severity=Success
Facility=System
Language=Taiwanese
分頁檔太小，無法完成這項操作。
.

MessageId=0x5B0
Severity=Success
Facility=System
Language=Taiwanese
找不到功能表項目。
.

MessageId=0x5B1
Severity=Success
Facility=System
Language=Taiwanese
鍵盤配置控制代碼無效。
.

MessageId=0x5B2
Severity=Success
Facility=System
Language=Taiwanese
不允許的勾點類型。
.

MessageId=0x5B3
Severity=Success
Facility=System
Language=Taiwanese
此操作需要互動式視窗工作站。
.

MessageId=0x5B4
Severity=Success
Facility=System
Language=Taiwanese
因為逾時期間已過，所以傳回這個操作。
.

MessageId=0x5B5
Severity=Success
Facility=System
Language=Taiwanese
無效的監視器控制代碼。
.

MessageId=0x5B6
Severity=Success
Facility=System
Language=Taiwanese
大小引數不正確。
.

MessageId=0x5B7
Severity=Success
Facility=System
Language=Taiwanese
無法跟隨該符號連結，因為其類型已停用。
.

MessageId=0x5B8
Severity=Success
Facility=System
Language=Taiwanese
此應用程式不支援對符號連結執行目前的操作。
.

MessageId=0x5DC
Severity=Success
Facility=System
Language=Taiwanese
事件記錄檔已損毀。
.

MessageId=0x5DD
Severity=Success
Facility=System
Language=Taiwanese
無法開啟任何事件記錄檔，因此事件記錄服務並未啟動。
.

MessageId=0x5DE
Severity=Success
Facility=System
Language=Taiwanese
事件記錄檔已滿。
.

MessageId=0x5DF
Severity=Success
Facility=System
Language=Taiwanese
在讀取作業之間，事件記錄檔已變更。
.

MessageId=0x641
Severity=Success
Facility=System
Language=Taiwanese
無法存取 LiberNT Installer 服務。如果您在安全模式下執行 LiberNT，或者未正確安裝 LiberNT Installer，就可能會發生這個問題。請洽詢您的支援人員以取得協助。
.

MessageId=0x642
Severity=Success
Facility=System
Language=Taiwanese
使用者已取消安裝。
.

MessageId=0x643
Severity=Success
Facility=System
Language=Taiwanese
安裝期間發生嚴重錯誤。
.

MessageId=0x644
Severity=Success
Facility=System
Language=Taiwanese
安裝已暫停，尚未完成。
.

MessageId=0x645
Severity=Success
Facility=System
Language=Taiwanese
此動作只對目前已安裝的產品有效。
.

MessageId=0x646
Severity=Success
Facility=System
Language=Taiwanese
功能識別碼未登錄。
.

MessageId=0x647
Severity=Success
Facility=System
Language=Taiwanese
元件識別碼未登錄。
.

MessageId=0x648
Severity=Success
Facility=System
Language=Taiwanese
未知的內容。
.

MessageId=0x649
Severity=Success
Facility=System
Language=Taiwanese
控制代碼處於無效狀態。
.

MessageId=0x64A
Severity=Success
Facility=System
Language=Taiwanese
此產品的設定資料已損毀。請洽詢您的支援人員。
.

MessageId=0x64B
Severity=Success
Facility=System
Language=Taiwanese
元件限定詞不存在。
.

MessageId=0x64C
Severity=Success
Facility=System
Language=Taiwanese
無法使用此產品的安裝來源。請驗證來源是否存在，以及您是否可以存取。
.

MessageId=0x64D
Severity=Success
Facility=System
Language=Taiwanese
LiberNT Installer 服務無法安裝此安裝套件。您必須安裝含有較新版本 LiberNT Installer 服務的 LiberNT Service Pack。
.

MessageId=0x64E
Severity=Success
Facility=System
Language=Taiwanese
已解除安裝產品。
.

MessageId=0x64F
Severity=Success
Facility=System
Language=Taiwanese
SQL 查詢語法無效或不支援。
.

MessageId=0x650
Severity=Success
Facility=System
Language=Taiwanese
記錄欄位不存在。
.

MessageId=0x651
Severity=Success
Facility=System
Language=Taiwanese
已移除該裝置。
.

MessageId=0x652
Severity=Success
Facility=System
Language=Taiwanese
另一個安裝已在進行中。請先完成該安裝，再繼續進行此安裝。
.

MessageId=0x653
Severity=Success
Facility=System
Language=Taiwanese
無法開啟此安裝套件。請驗證套件是否存在且可供存取，或連絡應用程式廠商，確認這是有效的 Windows Installer 套件。
.

MessageId=0x654
Severity=Success
Facility=System
Language=Taiwanese
無法開啟此安裝套件。請連絡應用程式廠商，確認這是有效的 Windows Installer 套件。
.

MessageId=0x655
Severity=Success
Facility=System
Language=Taiwanese
啟動 LiberNT Installer 服務使用者介面時發生錯誤。請連絡您的支援人員。
.

MessageId=0x656
Severity=Success
Facility=System
Language=Taiwanese
開啟安裝記錄檔時發生錯誤。請驗證指定的記錄檔位置是否存在，以及您是否可以寫入。
.

MessageId=0x657
Severity=Success
Facility=System
Language=Taiwanese
您的系統不支援此安裝套件的語言。
.

MessageId=0x658
Severity=Success
Facility=System
Language=Taiwanese
套用轉換時發生錯誤。請驗證指定的轉換路徑是否有效。
.

MessageId=0x659
Severity=Success
Facility=System
Language=Taiwanese
系統原則禁止此安裝。請連絡您的系統管理員。
.

MessageId=0x65A
Severity=Success
Facility=System
Language=Taiwanese
無法執行函式。
.

MessageId=0x65B
Severity=Success
Facility=System
Language=Taiwanese
函式在執行期間失敗。
.

MessageId=0x65C
Severity=Success
Facility=System
Language=Taiwanese
指定了無效或未知的資料表。
.

MessageId=0x65D
Severity=Success
Facility=System
Language=Taiwanese
提供的資料類型不正確。
.

MessageId=0x65E
Severity=Success
Facility=System
Language=Taiwanese
不支援此類型的資料。
.

MessageId=0x65F
Severity=Success
Facility=System
Language=Taiwanese
LiberNT Installer 服務啟動失敗。請連絡您的支援人員。
.

MessageId=0x660
Severity=Success
Facility=System
Language=Taiwanese
Temp 資料夾所在的磁碟機已滿或無法存取。請釋放磁碟機上的空間，或驗證您是否具有 Temp 資料夾的寫入權限。
.

MessageId=0x661
Severity=Success
Facility=System
Language=Taiwanese
此處理器類型不支援此安裝套件。請連絡您的產品廠商。
.

MessageId=0x662
Severity=Success
Facility=System
Language=Taiwanese
此電腦未使用元件。
.

MessageId=0x663
Severity=Success
Facility=System
Language=Taiwanese
無法開啟此修補程式套件。請驗證修補程式套件是否存在且可供存取，或連絡應用程式廠商，確認這是有效的 Windows Installer 修補程式套件。
.

MessageId=0x664
Severity=Success
Facility=System
Language=Taiwanese
無法開啟此修補程式套件。請連絡應用程式廠商，確認這是有效的 Windows Installer 修補程式套件。
.

MessageId=0x665
Severity=Success
Facility=System
Language=Taiwanese
LiberNT Installer 服務無法處理此修補程式套件。您必須安裝含有較新版本 LiberNT Installer 服務的 LiberNT Service Pack。
.

MessageId=0x666
Severity=Success
Facility=System
Language=Taiwanese
已安裝此產品的另一個版本。無法繼續安裝此版本。若要設定或移除此產品的現有版本，請使用「控制台」上的「新增或移除程式」。
.

MessageId=0x667
Severity=Success
Facility=System
Language=Taiwanese
命令列引數無效。如需詳細的命令列說明，請參閱 Windows Installer SDK。
.

MessageId=0x668
Severity=Success
Facility=System
Language=Taiwanese
只有系統管理員有權限在終端機服務遠端工作階段期間新增、移除或設定伺服器軟體。如果您要在伺服器上安裝或設定軟體，請連絡您的網路管理員。
.

MessageId=0x669
Severity=Success
Facility=System
Language=Taiwanese
要求的作業已成功完成。系統將重新啟動，以便讓變更生效。
.

MessageId=0x66A
Severity=Success
Facility=System
Language=Taiwanese
LiberNT Installer 服務無法安裝升級修補程式，因為要升級的程式可能遺失，或升級修補程式可能會更新該程式的不同版本。請驗證您的電腦上是否存在要升級的程式，以及您是否有正確的升級修補程式。
.

MessageId=0x66B
Severity=Success
Facility=System
Language=Taiwanese
軟體限制原則不允許此修補程式套件。
.

MessageId=0x66C
Severity=Success
Facility=System
Language=Taiwanese
軟體限制原則不允許一個或多個自訂。
.

MessageId=0x66D
Severity=Success
Facility=System
Language=Taiwanese
LiberNT 安裝程式不允許從遠端桌面連線進行安裝。
.

MessageId=0x676
Severity=Success
Facility=System
Language=Taiwanese
此版本的 Windows 不支援您嘗試執行的應用程式。
.

MessageId=0x6A4
Severity=Success
Facility=System
Language=Taiwanese
字串繫結無效。
.

MessageId=0x6A5
Severity=Success
Facility=System
Language=Taiwanese
繫結控制代碼不是正確的類型。
.

MessageId=0x6A6
Severity=Success
Facility=System
Language=Taiwanese
繫結控制代碼無效。
.

MessageId=0x6A7
Severity=Success
Facility=System
Language=Taiwanese
不支援 RPC 通訊協定順序。
.

MessageId=0x6A8
Severity=Success
Facility=System
Language=Taiwanese
RPC 通訊協定順序無效。
.

MessageId=0x6A9
Severity=Success
Facility=System
Language=Taiwanese
字串通用唯一識別碼 (UUID) 無效。
.

MessageId=0x6AA
Severity=Success
Facility=System
Language=Taiwanese
端點格式無效。
.

MessageId=0x6AB
Severity=Success
Facility=System
Language=Taiwanese
網路位址無效。
.

MessageId=0x6AC
Severity=Success
Facility=System
Language=Taiwanese
找不到端點。
.

MessageId=0x6AD
Severity=Success
Facility=System
Language=Taiwanese
逾時值無效。
.

MessageId=0x6AE
Severity=Success
Facility=System
Language=Taiwanese
找不到物件通用唯一識別碼 (UUID)。
.

MessageId=0x6AF
Severity=Success
Facility=System
Language=Taiwanese
物件通用唯一識別碼 (UUID) 已經註冊。
.

MessageId=0x6B0
Severity=Success
Facility=System
Language=Taiwanese
類型通用唯一識別碼 (UUID) 已經註冊。
.

MessageId=0x6B1
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器已經在接聽。
.

MessageId=0x6B2
Severity=Success
Facility=System
Language=Taiwanese
沒有已註冊的通訊協定順序。
.

MessageId=0x6B3
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器並未接聽。
.

MessageId=0x6B4
Severity=Success
Facility=System
Language=Taiwanese
管理員類型不明。
.

MessageId=0x6B5
Severity=Success
Facility=System
Language=Taiwanese
介面不明。
.

MessageId=0x6B6
Severity=Success
Facility=System
Language=Taiwanese
沒有任何繫結。
.

MessageId=0x6B7
Severity=Success
Facility=System
Language=Taiwanese
沒有任何通訊協定順序。
.

MessageId=0x6B8
Severity=Success
Facility=System
Language=Taiwanese
無法建立端點。
.

MessageId=0x6B9
Severity=Success
Facility=System
Language=Taiwanese
沒有足夠的資源來完成這項作業。
.

MessageId=0x6BA
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器無法使用。
.

MessageId=0x6BB
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器太忙碌，無法完成這項作業。
.

MessageId=0x6BC
Severity=Success
Facility=System
Language=Taiwanese
網路選項無效。
.

MessageId=0x6BD
Severity=Success
Facility=System
Language=Taiwanese
這個執行緒上沒有使用中的遠端程序呼叫。
.

MessageId=0x6BE
Severity=Success
Facility=System
Language=Taiwanese
遠端程序呼叫失敗。
.

MessageId=0x6BF
Severity=Success
Facility=System
Language=Taiwanese
遠端程序呼叫失敗，並未執行。
.

MessageId=0x6C0
Severity=Success
Facility=System
Language=Taiwanese
發生遠端程序呼叫 (RPC) 通訊協定錯誤。
.

MessageId=0x6C2
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器不支援傳送語法。
.

MessageId=0x6C4
Severity=Success
Facility=System
Language=Taiwanese
不支援通用唯一識別碼 (UUID) 類型。
.

MessageId=0x6C5
Severity=Success
Facility=System
Language=Taiwanese
標記無效。
.

MessageId=0x6C6
Severity=Success
Facility=System
Language=Taiwanese
陣列界限無效。
.

MessageId=0x6C7
Severity=Success
Facility=System
Language=Taiwanese
繫結未包含項目名稱。
.

MessageId=0x6C8
Severity=Success
Facility=System
Language=Taiwanese
名稱語法無效。
.

MessageId=0x6C9
Severity=Success
Facility=System
Language=Taiwanese
不支援名稱語法。
.

MessageId=0x6CB
Severity=Success
Facility=System
Language=Taiwanese
沒有可用來建構通用唯一識別碼 (UUID) 的網路位址。
.

MessageId=0x6CC
Severity=Success
Facility=System
Language=Taiwanese
端點重複。
.

MessageId=0x6CD
Severity=Success
Facility=System
Language=Taiwanese
驗證類型不明。
.

MessageId=0x6CE
Severity=Success
Facility=System
Language=Taiwanese
最大呼叫數太小。
.

MessageId=0x6CF
Severity=Success
Facility=System
Language=Taiwanese
字串太長。
.

MessageId=0x6D0
Severity=Success
Facility=System
Language=Taiwanese
找不到 RPC 通訊協定順序。
.

MessageId=0x6D1
Severity=Success
Facility=System
Language=Taiwanese
程序號碼超出範圍。
.

MessageId=0x6D2
Severity=Success
Facility=System
Language=Taiwanese
繫結未包含任何驗證資訊。
.

MessageId=0x6D3
Severity=Success
Facility=System
Language=Taiwanese
驗證服務不明。
.

MessageId=0x6D4
Severity=Success
Facility=System
Language=Taiwanese
驗證層級不明。
.

MessageId=0x6D5
Severity=Success
Facility=System
Language=Taiwanese
安全性內容無效。
.

MessageId=0x6D6
Severity=Success
Facility=System
Language=Taiwanese
授權服務不明。
.

MessageId=0x6D7
Severity=Success
Facility=System
Language=Taiwanese
項目無效。
.

MessageId=0x6D8
Severity=Success
Facility=System
Language=Taiwanese
伺服器端點無法執行此作業。
.

MessageId=0x6D9
Severity=Success
Facility=System
Language=Taiwanese
端點對應器中沒有其他可用的端點。
.

MessageId=0x6DA
Severity=Success
Facility=System
Language=Taiwanese
沒有匯出任何介面。
.

MessageId=0x6DB
Severity=Success
Facility=System
Language=Taiwanese
項目名稱不完整。
.

MessageId=0x6DC
Severity=Success
Facility=System
Language=Taiwanese
版本選項無效。
.

MessageId=0x6DD
Severity=Success
Facility=System
Language=Taiwanese
沒有其他成員。
.

MessageId=0x6DE
Severity=Success
Facility=System
Language=Taiwanese
沒有可取消匯出的項目。
.

MessageId=0x6DF
Severity=Success
Facility=System
Language=Taiwanese
找不到介面。
.

MessageId=0x6E0
Severity=Success
Facility=System
Language=Taiwanese
項目已經存在。
.

MessageId=0x6E1
Severity=Success
Facility=System
Language=Taiwanese
找不到項目。
.

MessageId=0x6E2
Severity=Success
Facility=System
Language=Taiwanese
名稱服務無法使用。
.

MessageId=0x6E3
Severity=Success
Facility=System
Language=Taiwanese
網路位址系列無效。
.

MessageId=0x6E4
Severity=Success
Facility=System
Language=Taiwanese
不支援要求的作業。
.

MessageId=0x6E5
Severity=Success
Facility=System
Language=Taiwanese
沒有可用的安全性內容以允許模擬。
.

MessageId=0x6E6
Severity=Success
Facility=System
Language=Taiwanese
遠端程序呼叫 (RPC) 發生內部錯誤。
.

MessageId=0x6E7
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器嘗試執行整數除以零。
.

MessageId=0x6E8
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器發生定址錯誤。
.

MessageId=0x6E9
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器上的浮點運算造成除以零。
.

MessageId=0x6EA
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器發生浮點向下溢位。
.

MessageId=0x6EB
Severity=Success
Facility=System
Language=Taiwanese
RPC 伺服器發生浮點溢位。
.

MessageId=0x6EC
Severity=Success
Facility=System
Language=Taiwanese
可用於繫結自動控制代碼的 RPC 伺服器清單已用盡。
.

MessageId=0x6ED
Severity=Success
Facility=System
Language=Taiwanese
無法開啟字元轉換表檔案。
.

MessageId=0x6EE
Severity=Success
Facility=System
Language=Taiwanese
包含字元轉換表的檔案少於 512 個位元組。
.

MessageId=0x6EF
Severity=Success
Facility=System
Language=Taiwanese
遠端程序呼叫期間，從用戶端傳遞了 Null 內容控制代碼至主機。
.

MessageId=0x6F1
Severity=Success
Facility=System
Language=Taiwanese
在遠端程序呼叫期間，內容控制代碼已變更。
.

MessageId=0x6F2
Severity=Success
Facility=System
Language=Taiwanese
傳遞給遠端程序呼叫的繫結控制代碼不相符。
.

MessageId=0x6F3
Severity=Success
Facility=System
Language=Taiwanese
虛設常式無法取得遠端程序呼叫控制代碼。
.

MessageId=0x6F4
Severity=Success
Facility=System
Language=Taiwanese
已將 Null 參考指標傳遞給虛設常式。
.

MessageId=0x6F5
Severity=Success
Facility=System
Language=Taiwanese
列舉值超出範圍。
.

MessageId=0x6F6
Severity=Success
Facility=System
Language=Taiwanese
位元組計數太小。
.

MessageId=0x6F7
Severity=Success
Facility=System
Language=Taiwanese
虛設常式收到錯誤的資料。
.

MessageId=0x6F8
Severity=Success
Facility=System
Language=Taiwanese
提供的使用者緩衝區對要求的作業無效。
.

MessageId=0x6F9
Severity=Success
Facility=System
Language=Taiwanese
無法辨識磁碟媒體。它可能尚未格式化。
.

MessageId=0x6FA
Severity=Success
Facility=System
Language=Taiwanese
工作站沒有信任秘密。
.

MessageId=0x6FB
Severity=Success
Facility=System
Language=Taiwanese
伺服器上的安全性資料庫沒有這個工作站信任關係的電腦帳戶。
.

MessageId=0x6FC
Severity=Success
Facility=System
Language=Taiwanese
主要網域和受信任網域之間的信任關係失敗。
.

MessageId=0x6FD
Severity=Success
Facility=System
Language=Taiwanese
此工作站和主要網域之間的信任關係失敗。
.

MessageId=0x6FE
Severity=Success
Facility=System
Language=Taiwanese
網路登入失敗。
.

MessageId=0x6FF
Severity=Success
Facility=System
Language=Taiwanese
這個執行緒的遠端程序呼叫已在進行中。
.

MessageId=0x700
Severity=Success
Facility=System
Language=Taiwanese
嘗試登入，但是網路登入服務尚未啟動。
.

MessageId=0x701
Severity=Success
Facility=System
Language=Taiwanese
使用者帳戶已過期。
.

MessageId=0x702
Severity=Success
Facility=System
Language=Taiwanese
重新導向器正在使用中，無法卸載。
.

MessageId=0x703
Severity=Success
Facility=System
Language=Taiwanese
指定的印表機驅動程式已經安裝。
.

MessageId=0x704
Severity=Success
Facility=System
Language=Taiwanese
指定的連接埠不明。
.

MessageId=0x705
Severity=Success
Facility=System
Language=Taiwanese
印表機驅動程式不明。
.

MessageId=0x706
Severity=Success
Facility=System
Language=Taiwanese
列印處理器不明。
.

MessageId=0x707
Severity=Success
Facility=System
Language=Taiwanese
指定的分隔檔案無效。
.

MessageId=0x708
Severity=Success
Facility=System
Language=Taiwanese
指定的優先權無效。
.

MessageId=0x709
Severity=Success
Facility=System
Language=Taiwanese
印表機名稱無效。
.

MessageId=0x70A
Severity=Success
Facility=System
Language=Taiwanese
印表機已經存在。
.

MessageId=0x70B
Severity=Success
Facility=System
Language=Taiwanese
印表機命令無效。
.

MessageId=0x70C
Severity=Success
Facility=System
Language=Taiwanese
指定的資料類型無效。
.

MessageId=0x70D
Severity=Success
Facility=System
Language=Taiwanese
指定的環境無效。
.

MessageId=0x70E
Severity=Success
Facility=System
Language=Taiwanese
沒有其他的繫結。
.

MessageId=0x70F
Severity=Success
Facility=System
Language=Taiwanese
使用的帳戶是網域間信任帳戶。請使用您的全域使用者帳戶或本機使用者帳戶來存取此伺服器。
.

MessageId=0x710
Severity=Success
Facility=System
Language=Taiwanese
使用的帳戶是電腦帳戶。請使用您的全域使用者帳戶或本機使用者帳戶來存取此伺服器。
.

MessageId=0x711
Severity=Success
Facility=System
Language=Taiwanese
使用的帳戶是伺服器信任帳戶。請使用您的全域使用者帳戶或本機使用者帳戶來存取此伺服器。
.

MessageId=0x712
Severity=Success
Facility=System
Language=Taiwanese
指定的網域名稱或安全性識別碼 (SID) 與該網域的信任資訊不一致。
.

MessageId=0x713
Severity=Success
Facility=System
Language=Taiwanese
伺服器正在使用中，無法卸載。
.

MessageId=0x714
Severity=Success
Facility=System
Language=Taiwanese
指定的映像檔不包含資源區段。
.

MessageId=0x715
Severity=Success
Facility=System
Language=Taiwanese
在映像檔中找不到指定的資源類型。
.

MessageId=0x716
Severity=Success
Facility=System
Language=Taiwanese
在映像檔中找不到指定的資源名稱。
.

MessageId=0x717
Severity=Success
Facility=System
Language=Taiwanese
在映像檔中找不到指定的資源語言 ID。
.

MessageId=0x718
Severity=Success
Facility=System
Language=Taiwanese
配額不足，無法處理此命令。
.

MessageId=0x719
Severity=Success
Facility=System
Language=Taiwanese
沒有已登錄的介面。
.

MessageId=0x71A
Severity=Success
Facility=System
Language=Taiwanese
遠端程序呼叫已取消。
.

MessageId=0x71B
Severity=Success
Facility=System
Language=Taiwanese
繫結控制代碼不包含所有必要的資訊。
.

MessageId=0x71C
Severity=Success
Facility=System
Language=Taiwanese
遠端程序呼叫期間發生通訊失敗。
.

MessageId=0x71D
Severity=Success
Facility=System
Language=Taiwanese
不支援要求的驗證層級。
.

MessageId=0x71E
Severity=Success
Facility=System
Language=Taiwanese
沒有登錄主要名稱。
.

MessageId=0x71F
Severity=Success
Facility=System
Language=Taiwanese
指定的錯誤不是有效的 Windows RPC 錯誤碼。
.

MessageId=0x720
Severity=Success
Facility=System
Language=Taiwanese
已配置僅在這部電腦上有效的 UUID。
.

MessageId=0x721
Severity=Success
Facility=System
Language=Taiwanese
發生安全性套件特有的錯誤。
.

MessageId=0x722
Severity=Success
Facility=System
Language=Taiwanese
執行緒未取消。
.

MessageId=0x723
Severity=Success
Facility=System
Language=Taiwanese
對編碼/解碼控制代碼的操作無效。
.

MessageId=0x724
Severity=Success
Facility=System
Language=Taiwanese
序列化套件的版本不相容。
.

MessageId=0x725
Severity=Success
Facility=System
Language=Taiwanese
RPC 虛設常式的版本不相容。
.

MessageId=0x726
Severity=Success
Facility=System
Language=Taiwanese
RPC 管道物件無效或已損毀。
.

MessageId=0x727
Severity=Success
Facility=System
Language=Taiwanese
嘗試對 RPC 管道物件執行無效的操作。
.

MessageId=0x728
Severity=Success
Facility=System
Language=Taiwanese
不支援的 RPC 管道版本。
.

MessageId=0x76A
Severity=Success
Facility=System
Language=Taiwanese
找不到群組成員。
.

MessageId=0x76B
Severity=Success
Facility=System
Language=Taiwanese
無法建立端點對應程式資料庫項目。
.

MessageId=0x76C
Severity=Success
Facility=System
Language=Taiwanese
物件通用唯一識別碼 (UUID) 是 nil UUID。
.

MessageId=0x76D
Severity=Success
Facility=System
Language=Taiwanese
指定的時間無效。
.

MessageId=0x76E
Severity=Success
Facility=System
Language=Taiwanese
指定的表單名稱無效。
.

MessageId=0x76F
Severity=Success
Facility=System
Language=Taiwanese
指定的表單大小無效。
.

MessageId=0x770
Severity=Success
Facility=System
Language=Taiwanese
指定的印表機控制代碼已在等候中
.

MessageId=0x771
Severity=Success
Facility=System
Language=Taiwanese
指定的印表機已被刪除。
.

MessageId=0x772
Severity=Success
Facility=System
Language=Taiwanese
印表機的狀態無效。
.

MessageId=0x773
Severity=Success
Facility=System
Language=Taiwanese
在第一次登入之前，必須變更使用者的密碼。
.

MessageId=0x774
Severity=Success
Facility=System
Language=Taiwanese
找不到這個網域的網域控制站。
.

MessageId=0x775
Severity=Success
Facility=System
Language=Taiwanese
所參照的帳戶目前已鎖定，可能無法用來登入。
.

MessageId=0x776
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的物件匯出程式。
.

MessageId=0x777
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的物件。
.

MessageId=0x778
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的物件解析程式集。
.

MessageId=0x779
Severity=Success
Facility=System
Language=Taiwanese
要求緩衝區中仍有資料等待傳送。
.

MessageId=0x77A
Severity=Success
Facility=System
Language=Taiwanese
無效的非同步遠端程序呼叫控制代碼。
.

MessageId=0x77B
Severity=Success
Facility=System
Language=Taiwanese
這個操作的非同步 RPC 呼叫控制代碼無效。
.

MessageId=0x77C
Severity=Success
Facility=System
Language=Taiwanese
RPC 管道物件已經關閉。
.

MessageId=0x77D
Severity=Success
Facility=System
Language=Taiwanese
在處理完所有管道之前，RPC 呼叫便已完成。
.

MessageId=0x77E
Severity=Success
Facility=System
Language=Taiwanese
RPC 管道中沒有更多可用的資料。
.

MessageId=0x77F
Severity=Success
Facility=System
Language=Taiwanese
這部電腦沒有可用的站台名稱。
.

MessageId=0x780
Severity=Success
Facility=System
Language=Taiwanese
系統無法存取這個檔案。
.

MessageId=0x781
Severity=Success
Facility=System
Language=Taiwanese
系統無法解析這個檔案的名稱。
.

MessageId=0x782
Severity=Success
Facility=System
Language=Taiwanese
該項目不是預期的類型。
.

MessageId=0x783
Severity=Success
Facility=System
Language=Taiwanese
並非所有的物件 UUID 都可以匯出到指定的項目。
.

MessageId=0x784
Severity=Success
Facility=System
Language=Taiwanese
介面無法匯出到指定的項目。
.

MessageId=0x785
Severity=Success
Facility=System
Language=Taiwanese
無法新增指定的設定檔項目。
.

MessageId=0x786
Severity=Success
Facility=System
Language=Taiwanese
無法新增指定的設定檔元素。
.

MessageId=0x787
Severity=Success
Facility=System
Language=Taiwanese
無法移除指定的設定檔元素。
.

MessageId=0x788
Severity=Success
Facility=System
Language=Taiwanese
無法新增群組元素。
.

MessageId=0x789
Severity=Success
Facility=System
Language=Taiwanese
無法移除群組元素。
.

MessageId=0x78A
Severity=Success
Facility=System
Language=Taiwanese
印表機驅動程式與您電腦上所啟用封鎖 NT 4.0 驅動程式的原則不相容。
.

MessageId=0x78B
Severity=Success
Facility=System
Language=Taiwanese
內容已過期，無法再使用。
.

MessageId=0x78C
Severity=Success
Facility=System
Language=Taiwanese
已超過目前使用者的委派信任建立配額。
.

MessageId=0x78D
Severity=Success
Facility=System
Language=Taiwanese
已超過委派信任建立總配額。
.

MessageId=0x78E
Severity=Success
Facility=System
Language=Taiwanese
已超過目前使用者的委派信任刪除配額。
.

MessageId=0x7D0
Severity=Success
Facility=System
Language=Taiwanese
像素格式無效。
.

MessageId=0x7D1
Severity=Success
Facility=System
Language=Taiwanese
指定的驅動程式無效。
.

MessageId=0x7D2
Severity=Success
Facility=System
Language=Taiwanese
視窗樣式或類別屬性對於這個操作無效。
.

MessageId=0x7D3
Severity=Success
Facility=System
Language=Taiwanese
不支援所要求的中繼檔操作。
.

MessageId=0x7D4
Severity=Success
Facility=System
Language=Taiwanese
不支援所要求的轉換操作。
.

MessageId=0x7D5
Severity=Success
Facility=System
Language=Taiwanese
不支援所要求的裁剪操作。
.

MessageId=0x7DA
Severity=Success
Facility=System
Language=Taiwanese
指定的色彩管理模組無效。
.

MessageId=0x7DB
Severity=Success
Facility=System
Language=Taiwanese
指定的色彩設定檔無效。
.

MessageId=0x7DC
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的標記。
.

MessageId=0x7DD
Severity=Success
Facility=System
Language=Taiwanese
缺少必要的標記。
.

MessageId=0x7DE
Severity=Success
Facility=System
Language=Taiwanese
指定的標記已經存在。
.

MessageId=0x7DF
Severity=Success
Facility=System
Language=Taiwanese
指定的色彩設定檔未與任何裝置關聯。
.

MessageId=0x7E0
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的色彩設定檔。
.

MessageId=0x7E1
Severity=Success
Facility=System
Language=Taiwanese
指定的色彩空間無效。
.

MessageId=0x7E2
Severity=Success
Facility=System
Language=Taiwanese
未啟用影像色彩管理。
.

MessageId=0x7E3
Severity=Success
Facility=System
Language=Taiwanese
刪除色彩轉換時發生錯誤。
.

MessageId=0x7E4
Severity=Success
Facility=System
Language=Taiwanese
指定的色彩轉換無效。
.

MessageId=0x7E5
Severity=Success
Facility=System
Language=Taiwanese
指定的轉換與點陣圖的色彩空間不相符。
.

MessageId=0x7E6
Severity=Success
Facility=System
Language=Taiwanese
設定檔中沒有指定的具名色彩索引。
.

MessageId=0x83C
Severity=Success
Facility=System
Language=Taiwanese
已成功建立網路連線，但必須提示使用者輸入不同於最初指定密碼的密碼。
.

MessageId=0x83D
Severity=Success
Facility=System
Language=Taiwanese
已使用預設認證成功建立網路連線。
.

MessageId=0x89A
Severity=Success
Facility=System
Language=Taiwanese
指定的使用者名稱無效。
.

MessageId=0x8CA
Severity=Success
Facility=System
Language=Taiwanese
此網路連線不存在。
.

MessageId=0x961
Severity=Success
Facility=System
Language=Taiwanese
此網路連線有開啟的檔案或擱置中的要求。
.

MessageId=0x962
Severity=Success
Facility=System
Language=Taiwanese
仍然存在使用中的連線。
.

MessageId=0x964
Severity=Success
Facility=System
Language=Taiwanese
裝置正由使用中的處理程序使用，無法中斷連線。
.

MessageId=0xBB8
Severity=Success
Facility=System
Language=Taiwanese
指定的列印監視器不明。
.

MessageId=0xBB9
Severity=Success
Facility=System
Language=Taiwanese
指定的印表機驅動程式目前正在使用中。
.

MessageId=0xBBA
Severity=Success
Facility=System
Language=Taiwanese
找不到多工緩衝處理檔案。
.

MessageId=0xBBB
Severity=Success
Facility=System
Language=Taiwanese
尚未發出 StartDocPrinter 呼叫。
.

MessageId=0xBBC
Severity=Success
Facility=System
Language=Taiwanese
尚未發出 AddJob 呼叫。
.

MessageId=0xBBD
Severity=Success
Facility=System
Language=Taiwanese
已經安裝指定的列印處理器。
.

MessageId=0xBBE
Severity=Success
Facility=System
Language=Taiwanese
已經安裝指定的列印監視器。
.

MessageId=0xBBF
Severity=Success
Facility=System
Language=Taiwanese
指定的列印監視器沒有必要的功能。
.

MessageId=0xBC0
Severity=Success
Facility=System
Language=Taiwanese
指定的列印監視器正在使用中。
.

MessageId=0xBC1
Severity=Success
Facility=System
Language=Taiwanese
印表機佇列中有工作時，不允許執行要求的操作。
.

MessageId=0xBC2
Severity=Success
Facility=System
Language=Taiwanese
要求的操作成功。系統重新啟動後，變更才會生效。
.

MessageId=0xBC3
Severity=Success
Facility=System
Language=Taiwanese
要求的操作成功。服務重新啟動後，變更才會生效。
.

MessageId=0xBC4
Severity=Success
Facility=System
Language=Taiwanese
找不到印表機。
.

MessageId=0xBC5
Severity=Success
Facility=System
Language=Taiwanese
已知印表機驅動程式不可靠。
.

MessageId=0xBC6
Severity=Success
Facility=System
Language=Taiwanese
已知印表機驅動程式會損害系統。
.

MessageId=0xBD0
Severity=Success
Facility=System
Language=Taiwanese
對網路帳戶的要求已取消。
.

MessageId=0xBD1
Severity=Success
Facility=System
Language=Taiwanese
不再支援其他電腦上的郵件槽。
.

MessageId=0xFA0
Severity=Success
Facility=System
Language=Taiwanese
WINS 在處理命令時發生錯誤。
.

MessageId=0xFA1
Severity=Success
Facility=System
Language=Taiwanese
無法刪除本機 WINS。
.

MessageId=0xFA2
Severity=Success
Facility=System
Language=Taiwanese
從檔案匯入失敗。
.

MessageId=0xFA3
Severity=Success
Facility=System
Language=Taiwanese
備份失敗。先前是否進行過完整備份？
.

MessageId=0xFA4
Severity=Success
Facility=System
Language=Taiwanese
備份失敗。請檢查您要將資料庫備份到的目錄。
.

MessageId=0xFA5
Severity=Success
Facility=System
Language=Taiwanese
該名稱不存在於 WINS 資料庫中。
.

MessageId=0xFA6
Severity=Success
Facility=System
Language=Taiwanese
不允許與未設定的夥伴進行複寫。
.

MessageId=0x1004
Severity=Success
Facility=System
Language=Taiwanese
DHCP 用戶端已取得網路上正在使用的 IP 位址。在 DHCP 用戶端能取得新位址之前，將會停用本機介面。
.

MessageId=0x1068
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料提供者無法將傳遞的 GUID 辨識為有效。
.

MessageId=0x1069
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料提供者無法將傳遞的執行個體名稱辨識為有效。
.

MessageId=0x106A
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料提供者無法將傳遞的資料項目識別碼辨識為有效。
.

MessageId=0x106B
Severity=Success
Facility=System
Language=Taiwanese
無法完成 WMI 要求，應該重試。
.

MessageId=0x106C
Severity=Success
Facility=System
Language=Taiwanese
找不到 WMI 資料提供者。
.

MessageId=0x106D
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料提供者參考到尚未登錄的執行個體集。
.

MessageId=0x106E
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料區塊或事件通知已經啟用。
.

MessageId=0x106F
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料區塊已無法使用。
.

MessageId=0x1070
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料服務無法使用。
.

MessageId=0x1071
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料提供者無法執行要求。
.

MessageId=0x1072
Severity=Success
Facility=System
Language=Taiwanese
WMI MOF 資訊無效。
.

MessageId=0x1073
Severity=Success
Facility=System
Language=Taiwanese
WMI 登錄資訊無效。
.

MessageId=0x1074
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料區塊或事件通知已經停用。
.

MessageId=0x1075
Severity=Success
Facility=System
Language=Taiwanese
WMI 資料項目或資料區塊為唯讀。
.

MessageId=0x1076
Severity=Success
Facility=System
Language=Taiwanese
無法變更 WMI 資料項目或資料區塊。
.

MessageId=0x10CC
Severity=Success
Facility=System
Language=Taiwanese
媒體識別碼不代表有效的媒體。
.

MessageId=0x10CD
Severity=Success
Facility=System
Language=Taiwanese
媒體庫識別碼不代表有效的媒體庫。
.

MessageId=0x10CE
Severity=Success
Facility=System
Language=Taiwanese
媒體集區識別碼不代表有效的媒體集區。
.

MessageId=0x10CF
Severity=Success
Facility=System
Language=Taiwanese
磁碟機與媒體不相容，或位於不同的媒體庫中。
.

MessageId=0x10D0
Severity=Success
Facility=System
Language=Taiwanese
媒體目前位於離線媒體庫中，必須上線才能執行此操作。
.

MessageId=0x10D1
Severity=Success
Facility=System
Language=Taiwanese
無法在離線媒體庫上執行此操作。
.

MessageId=0x10D2
Severity=Success
Facility=System
Language=Taiwanese
媒體庫、磁碟機或媒體集區是空的。
.

MessageId=0x10D3
Severity=Success
Facility=System
Language=Taiwanese
媒體庫、磁碟機或媒體集區必須是空的才能執行此操作。
.

MessageId=0x10D4
Severity=Success
Facility=System
Language=Taiwanese
此媒體集區或媒體庫中目前沒有可用的媒體。
.

MessageId=0x10D5
Severity=Success
Facility=System
Language=Taiwanese
此操作所需的資源已停用。
.

MessageId=0x10D6
Severity=Success
Facility=System
Language=Taiwanese
媒體識別碼不代表有效的清潔器。
.

MessageId=0x10D7
Severity=Success
Facility=System
Language=Taiwanese
磁碟機無法清潔或不支援清潔。
.

MessageId=0x10D8
Severity=Success
Facility=System
Language=Taiwanese
物件識別碼不代表有效的物件。
.

MessageId=0x10D9
Severity=Success
Facility=System
Language=Taiwanese
無法讀取或寫入資料庫。
.

MessageId=0x10DA
Severity=Success
Facility=System
Language=Taiwanese
資料庫已滿。
.

MessageId=0x10DB
Severity=Success
Facility=System
Language=Taiwanese
媒體與裝置或媒體集區不相容。
.

MessageId=0x10DC
Severity=Success
Facility=System
Language=Taiwanese
此操作所需的資源不存在。
.

MessageId=0x10DD
Severity=Success
Facility=System
Language=Taiwanese
操作識別碼無效。
.

MessageId=0x10DE
Severity=Success
Facility=System
Language=Taiwanese
媒體未掛載或尚未準備就緒。
.

MessageId=0x10DF
Severity=Success
Facility=System
Language=Taiwanese
裝置尚未準備就緒。
.

MessageId=0x10E0
Severity=Success
Facility=System
Language=Taiwanese
操作員或系統管理員已拒絕該要求。
.

MessageId=0x10E1
Severity=Success
Facility=System
Language=Taiwanese
磁碟機識別碼不代表有效的磁碟機。
.

MessageId=0x10E2
Severity=Success
Facility=System
Language=Taiwanese
媒體庫已滿。沒有可用的插槽。
.

MessageId=0x10E3
Severity=Success
Facility=System
Language=Taiwanese
傳輸器無法存取媒體。
.

MessageId=0x10E4
Severity=Success
Facility=System
Language=Taiwanese
無法將媒體載入磁碟機中。
.

MessageId=0x10E5
Severity=Success
Facility=System
Language=Taiwanese
無法擷取磁碟機的狀態。
.

MessageId=0x10E6
Severity=Success
Facility=System
Language=Taiwanese
無法擷取插槽的狀態。
.

MessageId=0x10E7
Severity=Success
Facility=System
Language=Taiwanese
無法擷取傳輸器的狀態。
.

MessageId=0x10E8
Severity=Success
Facility=System
Language=Taiwanese
無法使用傳輸器，因為它已經在使用中。
.

MessageId=0x10E9
Severity=Success
Facility=System
Language=Taiwanese
無法開啟或關閉插入/退出連接埠。
.

MessageId=0x10EA
Severity=Success
Facility=System
Language=Taiwanese
無法退出媒體，因為它位於磁碟機中。
.

MessageId=0x10EB
Severity=Success
Facility=System
Language=Taiwanese
已保留清潔插槽。
.

MessageId=0x10EC
Severity=Success
Facility=System
Language=Taiwanese
未保留清潔插槽。
.

MessageId=0x10ED
Severity=Success
Facility=System
Language=Taiwanese
清潔匣已執行最大次數的磁碟機清潔。
.

MessageId=0x10EE
Severity=Success
Facility=System
Language=Taiwanese
非預期的媒體上識別碼。
.

MessageId=0x10EF
Severity=Success
Facility=System
Language=Taiwanese
無法刪除此群組或資源中最後一個剩餘的項目。
.

MessageId=0x10F0
Severity=Success
Facility=System
Language=Taiwanese
提供的訊息超過這個參數允許的大小上限。
.

MessageId=0x10F1
Severity=Success
Facility=System
Language=Taiwanese
磁碟區包含系統或分頁檔案。
.

MessageId=0x10F2
Severity=Success
Facility=System
Language=Taiwanese
無法從這個媒體櫃移除媒體類型，因為媒體櫃中至少有一部磁碟機回報支援這個媒體類型。
.

MessageId=0x10F3
Severity=Success
Facility=System
Language=Taiwanese
無法在這個系統上掛載這個離線媒體，因為沒有任何已啟用的可用磁碟機。
.

MessageId=0x10F4
Severity=Success
Facility=System
Language=Taiwanese
磁帶櫃中有清潔卡匣。
.

MessageId=0x10FE
Severity=Success
Facility=System
Language=Taiwanese
遠端儲存服務無法回收該檔案。
.

MessageId=0x10FF
Severity=Success
Facility=System
Language=Taiwanese
遠端儲存服務目前無法運作。
.

MessageId=0x1100
Severity=Success
Facility=System
Language=Taiwanese
遠端儲存服務發生媒體錯誤。
.

MessageId=0x1126
Severity=Success
Facility=System
Language=Taiwanese
該檔案或目錄不是重新分析點。
.

MessageId=0x1127
Severity=Success
Facility=System
Language=Taiwanese
無法設定重新分析點屬性，因為它與現有屬性衝突。
.

MessageId=0x1128
Severity=Success
Facility=System
Language=Taiwanese
重新分析點緩衝區中的資料無效。
.

MessageId=0x1129
Severity=Success
Facility=System
Language=Taiwanese
重新分析點緩衝區中的標記無效。
.

MessageId=0x112A
Severity=Success
Facility=System
Language=Taiwanese
要求中所指定的標記與重新分析點中的標記不符。
.

MessageId=0x1194
Severity=Success
Facility=System
Language=Taiwanese
這個磁碟區不支援單一執行個體儲存。
.

MessageId=0x1389
Severity=Success
Facility=System
Language=Taiwanese
無法將叢集資源移到另一個群組，因為有其他資源相依於它。
.

MessageId=0x138A
Severity=Success
Facility=System
Language=Taiwanese
找不到叢集資源相依性。
.

MessageId=0x138B
Severity=Success
Facility=System
Language=Taiwanese
無法使叢集資源相依於指定的資源，因為它已經相依。
.

MessageId=0x138C
Severity=Success
Facility=System
Language=Taiwanese
叢集資源不在線上。
.

MessageId=0x138D
Severity=Success
Facility=System
Language=Taiwanese
叢集節點無法執行這項作業。
.

MessageId=0x138E
Severity=Success
Facility=System
Language=Taiwanese
叢集資源無法使用。
.

MessageId=0x138F
Severity=Success
Facility=System
Language=Taiwanese
找不到叢集資源。
.

MessageId=0x1390
Severity=Success
Facility=System
Language=Taiwanese
正在關閉叢集。
.

MessageId=0x1391
Severity=Success
Facility=System
Language=Taiwanese
除非叢集節點已關閉，否則無法將該節點從叢集逐出。
.

MessageId=0x1392
Severity=Success
Facility=System
Language=Taiwanese
物件已經存在。
.

MessageId=0x1393
Severity=Success
Facility=System
Language=Taiwanese
物件已經在清單中。
.

MessageId=0x1394
Severity=Success
Facility=System
Language=Taiwanese
叢集群組無法接受任何新要求。
.

MessageId=0x1395
Severity=Success
Facility=System
Language=Taiwanese
找不到叢集群組。
.

MessageId=0x1396
Severity=Success
Facility=System
Language=Taiwanese
因為叢集群組不在線上，所以無法完成作業。
.

MessageId=0x1397
Severity=Success
Facility=System
Language=Taiwanese
叢集節點不是資源的擁有者。
.

MessageId=0x1398
Severity=Success
Facility=System
Language=Taiwanese
叢集節點不是群組的擁有者。
.

MessageId=0x1399
Severity=Success
Facility=System
Language=Taiwanese
無法在指定的資源監視器中建立叢集資源。
.

MessageId=0x139A
Severity=Success
Facility=System
Language=Taiwanese
資源監視器無法使叢集資源上線。
.

MessageId=0x139B
Severity=Success
Facility=System
Language=Taiwanese
因為叢集資源在線上，所以無法完成作業。
.

MessageId=0x139C
Severity=Success
Facility=System
Language=Taiwanese
無法刪除叢集資源或使其離線，因為它是仲裁資源。
.

MessageId=0x139D
Severity=Success
Facility=System
Language=Taiwanese
叢集無法使指定的資源成為仲裁資源，因為它無法作為仲裁資源。
.

MessageId=0x139E
Severity=Success
Facility=System
Language=Taiwanese
叢集軟體正在關閉。
.

MessageId=0x139F
Severity=Success
Facility=System
Language=Taiwanese
群組或資源的狀態不正確，無法執行要求的操作。
.

MessageId=0x13A0
Severity=Success
Facility=System
Language=Taiwanese
內容已儲存，但必須等到下次資源上線時，所有變更才會生效。
.

MessageId=0x13A1
Severity=Success
Facility=System
Language=Taiwanese
叢集無法使指定的資源成為仲裁資源，因為它不屬於共用儲存類別。
.

MessageId=0x13A2
Severity=Success
Facility=System
Language=Taiwanese
無法刪除叢集資源，因為它是核心資源。
.

MessageId=0x13A3
Severity=Success
Facility=System
Language=Taiwanese
仲裁資源上線失敗。
.

MessageId=0x13A4
Severity=Success
Facility=System
Language=Taiwanese
無法成功建立或掛載仲裁記錄。
.

MessageId=0x13A5
Severity=Success
Facility=System
Language=Taiwanese
叢集記錄已損毀。
.

MessageId=0x13A6
Severity=Success
Facility=System
Language=Taiwanese
無法將記錄寫入叢集記錄，因為它超過大小上限。
.

MessageId=0x13A7
Severity=Success
Facility=System
Language=Taiwanese
叢集記錄超過大小上限。
.

MessageId=0x13A8
Severity=Success
Facility=System
Language=Taiwanese
在叢集記錄中找不到檢查點記錄。
.

MessageId=0x13A9
Severity=Success
Facility=System
Language=Taiwanese
沒有足夠的最小所需磁碟空間可供記錄。
.

MessageId=0x13AA
Severity=Success
Facility=System
Language=Taiwanese
叢集節點無法取得仲裁資源的控制權，因為該資源為另一個作用中節點所擁有。
.

MessageId=0x13AB
Severity=Success
Facility=System
Language=Taiwanese
叢集網路無法執行這項作業。
.

MessageId=0x13AC
Severity=Success
Facility=System
Language=Taiwanese
叢集節點無法執行這項作業。
.

MessageId=0x13AD
Severity=Success
Facility=System
Language=Taiwanese
所有的叢集節點都必須在執行中，才能執行這項作業。
.

MessageId=0x13AE
Severity=Success
Facility=System
Language=Taiwanese
叢集資源失敗。
.

MessageId=0x13AF
Severity=Success
Facility=System
Language=Taiwanese
叢集節點無效。
.

MessageId=0x13B0
Severity=Success
Facility=System
Language=Taiwanese
叢集節點已存在。
.

MessageId=0x13B1
Severity=Success
Facility=System
Language=Taiwanese
有節點正在加入叢集。
.

MessageId=0x13B2
Severity=Success
Facility=System
Language=Taiwanese
找不到叢集節點。
.

MessageId=0x13B3
Severity=Success
Facility=System
Language=Taiwanese
找不到叢集本機節點資訊。
.

MessageId=0x13B4
Severity=Success
Facility=System
Language=Taiwanese
叢集網路已存在。
.

MessageId=0x13B5
Severity=Success
Facility=System
Language=Taiwanese
找不到叢集網路。
.

MessageId=0x13B6
Severity=Success
Facility=System
Language=Taiwanese
叢集網路介面已存在。
.

MessageId=0x13B7
Severity=Success
Facility=System
Language=Taiwanese
找不到叢集網路介面。
.

MessageId=0x13B8
Severity=Success
Facility=System
Language=Taiwanese
叢集要求對此物件無效。
.

MessageId=0x13B9
Severity=Success
Facility=System
Language=Taiwanese
叢集網路提供者無效。
.

MessageId=0x13BA
Severity=Success
Facility=System
Language=Taiwanese
叢集節點已關閉。
.

MessageId=0x13BB
Severity=Success
Facility=System
Language=Taiwanese
無法連線到叢集節點。
.

MessageId=0x13BC
Severity=Success
Facility=System
Language=Taiwanese
該叢集節點不是叢集的成員。
.

MessageId=0x13BD
Severity=Success
Facility=System
Language=Taiwanese
沒有正在進行的叢集加入作業。
.

MessageId=0x13BE
Severity=Success
Facility=System
Language=Taiwanese
叢集網路無效。
.

MessageId=0x13C0
Severity=Success
Facility=System
Language=Taiwanese
叢集節點已啟動。
.

MessageId=0x13C1
Severity=Success
Facility=System
Language=Taiwanese
叢集 IP 位址已被使用。
.

MessageId=0x13C2
Severity=Success
Facility=System
Language=Taiwanese
叢集節點未暫停。
.

MessageId=0x13C3
Severity=Success
Facility=System
Language=Taiwanese
沒有可用的叢集安全性內容。
.

MessageId=0x13C4
Severity=Success
Facility=System
Language=Taiwanese
叢集網路未設定為用於叢集內部通訊。
.

MessageId=0x13C5
Severity=Success
Facility=System
Language=Taiwanese
叢集節點已經啟動。
.

MessageId=0x13C6
Severity=Success
Facility=System
Language=Taiwanese
叢集節點已經關閉。
.

MessageId=0x13C7
Severity=Success
Facility=System
Language=Taiwanese
叢集網路已經上線。
.

MessageId=0x13C8
Severity=Success
Facility=System
Language=Taiwanese
叢集網路已經離線。
.

MessageId=0x13C9
Severity=Success
Facility=System
Language=Taiwanese
該叢集節點已是叢集的成員。
.

MessageId=0x13CA
Severity=Success
Facility=System
Language=Taiwanese
此叢集網路是唯一設定用於兩個或多個使用中叢集節點之間內部通訊的網路。無法從此網路移除內部通訊功能。
.

MessageId=0x13CB
Severity=Success
Facility=System
Language=Taiwanese
一個或多個叢集資源依賴此網路為用戶端提供服務。無法從此網路移除用戶端存取功能。
.

MessageId=0x13CC
Severity=Success
Facility=System
Language=Taiwanese
無法對該叢集資源執行此作業，因為它是仲裁資源。您不能讓仲裁資源離線或修改其可能的擁有者清單。
.

MessageId=0x13CD
Severity=Success
Facility=System
Language=Taiwanese
不允許叢集仲裁資源有任何相依性。
.

MessageId=0x13CE
Severity=Success
Facility=System
Language=Taiwanese
叢集節點已暫停。
.

MessageId=0x13CF
Severity=Success
Facility=System
Language=Taiwanese
無法讓叢集資源上線。擁有者節點無法執行此資源。
.

MessageId=0x13D0
Severity=Success
Facility=System
Language=Taiwanese
叢集節點尚未準備好執行要求的作業。
.

MessageId=0x13D1
Severity=Success
Facility=System
Language=Taiwanese
叢集節點正在關閉。
.

MessageId=0x13D2
Severity=Success
Facility=System
Language=Taiwanese
叢集加入作業已中止。
.

MessageId=0x13D3
Severity=Success
Facility=System
Language=Taiwanese
由於加入的節點與其發起節點之間的軟體版本不相容，叢集加入作業失敗。
.

MessageId=0x13D4
Severity=Success
Facility=System
Language=Taiwanese
無法建立此資源，因為叢集已達到其可監視的資源數量上限。
.

MessageId=0x13D5
Severity=Success
Facility=System
Language=Taiwanese
在加入或建立叢集作業期間，系統組態已變更。加入或建立作業已中止。
.

MessageId=0x13D6
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的資源類型。
.

MessageId=0x13D7
Severity=Success
Facility=System
Language=Taiwanese
指定的節點不支援此類型的資源。這可能是因為版本不一致，或此節點上缺少資源 DLL 所致。
.

MessageId=0x13D8
Severity=Success
Facility=System
Language=Taiwanese
此資源 DLL 不支援指定的資源名稱。這可能是因為提供給資源 DLL 的名稱錯誤（或已變更）。
.

MessageId=0x13D9
Severity=Success
Facility=System
Language=Taiwanese
無法向 RPC 伺服器註冊任何驗證套件。
.

MessageId=0x13DA
Severity=Success
Facility=System
Language=Taiwanese
無法讓該群組上線，因為該群組的擁有者不在該群組的慣用清單中。若要變更該群組的擁有者節點，請移動該群組。
.

MessageId=0x13DB
Severity=Success
Facility=System
Language=Taiwanese
加入作業失敗，因為叢集資料庫序號已變更或與鎖定節點不相容。如果在加入期間叢集資料庫正在變更，則在加入作業期間可能會發生這種情況。
.

MessageId=0x13DC
Severity=Success
Facility=System
Language=Taiwanese
當資源處於目前狀態時，資源監視器不允許執行失敗作業。如果資源處於擱置狀態，則可能會發生這種情況。
.

MessageId=0x13DD
Severity=Success
Facility=System
Language=Taiwanese
非鎖定器程式碼收到保留鎖定以進行全域更新的要求。
.

MessageId=0x13DE
Severity=Success
Facility=System
Language=Taiwanese
叢集服務找不到仲裁磁碟。
.

MessageId=0x13DF
Severity=Success
Facility=System
Language=Taiwanese
備份的叢集資料庫可能已損毀。
.

MessageId=0x13E0
Severity=Success
Facility=System
Language=Taiwanese
此叢集節點中已存在 DFS 根目錄。
.

MessageId=0x13E1
Severity=Success
Facility=System
Language=Taiwanese
嘗試修改資源內容失敗，因為它與另一個現有內容衝突。
.

MessageId=0x1702
Severity=Success
Facility=System
Language=Taiwanese
嘗試執行與節點目前成員資格狀態不相容的操作。
.

MessageId=0x1703
Severity=Success
Facility=System
Language=Taiwanese
仲裁資源不包含仲裁記錄。
.

MessageId=0x1704
Severity=Success
Facility=System
Language=Taiwanese
成員資格引擎要求關閉此節點上的叢集服務。
.

MessageId=0x1705
Severity=Success
Facility=System
Language=Taiwanese
加入操作失敗，因為正在加入的節點之叢集執行個體識別碼與贊助節點的叢集執行個體識別碼不相符。
.

MessageId=0x1706
Severity=Success
Facility=System
Language=Taiwanese
找不到與指定 IP 位址相符的網路。請同時指定子網路遮罩和叢集網路。
.

MessageId=0x1707
Severity=Success
Facility=System
Language=Taiwanese
內容的實際資料類型與內容的預期資料類型不相符。
.

MessageId=0x1708
Severity=Success
Facility=System
Language=Taiwanese
已成功將叢集節點從叢集逐出，但尚未清除該節點。有可用的延伸狀態資訊可說明未清除該節點的原因。
.

MessageId=0x1709
Severity=Success
Facility=System
Language=Taiwanese
為資源的內容指定的兩個或多個參數值發生衝突。
.

MessageId=0x170A
Severity=Success
Facility=System
Language=Taiwanese
這部電腦無法成為叢集的成員。
.

MessageId=0x170B
Severity=Success
Facility=System
Language=Taiwanese
這部電腦無法成為叢集的成員，因為它未安裝正確版本的 Windows。
.

MessageId=0x170C
Severity=Success
Facility=System
Language=Taiwanese
無法使用指定的叢集名稱建立叢集，因為該叢集名稱已經在使用中。請為叢集指定其他名稱。
.

MessageId=0x170D
Severity=Success
Facility=System
Language=Taiwanese
已經認可叢集設定動作。
.

MessageId=0x170E
Severity=Success
Facility=System
Language=Taiwanese
無法回復叢集設定動作。
.

MessageId=0x170F
Severity=Success
Facility=System
Language=Taiwanese
指派給某個節點上系統磁碟的磁碟機代號與指派給另一個節點上磁碟的磁碟機代號發生衝突。
.

MessageId=0x1710
Severity=Success
Facility=System
Language=Taiwanese
叢集中的一個或多個節點正在執行不支援此作業的 Windows 版本。
.

MessageId=0x1711
Severity=Success
Facility=System
Language=Taiwanese
對應電腦帳戶的名稱與此資源的「網路名稱」不相符。
.

MessageId=0x1712
Severity=Success
Facility=System
Language=Taiwanese
沒有可用的網路介面卡。
.

MessageId=0x1713
Severity=Success
Facility=System
Language=Taiwanese
叢集節點已遭毒化。
.

MessageId=0x1770
Severity=Success
Facility=System
Language=Taiwanese
無法加密指定的檔案。
.

MessageId=0x1771
Severity=Success
Facility=System
Language=Taiwanese
無法解密指定的檔案。
.

MessageId=0x1772
Severity=Success
Facility=System
Language=Taiwanese
指定的檔案已加密，且使用者沒有能力解密。
.

MessageId=0x1773
Severity=Success
Facility=System
Language=Taiwanese
沒有為此系統設定有效的加密復原原則。
.

MessageId=0x1774
Severity=Success
Facility=System
Language=Taiwanese
此系統未載入所需的加密驅動程式。
.

MessageId=0x1775
Severity=Success
Facility=System
Language=Taiwanese
該檔案所使用的加密驅動程式與目前載入的不同。
.

MessageId=0x1776
Severity=Success
Facility=System
Language=Taiwanese
沒有為使用者定義 EFS 金鑰。
.

MessageId=0x1777
Severity=Success
Facility=System
Language=Taiwanese
指定的檔案未加密。
.

MessageId=0x1778
Severity=Success
Facility=System
Language=Taiwanese
指定的檔案不是所定義的 EFS 匯出格式。
.

MessageId=0x1779
Severity=Success
Facility=System
Language=Taiwanese
指定的檔案是唯讀的。
.

MessageId=0x177A
Severity=Success
Facility=System
Language=Taiwanese
此目錄已停用加密。
.

MessageId=0x177B
Severity=Success
Facility=System
Language=Taiwanese
遠端加密作業不信任此伺服器。
.

MessageId=0x177C
Severity=Success
Facility=System
Language=Taiwanese
為此系統設定的復原原則包含無效的復原憑證。
.

MessageId=0x177D
Severity=Success
Facility=System
Language=Taiwanese
來源檔案上使用的加密演算法需要比目的檔案更大的金鑰緩衝區。
.

MessageId=0x177E
Severity=Success
Facility=System
Language=Taiwanese
該磁碟分割不支援檔案加密。
.

MessageId=0x177F
Severity=Success
Facility=System
Language=Taiwanese
此電腦已停用檔案加密。
.

MessageId=0x1780
Severity=Success
Facility=System
Language=Taiwanese
需要較新的系統才能解密此加密檔案。
.

MessageId=0x17E6
Severity=Success
Facility=System
Language=Taiwanese
此工作群組的伺服器清單目前無法使用。
.

MessageId=0x1838
Severity=Success
Facility=System
Language=Taiwanese
工作排程器服務必須設定為在系統帳戶中執行才能正常運作。個別工作可設定為在其他帳戶中執行。
.

MessageId=0x1B59
Severity=Success
Facility=System
Language=Taiwanese
指定的工作階段名稱無效。
.

MessageId=0x1B5A
Severity=Success
Facility=System
Language=Taiwanese
指定的通訊協定驅動程式無效。
.

MessageId=0x1B5B
Severity=Success
Facility=System
Language=Taiwanese
在系統路徑中找不到指定的通訊協定驅動程式。
.

MessageId=0x1B5C
Severity=Success
Facility=System
Language=Taiwanese
在系統路徑中找不到指定的終端機連線驅動程式。
.

MessageId=0x1B5D
Severity=Success
Facility=System
Language=Taiwanese
無法為此工作階段建立用於事件記錄的登錄機碼。
.

MessageId=0x1B5E
Severity=Success
Facility=System
Language=Taiwanese
系統上已存在同名的服務。
.

MessageId=0x1B5F
Severity=Success
Facility=System
Language=Taiwanese
此工作階段上有一個擱置中的關閉作業。
.

MessageId=0x1B60
Severity=Success
Facility=System
Language=Taiwanese
沒有可用的閒置輸出緩衝區。
.

MessageId=0x1B61
Severity=Success
Facility=System
Language=Taiwanese
找不到 MODEM.INF 檔案。
.

MessageId=0x1B62
Severity=Success
Facility=System
Language=Taiwanese
在 MODEM.INF 中找不到數據機名稱。
.

MessageId=0x1B63
Severity=Success
Facility=System
Language=Taiwanese
數據機不接受傳送給它的命令。請確認設定的數據機名稱是否與連接的數據機相符。
.

MessageId=0x1B64
Severity=Success
Facility=System
Language=Taiwanese
數據機未回應傳送給它的命令。請確認數據機已正確接線並開啟電源。
.

MessageId=0x1B65
Severity=Success
Facility=System
Language=Taiwanese
載波偵測失敗，或是因為中斷連線而導致載波中斷。
.

MessageId=0x1B66
Severity=Success
Facility=System
Language=Taiwanese
在規定的時間內未偵測到撥號音。請確認電話線已正確連接且運作正常。
.

MessageId=0x1B67
Severity=Success
Facility=System
Language=Taiwanese
回撥時在遠端站台偵測到忙線訊號。
.

MessageId=0x1B68
Severity=Success
Facility=System
Language=Taiwanese
回撥時在遠端站台偵測到語音。
.

MessageId=0x1B69
Severity=Success
Facility=System
Language=Taiwanese
傳輸驅動程式錯誤
.

MessageId=0x1B6E
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的工作階段。
.

MessageId=0x1B6F
Severity=Success
Facility=System
Language=Taiwanese
指定的工作階段名稱已經在使用中。
.

MessageId=0x1B70
Severity=Success
Facility=System
Language=Taiwanese
無法完成要求的操作，因為終端機連線目前正忙於處理連線、中斷連線、重設或刪除作業。
.

MessageId=0x1B71
Severity=Success
Facility=System
Language=Taiwanese
已嘗試連線到目前用戶端不支援其視訊模式的工作階段。
.

MessageId=0x1B7B
Severity=Success
Facility=System
Language=Taiwanese
應用程式嘗試啟用 DOS 圖形模式。不支援 DOS 圖形模式。
.

MessageId=0x1B7D
Severity=Success
Facility=System
Language=Taiwanese
您的互動式登入權限已停用。請連絡您的系統管理員。
.

MessageId=0x1B7E
Severity=Success
Facility=System
Language=Taiwanese
要求的作業只能在系統主控台上執行。這通常是因為驅動程式或系統 DLL 需要直接存取主控台所致。
.

MessageId=0x1B80
Severity=Success
Facility=System
Language=Taiwanese
用戶端無法回應伺服器連線訊息。
.

MessageId=0x1B81
Severity=Success
Facility=System
Language=Taiwanese
不支援中斷主控台工作階段的連線。
.

MessageId=0x1B82
Severity=Success
Facility=System
Language=Taiwanese
不支援將已中斷連線的工作階段重新連線到主控台。
.

MessageId=0x1B84
Severity=Success
Facility=System
Language=Taiwanese
從遠端控制另一個工作階段的要求遭到拒絕。
.

MessageId=0x1B85
Severity=Success
Facility=System
Language=Taiwanese
要求的工作階段存取遭到拒絕。
.

MessageId=0x1B89
Severity=Success
Facility=System
Language=Taiwanese
指定的終端機連線驅動程式無效。
.

MessageId=0x1B8A
Severity=Success
Facility=System
Language=Taiwanese
無法從遠端控制要求的工作階段。這可能是因為工作階段已中斷連線，或是目前沒有使用者登入。
.

MessageId=0x1B8B
Severity=Success
Facility=System
Language=Taiwanese
要求的工作階段未設定為允許遠端控制。
.

MessageId=0x1B8C
Severity=Success
Facility=System
Language=Taiwanese
您連線到此終端機伺服器的要求已遭拒絕。您的終端機伺服器用戶端授權號碼目前正由其他使用者使用。請致電您的系統管理員以取得唯一的授權號碼。
.

MessageId=0x1B8D
Severity=Success
Facility=System
Language=Taiwanese
您連線到此終端機伺服器的要求已遭拒絕。尚未為此終端機伺服器用戶端複本輸入終端機伺服器用戶端授權號碼。請連絡您的系統管理員。
.

MessageId=0x1B8E
Severity=Success
Facility=System
Language=Taiwanese
系統已達到其授權登入限制。請稍後再試。
.

MessageId=0x1B8F
Severity=Success
Facility=System
Language=Taiwanese
您使用的用戶端未獲得使用此系統的授權。您的登入要求遭到拒絕。
.

MessageId=0x1B90
Severity=Success
Facility=System
Language=Taiwanese
系統授權已過期。您的登入要求遭到拒絕。
.

MessageId=0x1B91
Severity=Success
Facility=System
Language=Taiwanese
無法終止遠端控制，因為目前並未從遠端控制指定的工作階段。
.

MessageId=0x1B92
Severity=Success
Facility=System
Language=Taiwanese
主控台的遠端控制已終止，因為顯示模式已變更。不支援在遠端控制工作階段中變更顯示模式。
.

MessageId=0x1B93
Severity=Success
Facility=System
Language=Taiwanese
此安裝的啟用已重設達最大次數上限。將不會清除您的啟用計時器。
.

MessageId=0x1B94
Severity=Success
Facility=System
Language=Taiwanese
遠端登入目前已停用。
.

MessageId=0x1B95
Severity=Success
Facility=System
Language=Taiwanese
您沒有存取此工作階段所需的適當加密層級。
.

MessageId=0x1B96
Severity=Success
Facility=System
Language=Taiwanese
使用者 %s\\%s 目前已登入這部電腦。只有目前的使用者或系統管理員可以登入這部電腦。
.

MessageId=0x1B97
Severity=Success
Facility=System
Language=Taiwanese
使用者 %s\\%s 已登入這部電腦的主控台。您目前沒有登入權限。若要解決此問題，請連絡 %s\\%s 並請他們登出。
.

MessageId=0x1B98
Severity=Success
Facility=System
Language=Taiwanese
因為帳戶限制，所以無法讓您登入。
.

MessageId=0x1B99
Severity=Success
Facility=System
Language=Taiwanese
RDP 通訊協定元件 %2 在通訊協定資料流中偵測到錯誤，並已中斷用戶端連線。
.

MessageId=0x1B9A
Severity=Success
Facility=System
Language=Taiwanese
用戶端磁碟機對應服務已在終端機連線上連線。
.

MessageId=0x1B9B
Severity=Success
Facility=System
Language=Taiwanese
用戶端磁碟機對應服務已在終端機連線上中斷連線。
.

MessageId=0x1F41
Severity=Success
Facility=System
Language=Taiwanese
檔案複寫服務 API 呼叫不正確。
.

MessageId=0x1F42
Severity=Success
Facility=System
Language=Taiwanese
無法啟動檔案複寫服務。
.

MessageId=0x1F43
Severity=Success
Facility=System
Language=Taiwanese
無法停止檔案複寫服務。
.

MessageId=0x1F44
Severity=Success
Facility=System
Language=Taiwanese
檔案複寫服務 API 已終止要求。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F45
Severity=Success
Facility=System
Language=Taiwanese
檔案複寫服務已終止要求。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F46
Severity=Success
Facility=System
Language=Taiwanese
無法連絡檔案複寫服務。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F47
Severity=Success
Facility=System
Language=Taiwanese
因為使用者的權限不足，檔案複寫服務無法滿足要求。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F48
Severity=Success
Facility=System
Language=Taiwanese
因為沒有經過驗證的 RPC 可用，檔案複寫服務無法滿足要求。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F49
Severity=Success
Facility=System
Language=Taiwanese
因為使用者在網域控制站上的權限不足，檔案複寫服務無法滿足要求。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F4A
Severity=Success
Facility=System
Language=Taiwanese
因為網域控制站上沒有經過驗證的 RPC 可用，檔案複寫服務無法滿足要求。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F4B
Severity=Success
Facility=System
Language=Taiwanese
檔案複寫服務無法與網域控制站上的檔案複寫服務通訊。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F4C
Severity=Success
Facility=System
Language=Taiwanese
網域控制站上的檔案複寫服務無法與這部電腦上的檔案複寫服務通訊。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F4D
Severity=Success
Facility=System
Language=Taiwanese
因為內部錯誤，檔案複寫服務無法填入系統磁碟區。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F4E
Severity=Success
Facility=System
Language=Taiwanese
因為內部逾時，檔案複寫服務無法填入系統磁碟區。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F4F
Severity=Success
Facility=System
Language=Taiwanese
檔案複寫服務無法處理要求。系統磁碟區正忙於先前的要求。
.

MessageId=0x1F50
Severity=Success
Facility=System
Language=Taiwanese
因為內部錯誤，檔案複寫服務無法停止複寫系統磁碟區。事件記錄檔中可能有詳細資訊。
.

MessageId=0x1F51
Severity=Success
Facility=System
Language=Taiwanese
檔案複寫服務偵測到無效的參數。
.

MessageId=0x2008
Severity=Success
Facility=System
Language=Taiwanese
安裝目錄服務時發生錯誤。如需詳細資訊，請參閱事件記錄檔。
.

MessageId=0x2009
Severity=Success
Facility=System
Language=Taiwanese
目錄服務已在本機評估群組成員資格。
.

MessageId=0x200A
Severity=Success
Facility=System
Language=Taiwanese
指定的目錄服務屬性或值不存在。
.

MessageId=0x200B
Severity=Success
Facility=System
Language=Taiwanese
指定給目錄服務的屬性語法無效。
.

MessageId=0x200C
Severity=Success
Facility=System
Language=Taiwanese
指定給目錄服務的屬性類型未定義。
.

MessageId=0x200D
Severity=Success
Facility=System
Language=Taiwanese
指定的目錄服務屬性或值已經存在。
.

MessageId=0x200E
Severity=Success
Facility=System
Language=Taiwanese
目錄服務忙碌中。
.

MessageId=0x200F
Severity=Success
Facility=System
Language=Taiwanese
無法使用目錄服務。
.

MessageId=0x2010
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法配置相對識別碼。
.

MessageId=0x2011
Severity=Success
Facility=System
Language=Taiwanese
目錄服務已耗盡相對識別碼集區。
.

MessageId=0x2012
Severity=Success
Facility=System
Language=Taiwanese
無法執行要求的操作，因為目錄服務不是該類型操作的主控。
.

MessageId=0x2013
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法初始化配置相對識別碼的子系統。
.

MessageId=0x2014
Severity=Success
Facility=System
Language=Taiwanese
要求的操作未滿足與物件類別相關聯的一或多個限制條件。
.

MessageId=0x2015
Severity=Success
Facility=System
Language=Taiwanese
目錄服務只能對分葉物件執行要求的操作。
.

MessageId=0x2016
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法對物件的 RDN 屬性執行要求的操作。
.

MessageId=0x2017
Severity=Success
Facility=System
Language=Taiwanese
目錄服務偵測到嘗試修改物件的物件類別。
.

MessageId=0x2018
Severity=Success
Facility=System
Language=Taiwanese
無法執行要求的跨網域移動操作。
.

MessageId=0x2019
Severity=Success
Facility=System
Language=Taiwanese
無法連絡全域編錄伺服器。
.

MessageId=0x201A
Severity=Success
Facility=System
Language=Taiwanese
原則物件是共用的，只能在根位置修改。
.

MessageId=0x201B
Severity=Success
Facility=System
Language=Taiwanese
原則物件不存在。
.

MessageId=0x201C
Severity=Success
Facility=System
Language=Taiwanese
要求的原則資訊只存在於目錄服務中。
.

MessageId=0x201D
Severity=Success
Facility=System
Language=Taiwanese
網域控制站升級目前處於使用中狀態。
.

MessageId=0x201E
Severity=Success
Facility=System
Language=Taiwanese
網域控制站升級目前未處於使用中狀態
.

MessageId=0x2020
Severity=Success
Facility=System
Language=Taiwanese
發生操作錯誤。
.

MessageId=0x2021
Severity=Success
Facility=System
Language=Taiwanese
發生通訊協定錯誤。
.

MessageId=0x2022
Severity=Success
Facility=System
Language=Taiwanese
已超過此要求的時間限制。
.

MessageId=0x2023
Severity=Success
Facility=System
Language=Taiwanese
已超過此要求的大小限制。
.

MessageId=0x2024
Severity=Success
Facility=System
Language=Taiwanese
已超過此要求的系統管理限制。
.

MessageId=0x2025
Severity=Success
Facility=System
Language=Taiwanese
比較回應為假。
.

MessageId=0x2026
Severity=Success
Facility=System
Language=Taiwanese
比較回應為真。
.

MessageId=0x2027
Severity=Success
Facility=System
Language=Taiwanese
伺服器不支援要求的驗證方法。
.

MessageId=0x2028
Severity=Success
Facility=System
Language=Taiwanese
此伺服器需要更安全的驗證方法。
.

MessageId=0x2029
Severity=Success
Facility=System
Language=Taiwanese
驗證不當。
.

MessageId=0x202A
Severity=Success
Facility=System
Language=Taiwanese
驗證機制不明。
.

MessageId=0x202B
Severity=Success
Facility=System
Language=Taiwanese
伺服器傳回了轉介。
.

MessageId=0x202C
Severity=Success
Facility=System
Language=Taiwanese
伺服器不支援要求的重要擴充功能。
.

MessageId=0x202D
Severity=Success
Facility=System
Language=Taiwanese
此要求需要安全連線。
.

MessageId=0x202E
Severity=Success
Facility=System
Language=Taiwanese
比對不當。
.

MessageId=0x202F
Severity=Success
Facility=System
Language=Taiwanese
發生限制條件違規。
.

MessageId=0x2030
Severity=Success
Facility=System
Language=Taiwanese
伺服器上沒有這個物件。
.

MessageId=0x2031
Severity=Success
Facility=System
Language=Taiwanese
別名發生問題。
.

MessageId=0x2032
Severity=Success
Facility=System
Language=Taiwanese
指定了無效的 dn 語法。
.

MessageId=0x2033
Severity=Success
Facility=System
Language=Taiwanese
該物件為分葉物件。
.

MessageId=0x2034
Severity=Success
Facility=System
Language=Taiwanese
取消參照別名時發生問題。
.

MessageId=0x2035
Severity=Success
Facility=System
Language=Taiwanese
伺服器不願意處理該要求。
.

MessageId=0x2036
Severity=Success
Facility=System
Language=Taiwanese
偵測到迴圈。
.

MessageId=0x2037
Severity=Success
Facility=System
Language=Taiwanese
發生命名違規。
.

MessageId=0x2038
Severity=Success
Facility=System
Language=Taiwanese
結果集太大。
.

MessageId=0x2039
Severity=Success
Facility=System
Language=Taiwanese
該操作會影響多個 DSA
.

MessageId=0x203A
Severity=Success
Facility=System
Language=Taiwanese
伺服器無法運作。
.

MessageId=0x203B
Severity=Success
Facility=System
Language=Taiwanese
發生本機錯誤。
.

MessageId=0x203C
Severity=Success
Facility=System
Language=Taiwanese
發生編碼錯誤。
.

MessageId=0x203D
Severity=Success
Facility=System
Language=Taiwanese
發生解碼錯誤。
.

MessageId=0x203E
Severity=Success
Facility=System
Language=Taiwanese
無法辨識搜尋篩選條件。
.

MessageId=0x203F
Severity=Success
Facility=System
Language=Taiwanese
一或多個參數不合法。
.

MessageId=0x2040
Severity=Success
Facility=System
Language=Taiwanese
不支援指定的方法。
.

MessageId=0x2041
Severity=Success
Facility=System
Language=Taiwanese
未傳回任何結果。
.

MessageId=0x2042
Severity=Success
Facility=System
Language=Taiwanese
伺服器不支援指定的控制項。
.

MessageId=0x2043
Severity=Success
Facility=System
Language=Taiwanese
用戶端偵測到轉介迴圈。
.

MessageId=0x2044
Severity=Success
Facility=System
Language=Taiwanese
超過預先設定的轉介限制。
.

MessageId=0x2045
Severity=Success
Facility=System
Language=Taiwanese
搜尋需要 SORT 控制項。
.

MessageId=0x2046
Severity=Success
Facility=System
Language=Taiwanese
搜尋結果超過指定的位移範圍。
.

MessageId=0x206D
Severity=Success
Facility=System
Language=Taiwanese
根物件必須是命名內容的開頭。根物件不能有具現化的父物件。
.

MessageId=0x206E
Severity=Success
Facility=System
Language=Taiwanese
無法執行新增複本操作。命名內容必須為可寫入，才能建立複本。
.

MessageId=0x206F
Severity=Success
Facility=System
Language=Taiwanese
發生對結構描述中未定義之屬性的參照。
.

MessageId=0x2070
Severity=Success
Facility=System
Language=Taiwanese
已超過物件的大小上限。
.

MessageId=0x2071
Severity=Success
Facility=System
Language=Taiwanese
嘗試將物件新增至目錄，但使用的名稱已在使用中。
.

MessageId=0x2072
Severity=Success
Facility=System
Language=Taiwanese
嘗試新增一個在結構描述中未定義 RDN 之類別的物件。
.

MessageId=0x2073
Severity=Success
Facility=System
Language=Taiwanese
嘗試使用非結構描述中定義的 RDN 來新增物件。
.

MessageId=0x2074
Severity=Success
Facility=System
Language=Taiwanese
在物件上找不到任何要求的屬性。
.

MessageId=0x2075
Severity=Success
Facility=System
Language=Taiwanese
使用者緩衝區太小。
.

MessageId=0x2076
Severity=Success
Facility=System
Language=Taiwanese
操作中指定的屬性不存在於該物件上。
.

MessageId=0x2077
Severity=Success
Facility=System
Language=Taiwanese
不合法的修改操作。不允許修改的某些部分。
.

MessageId=0x2078
Severity=Success
Facility=System
Language=Taiwanese
指定的物件太大。
.

MessageId=0x2079
Severity=Success
Facility=System
Language=Taiwanese
指定的執行個體類型無效。
.

MessageId=0x207A
Severity=Success
Facility=System
Language=Taiwanese
必須在主要 DSA 上執行此操作。
.

MessageId=0x207B
Severity=Success
Facility=System
Language=Taiwanese
必須指定物件類別屬性。
.

MessageId=0x207C
Severity=Success
Facility=System
Language=Taiwanese
遺漏必要的屬性。
.

MessageId=0x207D
Severity=Success
Facility=System
Language=Taiwanese
嘗試修改物件，以包含對其類別不合法的屬性
.

MessageId=0x207E
Severity=Success
Facility=System
Language=Taiwanese
指定的屬性已存在於該物件上。
.

MessageId=0x2080
Severity=Success
Facility=System
Language=Taiwanese
指定的屬性不存在，或沒有值。
.

MessageId=0x2081
Severity=Success
Facility=System
Language=Taiwanese
為只能有一個值的屬性指定了多個值。
.

MessageId=0x2082
Severity=Success
Facility=System
Language=Taiwanese
屬性的值不在可接受的值範圍內。
.

MessageId=0x2083
Severity=Success
Facility=System
Language=Taiwanese
指定的值已存在。
.

MessageId=0x2084
Severity=Success
Facility=System
Language=Taiwanese
因為物件上沒有該屬性，所以無法將其移除。
.

MessageId=0x2085
Severity=Success
Facility=System
Language=Taiwanese
因為物件上沒有該屬性值，所以無法將其移除。
.

MessageId=0x2086
Severity=Success
Facility=System
Language=Taiwanese
指定的根物件不能是子參照。
.

MessageId=0x2087
Severity=Success
Facility=System
Language=Taiwanese
不允許鏈結。
.

MessageId=0x2088
Severity=Success
Facility=System
Language=Taiwanese
不允許鏈結評估。
.

MessageId=0x2089
Severity=Success
Facility=System
Language=Taiwanese
無法執行操作，因為物件的父物件未具現化或已刪除。
.

MessageId=0x208A
Severity=Success
Facility=System
Language=Taiwanese
不允許使用別名作為父物件。別名是分葉物件。
.

MessageId=0x208B
Severity=Success
Facility=System
Language=Taiwanese
物件與父物件必須屬於相同類型，兩者皆為主要物件或兩者皆為複本。
.

MessageId=0x208C
Severity=Success
Facility=System
Language=Taiwanese
因為子物件存在，所以無法執行操作。此操作只能在分葉物件上執行。
.

MessageId=0x208D
Severity=Success
Facility=System
Language=Taiwanese
找不到目錄物件。
.

MessageId=0x208E
Severity=Success
Facility=System
Language=Taiwanese
遺漏已設定別名的物件。
.

MessageId=0x208F
Severity=Success
Facility=System
Language=Taiwanese
物件名稱的語法不正確。
.

MessageId=0x2090
Severity=Success
Facility=System
Language=Taiwanese
不允許別名參照另一個別名。
.

MessageId=0x2091
Severity=Success
Facility=System
Language=Taiwanese
無法取消參照別名。
.

MessageId=0x2092
Severity=Success
Facility=System
Language=Taiwanese
操作超出範圍。
.

MessageId=0x2093
Severity=Success
Facility=System
Language=Taiwanese
操作無法繼續，因為正在移除物件。
.

MessageId=0x2094
Severity=Success
Facility=System
Language=Taiwanese
無法刪除 DSA 物件。
.

MessageId=0x2095
Severity=Success
Facility=System
Language=Taiwanese
發生目錄服務錯誤。
.

MessageId=0x2096
Severity=Success
Facility=System
Language=Taiwanese
只能在內部主要 DSA 物件上執行此操作。
.

MessageId=0x2097
Severity=Success
Facility=System
Language=Taiwanese
物件必須屬於 DSA 類別。
.

MessageId=0x2098
Severity=Success
Facility=System
Language=Taiwanese
存取權限不足，無法執行操作。
.

MessageId=0x2099
Severity=Success
Facility=System
Language=Taiwanese
無法新增物件，因為父物件不在可能的上層清單中。
.

MessageId=0x209A
Severity=Success
Facility=System
Language=Taiwanese
不允許存取該屬性，因為該屬性為安全性帳戶管理員 (SAM) 所擁有。
.

MessageId=0x209B
Severity=Success
Facility=System
Language=Taiwanese
名稱包含太多部分。
.

MessageId=0x209C
Severity=Success
Facility=System
Language=Taiwanese
名稱太長。
.

MessageId=0x209D
Severity=Success
Facility=System
Language=Taiwanese
名稱值太長。
.

MessageId=0x209E
Severity=Success
Facility=System
Language=Taiwanese
目錄服務在剖析名稱時發生錯誤。
.

MessageId=0x209F
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法取得名稱的屬性類型。
.

MessageId=0x20A0
Severity=Success
Facility=System
Language=Taiwanese
該名稱並未識別物件；該名稱識別幻影。
.

MessageId=0x20A1
Severity=Success
Facility=System
Language=Taiwanese
安全性描述元太短。
.

MessageId=0x20A2
Severity=Success
Facility=System
Language=Taiwanese
安全性描述元無效。
.

MessageId=0x20A3
Severity=Success
Facility=System
Language=Taiwanese
無法為已刪除的物件建立名稱。
.

MessageId=0x20A4
Severity=Success
Facility=System
Language=Taiwanese
新子參考的父項目必須存在。
.

MessageId=0x20A5
Severity=Success
Facility=System
Language=Taiwanese
物件必須是命名內容。
.

MessageId=0x20A6
Severity=Success
Facility=System
Language=Taiwanese
不允許新增系統所擁有的屬性。
.

MessageId=0x20A7
Severity=Success
Facility=System
Language=Taiwanese
物件的類別必須是結構化的；您無法具現化抽象類別。
.

MessageId=0x20A8
Severity=Success
Facility=System
Language=Taiwanese
找不到結構描述物件。
.

MessageId=0x20A9
Severity=Success
Facility=System
Language=Taiwanese
已經存在具有此 GUID 的本機物件（非作用中或作用中）。
.

MessageId=0x20AA
Severity=Success
Facility=System
Language=Taiwanese
無法對反向連結執行此操作。
.

MessageId=0x20AB
Severity=Success
Facility=System
Language=Taiwanese
找不到指定命名內容的交叉參考。
.

MessageId=0x20AC
Severity=Success
Facility=System
Language=Taiwanese
無法執行此操作，因為目錄服務正在關機。
.

MessageId=0x20AD
Severity=Success
Facility=System
Language=Taiwanese
目錄服務要求無效。
.

MessageId=0x20AE
Severity=Success
Facility=System
Language=Taiwanese
無法讀取角色擁有者屬性。
.

MessageId=0x20AF
Severity=Success
Facility=System
Language=Taiwanese
要求的 FSMO 操作失敗。無法連線到目前的 FSMO 持有者。
.

MessageId=0x20B0
Severity=Success
Facility=System
Language=Taiwanese
不允許跨命名內容修改 DN。
.

MessageId=0x20B1
Severity=Success
Facility=System
Language=Taiwanese
無法修改該屬性，因為它為系統所擁有。
.

MessageId=0x20B2
Severity=Success
Facility=System
Language=Taiwanese
只有複寫器才能執行此功能。
.

MessageId=0x20B3
Severity=Success
Facility=System
Language=Taiwanese
未定義指定的類別。
.

MessageId=0x20B4
Severity=Success
Facility=System
Language=Taiwanese
指定的類別不是子類別。
.

MessageId=0x20B5
Severity=Success
Facility=System
Language=Taiwanese
名稱參考無效。
.

MessageId=0x20B6
Severity=Success
Facility=System
Language=Taiwanese
交叉參考已存在。
.

MessageId=0x20B7
Severity=Success
Facility=System
Language=Taiwanese
不允許刪除主交叉參考。
.

MessageId=0x20B8
Severity=Success
Facility=System
Language=Taiwanese
僅在 NC 標頭上支援子樹狀目錄通知。
.

MessageId=0x20B9
Severity=Success
Facility=System
Language=Taiwanese
通知篩選器太複雜。
.

MessageId=0x20BA
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：重複的 RDN。
.

MessageId=0x20BB
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：重複的 OID
.

MessageId=0x20BC
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：重複的 MAPI 識別碼。
.

MessageId=0x20BD
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：重複的 schema-id GUID。
.

MessageId=0x20BE
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：重複的 LDAP 顯示名稱。
.

MessageId=0x20BF
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：range-lower 小於 range upper
.

MessageId=0x20C0
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：語法不符
.

MessageId=0x20C1
Severity=Success
Facility=System
Language=Taiwanese
結構描述刪除失敗：屬性已用於 must-contain
.

MessageId=0x20C2
Severity=Success
Facility=System
Language=Taiwanese
結構描述刪除失敗：屬性已用於 may-contain
.

MessageId=0x20C3
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：may-contain 中的屬性不存在
.

MessageId=0x20C4
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：must-contain 中的屬性不存在
.

MessageId=0x20C5
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：aux-class 清單中的類別不存在或不是輔助類別
.

MessageId=0x20C6
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：poss-superiors 中的類別不存在
.

MessageId=0x20C7
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：subclassof 清單中的類別不存在或不符合階層規則
.

MessageId=0x20C8
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：Rdn-Att-Id 的語法錯誤
.

MessageId=0x20C9
Severity=Success
Facility=System
Language=Taiwanese
結構描述刪除失敗：類別已用作輔助類別
.

MessageId=0x20CA
Severity=Success
Facility=System
Language=Taiwanese
結構描述刪除失敗：類別已用作子類別
.

MessageId=0x20CB
Severity=Success
Facility=System
Language=Taiwanese
結構描述刪除失敗：類別已用作可能的父類別
.

MessageId=0x20CC
Severity=Success
Facility=System
Language=Taiwanese
在重新計算驗證快取時，結構描述更新失敗。
.

MessageId=0x20CD
Severity=Success
Facility=System
Language=Taiwanese
樹狀目錄刪除尚未完成。
.

MessageId=0x20CE
Severity=Success
Facility=System
Language=Taiwanese
無法執行要求的刪除操作。
.

MessageId=0x20CF
Severity=Success
Facility=System
Language=Taiwanese
無法讀取結構描述記錄的控制類別識別碼。
.

MessageId=0x20D0
Severity=Success
Facility=System
Language=Taiwanese
屬性結構描述的語法錯誤。
.

MessageId=0x20D1
Severity=Success
Facility=System
Language=Taiwanese
無法快取該屬性。
.

MessageId=0x20D2
Severity=Success
Facility=System
Language=Taiwanese
無法快取該類別。
.

MessageId=0x20D3
Severity=Success
Facility=System
Language=Taiwanese
無法從快取中移除該屬性。
.

MessageId=0x20D4
Severity=Success
Facility=System
Language=Taiwanese
無法從快取中移除該類別。
.

MessageId=0x20D5
Severity=Success
Facility=System
Language=Taiwanese
無法讀取辨別名稱屬性。
.

MessageId=0x20D6
Severity=Success
Facility=System
Language=Taiwanese
尚未為目錄服務設定上層參考。因此，目錄服務無法對這個樹系之外的物件發出參照。
.

MessageId=0x20D7
Severity=Success
Facility=System
Language=Taiwanese
無法擷取執行個體類型屬性。
.

MessageId=0x20D8
Severity=Success
Facility=System
Language=Taiwanese
發生內部錯誤。
.

MessageId=0x20D9
Severity=Success
Facility=System
Language=Taiwanese
發生資料庫錯誤。
.

MessageId=0x20DA
Severity=Success
Facility=System
Language=Taiwanese
遺漏屬性 GOVERNSID。
.

MessageId=0x20DB
Severity=Success
Facility=System
Language=Taiwanese
遺漏預期的屬性。
.

MessageId=0x20DC
Severity=Success
Facility=System
Language=Taiwanese
指定的命名內容遺漏交叉參考。
.

MessageId=0x20DD
Severity=Success
Facility=System
Language=Taiwanese
發生安全性檢查錯誤。
.

MessageId=0x20DE
Severity=Success
Facility=System
Language=Taiwanese
未載入結構描述。
.

MessageId=0x20DF
Severity=Success
Facility=System
Language=Taiwanese
結構描述配置失敗。請檢查電腦是否記憶體不足。
.

MessageId=0x20E0
Severity=Success
Facility=System
Language=Taiwanese
無法取得屬性結構描述所需的語法。
.

MessageId=0x20E1
Severity=Success
Facility=System
Language=Taiwanese
通用類別目錄驗證失敗。通用類別目錄無法使用或不支援此操作。目錄的某些部分目前無法使用。
.

MessageId=0x20E2
Severity=Success
Facility=System
Language=Taiwanese
因為相關伺服器之間的結構描述不相符，複寫操作失敗。
.

MessageId=0x20E3
Severity=Success
Facility=System
Language=Taiwanese
找不到 DSA 物件。
.

MessageId=0x20E4
Severity=Success
Facility=System
Language=Taiwanese
找不到命名內容。
.

MessageId=0x20E5
Severity=Success
Facility=System
Language=Taiwanese
在快取中找不到命名內容。
.

MessageId=0x20E6
Severity=Success
Facility=System
Language=Taiwanese
無法擷取子物件。
.

MessageId=0x20E7
Severity=Success
Facility=System
Language=Taiwanese
基於安全性原因，不允許進行此修改。
.

MessageId=0x20E8
Severity=Success
Facility=System
Language=Taiwanese
此操作無法取代隱藏記錄。
.

MessageId=0x20E9
Severity=Success
Facility=System
Language=Taiwanese
階層檔案無效。
.

MessageId=0x20EA
Severity=Success
Facility=System
Language=Taiwanese
嘗試建立階層資料表失敗。
.

MessageId=0x20EB
Severity=Success
Facility=System
Language=Taiwanese
登錄中遺漏目錄設定參數。
.

MessageId=0x20EC
Severity=Success
Facility=System
Language=Taiwanese
嘗試計算通訊錄索引失敗。
.

MessageId=0x20ED
Severity=Success
Facility=System
Language=Taiwanese
階層資料表配置失敗。
.

MessageId=0x20EE
Severity=Success
Facility=System
Language=Taiwanese
目錄服務發生內部失敗。
.

MessageId=0x20EF
Severity=Success
Facility=System
Language=Taiwanese
目錄服務發生未知的失敗。
.

MessageId=0x20F0
Severity=Success
Facility=System
Language=Taiwanese
根物件需要 'top' 類別。
.

MessageId=0x20F1
Severity=Success
Facility=System
Language=Taiwanese
此目錄伺服器正在關機，無法取得新浮動單一主機操作角色的擁有權。
.

MessageId=0x20F2
Severity=Success
Facility=System
Language=Taiwanese
目錄服務遺漏必要的設定資訊，無法判斷浮動單一主機操作角色的擁有權。
.

MessageId=0x20F3
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法將一或多個浮動單一主機操作角色的擁有權轉移至其他伺服器。
.

MessageId=0x20F4
Severity=Success
Facility=System
Language=Taiwanese
複寫操作失敗。
.

MessageId=0x20F5
Severity=Success
Facility=System
Language=Taiwanese
為此複寫操作指定了無效的參數。
.

MessageId=0x20F6
Severity=Success
Facility=System
Language=Taiwanese
目錄服務目前過於忙碌，無法完成複寫操作。
.

MessageId=0x20F7
Severity=Success
Facility=System
Language=Taiwanese
為此複寫操作指定的辨別名稱無效。
.

MessageId=0x20F8
Severity=Success
Facility=System
Language=Taiwanese
為此複寫操作指定的命名內容無效。
.

MessageId=0x20F9
Severity=Success
Facility=System
Language=Taiwanese
為此複寫操作指定的辨別名稱已存在。
.

MessageId=0x20FA
Severity=Success
Facility=System
Language=Taiwanese
複寫系統發生內部錯誤。
.

MessageId=0x20FB
Severity=Success
Facility=System
Language=Taiwanese
複寫操作發生資料庫不一致。
.

MessageId=0x20FC
Severity=Success
Facility=System
Language=Taiwanese
無法連絡為此複寫操作指定的伺服器。
.

MessageId=0x20FD
Severity=Success
Facility=System
Language=Taiwanese
複寫操作遇到具有無效執行個體類型的物件。
.

MessageId=0x20FE
Severity=Success
Facility=System
Language=Taiwanese
複寫操作無法配置記憶體。
.

MessageId=0x20FF
Severity=Success
Facility=System
Language=Taiwanese
複寫操作發生郵件系統錯誤。
.

MessageId=0x2100
Severity=Success
Facility=System
Language=Taiwanese
目標伺服器的複寫參考資訊已存在。
.

MessageId=0x2101
Severity=Success
Facility=System
Language=Taiwanese
目標伺服器的複寫參考資訊不存在。
.

MessageId=0x2102
Severity=Success
Facility=System
Language=Taiwanese
無法移除此命名內容，因為它已複寫至另一部伺服器。
.

MessageId=0x2103
Severity=Success
Facility=System
Language=Taiwanese
複寫操作發生資料庫錯誤。
.

MessageId=0x2104
Severity=Success
Facility=System
Language=Taiwanese
此命名內容正在移除中，或未從指定的伺服器複寫。
.

MessageId=0x2105
Severity=Success
Facility=System
Language=Taiwanese
複寫存取被拒。
.

MessageId=0x2106
Severity=Success
Facility=System
Language=Taiwanese
此版本的目錄服務不支援所要求的操作。
.

MessageId=0x2107
Severity=Success
Facility=System
Language=Taiwanese
複寫遠端程序呼叫已取消。
.

MessageId=0x2108
Severity=Success
Facility=System
Language=Taiwanese
來源伺服器目前拒絕複寫要求。
.

MessageId=0x2109
Severity=Success
Facility=System
Language=Taiwanese
目的地伺服器目前拒絕複寫要求。
.

MessageId=0x210A
Severity=Success
Facility=System
Language=Taiwanese
因為物件名稱衝突，複寫操作失敗。
.

MessageId=0x210B
Severity=Success
Facility=System
Language=Taiwanese
複寫來源已重新安裝。
.

MessageId=0x210C
Severity=Success
Facility=System
Language=Taiwanese
因為缺少所需的父物件，所以複寫作業失敗。
.

MessageId=0x210D
Severity=Success
Facility=System
Language=Taiwanese
複寫作業已被先佔。
.

MessageId=0x210E
Severity=Success
Facility=System
Language=Taiwanese
因為缺少更新，所以已放棄複寫同步處理嘗試。
.

MessageId=0x210F
Severity=Success
Facility=System
Language=Taiwanese
因為系統正在關機，所以複寫作業已終止。
.

MessageId=0x2110
Severity=Success
Facility=System
Language=Taiwanese
同步處理嘗試失敗，因為目的地 DC 目前正在等待從來源同步處理新的部分屬性。如果最近的結構描述變更修改了部分屬性集，這是正常情況。目的地部分屬性集不是來源部分屬性集的子集合。
.

MessageId=0x2111
Severity=Success
Facility=System
Language=Taiwanese
複寫同步處理嘗試失敗，因為主要複本嘗試從部分複本進行同步處理。
.

MessageId=0x2112
Severity=Success
Facility=System
Language=Taiwanese
已連絡此複寫作業指定的伺服器，但該伺服器無法連絡完成作業所需的其他伺服器。
.

MessageId=0x2113
Severity=Success
Facility=System
Language=Taiwanese
來源樹系的 Active Directory 結構描述版本與這台電腦上的 Active Directory 版本不相容。
.

MessageId=0x2114
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：已經存在具有相同連結識別碼的屬性。
.

MessageId=0x2115
Severity=Success
Facility=System
Language=Taiwanese
名稱轉譯：一般處理錯誤。
.

MessageId=0x2116
Severity=Success
Facility=System
Language=Taiwanese
名稱轉譯：找不到名稱或權限不足而無法看到名稱。
.

MessageId=0x2117
Severity=Success
Facility=System
Language=Taiwanese
名稱轉譯：輸入名稱對應到一個以上的輸出名稱。
.

MessageId=0x2118
Severity=Success
Facility=System
Language=Taiwanese
名稱轉譯：找到輸入名稱，但找不到關聯的輸出格式。
.

MessageId=0x2119
Severity=Success
Facility=System
Language=Taiwanese
名稱轉譯：無法完全解析，只找到網域。
.

MessageId=0x211A
Severity=Success
Facility=System
Language=Taiwanese
名稱轉譯：如果不透過網路，無法在用戶端執行純語法對應。
.

MessageId=0x211B
Severity=Success
Facility=System
Language=Taiwanese
不允許修改建構屬性。
.

MessageId=0x211C
Severity=Success
Facility=System
Language=Taiwanese
對於具有指定語法的屬性，指定的 OM-Object-Class 不正確。
.

MessageId=0x211D
Severity=Success
Facility=System
Language=Taiwanese
複寫要求已張貼；正在等待回覆。
.

MessageId=0x211E
Severity=Success
Facility=System
Language=Taiwanese
要求的作業需要目錄服務，但沒有可用的目錄服務。
.

MessageId=0x211F
Severity=Success
Facility=System
Language=Taiwanese
類別或屬性的 LDAP 顯示名稱包含非 ASCII 字元。
.

MessageId=0x2120
Severity=Success
Facility=System
Language=Taiwanese
要求的搜尋作業僅支援基底搜尋。
.

MessageId=0x2121
Severity=Success
Facility=System
Language=Taiwanese
搜尋無法從資料庫擷取屬性。
.

MessageId=0x2122
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新作業嘗試新增沒有對應正向連結的反向連結屬性。
.

MessageId=0x2123
Severity=Success
Facility=System
Language=Taiwanese
跨網域移動的來源和目的地對物件的 Epoch 號碼不一致。來源或目的地沒有該物件的最新版本。
.

MessageId=0x2124
Severity=Success
Facility=System
Language=Taiwanese
跨網域移動的來源和目的地對物件的目前名稱不一致。來源或目的地沒有該物件的最新版本。
.

MessageId=0x2125
Severity=Success
Facility=System
Language=Taiwanese
跨網域移動作業的來源和目的地相同。呼叫端應該使用本機移動作業，而不是跨網域移動作業。
.

MessageId=0x2126
Severity=Success
Facility=System
Language=Taiwanese
跨網域移動的來源和目的地對樹系中的命名內容不一致。來源或目的地沒有 Partitions 容器的最新版本。
.

MessageId=0x2127
Severity=Success
Facility=System
Language=Taiwanese
跨網域移動的目的地對目的地命名內容不具授權性。
.

MessageId=0x2128
Severity=Success
Facility=System
Language=Taiwanese
跨網域移動的來源和目的地對來源物件的識別不一致。來源或目的地沒有來源物件的最新版本。
.

MessageId=0x2129
Severity=Success
Facility=System
Language=Taiwanese
目的地伺服器已知跨網域移動的物件已遭刪除。來源伺服器沒有來源物件的最新版本。
.

MessageId=0x212A
Severity=Success
Facility=System
Language=Taiwanese
另一個需要獨佔存取 PDC PSMO 的作業已在進行中。
.

MessageId=0x212B
Severity=Success
Facility=System
Language=Taiwanese
跨網域移動作業失敗，導致移動的物件存在兩個版本 — 來源網域及目標網域中各一個。必須移除目標物件，才能將系統還原為一致的狀態。
.

MessageId=0x212C
Severity=Success
Facility=System
Language=Taiwanese
此物件不可跨越網域界限移動，原因可能是不允許此類別進行跨網域移動，或是此物件具有某些特殊性質（例如：信任帳戶或受限制的 RID），使其無法移動。
.

MessageId=0x212D
Severity=Success
Facility=System
Language=Taiwanese
無法跨越網域界限移動具有成員資格的物件，因為一旦移動，將會違反帳戶群組的成員資格條件。請從所有帳戶群組成員資格中移除該物件，然後再試一次。
.

MessageId=0x212E
Severity=Success
Facility=System
Language=Taiwanese
命名內容標頭必須是另一個命名內容標頭的直接子系，而不能是內部節點的子系。
.

MessageId=0x212F
Severity=Success
Facility=System
Language=Taiwanese
目錄無法驗證建議的命名內容名稱，因為它並未保留位於建議命名內容之上的命名內容複本。請確認網域命名主機角色是由設定為全域編錄伺服器的伺服器所擔任，且該伺服器與其複寫夥伴保持最新狀態。（僅適用於 Windows 2000 網域命名主機）
.

MessageId=0x2130
Severity=Success
Facility=System
Language=Taiwanese
目標網域必須處於原生模式。
.

MessageId=0x2131
Severity=Success
Facility=System
Language=Taiwanese
無法執行該作業，因為伺服器在相關網域中沒有基礎結構容器。
.

MessageId=0x2132
Severity=Success
Facility=System
Language=Taiwanese
不允許跨網域移動非空的帳戶群組。
.

MessageId=0x2133
Severity=Success
Facility=System
Language=Taiwanese
不允許跨網域移動非空的資源群組。
.

MessageId=0x2134
Severity=Success
Facility=System
Language=Taiwanese
屬性的搜尋旗標無效。ANR 位元僅對 Unicode 或 Teletex 字串的屬性有效。
.

MessageId=0x2135
Severity=Success
Facility=System
Language=Taiwanese
不允許從含有 NC 標頭作為子代的物件開始進行樹狀刪除。
.

MessageId=0x2136
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法鎖定樹狀目錄以準備進行樹狀刪除，因為該樹狀目錄正在使用中。
.

MessageId=0x2137
Severity=Success
Facility=System
Language=Taiwanese
目錄服務在嘗試進行樹狀刪除時，無法識別要刪除的物件清單。
.

MessageId=0x2138
Severity=Success
Facility=System
Language=Taiwanese
安全性帳戶管理員初始化失敗，因為發生下列錯誤：%1。
錯誤狀態：0x%2。請按一下「確定」關閉系統並重新啟動進入目錄服務還原模式。請檢查事件記錄檔以取得詳細資訊。
.

MessageId=0x2139
Severity=Success
Facility=System
Language=Taiwanese
只有系統管理員才能修改管理群組的成員清單。
.

MessageId=0x213A
Severity=Success
Facility=System
Language=Taiwanese
無法變更網域控制站帳戶的主要群組 ID。
.

MessageId=0x213B
Severity=Success
Facility=System
Language=Taiwanese
嘗試修改基礎結構描述。
.

MessageId=0x213C
Severity=Success
Facility=System
Language=Taiwanese
不允許將新的必要屬性新增至現有類別、從現有類別中刪除必要屬性，或將非反向連結屬性的選擇性屬性新增至特殊類別 Top（無論是直接或透過繼承，例如透過新增或刪除輔助類別）。
.

MessageId=0x213D
Severity=Success
Facility=System
Language=Taiwanese
不允許在此 DC 上進行結構描述更新，因為此 DC 不是結構描述 FSMO 角色擁有者。
.

MessageId=0x213E
Severity=Success
Facility=System
Language=Taiwanese
無法在結構描述容器下建立此類別的物件。您只能在結構描述容器下建立屬性結構描述和類別結構描述物件。
.

MessageId=0x213F
Severity=Success
Facility=System
Language=Taiwanese
複本/子系安裝無法取得來源 DC 上結構描述容器的 objectVersion 屬性。結構描述容器上缺少該屬性，或是所提供的認證沒有讀取它的權限。
.

MessageId=0x2140
Severity=Success
Facility=System
Language=Taiwanese
複本/子系安裝無法讀取 system32 目錄中 schema.ini 檔案之 SCHEMA 區段內的 objectVersion 屬性。
.

MessageId=0x2141
Severity=Success
Facility=System
Language=Taiwanese
指定的群組類型無效。
.

MessageId=0x2142
Severity=Success
Facility=System
Language=Taiwanese
如果群組已啟用安全性，則無法在混合網域中巢狀化全域群組。
.

MessageId=0x2143
Severity=Success
Facility=System
Language=Taiwanese
如果群組已啟用安全性，則無法在混合網域中巢狀化本機群組。
.

MessageId=0x2144
Severity=Success
Facility=System
Language=Taiwanese
全域群組不能將本機群組作為成員。
.

MessageId=0x2145
Severity=Success
Facility=System
Language=Taiwanese
全域群組不能有萬用群組作為成員。
.

MessageId=0x2146
Severity=Success
Facility=System
Language=Taiwanese
萬用群組不能有本機群組作為成員。
.

MessageId=0x2147
Severity=Success
Facility=System
Language=Taiwanese
全域群組不能有跨網域成員。
.

MessageId=0x2148
Severity=Success
Facility=System
Language=Taiwanese
本機群組不能有另一個跨網域的本機群組作為成員。
.

MessageId=0x2149
Severity=Success
Facility=System
Language=Taiwanese
具有主要成員的群組無法變更為已停用安全性的群組。
.

MessageId=0x214A
Severity=Success
Facility=System
Language=Taiwanese
結構描述快取載入無法轉換類別結構描述物件上的字串預設 SD。
.

MessageId=0x214B
Severity=Success
Facility=System
Language=Taiwanese
應該只允許設定為通用類別目錄伺服器的 DSA 持有網域命名主機 FSMO 角色。（只適用於 Windows 2000 伺服器）
.

MessageId=0x214C
Severity=Success
Facility=System
Language=Taiwanese
因為 DNS 查閱失敗，所以無法繼續執行 DSA 操作。
.

MessageId=0x214D
Severity=Success
Facility=System
Language=Taiwanese
處理物件的 DNS 主機名稱變更時，服務主要名稱值無法保持同步。
.

MessageId=0x214E
Severity=Success
Facility=System
Language=Taiwanese
無法讀取安全性描述元屬性。
.

MessageId=0x214F
Severity=Success
Facility=System
Language=Taiwanese
找不到要求的物件，但找到具有該索引鍵的物件。
.

MessageId=0x2150
Severity=Success
Facility=System
Language=Taiwanese
正在新增的連結屬性語法不正確。向前連結只能使用語法 2.5.5.1、2.5.5.7 和 2.5.5.14，反向連結只能使用語法 2.5.5.1。
.

MessageId=0x2151
Severity=Success
Facility=System
Language=Taiwanese
安全性帳戶管理員需要取得開機密碼。
.

MessageId=0x2152
Severity=Success
Facility=System
Language=Taiwanese
安全性帳戶管理員需要從軟碟片取得開機金鑰。
.

MessageId=0x2153
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法啟動。
.

MessageId=0x2154
Severity=Success
Facility=System
Language=Taiwanese
無法啟動目錄服務。
.

MessageId=0x2155
Severity=Success
Facility=System
Language=Taiwanese
用戶端與伺服器之間的連線需要封包隱私權或更佳的層級。
.

MessageId=0x2156
Severity=Success
Facility=System
Language=Taiwanese
來源網域不可與目的地位於同一個樹系中。
.

MessageId=0x2157
Severity=Success
Facility=System
Language=Taiwanese
目的地網域必須位於樹系中。
.

MessageId=0x2158
Severity=Success
Facility=System
Language=Taiwanese
這個操作需要啟用目的地網域稽核。
.

MessageId=0x2159
Severity=Success
Facility=System
Language=Taiwanese
這個操作找不到來源網域的 DC。
.

MessageId=0x215A
Severity=Success
Facility=System
Language=Taiwanese
來源物件必須是群組或使用者。
.

MessageId=0x215B
Severity=Success
Facility=System
Language=Taiwanese
來源物件的 SID 已經存在於目的地樹系中。
.

MessageId=0x215C
Severity=Success
Facility=System
Language=Taiwanese
來源物件與目的地物件必須是相同類型。
.

MessageId=0x215D
Severity=Success
Facility=System
Language=Taiwanese
安全性帳戶管理員初始化失敗，因為發生下列錯誤：%1。
錯誤狀態：0x%2。請按一下 [確定] 關閉系統，並重新啟動進入安全模式。請查看事件記錄檔以取得詳細資訊。
.

MessageId=0x215E
Severity=Success
Facility=System
Language=Taiwanese
複寫要求中無法包含結構描述資訊。
.

MessageId=0x215F
Severity=Success
Facility=System
Language=Taiwanese
由於結構描述不相容，無法完成複寫操作。
.

MessageId=0x2160
Severity=Success
Facility=System
Language=Taiwanese
由於先前的結構描述不相容，無法完成複寫操作。
.

MessageId=0x2161
Severity=Success
Facility=System
Language=Taiwanese
無法套用複寫更新，因為來源或目的地尚未收到有關最近跨網域移動操作的資訊。
.

MessageId=0x2162
Severity=Success
Facility=System
Language=Taiwanese
無法刪除要求的網域，因為仍有裝載此網域的網域控制站。
.

MessageId=0x2163
Severity=Success
Facility=System
Language=Taiwanese
要求的操作只能在通用類別目錄伺服器上執行。
.

MessageId=0x2164
Severity=Success
Facility=System
Language=Taiwanese
本機群組只能成為相同網域中其他本機群組的成員。
.

MessageId=0x2165
Severity=Success
Facility=System
Language=Taiwanese
外部安全性主體不能成為萬用群組的成員。
.

MessageId=0x2166
Severity=Success
Facility=System
Language=Taiwanese
基於安全性原因，不允許將該屬性複寫到 GC。
.

MessageId=0x2167
Severity=Success
Facility=System
Language=Taiwanese
無法取得 PDC 的檢查點，因為目前正在處理的修改過多。
.

MessageId=0x2168
Severity=Success
Facility=System
Language=Taiwanese
這個操作需要啟用來源網域稽核。
.

MessageId=0x2169
Severity=Success
Facility=System
Language=Taiwanese
只能於網域命名內容內建立安全性主體物件。
.

MessageId=0x216A
Severity=Success
Facility=System
Language=Taiwanese
因為提供的主機名稱格式不符合要求，所以無法建構服務主要名稱（SPN）。
.

MessageId=0x216B
Severity=Success
Facility=System
Language=Taiwanese
傳遞的篩選器使用了建構的屬性。
.

MessageId=0x216C
Severity=Success
Facility=System
Language=Taiwanese
unicodePwd 屬性值必須用雙引號括起來。
.

MessageId=0x216D
Severity=Success
Facility=System
Language=Taiwanese
您的電腦無法加入網域。您已超過允許在此網域中建立的電腦帳戶數目上限。請連絡您的系統管理員以重設或增加此限制。
.

MessageId=0x216E
Severity=Success
Facility=System
Language=Taiwanese
基於安全性原因，必須在目的地 DC 上執行此操作。
.

MessageId=0x216F
Severity=Success
Facility=System
Language=Taiwanese
基於安全性理由，來源網域控制站必須是 NT4SP4 或更新版本。
.

MessageId=0x2170
Severity=Success
Facility=System
Language=Taiwanese
樹狀刪除作業期間無法刪除重要的目錄服務系統物件。樹狀刪除可能已部分執行。
.

MessageId=0x2171
Severity=Success
Facility=System
Language=Taiwanese
由於下列錯誤，目錄服務無法啟動：%1。
錯誤狀態：0x%2。請按一下「確定」以關閉系統。您可以使用修復主控台進一步診斷系統。
.

MessageId=0x2172
Severity=Success
Facility=System
Language=Taiwanese
由於下列錯誤，安全性帳戶管理員初始化失敗：%1。
錯誤狀態：0x%2。請按一下「確定」以關閉系統。您可以使用修復主控台進一步診斷系統。
.

MessageId=0x2173
Severity=Success
Facility=System
Language=Taiwanese
安裝的作業系統版本與目前的樹系功能等級不相容。您必須升級至新版本的作業系統，此伺服器才能成為此樹系中的網域控制站。
.

MessageId=0x2174
Severity=Success
Facility=System
Language=Taiwanese
安裝的作業系統版本與目前的網域功能等級不相容。您必須升級至新版本的作業系統，此伺服器才能成為此網域中的網域控制站。
.

MessageId=0x2175
Severity=Success
Facility=System
Language=Taiwanese
此伺服器上安裝的此作業系統版本已不再支援目前的樹系功能等級。您必須先提升樹系功能等級，此伺服器才能成為此樹系中的網域控制站。
.

MessageId=0x2176
Severity=Success
Facility=System
Language=Taiwanese
此伺服器上安裝的此作業系統版本已不再支援目前的網域功能等級。您必須先提升網域功能等級，此伺服器才能成為此網域中的網域控制站。
.

MessageId=0x2177
Severity=Success
Facility=System
Language=Taiwanese
此伺服器上安裝的作業系統版本與網域或樹系的功能等級不相容。
.

MessageId=0x2178
Severity=Success
Facility=System
Language=Taiwanese
無法將網域（或樹系）的功能等級提升至要求的值，因為網域（或樹系）中存在一個或多個處於較低不相容功能等級的網域控制站。
.

MessageId=0x2179
Severity=Success
Facility=System
Language=Taiwanese
無法將樹系功能等級提升至要求的等級，因為一個或多個網域仍處於混合網域模式。樹系中的所有網域都必須處於原生模式，您才能提升樹系功能等級。
.

MessageId=0x217A
Severity=Success
Facility=System
Language=Taiwanese
不支援要求的排序順序。
.

MessageId=0x217B
Severity=Success
Facility=System
Language=Taiwanese
要求的名稱已作為唯一識別碼存在。
.

MessageId=0x217C
Severity=Success
Facility=System
Language=Taiwanese
該電腦帳戶是在 NT4 之前建立的。必須重新建立該帳戶。
.

MessageId=0x217D
Severity=Success
Facility=System
Language=Taiwanese
資料庫的版本存放區不足。
.

MessageId=0x217E
Severity=Success
Facility=System
Language=Taiwanese
無法繼續作業，因為使用了多個衝突的控制項。
.

MessageId=0x217F
Severity=Success
Facility=System
Language=Taiwanese
找不到此磁碟分割的有效安全性描述元參考網域。
.

MessageId=0x2180
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：連結識別碼已保留。
.

MessageId=0x2181
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：沒有可用的連結識別碼。
.

MessageId=0x2182
Severity=Success
Facility=System
Language=Taiwanese
帳戶群組不能包含萬用群組作為成員。
.

MessageId=0x2183
Severity=Success
Facility=System
Language=Taiwanese
不允許對命名內容標頭或唯讀物件執行重新命名或移動作業。
.

MessageId=0x2184
Severity=Success
Facility=System
Language=Taiwanese
不允許對結構描述命名內容中的物件執行移動作業。
.

MessageId=0x2185
Severity=Success
Facility=System
Language=Taiwanese
已在此物件上設定系統旗標，不允許移動或重新命名該物件。
.

MessageId=0x2186
Severity=Success
Facility=System
Language=Taiwanese
不允許此物件變更其祖父系容器。不禁止移動此物件，但只限於移動到同層級容器。
.

MessageId=0x2187
Severity=Success
Facility=System
Language=Taiwanese
無法完全解析，已產生指向另一個樹系的轉介。
.

MessageId=0x2188
Severity=Success
Facility=System
Language=Taiwanese
標準伺服器不支援要求的動作。
.

MessageId=0x2189
Severity=Success
Facility=System
Language=Taiwanese
無法存取位於遠端伺服器上的 Active Directory 磁碟分割。請確定至少有一部伺服器正在為該磁碟分割執行。
.

MessageId=0x218A
Severity=Success
Facility=System
Language=Taiwanese
目錄無法驗證擬議的命名內容（或磁碟分割）名稱，因為它未保留複本，也無法連絡擬議命名內容之上的命名內容的複本。請確保上層命名內容已在 DNS 中正確註冊，且網域命名主機至少可以連線到此命名內容的一個複本。
.

MessageId=0x218B
Severity=Success
Facility=System
Language=Taiwanese
已超過此要求的執行緒限制。
.

MessageId=0x218C
Severity=Success
Facility=System
Language=Taiwanese
通用類別目錄伺服器不在最近的站台中。
.

MessageId=0x218D
Severity=Success
Facility=System
Language=Taiwanese
DS 無法衍生用於與目標伺服器相互驗證的服務主要名稱（SPN），因為本機 DS 資料庫中對應的伺服器物件沒有 serverReference 屬性。
.

MessageId=0x218E
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法進入單一使用者模式。
.

MessageId=0x218F
Severity=Success
Facility=System
Language=Taiwanese
因為語法錯誤，目錄服務無法剖析指令碼。
.

MessageId=0x2190
Severity=Success
Facility=System
Language=Taiwanese
因為發生錯誤，目錄服務無法處理指令碼。
.

MessageId=0x2191
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法執行要求的作業，因為涉及的伺服器屬於不同的複寫時期（這通常與正在進行的網域重新命名有關）。
.

MessageId=0x2192
Severity=Success
Facility=System
Language=Taiwanese
由於伺服器擴充功能資訊變更，必須重新交涉目錄服務繫結。
.

MessageId=0x2193
Severity=Success
Facility=System
Language=Taiwanese
不允許對已停用的交叉參考執行作業。
.

MessageId=0x2194
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：沒有可用的 msDS-IntId 值。
.

MessageId=0x2195
Severity=Success
Facility=System
Language=Taiwanese
結構描述更新失敗：msDS-IntId 重複。請重試該作業。
.

MessageId=0x2196
Severity=Success
Facility=System
Language=Taiwanese
結構描述刪除失敗：屬性已用於 rDNAttID 中。
.

MessageId=0x2197
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法授權該要求。
.

MessageId=0x2198
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法處理指令碼，因為它無效。
.

MessageId=0x2199
Severity=Success
Facility=System
Language=Taiwanese
在網域命名主機 FSMO 上遠端建立交叉參考作業失敗。該作業的錯誤位於擴充資料中。
.

MessageId=0x219A
Severity=Success
Facility=System
Language=Taiwanese
本機正在使用具有相同名稱的交叉參考。
.

MessageId=0x219B
Severity=Success
Facility=System
Language=Taiwanese
DS 無法衍生用於與目標伺服器相互驗證的服務主要名稱（SPN），因為已從樹系中刪除該伺服器的網域。
.

MessageId=0x219C
Severity=Success
Facility=System
Language=Taiwanese
可寫入的 NC 防止此 DC 降級。
.

MessageId=0x219D
Severity=Success
Facility=System
Language=Taiwanese
要求的物件具有非唯一的識別碼，無法擷取。
.

MessageId=0x219E
Severity=Success
Facility=System
Language=Taiwanese
提供的屬性不足，無法建立物件。此物件可能不存在，因為它可能已被刪除且已經過記憶體回收。
.

MessageId=0x219F
Severity=Success
Facility=System
Language=Taiwanese
由於對所要求群組類型的屬性限制，無法轉換該群組。
.

MessageId=0x21A0
Severity=Success
Facility=System
Language=Taiwanese
不允許跨網域移動非空白的基本應用程式群組。
.

MessageId=0x21A1
Severity=Success
Facility=System
Language=Taiwanese
不允許跨網域移動非空白的查詢型應用程式群組。
.

MessageId=0x21A2
Severity=Success
Facility=System
Language=Taiwanese
無法驗證角色擁有者，因為最近未複寫其磁碟分割。
.

MessageId=0x21A3
Severity=Success
Facility=System
Language=Taiwanese
重新導向已知物件容器的目標容器不能已經是特殊容器。
.

MessageId=0x21A4
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法執行要求的作業，因為網域重新命名作業正在進行中。
.

MessageId=0x21A5
Severity=Success
Facility=System
Language=Taiwanese
Active Directory 在要求的新磁碟分割名稱之下偵測到 Active Directory 子磁碟分割。Active Directory 的磁碟分割階層必須以由上而下的方式建立。
.

MessageId=0x21A6
Severity=Success
Facility=System
Language=Taiwanese
Active Directory 無法與此伺服器複寫，因為自上次與此伺服器複寫以來經過的時間已超過標記存留期。
.

MessageId=0x21A7
Severity=Success
Facility=System
Language=Taiwanese
不允許對系統容器下的物件執行要求的作業。
.

MessageId=0x21A8
Severity=Success
Facility=System
Language=Taiwanese
LDAP 伺服器的網路傳送佇列已滿，因為用戶端處理其要求結果的速度不夠快。在用戶端趕上之前，將不再處理任何要求。如果用戶端未趕上，將會中斷連線。
.

MessageId=0x21A9
Severity=Success
Facility=System
Language=Taiwanese
排程的複寫並未進行，因為系統太忙碌，無法在排程時間範圍內執行要求。複寫佇列已超過負荷。請考慮減少夥伴數目或降低排程的複寫頻率。
.

MessageId=0x2329
Severity=Success
Facility=System
Language=Taiwanese
DNS 伺服器無法解譯格式。
.

MessageId=0x232A
Severity=Success
Facility=System
Language=Taiwanese
DNS 伺服器失敗。
.

MessageId=0x232B
Severity=Success
Facility=System
Language=Taiwanese
DNS 名稱不存在。
.

MessageId=0x232C
Severity=Success
Facility=System
Language=Taiwanese
名稱伺服器不支援 DNS 要求。
.

MessageId=0x232D
Severity=Success
Facility=System
Language=Taiwanese
DNS 作業被拒絕。
.

MessageId=0x232E
Severity=Success
Facility=System
Language=Taiwanese
不應該存在的 DNS 名稱確實存在。
.

MessageId=0x232F
Severity=Success
Facility=System
Language=Taiwanese
不應該存在的 DNS RR 集確實存在。
.

MessageId=0x2330
Severity=Success
Facility=System
Language=Taiwanese
應該存在的 DNS RR 集不存在。
.

MessageId=0x2331
Severity=Success
Facility=System
Language=Taiwanese
DNS 伺服器對區域沒有權威性。
.

MessageId=0x2332
Severity=Success
Facility=System
Language=Taiwanese
更新或必要條件中的 DNS 名稱不在區域中。
.

MessageId=0x2338
Severity=Success
Facility=System
Language=Taiwanese
DNS 簽章驗證失敗。
.

MessageId=0x2339
Severity=Success
Facility=System
Language=Taiwanese
DNS 金鑰錯誤。
.

MessageId=0x233A
Severity=Success
Facility=System
Language=Taiwanese
DNS 簽章有效期限已過。
.

MessageId=0x251D
Severity=Success
Facility=System
Language=Taiwanese
找不到指定 DNS 查詢的記錄。
.

MessageId=0x251E
Severity=Success
Facility=System
Language=Taiwanese
錯誤的 DNS 封包。
.

MessageId=0x251F
Severity=Success
Facility=System
Language=Taiwanese
沒有 DNS 封包。
.

MessageId=0x2520
Severity=Success
Facility=System
Language=Taiwanese
DNS 錯誤，請檢查 rcode。
.

MessageId=0x2521
Severity=Success
Facility=System
Language=Taiwanese
不安全的 DNS 封包。
.

MessageId=0x254F
Severity=Success
Facility=System
Language=Taiwanese
無效的 DNS 類型。
.

MessageId=0x2550
Severity=Success
Facility=System
Language=Taiwanese
無效的 IP 位址。
.

MessageId=0x2551
Severity=Success
Facility=System
Language=Taiwanese
無效的內容。
.

MessageId=0x2552
Severity=Success
Facility=System
Language=Taiwanese
請稍後再嘗試 DNS 作業。
.

MessageId=0x2553
Severity=Success
Facility=System
Language=Taiwanese
指定名稱及類型的記錄不是唯一的。
.

MessageId=0x2554
Severity=Success
Facility=System
Language=Taiwanese
DNS 名稱不符合 RFC 規格。
.

MessageId=0x2555
Severity=Success
Facility=System
Language=Taiwanese
DNS 名稱是完整合格的 DNS 名稱。
.

MessageId=0x2556
Severity=Success
Facility=System
Language=Taiwanese
DNS 名稱帶有圓點（多標籤）。
.

MessageId=0x2557
Severity=Success
Facility=System
Language=Taiwanese
DNS 名稱是單一部分名稱。
.

MessageId=0x2558
Severity=Success
Facility=System
Language=Taiwanese
DNS 名稱包含無效字元。
.

MessageId=0x2559
Severity=Success
Facility=System
Language=Taiwanese
DNS 名稱完全是數字。
.

MessageId=0x255A
Severity=Success
Facility=System
Language=Taiwanese
DNS 根伺服器上不允許要求的作業。
.

MessageId=0x255B
Severity=Success
Facility=System
Language=Taiwanese
無法建立記錄，因為此部分的 DNS 命名空間已委派給另一台伺服器。
.

MessageId=0x255C
Severity=Success
Facility=System
Language=Taiwanese
DNS 伺服器找不到一組根提示。
.

MessageId=0x255D
Severity=Success
Facility=System
Language=Taiwanese
DNS 伺服器找到根提示，但它們在所有介面卡上並不一致。
.

MessageId=0x2581
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域不存在。
.

MessageId=0x2582
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域資訊無法使用。
.

MessageId=0x2583
Severity=Success
Facility=System
Language=Taiwanese
對 DNS 區域的無效作業。
.

MessageId=0x2584
Severity=Success
Facility=System
Language=Taiwanese
無效的 DNS 區域設定。
.

MessageId=0x2585
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域沒有授權起始（SOA）記錄。
.

MessageId=0x2586
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域沒有名稱伺服器（NS）記錄。
.

MessageId=0x2587
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域已鎖定。
.

MessageId=0x2588
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域建立失敗。
.

MessageId=0x2589
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域已經存在。
.

MessageId=0x258A
Severity=Success
Facility=System
Language=Taiwanese
DNS 自動區域已經存在。
.

MessageId=0x258B
Severity=Success
Facility=System
Language=Taiwanese
無效的 DNS 區域類型。
.

MessageId=0x258C
Severity=Success
Facility=System
Language=Taiwanese
次要 DNS 區域需要主要 IP 位址。
.

MessageId=0x258D
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域不是次要區域。
.

MessageId=0x258E
Severity=Success
Facility=System
Language=Taiwanese
需要次要 IP 位址。
.

MessageId=0x258F
Severity=Success
Facility=System
Language=Taiwanese
WINS 初始化失敗。
.

MessageId=0x2590
Severity=Success
Facility=System
Language=Taiwanese
需要 WINS 伺服器。
.

MessageId=0x2591
Severity=Success
Facility=System
Language=Taiwanese
NBTSTAT 初始化呼叫失敗。
.

MessageId=0x2592
Severity=Success
Facility=System
Language=Taiwanese
起始授權單位 (SOA) 的刪除無效
.

MessageId=0x2593
Severity=Success
Facility=System
Language=Taiwanese
該名稱的條件式轉寄區域已經存在。
.

MessageId=0x2594
Severity=Success
Facility=System
Language=Taiwanese
這個區域必須設定一個或多個主要 DNS 伺服器 IP 位址。
.

MessageId=0x2595
Severity=Success
Facility=System
Language=Taiwanese
無法執行此操作，因為這個區域已關閉。
.

MessageId=0x25B3
Severity=Success
Facility=System
Language=Taiwanese
主要 DNS 區域需要資料檔案。
.

MessageId=0x25B4
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域的資料檔案名稱無效。
.

MessageId=0x25B5
Severity=Success
Facility=System
Language=Taiwanese
開啟 DNS 區域的資料檔案失敗。
.

MessageId=0x25B6
Severity=Success
Facility=System
Language=Taiwanese
寫入 DNS 區域的資料檔案失敗。
.

MessageId=0x25B7
Severity=Success
Facility=System
Language=Taiwanese
讀取 DNS 區域的資料檔案時失敗。
.

MessageId=0x25E5
Severity=Success
Facility=System
Language=Taiwanese
DNS 記錄不存在。
.

MessageId=0x25E6
Severity=Success
Facility=System
Language=Taiwanese
DNS 記錄格式錯誤。
.

MessageId=0x25E7
Severity=Success
Facility=System
Language=Taiwanese
在 DNS 中建立節點失敗。
.

MessageId=0x25E8
Severity=Success
Facility=System
Language=Taiwanese
未知的 DNS 記錄類型。
.

MessageId=0x25E9
Severity=Success
Facility=System
Language=Taiwanese
DNS 記錄逾時。
.

MessageId=0x25EA
Severity=Success
Facility=System
Language=Taiwanese
名稱不在 DNS 區域中。
.

MessageId=0x25EB
Severity=Success
Facility=System
Language=Taiwanese
偵測到 CNAME 迴圈。
.

MessageId=0x25EC
Severity=Success
Facility=System
Language=Taiwanese
節點是一個 CNAME DNS 記錄。
.

MessageId=0x25ED
Severity=Success
Facility=System
Language=Taiwanese
指定名稱的 CNAME 記錄已經存在。
.

MessageId=0x25EE
Severity=Success
Facility=System
Language=Taiwanese
記錄只位於 DNS 區域根目錄。
.

MessageId=0x25EF
Severity=Success
Facility=System
Language=Taiwanese
DNS 記錄已經存在。
.

MessageId=0x25F0
Severity=Success
Facility=System
Language=Taiwanese
次要 DNS 區域資料錯誤。
.

MessageId=0x25F1
Severity=Success
Facility=System
Language=Taiwanese
無法建立 DNS 快取資料。
.

MessageId=0x25F2
Severity=Success
Facility=System
Language=Taiwanese
DNS 名稱不存在。
.

MessageId=0x25F3
Severity=Success
Facility=System
Language=Taiwanese
無法建立指標 (PTR) 記錄。
.

MessageId=0x25F4
Severity=Success
Facility=System
Language=Taiwanese
DNS 網域已取消刪除。
.

MessageId=0x25F5
Severity=Success
Facility=System
Language=Taiwanese
目錄服務無法使用。
.

MessageId=0x25F6
Severity=Success
Facility=System
Language=Taiwanese
目錄服務中已存在 DNS 區域。
.

MessageId=0x25F7
Severity=Success
Facility=System
Language=Taiwanese
DNS 伺服器沒有為整合目錄服務的 DNS 區域建立或讀取開機檔案。
.

MessageId=0x2617
Severity=Success
Facility=System
Language=Taiwanese
DNS AXFR (區域傳送) 已完成。
.

MessageId=0x2618
Severity=Success
Facility=System
Language=Taiwanese
DNS 區域傳送失敗。
.

MessageId=0x2619
Severity=Success
Facility=System
Language=Taiwanese
已新增本機 WINS 伺服器。
.

MessageId=0x2649
Severity=Success
Facility=System
Language=Taiwanese
安全更新呼叫需要繼續更新要求。
.

MessageId=0x267B
Severity=Success
Facility=System
Language=Taiwanese
未安裝 TCP/IP 網路通訊協定。
.

MessageId=0x267C
Severity=Success
Facility=System
Language=Taiwanese
未為本機系統設定 DNS 伺服器。
.

MessageId=0x26AD
Severity=Success
Facility=System
Language=Taiwanese
指定的目錄磁碟分割不存在。
.

MessageId=0x26AE
Severity=Success
Facility=System
Language=Taiwanese
指定的目錄磁碟分割已經存在。
.

MessageId=0x26AF
Severity=Success
Facility=System
Language=Taiwanese
DNS 伺服器未登記在指定的目錄磁碟分割中。
.

MessageId=0x26B0
Severity=Success
Facility=System
Language=Taiwanese
DNS 伺服器已經登記在指定的目錄磁碟分割中。
.

MessageId=0x26B1
Severity=Success
Facility=System
Language=Taiwanese
目錄磁碟分割目前無法使用。請稍候幾分鐘後再試一次。
.

MessageId=0x26B2
Severity=Success
Facility=System
Language=Taiwanese
應用程式目錄磁碟分割作業失敗。擁有網域命名主機角色的網域控制站已關機或無法處理要求，或未執行 Windows Server 2003。
.

MessageId=0x2714
Severity=Success
Facility=System
Language=Taiwanese
呼叫 WSACancelBlockingCall 中斷了封鎖作業。
.

MessageId=0x2719
Severity=Success
Facility=System
Language=Taiwanese
提供的檔案控制代碼無效。
.

MessageId=0x271D
Severity=Success
Facility=System
Language=Taiwanese
嘗試以存取權限不允許的方式存取通訊端。
.

MessageId=0x271E
Severity=Success
Facility=System
Language=Taiwanese
系統在嘗試於呼叫中使用指標引數時，偵測到無效的指標位址。
.

MessageId=0x2726
Severity=Success
Facility=System
Language=Taiwanese
提供了一個無效的引數。
.

MessageId=0x2728
Severity=Success
Facility=System
Language=Taiwanese
開啟太多通訊端。
.

MessageId=0x2733
Severity=Success
Facility=System
Language=Taiwanese
無法立即完成非封鎖通訊端作業。
.

MessageId=0x2734
Severity=Success
Facility=System
Language=Taiwanese
目前正在執行封鎖作業。
.

MessageId=0x2735
Severity=Success
Facility=System
Language=Taiwanese
在已經有作業正在進行的非封鎖通訊端上嘗試進行作業。
.

MessageId=0x2736
Severity=Success
Facility=System
Language=Taiwanese
在不是通訊端的項目上嘗試進行作業。
.

MessageId=0x2737
Severity=Success
Facility=System
Language=Taiwanese
在通訊端上的作業中遺漏了必要的位址。
.

MessageId=0x2738
Severity=Success
Facility=System
Language=Taiwanese
在資料包通訊端上傳送的訊息大於內部訊息緩衝區或其他網路限制，或用來接收資料包的緩衝區小於資料包本身。
.

MessageId=0x2739
Severity=Success
Facility=System
Language=Taiwanese
通訊端函式呼叫中指定的通訊協定，不支援所要求通訊端類型的語意。
.

MessageId=0x273A
Severity=Success
Facility=System
Language=Taiwanese
在 getsockopt 或 setsockopt 呼叫中指定了不明、無效或不支援的選項或層級。
.

MessageId=0x273B
Severity=Success
Facility=System
Language=Taiwanese
要求的通訊協定尚未設定到系統中，或不存在該通訊協定的實作。
.

MessageId=0x273C
Severity=Success
Facility=System
Language=Taiwanese
此位址系列中不支援指定的通訊端類型。
.

MessageId=0x273D
Severity=Success
Facility=System
Language=Taiwanese
所參考的物件類型不支援嘗試的操作。
.

MessageId=0x273E
Severity=Success
Facility=System
Language=Taiwanese
通訊協定系列尚未設定到系統中，或不存在該通訊協定系列的實作。
.

MessageId=0x273F
Severity=Success
Facility=System
Language=Taiwanese
使用了與要求通訊協定不相容的位址。
.

MessageId=0x2740
Severity=Success
Facility=System
Language=Taiwanese
通常每個通訊端位址（通訊協定/網路位址/連接埠）僅允許使用一次。
.

MessageId=0x2741
Severity=Success
Facility=System
Language=Taiwanese
要求的位址在其內容中無效。
.

MessageId=0x2742
Severity=Success
Facility=System
Language=Taiwanese
通訊端操作遇到已停用的網路。
.

MessageId=0x2743
Severity=Success
Facility=System
Language=Taiwanese
嘗試對無法連線的網路執行通訊端操作。
.

MessageId=0x2744
Severity=Success
Facility=System
Language=Taiwanese
因為保持運作活動在操作進行時偵測到失敗，連線已經中斷。
.

MessageId=0x2745
Severity=Success
Facility=System
Language=Taiwanese
您主機中的軟體已中止建立的連線。
.

MessageId=0x2746
Severity=Success
Facility=System
Language=Taiwanese
遠端主機已強制關閉一個現存的連線。
.

MessageId=0x2747
Severity=Success
Facility=System
Language=Taiwanese
因為系統緩衝區空間不足或佇列已滿，無法執行通訊端上的操作。
.

MessageId=0x2748
Severity=Success
Facility=System
Language=Taiwanese
在已經連線的通訊端上提出了連線要求。
.

MessageId=0x2749
Severity=Success
Facility=System
Language=Taiwanese
因為通訊端尚未連線，而且（使用 sendto 呼叫在資料包通訊端上傳送時）沒有提供位址，所以不允許傳送或接收資料的要求。
.

MessageId=0x274A
Severity=Success
Facility=System
Language=Taiwanese
因為先前的 shutdown 呼叫已將該通訊端在該方向上關閉，所以不允許傳送或接收資料的要求。
.

MessageId=0x274B
Severity=Success
Facility=System
Language=Taiwanese
對某個核心物件的參考太多。
.

MessageId=0x274C
Severity=Success
Facility=System
Language=Taiwanese
連線嘗試失敗，因為連線對象在一段時間後並未正確回應，或是連線的主機沒有回應而導致已建立的連線失敗。
.

MessageId=0x274D
Severity=Success
Facility=System
Language=Taiwanese
無法連線，因為目標電腦拒絕連線。
.

MessageId=0x274E
Severity=Success
Facility=System
Language=Taiwanese
無法轉譯名稱。
.

MessageId=0x274F
Severity=Success
Facility=System
Language=Taiwanese
名稱元件或名稱太長。
.

MessageId=0x2750
Severity=Success
Facility=System
Language=Taiwanese
因為目的地主機已關閉，通訊端操作失敗。
.

MessageId=0x2751
Severity=Success
Facility=System
Language=Taiwanese
嘗試對無法連線的主機執行通訊端操作。
.

MessageId=0x2752
Severity=Success
Facility=System
Language=Taiwanese
無法移除非空的目錄。
.

MessageId=0x2753
Severity=Success
Facility=System
Language=Taiwanese
Windows Sockets 實作可能會限制可同時使用的應用程式數目。
.

MessageId=0x2754
Severity=Success
Facility=System
Language=Taiwanese
配額用盡。
.

MessageId=0x2755
Severity=Success
Facility=System
Language=Taiwanese
磁碟配額用盡。
.

MessageId=0x2756
Severity=Success
Facility=System
Language=Taiwanese
檔案控制代碼參考不再可用。
.

MessageId=0x2757
Severity=Success
Facility=System
Language=Taiwanese
本機上沒有可用的項目。
.

MessageId=0x276B
Severity=Success
Facility=System
Language=Taiwanese
WSAStartup 目前無法運作，因為用來提供網路服務的基礎系統目前無法使用。
.

MessageId=0x276C
Severity=Success
Facility=System
Language=Taiwanese
不支援要求的 Windows Sockets 版本。
.

MessageId=0x276D
Severity=Success
Facility=System
Language=Taiwanese
應用程式尚未呼叫 WSAStartup，或 WSAStartup 失敗。
.

MessageId=0x2775
Severity=Success
Facility=System
Language=Taiwanese
由 WSARecv 或 WSARecvFrom 傳回，指出遠端已經起始順利關閉順序。
.

MessageId=0x2776
Severity=Success
Facility=System
Language=Taiwanese
WSALookupServiceNext 無法傳回其他結果。
.

MessageId=0x2777
Severity=Success
Facility=System
Language=Taiwanese
仍在處理此呼叫時，就呼叫了 WSALookupServiceEnd。此呼叫已取消。
.

MessageId=0x2778
Severity=Success
Facility=System
Language=Taiwanese
程序呼叫表無效。
.

MessageId=0x2779
Severity=Success
Facility=System
Language=Taiwanese
要求的服務提供者無效。
.

MessageId=0x277A
Severity=Success
Facility=System
Language=Taiwanese
無法載入或初始化要求的服務提供者。
.

MessageId=0x277B
Severity=Success
Facility=System
Language=Taiwanese
不應失敗的系統呼叫失敗。
.

MessageId=0x277C
Severity=Success
Facility=System
Language=Taiwanese
沒有此已知服務。在指定的命名空間中找不到此服務。
.

MessageId=0x277D
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的類別。
.

MessageId=0x277E
Severity=Success
Facility=System
Language=Taiwanese
WSALookupServiceNext 無法傳回更多結果。
.

MessageId=0x277F
Severity=Success
Facility=System
Language=Taiwanese
仍在處理此呼叫時，就呼叫了 WSALookupServiceEnd。此呼叫已取消。
.

MessageId=0x2780
Severity=Success
Facility=System
Language=Taiwanese
資料庫查詢失敗，因為遭到主動拒絕。
.

MessageId=0x2AF9
Severity=Success
Facility=System
Language=Taiwanese
找不到這樣的主機。
.

MessageId=0x2AFA
Severity=Success
Facility=System
Language=Taiwanese
這通常是在主機名稱解析期間發生的暫時錯誤，表示本機伺服器未收到授權伺服器的回應。
.

MessageId=0x2AFB
Severity=Success
Facility=System
Language=Taiwanese
在資料庫查閱期間發生無法復原的錯誤。
.

MessageId=0x2AFC
Severity=Success
Facility=System
Language=Taiwanese
要求的名稱有效，但找不到要求類型的資料。
.

MessageId=0x2AFD
Severity=Success
Facility=System
Language=Taiwanese
至少已有一個保留到達。
.

MessageId=0x2AFE
Severity=Success
Facility=System
Language=Taiwanese
至少已有一個路徑到達。
.

MessageId=0x2AFF
Severity=Success
Facility=System
Language=Taiwanese
沒有傳送者。
.

MessageId=0x2B00
Severity=Success
Facility=System
Language=Taiwanese
沒有接收者。
.

MessageId=0x2B01
Severity=Success
Facility=System
Language=Taiwanese
已確認保留。
.

MessageId=0x2B02
Severity=Success
Facility=System
Language=Taiwanese
因資源不足而發生錯誤。
.

MessageId=0x2B03
Severity=Success
Facility=System
Language=Taiwanese
因系統管理原因遭到拒絕 - 錯誤的認證。
.

MessageId=0x2B04
Severity=Success
Facility=System
Language=Taiwanese
未知或衝突的樣式。
.

MessageId=0x2B05
Severity=Success
Facility=System
Language=Taiwanese
filterspec 或 providerspecific 緩衝區的某些部分發生一般性問題。
.

MessageId=0x2B06
Severity=Success
Facility=System
Language=Taiwanese
flowspec 的某些部分發生問題。
.

MessageId=0x2B07
Severity=Success
Facility=System
Language=Taiwanese
一般 QOS 錯誤。
.

MessageId=0x2B08
Severity=Success
Facility=System
Language=Taiwanese
在 flowspec 中發現無效或無法識別的服務類型。
.

MessageId=0x2B09
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 結構中發現無效或不一致的 flowspec。
.

MessageId=0x2B0A
Severity=Success
Facility=System
Language=Taiwanese
無效的 QOS 提供者特定緩衝區。
.

MessageId=0x2B0B
Severity=Success
Facility=System
Language=Taiwanese
使用了無效的 QOS 篩選器樣式。
.

MessageId=0x2B0C
Severity=Success
Facility=System
Language=Taiwanese
使用了無效的 QOS 篩選器類型。
.

MessageId=0x2B0D
Severity=Success
Facility=System
Language=Taiwanese
在 FLOWDESCRIPTOR 中指定的 QOS FILTERSPEC 數目不正確。
.

MessageId=0x2B0E
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 提供者特定緩衝區中指定了含有無效 ObjectLength 欄位的物件。
.

MessageId=0x2B0F
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 結構中指定的流程描述元數目不正確。
.

MessageId=0x2B10
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 提供者特定緩衝區中發現無法識別的物件。
.

MessageId=0x2B11
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 提供者特定緩衝區中發現無效的原則物件。
.

MessageId=0x2B12
Severity=Success
Facility=System
Language=Taiwanese
在流程描述元清單中發現無效的 QOS 流程描述元。
.

MessageId=0x2B13
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 提供者特定緩衝區中發現無效或不一致的 flowspec。
.

MessageId=0x2B14
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 提供者特定緩衝區中發現無效的 FILTERSPEC。
.

MessageId=0x2B15
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 提供者特定緩衝區中發現無效的整形捨棄模式物件。
.

MessageId=0x2B16
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 提供者特定緩衝區中發現無效的整形速率物件。
.

MessageId=0x2B17
Severity=Success
Facility=System
Language=Taiwanese
在 QOS 提供者特定緩衝區中發現保留的原則項目。
.

MessageId=0x32C8
Severity=Success
Facility=System
Language=Taiwanese
指定的快速模式原則已經存在。
.

MessageId=0x32C9
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的快速模式原則。
.

MessageId=0x32CA
Severity=Success
Facility=System
Language=Taiwanese
指定的快速模式原則正在使用中。
.

MessageId=0x32CB
Severity=Success
Facility=System
Language=Taiwanese
指定的主模式原則已經存在。
.

MessageId=0x32CC
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的主模式原則。
.

MessageId=0x32CD
Severity=Success
Facility=System
Language=Taiwanese
指定的主模式原則正在使用中。
.

MessageId=0x32CE
Severity=Success
Facility=System
Language=Taiwanese
指定的主模式篩選器已經存在。
.

MessageId=0x32CF
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的主模式篩選器。
.

MessageId=0x32D0
Severity=Success
Facility=System
Language=Taiwanese
指定的傳輸模式篩選器已經存在。
.

MessageId=0x32D1
Severity=Success
Facility=System
Language=Taiwanese
指定的傳輸模式篩選器不存在。
.

MessageId=0x32D2
Severity=Success
Facility=System
Language=Taiwanese
指定的主模式驗證清單存在。
.

MessageId=0x32D3
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的主模式驗證清單。
.

MessageId=0x32D5
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的主模式原則。
.

MessageId=0x32DA
Severity=Success
Facility=System
Language=Taiwanese
主模式篩選器正在等待刪除。
.

MessageId=0x32DB
Severity=Success
Facility=System
Language=Taiwanese
傳輸篩選器正在等待刪除。
.

MessageId=0x32DC
Severity=Success
Facility=System
Language=Taiwanese
通道篩選器正在等待刪除。
.

MessageId=0x32DD
Severity=Success
Facility=System
Language=Taiwanese
主模式原則正在等候刪除。
.

MessageId=0x32DE
Severity=Success
Facility=System
Language=Taiwanese
主模式驗證組合正在等候刪除。
.

MessageId=0x32DF
Severity=Success
Facility=System
Language=Taiwanese
快速模式原則正在等候刪除。
.

MessageId=0x32E0
Severity=Success
Facility=System
Language=Taiwanese
已成功新增主模式原則，但不支援部分要求的建議。
.

MessageId=0x32E1
Severity=Success
Facility=System
Language=Taiwanese
已成功新增快速模式原則，但不支援部分要求的建議。
.

MessageId=0x35E9
Severity=Success
Facility=System
Language=Taiwanese
不接受 IKE 驗證認證。
.

MessageId=0x35EA
Severity=Success
Facility=System
Language=Taiwanese
不接受 IKE 安全性屬性。
.

MessageId=0x35EB
Severity=Success
Facility=System
Language=Taiwanese
正在進行 IKE 交涉。
.

MessageId=0x35EC
Severity=Success
Facility=System
Language=Taiwanese
一般處理錯誤。
.

MessageId=0x35ED
Severity=Success
Facility=System
Language=Taiwanese
交涉逾時。
.

MessageId=0x35EE
Severity=Success
Facility=System
Language=Taiwanese
IKE 找不到有效的電腦憑證。
.

MessageId=0x35EF
Severity=Success
Facility=System
Language=Taiwanese
在建立完成之前，對等端已刪除 IKE SA。
.

MessageId=0x35F0
Severity=Success
Facility=System
Language=Taiwanese
在建立完成之前已刪除 IKE SA。
.

MessageId=0x35F1
Severity=Success
Facility=System
Language=Taiwanese
交涉要求在佇列中等待太久。
.

MessageId=0x35F2
Severity=Success
Facility=System
Language=Taiwanese
交涉要求在佇列中等待太久。
.

MessageId=0x35F3
Severity=Success
Facility=System
Language=Taiwanese
交涉要求在佇列中等待太久。
.

MessageId=0x35F4
Severity=Success
Facility=System
Language=Taiwanese
交涉要求在佇列中等待太久。
.

MessageId=0x35F5
Severity=Success
Facility=System
Language=Taiwanese
對等端沒有回應。
.

MessageId=0x35F6
Severity=Success
Facility=System
Language=Taiwanese
交涉時間過長。
.

MessageId=0x35F7
Severity=Success
Facility=System
Language=Taiwanese
交涉時間過長。
.

MessageId=0x35F8
Severity=Success
Facility=System
Language=Taiwanese
發生未知的錯誤。
.

MessageId=0x35F9
Severity=Success
Facility=System
Language=Taiwanese
憑證撤銷檢查失敗。
.

MessageId=0x35FA
Severity=Success
Facility=System
Language=Taiwanese
無效的憑證金鑰使用方式。
.

MessageId=0x35FB
Severity=Success
Facility=System
Language=Taiwanese
無效的憑證類型。
.

MessageId=0x35FC
Severity=Success
Facility=System
Language=Taiwanese
沒有與電腦憑證相關聯的私密金鑰。
.

MessageId=0x35FE
Severity=Success
Facility=System
Language=Taiwanese
Diffie-Hellman 計算失敗。
.

MessageId=0x3600
Severity=Success
Facility=System
Language=Taiwanese
無效的標頭。
.

MessageId=0x3601
Severity=Success
Facility=System
Language=Taiwanese
未設定原則。
.

MessageId=0x3602
Severity=Success
Facility=System
Language=Taiwanese
無法驗證簽章。
.

MessageId=0x3603
Severity=Success
Facility=System
Language=Taiwanese
無法使用 Kerberos 進行驗證。
.

MessageId=0x3604
Severity=Success
Facility=System
Language=Taiwanese
對等方的憑證沒有公開金鑰。
.

MessageId=0x3605
Severity=Success
Facility=System
Language=Taiwanese
處理錯誤承載時發生錯誤。
.

MessageId=0x3606
Severity=Success
Facility=System
Language=Taiwanese
處理 SA 承載時發生錯誤。
.

MessageId=0x3607
Severity=Success
Facility=System
Language=Taiwanese
處理提議承載時發生錯誤。
.

MessageId=0x3608
Severity=Success
Facility=System
Language=Taiwanese
處理轉換承載時發生錯誤。
.

MessageId=0x3609
Severity=Success
Facility=System
Language=Taiwanese
處理 KE 承載時發生錯誤。
.

MessageId=0x360A
Severity=Success
Facility=System
Language=Taiwanese
處理 ID 承載時發生錯誤。
.

MessageId=0x360B
Severity=Success
Facility=System
Language=Taiwanese
處理 Cert 承載時發生錯誤。
.

MessageId=0x360C
Severity=Success
Facility=System
Language=Taiwanese
處理憑證要求承載時發生錯誤。
.

MessageId=0x360D
Severity=Success
Facility=System
Language=Taiwanese
處理雜湊承載時發生錯誤。
.

MessageId=0x360E
Severity=Success
Facility=System
Language=Taiwanese
處理簽章承載時發生錯誤。
.

MessageId=0x360F
Severity=Success
Facility=System
Language=Taiwanese
處理 Nonce 承載時發生錯誤。
.

MessageId=0x3610
Severity=Success
Facility=System
Language=Taiwanese
處理通知承載時發生錯誤。
.

MessageId=0x3611
Severity=Success
Facility=System
Language=Taiwanese
處理刪除承載時發生錯誤。
.

MessageId=0x3612
Severity=Success
Facility=System
Language=Taiwanese
處理 VendorId 承載時發生錯誤。
.

MessageId=0x3613
Severity=Success
Facility=System
Language=Taiwanese
收到無效的承載。
.

MessageId=0x3614
Severity=Success
Facility=System
Language=Taiwanese
已載入軟式 SA。
.

MessageId=0x3615
Severity=Success
Facility=System
Language=Taiwanese
軟式 SA 已卸除。
.

MessageId=0x3616
Severity=Success
Facility=System
Language=Taiwanese
收到無效的 Cookie。
.

MessageId=0x3617
Severity=Success
Facility=System
Language=Taiwanese
對等方無法傳送有效的電腦憑證。
.

MessageId=0x3618
Severity=Success
Facility=System
Language=Taiwanese
對等方憑證的憑證撤銷檢查失敗。
.

MessageId=0x3619
Severity=Success
Facility=System
Language=Taiwanese
新原則使以舊原則建立的 SA 無效。
.

MessageId=0x361A
Severity=Success
Facility=System
Language=Taiwanese
沒有可用的主模式 IKE 原則。
.

MessageId=0x361B
Severity=Success
Facility=System
Language=Taiwanese
無法啟用 TCB 權限。
.

MessageId=0x361C
Severity=Success
Facility=System
Language=Taiwanese
無法載入 SECURITY.DLL。
.

MessageId=0x361D
Severity=Success
Facility=System
Language=Taiwanese
無法從 SSPI 取得安全性函式資料表分派位址。
.

MessageId=0x361E
Severity=Success
Facility=System
Language=Taiwanese
無法查詢 Kerberos 封裝以取得最大權杖大小。
.

MessageId=0x361F
Severity=Success
Facility=System
Language=Taiwanese
無法取得 ISAKMP/ERROR_IPSEC_IKE 服務的 Kerberos 伺服器認證。Kerberos 驗證將無法運作。最可能的原因是缺乏網域成員資格。如果您的電腦是工作群組的成員，這是正常現象。
.

MessageId=0x3620
Severity=Success
Facility=System
Language=Taiwanese
無法判斷 ISAKMP/ERROR_IPSEC_IKE 服務的 SSPI 主體名稱（QueryCredentialsAttributes）。
.

MessageId=0x3621
Severity=Success
Facility=System
Language=Taiwanese
無法從 IPSec 驅動程式取得連入 SA 的新 SPI。最常見的原因是驅動程式沒有正確的篩選器。請檢查您的原則以驗證篩選器。
.

MessageId=0x3622
Severity=Success
Facility=System
Language=Taiwanese
指定的篩選器無效。
.

MessageId=0x3623
Severity=Success
Facility=System
Language=Taiwanese
記憶體配置失敗。
.

MessageId=0x3624
Severity=Success
Facility=System
Language=Taiwanese
無法將安全性關聯新增至 IPSec 驅動程式。最常見的原因是 IKE 交涉花費太長時間才完成。如果問題持續發生，請降低發生錯誤電腦的負載。
.

MessageId=0x3625
Severity=Success
Facility=System
Language=Taiwanese
無效的原則。
.

MessageId=0x3626
Severity=Success
Facility=System
Language=Taiwanese
無效的 DOI。
.

MessageId=0x3627
Severity=Success
Facility=System
Language=Taiwanese
無效的情況。
.

MessageId=0x3628
Severity=Success
Facility=System
Language=Taiwanese
Diffie-Hellman 失敗。
.

MessageId=0x3629
Severity=Success
Facility=System
Language=Taiwanese
無效的 Diffie-Hellman 群組。
.

MessageId=0x362A
Severity=Success
Facility=System
Language=Taiwanese
加密承載時發生錯誤。
.

MessageId=0x362B
Severity=Success
Facility=System
Language=Taiwanese
解密承載時發生錯誤。
.

MessageId=0x362C
Severity=Success
Facility=System
Language=Taiwanese
原則符合錯誤。
.

MessageId=0x362D
Severity=Success
Facility=System
Language=Taiwanese
不支援的 ID。
.

MessageId=0x362E
Severity=Success
Facility=System
Language=Taiwanese
雜湊驗證失敗。
.

MessageId=0x362F
Severity=Success
Facility=System
Language=Taiwanese
無效的雜湊演算法。
.

MessageId=0x3630
Severity=Success
Facility=System
Language=Taiwanese
無效的雜湊大小。
.

MessageId=0x3631
Severity=Success
Facility=System
Language=Taiwanese
無效的加密演算法。
.

MessageId=0x3632
Severity=Success
Facility=System
Language=Taiwanese
無效的驗證演算法。
.

MessageId=0x3633
Severity=Success
Facility=System
Language=Taiwanese
無效的憑證簽章。
.

MessageId=0x3634
Severity=Success
Facility=System
Language=Taiwanese
載入失敗。
.

MessageId=0x3635
Severity=Success
Facility=System
Language=Taiwanese
已透過 RPC 呼叫刪除。
.

MessageId=0x3636
Severity=Success
Facility=System
Language=Taiwanese
為了執行重新初始化而建立的暫時狀態。這並非真正的失敗。
.

MessageId=0x3637
Severity=Success
Facility=System
Language=Taiwanese
在回應端存留時間通知中收到的存留時間值低於 Windows 2000 設定的最小值。請修正對等電腦上的原則。
.

MessageId=0x3639
Severity=Success
Facility=System
Language=Taiwanese
憑證中的金鑰長度對於設定的安全性需求而言太小。
.

MessageId=0x363A
Severity=Success
Facility=System
Language=Taiwanese
已超過與對等方建立的 MM SA 數目上限。
.

MessageId=0x363B
Severity=Success
Facility=System
Language=Taiwanese
IKE 收到停用交涉的原則。
.

MessageId=0x36B0
Severity=Success
Facility=System
Language=Taiwanese
啟用內容中沒有要求的區段。
.

MessageId=0x36B1
Severity=Success
Facility=System
Language=Taiwanese
因為應用程式設定不正確，所以無法啟動此應用程式。重新安裝應用程式可能可以解決此問題。
.

MessageId=0x36B2
Severity=Success
Facility=System
Language=Taiwanese
應用程式繫結資料格式無效。
.

MessageId=0x36B3
Severity=Success
Facility=System
Language=Taiwanese
您的系統上並未安裝參照的組件。
.

MessageId=0x36B4
Severity=Success
Facility=System
Language=Taiwanese
資訊清單檔案開頭沒有必要的標記和格式資訊。
.

MessageId=0x36B5
Severity=Success
Facility=System
Language=Taiwanese
資訊清單檔案包含一或多個語法錯誤。
.

MessageId=0x36B6
Severity=Success
Facility=System
Language=Taiwanese
應用程式嘗試啟用已停用的啟用內容。
.

MessageId=0x36B7
Severity=Success
Facility=System
Language=Taiwanese
在任何作用中的啟用內容中都找不到要求的查閱索引鍵。
.

MessageId=0x36B8
Severity=Success
Facility=System
Language=Taiwanese
應用程式需要的元件版本與另一個已經在使用中的元件版本衝突。
.

MessageId=0x36B9
Severity=Success
Facility=System
Language=Taiwanese
要求的啟用內容區段類型與使用的查詢 API 不相符。
.

MessageId=0x36BA
Severity=Success
Facility=System
Language=Taiwanese
系統資源不足，必須為目前的執行緒停用隔離啟用。
.

MessageId=0x36BB
Severity=Success
Facility=System
Language=Taiwanese
嘗試設定處理程序預設啟用內容失敗，因為已經設定了處理程序預設啟用內容。
.

MessageId=0x36BC
Severity=Success
Facility=System
Language=Taiwanese
無法辨識指定的編碼群組識別碼。
.

MessageId=0x36BD
Severity=Success
Facility=System
Language=Taiwanese
無法辨識要求的編碼。
.

MessageId=0x36BE
Severity=Success
Facility=System
Language=Taiwanese
資訊清單包含無效 URI 的參照。
.

MessageId=0x36BF
Severity=Success
Facility=System
Language=Taiwanese
應用程式資訊清單包含未安裝的相依組件參照。
.

MessageId=0x36C0
Severity=Success
Facility=System
Language=Taiwanese
應用程式所使用組件的資訊清單包含未安裝的相依組件參照。
.

MessageId=0x36C1
Severity=Success
Facility=System
Language=Taiwanese
資訊清單包含無效的組件識別屬性。
.

MessageId=0x36C2
Severity=Success
Facility=System
Language=Taiwanese
資訊清單的 assembly 元素上遺漏必要的預設命名空間規格。
.

MessageId=0x36C3
Severity=Success
Facility=System
Language=Taiwanese
資訊清單在組件元素上指定了預設的命名空間，但其值不是 \"urn:schemas-microsoft-com:asm.v1\"。
.

MessageId=0x36C4
Severity=Success
Facility=System
Language=Taiwanese
私用資訊清單探查已跨過與重新分析點關聯的路徑。
.

MessageId=0x36C5
Severity=Success
Facility=System
Language=Taiwanese
應用程式資訊清單直接或間接參照的兩個或多個元件含有相同名稱的檔案。
.

MessageId=0x36C6
Severity=Success
Facility=System
Language=Taiwanese
應用程式資訊清單直接或間接參照的兩個或多個元件含有相同名稱的視窗類別。
.

MessageId=0x36C7
Severity=Success
Facility=System
Language=Taiwanese
應用程式資訊清單直接或間接參照的兩個或多個元件含有相同的 COM 伺服器 CLSID。
.

MessageId=0x36C8
Severity=Success
Facility=System
Language=Taiwanese
應用程式資訊清單直接或間接參照的兩個或多個元件含有相同 COM 介面 IID 的代理程式。
.

MessageId=0x36C9
Severity=Success
Facility=System
Language=Taiwanese
應用程式資訊清單直接或間接參照的兩個或多個元件含有相同的 COM 類型程式庫 TLBID。
.

MessageId=0x36CA
Severity=Success
Facility=System
Language=Taiwanese
應用程式資訊清單直接或間接參照的兩個或多個元件含有相同的 COM ProgID。
.

MessageId=0x36CB
Severity=Success
Facility=System
Language=Taiwanese
應用程式資訊清單直接或間接參照的兩個或多個元件為同一元件的不同版本，這是不允許的。
.

MessageId=0x36CC
Severity=Success
Facility=System
Language=Taiwanese
元件的檔案與元件資訊清單中提供的驗證資訊不符。
.

MessageId=0x36CD
Severity=Success
Facility=System
Language=Taiwanese
原則資訊清單包含一個或多個語法錯誤。
.

MessageId=0x36CE
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：預期為字串常值，但找不到開頭引號字元。
.

MessageId=0x36CF
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：註解中使用了不正確的語法。
.

MessageId=0x36D0
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：名稱以無效的字元開頭。
.

MessageId=0x36D1
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：名稱包含無效的字元。
.

MessageId=0x36D2
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：字串常值包含無效的字元。
.

MessageId=0x36D3
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：XML 宣告的語法無效。
.

MessageId=0x36D4
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：在文字內容中發現無效的字元。
.

MessageId=0x36D5
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：缺少必要的空白字元。
.

MessageId=0x36D6
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：預期為字元 '>'。
.

MessageId=0x36D7
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：預期為分號字元。
.

MessageId=0x36D8
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：括號不成對。
.

MessageId=0x36D9
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：內部錯誤。
.

MessageId=0x36DA
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：此位置不允許使用空白字元。
.

MessageId=0x36DB
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：在目前編碼的無效狀態下到達檔案結尾。
.

MessageId=0x36DC
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：缺少括號。
.

MessageId=0x36DD
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：缺少單結尾引號或雙結尾引號字元（\' 或 \"）。
.

MessageId=0x36DE
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：名稱中不允許有多個冒號。
.

MessageId=0x36DF
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：無效的十進位數字字元。
.

MessageId=0x36E0
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：無效的十六進位數字字元。
.

MessageId=0x36E1
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：此平台的 Unicode 字元值無效。
.

MessageId=0x36E2
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：預期為空白字元或 '?'。
.

MessageId=0x36E3
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：此位置不預期出現結束標記。
.

MessageId=0x36E4
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：下列標記未關閉：%1。
.

MessageId=0x36E5
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：重複的屬性。
.

MessageId=0x36E6
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：XML 文件中只允許有一個最上層元素。
.

MessageId=0x36E7
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：在文件的最上層無效。
.

MessageId=0x36E8
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：無效的 XML 宣告。
.

MessageId=0x36E9
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：XML 文件必須有最上層元素。
.

MessageId=0x36EA
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：非預期的檔案結尾。
.

MessageId=0x36EB
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：參數實體無法在內部子集的標記宣告內使用。
.

MessageId=0x36EC
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：元素未關閉。
.

MessageId=0x36ED
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：結束元素缺少字元 '>'。
.

MessageId=0x36EE
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：字串常值未關閉。
.

MessageId=0x36EF
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：註解未關閉。
.

MessageId=0x36F0
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：宣告未關閉。
.

MessageId=0x36F1
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：CDATA 區段未關閉。
.

MessageId=0x36F2
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：命名空間前置詞不允許以保留字串 \"xml\" 開頭。
.

MessageId=0x36F3
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：系統不支援指定的編碼。
.

MessageId=0x36F4
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：不支援從目前的編碼切換至指定的編碼。
.

MessageId=0x36F5
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：名稱 'xml' 為保留名稱，且必須為小寫。
.

MessageId=0x36F6
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：standalone 屬性的值必須為 'yes' 或 'no'。
.

MessageId=0x36F7
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：standalone 屬性無法用於外部實體。
.

MessageId=0x36F8
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：無效的版本號碼。
.

MessageId=0x36F9
Severity=Success
Facility=System
Language=Taiwanese
資訊清單剖析錯誤：屬性與屬性值之間遺漏等號。
.

MessageId=0x36FA
Severity=Success
Facility=System
Language=Taiwanese
組件保護錯誤：無法復原指定的組件。
.

MessageId=0x36FB
Severity=Success
Facility=System
Language=Taiwanese
組件保護錯誤：組件的公開金鑰太短而不允許。
.

MessageId=0x36FC
Severity=Success
Facility=System
Language=Taiwanese
組件保護錯誤：組件的類別目錄無效，或與組件的資訊清單不相符。
.

MessageId=0x36FD
Severity=Success
Facility=System
Language=Taiwanese
無法將 HRESULT 轉譯成對應的 Win32 錯誤碼。
.

MessageId=0x36FE
Severity=Success
Facility=System
Language=Taiwanese
組件保護錯誤：遺漏組件的類別目錄。
.

MessageId=0x36FF
Severity=Success
Facility=System
Language=Taiwanese
提供的組件識別缺少此內容中必須存在的一或多個屬性。
.

MessageId=0x3700
Severity=Success
Facility=System
Language=Taiwanese
提供的組件識別有一或多個屬性名稱包含 XML 名稱中不允許的字元。
.

MessageId=0x3701
Severity=Success
Facility=System
Language=Taiwanese
找不到參考的組件。
.

MessageId=0x3702
Severity=Success
Facility=System
Language=Taiwanese
執行中執行緒的啟用內容啟用堆疊已損毀。
.

MessageId=0x3703
Severity=Success
Facility=System
Language=Taiwanese
此處理程序或執行緒的應用程式隔離中繼資料已損毀。
.

MessageId=0x3704
Severity=Success
Facility=System
Language=Taiwanese
正在停用的啟用內容並非最近啟用的啟用內容。
.

MessageId=0x3705
Severity=Success
Facility=System
Language=Taiwanese
正在停用的啟用內容對於目前的執行執行緒並非使用中。
.

MessageId=0x3706
Severity=Success
Facility=System
Language=Taiwanese
正在停用的啟用內容已經停用。
.

MessageId=0x3707
Severity=Success
Facility=System
Language=Taiwanese
隔離設施使用的元件已要求終止處理程序。
.

MessageId=0x3708
Severity=Success
Facility=System
Language=Taiwanese
核心模式元件正在釋放啟用內容的參考。
.

MessageId=0x3709
Severity=Success
Facility=System
Language=Taiwanese
無法產生系統預設組件的啟用內容。
.

MessageId=0x370A
Severity=Success
Facility=System
Language=Taiwanese
識別中屬性的值不在合法範圍內。
.

MessageId=0x370B
Severity=Success
Facility=System
Language=Taiwanese
識別中屬性的名稱不在合法範圍內。
.

MessageId=0x370C
Severity=Success
Facility=System
Language=Taiwanese
識別包含相同屬性的兩個定義。
.

MessageId=0x370D
Severity=Success
Facility=System
Language=Taiwanese
識別字串格式錯誤。這可能是因為結尾逗號、超過兩個未命名屬性、遺漏屬性名稱或遺漏屬性值所致。
.

MessageId=0x3A98
Severity=Success
Facility=System
Language=Taiwanese
指定的通道路徑無效。
.

MessageId=0x3A99
Severity=Success
Facility=System
Language=Taiwanese
指定的查詢無效。
.

MessageId=0x3A9A
Severity=Success
Facility=System
Language=Taiwanese
在資源中找不到發行者中繼資料。
.

MessageId=0x3A9B
Severity=Success
Facility=System
Language=Taiwanese
在資源中找不到事件定義的範本 (錯誤 = %1)。
.

MessageId=0x3A9C
Severity=Success
Facility=System
Language=Taiwanese
指定的發行者名稱無效。
.

MessageId=0x3A9D
Severity=Success
Facility=System
Language=Taiwanese
發行者引發的事件資料與發行者資訊清單中的事件範本定義不相容。
.

MessageId=0x3A9F
Severity=Success
Facility=System
Language=Taiwanese
找不到指定的通道。
.

MessageId=0x3AA0
Severity=Success
Facility=System
Language=Taiwanese
指定的 XML 文字格式不正確。請參閱擴充錯誤以取得詳細資訊。
.

MessageId=0x3AA1
Severity=Success
Facility=System
Language=Taiwanese
直接通道的事件會直接傳送到記錄檔，因此無法訂閱。
.

MessageId=0x3AA2
Severity=Success
Facility=System
Language=Taiwanese
設定錯誤。
.

MessageId=0x3AA3
Severity=Success
Facility=System
Language=Taiwanese
查詢結果已過時或無效，必須重新建立。這可能是因為建立查詢結果後記錄已清除或循環覆寫所致。
.

MessageId=0x3AA4
Severity=Success
Facility=System
Language=Taiwanese
查詢結果目前位於無效的位置。
.

MessageId=0x3AA5
Severity=Success
Facility=System
Language=Taiwanese
已登錄的 MSXML 不支援驗證。
.

MessageId=0x3AA6
Severity=Success
Facility=System
Language=Taiwanese
只有當運算式評估為節點集且不屬於另一個變更範圍作業的一部分時，運算式後面才可以接著變更範圍作業。
.

MessageId=0x3AA7
Severity=Success
Facility=System
Language=Taiwanese
無法從不代表元素集的詞彙執行步驟作業。
.

MessageId=0x3AA8
Severity=Success
Facility=System
Language=Taiwanese
二元運算子的左側引數必須是屬性、節點或變數。右側引數必須是常數。
.

MessageId=0x3AA9
Severity=Success
Facility=System
Language=Taiwanese
步驟作業必須包含節點測試，或在述詞的情況下，包含用來測試前面節點集中每個節點的代數運算式。
.

MessageId=0x3AAA
Severity=Success
Facility=System
Language=Taiwanese
目前不支援此資料類型。
.

MessageId=0x3AAB
Severity=Success
Facility=System
Language=Taiwanese
位置 %1!d! 發生語法錯誤
.

MessageId=0x3AAC
Severity=Success
Facility=System
Language=Taiwanese
此篩選器實作不支援這個運算子。
.

MessageId=0x3AAD
Severity=Success
Facility=System
Language=Taiwanese
遇到未預期的權杖。
.

MessageId=0x3AAE
Severity=Success
Facility=System
Language=Taiwanese
無法在已啟用的直接通道上執行所要求的作業。必須先停用此通道。
.

MessageId=0x3AAF
Severity=Success
Facility=System
Language=Taiwanese
通道屬性 %1 包含無效的值。該值的類型無效、超出其有效範圍、無法變更，或不支援這種類型的通道。
.

MessageId=0x3AB0
Severity=Success
Facility=System
Language=Taiwanese
發行者屬性 %1 包含無效的值。該值的類型無效、超出其有效範圍、無法變更，或不支援這種類型的發行者。
.

MessageId=0x3AB1
Severity=Success
Facility=System
Language=Taiwanese
通道啟用失敗。
.

MessageId=0x3AB2
Severity=Success
Facility=System
Language=Taiwanese
XPath 運算式超過支援的複雜度。請簡化運算式或將其拆分成多個運算式。
.

MessageId=0x3AB3
Severity=Success
Facility=System
Language=Taiwanese
訊息資源存在，但在訊息表中找不到該訊息。
.

MessageId=0x3AB4
Severity=Success
Facility=System
Language=Taiwanese
找不到所需訊息的訊息識別碼。
.

MessageId=0x3AB5
Severity=Success
Facility=System
Language=Taiwanese
找不到插入索引（%1）的替代字串。
.

MessageId=0x3AB6
Severity=Success
Facility=System
Language=Taiwanese
找不到參數參考（%1）的描述字串。
.

MessageId=0x3AB7
Severity=Success
Facility=System
Language=Taiwanese
已達到取代次數上限。
.

MessageId=0x3AB8
Severity=Success
Facility=System
Language=Taiwanese
找不到事件識別碼（%1）的事件定義。
.

MessageId=0x3AB9
Severity=Success
Facility=System
Language=Taiwanese
所需訊息的地區設定專屬資源不存在。
.

MessageId=0x3ABA
Severity=Success
Facility=System
Language=Taiwanese
該資源太舊，不受支援。
.

MessageId=0x3ABB
Severity=Success
Facility=System
Language=Taiwanese
該資源太新，不受支援。
.

MessageId=0x3ABC
Severity=Success
Facility=System
Language=Taiwanese
無法開啟查詢中索引為 %1!d! 的通道。
.

MessageId=0x3ABD
Severity=Success
Facility=System
Language=Taiwanese
發行者已停用，其資源無法使用。這通常會在發行者正在解除安裝或升級時發生。
.

MessageId=0x3ABE
Severity=Success
Facility=System
Language=Taiwanese
嘗試建立超出其有效範圍的數值類型。
.

MessageId=0xFFFF
Severity=Warning
Facility=System
Language=Taiwanese
嚴重失敗
.

MessageId=0x0
Severity=Warning
Facility=F004
Language=Taiwanese
無效的 OLEVERB 結構
.

MessageId=0x1
Severity=Warning
Facility=F004
Language=Taiwanese
無效的建議旗標
.

MessageId=0x2
Severity=Warning
Facility=F004
Language=Taiwanese
由於遺失相關資料，無法繼續列舉
.

MessageId=0x3
Severity=Warning
Facility=F004
Language=Taiwanese
此實作不接受建議
.

MessageId=0x4
Severity=Warning
Facility=F004
Language=Taiwanese
沒有此連線識別碼的連線
.

MessageId=0x5
Severity=Warning
Facility=F004
Language=Taiwanese
需要執行物件才能執行此操作
.

MessageId=0x6
Severity=Warning
Facility=F004
Language=Taiwanese
沒有可供操作的快取
.

MessageId=0x7
Severity=Warning
Facility=F004
Language=Taiwanese
未初始化的物件
.

MessageId=0x8
Severity=Warning
Facility=F004
Language=Taiwanese
連結物件的來源類別已變更
.

MessageId=0x9
Severity=Warning
Facility=F004
Language=Taiwanese
無法取得物件的 Moniker
.

MessageId=0xA
Severity=Warning
Facility=F004
Language=Taiwanese
無法繫結至來源
.

MessageId=0xB
Severity=Warning
Facility=F004
Language=Taiwanese
物件為靜態；不允許執行操作
.

MessageId=0xC
Severity=Warning
Facility=F004
Language=Taiwanese
使用者已從儲存對話方塊取消
.

MessageId=0xD
Severity=Warning
Facility=F004
Language=Taiwanese
無效的矩形
.

MessageId=0xE
Severity=Warning
Facility=F004
Language=Taiwanese
compobj.dll 版本太舊，無法搭配已初始化的 ole2.dll 使用
.

MessageId=0xF
Severity=Warning
Facility=F004
Language=Taiwanese
無效的視窗控制代碼
.

MessageId=0x10
Severity=Warning
Facility=F004
Language=Taiwanese
物件未處於任何就地作用中狀態
.

MessageId=0x11
Severity=Warning
Facility=F004
Language=Taiwanese
無法轉換物件
.

MessageId=0x12
Severity=Warning
Facility=F004
Language=Taiwanese
由於尚未指定物件的儲存空間，因此無法執行操作
.

MessageId=0x64
Severity=Warning
Facility=F004
Language=Taiwanese
無效的 FORMATETC 結構
.

MessageId=0x65
Severity=Warning
Facility=F004
Language=Taiwanese
無效的 DVTARGETDEVICE 結構
.

MessageId=0x66
Severity=Warning
Facility=F004
Language=Taiwanese
無效的 STDGMEDIUM 結構
.

MessageId=0x67
Severity=Warning
Facility=F004
Language=Taiwanese
無效的 STATDATA 結構
.

MessageId=0x68
Severity=Warning
Facility=F004
Language=Taiwanese
無效的 lindex
.

MessageId=0x69
Severity=Warning
Facility=F004
Language=Taiwanese
無效的 tymed
.

MessageId=0x6A
Severity=Warning
Facility=F004
Language=Taiwanese
無效的剪貼簿格式
.

MessageId=0x6B
Severity=Warning
Facility=F004
Language=Taiwanese
無效的外觀
.

MessageId=0x6C
Severity=Warning
Facility=F004
Language=Taiwanese
DVTARGETDEVICE 結構的 tdSize 參數無效
.

MessageId=0x6D
Severity=Warning
Facility=F004
Language=Taiwanese
物件不支援 IViewObject 介面
.

MessageId=0x100
Severity=Warning
Facility=F004
Language=Taiwanese
嘗試撤銷尚未註冊的置放目標
.

MessageId=0x101
Severity=Warning
Facility=F004
Language=Taiwanese
此視窗已註冊為置放目標
.

MessageId=0x102
Severity=Warning
Facility=F004
Language=Taiwanese
無效的視窗控制代碼
.

MessageId=0x110
Severity=Warning
Facility=F004
Language=Taiwanese
類別不支援彙總（或類別物件是遠端的）
.

MessageId=0x111
Severity=Warning
Facility=F004
Language=Taiwanese
ClassFactory 無法提供要求的類別
.

MessageId=0x112
Severity=Warning
Facility=F004
Language=Taiwanese
類別尚未取得使用授權
.

MessageId=0x150
Severity=Warning
Facility=F004
Language=Taiwanese
無法從登錄讀取機碼
.

MessageId=0x151
Severity=Warning
Facility=F004
Language=Taiwanese
無法將機碼寫入登錄
.

MessageId=0x152
Severity=Warning
Facility=F004
Language=Taiwanese
在登錄中找不到機碼
.

MessageId=0x153
Severity=Warning
Facility=F004
Language=Taiwanese
登錄的值無效
.

MessageId=0x154
Severity=Warning
Facility=F004
Language=Taiwanese
未註冊類別
.

MessageId=0x155
Severity=Warning
Facility=F004
Language=Taiwanese
未註冊介面
.

MessageId=0x156
Severity=Warning
Facility=F004
Language=Taiwanese
執行緒模型項目無效
.

MessageId=0x157
Severity=Warning
Facility=F004
Language=Taiwanese
套件中的註冊違反套件特定原則
.

MessageId=0x1
Severity=Warning
Facility=F00B
Language=Taiwanese
未知的信任提供者。
.

MessageId=0x2
Severity=Warning
Facility=F00B
Language=Taiwanese
指定的信任提供者不支援指定的信任驗證動作。
.

MessageId=0x3
Severity=Warning
Facility=F00B
Language=Taiwanese
為主旨指定的格式不受指定的信任提供者支援或不為其所知。
.

MessageId=0x4
Severity=Warning
Facility=F00B
Language=Taiwanese
該主旨未受信任以執行指定的動作。
.

MessageId=0x5
Severity=Warning
Facility=F00B
Language=Taiwanese
由於 ASN.1 編碼程序發生問題而導致的錯誤。
.

MessageId=0x6
Severity=Warning
Facility=F00B
Language=Taiwanese
由於 ASN.1 解碼程序發生問題而導致的錯誤。
.

MessageId=0x7
Severity=Warning
Facility=F00B
Language=Taiwanese
在適合使用屬性的位置讀取/寫入延伸，反之亦然。
.

MessageId=0x8
Severity=Warning
Facility=F00B
Language=Taiwanese
未指定的密碼編譯失敗。
.

MessageId=0x9
Severity=Warning
Facility=F00B
Language=Taiwanese
無法判斷資料的大小。
.

MessageId=0xA
Severity=Warning
Facility=F00B
Language=Taiwanese
無法判斷不定大小資料的大小。
.

MessageId=0xB
Severity=Warning
Facility=F00B
Language=Taiwanese
此物件不會讀取與寫入自動調整大小的資料。
.

MessageId=0x100
Severity=Warning
Facility=F00B
Language=Taiwanese
主旨中沒有簽章。
.

MessageId=0x101
Severity=Warning
Facility=F00B
Language=Taiwanese
與目前的系統時鐘或已簽署檔案中的時間戳記驗證時，所需的憑證不在其有效期間內。
.

MessageId=0x102
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證鏈結的有效期間未正確巢狀。
.

MessageId=0x103
Severity=Warning
Facility=F00B
Language=Taiwanese
只能當成終端實體使用的憑證正在被當成 CA 使用，反之亦然。
.

MessageId=0x104
Severity=Warning
Facility=F00B
Language=Taiwanese
違反憑證鏈結中的路徑長度限制。
.

MessageId=0x105
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證包含一個標示為「關鍵」的未知擴充功能。
.

MessageId=0x106
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證正用於其 CA 指定用途以外的用途。
.

MessageId=0x107
Severity=Warning
Facility=F00B
Language=Taiwanese
指定憑證的父系憑證事實上並未簽發該子系憑證。
.

MessageId=0x108
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證遺漏重要欄位或重要欄位的值為空白，例如主體或簽發者名稱。
.

MessageId=0x109
Severity=Warning
Facility=F00B
Language=Taiwanese
已處理憑證鏈結，但終止於不被信任提供者信任的根憑證。
.

MessageId=0x10A
Severity=Warning
Facility=F00B
Language=Taiwanese
無法建立通往受信任根授權單位的憑證鏈結。
.

MessageId=0x10B
Severity=Warning
Facility=F00B
Language=Taiwanese
一般性信任失敗。
.

MessageId=0x10C
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證已由其簽發者明確撤銷。
.

MessageId=0x10D
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證路徑終止於測試根憑證，在目前的原則設定下不受信任。
.

MessageId=0x10E
Severity=Warning
Facility=F00B
Language=Taiwanese
無法繼續撤銷程序 - 無法檢查憑證。
.

MessageId=0x10F
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證的 CN 名稱與傳遞的值不符。
.

MessageId=0x110
Severity=Warning
Facility=F00B
Language=Taiwanese
此憑證對要求的用法無效。
.

MessageId=0x111
Severity=Warning
Facility=F00B
Language=Taiwanese
使用者已明確將此憑證標示為不受信任。
.

MessageId=0x112
Severity=Warning
Facility=F00B
Language=Taiwanese
已正確處理憑證鏈結，但原則提供者不信任其中一個 CA 憑證。
.

MessageId=0x113
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證的原則無效。
.

MessageId=0x114
Severity=Warning
Facility=F00B
Language=Taiwanese
憑證具有無效的名稱。該名稱未包含在允許清單中，或是已明確排除。
.
