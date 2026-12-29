;//
;// iologmsg.mc MESSAGE resources for iologmsg.dll
;//

MessageIdTypedef=NTSTATUS

SeverityNames=(Success=0x0:STATUS_SEVERITY_SUCCESS
               Informational=0x1:STATUS_SEVERITY_INFORMATIONAL
               Warning=0x2:STATUS_SEVERITY_WARNING
               Error=0x3:STATUS_SEVERITY_ERROR
              )

FacilityNames=(RpcRuntime=0x2:FACILITY_RPC_RUNTIME
               RpcStubs=0x3:FACILITY_RPC_STUBS
               IO=0x4:FACILITY_IO_ERROR_CODE
               MCA=0x5:FACILITY_MCA_ERROR_CODE
              )

LanguageNames=(English=0x409:MSG00409 Chinese=0x804:MSG00804 Taiwanese=0x404:MSG00404)


;//
;// message definitions
;//

;// Facility=IO

;// IO Error messages

MessageId=1
Severity=Success
Facility=IO
SymbolicName=IO_ERR_RETRY_SUCCEEDED
Language=English
A retry succeeded.
.
Language=Chinese
重试成功。
.
Language=Taiwanese
重試成功。
.

MessageId=2
Severity=Error
Facility=IO
SymbolicName=IO_ERR_INSUFFICIENT_RESOURCES
Language=English
Insufficient resources.
.
Language=Chinese
资源不足。
.
Language=Taiwanese
資源不足。
.

MessageId=3
Severity=Error
Facility=IO
SymbolicName=IO_ERR_CONFIGURATION_ERROR
Language=English
Driver or device is incorrectly configured for %1.
.
Language=Chinese
为 %1 配置的驱动程序或设备不正确。
.
Language=Taiwanese
為 %1 設定的驅動程式或裝置不正確。
.

MessageId=4
Severity=Error
Facility=IO
SymbolicName=IO_ERR_DRIVER_ERROR
Language=English
Driver detected an internal error in its data structures for %1.
.
Language=Chinese
驱动程序在 %1 的数据结构中检测到内部错误。
.
Language=Taiwanese
驅動程式在 %1 的資料結構中偵測到內部錯誤。
.

MessageId=5
Severity=Error
Facility=IO
SymbolicName=IO_ERR_PARITY
Language=English
A parity error was detected on %1.
.
Language=Chinese
在 %1 上检测到奇偶校验错误。
.
Language=Taiwanese
在 %1 上偵測到同位檢查錯誤。
.

MessageId=6
Severity=Error
Facility=IO
SymbolicName=IO_ERR_SEEK_ERROR
Language=English
The device, %1, had a seek error.
.
Language=Chinese
设备 %1 发生寻道错误。
.
Language=Taiwanese
裝置 %1 發生搜尋錯誤。
.

MessageId=7
Severity=Error
Facility=IO
SymbolicName=IO_ERR_BAD_BLOCK
Language=English
The device, %1, has a bad block.
.
Language=Chinese
设备 %1 存在坏块。
.
Language=Taiwanese
裝置 %1 有損毀的區塊。
.

MessageId=8
Severity=Error
Facility=IO
SymbolicName=IO_ERR_OVERRUN_ERROR
Language=English
An overrun occurred on %1.
.
Language=Chinese
在 %1 上发生溢出。
.
Language=Taiwanese
在 %1 上發生滿溢。
.

MessageId=9
Severity=Error
Facility=IO
SymbolicName=IO_ERR_TIMEOUT
Language=English
The device, %1, did not respond within the timeout period.
.
Language=Chinese
设备 %1 在超时时间内没有响应。
.
Language=Taiwanese
裝置 %1 在逾時期限內沒有回應。
.

MessageId=10
Severity=Error
Facility=IO
SymbolicName=IO_ERR_SEQUENCE
Language=English
The driver detected an unexpected sequence by the device, %1.
.
Language=Chinese
驱动程序检测到设备 %1 的意外序列。
.
Language=Taiwanese
驅動程式偵測到裝置 %1 出現未預期的順序。
.

MessageId=11
Severity=Error
Facility=IO
SymbolicName=IO_ERR_CONTROLLER_ERROR
Language=English
The driver detected a controller error on %1.
.
Language=Chinese
驱动程序在 %1 上检测到控制器错误。
.
Language=Taiwanese
驅動程式在 %1 上偵測到控制器錯誤。
.

MessageId=12
Severity=Error
Facility=IO
SymbolicName=IO_ERR_INTERNAL_ERROR
Language=English
The driver detected an internal driver error on %1.
.
Language=Chinese
驱动程序检测到 %1 上的内部驱动程序错误。
.
Language=Taiwanese
驅動程式在 %1 上偵測到內部驅動程式錯誤。
.

MessageId=13
Severity=Error
Facility=IO
SymbolicName=IO_ERR_INCORRECT_IRQL
Language=English
The driver was configured with an incorrect interrupt for %1.
.
Language=Chinese
驱动程序为 %1 配置了不正确的中断。
.
Language=Taiwanese
驅動程式為 %1 設定了不正確的中斷。
.

MessageId=14
Severity=Error
Facility=IO
SymbolicName=IO_ERR_INVALID_IOBASE
Language=English
The driver was configured with an invalid I/O base address for %1.
.
Language=Chinese
驱动程序为 %1 配置了无效的 I/O 基址。
.
Language=Taiwanese
驅動程式為 %1 設定了無效的 I/O 基底位址。
.

MessageId=15
Severity=Error
Facility=IO
SymbolicName=IO_ERR_NOT_READY
Language=English
Insufficient resources.
.
Language=Chinese
资源不足。
.
Language=Taiwanese
資源不足。
.

MessageId=16
Severity=Error
Facility=IO
SymbolicName=IO_ERR_INVALID_REQUEST
Language=English
The request is incorrectly formatted for %1.
.
Language=Chinese
对 %1 的请求格式不正确。
.
Language=Taiwanese
對 %1 的要求格式不正確。
.

MessageId=17
Severity=Error
Facility=IO
SymbolicName=IO_ERR_VERSION
Language=English
The wrong version of the driver has been loaded.
.
Language=Chinese
加载了错误版本的驱动程序。
.
Language=Taiwanese
載入了錯誤版本的驅動程式。
.

MessageId=18
Severity=Error
Facility=IO
SymbolicName=IO_ERR_LAYERED_FAILURE
Language=English
The driver beneath this one has failed in some way for %1.
.
Language=Chinese
对于 %1，此驱动程序下层的驱动程序在某方面执行失败。
.
Language=Taiwanese
對 %1 而言，此驅動程式下層的驅動程式在某方面失敗。
.

MessageId=19
Severity=Error
Facility=IO
SymbolicName=IO_ERR_RESET
Language=English
The device, %1, has been reset.
.
Language=Chinese
设备 %1 已被重置。
.
Language=Taiwanese
裝置 %1 已被重設。
.

MessageId=20
Severity=Error
Facility=IO
SymbolicName=IO_ERR_PROTOCOL
Language=English
A transport driver received a frame which violated the protocol.
.
Language=Chinese
传输驱动程序收到违反协议的帧。
.
Language=Taiwanese
傳輸驅動程式收到違反通訊協定的框架。
.

MessageId=21
Severity=Error
Facility=IO
SymbolicName=IO_ERR_MEMORY_CONFLICT_DETECTED
Language=English
A conflict has been detected between two drivers which claimed two overlapping
memory regions.
Driver %2, with device <%3>, claimed a memory range with starting address
in data address 0x28 and 0x2c, and length in data address 0x30.
.
Language=Chinese
检测到两个请求了重叠内存区域的驱动程序之间存在冲突。
带有设备 <%3> 的驱动程序 %2 请求了一个内存范围，其起始地址
位于数据地址 0x28 和 0x2c，长度位于数据地址 0x30。
.
Language=Taiwanese
偵測到兩個宣告重疊記憶體區域的驅動程式之間發生衝突。
具有裝置 <%3> 的驅動程式 %2 宣告了一個記憶體範圍，起始位址
位於資料位址 0x28 和 0x2c，長度位於資料位址 0x30。
.

MessageId=22
Severity=Error
Facility=IO
SymbolicName=IO_ERR_PORT_CONFLICT_DETECTED
Language=English
A conflict has been detected between two drivers which claimed two overlapping
Io port regions.
Driver %2, with device <%3>, claimed an IO port range with starting address
in data address 0x28 and 0x2c, and length in data address 0x30.
.
Language=Chinese
检测到两个请求了重叠 I/O 端口区域的驱动程序之间存在冲突。
带有设备 <%3> 的驱动程序 %2 请求了一个 I/O 端口范围，其起始地址
位于数据地址 0x28 和 0x2c，长度位于数据地址 0x30。
.
Language=Taiwanese
偵測到兩個宣告重疊 I/O 連接埠區域的驅動程式之間發生衝突。
具有裝置 <%3> 的驅動程式 %2 宣告了一個 I/O 連接埠範圍，起始位址
位於資料位址 0x28 和 0x2c，長度位於資料位址 0x30。
.

MessageId=23
Severity=Error
Facility=IO
SymbolicName=IO_ERR_DMA_CONFLICT_DETECTED
Language=English
A conflict has been detected between two drivers which claimed equivalent DMA
channels.
Driver %2, with device <%3>, claimed the DMA Channel in data address 0x28, with
optinal port in data address 0x2c.
.
Language=Chinese
检测到两个请求了相同 DMA 通道的驱动程序之间存在冲突。
带有设备 <%3> 的驱动程序 %2 请求了位于数据地址 0x28 的 DMA 通道，以及
位于数据地址 0x2c 的可选端口。
.
Language=Taiwanese
偵測到兩個宣告相同 DMA 通道的驅動程式之間發生衝突。
具有裝置 <%3> 的驅動程式 %2 宣告了位於資料位址 0x28 的 DMA 通道，以及
位於資料位址 0x2c 的選用連接埠。
.

MessageId=24
Severity=Error
Facility=IO
SymbolicName=IO_ERR_IRQ_CONFLICT_DETECTED
Language=English
A conflict has been detected between two drivers which claimed equivalent IRQs.
Driver %2, with device <%3>, claimed an interrupt with Level in data address
0x28, vector in data address 0x2c and Affinity in data address 0x30.
.
Language=Chinese
检测到两个请求了相同 IRQ 的驱动程序之间存在冲突。
带有设备 <%3> 的驱动程序 %2 请求了一个中断，其级别位于数据地址
0x28，向量位于数据地址 0x2c，关联性位于数据地址 0x30。
.
Language=Taiwanese
偵測到兩個宣告相同 IRQ 的驅動程式之間發生衝突。
具有裝置 <%3> 的驅動程式 %2 宣告了一個中斷，層級位於資料位址
0x28，向量位於資料位址 0x2c，親和性位於資料位址 0x30。
.

MessageId=25
Severity=Error
Facility=IO
SymbolicName=IO_ERR_BAD_FIRMWARE
Language=English
Insufficient resources.
The driver has detected a device with old or out-of-date firmware. The
device will not be used.
.
Language=Chinese
资源不足。
驱动程序检测到设备具有旧的或过时的固件。将
不会使用该设备。
.
Language=Taiwanese
資源不足。
驅動程式偵測到裝置具有舊版或過時的韌體。將
不會使用該裝置。
.

MessageId=26
Severity=Warning
Facility=IO
SymbolicName=IO_WRN_BAD_FIRMWARE
Language=English
The driver has detected that device %1 has old or out-of-date firmware.
Reduced performance may result.
.
Language=Chinese
驱动程序检测到设备 %1 具有旧的或过时的固件。
这可能会导致性能降低。
.
Language=Taiwanese
驅動程式偵測到裝置 %1 具有舊版或過時的韌體。
這可能會導致效能降低。
.

MessageId=27
Severity=Error
Facility=IO
SymbolicName=IO_ERR_DMA_RESOURCE_CONFLICT
Language=English
The device could not allocate one or more required resources due to conflicts
with other devices. The device DMA setting of '%2' could not be
satisified due to a conflict with Driver '%3'.
.
Language=Chinese
由于与其他设备冲突，该设备无法分配一个或多个所需资源。
由于与驱动程序 '%3' 冲突，无法满足 '%2' 的设备 DMA
设置。
.
Language=Taiwanese
由於與其他裝置衝突，裝置無法配置一或多個所需的資源。
由於與驅動程式 '%3' 衝突，無法滿足 '%2' 的裝置 DMA
設定。
.

MessageId=28
Severity=Error
Facility=IO
SymbolicName=IO_ERR_INTERRUPT_RESOURCE_CONFLICT
Language=English
The device could not allocate one or more required resources due to conflicts
with other devices. The device interrupt setting of '%2' could not be
satisified due to a conflict with Driver '%3'.
.
Language=Chinese
由于与其他设备冲突，该设备无法分配一个或多个所需资源。
由于与驱动程序 '%3' 冲突，无法满足 '%2' 的设备中断
设置。
.
Language=Taiwanese
由於與其他裝置衝突，裝置無法配置一或多個所需的資源。
由於與驅動程式 '%3' 衝突，無法滿足 '%2' 的裝置中斷
設定。
.

MessageId=29
Severity=Error
Facility=IO
SymbolicName=IO_ERR_MEMORY_RESOURCE_CONFLICT
Language=English
The device could not allocate one or more required resources due to conflicts
with other devices. The device memory setting of '%2' could not be
satisified due to a conflict with Driver '%3'.
.
Language=Chinese
由于与其他设备冲突，该设备无法分配一个或多个所需资源。
由于与驱动程序 '%3' 冲突，无法满足 '%2' 的设备内存
设置。
.
Language=Taiwanese
由於與其他裝置衝突，裝置無法配置一或多個所需的資源。
由於與驅動程式 '%3' 衝突，無法滿足 '%2' 的裝置記憶體
設定。
.

MessageId=30
Severity=Error
Facility=IO
SymbolicName=IO_ERR_PORT_RESOURCE_CONFLICT
Language=English
The device could not allocate one or more required resources due to conflicts
with other devices. The device port setting of '%2' could not be
satisified due to a conflict with Driver '%3'.
.
Language=Chinese
由于与其他设备冲突，该设备无法分配一个或多个所需资源。
由于与驱动程序 '%3' 冲突，无法满足 '%2' 的设备端口
设置。
.
Language=Taiwanese
由於與其他裝置衝突，裝置無法配置一或多個所需的資源。
由於與驅動程式 '%3' 衝突，無法滿足 '%2' 的裝置連接埠
設定。
.

MessageId=31
Severity=Error
Facility=IO
SymbolicName=IO_BAD_BLOCK_WITH_NAME
Language=English
The file %2 on device %1 contains a bad disk block.
.
Language=Chinese
设备 %1 上的文件 %2 包含坏磁盘块。
.
Language=Taiwanese
裝置 %1 上的檔案 %2 包含損毀的磁碟區塊。
.

MessageId=32
Severity=Warning
Facility=IO
SymbolicName=IO_WRITE_CACHE_ENABLED
Language=English
The driver detected that the device %1 has its write cache enabled. Data corruption may occur.
.
Language=Chinese
驱动程序检测到设备 %1 已启用写入缓存。可能会发生数据损坏。
.
Language=Taiwanese
驅動程式偵測到裝置 %1 已啟用寫入快取。可能會發生資料損毀。
.

MessageId=33
Severity=Warning
Facility=IO
SymbolicName=IO_RECOVERED_VIA_ECC
Language=English
Data was recovered using error correction code on device %1.
.
Language=Chinese
已使用设备 %1 上的纠错码恢复数据。
.
Language=Taiwanese
已使用裝置 %1 上的錯誤更正碼復原資料。
.

MessageId=34
Severity=Warning
Facility=IO
SymbolicName=IO_WRITE_CACHE_DISABLED
Language=English
The driver disabled the write cache on device %1.
.
Language=Chinese
驱动程序已禁用设备 %1 上的写入缓存。
.
Language=Taiwanese
驅動程式已停用裝置 %1 上的寫入快取。
.

MessageId=36
Severity=Informational
Facility=IO
SymbolicName=IO_FILE_QUOTA_THRESHOLD
Language=English
A user hit their quota threshold on volume %2.
.
Language=Chinese
用户在卷 %2 上达到了其配额阈值。
.
Language=Taiwanese
使用者在磁碟區 %2 上達到其配額臨界值。
.

MessageId=37
Severity=Informational
Facility=IO
SymbolicName=IO_FILE_QUOTA_LIMIT
Language=English
A user hit their quota limit on volume %2.
.
Language=Chinese
用户在卷 %2 上达到了其配额限制。
.
Language=Taiwanese
使用者在磁碟區 %2 上達到其配額限制。
.

MessageId=38
Severity=Informational
Facility=IO
SymbolicName=IO_FILE_QUOTA_STARTED
Language=English
The system has started rebuilding the user disk quota information on
device %1 with label "%2".
.
Language=Chinese
系统已开始重建标签为 "%2" 的设备 %1 上的
用户磁盘配额信息。
.
Language=Taiwanese
系統已開始重建標籤為 "%2" 之裝置 %1 上的
使用者磁碟配額資訊。
.

MessageId=39
Severity=Informational
Facility=IO
SymbolicName=IO_FILE_QUOTA_SUCCEEDED
Language=English
The system has successfully rebuilt the user disk quota information on
device %1 with label "%2".
.
Language=Chinese
系统已成功重建标签为 "%2" 的设备 %1 上的
用户磁盘配额信息。
.
Language=Taiwanese
系統已成功重建標籤為 "%2" 之裝置 %1 上的
使用者磁碟配額資訊。
.

MessageId=40
Severity=Warning
Facility=IO
SymbolicName=IO_FILE_QUOTA_FAILED
Language=English
The system has encounted an error rebuilding the user disk quota
information on device %1 with label "%2".
.
Language=Chinese
系统在重建标签为 "%2" 的设备 %1 上的用户磁盘
配额信息时遇到错误。
.
Language=Taiwanese
系統在重建標籤為 "%2" 之裝置 %1 上的使用者磁碟
配額資訊時發生錯誤。
.
