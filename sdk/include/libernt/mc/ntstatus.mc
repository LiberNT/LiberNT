MessageIdTypedef=NTSTATUS
SeverityNames=(Success=0x0:STATUS_SEVERITY_SUCCESS
Informational=0x1:STATUS_SEVERITY_INFORMATIONAL
Warning=0x2:STATUS_SEVERITY_WARNING
Error=0x3:STATUS_SEVERITY_ERROR
)

FacilityNames=(System=0x0
Debugger=0x1:FACILITY_DEBUGGER
RpcRuntime=0x2:FACILITY_RPC_RUNTIME
RpcStubs=0x3:FACILITY_RPC_STUBS
Io=0x4:FACILITY_IO_ERROR_CODE
CTX=0xa:FACILITY_TERMINAL_SERVER
USB=0x10:FACILITY_USB_ERROR_CODE
HID=0x11:FACILITY_HID_ERROR_CODE
FIREWIRE=0x12:FACILITY_FIREWIRE_ERROR_CODE
Cluster=0x13:FACILITY_CLUSTER_ERROR_CODE
ACPI=0x14:FACILITY_ACPI_ERROR_CODE
SXS=0x15:FACILITY_SXS_ERROR_CODE
)
LanguageNames=(English=0x409:MSG00409 Chinese=0x804:MSG00804 Taiwanese=0x404:MSG00404)

MessageId=0x00
Severity=Success
Facility=System
SymbolicName=STATUS_WAIT_0
Language=English
STATUS_WAIT_0
.
Language=Chinese
STATUS_WAIT_0
.
Language=Taiwanese
STATUS_WAIT_0
.

MessageId=0x01
Severity=Success
Facility=System
SymbolicName=STATUS_WAIT_1
Language=English
STATUS_WAIT_1
.
Language=Chinese
STATUS_WAIT_1
.
Language=Taiwanese
STATUS_WAIT_1
.

MessageId=0x02
Severity=Success
Facility=System
SymbolicName=STATUS_WAIT_2
Language=English
STATUS_WAIT_2
.
Language=Chinese
STATUS_WAIT_2
.
Language=Taiwanese
STATUS_WAIT_2
.

MessageId=0x03
Severity=Success
Facility=System
SymbolicName=STATUS_WAIT_3
Language=English
STATUS_WAIT_3
.
Language=Chinese
STATUS_WAIT_3
.
Language=Taiwanese
STATUS_WAIT_3
.

MessageId=0x80
Severity=Success
Facility=System
SymbolicName=STATUS_ABANDONED
Language=English
STATUS_ABANDONED_WAIT_0
.
Language=Chinese
GUID 分配服务器目前[已]被禁用。
.
Language=Taiwanese
GUID 配置伺服器目前[已]停用。
.

MessageId=0xc0
Severity=Success
Facility=System
SymbolicName=STATUS_USER_APC
Language=English
STATUS_USER_APC
.
Language=Chinese
此设备不存在。
.
Language=Taiwanese
這個裝置不存在。
.

MessageId=0x100
Severity=Success
Facility=System
SymbolicName=STATUS_KERNEL_APC
Language=English
STATUS_KERNEL_APC
.
Language=Chinese
表示在指定的环境块中找不到指定的环境变量名称。
.
Language=Taiwanese
表示在指定的環境區塊中找不到指定的環境變數名稱。
.

MessageId=0x101
Severity=Success
Facility=System
SymbolicName=STATUS_ALERTED
Language=English
STATUS_ALERTED
.
Language=Chinese
表示尝试删除的目录不为空。
.
Language=Taiwanese
表示嘗試刪除的目錄不是空的。
.

MessageId=0x102
Severity=Success
Facility=System
SymbolicName=STATUS_TIMEOUT
Language=English
STATUS_TIMEOUT
.
Language=Chinese
{损坏的文件}
文件或目录 %hs 已损坏且无法读取。
请运行 Chkdsk 工具。
.
Language=Taiwanese
{檔案損毀}
檔案或目錄 %hs 已損毀且無法讀取。
請執行 Chkdsk 公用程式。
.

MessageId=0x103
Severity=Success
Facility=System
SymbolicName=STATUS_PENDING
Language=English
The operation that was requested is pending completion.
.
Language=Chinese
请求的操作正在等待完成。
.
Language=Taiwanese
要求的作業正在等待完成。
.

MessageId=0x104
Severity=Success
Facility=System
SymbolicName=STATUS_REPARSE
Language=English
A reparse should be performed by the Object Manager since the name of the file resulted in a symbolic link.
.
Language=Chinese
由于文件名指向符号链接，对象管理器应执行重解析。
.
Language=Taiwanese
由於檔案名稱產生符號連結，物件管理員應執行重新剖析。
.

MessageId=0x105
Severity=Success
Facility=System
SymbolicName=STATUS_MORE_ENTRIES
Language=English
Returned by enumeration APIs to indicate more information is available to successive calls.
.
Language=Chinese
由枚举 API 返回，表示后续调用可获取更多信息。
.
Language=Taiwanese
由列舉 API 傳回，表示後續呼叫有更多可用資訊。
.

MessageId=0x106
Severity=Success
Facility=System
SymbolicName=STATUS_NOT_ALL_ASSIGNED
Language=English
Indicates not all privileges referenced are assigned to the caller.
This allows, for example, all privileges to be disabled without having to know exactly which privileges are assigned.
.
Language=Chinese
表示并非所有引用的特权都已分配给调用方。
例如，这允许禁用所有特权而无需确切知道分配了哪些特权。
.
Language=Taiwanese
表示並非所有參考的權限都已指派給呼叫端。
例如，這可讓您停用所有權限，而無須確切知道指派了哪些權限。
.

MessageId=0x107
Severity=Success
Facility=System
SymbolicName=STATUS_SOME_NOT_MAPPED
Language=English
Some of the information to be translated has not been translated.
.
Language=Chinese
部分要转换的信息尚未转换。
.
Language=Taiwanese
部分要轉譯的資訊尚未轉譯。
.

MessageId=0x108
Severity=Success
Facility=System
SymbolicName=STATUS_OPLOCK_BREAK_IN_PROGRESS
Language=English
An open/create operation completed while an oplock break is underway.
.
Language=Chinese
在机会锁中断正在进行时完成了打开/创建操作。
.
Language=Taiwanese
在機會鎖中斷進行期間完成了開啟/建立作業。
.

MessageId=0x109
Severity=Success
Facility=System
SymbolicName=STATUS_VOLUME_MOUNTED
Language=English
A new volume has been mounted by a file system.
.
Language=Chinese
文件系统已装载新卷。
.
Language=Taiwanese
檔案系統已掛接新的磁碟區。
.

MessageId=0x10c
Severity=Success
Facility=System
SymbolicName=STATUS_NOTIFY_ENUM_DIR
Language=English
This indicates that a notify change request is being completed and that the information is not being returned in the caller's buffer.
The caller now needs to enumerate the files to find the changes.
.
Language=Chinese
这表示更改通知请求正在完成，且信息未在调用方的缓冲区中返回。
调用方现在需要枚举文件以查找更改。
.
Language=Taiwanese
這表示變更通知要求即將完成，且資訊不會傳回呼叫端的緩衝區中。
呼叫端現在必須列舉檔案以找出變更。
.

MessageId=0x110
Severity=Success
Facility=System
SymbolicName=STATUS_PAGE_FAULT_TRANSITION
Language=English
Page fault was a transition fault.
.
Language=Chinese
页错误是转换错误。
.
Language=Taiwanese
分頁錯誤是轉換錯誤。
.

MessageId=0x111
Severity=Success
Facility=System
SymbolicName=STATUS_PAGE_FAULT_DEMAND_ZERO
Language=English
Page fault was a demand zero fault.
.
Language=Chinese
页错误是请求零错误。
.
Language=Taiwanese
分頁錯誤是請求零錯誤。
.

MessageId=0x112
Severity=Success
Facility=System
SymbolicName=STATUS_PAGE_FAULT_COPY_ON_WRITE
Language=English
Page fault was a demand zero fault.
.
Language=Chinese
页错误是请求零错误。
.
Language=Taiwanese
分頁錯誤是請求零錯誤。
.

MessageId=0x113
Severity=Success
Facility=System
SymbolicName=STATUS_PAGE_FAULT_GUARD_PAGE
Language=English
Page fault was a demand zero fault.
.
Language=Chinese
页错误是请求零错误。
.
Language=Taiwanese
分頁錯誤是請求零錯誤。
.

MessageId=0x114
Severity=Success
Facility=System
SymbolicName=STATUS_PAGE_FAULT_PAGING_FILE
Language=English
Page fault was satisfied by reading from a secondary storage device.
.
Language=Chinese
已通过从辅助存储设备读取解决了页错误。
.
Language=Taiwanese
已透過從輔助儲存裝置讀取滿足分頁錯誤。
.

MessageId=0x115
Severity=Success
Facility=System
SymbolicName=STATUS_CACHE_PAGE_LOCKED
Language=English
Cached page was locked during operation.
.
Language=Chinese
在操作期间已锁定缓存页。
.
Language=Taiwanese
操作期間快取分頁已鎖定。
.

MessageId=0x116
Severity=Success
Facility=System
SymbolicName=STATUS_CRASH_DUMP
Language=English
Crash dump exists in paging file.
.
Language=Chinese
分页文件中存在崩溃转储。
.
Language=Taiwanese
分頁檔中有損毀傾印。
.

MessageId=0x117
Severity=Success
Facility=System
SymbolicName=STATUS_BUFFER_ALL_ZEROS
Language=English
Specified buffer contains all zeros.
.
Language=Chinese
指定的缓冲区全为零。
.
Language=Taiwanese
指定的緩衝區全為零。
.

MessageId=0x118
Severity=Success
Facility=System
SymbolicName=STATUS_REPARSE_OBJECT
Language=English
A reparse should be performed by the Object Manager since the name of the file resulted in a symbolic link.
.
Language=Chinese
由于文件名生成了符号链接，对象管理器应执行重解析。
.
Language=Taiwanese
因為檔案名稱產生了符號連結，物件管理員應該執行重新剖析。
.

MessageId=0x119
Severity=Success
Facility=System
SymbolicName=STATUS_RESOURCE_REQUIREMENTS_CHANGED
Language=English
The device has succeeded a query-stop and its resource requirements have changed.
.
Language=Chinese
设备已成功完成查询停止，且其资源要求已更改。
.
Language=Taiwanese
裝置已成功完成查詢停止，而且其資源需求已經變更。
.

MessageId=0x120
Severity=Success
Facility=System
SymbolicName=STATUS_TRANSLATION_COMPLETE
Language=English
The translator has translated these resources into the global space and no further translations should be performed.
.
Language=Chinese
转换程序已将这些资源转换到全局空间中，不应再执行进一步转换。
.
Language=Taiwanese
轉譯程式已將這些資源轉譯到全域空間，不應執行進一步轉譯。
.

MessageId=0x121
Severity=Success
Facility=System
SymbolicName=STATUS_DS_MEMBERSHIP_EVALUATED_LOCALLY
Language=English
The directory service evaluated group memberships locally, as it was unable to contact a global catalog server.
.
Language=Chinese
由于无法联系全局编录服务器，目录服务已在本地评估组成员身份。
.
Language=Taiwanese
因為無法連線到通用類別目錄伺服器，所以目錄服務已在本機評估群組成員資格。
.

MessageId=0x122
Severity=Success
Facility=System
SymbolicName=STATUS_NOTHING_TO_TERMINATE
Language=English
A process being terminated has no threads to terminate.
.
Language=Chinese
正在终止的进程没有要终止的线程。
.
Language=Taiwanese
正在終止的處理程序沒有要終止的執行緒。
.

MessageId=0x123
Severity=Success
Facility=System
SymbolicName=STATUS_PROCESS_NOT_IN_JOB
Language=English
The specified process is not part of a job.
.
Language=Chinese
指定的进程不是作业的一部分。
.
Language=Taiwanese
指定的處理程序不是工作的一部分。
.

MessageId=0x124
Severity=Success
Facility=System
SymbolicName=STATUS_PROCESS_IN_JOB
Language=English
The specified process is part of a job.
.
Language=Chinese
指定的进程是作业的一部分。
.
Language=Taiwanese
指定的處理程序是工作的一部分。
.

MessageId=0x125
Severity=Success
Facility=System
SymbolicName=STATUS_VOLSNAP_HIBERNATE_READY
Language=English
{Volume Shadow Copy Service}
The system is now ready for hibernation.
.
Language=Chinese
{卷影复制服务}
系统现在已准备好休眠。
.
Language=Taiwanese
{磁碟區陰影複製服務}
系統現在已準備好進入休眠。
.

MessageId=0x126
Severity=Success
Facility=System
SymbolicName=STATUS_FSFILTER_OP_COMPLETED_SUCCESSFULLY
Language=English
A file system or file system filter driver has successfully completed an FsFilter operation.
.
Language=Chinese
文件系统或文件系统筛选器驱动程序已成功完成 FsFilter 操作。
.
Language=Taiwanese
檔案系統或檔案系統篩選器驅動程式已順利完成 FsFilter 作業。
.

MessageId=0x367
Severity=Success
Facility=System
SymbolicName=STATUS_WAIT_FOR_OPLOCK
Language=English
An operation is blocked waiting for an oplock.
.
Language=Chinese
操作因等待机会锁而被阻止。
.
Language=Taiwanese
作業因等待機會鎖定而被封鎖。
.

MessageId=0x1
Severity=Success
Facility=Debugger
SymbolicName=DBG_EXCEPTION_HANDLED
Language=English
Debugger handled exception
.
Language=Chinese
调试器已处理异常
.
Language=Taiwanese
偵錯工具已處理例外狀況
.

MessageId=0x2
Severity=Success
Facility=Debugger
SymbolicName=DBG_CONTINUE
Language=English
Debugger continued
.
Language=Chinese
调试器已继续
.
Language=Taiwanese
偵錯工具已繼續
.

MessageId=0x0
Severity=Informational
Facility=System
SymbolicName=STATUS_OBJECT_NAME_EXISTS
Language=English
{Object Exists}
An attempt was made to create an object and the object name already existed.
.
Language=Chinese
{对象已存在}
试图创建一个对象，但该对象名称已存在。
.
Language=Taiwanese
{物件已存在}
嘗試建立物件，但物件名稱已經存在。
.

MessageId=0x1
Severity=Informational
Facility=System
SymbolicName=STATUS_THREAD_WAS_SUSPENDED
Language=English
{Thread Suspended}
A thread termination occurred while the thread was suspended. The thread was resumed, and termination proceeded.
.
Language=Chinese
{线程已挂起}
线程挂起时发生线程终止。线程已恢复，并且继续执行终止操作。
.
Language=Taiwanese
{執行緒已暫停}
在執行緒暫停時發生執行緒終止。已繼續執行該執行緒，並進行終止作業。
.

MessageId=0x2
Severity=Informational
Facility=System
SymbolicName=STATUS_WORKING_SET_LIMIT_RANGE
Language=English
{Working Set Range Error}
An attempt was made to set the working set minimum or maximum to values which are outside of the allowable range.
.
Language=Chinese
{工作集范围错误}
尝试将工作集的最小值或最大值设置为超出允许范围的值。
.
Language=Taiwanese
{工作集範圍錯誤}
嘗試將工作集的最小值或最大值設定為超出允許範圍的值。
.

MessageId=0x3
Severity=Informational
Facility=System
SymbolicName=STATUS_IMAGE_NOT_AT_BASE
Language=English
{Image Relocated}
An image file could not be mapped at the address specified in the image file. Local fixups must be performed on this image.
.
Language=Chinese
{映像已重定位}
无法在映像文件中指定的地址处映射映像文件。必须对此映像执行本地修复。
.
Language=Taiwanese
{映像已重新配置}
無法將映像檔對應至映像檔中指定的位址。必須對這個映像執行本機修正。
.

MessageId=0x4
Severity=Informational
Facility=System
SymbolicName=STATUS_RXACT_STATE_CREATED
Language=English
This informational level status indicates that a specified registry sub-tree transaction state did not yet exist and had to be created.
.
Language=Chinese
此信息级别状态指示指定的注册表子树事务状态尚不存在，必须创建。
.
Language=Taiwanese
此資訊層級狀態指出指定的登錄子樹交易狀態尚未存在，必須加以建立。
.

MessageId=0x5
Severity=Informational
Facility=System
SymbolicName=STATUS_SEGMENT_NOTIFICATION
Language=English
{Segment Load}
A virtual DOS machine (VDM) is loading, unloading, or moving an MS-DOS or Win16 program segment image.
An exception is raised so a debugger can load, unload or track symbols and breakpoints within these 16-bit segments.
.
Language=Chinese
{段加载}
虚拟 DOS 机 (VDM) 正在加载、卸载或移动 MS-DOS 或 Win16 程序段映像。
引发异常以便调试器可以在这些 16 位段中加载、卸载或跟踪符号和断点。
.
Language=Taiwanese
{區段載入}
虛擬 DOS 機器 (VDM) 正在載入、卸載或移動 MS-DOS 或 Win16 程式區段映像。
引發例外狀況，讓偵錯工具可以在這些 16 位元區段中載入、卸載或追蹤符號及中斷點。
.

MessageId=0x6
Severity=Informational
Facility=System
SymbolicName=STATUS_LOCAL_USER_SESSION_KEY
Language=English
{Local Session Key}
A user session key was requested for a local RPC connection. The session key returned is a constant value and not unique to this connection.
.
Language=Chinese
{本地会话密钥}
为本地 RPC 连接请求了用户会话密钥。返回的会话密钥是一个常量值，并非此连接所唯一。
.
Language=Taiwanese
{本機工作階段金鑰}
為本機 RPC 連線要求了使用者工作階段金鑰。傳回的工作階段金鑰為常數值，而非此連線所獨有。
.

MessageId=0x7
Severity=Informational
Facility=System
SymbolicName=STATUS_BAD_CURRENT_DIRECTORY
Language=English
{Invalid Current Directory}
The process cannot switch to the startup current directory %hs.
Select OK to set current directory to %hs, or select CANCEL to exit.
.
Language=Chinese
{无效的当前目录}
进程无法切换到启动当前目录 %hs。
选择“确定”将当前目录设为 %hs，或选择“取消”退出。
.
Language=Taiwanese
{無效的目前目錄}
處理程序無法切換到啟動目前目錄 %hs。
選擇 [確定] 將目前目錄設為 %hs，或選擇 [取消] 結束。
.

MessageId=0x8
Severity=Informational
Facility=System
SymbolicName=STATUS_SERIAL_MORE_WRITES
Language=English
{Serial IOCTL Complete}
A serial I/O operation was completed by another write to a serial port.
(The IOCTL_SERIAL_XOFF_COUNTER reached zero.)
.
Language=Chinese
{串行 IOCTL 完成}
对串行端口的另一次写入已完成串行 I/O 操作。
（IOCTL_SERIAL_XOFF_COUNTER 已达到零。）
.
Language=Taiwanese
{序列 IOCTL 完成}
對序列埠的另一次寫入已完成序列 I/O 操作。
（IOCTL_SERIAL_XOFF_COUNTER 已到達零。）
.

MessageId=0x9
Severity=Informational
Facility=System
SymbolicName=STATUS_REGISTRY_RECOVERED
Language=English
{Registry Recovery}
One of the files containing the system's Registry data had to be recovered by use of a log or alternate copy.
The recovery was successful.
.
Language=Chinese
{注册表恢复}
必须使用日志或备用副本恢复包含系统注册表数据的某个文件。
恢复已成功。
.
Language=Taiwanese
{登錄復原}
必須使用記錄檔或替代複本還原包含系統登錄資料的其中一個檔案。
復原已成功。
.

MessageId=0xa
Severity=Informational
Facility=System
SymbolicName=STATUS_FT_READ_RECOVERY_FROM_BACKUP
Language=English
{Redundant Read}
To satisfy a read request, the Windows NT fault-tolerant file system successfully read the requested data from a redundant copy.
This was done because the file system encountered a failure on a member of the fault-tolerant volume but was unable to reassign the failing area of the device.
.
Language=Chinese
{冗余读取}
为满足读取请求，Windows NT 容错文件系统成功从冗余副本读取了所请求的数据。
这是因为文件系统在容错卷的某个成员上遇到故障，但无法重新分配该设备的故障区域。
.
Language=Taiwanese
{備援讀取}
為了滿足讀取要求，Windows NT 容錯檔案系統已成功從備援複本讀取所要求的資料。
這是因為檔案系統在容錯磁碟區的某個成員上遇到失敗，但無法重新指派該裝置的失敗區域。
.

MessageId=0xb
Severity=Informational
Facility=System
SymbolicName=STATUS_FT_WRITE_RECOVERY
Language=English
{Redundant Write}
To satisfy a write request, the Windows NT fault-tolerant file system successfully wrote a redundant copy of the information.
This was done because the file system encountered a failure on a member of the fault-tolerant volume but was unable to reassign the failing area of the device.
.
Language=Chinese
{冗余写入}
为满足写入请求，Windows NT 容错文件系统已成功写入该信息的冗余副本。
这是因为文件系统在容错卷的某个成员上遇到故障，但无法重新分配该设备的故障区域。
.
Language=Taiwanese
{備援寫入}
為了滿足寫入要求，Windows NT 容錯檔案系統已成功寫入該資訊的備援複本。
這是因為檔案系統在容錯磁碟區的某個成員上遇到失敗，但無法重新指派該裝置的失敗區域。
.

MessageId=0xc
Severity=Informational
Facility=System
SymbolicName=STATUS_SERIAL_COUNTER_TIMEOUT
Language=English
{Serial IOCTL Timeout}
A serial I/O operation completed because the time-out period expired.
(The IOCTL_SERIAL_XOFF_COUNTER had not reached zero.)
.
Language=Chinese
{串行 IOCTL 超时}
由于超时时间已到，串行 I/O 操作已完成。
(IOCTL_SERIAL_XOFF_COUNTER 尚未减为零。)
.
Language=Taiwanese
{序列 IOCTL 逾時}
序列 I/O 操作已完成，因為逾時期間已過。
(IOCTL_SERIAL_XOFF_COUNTER 尚未達到零。)
.

MessageId=0xd
Severity=Informational
Facility=System
SymbolicName=STATUS_NULL_LM_PASSWORD
Language=English
{Password Too Complex}
The Windows password is too complex to be converted to a LAN Manager password. The LAN Manager password that returned is a NULL string.
.
Language=Chinese
{密码太复杂}
Windows 密码过于复杂，无法转换为 LAN Manager 密码。返回的 LAN Manager 密码为 NULL 字符串。
.
Language=Taiwanese
{密碼太複雜}
Windows 密碼太複雜，無法轉換為 LAN Manager 密碼。傳回的 LAN Manager 密碼為 NULL 字串。
.

MessageId=0xe
Severity=Informational
Facility=System
SymbolicName=STATUS_IMAGE_MACHINE_TYPE_MISMATCH
Language=English
{Machine Type Mismatch}
The image file %hs is valid, but is for a machine type other than the current machine.
.
Language=Chinese
{计算机类型不匹配}
映像文件 %hs 有效，但适用于当前计算机以外的其他计算机类型。
.
Language=Taiwanese
{電腦類型不符}
映像檔 %hs 有效，但適用於目前電腦以外的其他電腦類型。
.

MessageId=0xf
Severity=Informational
Facility=System
SymbolicName=STATUS_RECEIVE_PARTIAL
Language=English
{Partial Data Received}
The network transport returned partial data to its client. The remaining data will be sent later.
.
Language=Chinese
{接收到部分数据}
网络传输向其客户端返回了部分数据。其余数据将在稍后发送。
.
Language=Taiwanese
{接收到部分資料}
網路傳輸將部分資料傳回給其用戶端。其餘資料將於稍後傳送。
.

MessageId=0x10
Severity=Informational
Facility=System
SymbolicName=STATUS_RECEIVE_EXPEDITED
Language=English
{Expedited Data Received}
The network transport returned data to its client that was marked as expedited by the remote system.
.
Language=Chinese
{收到加急数据}
网络传输将远程系统标记为加急的数据返回给其客户端。
.
Language=Taiwanese
{已收到加速資料}
網路傳輸將遠端系統標記為加速的資料傳回給其用戶端。
.

MessageId=0x11
Severity=Informational
Facility=System
SymbolicName=STATUS_RECEIVE_PARTIAL_EXPEDITED
Language=English
{Partial Expedited Data Received}
The network transport returned partial data to its client and this data was marked as expedited by the remote system. The remaining data will be sent later.
.
Language=Chinese
{已接收部分加急数据}
网络传输向其客户端返回了部分数据，且远程系统已将此数据标记为加急数据。其余数据将在稍后发送。
.
Language=Taiwanese
{已接收部分加速資料}
網路傳輸將部分資料傳回給其用戶端，且遠端系統已將此資料標記為加速資料。其餘資料將於稍後傳送。
.

MessageId=0x12
Severity=Informational
Facility=System
SymbolicName=STATUS_EVENT_DONE
Language=English
{TDI Event Done}
The TDI indication has completed successfully.
.
Language=Chinese
{没有更多扩展属性 (EA)}
未找到该文件的其他扩展属性 (EA)。
.
Language=Taiwanese
{沒有其他延伸屬性 (EA)}
找不到該檔案的其他延伸屬性 (EA)。
.

MessageId=0x13
Severity=Informational
Facility=System
SymbolicName=STATUS_EVENT_PENDING
Language=English
{TDI Event Pending}
The TDI indication has entered the pending state.
.
Language=Chinese
{非法扩展属性 (EA)}
指定的扩展属性 (EA) 名称至少包含一个非法字符。
.
Language=Taiwanese
{不合法的延伸屬性 (EA)}
指定的延伸屬性 (EA) 名稱至少包含一個不合法的字元。
.

MessageId=0x14
Severity=Informational
Facility=System
SymbolicName=STATUS_CHECKING_FILE_SYSTEM
Language=English
Checking file system on %wZ
.
Language=Chinese
{不一致的扩展属性 (EA) 列表}
扩展属性 (EA) 列表不一致。
.
Language=Taiwanese
{不一致的延伸屬性 (EA) 清單}
延伸屬性 (EA) 清單不一致。
.

MessageId=0x15
Severity=Informational
Facility=System
SymbolicName=STATUS_FATAL_APP_EXIT
Language=English
{Fatal Application Exit}
%hs
.
Language=Chinese
{无效的扩展属性 (EA) 标志}
设置了无效的扩展属性 (EA) 标志。
.
Language=Taiwanese
{無效的延伸屬性 (EA) 旗標}
設定了無效的延伸屬性 (EA) 旗標。
.

MessageId=0x16
Severity=Informational
Facility=System
SymbolicName=STATUS_PREDEFINED_HANDLE
Language=English
The specified registry key is referenced by a predefined handle.
.
Language=Chinese
指定的注册表项由预定义句柄引用。
.
Language=Taiwanese
指定的登錄機碼是由預先定義的控制代碼所參考。
.

MessageId=0x17
Severity=Informational
Facility=System
SymbolicName=STATUS_WAS_UNLOCKED
Language=English
{Page Unlocked}
The page protection of a locked page was changed to 'No Access' and the page was unlocked from memory and from the process.
.
Language=Chinese
{页已解锁}
已锁定页的页保护更改为“无访问”，该页已从内存和进程中解锁。
.
Language=Taiwanese
{頁面已解除鎖定}
已鎖定頁面的頁面保護已變更為「無存取權」，而且已從記憶體與處理程序中解除鎖定該頁面。
.

MessageId=0x18
Severity=Informational
Facility=System
SymbolicName=STATUS_SERVICE_NOTIFICATION
Language=English
%hs
.
Language=Chinese
RPC 服务器太忙，无法完成此操作。
.
Language=Taiwanese
RPC 伺服器太忙碌，無法完成此作業。
.

MessageId=0x19
Severity=Informational
Facility=System
SymbolicName=STATUS_WAS_LOCKED
Language=English
{Page Locked}
One of the pages to lock was already locked.
.
Language=Chinese
{页已锁定}
要锁定的其中一页已被锁定。
.
Language=Taiwanese
{頁面已鎖定}
要鎖定的其中一個頁面已被鎖定。
.

MessageId=0x1a
Severity=Informational
Facility=System
SymbolicName=STATUS_LOG_HARD_ERROR
Language=English
Application popup: %1 : %2
.
Language=Chinese
应用程序弹出窗口：%1 : %2
.
Language=Taiwanese
應用程式快顯：%1 : %2
.

MessageId=0x1b
Severity=Informational
Facility=System
SymbolicName=STATUS_ALREADY_WIN32
Language=English
A Win32 process already exists.
.
Language=Chinese
已存在一个 Win32 进程。
.
Language=Taiwanese
已存在 Win32 處理程序。
.

MessageId=0x1c
Severity=Informational
Facility=System
SymbolicName=STATUS_WX86_UNSIMULATE
Language=English
Exception status code used by Win32 x86 emulation subsystem.
.
Language=Chinese
Win32 x86 仿真子系统使用的异常状态代码。
.
Language=Taiwanese
Win32 x86 模擬子系統所使用的例外狀況狀態碼。
.

MessageId=0x1d
Severity=Informational
Facility=System
SymbolicName=STATUS_WX86_CONTINUE
Language=English
Exception status code used by Win32 x86 emulation subsystem.
.
Language=Chinese
Win32 x86 仿真子系统使用的异常状态代码。
.
Language=Taiwanese
Win32 x86 模擬子系統所使用的例外狀況狀態碼。
.

MessageId=0x1e
Severity=Informational
Facility=System
SymbolicName=STATUS_WX86_SINGLE_STEP
Language=English
Exception status code used by Win32 x86 emulation subsystem.
.
Language=Chinese
Win32 x86 仿真子系统使用的异常状态代码。
.
Language=Taiwanese
Win32 x86 模擬子系統所使用的例外狀況狀態碼。
.

MessageId=0x1f
Severity=Informational
Facility=System
SymbolicName=STATUS_WX86_BREAKPOINT
Language=English
Exception status code used by Win32 x86 emulation subsystem.
.
Language=Chinese
Win32 x86 仿真子系统使用的异常状态代码。
.
Language=Taiwanese
Win32 x86 模擬子系統所使用的例外狀況狀態碼。
.

MessageId=0x20
Severity=Informational
Facility=System
SymbolicName=STATUS_WX86_EXCEPTION_CONTINUE
Language=English
Exception status code used by Win32 x86 emulation subsystem.
.
Language=Chinese
Win32 x86 仿真子系统使用的异常状态代码。
.
Language=Taiwanese
Win32 x86 模擬子系統所使用的例外狀況狀態碼。
.

MessageId=0x21
Severity=Informational
Facility=System
SymbolicName=STATUS_WX86_EXCEPTION_LASTCHANCE
Language=English
Exception status code used by Win32 x86 emulation subsystem.
.
Language=Chinese
Win32 x86 仿真子系统使用的异常状态代码。
.
Language=Taiwanese
Win32 x86 模擬子系統所使用的例外狀況狀態碼。
.

MessageId=0x22
Severity=Informational
Facility=System
SymbolicName=STATUS_WX86_EXCEPTION_CHAIN
Language=English
Exception status code used by Win32 x86 emulation subsystem.
.
Language=Chinese
Win32 x86 仿真子系统使用的异常状态代码。
.
Language=Taiwanese
Win32 x86 模擬子系統所使用的例外狀況狀態碼。
.

MessageId=0x23
Severity=Informational
Facility=System
SymbolicName=STATUS_IMAGE_MACHINE_TYPE_MISMATCH_EXE
Language=English
{Machine Type Mismatch}
The image file %hs is valid, but is for a machine type other than the current machine.
.
Language=Chinese
{计算机类型不匹配}
映像文件 %hs 有效，但适用于当前计算机以外的计算机类型。
.
Language=Taiwanese
{電腦類型不符}
映像檔案 %hs 有效，但適用於目前電腦以外的電腦類型。
.

MessageId=0x24
Severity=Informational
Facility=System
SymbolicName=STATUS_NO_YIELD_PERFORMED
Language=English
A yield execution was performed and no thread was available to run.
.
Language=Chinese
已执行让出操作，但没有可用于运行的线程。
.
Language=Taiwanese
已執行讓步作業，但沒有可供執行的執行緒。
.

MessageId=0x25
Severity=Informational
Facility=System
SymbolicName=STATUS_TIMER_RESUME_IGNORED
Language=English
The resumable flag to a timer API was ignored.
.
Language=Chinese
已忽略计时器 API 的可恢复标志。
.
Language=Taiwanese
已忽略計時器 API 的可繼續旗標。
.

MessageId=0x26
Severity=Informational
Facility=System
SymbolicName=STATUS_ARBITRATION_UNHANDLED
Language=English
The arbiter has deferred arbitration of these resources to its parent
.
Language=Chinese
仲裁程序已将这些资源的仲裁推迟给其父级
.
Language=Taiwanese
仲裁程式已將這些資源的仲裁延後交由其父系處理
.

MessageId=0x27
Severity=Informational
Facility=System
SymbolicName=STATUS_CARDBUS_NOT_SUPPORTED
Language=English
The device "%hs" has detected a CardBus card in its slot, but the firmware on this system is not configured to allow the CardBus controller to be run in CardBus mode.
The operating system will currently accept only 16-bit (R2) pc-cards on this controller.
.
Language=Chinese
设备“%hs”在其插槽中检测到 CardBus 卡，但此系统上的固件未配置为允许 CardBus 控制器在 CardBus 模式下运行。
操作系统当前在此控制器上仅接受 16 位（R2）PC 卡。
.
Language=Taiwanese
裝置「%hs」在其插槽中偵測到 CardBus 卡，但此系統上的韌體未設定為允許 CardBus 控制器在 CardBus 模式下執行。
作業系統目前在此控制器上僅接受 16 位元（R2）PC 卡。
.

MessageId=0x28
Severity=Informational
Facility=System
SymbolicName=STATUS_WX86_CREATEWX86TIB
Language=English
Exception status code used by Win32 x86 emulation subsystem.
.
Language=Chinese
Win32 x86 仿真子系统使用的异常状态代码。
.
Language=Taiwanese
Win32 x86 模擬子系統所使用的例外狀況狀態碼。
.

MessageId=0x29
Severity=Informational
Facility=System
SymbolicName=STATUS_MP_PROCESSOR_MISMATCH
Language=English
The CPUs in this multiprocessor system are not all the same revision level.  To use all processors the operating system restricts itself to the features of the least capable processor in the system.  Should problems occur with this system, contact
the CPU manufacturer to see if this mix of processors is supported.
.
Language=Chinese
此多处理器系统中的 CPU 修订级别并不全部相同。为了使用所有处理器，操作系统将自身限制为使用系统中功能最弱的处理器的特性。如果此系统出现问题，请联系
CPU 制造商以确认是否支持这种处理器混用方式。
.
Language=Taiwanese
此多處理器系統中的 CPU 修訂層級並非全部相同。為了使用所有處理器，作業系統會將自身限制在系統中功能最弱的處理器特性上。如果此系統發生問題，請連絡
CPU 製造商，確認是否支援此類處理器混用。
.

MessageId=0x294
Severity=Informational
Facility=System
SymbolicName=STATUS_WAKE_SYSTEM
Language=English
The system has awoken
.
Language=Chinese
系统已唤醒
.
Language=Taiwanese
系統已喚醒
.

MessageId=0x370
Severity=Informational
Facility=System
SymbolicName=STATUS_DS_SHUTTING_DOWN
Language=English
The Directory Service is shuting down.
.
Language=Chinese
目录服务正在关闭。
.
Language=Taiwanese
目錄服務正在關閉。
.

MessageId=0x1
Severity=Informational
Facility=Debugger
SymbolicName=DBG_REPLY_LATER
Language=English
Debugger will reply later.
.
Language=Chinese
调试器将在稍后答复。
.
Language=Taiwanese
偵錯工具將於稍後回覆。
.

MessageId=0x2
Severity=Informational
Facility=Debugger
SymbolicName=DBG_UNABLE_TO_PROVIDE_HANDLE
Language=English
Debugger can not provide handle.
.
Language=Chinese
调试器无法提供句柄。
.
Language=Taiwanese
偵錯工具無法提供控制代碼。
.

MessageId=0x3
Severity=Informational
Facility=Debugger
SymbolicName=DBG_TERMINATE_THREAD
Language=English
Debugger terminated thread.
.
Language=Chinese
调试器已终止线程。
.
Language=Taiwanese
偵錯工具已終止執行緒。
.

MessageId=0x4
Severity=Informational
Facility=Debugger
SymbolicName=DBG_TERMINATE_PROCESS
Language=English
Debugger terminated process.
.
Language=Chinese
调试器已终止进程。
.
Language=Taiwanese
偵錯工具已終止處理程序。
.

MessageId=0x5
Severity=Informational
Facility=Debugger
SymbolicName=DBG_CONTROL_C
Language=English
Debugger got control C.
.
Language=Chinese
调试器收到 Ctrl+C。
.
Language=Taiwanese
偵錯工具收到 Ctrl+C。
.

MessageId=0x6
Severity=Informational
Facility=Debugger
SymbolicName=DBG_PRINTEXCEPTION_C
Language=English
Debugger printed exception on control C.
.
Language=Chinese
调试器在 Control C 时打印了异常。
.
Language=Taiwanese
偵錯工具在 Control C 時列印了例外狀況。
.

MessageId=0x7
Severity=Informational
Facility=Debugger
SymbolicName=DBG_RIPEXCEPTION
Language=English
Debugger received RIP exception.
.
Language=Chinese
调试器收到 RIP 异常。
.
Language=Taiwanese
偵錯工具收到 RIP 例外狀況。
.

MessageId=0x8
Severity=Informational
Facility=Debugger
SymbolicName=DBG_CONTROL_BREAK
Language=English
Debugger received control break.
.
Language=Chinese
调试器接收到控制中断。
.
Language=Taiwanese
偵錯工具收到控制中斷。
.

MessageId=0x9
Severity=Informational
Facility=Debugger
SymbolicName=DBG_COMMAND_EXCEPTION
Language=English
Debugger command communication exception.
.
Language=Chinese
调试器命令通信异常。
.
Language=Taiwanese
偵錯工具命令通訊例外狀況。
.

MessageId=0x56
Severity=Informational
Facility=RpcRuntime
SymbolicName=RPC_NT_UUID_LOCAL_ONLY
Language=English
A UUID that is valid only on this computer has been allocated.
.
Language=Chinese
已分配仅在此计算机上有效的 UUID。
.
Language=Taiwanese
已配置僅在這部電腦上有效的 UUID。
.

MessageId=0x1
Severity=Warning
Facility=System
SymbolicName=STATUS_GUARD_PAGE_VIOLATION
Language=English
{EXCEPTION}
Guard Page Exception
A page of memory that marks the end of a data structure, such as a stack or an array, has been accessed.
.
Language=Chinese
{异常}
保护页异常
已访问标记数据结构（如堆栈或数组）结尾的内存页。
.
Language=Taiwanese
{例外狀況}
防護分頁例外狀況
已存取標記資料結構（例如堆疊或陣列）結尾的記憶體分頁。
.

MessageId=0x2
Severity=Warning
Facility=System
SymbolicName=STATUS_DATATYPE_MISALIGNMENT
Language=English
{EXCEPTION}
Alignment Fault
A datatype misalignment was detected in a load or store instruction.
.
Language=Chinese
{异常}
对齐错误
在加载或存储指令中检测到数据类型未对齐。
.
Language=Taiwanese
{例外狀況}
對齊錯誤
在載入或儲存指令中偵測到資料類型未對齊。
.

MessageId=0x3
Severity=Warning
Facility=System
SymbolicName=STATUS_BREAKPOINT
Language=English
{EXCEPTION}
Breakpoint
A breakpoint has been reached.
.
Language=Chinese
{异常}
断点
已到达断点。
.
Language=Taiwanese
{例外狀況}
中斷點
已到達中斷點。
.

MessageId=0x4
Severity=Warning
Facility=System
SymbolicName=STATUS_SINGLE_STEP
Language=English
{EXCEPTION}
Single Step
A single step or trace operation has just been completed.
.
Language=Chinese
{异常}
单步
刚刚完成单步或跟踪操作。
.
Language=Taiwanese
{例外狀況}
單步執行
剛完成單步執行或追蹤作業。
.

MessageId=0x5
Severity=Warning
Facility=System
SymbolicName=STATUS_BUFFER_OVERFLOW
Language=English
{Buffer Overflow}
The data was too large to fit into the specified buffer.
.
Language=Chinese
{缓冲区溢出}
数据太大，无法放入指定的缓冲区。
.
Language=Taiwanese
{緩衝區溢位}
資料太大，無法放入指定的緩衝區。
.

MessageId=0x6
Severity=Warning
Facility=System
SymbolicName=STATUS_NO_MORE_FILES
Language=English
{No More Files}
No more files were found which match the file specification.
.
Language=Chinese
{没有更多文件}
找不到与文件规范匹配的更多文件。
.
Language=Taiwanese
{沒有其他檔案}
找不到符合檔案規格的其他檔案。
.

MessageId=0x7
Severity=Warning
Facility=System
SymbolicName=STATUS_WAKE_SYSTEM_DEBUGGER
Language=English
{Kernel Debugger Awakened}
the system debugger was awakened by an interrupt.
.
Language=Chinese
{内核调试器已唤醒}
系统调试器被中断唤醒。
.
Language=Taiwanese
{核心偵錯工具已喚醒}
系統偵錯工具已由中斷喚醒。
.

MessageId=0xc
Severity=Warning
Facility=System
SymbolicName=STATUS_GUID_SUBSTITUTION_MADE
Language=English
{GUID Substitution}
During the translation of a global identifier (GUID) to a LiberNT security ID (SID), no administratively-defined GUID prefix was found.
A substitute prefix was used, which will not compromise system security.
However, this may provide a more restrictive access than intended.
.
Language=Chinese
{GUID 替换}
将全局标识符 (GUID) 转换为 LiberNT 安全 ID (SID) 时，未找到管理员定义的 GUID 前缀。
已使用替代前缀，这不会危及系统安全性。
但可能会提供比预期更严格的访问限制。
.
Language=Taiwanese
{GUID 替代}
將全域識別碼 (GUID) 轉譯為 LiberNT 安全性識別碼 (SID) 時，找不到系統管理員定義的 GUID 前置詞。
已使用替代前置詞，這不會危及系統安全性。
不過，這可能會提供比預期更嚴格的存取限制。
.

MessageId=0x10
Severity=Warning
Facility=System
SymbolicName=STATUS_DEVICE_OFF_LINE
Language=English
{Device Offline}
The printer has been taken offline.
.
Language=Chinese
{设备脱机}
打印机已脱机。
.
Language=Taiwanese
{裝置離線}
印表機已離線。
.

MessageId=0x11
Severity=Warning
Facility=System
SymbolicName=STATUS_DEVICE_BUSY
Language=English
{Device Busy}
The device is currently busy.
.
Language=Chinese
{设备正忙}
设备当前正忙。
.
Language=Taiwanese
{裝置忙碌中}
裝置目前忙碌中。
.

MessageId=0x12
Severity=Warning
Facility=System
SymbolicName=STATUS_NO_MORE_EAS
Language=English
{No More EAs}
No more extended attributes (EAs) were found for the file.
.
Language=Chinese
{没有更多扩展属性 (EA)}
未找到该文件的其他扩展属性 (EA)。
.
Language=Taiwanese
{沒有其他延伸屬性 (EA)}
找不到該檔案的其他延伸屬性 (EA)。
.

MessageId=0x13
Severity=Warning
Facility=System
SymbolicName=STATUS_INVALID_EA_NAME
Language=English
{Illegal EA}
The specified extended attribute (EA) name contains at least one illegal character.
.
Language=Chinese
{非法扩展属性 (EA)}
指定的扩展属性 (EA) 名称至少包含一个非法字符。
.
Language=Taiwanese
{不合法的延伸屬性 (EA)}
指定的延伸屬性 (EA) 名稱至少包含一個不合法的字元。
.

MessageId=0x14
Severity=Warning
Facility=System
SymbolicName=STATUS_EA_LIST_INCONSISTENT
Language=English
{Inconsistent EA List}
The extended attribute (EA) list is inconsistent.
.
Language=Chinese
{不一致的扩展属性 (EA) 列表}
扩展属性 (EA) 列表不一致。
.
Language=Taiwanese
{不一致的延伸屬性 (EA) 清單}
延伸屬性 (EA) 清單不一致。
.

MessageId=0x15
Severity=Warning
Facility=System
SymbolicName=STATUS_INVALID_EA_FLAG
Language=English
{Invalid EA Flag}
An invalid extended attribute (EA) flag was set.
.
Language=Chinese
{无效的扩展属性 (EA) 标志}
设置了无效的扩展属性 (EA) 标志。
.
Language=Taiwanese
{無效的延伸屬性 (EA) 旗標}
設定了無效的延伸屬性 (EA) 旗標。
.

MessageId=0x16
Severity=Warning
Facility=System
SymbolicName=STATUS_VERIFY_REQUIRED
Language=English
{Verifying Disk}
The media has changed and a verify operation is in progress so no reads or writes may be performed to the device, except those used in the verify operation.
.
Language=Chinese
{正在验证磁盘}
媒体已更改，正在执行验证操作，因此除了用于验证操作的读取或写入外，不能对该设备执行任何读取或写入操作。
.
Language=Taiwanese
{正在驗證磁碟}
媒體已變更，且正在進行驗證操作，因此除了用於驗證操作的讀取或寫入以外，無法對該裝置執行任何讀取或寫入。
.

MessageId=0x17
Severity=Warning
Facility=System
SymbolicName=STATUS_EXTRANEOUS_INFORMATION
Language=English
{Too Much Information}
The specified access control list (ACL) contained more information than was expected.
.
Language=Chinese
{信息过多}
指定的访问控制列表（ACL）包含的信息比预期的多。
.
Language=Taiwanese
{資訊過多}
指定的存取控制清單（ACL）包含的資訊比預期的多。
.

MessageId=0x18
Severity=Warning
Facility=System
SymbolicName=STATUS_RXACT_COMMIT_NECESSARY
Language=English
This warning level status indicates that the transaction state already exists for the registry sub-tree, but that a transaction commit was previously aborted.
The commit has NOT been completed, but has not been rolled back either (so it may still be committed if desired).
.
Language=Chinese
此警告级别状态表明注册表子树已存在事务状态，但之前中止了事务提交。
提交尚未完成，但也尚未回滚（因此如果需要，仍可提交）。
.
Language=Taiwanese
此警告層級狀態表示登錄子樹的交易狀態已存在，但先前曾中止交易認可。
認可尚未完成，但也尚未復原（因此若需要仍可進行認可）。
.

MessageId=0x1c
Severity=Warning
Facility=System
SymbolicName=STATUS_MEDIA_CHANGED
Language=English
{Media Changed}
The media may have changed.
.
Language=Chinese
{媒体已更改}
媒体可能已更改。
.
Language=Taiwanese
{媒體已變更}
媒體可能已變更。
.

MessageId=0x20
Severity=Warning
Facility=System
SymbolicName=STATUS_MEDIA_CHECK
Language=English
{Media Changed}
The media may have changed.
.
Language=Chinese
{媒体已更改}
媒体可能已更改。
.
Language=Taiwanese
{媒體已變更}
媒體可能已變更。
.

MessageId=0x21
Severity=Warning
Facility=System
SymbolicName=STATUS_SETMARK_DETECTED
Language=English
A tape access reached a setmark.
.
Language=Chinese
磁带访问已到达设置标记。
.
Language=Taiwanese
磁帶存取已到達設定標記。
.

MessageId=0x22
Severity=Warning
Facility=System
SymbolicName=STATUS_NO_DATA_DETECTED
Language=English
During a tape access, the end of the data written is reached.
.
Language=Chinese
在磁带访问期间，已到达写入数据的末尾。
.
Language=Taiwanese
在磁帶存取期間，已到達寫入資料的結尾。
.

MessageId=0x23
Severity=Warning
Facility=System
SymbolicName=STATUS_REDIRECTOR_HAS_OPEN_HANDLES
Language=English
The redirector is in use and cannot be unloaded.
.
Language=Chinese
重定向器正在使用中，无法卸载。
.
Language=Taiwanese
重新導向器正在使用中，無法卸載。
.

MessageId=0x24
Severity=Warning
Facility=System
SymbolicName=STATUS_SERVER_HAS_OPEN_HANDLES
Language=English
The server is in use and cannot be unloaded.
.
Language=Chinese
服务器正在使用中，无法卸载。
.
Language=Taiwanese
伺服器正在使用中，無法卸載。
.

MessageId=0x25
Severity=Warning
Facility=System
SymbolicName=STATUS_ALREADY_DISCONNECTED
Language=English
The specified connection has already been disconnected.
.
Language=Chinese
指定的连接已断开。
.
Language=Taiwanese
指定的連線已經中斷連線。
.

MessageId=0x26
Severity=Warning
Facility=System
SymbolicName=STATUS_LONGJUMP
Language=English
A long jump has been executed.
.
Language=Chinese
已执行长跳转。
.
Language=Taiwanese
已執行長跳躍。
.

MessageId=0x27
Severity=Warning
Facility=System
SymbolicName=STATUS_CLEANER_CARTRIDGE_INSTALLED
Language=English
A cleaner cartridge is present in the tape library.
.
Language=Chinese
磁带库中存在清洗磁带。
.
Language=Taiwanese
磁帶櫃中有清潔磁帶匣。
.

MessageId=0x28
Severity=Warning
Facility=System
SymbolicName=STATUS_PLUGPLAY_QUERY_VETOED
Language=English
The Plug and Play query operation was not successful.
.
Language=Chinese
即插即用查询操作未成功。
.
Language=Taiwanese
隨插即用查詢作業未成功。
.

MessageId=0x29
Severity=Warning
Facility=System
SymbolicName=STATUS_UNWIND_CONSOLIDATE
Language=English
A frame consolidation has been executed.
.
Language=Chinese
已执行帧合并。
.
Language=Taiwanese
已執行框架合併。
.

MessageId=0x288
Severity=Warning
Facility=System
SymbolicName=STATUS_DEVICE_REQUIRES_CLEANING
Language=English
The device has indicated that cleaning is necessary.
.
Language=Chinese
设备已指示需要清洗。
.
Language=Taiwanese
裝置已指示必須進行清潔。
.

MessageId=0x289
Severity=Warning
Facility=System
SymbolicName=STATUS_DEVICE_DOOR_OPEN
Language=English
The device has indicated that its door is open. Further operations require it closed and secured.
.
Language=Chinese
设备已指示其门已打开。进一步操作要求将其关闭并固定。
.
Language=Taiwanese
裝置已指示其門已開啟。後續作業要求必須將其關閉並鎖定。
.

MessageId=0x1
Severity=Warning
Facility=Debugger
SymbolicName=DBG_EXCEPTION_NOT_HANDLED
Language=English
Debugger did not handle the exception.
.
Language=Chinese
调试器未处理该异常。
.
Language=Taiwanese
偵錯工具未處理例外狀況。
.

MessageId=0x1
Severity=Warning
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_ALREADY_UP
Language=English
The cluster node is already up.
.
Language=Chinese
群集节点已启动。
.
Language=Taiwanese
叢集節點已啟動。
.

MessageId=0x2
Severity=Warning
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_ALREADY_DOWN
Language=English
The cluster node is already down.
.
Language=Chinese
群集节点已关闭。
.
Language=Taiwanese
叢集節點已經關閉。
.

MessageId=0x3
Severity=Warning
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NETWORK_ALREADY_ONLINE
Language=English
The cluster network is already online.
.
Language=Chinese
群集网络已联机。
.
Language=Taiwanese
叢集網路已經在線上。
.

MessageId=0x4
Severity=Warning
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NETWORK_ALREADY_OFFLINE
Language=English
The cluster network is already offline.
.
Language=Chinese
群集网络已处于脱机状态。
.
Language=Taiwanese
叢集網路已經離線。
.

MessageId=0x5
Severity=Warning
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_ALREADY_MEMBER
Language=English
The cluster node is already a member of the cluster.
.
Language=Chinese
群集节点已是该群集的成员。
.
Language=Taiwanese
叢集節點已經是該叢集的成員。
.

MessageId=0x1
Severity=Error
Facility=System
SymbolicName=STATUS_UNSUCCESSFUL
Language=English
{Operation Failed}
The requested operation was unsuccessful.
.
Language=Chinese
{操作失败}
请求的操作未成功。
.
Language=Taiwanese
{作業失敗}
要求的作業未成功。
.

MessageId=0x2
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_IMPLEMENTED
Language=English
{Not Implemented}
The requested operation is not implemented.
.
Language=Chinese
{未实现}
请求的操作未实现。
.
Language=Taiwanese
{尚未實作}
未實作所要求的操作。
.

MessageId=0x3
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_INFO_CLASS
Language=English
{Invalid Parameter}
The specified information class is not a valid information class for the specified object.
.
Language=Chinese
{无效参数}
对于指定的对象，指定的信息类不是有效的信息类。
.
Language=Taiwanese
{無效的參數}
指定的資訊類別不是指定物件的有效資訊類別。
.

MessageId=0x4
Severity=Error
Facility=System
SymbolicName=STATUS_INFO_LENGTH_MISMATCH
Language=English
The specified information record length does not match the length required for the specified information class.
.
Language=Chinese
指定的信息记录长度与指定信息类所需的长度不匹配。
.
Language=Taiwanese
指定的資訊記錄長度與指定資訊類別所需的長度不符。
.

MessageId=0x5
Severity=Error
Facility=System
SymbolicName=STATUS_ACCESS_VIOLATION
Language=English
The instruction at "0x%08lx" referenced memory at "0x%08lx". The memory could not be "%s".
.
Language=Chinese
位于 "0x%08lx" 的指令引用了 "0x%08lx" 处的内存。该内存不能为 "%s"。
.
Language=Taiwanese
位於 "0x%08lx" 的指令參考了 "0x%08lx" 處的記憶體。該記憶體不能為 "%s"。
.

MessageId=0x6
Severity=Error
Facility=System
SymbolicName=STATUS_IN_PAGE_ERROR
Language=English
The instruction at "0x%08lx" referenced memory at "0x%08lx". The required data was not placed into memory because of an I/O error status of "0x%08lx".
.
Language=Chinese
位于 "0x%08lx" 的指令引用了位于 "0x%08lx" 的内存。由于 I/O 错误状态为 "0x%08lx"，未能将所需数据放入内存中。
.
Language=Taiwanese
位於 "0x%08lx" 的指令參考了位於 "0x%08lx" 的記憶體。由於 I/O 錯誤狀態為 "0x%08lx"，無法將所需的資料放入記憶體。
.

MessageId=0x7
Severity=Error
Facility=System
SymbolicName=STATUS_PAGEFILE_QUOTA
Language=English
The pagefile quota for the process has been exhausted.
.
Language=Chinese
该进程的页面文件配额已耗尽。
.
Language=Taiwanese
該處理程序的分頁檔配額已用盡。
.

MessageId=0x8
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_HANDLE
Language=English
An invalid HANDLE was specified.
.
Language=Chinese
指定了无效的 HANDLE。
.
Language=Taiwanese
指定了無效的 HANDLE。
.

MessageId=0x9
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_INITIAL_STACK
Language=English
An invalid initial stack was specified in a call to NtCreateThread.
.
Language=Chinese
在调用 NtCreateThread 时指定了无效的初始堆栈。
.
Language=Taiwanese
在呼叫 NtCreateThread 時指定了無效的初始堆疊。
.

MessageId=0xc
Severity=Error
Facility=System
SymbolicName=STATUS_TIMER_NOT_CANCELED
Language=English
An attempt was made to cancel or set a timer that has an associated APC and the subject thread is not the thread that originally set the timer with an associated APC routine.
.
Language=Chinese
试图取消或设置有关联 APC 的计时器，但当前线程不是最初设置带有关联 APC 例程的计时器的线程。
.
Language=Taiwanese
嘗試取消或設定具有關聯 APC 的計時器，但主體執行緒不是原本使用關聯 APC 常式設定該計時器的執行緒。
.

MessageId=0x10
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_DEVICE_REQUEST
Language=English
The specified request is not a valid operation for the target device.
.
Language=Chinese
指定的请求不是目标设备的有效操作。
.
Language=Taiwanese
指定的要求不是目標裝置的有效作業。
.

MessageId=0x11
Severity=Error
Facility=System
SymbolicName=STATUS_END_OF_FILE
Language=English
The end-of-file marker has been reached. There is no valid data in the file beyond this marker.
.
Language=Chinese
已到达文件结尾标记。此标记之后的文件中没有有效数据。
.
Language=Taiwanese
已到達檔案結尾標記。此標記之後的檔案中沒有有效資料。
.

MessageId=0x12
Severity=Error
Facility=System
SymbolicName=STATUS_WRONG_VOLUME
Language=English
{Wrong Volume}
The wrong volume is in the drive.
Please insert volume %hs into drive %hs.
.
Language=Chinese
{没有更多扩展属性 (EA)}
未找到该文件的其他扩展属性 (EA)。
.
Language=Taiwanese
{沒有其他延伸屬性 (EA)}
找不到該檔案的其他延伸屬性 (EA)。
.

MessageId=0x13
Severity=Error
Facility=System
SymbolicName=STATUS_NO_MEDIA_IN_DEVICE
Language=English
{No Disk}
There is no disk in the drive.
Please insert a disk into drive %hs.
.
Language=Chinese
{非法扩展属性 (EA)}
指定的扩展属性 (EA) 名称至少包含一个非法字符。
.
Language=Taiwanese
{不合法的延伸屬性 (EA)}
指定的延伸屬性 (EA) 名稱至少包含一個不合法的字元。
.

MessageId=0x14
Severity=Error
Facility=System
SymbolicName=STATUS_UNRECOGNIZED_MEDIA
Language=English
{Unknown Disk Format}
The disk in drive %hs is not formatted properly.
Please check the disk, and reformat if necessary.
.
Language=Chinese
{不一致的扩展属性 (EA) 列表}
扩展属性 (EA) 列表不一致。
.
Language=Taiwanese
{不一致的延伸屬性 (EA) 清單}
延伸屬性 (EA) 清單不一致。
.

MessageId=0x15
Severity=Error
Facility=System
SymbolicName=STATUS_NONEXISTENT_SECTOR
Language=English
{Sector Not Found}
The specified sector does not exist.
.
Language=Chinese
{无效的扩展属性 (EA) 标志}
设置了无效的扩展属性 (EA) 标志。
.
Language=Taiwanese
{無效的延伸屬性 (EA) 旗標}
設定了無效的延伸屬性 (EA) 旗標。
.

MessageId=0x16
Severity=Error
Facility=System
SymbolicName=STATUS_MORE_PROCESSING_REQUIRED
Language=English
{Still Busy}
The specified I/O request packet (IRP) cannot be disposed of because the I/O operation is not complete.
.
Language=Chinese
{仍然忙}
由于 I/O 操作尚未完成，无法处置指定的 I/O 请求数据包 (IRP)。
.
Language=Taiwanese
{仍然忙碌}
因為 I/O 操作尚未完成，所以無法處置指定的 I/O 要求封包 (IRP)。
.

MessageId=0x17
Severity=Error
Facility=System
SymbolicName=STATUS_NO_MEMORY
Language=English
{Not Enough Quota}
Not enough virtual memory or paging file quota is available to complete the specified operation.
.
Language=Chinese
{配额不足}
没有足够的虚拟内存或分页文件配额来完成指定的操作。
.
Language=Taiwanese
{配額不足}
沒有足夠的虛擬記憶體或分頁檔配額可用來完成指定的作業。
.

MessageId=0x18
Severity=Error
Facility=System
SymbolicName=STATUS_CONFLICTING_ADDRESSES
Language=English
{Conflicting Address Range}
The specified address range conflicts with the address space.
.
Language=Chinese
{地址范围冲突}
指定的地址范围与地址空间冲突。
.
Language=Taiwanese
{位址範圍衝突}
指定的位址範圍與位址空間發生衝突。
.

MessageId=0x19
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_MAPPED_VIEW
Language=English
Address range to unmap is not a mapped view.
.
Language=Chinese
要取消映射的地址范围不是已映射的视图。
.
Language=Taiwanese
要取消對應的位址範圍不是已對應的檢視。
.

MessageId=0x1c
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_SYSTEM_SERVICE
Language=English
An invalid system service was specified in a system service call.
.
Language=Chinese
在系统服务调用中指定了无效的系统服务。
.
Language=Taiwanese
在系統服務呼叫中指定了無效的系統服務。
.

MessageId=0x20
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_FILE_FOR_SECTION
Language=English
{Bad File}
The attributes of the specified mapping file for a section of memory cannot be read.
.
Language=Chinese
{错误文件}
无法读取指定内存节的映射文件属性。
.
Language=Taiwanese
{損毀的檔案}
無法讀取指定記憶體區段之對應檔案的屬性。
.

MessageId=0x21
Severity=Error
Facility=System
SymbolicName=STATUS_ALREADY_COMMITTED
Language=English
{Already Committed}
The specified address range is already committed.
.
Language=Chinese
{已提交}
指定的地址范围已提交。
.
Language=Taiwanese
{已認可}
指定的位址範圍已認可。
.

MessageId=0x22
Severity=Error
Facility=System
SymbolicName=STATUS_ACCESS_DENIED
Language=English
{Access Denied}
A process has requested access to an object, but has not been granted those access rights.
.
Language=Chinese
{拒绝访问}
进程已请求访问对象，但尚未被授予这些访问权限。
.
Language=Taiwanese
{存取被拒}
處理程序要求存取物件，但未被授與這些存取權限。
.

MessageId=0x23
Severity=Error
Facility=System
SymbolicName=STATUS_BUFFER_TOO_SMALL
Language=English
{Buffer Too Small}
The buffer is too small to contain the entry. No information has been written to the buffer.
.
Language=Chinese
{缓冲区太小}
缓冲区太小，无法容纳该条目。未向缓冲区写入任何信息。
.
Language=Taiwanese
{緩衝區太小}
緩衝區太小，無法容納項目。未將任何資訊寫入緩衝區。
.

MessageId=0x24
Severity=Error
Facility=System
SymbolicName=STATUS_OBJECT_TYPE_MISMATCH
Language=English
{Wrong Type}
There is a mismatch between the type of object required by the requested operation and the type of object that is specified in the request.
.
Language=Chinese
{类型错误}
请求的操作所需的对象类型与请求中指定的对象类型不匹配。
.
Language=Taiwanese
{類型錯誤}
要求之作業所需的物件類型與要求中指定的物件類型不符。
.

MessageId=0x25
Severity=Error
Facility=System
SymbolicName=STATUS_NONCONTINUABLE_EXCEPTION
Language=English
{EXCEPTION}
Cannot Continue
LiberNT cannot continue from this exception.
.
Language=Chinese
{异常}
无法继续
LiberNT 无法从此异常中继续运行。
.
Language=Taiwanese
{例外狀況}
無法繼續
LiberNT 無法從此例外狀況繼續執行。
.

MessageId=0x26
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_DISPOSITION
Language=English
An invalid exception disposition was returned by an exception handler.
.
Language=Chinese
异常处理程序返回了无效的异常处置。
.
Language=Taiwanese
例外狀況處理常式傳回了無效的例外狀況處置。
.

MessageId=0x27
Severity=Error
Facility=System
SymbolicName=STATUS_UNWIND
Language=English
Unwind exception code.
.
Language=Chinese
展开异常代码。
.
Language=Taiwanese
展開例外狀況代碼。
.

MessageId=0x28
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_STACK
Language=English
An invalid or unaligned stack was encountered during an unwind operation.
.
Language=Chinese
在展开操作期间遇到无效或未对齐的堆栈。
.
Language=Taiwanese
在展開作業期間遇到無效或未對齊的堆疊。
.

MessageId=0x29
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_UNWIND_TARGET
Language=English
An invalid unwind target was encountered during an unwind operation.
.
Language=Chinese
在展开操作期间遇到无效的展开目标。
.
Language=Taiwanese
在展開作業期間遇到無效的展開目標。
.

MessageId=0x2c
Severity=Error
Facility=System
SymbolicName=STATUS_UNABLE_TO_DECOMMIT_VM
Language=English
An attempt was made to decommit uncommitted virtual memory.
.
Language=Chinese
试图取消提交未提交的虚拟内存。
.
Language=Taiwanese
嘗試取消認可未認可的虛擬記憶體。
.

MessageId=0x30
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_PARAMETER_MIX
Language=English
An invalid combination of parameters was specified.
.
Language=Chinese
指定了无效的参数组合。
.
Language=Taiwanese
指定的參數組合無效。
.

MessageId=0x31
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_QUOTA_LOWER
Language=English
An attempt was made to lower a quota limit below the current usage.
.
Language=Chinese
试图将配额限制降低到当前使用量以下。
.
Language=Taiwanese
嘗試將配額限制降低到目前使用量以下。
.

MessageId=0x32
Severity=Error
Facility=System
SymbolicName=STATUS_DISK_CORRUPT_ERROR
Language=English
{Corrupt Disk}
The file system structure on the disk is corrupt and unusable.
Please run the Chkdsk utility on the volume %hs.
.
Language=Chinese
{磁盘已损坏}
磁盘上的文件系统结构已损坏且无法使用。
请在卷 %hs 上运行 Chkdsk 工具。
.
Language=Taiwanese
{磁碟損毀}
磁碟上的檔案系統結構已損毀且無法使用。
請在磁碟區 %hs 上執行 Chkdsk 公用程式。
.

MessageId=0x33
Severity=Error
Facility=System
SymbolicName=STATUS_OBJECT_NAME_INVALID
Language=English
Object Name invalid.
.
Language=Chinese
对象名无效。
.
Language=Taiwanese
物件名稱無效。
.

MessageId=0x34
Severity=Error
Facility=System
SymbolicName=STATUS_OBJECT_NAME_NOT_FOUND
Language=English
Object Name not found.
.
Language=Chinese
找不到对象名。
.
Language=Taiwanese
找不到物件名稱。
.

MessageId=0x35
Severity=Error
Facility=System
SymbolicName=STATUS_OBJECT_NAME_COLLISION
Language=English
Object Name already exists.
.
Language=Chinese
对象名已存在。
.
Language=Taiwanese
物件名稱已經存在。
.

MessageId=0x37
Severity=Error
Facility=System
SymbolicName=STATUS_PORT_DISCONNECTED
Language=English
Attempt to send a message to a disconnected communication port.
.
Language=Chinese
试图向已断开连接的通信端口发送消息。
.
Language=Taiwanese
嘗試傳送訊息至已中斷連線的通訊連接埠。
.

MessageId=0x38
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_ALREADY_ATTACHED
Language=English
An attempt was made to attach to a device that was already attached to another device.
.
Language=Chinese
试图附加到已附加到另一设备的设备。
.
Language=Taiwanese
嘗試附加至已經附加到其他裝置的裝置。
.

MessageId=0x39
Severity=Error
Facility=System
SymbolicName=STATUS_OBJECT_PATH_INVALID
Language=English
Object Path Component was not a directory object.
.
Language=Chinese
对象路径组件不是目录对象。
.
Language=Taiwanese
物件路徑元件不是目錄物件。
.

MessageId=0x3c
Severity=Error
Facility=System
SymbolicName=STATUS_DATA_OVERRUN
Language=English
{Data Overrun}
A data overrun error occurred.
.
Language=Chinese
{数据溢出}
发生数据溢出错误。
.
Language=Taiwanese
{資料溢位}
發生資料溢位錯誤。
.

MessageId=0x40
Severity=Error
Facility=System
SymbolicName=STATUS_SECTION_TOO_BIG
Language=English
{Section Too Large}
The specified section is too big to map the file.
.
Language=Chinese
{节太大}
指定的节太大，无法映射文件。
.
Language=Taiwanese
{區段太大}
指定的區段太大，無法對應檔案。
.

MessageId=0x41
Severity=Error
Facility=System
SymbolicName=STATUS_PORT_CONNECTION_REFUSED
Language=English
The NtConnectPort request is refused.
.
Language=Chinese
NtConnectPort 请求被拒绝。
.
Language=Taiwanese
NtConnectPort 要求遭到拒絕。
.

MessageId=0x42
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_PORT_HANDLE
Language=English
The type of port handle is invalid for the operation requested.
.
Language=Chinese
对于请求的操作，端口句柄类型无效。
.
Language=Taiwanese
對於要求的作業，連接埠控制代碼類型無效。
.

MessageId=0x43
Severity=Error
Facility=System
SymbolicName=STATUS_SHARING_VIOLATION
Language=English
A file cannot be opened because the share access flags are incompatible.
.
Language=Chinese
无法打开文件，因为共享访问标志不兼容。
.
Language=Taiwanese
無法開啟檔案，因為共用存取旗標不相容。
.

MessageId=0x44
Severity=Error
Facility=System
SymbolicName=STATUS_QUOTA_EXCEEDED
Language=English
Insufficient quota exists to complete the operation
.
Language=Chinese
没有足够的配额来完成此操作
.
Language=Taiwanese
沒有足夠的配額來完成此作業
.

MessageId=0x45
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_PAGE_PROTECTION
Language=English
The specified page protection was not valid.
.
Language=Chinese
指定的页面保护无效。
.
Language=Taiwanese
指定的頁面保護無效。
.

MessageId=0x46
Severity=Error
Facility=System
SymbolicName=STATUS_MUTANT_NOT_OWNED
Language=English
An attempt to release a mutant object was made by a thread that was not the owner of the mutant object.
.
Language=Chinese
非突变对象所有者的线程试图释放突变对象。
.
Language=Taiwanese
非突變物件擁有者的執行緒嘗試釋放突變物件。
.

MessageId=0x47
Severity=Error
Facility=System
SymbolicName=STATUS_SEMAPHORE_LIMIT_EXCEEDED
Language=English
An attempt was made to release a semaphore such that its maximum count would have been exceeded.
.
Language=Chinese
试图释放信号量，这将使其超过最大计数。
.
Language=Taiwanese
嘗試釋放號誌，但這樣做會超過其最大計數。
.

MessageId=0x48
Severity=Error
Facility=System
SymbolicName=STATUS_PORT_ALREADY_SET
Language=English
An attempt to set a processes DebugPort or ExceptionPort was made, but a port already exists in the process or
an attempt to set a file's CompletionPort made, but a port was already set in the file.
.
Language=Chinese
试图设置进程的 DebugPort 或 ExceptionPort，但该进程中已存在端口，或者
试图设置文件的 CompletionPort，但该文件中已设置端口。
.
Language=Taiwanese
嘗試設定處理程序的 DebugPort 或 ExceptionPort，但該處理程序中已存在連接埠，或者
嘗試設定檔案的 CompletionPort，但該檔案中已設定連接埠。
.

MessageId=0x49
Severity=Error
Facility=System
SymbolicName=STATUS_SECTION_NOT_IMAGE
Language=English
An attempt was made to query image information on a section which does not map an image.
.
Language=Chinese
试图在不映射映像的节上查询映像信息。
.
Language=Taiwanese
嘗試在未對應映像的區段上查詢映像資訊。
.

MessageId=0x4c
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_WORKING_SET_LIMIT
Language=English
An attempt was made to set the working set limit to an invalid value (minimum greater than maximum, etc).
.
Language=Chinese
试图将工作集限制设置为无效值（最小值大于最大值等）。
.
Language=Taiwanese
嘗試將工作集限制設為無效值（最小值大於最大值等）。
.

MessageId=0x50
Severity=Error
Facility=System
SymbolicName=STATUS_EA_TOO_LARGE
Language=English
An EA operation failed because EA set is too large.
.
Language=Chinese
扩展属性 (EA) 操作失败，因为扩展属性集过大。
.
Language=Taiwanese
延伸屬性 (EA) 作業失敗，因為延伸屬性集過大。
.

MessageId=0x51
Severity=Error
Facility=System
SymbolicName=STATUS_NONEXISTENT_EA_ENTRY
Language=English
An EA operation failed because the name or EA index is invalid.
.
Language=Chinese
扩展属性 (EA) 操作失败，因为名称或扩展属性索引无效。
.
Language=Taiwanese
延伸屬性 (EA) 作業失敗，因為名稱或延伸屬性索引無效。
.

MessageId=0x52
Severity=Error
Facility=System
SymbolicName=STATUS_NO_EAS_ON_FILE
Language=English
The file for which EAs were requested has no EAs.
.
Language=Chinese
未找到文件所请求的扩展属性 (EA)。
.
Language=Taiwanese
找不到檔案所要求的延伸屬性 (EA)。
.

MessageId=0x53
Severity=Error
Facility=System
SymbolicName=STATUS_EA_CORRUPT_ERROR
Language=English
The EA is corrupt and non-readable.
.
Language=Chinese
扩展属性 (EA) 已损坏且不可读。
.
Language=Taiwanese
延伸屬性 (EA) 已損毀且無法讀取。
.

MessageId=0x54
Severity=Error
Facility=System
SymbolicName=STATUS_FILE_LOCK_CONFLICT
Language=English
A requested read/write cannot be granted due to a conflicting file lock.
.
Language=Chinese
由于文件锁冲突，无法授予请求的读/写。
.
Language=Taiwanese
由於檔案鎖定衝突，無法授與要求的讀取/寫入。
.

MessageId=0x55
Severity=Error
Facility=System
SymbolicName=STATUS_LOCK_NOT_GRANTED
Language=English
A requested file lock cannot be granted due to other existing locks.
.
Language=Chinese
由于存在其他锁，无法授予请求的文件锁。
.
Language=Taiwanese
由於存在其他鎖定，無法授與要求的檔案鎖定。
.

MessageId=0x56
Severity=Error
Facility=System
SymbolicName=STATUS_DELETE_PENDING
Language=English
A non close operation has been requested of a file object with a delete pending.
.
Language=Chinese
已请求对挂起删除的文件对象执行非关闭操作。
.
Language=Taiwanese
已要求對擱置刪除的檔案物件執行非關閉作業。
.

MessageId=0x57
Severity=Error
Facility=System
SymbolicName=STATUS_CTL_FILE_NOT_SUPPORTED
Language=English
An attempt was made to set the control attribute on a file. This attribute is not supported in the target file system.
.
Language=Chinese
试图在文件上设置控制属性。目标文件系统不支持此属性。
.
Language=Taiwanese
嘗試在檔案上設定控制屬性。目標檔案系統不支援此屬性。
.

MessageId=0x58
Severity=Error
Facility=System
SymbolicName=STATUS_UNKNOWN_REVISION
Language=English
Indicates a revision number encountered or specified is not one known by the service. It may be a more recent revision than the service is aware of.
.
Language=Chinese
指示遇到或指定的修订号是服务不知道的修订号。它可能是比服务已知的更新的修订版。
.
Language=Taiwanese
指出遇到或指定的修訂編號並非服務已知的編號。它可能是比服務所知更新的修訂版。
.

MessageId=0x59
Severity=Error
Facility=System
SymbolicName=STATUS_REVISION_MISMATCH
Language=English
Indicates two revision levels are incompatible.
.
Language=Chinese
指示两个修订级别不兼容。
.
Language=Taiwanese
指出兩個修訂層級不相容。
.

MessageId=0x5a
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_OWNER
Language=English
The specified owner is not valid for this object.
.
Language=Chinese
指定的所有者对此对象无效。
.
Language=Taiwanese
指定的擁有者對這個物件無效。
.

MessageId=0x5b
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_PRIMARY_GROUP
Language=English
The specified primary group is not valid for this object.
.
Language=Chinese
指定的主组对此对象无效。
.
Language=Taiwanese
指定的主要群組對這個物件無效。
.

MessageId=0x5c
Severity=Error
Facility=System
SymbolicName=STATUS_NO_IMPERSONATION_TOKEN
Language=English
An attempt has been made to operate on an impersonation token by a thread that is not currently impersonating a client.
.
Language=Chinese
当前未模拟客户端的线程试图对模拟令牌执行操作。
.
Language=Taiwanese
目前未模擬用戶端的執行緒嘗試對模擬權杖執行作業。
.

MessageId=0x5d
Severity=Error
Facility=System
SymbolicName=STATUS_CANT_DISABLE_MANDATORY
Language=English
The specified group cannot be disabled because it is marked as mandatory.
.
Language=Chinese
无法禁用指定的组，因为它被标记为强制。
.
Language=Taiwanese
無法停用指定的群組，因為它被標記為強制性。
.

MessageId=0x5e
Severity=Error
Facility=System
SymbolicName=STATUS_NO_LOGON_SERVERS
Language=English
The logon failed because no valid logon servers were found.
.
Language=Chinese
由于找不到有效的登录服务器，登录失败。
.
Language=Taiwanese
登入失敗，因為找不到有效的登入伺服器。
.

MessageId=0x5f
Severity=Error
Facility=System
SymbolicName=STATUS_NO_SUCH_LOGON_SESSION
Language=English
The specified logon session does not exist.
.
Language=Chinese
指定的登录会话不存在。
.
Language=Taiwanese
指定的登入工作階段不存在。
.

MessageId=0x60
Severity=Error
Facility=System
SymbolicName=STATUS_NO_SUCH_PRIVILEGE
Language=English
A specified privilege does not exist.
.
Language=Chinese
指定的特权不存在。
.
Language=Taiwanese
指定的特殊權限不存在。
.

MessageId=0x61
Severity=Error
Facility=System
SymbolicName=STATUS_PRIVILEGE_NOT_HELD
Language=English
A required privilege is not held by the client.
.
Language=Chinese
客户端没有所需的特权。
.
Language=Taiwanese
用戶端未持有必要的特殊權限。
.

MessageId=0x62
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_ACCOUNT_NAME
Language=English
The name provided is not a properly formed account name.
.
Language=Chinese
提供的名称不是格式正确的帐户名称。
.
Language=Taiwanese
提供的名稱不是格式正確的帳戶名稱。
.

MessageId=0x63
Severity=Error
Facility=System
SymbolicName=STATUS_USER_EXISTS
Language=English
The specified user already exists.
.
Language=Chinese
指定的用户已存在。
.
Language=Taiwanese
指定的使用者已存在。
.

MessageId=0x64
Severity=Error
Facility=System
SymbolicName=STATUS_NO_SUCH_USER
Language=English
The specified user does not exist.
.
Language=Chinese
指定的用户不存在。
.
Language=Taiwanese
指定的使用者不存在。
.

MessageId=0x65
Severity=Error
Facility=System
SymbolicName=STATUS_GROUP_EXISTS
Language=English
The specified group already exists.
.
Language=Chinese
指定的组已存在。
.
Language=Taiwanese
指定的群組已存在。
.

MessageId=0x66
Severity=Error
Facility=System
SymbolicName=STATUS_NO_SUCH_GROUP
Language=English
The specified group does not exist.
.
Language=Chinese
指定的组不存在。
.
Language=Taiwanese
指定的群組不存在。
.

MessageId=0x67
Severity=Error
Facility=System
SymbolicName=STATUS_MEMBER_IN_GROUP
Language=English
The specified user account is already in the specified group account.
Also used to indicate a group cannot be deleted because it contains a member.
.
Language=Chinese
指定的用户帐户已在指定的组帐户中。
也用于指示组因包含成员而无法删除。
.
Language=Taiwanese
指定的使用者帳戶已經在指定的群組帳戶中。
也用於指出因為群組包含成員而無法刪除。
.

MessageId=0x68
Severity=Error
Facility=System
SymbolicName=STATUS_MEMBER_NOT_IN_GROUP
Language=English
The specified user account is not a member of the specified group account.
.
Language=Chinese
指定的用户帐户不是指定组帐户的成员。
.
Language=Taiwanese
指定的使用者帳戶不是指定群組帳戶的成員。
.

MessageId=0x69
Severity=Error
Facility=System
SymbolicName=STATUS_LAST_ADMIN
Language=English
Indicates the requested operation would disable or delete the last remaining administration account.
This is not allowed to prevent creating a situation in which the system cannot be administrated.
.
Language=Chinese
指示请求的操作将禁用或删除最后一个剩余的管理帐户。
不允许执行此操作，以防止出现无法管理系统的问题。
.
Language=Taiwanese
指出要求的操作將會停用或刪除最後一個剩餘的系統管理帳戶。
不允許這樣做，以避免造成無法管理系統的狀況。
.

MessageId=0x6a
Severity=Error
Facility=System
SymbolicName=STATUS_WRONG_PASSWORD
Language=English
The specified current password is not correct.
.
Language=Chinese
指定的当前密码不正确。
.
Language=Taiwanese
指定的目前密碼不正確。
.

MessageId=0x6b
Severity=Error
Facility=System
SymbolicName=STATUS_ILL_FORMED_PASSWORD
Language=English
The new password contains invalid characters.
.
Language=Chinese
新密码包含无效字符。
.
Language=Taiwanese
新密碼包含無效字元。
.

MessageId=0x6c
Severity=Error
Facility=System
SymbolicName=STATUS_PASSWORD_RESTRICTION
Language=English
When trying to update a password, this status indicates that some password update rule has been violated. For example, the password may not meet length criteria.
.
Language=Chinese
在尝试更新密码时，此状态指示违反了某些密码更新规则。例如，密码可能不符合长度要求。
.
Language=Taiwanese
在嘗試更新密碼時，此狀態指出違反了某些密碼更新規則。例如，密碼可能不符合長度條件。
.

MessageId=0x6d
Severity=Error
Facility=System
SymbolicName=STATUS_LOGON_FAILURE
Language=English
Logon failed because the specified user name or password is incorrect.
.
Language=Chinese
登录失败，因为指定的用户名或密码不正确。
.
Language=Taiwanese
登入失敗，因為指定的使用者名稱或密碼不正確。
.

MessageId=0x6e
Severity=Error
Facility=System
SymbolicName=STATUS_ACCOUNT_RESTRICTION
Language=English
The specified information is valid but an account restriction prevented logon.
.
Language=Chinese
指定的信息有效，但帐户限制阻止了登录。
.
Language=Taiwanese
指定的資訊有效，但帳戶限制阻止了登入。
.

MessageId=0x6f
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_LOGON_HOURS
Language=English
The attempted logon is not allowed at this time.
.
Language=Chinese
此时不允许尝试登录。
.
Language=Taiwanese
此時不允許嘗試登入。
.

MessageId=0x70
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_WORKSTATION
Language=English
The user account is restricted such that it may not be used to log on from the source workstation.
.
Language=Chinese
用户帐户受到限制，无法从源工作站登录。
.
Language=Taiwanese
使用者帳戶受到限制，無法從來源工作站登入。
.

MessageId=0x71
Severity=Error
Facility=System
SymbolicName=STATUS_PASSWORD_EXPIRED
Language=English
The user account's password has expired.
.
Language=Chinese
用户帐户的密码已过期。
.
Language=Taiwanese
使用者帳戶的密碼已過期。
.

MessageId=0x72
Severity=Error
Facility=System
SymbolicName=STATUS_ACCOUNT_DISABLED
Language=English
The referenced account is currently disabled and may not be logged on to.
.
Language=Chinese
引用的帐户当前已禁用，无法登录。
.
Language=Taiwanese
所參考的帳戶目前已停用，無法登入。
.

MessageId=0x73
Severity=Error
Facility=System
SymbolicName=STATUS_NONE_MAPPED
Language=English
None of the information to be translated has been translated.
.
Language=Chinese
没有转换任何要转换的信息。
.
Language=Taiwanese
未轉譯任何要轉譯的資訊。
.

MessageId=0x74
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_MANY_LUIDS_REQUESTED
Language=English
The number of LUIDs requested may not be allocated with a single allocation.
.
Language=Chinese
无法通过单次分配来分配所请求数量的 LUID。
.
Language=Taiwanese
無法以單次配置來配置所要求數量的 LUID。
.

MessageId=0x75
Severity=Error
Facility=System
SymbolicName=STATUS_LUIDS_EXHAUSTED
Language=English
Indicates there are no more LUIDs to allocate.
.
Language=Chinese
表示没有更多可分配的 LUID。
.
Language=Taiwanese
表示已無更多可配置的 LUID。
.

MessageId=0x76
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_SUB_AUTHORITY
Language=English
Indicates the sub-authority value is invalid for the particular use.
.
Language=Chinese
表示子颁发机构值对于特定用途无效。
.
Language=Taiwanese
表示子授權單位值對特定用途無效。
.

MessageId=0x77
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_ACL
Language=English
Indicates the ACL structure is not valid.
.
Language=Chinese
表示 ACL 结构无效。
.
Language=Taiwanese
表示 ACL 結構無效。
.

MessageId=0x78
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_SID
Language=English
Indicates the SID structure is not valid.
.
Language=Chinese
表示 SID 结构无效。
.
Language=Taiwanese
表示 SID 結構無效。
.

MessageId=0x79
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_SECURITY_DESCR
Language=English
Indicates the SECURITY_DESCRIPTOR structure is not valid.
.
Language=Chinese
表示 SECURITY_DESCRIPTOR 结构无效。
.
Language=Taiwanese
表示 SECURITY_DESCRIPTOR 結構無效。
.

MessageId=0x7a
Severity=Error
Facility=System
SymbolicName=STATUS_PROCEDURE_NOT_FOUND
Language=English
Indicates the specified procedure address cannot be found in the DLL.
.
Language=Chinese
表示在 DLL 中找不到指定的过程地址。
.
Language=Taiwanese
表示在 DLL 中找不到指定的程序位址。
.

MessageId=0x7b
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_IMAGE_FORMAT
Language=English
{Bad Image}
%hs is either not designed for LiberNT or it contains an error.
Try reinstalling the application using the original installation media or contact the software vendor for support.
.
Language=Chinese
{损坏的映像}
%hs 不是为 LiberNT 设计的，或者它包含错误。
请尝试使用原始安装介质重新安装应用程序，或联系软件供应商获取支持。
.
Language=Taiwanese
{損毀的映像}
%hs 並非專為 LiberNT 設計，或者它包含錯誤。
請嘗試使用原始安裝媒體重新安裝應用程式，或連絡軟體廠商以取得支援。
.

MessageId=0x7c
Severity=Error
Facility=System
SymbolicName=STATUS_NO_TOKEN
Language=English
An attempt was made to reference a token that doesn't exist.
This is typically done by referencing the token associated with a thread when the thread is not impersonating a client.
.
Language=Chinese
试图引用不存在的令牌。
这通常发生在线程未模拟客户端时引用与该线程关联的令牌。
.
Language=Taiwanese
嘗試參考不存在的權杖。
這通常發生在執行緒未模擬用戶端時，參考與該執行緒相關聯的權杖。
.

MessageId=0x7d
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_INHERITANCE_ACL
Language=English
The inherited access control list could not be created.
.
Language=Chinese
无法创建继承的访问控制列表。
.
Language=Taiwanese
無法建立繼承的存取控制清單。
.

MessageId=0x7e
Severity=Error
Facility=System
SymbolicName=STATUS_RANGE_NOT_LOCKED
Language=English
Attempt to unlock a file range that is not locked.
.
Language=Chinese
试图解锁未锁定的文件范围。
.
Language=Taiwanese
嘗試解除鎖定未鎖定的檔案範圍。
.

MessageId=0x7f
Severity=Error
Facility=System
SymbolicName=STATUS_DISK_FULL
Language=English
The disk is full. Delete files and free up disk space to continue the operation.
.
Language=Chinese
磁盘已满。请删除文件并释放磁盘空间以继续操作。
.
Language=Taiwanese
磁碟已滿。請刪除檔案並釋放磁碟空間以繼續操作。
.

MessageId=0x80
Severity=Error
Facility=System
SymbolicName=STATUS_SERVER_DISABLED
Language=English
The GUID allocation server is [already] disabled at the moment.
.
Language=Chinese
GUID 分配服务器目前[已]被禁用。
.
Language=Taiwanese
GUID 配置伺服器目前[已]停用。
.

MessageId=0x81
Severity=Error
Facility=System
SymbolicName=STATUS_SERVER_NOT_DISABLED
Language=English
The GUID allocation server is [already] enabled at the moment.
.
Language=Chinese
GUID 分配服务器目前[已]被启用。
.
Language=Taiwanese
GUID 配置伺服器目前[已]啟用。
.

MessageId=0x82
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_MANY_GUIDS_REQUESTED
Language=English
Too many GUIDs were requested from the allocation server at once.
.
Language=Chinese
一次向分配服务器请求了过多的 GUID。
.
Language=Taiwanese
一次向配置伺服器要求了過多的 GUID。
.

MessageId=0x83
Severity=Error
Facility=System
SymbolicName=STATUS_GUIDS_EXHAUSTED
Language=English
The GUIDs could not be allocated because the Authority Agent was exhausted.
.
Language=Chinese
由于颁发机构代理已耗尽，无法分配 GUID。
.
Language=Taiwanese
因為授權單位代理程式已耗盡，無法配置 GUID。
.

MessageId=0x84
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_ID_AUTHORITY
Language=English
The value provided was an invalid value for an identifier authority.
.
Language=Chinese
提供的值对于标识符颁发机构来说是无效的值。
.
Language=Taiwanese
提供的值對識別碼授權單位而言是無效的值。
.

MessageId=0x85
Severity=Error
Facility=System
SymbolicName=STATUS_AGENTS_EXHAUSTED
Language=English
There are no more authority agent values available for the given identifier authority value.
.
Language=Chinese
对于给定的标识符颁发机构值，没有更多可用的颁发机构代理值。
.
Language=Taiwanese
對於指定的識別碼授權單位值，已無更多可用的授權單位代理程式值。
.

MessageId=0x86
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_VOLUME_LABEL
Language=English
An invalid volume label has been specified.
.
Language=Chinese
指定的卷标无效。
.
Language=Taiwanese
指定的磁碟區標籤無效。
.

MessageId=0x87
Severity=Error
Facility=System
SymbolicName=STATUS_SECTION_NOT_EXTENDED
Language=English
A mapped section could not be extended.
.
Language=Chinese
无法扩展映射节。
.
Language=Taiwanese
無法擴充對應的區段。
.

MessageId=0x88
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_MAPPED_DATA
Language=English
Specified section to flush does not map a data file.
.
Language=Chinese
指定要刷新的节未映射数据文件。
.
Language=Taiwanese
指定要排清的區段未對應資料檔案。
.

MessageId=0x89
Severity=Error
Facility=System
SymbolicName=STATUS_RESOURCE_DATA_NOT_FOUND
Language=English
Indicates the specified image file did not contain a resource section.
.
Language=Chinese
表示指定的映像文件不包含资源节。
.
Language=Taiwanese
表示指定的映像檔案不包含資源區段。
.

MessageId=0x8a
Severity=Error
Facility=System
SymbolicName=STATUS_RESOURCE_TYPE_NOT_FOUND
Language=English
A resource of the specified type could not be found in the image file.
.
Language=Chinese
在映像文件中找不到指定类型的资源。
.
Language=Taiwanese
在映像檔案中找不到指定類型的資源。
.

MessageId=0x8b
Severity=Error
Facility=System
SymbolicName=STATUS_RESOURCE_NAME_NOT_FOUND
Language=English
A resource with the specified name could not be found in the image file.
.
Language=Chinese
在映像文件中找不到具有指定名称的资源。
.
Language=Taiwanese
在映像檔案中找不到具有指定名稱的資源。
.

MessageId=0x8c
Severity=Error
Facility=System
SymbolicName=STATUS_ARRAY_BOUNDS_EXCEEDED
Language=English
{EXCEPTION}
Array bounds exceeded.
.
Language=Chinese
{异常}
数组越界。
.
Language=Taiwanese
{例外狀況}
陣列超出界限。
.

MessageId=0x8d
Severity=Error
Facility=System
SymbolicName=STATUS_FLOAT_DENORMAL_OPERAND
Language=English
{EXCEPTION}
Floating-point denormal operand.
.
Language=Chinese
{异常}
浮点非规格化操作数。
.
Language=Taiwanese
{例外狀況}
浮點非正規化運算元。
.

MessageId=0x8e
Severity=Error
Facility=System
SymbolicName=STATUS_FLOAT_DIVIDE_BY_ZERO
Language=English
{EXCEPTION}
Floating-point division by zero.
.
Language=Chinese
{异常}
浮点除以零。
.
Language=Taiwanese
{例外狀況}
浮點除以零。
.

MessageId=0x8f
Severity=Error
Facility=System
SymbolicName=STATUS_FLOAT_INEXACT_RESULT
Language=English
{EXCEPTION}
Floating-point inexact result.
.
Language=Chinese
{异常}
浮点结果不精确。
.
Language=Taiwanese
{例外狀況}
浮點結果不精確。
.

MessageId=0x90
Severity=Error
Facility=System
SymbolicName=STATUS_FLOAT_INVALID_OPERATION
Language=English
{EXCEPTION}
Floating-point invalid operation.
.
Language=Chinese
{异常}
浮点无效操作。
.
Language=Taiwanese
{例外狀況}
浮點無效運算。
.

MessageId=0x91
Severity=Error
Facility=System
SymbolicName=STATUS_FLOAT_OVERFLOW
Language=English
{EXCEPTION}
Floating-point overflow.
.
Language=Chinese
{异常}
浮点溢出。
.
Language=Taiwanese
{例外狀況}
浮點溢位。
.

MessageId=0x92
Severity=Error
Facility=System
SymbolicName=STATUS_FLOAT_STACK_CHECK
Language=English
{EXCEPTION}
Floating-point stack check.
.
Language=Chinese
{异常}
浮点堆栈检查。
.
Language=Taiwanese
{例外狀況}
浮點堆疊檢查。
.

MessageId=0x93
Severity=Error
Facility=System
SymbolicName=STATUS_FLOAT_UNDERFLOW
Language=English
{EXCEPTION}
Floating-point underflow.
.
Language=Chinese
{异常}
浮点下溢。
.
Language=Taiwanese
{例外狀況}
浮點下溢。
.

MessageId=0x94
Severity=Error
Facility=System
SymbolicName=STATUS_INTEGER_DIVIDE_BY_ZERO
Language=English
{EXCEPTION}
Integer division by zero.
.
Language=Chinese
{异常}
整数除以零。
.
Language=Taiwanese
{例外狀況}
整數除以零。
.

MessageId=0x95
Severity=Error
Facility=System
SymbolicName=STATUS_INTEGER_OVERFLOW
Language=English
{EXCEPTION}
Integer overflow.
.
Language=Chinese
{异常}
整数溢出。
.
Language=Taiwanese
{例外狀況}
整數溢位。
.

MessageId=0x96
Severity=Error
Facility=System
SymbolicName=STATUS_PRIVILEGED_INSTRUCTION
Language=English
{EXCEPTION}
Privileged instruction.
.
Language=Chinese
{异常}
特权指令。
.
Language=Taiwanese
{例外狀況}
特殊權限指令。
.

MessageId=0x97
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_MANY_PAGING_FILES
Language=English
An attempt was made to install more paging files than the system supports.
.
Language=Chinese
试图安装超出系统支持数量的分页文件。
.
Language=Taiwanese
嘗試安裝超過系統支援數量的分頁檔案。
.

MessageId=0x98
Severity=Error
Facility=System
SymbolicName=STATUS_FILE_INVALID
Language=English
The volume for a file has been externally altered such that the opened file is no longer valid.
.
Language=Chinese
文件所在的卷已被外部更改，导致打开的文件不再有效。
.
Language=Taiwanese
檔案所在的磁碟區已在外部變更，導致開啟的檔案不再有效。
.

MessageId=0x99
Severity=Error
Facility=System
SymbolicName=STATUS_ALLOTTED_SPACE_EXCEEDED
Language=English
When a block of memory is allotted for future updates, such as the memory allocated to hold discretionary access control and primary group information, successive updates may exceed the amount of memory originally allotted.
Since quota may already have been charged to several processes which have handles to the object, it is not reasonable to alter the size of the allocated memory.
Instead, a request that requires more memory than has been allotted must fail and the STATUS_ALLOTED_SPACE_EXCEEDED error returned.
.
Language=Chinese
当为后续更新分配一块内存时（例如分配用于保存自主访问控制和主组信息的内存），连续更新可能会超出最初分配的内存量。
由于配额可能已计入拥有该对象句柄的多个进程，因此更改已分配内存的大小并不合理。
相反，需要比已分配内存更多内存的请求必须失败，并返回 STATUS_ALLOTED_SPACE_EXCEEDED 错误。
.
Language=Taiwanese
當為未來更新配置一塊記憶體時（例如配置用來保存任意存取控制和主要群組資訊的記憶體），連續更新可能會超出最初配置的記憶體數量。
由於配額可能已經計入數個具有該物件控制代碼的處理程序，因此變更已配置記憶體的大小並不合理。
相反地，需要比已配置記憶體更多記憶體的要求必須失敗，並傳回 STATUS_ALLOTED_SPACE_EXCEEDED 錯誤。
.

MessageId=0x9a
Severity=Error
Facility=System
SymbolicName=STATUS_INSUFFICIENT_RESOURCES
Language=English
Insufficient system resources exist to complete this API.
.
Language=Chinese
系统资源不足，无法完成此 API。
.
Language=Taiwanese
系統資源不足，無法完成此 API。
.

MessageId=0x9b
Severity=Error
Facility=System
SymbolicName=STATUS_DFS_EXIT_PATH_FOUND
Language=English
The specified file cannot be opened because it is a DFS exit path file.
.
Language=Chinese
无法打开指定的文件，因为它是 DFS 退出路径文件。
.
Language=Taiwanese
無法開啟指定的檔案，因為它是 DFS 結束路徑檔案。
.

MessageId=0x9c
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_DATA_ERROR
Language=English
STATUS_DEVICE_DATA_ERROR
.
Language=Chinese
STATUS_DEVICE_DATA_ERROR
.
Language=Taiwanese
STATUS_DEVICE_DATA_ERROR
.

MessageId=0x9d
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_NOT_CONNECTED
Language=English
The specified device is not connected.
.
Language=Chinese
指定的设备未连接。
.
Language=Taiwanese
指定的裝置未連線。
.

MessageId=0x9f
Severity=Error
Facility=System
SymbolicName=STATUS_FREE_VM_NOT_AT_BASE
Language=English
The specified memory could not be freed because it is not at the start of the allocation.
.
Language=Chinese
无法释放指定的内存，因为它不在分配的起始位置。
.
Language=Taiwanese
無法釋放指定的記憶體，因為它不在配置的起始位置。
.

MessageId=0xa0
Severity=Error
Facility=System
SymbolicName=STATUS_MEMORY_NOT_ALLOCATED
Language=English
The specified memory could not be freed because it was not allocated.
.
Language=Chinese
无法释放指定的内存，因为它未被分配。
.
Language=Taiwanese
無法釋放指定的記憶體，因為它尚未配置。
.

MessageId=0xa1
Severity=Error
Facility=System
SymbolicName=STATUS_WORKING_SET_QUOTA
Language=English
The process working set quota was exceeded
.
Language=Chinese
进程工作集配额已超出
.
Language=Taiwanese
已超過處理程序工作集配額
.

MessageId=0xa2
Severity=Error
Facility=System
SymbolicName=STATUS_MEDIA_WRITE_PROTECTED
Language=English
{Write Protect Error}
The media in volume %hs cannot be written to because it is write-protected.
.
Language=Chinese
{写保护错误}
无法写入卷 %hs 中的媒体，因为该媒体受写保护。
.
Language=Taiwanese
{防寫保護錯誤}
無法寫入磁碟區 %hs 中的媒體，因為它有防寫保護。
.

MessageId=0xa3
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_NOT_READY
Language=English
{Device Not Ready}
The device %hs is not ready.
.
Language=Chinese
{设备未就绪}
设备 %hs 未就绪。
.
Language=Taiwanese
{裝置尚未就緒}
裝置 %hs 尚未就緒。
.

MessageId=0xc0
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_DOES_NOT_EXIST
Language=English
This device does not exist.
.
Language=Chinese
此设备不存在。
.
Language=Taiwanese
這個裝置不存在。
.

MessageId=0xc1
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_MANY_COMMANDS
Language=English
The network BIOS command limit has been reached.
.
Language=Chinese
已达到网络 BIOS 命令限制。
.
Language=Taiwanese
已達到網路 BIOS 命令限制。
.

MessageId=0xc2
Severity=Error
Facility=System
SymbolicName=STATUS_ADAPTER_HARDWARE_ERROR
Language=English
An I/O adapter hardware error has occurred.
.
Language=Chinese
发生 I/O 适配器硬件错误。
.
Language=Taiwanese
發生 I/O 介面卡硬體錯誤。
.

MessageId=0xc3
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_NETWORK_RESPONSE
Language=English
The network responded incorrectly.
.
Language=Chinese
网络响应不正确。
.
Language=Taiwanese
網路回應不正確。
.

MessageId=0xc4
Severity=Error
Facility=System
SymbolicName=STATUS_UNEXPECTED_NETWORK_ERROR
Language=English
An unexpected network error occurred.
.
Language=Chinese
发生意外的网络错误。
.
Language=Taiwanese
發生未預期的網路錯誤。
.

MessageId=0xc5
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_REMOTE_ADAPTER
Language=English
The remote adapter is not compatible.
.
Language=Chinese
远程适配器不兼容。
.
Language=Taiwanese
遠端介面卡不相容。
.

MessageId=0xc6
Severity=Error
Facility=System
SymbolicName=STATUS_PRINT_QUEUE_FULL
Language=English
The printer queue is full.
.
Language=Chinese
打印机队列已满。
.
Language=Taiwanese
印表機佇列已滿。
.

MessageId=0xc7
Severity=Error
Facility=System
SymbolicName=STATUS_NO_SPOOL_SPACE
Language=English
Space to store the file waiting to be printed is not available on the server.
.
Language=Chinese
服务器上没有可用空间存储等待打印的文件。
.
Language=Taiwanese
伺服器上沒有可用空間儲存等待列印的檔案。
.

MessageId=0xc8
Severity=Error
Facility=System
SymbolicName=STATUS_PRINT_CANCELLED
Language=English
The requested print file has been canceled.
.
Language=Chinese
请求的打印文件已被取消。
.
Language=Taiwanese
要求的列印檔案已取消。
.

MessageId=0xc9
Severity=Error
Facility=System
SymbolicName=STATUS_NETWORK_NAME_DELETED
Language=English
The network name was deleted.
.
Language=Chinese
网络名已被删除。
.
Language=Taiwanese
網路名稱已被刪除。
.

MessageId=0xcc
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_NETWORK_NAME
Language=English
{Network Name Not Found}
The specified share name cannot be found on the remote server.
.
Language=Chinese
{找不到网络名}
在远程服务器上找不到指定的共享名。
.
Language=Taiwanese
{找不到網路名稱}
在遠端伺服器上找不到指定的共用名稱。
.

MessageId=0x100
Severity=Error
Facility=System
SymbolicName=STATUS_VARIABLE_NOT_FOUND
Language=English
Indicates the specified environment variable name was not found in the specified environment block.
.
Language=Chinese
表示在指定的环境块中找不到指定的环境变量名称。
.
Language=Taiwanese
表示在指定的環境區塊中找不到指定的環境變數名稱。
.

MessageId=0x101
Severity=Error
Facility=System
SymbolicName=STATUS_DIRECTORY_NOT_EMPTY
Language=English
Indicates that the directory trying to be deleted is not empty.
.
Language=Chinese
表示尝试删除的目录不为空。
.
Language=Taiwanese
表示嘗試刪除的目錄不是空的。
.

MessageId=0x102
Severity=Error
Facility=System
SymbolicName=STATUS_FILE_CORRUPT_ERROR
Language=English
{Corrupt File}
The file or directory %hs is corrupt and unreadable.
Please run the Chkdsk utility.
.
Language=Chinese
{损坏的文件}
文件或目录 %hs 已损坏且无法读取。
请运行 Chkdsk 工具。
.
Language=Taiwanese
{檔案損毀}
檔案或目錄 %hs 已損毀且無法讀取。
請執行 Chkdsk 公用程式。
.

MessageId=0x103
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_A_DIRECTORY
Language=English
A requested opened file is not a directory.
.
Language=Chinese
请求打开的文件不是目录。
.
Language=Taiwanese
要求開啟的檔案不是目錄。
.

MessageId=0x104
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_LOGON_SESSION_STATE
Language=English
The logon session is not in a state that is consistent with the requested operation.
.
Language=Chinese
登录会话所处的状态与请求的操作不一致。
.
Language=Taiwanese
登入工作階段的狀態與要求的作業不一致。
.

MessageId=0x105
Severity=Error
Facility=System
SymbolicName=STATUS_LOGON_SESSION_COLLISION
Language=English
An internal LSA error has occurred. An authentication package has requested the creation of a Logon Session but the ID of an already existing Logon Session has been specified.
.
Language=Chinese
发生内部 LSA 错误。身份验证包请求创建登录会话，但指定了已存在登录会话的 ID。
.
Language=Taiwanese
發生內部 LSA 錯誤。驗證套件已要求建立登入工作階段，但指定了現有登入工作階段的識別碼。
.

MessageId=0x106
Severity=Error
Facility=System
SymbolicName=STATUS_NAME_TOO_LONG
Language=English
A specified name string is too long for its intended use.
.
Language=Chinese
指定的名称字符串对于其预期用途过长。
.
Language=Taiwanese
指定的名稱字串對於其預期用途來說太長。
.

MessageId=0x107
Severity=Error
Facility=System
SymbolicName=STATUS_FILES_OPEN
Language=English
The user attempted to force close the files on a redirected drive, but there were opened files on the drive, and the user did not specify a sufficient level of force.
.
Language=Chinese
用户尝试强制关闭重定向驱动器上的文件，但该驱动器上存在打开的文件，且用户未指定足够的强制级别。
.
Language=Taiwanese
使用者嘗試強制關閉重新導向磁碟機上的檔案，但該磁碟機上有開啟的檔案，且使用者未指定足夠的強制層級。
.

MessageId=0x108
Severity=Error
Facility=System
SymbolicName=STATUS_CONNECTION_IN_USE
Language=English
The user attempted to force close the files on a redirected drive, but there were opened directories on the drive, and the user did not specify a sufficient level of force.
.
Language=Chinese
用户尝试强制关闭重定向驱动器上的文件，但该驱动器上存在打开的目录，且用户未指定足够的强制级别。
.
Language=Taiwanese
使用者嘗試強制關閉重新導向磁碟機上的檔案，但該磁碟機上有開啟的目錄，且使用者未指定足夠的強制層級。
.

MessageId=0x109
Severity=Error
Facility=System
SymbolicName=STATUS_MESSAGE_NOT_FOUND
Language=English
RtlFindMessage could not locate the requested message ID in the message table resource.
.
Language=Chinese
RtlFindMessage 无法在消息表资源中找到请求的消息 ID。
.
Language=Taiwanese
RtlFindMessage 無法在訊息表資源中找到要求的訊息識別碼。
.

MessageId=0x10c
Severity=Error
Facility=System
SymbolicName=STATUS_NO_GUID_TRANSLATION
Language=English
Indicates that an attempt was made to assign protection to a file system file or directory and one of the SIDs in the security descriptor could not be translated into a GUID that could be stored by the file system.
This causes the protection attempt to fail, which may cause a file creation attempt to fail.
.
Language=Chinese
表示尝试向文件系统文件或目录分配保护时，安全描述符中的一个 SID 无法转换为可由文件系统存储的 GUID。
这会导致分配保护的尝试失败，从而可能导致创建文件的尝试失败。
.
Language=Taiwanese
表示嘗試對檔案系統檔案或目錄指派保護，但安全性描述元中的其中一個 SID 無法轉譯為可由檔案系統儲存的 GUID。
這會導致指派保護的嘗試失敗，並可能進而導致建立檔案的嘗試失敗。
.

MessageId=0x110
Severity=Error
Facility=System
SymbolicName=STATUS_ABIOS_LID_NOT_EXIST
Language=English
STATUS_ABIOS_LID_NOT_EXIST
.
Language=Chinese
页错误是转换错误。
.
Language=Taiwanese
分頁錯誤是轉換錯誤。
.

MessageId=0x111
Severity=Error
Facility=System
SymbolicName=STATUS_ABIOS_LID_ALREADY_OWNED
Language=English
STATUS_ABIOS_LID_ALREADY_OWNED
.
Language=Chinese
页错误是请求零错误。
.
Language=Taiwanese
分頁錯誤是請求零錯誤。
.

MessageId=0x112
Severity=Error
Facility=System
SymbolicName=STATUS_ABIOS_NOT_LID_OWNER
Language=English
STATUS_ABIOS_NOT_LID_OWNER
.
Language=Chinese
页错误是请求零错误。
.
Language=Taiwanese
分頁錯誤是請求零錯誤。
.

MessageId=0x113
Severity=Error
Facility=System
SymbolicName=STATUS_ABIOS_INVALID_COMMAND
Language=English
STATUS_ABIOS_INVALID_COMMAND
.
Language=Chinese
页错误是请求零错误。
.
Language=Taiwanese
分頁錯誤是請求零錯誤。
.

MessageId=0x114
Severity=Error
Facility=System
SymbolicName=STATUS_ABIOS_INVALID_LID
Language=English
STATUS_ABIOS_INVALID_LID
.
Language=Chinese
已通过从辅助存储设备读取解决了页错误。
.
Language=Taiwanese
已透過從輔助儲存裝置讀取滿足分頁錯誤。
.

MessageId=0x115
Severity=Error
Facility=System
SymbolicName=STATUS_ABIOS_SELECTOR_NOT_AVAILABLE
Language=English
STATUS_ABIOS_SELECTOR_NOT_AVAILABLE
.
Language=Chinese
在操作期间已锁定缓存页。
.
Language=Taiwanese
操作期間快取分頁已鎖定。
.

MessageId=0x116
Severity=Error
Facility=System
SymbolicName=STATUS_ABIOS_INVALID_SELECTOR
Language=English
STATUS_ABIOS_INVALID_SELECTOR
.
Language=Chinese
分页文件中存在崩溃转储。
.
Language=Taiwanese
分頁檔中有損毀傾印。
.

MessageId=0x117
Severity=Error
Facility=System
SymbolicName=STATUS_NO_LDT
Language=English
Indicates that an attempt was made to change the size of the LDT for a process that has no LDT.
.
Language=Chinese
指示试图更改没有 LDT 的进程的 LDT 大小。
.
Language=Taiwanese
表示嘗試變更沒有 LDT 之處理程序的 LDT 大小。
.

MessageId=0x118
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_LDT_SIZE
Language=English
Indicates that an attempt was made to grow an LDT by setting its size, or that the size was not an even number of selectors.
.
Language=Chinese
指示试图通过设置 LDT 大小来扩充 LDT，或该大小不是偶数个选择器。
.
Language=Taiwanese
表示嘗試透過設定 LDT 大小來擴充 LDT，或該大小不是偶數個選取器。
.

MessageId=0x119
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_LDT_OFFSET
Language=English
Indicates that the starting value for the LDT information was not an integral multiple of the selector size.
.
Language=Chinese
指示 LDT 信息的起始值不是选择器大小的整数倍。
.
Language=Taiwanese
表示 LDT 資訊的起始值不是選取器大小的整數倍。
.

MessageId=0x11c
Severity=Error
Facility=System
SymbolicName=STATUS_RXACT_INVALID_STATE
Language=English
Indicates that the transaction state of a registry sub-tree is incompatible with the requested operation.
For example, a request has been made to start a new transaction with one already in progress,
or a request has been made to apply a transaction when one is not currently in progress.
.
Language=Chinese
指示注册表子树的事务状态与请求的操作不兼容。
例如，在已有事务正在进行时请求启动新事务，
或在当前没有事务正在进行时请求应用事务。
.
Language=Taiwanese
表示登錄子樹的交易狀態與要求的作業不相容。
例如，已有交易正在進行時要求啟動新交易，
或目前沒有交易正在進行時要求套用交易。
.

MessageId=0x120
Severity=Error
Facility=System
SymbolicName=STATUS_CANCELLED
Language=English
The I/O request was canceled.
.
Language=Chinese
I/O 请求已取消。
.
Language=Taiwanese
已取消 I/O 要求。
.

MessageId=0x121
Severity=Error
Facility=System
SymbolicName=STATUS_CANNOT_DELETE
Language=English
An attempt has been made to remove a file or directory that cannot be deleted.
.
Language=Chinese
试图删除无法删除的文件或目录。
.
Language=Taiwanese
嘗試移除無法刪除的檔案或目錄。
.

MessageId=0x122
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_COMPUTER_NAME
Language=English
Indicates a name specified as a remote computer name is syntactically invalid.
.
Language=Chinese
指示指定为远程计算机名称的名称在语法上无效。
.
Language=Taiwanese
表示指定為遠端電腦名稱的名稱語法無效。
.

MessageId=0x123
Severity=Error
Facility=System
SymbolicName=STATUS_FILE_DELETED
Language=English
An I/O request other than close was performed on a file after it has been deleted,
which can only happen to a request which did not complete before the last handle was closed via NtClose.
.
Language=Chinese
在文件被删除后，对其执行了除关闭之外的 I/O 请求，
这仅可能发生在通过 NtClose 关闭最后一个句柄之前尚未完成的请求上。
.
Language=Taiwanese
在檔案刪除之後，對該檔案執行了關閉以外的 I/O 要求，
這只會發生在透過 NtClose 關閉最後一個控制代碼之前尚未完成的要求上。
.

MessageId=0x124
Severity=Error
Facility=System
SymbolicName=STATUS_SPECIAL_ACCOUNT
Language=English
Indicates an operation has been attempted on a built-in (special) SAM account which is incompatible with built-in accounts.
For example, built-in accounts cannot be deleted.
.
Language=Chinese
指示试图对内置(特殊) SAM 帐户执行与内置帐户不兼容的操作。
例如，无法删除内置帐户。
.
Language=Taiwanese
表示嘗試對內建 (特殊) SAM 帳戶執行與內建帳戶不相容的作業。
例如，無法刪除內建帳戶。
.

MessageId=0x125
Severity=Error
Facility=System
SymbolicName=STATUS_SPECIAL_GROUP
Language=English
The operation requested may not be performed on the specified group because it is a built-in special group.
.
Language=Chinese
无法对指定的组执行所请求的操作，因为它是内置特殊组。
.
Language=Taiwanese
無法對指定的群組執行要求的作業，因為它是內建特殊群組。
.

MessageId=0x126
Severity=Error
Facility=System
SymbolicName=STATUS_SPECIAL_USER
Language=English
The operation requested may not be performed on the specified user because it is a built-in special user.
.
Language=Chinese
无法对指定的用户执行所请求的操作，因为它是内置特殊用户。
.
Language=Taiwanese
無法對指定的使用者執行要求的作業，因為它是內建特殊使用者。
.

MessageId=0x127
Severity=Error
Facility=System
SymbolicName=STATUS_MEMBERS_PRIMARY_GROUP
Language=English
Indicates a member cannot be removed from a group because the group is currently the member's primary group.
.
Language=Chinese
指示无法从组中删除成员，因为该组当前是该成员的主组。
.
Language=Taiwanese
表示無法從群組中移除成員，因為該群組目前是該成員的主要群組。
.

MessageId=0x128
Severity=Error
Facility=System
SymbolicName=STATUS_FILE_CLOSED
Language=English
An I/O request other than close and several other special case operations was attempted using a file object that had already been closed.
.
Language=Chinese
尝试使用已关闭的文件对象执行除关闭和少数其他特殊情况操作之外的 I/O 请求。
.
Language=Taiwanese
嘗試使用已關閉的檔案物件，執行關閉及其他數種特殊情況以外的 I/O 要求。
.

MessageId=0x129
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_MANY_THREADS
Language=English
Indicates a process has too many threads to perform the requested action. For example, assignment of a primary token may only be performed when a process has zero or one threads.
.
Language=Chinese
表示进程有太多线程，无法执行请求的操作。例如，只有在进程有零个或一个线程时才能指派主令牌。
.
Language=Taiwanese
表示處理程序有太多執行緒，無法執行要求的動作。例如，只有當處理程序有零個或一個執行緒時，才能指派主要權杖。
.

MessageId=0x12c
Severity=Error
Facility=System
SymbolicName=STATUS_PAGEFILE_QUOTA_EXCEEDED
Language=English
Page file quota was exceeded.
.
Language=Chinese
超过了页面文件配额。
.
Language=Taiwanese
超過分頁檔配額。
.

MessageId=0x130
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_IMAGE_PROTECT
Language=English
The specified image file did not have the correct format, it did not have a proper e_lfarlc in the MZ header.
.
Language=Chinese
指定的映像文件格式不正确，它在 MZ 标头中没有正确的 e_lfarlc。
.
Language=Taiwanese
指定的映像檔格式不正確，它在 MZ 標頭中沒有正確的 e_lfarlc。
.

MessageId=0x131
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_IMAGE_WIN_16
Language=English
The specified image file did not have the correct format, it appears to be a 16-bit Windows image.
.
Language=Chinese
指定的映像文件格式不正确，它似乎是 16 位 Windows 映像。
.
Language=Taiwanese
指定的映像檔格式不正確，它似乎是 16 位元 Windows 映像。
.

MessageId=0x132
Severity=Error
Facility=System
SymbolicName=STATUS_LOGON_SERVER_CONFLICT
Language=English
The Netlogon service cannot start because another Netlogon service running in the domain conflicts with the specified role.
.
Language=Chinese
无法启动 Netlogon 服务，因为域中运行的另一个 Netlogon 服务与指定的角色冲突。
.
Language=Taiwanese
無法啟動 Netlogon 服務，因為網域中執行的另一個 Netlogon 服務與指定的角色衝突。
.

MessageId=0x133
Severity=Error
Facility=System
SymbolicName=STATUS_TIME_DIFFERENCE_AT_DC
Language=English
The time at the Primary Domain Controller is different than the time at the Backup Domain Controller or member server by too large an amount.
.
Language=Chinese
主域控制器上的时间与备份域控制器或成员服务器上的时间相差太大。
.
Language=Taiwanese
主要網域控制站的時間與備份網域控制站或成員伺服器的時間相差過大。
.

MessageId=0x134
Severity=Error
Facility=System
SymbolicName=STATUS_SYNCHRONIZATION_REQUIRED
Language=English
The SAM database on a LiberNT Server is significantly out of synchronization with the copy on the Domain Controller. A complete synchronization is required.
.
Language=Chinese
LiberNT Server 上的 SAM 数据库与域控制器上的副本严重不同步。需要进行完整同步。
.
Language=Taiwanese
LiberNT Server 上的 SAM 資料庫與網域控制站上的複本嚴重不同步。需要進行完整同步。
.

MessageId=0x135
Severity=Error
Facility=System
SymbolicName=STATUS_DLL_NOT_FOUND
Language=English
{Unable To Locate Component}
This application has failed to start because %hs was not found. Re-installing the application may fix this problem.
.
Language=Chinese
{无法找到组件}
没有找到 %hs，因此这个应用程序未能启动。重新安装应用程序可能会修复此问题。
.
Language=Taiwanese
{找不到元件}
無法啟動這個應用程式，因為找不到 %hs。重新安裝應用程式可能可以解決這個問題。
.

MessageId=0x136
Severity=Error
Facility=System
SymbolicName=STATUS_OPEN_FAILED
Language=English
The NtCreateFile API failed. This error should never be returned to an application, it is a place holder for the LiberNT Lan Manager Redirector to use in its internal error mapping routines.
.
Language=Chinese
NtCreateFile API 失败。绝不应将此错误返回给应用程序，它是供 LiberNT Lan Manager 重定向器在其内部错误映射例程中使用的占位符。
.
Language=Taiwanese
NtCreateFile API 失敗。此錯誤絕對不應傳回給應用程式，它是供 LiberNT Lan Manager 重新導向器在其內部錯誤對應常式使用的預留位置。
.

MessageId=0x137
Severity=Error
Facility=System
SymbolicName=STATUS_IO_PRIVILEGE_FAILED
Language=English
{Privilege Failed}
The I/O permissions for the process could not be changed.
.
Language=Chinese
{权限失败}
无法更改该进程的 I/O 权限。
.
Language=Taiwanese
{權限失敗}
無法變更該處理程序的 I/O 權限。
.

MessageId=0x138
Severity=Error
Facility=System
SymbolicName=STATUS_ORDINAL_NOT_FOUND
Language=English
{Ordinal Not Found}
The ordinal %ld could not be located in the dynamic link library %hs.
.
Language=Chinese
{无法找到序数}
无法在动态链接库 %hs 上定位序数 %ld。
.
Language=Taiwanese
{找不到序數}
無法在動態連結程式庫 %hs 中找到序數 %ld。
.

MessageId=0x139
Severity=Error
Facility=System
SymbolicName=STATUS_ENTRYPOINT_NOT_FOUND
Language=English
{Entry Point Not Found}
The procedure entry point %hs could not be located in the dynamic link library %hs.
.
Language=Chinese
{无法找到入口}
无法在动态链接库 %hs 中定位过程入口点 %hs。
.
Language=Taiwanese
{找不到進入點}
無法在動態連結程式庫 %hs 中找到程序進入點 %hs。
.

MessageId=0x13c
Severity=Error
Facility=System
SymbolicName=STATUS_REMOTE_DISCONNECT
Language=English
{Virtual Circuit Closed}
The network transport on a remote computer has closed a network connection. There may or may not be I/O requests outstanding.
.
Language=Chinese
{虚拟电路已关闭}
远程计算机上的网络传输关闭了一个网络连接。可能有或没有未完成的 I/O 请求。
.
Language=Taiwanese
{虛擬線路已關閉}
遠端電腦上的網路傳輸已關閉網路連線。可能仍有或沒有未完成的 I/O 要求。
.

MessageId=0x140
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_CONNECTION
Language=English
The connection handle given to the transport was invalid.
.
Language=Chinese
提供给传输的连接句柄无效。
.
Language=Taiwanese
提供給傳輸的連線控制代碼無效。
.

MessageId=0x141
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_ADDRESS
Language=English
The address handle given to the transport was invalid.
.
Language=Chinese
提供给传输的地址句柄无效。
.
Language=Taiwanese
提供給傳輸的位址控制代碼無效。
.

MessageId=0x142
Severity=Error
Facility=System
SymbolicName=STATUS_DLL_INIT_FAILED
Language=English
{DLL Initialization Failed}
Initialization of the dynamic link library %hs failed. The process is terminating abnormally.
.
Language=Chinese
{DLL 初始化失败}
动态链接库 %hs 初始化失败。进程正在异常终止。
.
Language=Taiwanese
{DLL 初始化失敗}
動態連結程式庫 %hs 初始化失敗。處理程序正在異常終止。
.

MessageId=0x143
Severity=Error
Facility=System
SymbolicName=STATUS_MISSING_SYSTEMFILE
Language=English
{Missing System File}
The required system file %hs is bad or missing.
.
Language=Chinese
{缺少系统文件}
所需的系统文件 %hs 损坏或丢失。
.
Language=Taiwanese
{遺失系統檔案}
需要的系統檔案 %hs 損壞或遺失。
.

MessageId=0x144
Severity=Error
Facility=System
SymbolicName=STATUS_UNHANDLED_EXCEPTION
Language=English
{Application Error}
The exception %s (0x%08lx) occurred in the application at location 0x%08lx.
.
Language=Chinese
{应用程序错误}
应用程序发生异常 %s (0x%08lx)，位置为 0x%08lx。
.
Language=Taiwanese
{應用程式錯誤}
應用程式發生例外狀況 %s (0x%08lx)，位置於 0x%08lx。
.

MessageId=0x145
Severity=Error
Facility=System
SymbolicName=STATUS_APP_INIT_FAILURE
Language=English
{Application Error}
The application failed to initialize properly (0x%lx). Click on OK to terminate the application.
.
Language=Chinese
{应用程序错误}
应用程序正常初始化失败 (0x%lx)。请单击“确定”，终止应用程序。
.
Language=Taiwanese
{應用程式錯誤}
應用程式無法正確初始化 (0x%lx)。請按一下 [確定] 以終止應用程式。
.

MessageId=0x146
Severity=Error
Facility=System
SymbolicName=STATUS_PAGEFILE_CREATE_FAILED
Language=English
{Unable to Create Paging File}
The creation of the paging file %hs failed (%lx). The requested size was %ld.
.
Language=Chinese
{无法创建分页文件}
创建分页文件 %hs 失败 (%lx)。请求的大小为 %ld。
.
Language=Taiwanese
{無法建立分頁檔}
建立分頁檔 %hs 失敗 (%lx)。要求的大小為 %ld。
.

MessageId=0x147
Severity=Error
Facility=System
SymbolicName=STATUS_NO_PAGEFILE
Language=English
{No Paging File Specified}
No paging file was specified in the system configuration.
.
Language=Chinese
{未指定分页文件}
系统配置中未指定分页文件。
.
Language=Taiwanese
{未指定分頁檔}
系統設定中未指定任何分頁檔。
.

MessageId=0x148
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_LEVEL
Language=English
{Incorrect System Call Level}
An invalid level was passed into the specified system call.
.
Language=Chinese
{不正确的系统调用级别}
将无效级别传递到指定的系统调用中。
.
Language=Taiwanese
{不正確的系統呼叫層級}
傳入指定系統呼叫中的層級無效。
.

MessageId=0x149
Severity=Error
Facility=System
SymbolicName=STATUS_WRONG_PASSWORD_CORE
Language=English
{Incorrect Password to LAN Manager Server}
You specified an incorrect password to a LAN Manager 2.x or MS-NET server.
.
Language=Chinese
{LAN Manager 服务器密码不正确}
您为 LAN Manager 2.x 或 MS-NET 服务器指定了不正确的密码。
.
Language=Taiwanese
{LAN Manager 伺服器密碼不正確}
您為 LAN Manager 2.x 或 MS-NET 伺服器指定的密碼不正確。
.

MessageId=0x14c
Severity=Error
Facility=System
SymbolicName=STATUS_REGISTRY_CORRUPT
Language=English
{The Registry Is Corrupt}
The structure of one of the files that contains Registry data is corrupt, or the image of the file in memory is corrupt, or the file could not be recovered because the alternate copy or log was absent or corrupt.
.
Language=Chinese
{注册表已损坏}
包含注册表数据的某一个文件结构已损坏，或者该文件在内存中的映像已损坏，或者由于备用副本或日志丢失或损坏而无法恢复该文件。
.
Language=Taiwanese
{登錄已毀損}
其中一個包含登錄資料的檔案結構已毀損，或該檔案在記憶體中的映像已毀損，或因為替代複本或記錄遺失或毀損而無法復原該檔案。
.

MessageId=0x150
Severity=Error
Facility=System
SymbolicName=STATUS_SERIAL_NO_DEVICE_INITED
Language=English
No serial device was successfully initialized. The serial driver will unload.
.
Language=Chinese
未能成功初始化任何串行设备。串行驱动程序将卸载。
.
Language=Taiwanese
沒有成功初始化任何序列裝置。序列驅動程式將會卸載。
.

MessageId=0x151
Severity=Error
Facility=System
SymbolicName=STATUS_NO_SUCH_ALIAS
Language=English
The specified local group does not exist.
.
Language=Chinese
指定的本地组不存在。
.
Language=Taiwanese
指定的本機群組不存在。
.

MessageId=0x152
Severity=Error
Facility=System
SymbolicName=STATUS_MEMBER_NOT_IN_ALIAS
Language=English
The specified account name is not a member of the local group.
.
Language=Chinese
指定的帐户名不是该本地组的成员。
.
Language=Taiwanese
指定的帳戶名稱不是本機群組的成員。
.

MessageId=0x153
Severity=Error
Facility=System
SymbolicName=STATUS_MEMBER_IN_ALIAS
Language=English
The specified account name is already a member of the local group.
.
Language=Chinese
指定的帐户名已是该本地组的成员。
.
Language=Taiwanese
指定的帳戶名稱已經是本機群組的成員。
.

MessageId=0x154
Severity=Error
Facility=System
SymbolicName=STATUS_ALIAS_EXISTS
Language=English
The specified local group already exists.
.
Language=Chinese
指定的本地组已存在。
.
Language=Taiwanese
指定的本機群組已經存在。
.

MessageId=0x155
Severity=Error
Facility=System
SymbolicName=STATUS_LOGON_NOT_GRANTED
Language=English
A requested type of logon (e.g., Interactive, Network, Service) is not granted by the target system's local security policy.
Please ask the system administrator to grant the necessary form of logon.
.
Language=Chinese
目标系统的本地安全策略未授予请求的登录类型（例如，交互式、网络、服务）。
请请求系统管理员授予所需的登录方式。
.
Language=Taiwanese
目標系統的本機安全性原則並未授與所要求的登入類型（例如：互動式、網路、服務）。
請要求系統管理員授與必要的登入形式。
.

MessageId=0x156
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_MANY_SECRETS
Language=English
The maximum number of secrets that may be stored in a single system has been exceeded. The length and number of secrets is limited to satisfy United States State Department export restrictions.
.
Language=Chinese
已超过单个系统中可存储的机密数量上限。机密的长度和数量受限于美国国务院的出口限制规定。
.
Language=Taiwanese
已超過單一系統中可儲存的機密數量上限。機密的長度和數量受美國國務院出口限制的規範。
.

MessageId=0x157
Severity=Error
Facility=System
SymbolicName=STATUS_SECRET_TOO_LONG
Language=English
The length of a secret exceeds the maximum length allowed. The length and number of secrets is limited to satisfy United States State Department export restrictions.
.
Language=Chinese
机密的长度超过了允许的最大长度。机密的长度和数量受限于美国国务院的出口限制规定。
.
Language=Taiwanese
機密的長度超過允許的最大長度。機密的長度和數量受美國國務院出口限制的規範。
.

MessageId=0x158
Severity=Error
Facility=System
SymbolicName=STATUS_INTERNAL_DB_ERROR
Language=English
The Local Security Authority (LSA) database contains an internal inconsistency.
.
Language=Chinese
本地安全机构 (LSA) 数据库中存在内部不一致。
.
Language=Taiwanese
本機安全性授權單位 (LSA) 資料庫包含內部不一致。
.

MessageId=0x159
Severity=Error
Facility=System
SymbolicName=STATUS_FULLSCREEN_MODE
Language=English
The requested operation cannot be performed in fullscreen mode.
.
Language=Chinese
无法在全屏模式下执行请求的操作。
.
Language=Taiwanese
無法在全螢幕模式下執行要求的操作。
.

MessageId=0x15c
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_REGISTRY_FILE
Language=English
The system has attempted to load or restore a file into the registry, and the specified file is not in the format of a registry file.
.
Language=Chinese
系统试图将文件加载或还原到注册表中，但指定的文件不是注册表文件格式。
.
Language=Taiwanese
系統已嘗試將檔案載入或還原至登錄中，但指定的檔案並不是登錄檔案的格式。
.

MessageId=0x160
Severity=Error
Facility=System
SymbolicName=STATUS_ILL_FORMED_SERVICE_ENTRY
Language=English
A configuration registry node representing a driver service entry was ill-formed and did not contain required value entries.
.
Language=Chinese
表示驱动程序服务项的配置注册表节点格式不正确，未包含所需的值项。
.
Language=Taiwanese
代表驅動程式服務項目的設定登錄節點格式不正確，且不包含必要的值項目。
.

MessageId=0x161
Severity=Error
Facility=System
SymbolicName=STATUS_ILLEGAL_CHARACTER
Language=English
An illegal character was encountered. For a multi-byte character set this includes a lead byte without a succeeding trail byte. For the Unicode character set this includes the characters 0xFFFF and 0xFFFE.
.
Language=Chinese
遇到非法字符。对于多字节字符集，这包括后面没有跟随尾字节的前导字节。对于 Unicode 字符集，这包括字符 0xFFFF 和 0xFFFE。
.
Language=Taiwanese
遇到不合法的字元。對於多位元組字元集而言，這包括後面沒有接續尾隨位元組的前導位元組。對於 Unicode 字元集而言，這包括字元 0xFFFF 和 0xFFFE。
.

MessageId=0x162
Severity=Error
Facility=System
SymbolicName=STATUS_UNMAPPABLE_CHARACTER
Language=English
No mapping for the Unicode character exists in the target multi-byte code page.
.
Language=Chinese
在目标多字节代码页中，没有此 Unicode 字符的映射。
.
Language=Taiwanese
在目標多位元組字碼頁中，沒有這個 Unicode 字元的對應。
.

MessageId=0x163
Severity=Error
Facility=System
SymbolicName=STATUS_UNDEFINED_CHARACTER
Language=English
The Unicode character is not defined in the Unicode character set installed on the system.
.
Language=Chinese
此 Unicode 字符未在系统上安装的 Unicode 字符集中定义。
.
Language=Taiwanese
系統上安裝的 Unicode 字元集中未定義此 Unicode 字元。
.

MessageId=0x164
Severity=Error
Facility=System
SymbolicName=STATUS_FLOPPY_VOLUME
Language=English
The paging file cannot be created on a floppy diskette.
.
Language=Chinese
无法在软盘上创建分页文件。
.
Language=Taiwanese
無法在軟碟上建立分頁檔。
.

MessageId=0x165
Severity=Error
Facility=System
SymbolicName=STATUS_FLOPPY_ID_MARK_NOT_FOUND
Language=English
{Floppy Disk Error}
While accessing a floppy disk, an ID address mark was not found.
.
Language=Chinese
{软盘错误}
访问软盘时，未找到 ID 地址标记。
.
Language=Taiwanese
{軟碟錯誤}
存取軟碟時，找不到 ID 位址標記。
.

MessageId=0x166
Severity=Error
Facility=System
SymbolicName=STATUS_FLOPPY_WRONG_CYLINDER
Language=English
{Floppy Disk Error}
While accessing a floppy disk, the track address from the sector ID field was found to be different than the track address maintained by the controller.
.
Language=Chinese
{软盘错误}
访问软盘时，发现来自扇区 ID 字段的磁道地址与控制器维护的磁道地址不同。
.
Language=Taiwanese
{軟碟錯誤}
存取軟碟時，發現來自磁區 ID 欄位的磁軌位址與控制器維護的磁軌位址不同。
.

MessageId=0x167
Severity=Error
Facility=System
SymbolicName=STATUS_FLOPPY_UNKNOWN_ERROR
Language=English
{Floppy Disk Error}
The floppy disk controller reported an error that is not recognized by the floppy disk driver.
.
Language=Chinese
{软盘错误}
软盘控制器报告了软盘驱动程序无法识别的错误。
.
Language=Taiwanese
{軟碟錯誤}
軟碟控制器回報了軟碟驅動程式無法辨識的錯誤。
.

MessageId=0x168
Severity=Error
Facility=System
SymbolicName=STATUS_FLOPPY_BAD_REGISTERS
Language=English
{Floppy Disk Error}
While accessing a floppy-disk, the controller returned inconsistent results via its registers.
.
Language=Chinese
{软盘错误}
访问软盘时，控制器通过其寄存器返回了不一致的结果。
.
Language=Taiwanese
{軟碟錯誤}
存取軟碟時，控制器透過其暫存器傳回了不一致的結果。
.

MessageId=0x169
Severity=Error
Facility=System
SymbolicName=STATUS_DISK_RECALIBRATE_FAILED
Language=English
{Hard Disk Error}
While accessing the hard disk, a recalibrate operation failed, even after retries.
.
Language=Chinese
{硬盘错误}
访问硬盘时，即使在重试之后，重新校准操作仍然失败。
.
Language=Taiwanese
{硬碟錯誤}
存取硬碟時，即使在重試之後，重新校正操作仍然失敗。
.

MessageId=0x16c
Severity=Error
Facility=System
SymbolicName=STATUS_SHARED_IRQ_BUSY
Language=English
An attempt was made to open a device that was sharing an IRQ with other devices.
At least one other device that uses that IRQ was already opened.
Two concurrent opens of devices that share an IRQ and only work via interrupts is not supported for the particular bus type that the devices use.
.
Language=Chinese
试图打开一个与其他设备共享 IRQ 的设备。
至少有一个使用该 IRQ 的其他设备已经打开。
对于这些设备使用的特定总线类型，不支持同时打开两个共享 IRQ 且仅通过中断工作的设备。
.
Language=Taiwanese
嘗試開啟一個與其他裝置共用 IRQ 的裝置。
至少已開啟一個使用該 IRQ 的其他裝置。
對於這些裝置所使用的特定匯流排類型，不支援同時開啟兩個共用 IRQ 且僅透過中斷運作的裝置。
.

MessageId=0x172
Severity=Error
Facility=System
SymbolicName=STATUS_PARTITION_FAILURE
Language=English
Tape could not be partitioned.
.
Language=Chinese
无法对磁带进行分区。
.
Language=Taiwanese
無法分割磁帶。
.

MessageId=0x173
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_BLOCK_LENGTH
Language=English
When accessing a new tape of a multivolume partition, the current blocksize is incorrect.
.
Language=Chinese
访问多卷分区的新磁带时，当前块大小不正确。
.
Language=Taiwanese
存取多重磁碟區磁碟分割的新磁帶時，目前的區塊大小不正確。
.

MessageId=0x174
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_NOT_PARTITIONED
Language=English
Tape partition information could not be found when loading a tape.
.
Language=Chinese
加载磁带时找不到磁带分区信息。
.
Language=Taiwanese
載入磁帶時找不到磁帶磁碟分割資訊。
.

MessageId=0x175
Severity=Error
Facility=System
SymbolicName=STATUS_UNABLE_TO_LOCK_MEDIA
Language=English
Attempt to lock the eject media mechanism fails.
.
Language=Chinese
锁定弹出媒体机制的尝试失败。
.
Language=Taiwanese
嘗試鎖定退出媒體機制失敗。
.

MessageId=0x176
Severity=Error
Facility=System
SymbolicName=STATUS_UNABLE_TO_UNLOAD_MEDIA
Language=English
Unload media fails.
.
Language=Chinese
卸载媒体失败。
.
Language=Taiwanese
卸載媒體失敗。
.

MessageId=0x177
Severity=Error
Facility=System
SymbolicName=STATUS_EOM_OVERFLOW
Language=English
Physical end of tape was detected.
.
Language=Chinese
检测到磁带的物理末尾。
.
Language=Taiwanese
偵測到磁帶的實體結尾。
.

MessageId=0x178
Severity=Error
Facility=System
SymbolicName=STATUS_NO_MEDIA
Language=English
{No Media}
There is no media in the drive.
Please insert media into drive %hs.
.
Language=Chinese
{没有媒体}
驱动器中没有媒体。
请将媒体插入驱动器 %hs。
.
Language=Taiwanese
{沒有媒體}
磁碟機中沒有媒體。
請將媒體插入磁碟機 %hs。
.

MessageId=0x17c
Severity=Error
Facility=System
SymbolicName=STATUS_KEY_DELETED
Language=English
Illegal operation attempted on a registry key which has been marked for deletion.
.
Language=Chinese
试图在已标记为删除的注册表项上执行非法操作。
.
Language=Taiwanese
嘗試在已標記為刪除的登錄機碼上執行不合法的作業。
.

MessageId=0x180
Severity=Error
Facility=System
SymbolicName=STATUS_KEY_HAS_CHILDREN
Language=English
An attempt was made to create a symbolic link in a registry key that already has subkeys or values.
.
Language=Chinese
试图在已具有子项或值的注册表项中创建符号链接。
.
Language=Taiwanese
嘗試在已具有子機碼或值的登錄機碼中建立符號連結。
.

MessageId=0x181
Severity=Error
Facility=System
SymbolicName=STATUS_CHILD_MUST_BE_VOLATILE
Language=English
An attempt was made to create a Stable subkey under a Volatile parent key.
.
Language=Chinese
试图在易失父项下创建稳定子项。
.
Language=Taiwanese
嘗試在揮發性父機碼下建立穩定子機碼。
.

MessageId=0x182
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_CONFIGURATION_ERROR
Language=English
The I/O device is configured incorrectly or the configuration parameters to the driver are incorrect.
.
Language=Chinese
I/O 设备配置不正确或传给驱动程序的配置参数不正确。
.
Language=Taiwanese
I/O 裝置設定不正確，或傳給驅動程式的設定參數不正確。
.

MessageId=0x183
Severity=Error
Facility=System
SymbolicName=STATUS_DRIVER_INTERNAL_ERROR
Language=English
An error was detected between two drivers or within an I/O driver.
.
Language=Chinese
在两个驱动程序之间或在一个 I/O 驱动程序内检测到错误。
.
Language=Taiwanese
在兩個驅動程式之間或 I/O 驅動程式內部偵測到錯誤。
.

MessageId=0x184
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_DEVICE_STATE
Language=English
The device is not in a valid state to perform this request.
.
Language=Chinese
设备不处于执行此请求的有效状态。
.
Language=Taiwanese
裝置不處於執行此要求所需的有效狀態。
.

MessageId=0x185
Severity=Error
Facility=System
SymbolicName=STATUS_IO_DEVICE_ERROR
Language=English
The I/O device reported an I/O error.
.
Language=Chinese
I/O 设备报告了 I/O 错误。
.
Language=Taiwanese
I/O 裝置回報了一個 I/O 錯誤。
.

MessageId=0x186
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_PROTOCOL_ERROR
Language=English
A protocol error was detected between the driver and the device.
.
Language=Chinese
在驱动程序和设备之间检测到协议错误。
.
Language=Taiwanese
在驅動程式與裝置之間偵測到通訊協定錯誤。
.

MessageId=0x187
Severity=Error
Facility=System
SymbolicName=STATUS_BACKUP_CONTROLLER
Language=English
This operation is only allowed for the Primary Domain Controller of the domain.
.
Language=Chinese
此操作仅允许针对域的主域控制器执行。
.
Language=Taiwanese
此作業僅允許針對網域的主要網域控制站執行。
.

MessageId=0x188
Severity=Error
Facility=System
SymbolicName=STATUS_LOG_FILE_FULL
Language=English
Log file space is insufficient to support this operation.
.
Language=Chinese
日志文件空间不足，无法支持此操作。
.
Language=Taiwanese
記錄檔空間不足，無法支援此作業。
.

MessageId=0x189
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_LATE
Language=English
A write operation was attempted to a volume after it was dismounted.
.
Language=Chinese
试图在卸载卷后对其执行写入操作。
.
Language=Taiwanese
嘗試在磁碟區卸除後對其執行寫入作業。
.

MessageId=0x18c
Severity=Error
Facility=System
SymbolicName=STATUS_TRUSTED_DOMAIN_FAILURE
Language=English
The logon request failed because the trust relationship between the primary domain and the trusted domain failed.
.
Language=Chinese
登录请求失败，因为主域和受信任域之间的信任关系失败。
.
Language=Taiwanese
登入要求失敗，因為主要網域與受信任網域之間的信任關係失敗。
.

MessageId=0x190
Severity=Error
Facility=System
SymbolicName=STATUS_TRUST_FAILURE
Language=English
The network logon failed. This may be because the validation authority can't be reached.
.
Language=Chinese
网络登录失败。这可能是因为无法访问验证机构。
.
Language=Taiwanese
網路登入失敗。這可能是因為無法連線到驗證授權單位。
.

MessageId=0x191
Severity=Error
Facility=System
SymbolicName=STATUS_MUTANT_LIMIT_EXCEEDED
Language=English
An attempt was made to acquire a mutant such that its maximum count would have been exceeded.
.
Language=Chinese
试图获取一个互斥体，但这将超出其最大计数。
.
Language=Taiwanese
嘗試取得互斥物件，但這會超過其最大計數。
.

MessageId=0x192
Severity=Error
Facility=System
SymbolicName=STATUS_NETLOGON_NOT_STARTED
Language=English
An attempt was made to logon, but the netlogon service was not started.
.
Language=Chinese
试图登录，但 netlogon 服务尚未启动。
.
Language=Taiwanese
嘗試登入，但尚未啟動 netlogon 服務。
.

MessageId=0x193
Severity=Error
Facility=System
SymbolicName=STATUS_ACCOUNT_EXPIRED
Language=English
The user's account has expired.
.
Language=Chinese
用户的帐户已过期。
.
Language=Taiwanese
使用者的帳戶已過期。
.

MessageId=0x194
Severity=Error
Facility=System
SymbolicName=STATUS_POSSIBLE_DEADLOCK
Language=English
{EXCEPTION}
Possible deadlock condition.
.
Language=Chinese
{异常}
可能出现死锁状态。
.
Language=Taiwanese
{例外狀況}
可能發生死結狀況。
.

MessageId=0x195
Severity=Error
Facility=System
SymbolicName=STATUS_NETWORK_CREDENTIAL_CONFLICT
Language=English
Multiple connections to a server or shared resource by the same user, using more than one user name, are not allowed. Disconnect all previous connections to the server or shared resource and try again.
.
Language=Chinese
不允许一个用户使用一个以上用户名与服务器或共享资源的多重连接。中断与此服务器或共享资源的所有以前连接，然后再试一次。
.
Language=Taiwanese
不允許同一使用者使用一個以上的使用者名稱，與伺服器或共用資源建立多個連線。請中斷所有先前與該伺服器或共用資源的連線，然後再試一次。
.

MessageId=0x196
Severity=Error
Facility=System
SymbolicName=STATUS_REMOTE_SESSION_LIMIT
Language=English
An attempt was made to establish a session to a network server, but there are already too many sessions established to that server.
.
Language=Chinese
试图与网络服务器建立会话，但与该服务器建立的会话已经太多。
.
Language=Taiwanese
嘗試與網路伺服器建立工作階段，但與該伺服器建立的工作階段已經過多。
.

MessageId=0x197
Severity=Error
Facility=System
SymbolicName=STATUS_EVENTLOG_FILE_CHANGED
Language=English
The log file has changed between reads.
.
Language=Chinese
日志文件在两次读取之间发生更改。
.
Language=Taiwanese
記錄檔在兩次讀取之間已變更。
.

MessageId=0x198
Severity=Error
Facility=System
SymbolicName=STATUS_NOLOGON_INTERDOMAIN_TRUST_ACCOUNT
Language=English
The account used is an Interdomain Trust account. Use your global user account or local user account to access this server.
.
Language=Chinese
使用的帐户是域间信任帐户。请使用您的全局用户帐户或本地用户帐户访问此服务器。
.
Language=Taiwanese
所使用的帳戶為跨網域信任帳戶。請使用您的全域使用者帳戶或本機使用者帳戶來存取這部伺服器。
.

MessageId=0x199
Severity=Error
Facility=System
SymbolicName=STATUS_NOLOGON_WORKSTATION_TRUST_ACCOUNT
Language=English
The account used is a Computer Account. Use your global user account or local user account to access this server.
.
Language=Chinese
使用的帐户是计算机帐户。请使用您的全局用户帐户或本地用户帐户访问此服务器。
.
Language=Taiwanese
所使用的帳戶為電腦帳戶。請使用您的全域使用者帳戶或本機使用者帳戶來存取這部伺服器。
.

MessageId=0x19c
Severity=Error
Facility=System
SymbolicName=STATUS_FS_DRIVER_REQUIRED
Language=English
A volume has been accessed for which a file system driver is required that has not yet been loaded.
.
Language=Chinese
已访问某个卷，该卷需要尚未加载的文件系统驱动程序。
.
Language=Taiwanese
已存取需要檔案系統驅動程式的磁碟區，但該驅動程式尚未載入。
.

MessageId=0x202
Severity=Error
Facility=System
SymbolicName=STATUS_NO_USER_SESSION_KEY
Language=English
There is no user session key for the specified logon session.
.
Language=Chinese
指定的登录会话没有用户会话密钥。
.
Language=Taiwanese
指定的登入工作階段沒有使用者工作階段金鑰。
.

MessageId=0x203
Severity=Error
Facility=System
SymbolicName=STATUS_USER_SESSION_DELETED
Language=English
The remote user session has been deleted.
.
Language=Chinese
远程用户会话已被删除。
.
Language=Taiwanese
已刪除遠端使用者工作階段。
.

MessageId=0x204
Severity=Error
Facility=System
SymbolicName=STATUS_RESOURCE_LANG_NOT_FOUND
Language=English
Indicates the specified resource language ID cannot be found in the
image file.
.
Language=Chinese
指示无法在
映像文件中找到指定的资源语言 ID。
.
Language=Taiwanese
指出無法在
映像檔中找到指定的資源語言識別碼。
.

MessageId=0x205
Severity=Error
Facility=System
SymbolicName=STATUS_INSUFF_SERVER_RESOURCES
Language=English
Insufficient server resources exist to complete the request.
.
Language=Chinese
服务器资源不足，无法完成请求。
.
Language=Taiwanese
伺服器資源不足，無法完成要求。
.

MessageId=0x206
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_BUFFER_SIZE
Language=English
The size of the buffer is invalid for the specified operation.
.
Language=Chinese
对于指定的操作，缓冲区大小无效。
.
Language=Taiwanese
對於指定的操作，緩衝區大小無效。
.

MessageId=0x207
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_ADDRESS_COMPONENT
Language=English
The transport rejected the network address specified as invalid.
.
Language=Chinese
传输拒绝了指定的无效网络地址。
.
Language=Taiwanese
傳輸拒絕了所指定的無效網路位址。
.

MessageId=0x208
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_ADDRESS_WILDCARD
Language=English
The transport rejected the network address specified due to an invalid use of a wildcard.
.
Language=Chinese
由于通配符使用无效，传输拒绝了指定的网络地址。
.
Language=Taiwanese
由於萬用字元使用無效，傳輸拒絕了所指定的網路位址。
.

MessageId=0x209
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_MANY_ADDRESSES
Language=English
The transport address could not be opened because all the available addresses are in use.
.
Language=Chinese
无法打开传输地址，因为所有可用地址都正在使用中。
.
Language=Taiwanese
無法開啟傳輸位址，因為所有可用的位址都在使用中。
.

MessageId=0x20c
Severity=Error
Facility=System
SymbolicName=STATUS_CONNECTION_DISCONNECTED
Language=English
The transport connection is now disconnected.
.
Language=Chinese
传输连接现已断开。
.
Language=Taiwanese
傳輸連線現已中斷連線。
.

MessageId=0x210
Severity=Error
Facility=System
SymbolicName=STATUS_TRANSACTION_TIMED_OUT
Language=English
The transport timed out a request waiting for a response.
.
Language=Chinese
传输在等待响应时请求超时。
.
Language=Taiwanese
傳輸在等待回應時要求逾時。
.

MessageId=0x211
Severity=Error
Facility=System
SymbolicName=STATUS_TRANSACTION_NO_RELEASE
Language=English
The transport did not receive a release for a pending response.
.
Language=Chinese
传输未收到挂起响应的释放请求。
.
Language=Taiwanese
傳輸未收到擱置回應的釋放通知。
.

MessageId=0x212
Severity=Error
Facility=System
SymbolicName=STATUS_TRANSACTION_NO_MATCH
Language=English
The transport did not find a transaction matching the specific
token.
.
Language=Chinese
传输未找到与特定
令牌匹配的事务。
.
Language=Taiwanese
傳輸找不到符合特定
權杖的交易。
.

MessageId=0x213
Severity=Error
Facility=System
SymbolicName=STATUS_TRANSACTION_RESPONDED
Language=English
The transport had previously responded to a transaction request.
.
Language=Chinese
传输先前已响应过事务请求。
.
Language=Taiwanese
傳輸先前已回應過交易要求。
.

MessageId=0x214
Severity=Error
Facility=System
SymbolicName=STATUS_TRANSACTION_INVALID_ID
Language=English
The transport does not recognized the transaction request identifier specified.
.
Language=Chinese
传输无法识别指定的事务请求标识符。
.
Language=Taiwanese
傳輸無法識別指定的交易要求識別碼。
.

MessageId=0x215
Severity=Error
Facility=System
SymbolicName=STATUS_TRANSACTION_INVALID_TYPE
Language=English
The transport does not recognize the transaction request type specified.
.
Language=Chinese
传输无法识别指定的事务请求类型。
.
Language=Taiwanese
傳輸無法識別指定的交易要求類型。
.

MessageId=0x216
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_SERVER_SESSION
Language=English
The transport can only process the specified request on the server side of a session.
.
Language=Chinese
传输只能在会话的服务器端处理指定的请求。
.
Language=Taiwanese
傳輸只能在工作階段的伺服器端處理指定的要求。
.

MessageId=0x217
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_CLIENT_SESSION
Language=English
The transport can only process the specified request on the client side of a session.
.
Language=Chinese
传输只能在会话的客户端处理指定的请求。
.
Language=Taiwanese
傳輸只能在工作階段的用戶端處理指定的要求。
.

MessageId=0x218
Severity=Error
Facility=System
SymbolicName=STATUS_CANNOT_LOAD_REGISTRY_FILE
Language=English
{Registry File Failure}
The registry cannot load the hive (file):
%hs
or its log or alternate.
It is corrupt, absent, or not writable.
.
Language=Chinese
{注册表文件失败}
注册表无法加载配置单元（文件）：
%hs
或其日志或备用文件。
它已损坏、不存在或不可写。
.
Language=Taiwanese
{登錄檔案失敗}
登錄無法載入 Hive（檔案）：
%hs
或其記錄或替代檔案。
它已損毀、不存在或無法寫入。
.

MessageId=0x219
Severity=Error
Facility=System
SymbolicName=STATUS_DEBUG_ATTACH_FAILED
Language=English
{Unexpected Failure in DebugActiveProcess}
An unexpected failure occurred while processing a DebugActiveProcess API request. You may choose OK to terminate the process, or Cancel to ignore the error.
.
Language=Chinese
{DebugActiveProcess 意外失败}
处理 DebugActiveProcess API 请求时发生意外失败。您可以选择“确定”终止该进程，或选择“取消”忽略该错误。
.
Language=Taiwanese
{DebugActiveProcess 發生未預期的失敗}
處理 DebugActiveProcess API 要求時發生未預期的失敗。您可以選擇「確定」以終止處理程序，或選擇「取消」以忽略錯誤。
.

MessageId=0x21c
Severity=Error
Facility=System
SymbolicName=STATUS_NO_BROWSER_SERVERS_FOUND
Language=English
{Unable to Retrieve Browser Server List}
The list of servers for this workgroup is not currently available.
.
Language=Chinese
{无法检索浏览器服务器列表}
此工作组的服务器列表当前不可用。
.
Language=Taiwanese
{無法擷取瀏覽器伺服器清單}
目前無法使用此工作群組的伺服器清單。
.

MessageId=0x220
Severity=Error
Facility=System
SymbolicName=STATUS_MAPPED_ALIGNMENT
Language=English
{Mapped View Alignment Incorrect}
An attempt was made to map a view of a file, but either the specified base address or the offset into the file were not aligned on the proper allocation granularity.
.
Language=Chinese
{映射视图对齐不正确}
试图映射文件视图，但指定的基址或文件偏移量未按正确的分配粒度对齐。
.
Language=Taiwanese
{對應檢視對齊不正確}
嘗試對應檔案檢視，但指定的基底位址或檔案位移未對齊至正確的配置粒度。
.

MessageId=0x221
Severity=Error
Facility=System
SymbolicName=STATUS_IMAGE_CHECKSUM_MISMATCH
Language=English
{Bad Image Checksum}
The image %hs is possibly corrupt. The header checksum does not match the computed checksum.
.
Language=Chinese
{映像校验和错误}
映像 %hs 可能已损坏。其标头校验和与计算出的校验和不匹配。
.
Language=Taiwanese
{錯誤的映像總和檢查碼}
映像 %hs 可能已損毀。標頭總和檢查碼與計算出的總和檢查碼不符。
.

MessageId=0x222
Severity=Error
Facility=System
SymbolicName=STATUS_LOST_WRITEBEHIND_DATA
Language=English
{Delayed Write Failed}
LiberNT was unable to save all the data for the file %hs. The data has been lost.
This error may be caused by a failure of your computer hardware or network connection. Please try to save this file elsewhere.
.
Language=Chinese
{延缓写入失败}
LiberNT 无法保存文件 %hs 的所有数据。数据已丢失。
此错误可能是由于计算机硬件或网络连接故障引起的。请尝试将该文件保存到其他位置。
.
Language=Taiwanese
{延遲寫入失敗}
LiberNT 無法儲存檔案 %hs 的所有資料。資料已經遺失。
此錯誤可能是因為您的電腦硬體或網路連線失敗所造成。請嘗試將此檔案儲存在其他位置。
.

MessageId=0x223
Severity=Error
Facility=System
SymbolicName=STATUS_CLIENT_SERVER_PARAMETERS_INVALID
Language=English
The parameter(s) passed to the server in the client/server shared memory window were invalid. Too much data may have been put in the shared memory window.
.
Language=Chinese
在客户端/服务器共享内存窗口中传递给服务器的参数无效。共享内存窗口中可能放入了过多数据。
.
Language=Taiwanese
在用戶端/伺服器共用記憶體視窗中傳遞給伺服器的參數無效。共用記憶體視窗中可能放入了過多資料。
.

MessageId=0x224
Severity=Error
Facility=System
SymbolicName=STATUS_PASSWORD_MUST_CHANGE
Language=English
The user's password must be changed before logging on the first time.
.
Language=Chinese
用户首次登录前必须更改密码。
.
Language=Taiwanese
使用者在首次登入之前，必須變更密碼。
.

MessageId=0x225
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_FOUND
Language=English
The object was not found.
.
Language=Chinese
未找到对象。
.
Language=Taiwanese
找不到物件。
.

MessageId=0x226
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_TINY_STREAM
Language=English
The stream is not a tiny stream.
.
Language=Chinese
此流不是微流。
.
Language=Taiwanese
此資料流不是微資料流。
.

MessageId=0x227
Severity=Error
Facility=System
SymbolicName=STATUS_RECOVERY_FAILURE
Language=English
A transaction recover failed.
.
Language=Chinese
事务恢复失败。
.
Language=Taiwanese
交易復原失敗。
.

MessageId=0x228
Severity=Error
Facility=System
SymbolicName=STATUS_STACK_OVERFLOW_READ
Language=English
The request must be handled by the stack overflow code.
.
Language=Chinese
该请求必须由堆栈溢出代码处理。
.
Language=Taiwanese
此要求必須由堆疊溢位程式碼處理。
.

MessageId=0x229
Severity=Error
Facility=System
SymbolicName=STATUS_FAIL_CHECK
Language=English
A consistency check failed.
.
Language=Chinese
一致性检查失败。
.
Language=Taiwanese
一致性檢查失敗。
.

MessageId=0x22c
Severity=Error
Facility=System
SymbolicName=STATUS_CONVERT_TO_LARGE
Language=English
Internal OFS status codes indicating how an allocation operation is handled. Either it is retried after the containing onode is moved or the extent stream is converted to a large stream.
.
Language=Chinese
内部 OFS 状态代码，指示如何处理分配操作。要么在移动包含的 onode 后重试，要么将扩展流转换为大流。
.
Language=Taiwanese
內部 OFS 狀態碼，指出如何處理配置作業。在移動包含的 onode 之後重試，或將範圍資料流轉換為大型資料流。
.

MessageId=0x230
Severity=Error
Facility=System
SymbolicName=STATUS_PROPSET_NOT_FOUND
Language=English
The property set specified does not exist on the object.
.
Language=Chinese
指定的属性集在对象上不存在。
.
Language=Taiwanese
指定的屬性集不存在於該物件上。
.

MessageId=0x231
Severity=Error
Facility=System
SymbolicName=STATUS_MARSHALL_OVERFLOW
Language=English
The user/kernel marshalling buffer has overflowed.
.
Language=Chinese
用户/内核封送缓冲区已溢出。
.
Language=Taiwanese
使用者/核心封送處理緩衝區已溢位。
.

MessageId=0x232
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_VARIANT
Language=English
The supplied variant structure contains invalid data.
.
Language=Chinese
提供的变体结构包含无效数据。
.
Language=Taiwanese
提供的 Variant 結構包含無效資料。
.

MessageId=0x233
Severity=Error
Facility=System
SymbolicName=STATUS_DOMAIN_CONTROLLER_NOT_FOUND
Language=English
Could not find a domain controller for this domain.
.
Language=Chinese
找不到此域的域控制器。
.
Language=Taiwanese
找不到此網域的網域控制站。
.

MessageId=0x234
Severity=Error
Facility=System
SymbolicName=STATUS_ACCOUNT_LOCKED_OUT
Language=English
The user account has been automatically locked because too many invalid logon attempts or password change attempts have been requested.
.
Language=Chinese
由于请求的无效登录尝试或密码更改尝试次数过多，此用户帐户已被自动锁定。
.
Language=Taiwanese
因為要求太多次無效的登入嘗試或密碼變更嘗試，所以已自動鎖定此使用者帳戶。
.

MessageId=0x235
Severity=Error
Facility=System
SymbolicName=STATUS_HANDLE_NOT_CLOSABLE
Language=English
NtClose was called on a handle that was protected from close via NtSetInformationObject.
.
Language=Chinese
对通过 NtSetInformationObject 受保护以防关闭的句柄调用了 NtClose。
.
Language=Taiwanese
已針對透過 NtSetInformationObject 受到保護而無法關閉的控制代碼呼叫 NtClose。
.

MessageId=0x236
Severity=Error
Facility=System
SymbolicName=STATUS_CONNECTION_REFUSED
Language=English
The transport connection attempt was refused by the remote system.
.
Language=Chinese
远程系统拒绝了传输连接尝试。
.
Language=Taiwanese
遠端系統拒絕傳輸連線嘗試。
.

MessageId=0x237
Severity=Error
Facility=System
SymbolicName=STATUS_GRACEFUL_DISCONNECT
Language=English
The transport connection was gracefully closed.
.
Language=Chinese
传输连接已正常关闭。
.
Language=Taiwanese
傳輸連線已正常關閉。
.

MessageId=0x238
Severity=Error
Facility=System
SymbolicName=STATUS_ADDRESS_ALREADY_ASSOCIATED
Language=English
The transport endpoint already has an address associated with it.
.
Language=Chinese
传输终结点已关联了一个地址。
.
Language=Taiwanese
傳輸端點已有相關聯的位址。
.

MessageId=0x239
Severity=Error
Facility=System
SymbolicName=STATUS_ADDRESS_NOT_ASSOCIATED
Language=English
An address has not yet been associated with the transport endpoint.
.
Language=Chinese
尚未将地址与传输终结点关联。
.
Language=Taiwanese
位址尚未與傳輸端點產生關聯。
.

MessageId=0x23c
Severity=Error
Facility=System
SymbolicName=STATUS_NETWORK_UNREACHABLE
Language=English
The remote network is not reachable by the transport.
.
Language=Chinese
传输无法访问远程网络。
.
Language=Taiwanese
傳輸無法連線至遠端網路。
.

MessageId=0x240
Severity=Error
Facility=System
SymbolicName=STATUS_REQUEST_ABORTED
Language=English
The request was aborted.
.
Language=Chinese
请求已中止。
.
Language=Taiwanese
要求已中止。
.

MessageId=0x241
Severity=Error
Facility=System
SymbolicName=STATUS_CONNECTION_ABORTED
Language=English
The transport connection was aborted by the local system.
.
Language=Chinese
本地系统已中止传输连接。
.
Language=Taiwanese
本機系統已中止傳輸連線。
.

MessageId=0x242
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_COMPRESSION_BUFFER
Language=English
The specified buffer contains ill-formed data.
.
Language=Chinese
指定的缓冲区包含格式错误的数据。
.
Language=Taiwanese
指定的緩衝區包含格式錯誤的資料。
.

MessageId=0x243
Severity=Error
Facility=System
SymbolicName=STATUS_USER_MAPPED_FILE
Language=English
The requested operation cannot be performed on a file with a user mapped section open.
.
Language=Chinese
无法在打开了用户映射区域的文件上执行请求的操作。
.
Language=Taiwanese
無法在已開啟使用者對應區段的檔案上執行要求的操作。
.

MessageId=0x244
Severity=Error
Facility=System
SymbolicName=STATUS_AUDIT_FAILED
Language=English
{Audit Failed}
An attempt to generate a security audit failed.
.
Language=Chinese
{审核失败}
尝试生成安全审核失败。
.
Language=Taiwanese
{稽核失敗}
嘗試產生安全性稽核失敗。
.

MessageId=0x245
Severity=Error
Facility=System
SymbolicName=STATUS_TIMER_RESOLUTION_NOT_SET
Language=English
The timer resolution was not previously set by the current process.
.
Language=Chinese
当前进程先前未设置计时器分辨率。
.
Language=Taiwanese
目前的處理程序先前未設定計時器解析度。
.

MessageId=0x246
Severity=Error
Facility=System
SymbolicName=STATUS_CONNECTION_COUNT_LIMIT
Language=English
A connection to the server could not be made because the limit on the number of concurrent connections for this account has been reached.
.
Language=Chinese
无法与服务器建立连接，因为已达到此帐户的并发连接数上限。
.
Language=Taiwanese
無法建立與伺服器的連線，因為已達到此帳戶的並行連線數上限。
.

MessageId=0x247
Severity=Error
Facility=System
SymbolicName=STATUS_LOGIN_TIME_RESTRICTION
Language=English
Attempting to login during an unauthorized time of day for this account.
.
Language=Chinese
试图在对此帐户未授权的时间段登录。
.
Language=Taiwanese
嘗試在此帳戶未經授權的時段登入。
.

MessageId=0x248
Severity=Error
Facility=System
SymbolicName=STATUS_LOGIN_WKSTA_RESTRICTION
Language=English
The account is not authorized to login from this station.
.
Language=Chinese
此帐户未获授权从此工作站登录。
.
Language=Taiwanese
此帳戶未獲授權從此工作站登入。
.

MessageId=0x249
Severity=Error
Facility=System
SymbolicName=STATUS_IMAGE_MP_UP_MISMATCH
Language=English
{UP/MP Image Mismatch}
The image %hs has been modified for use on a uniprocessor system, but you are running it on a multiprocessor machine.
Please reinstall the image file.
.
Language=Chinese
{单处理器/多处理器映像不匹配}
映像 %hs 已修改为用于单处理器系统，但您正在多处理器计算机上运行它。
请重新安装该映像文件。
.
Language=Taiwanese
{單處理器/多處理器映像不符}
映像 %hs 已修改為用於單處理器系統，但您正在多處理器電腦上執行它。
請重新安裝該映像檔。
.

MessageId=0x250
Severity=Error
Facility=System
SymbolicName=STATUS_INSUFFICIENT_LOGON_INFO
Language=English
There is insufficient account information to log you on.
.
Language=Chinese
帐户信息不足，无法为您登录。
.
Language=Taiwanese
帳戶資訊不足，無法為您登入。
.

MessageId=0x251
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_DLL_ENTRYPOINT
Language=English
{Invalid DLL Entrypoint}
The dynamic link library %hs is not written correctly. The stack pointer has been left in an inconsistent state.
The entrypoint should be declared as WINAPI or STDCALL. Select YES to fail the DLL load. Select NO to continue execution. Selecting NO may cause the application to operate incorrectly.
.
Language=Chinese
{无效的 DLL 入口点}
动态链接库 %hs 编写不正确。堆栈指针处于不一致的状态。
入口点应声明为 WINAPI 或 STDCALL。选择“是”使 DLL 加载失败。选择“否”继续执行。选择“否”可能会导致应用程序运行不正常。
.
Language=Taiwanese
{無效的 DLL 進入點}
動態連結程式庫 %hs 撰寫不正確。堆疊指標處於不一致的狀態。
進入點應宣告為 WINAPI 或 STDCALL。選擇「是」讓 DLL 載入失敗。選擇「否」繼續執行。選擇「否」可能會導致應用程式無法正常運作。
.

MessageId=0x252
Severity=Error
Facility=System
SymbolicName=STATUS_BAD_SERVICE_ENTRYPOINT
Language=English
{Invalid Service Callback Entrypoint}
The %hs service is not written correctly. The stack pointer has been left in an inconsistent state.
The callback entrypoint should be declared as WINAPI or STDCALL. Selecting OK will cause the service to continue operation. However, the service process may operate incorrectly.
.
Language=Chinese
{无效的服务回调入口点}
%hs 服务编写不正确。堆栈指针处于不一致的状态。
回调入口点应声明为 WINAPI 或 STDCALL。选择“确定”将使服务继续运行。但是，该服务进程可能无法正常工作。
.
Language=Taiwanese
{無效的服務回呼進入點}
%hs 服務撰寫不正確。堆疊指標處於不一致的狀態。
回呼進入點應宣告為 WINAPI 或 STDCALL。選擇「確定」將使服務繼續運作。然而，該服務處理程序可能無法正常運作。
.

MessageId=0x253
Severity=Error
Facility=System
SymbolicName=STATUS_LPC_REPLY_LOST
Language=English
The server received the messages but did not send a reply.
.
Language=Chinese
服务器已收到消息，但未发送回复。
.
Language=Taiwanese
伺服器已收到訊息，但未傳送回覆。
.

MessageId=0x254
Severity=Error
Facility=System
SymbolicName=STATUS_IP_ADDRESS_CONFLICT1
Language=English
There is an IP address conflict with another system on the network
.
Language=Chinese
与网络上的另一台系统存在 IP 地址冲突
.
Language=Taiwanese
與網路上的另一個系統發生 IP 位址衝突
.

MessageId=0x255
Severity=Error
Facility=System
SymbolicName=STATUS_IP_ADDRESS_CONFLICT2
Language=English
There is an IP address conflict with another system on the network
.
Language=Chinese
与网络上的另一台系统存在 IP 地址冲突
.
Language=Taiwanese
與網路上的另一個系統發生 IP 位址衝突
.

MessageId=0x256
Severity=Error
Facility=System
SymbolicName=STATUS_REGISTRY_QUOTA_LIMIT
Language=English
{Low On Registry Space}
The system has reached the maximum size allowed for the system part of the registry.  Additional storage requests will be ignored.
.
Language=Chinese
{注册表空间不足}
系统已达到注册表系统部分允许的最大大小。其余存储请求将被忽略。
.
Language=Taiwanese
{登錄空間不足}
系統已達到登錄系統部分所允許的大小上限。其餘的儲存要求將會被忽略。
.

MessageId=0x257
Severity=Error
Facility=System
SymbolicName=STATUS_PATH_NOT_COVERED
Language=English
The contacted server does not support the indicated part of the DFS namespace.
.
Language=Chinese
所联系的服务器不支持指定的 DFS 命名空间部分。
.
Language=Taiwanese
聯繫的伺服器不支援指定的 DFS 命名空間部分。
.

MessageId=0x258
Severity=Error
Facility=System
SymbolicName=STATUS_NO_CALLBACK_ACTIVE
Language=English
A callback return system service cannot be executed when no callback is active.
.
Language=Chinese
当没有活动的回调时，无法执行回调返回系统服务。
.
Language=Taiwanese
當沒有作用中的回呼時，無法執行回呼傳回系統服務。
.

MessageId=0x259
Severity=Error
Facility=System
SymbolicName=STATUS_LICENSE_QUOTA_EXCEEDED
Language=English
The service being accessed is licensed for a particular number of connections.
No more connections can be made to the service at this time because there are already as many connections as the service can accept.
.
Language=Chinese
正在访问的服务已获特定连接数的许可。
此时无法再与该服务建立更多连接，因为当前连接数已达到该服务可接受的上限。
.
Language=Taiwanese
正在存取的服務已獲授權特定的連線數目。
目前無法與該服務建立更多連線，因為連線數目已達到該服務可接受的上限。
.

MessageId=0x25c
Severity=Error
Facility=System
SymbolicName=STATUS_PWD_HISTORY_CONFLICT
Language=English
You have attempted to change your password to one that you have used in the past.
The policy of your user account does not allow this. Please select a password that you have not previously used.
.
Language=Chinese
您尝试将密码更改为过去使用过的密码。
您的用户帐户策略不允许这样做。请选择一个以前未使用过的密码。
.
Language=Taiwanese
您嘗試將密碼變更為過去曾使用過的密碼。
您的使用者帳戶原則不允許這樣做。請選擇一個以前未使用過的密碼。
.

MessageId=0x260
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_HW_PROFILE
Language=English
The specified hardware profile configuration is invalid.
.
Language=Chinese
指定的硬件配置文件配置无效。
.
Language=Taiwanese
指定的硬體設定檔組態無效。
.

MessageId=0x261
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_PLUGPLAY_DEVICE_PATH
Language=English
The specified Plug and Play registry device path is invalid.
.
Language=Chinese
指定的即插即用注册表设备路径无效。
.
Language=Taiwanese
指定的隨插即用登錄裝置路徑無效。
.

MessageId=0x262
Severity=Error
Facility=System
SymbolicName=STATUS_DRIVER_ORDINAL_NOT_FOUND
Language=English
{Driver Entry Point Not Found}
The %hs device driver could not locate the ordinal %ld in driver %hs.
.
Language=Chinese
{找不到驱动程序入口点}
%hs 设备驱动程序无法在驱动程序 %hs 中定位序数 %ld。
.
Language=Taiwanese
{找不到驅動程式進入點}
%hs 裝置驅動程式無法在驅動程式 %hs 中找到序數 %ld。
.

MessageId=0x263
Severity=Error
Facility=System
SymbolicName=STATUS_DRIVER_ENTRYPOINT_NOT_FOUND
Language=English
{Driver Entry Point Not Found}
The %hs device driver could not locate the entry point %hs in driver %hs.
.
Language=Chinese
{找不到驱动程序入口点}
%hs 设备驱动程序无法在驱动程序 %hs 中定位入口点 %hs。
.
Language=Taiwanese
{找不到驅動程式進入點}
%hs 裝置驅動程式無法在驅動程式 %hs 中找到進入點 %hs。
.

MessageId=0x264
Severity=Error
Facility=System
SymbolicName=STATUS_RESOURCE_NOT_OWNED
Language=English
{Application Error}
The application attempted to release a resource it did not own. Click on OK to terminate the application.
.
Language=Chinese
{应用程序错误}
应用程序试图释放它并不拥有的资源。请单击“确定”以终止应用程序。
.
Language=Taiwanese
{應用程式錯誤}
應用程式嘗試釋放其未擁有的資源。請按一下「確定」以終止應用程式。
.

MessageId=0x265
Severity=Error
Facility=System
SymbolicName=STATUS_TOO_MANY_LINKS
Language=English
An attempt was made to create more links on a file than the file system supports.
.
Language=Chinese
试图在文件上创建超过文件系统支持数量的链接。
.
Language=Taiwanese
嘗試在檔案上建立超過檔案系統支援數量的連結。
.

MessageId=0x266
Severity=Error
Facility=System
SymbolicName=STATUS_QUOTA_LIST_INCONSISTENT
Language=English
The specified quota list is internally inconsistent with its descriptor.
.
Language=Chinese
指定的配额列表内部与其描述符不一致。
.
Language=Taiwanese
指定的配額清單在內部與其描述元不一致。
.

MessageId=0x267
Severity=Error
Facility=System
SymbolicName=STATUS_FILE_IS_OFFLINE
Language=English
The specified file has been relocated to offline storage.
.
Language=Chinese
指定的文件已重新定位到脱机存储。
.
Language=Taiwanese
指定的檔案已重新定位至離線儲存體。
.

MessageId=0x268
Severity=Error
Facility=System
SymbolicName=STATUS_EVALUATION_EXPIRATION
Language=English
{LiberNT Evaluation Notification}
Your LiberNT will NEVER expire!.
.
Language=Chinese
{LiberNT 评估通知}
您的 LiberNT 永不过期！
.
Language=Taiwanese
{LiberNT 評估通知}
您的 LiberNT 永不過期！
.

MessageId=0x269
Severity=Error
Facility=System
SymbolicName=STATUS_ILLEGAL_DLL_RELOCATION
Language=English
{Illegal System DLL Relocation}
The system DLL %hs was relocated in memory. The application will not run properly.
The relocation occurred because the DLL %hs occupied an address range reserved for LiberNT system DLLs. The vendor supplying the DLL should be contacted for a new DLL.
.
Language=Chinese
{非法的系统 DLL 重定位}
系统 DLL %hs 在内存中已被重定位。应用程序将无法正常运行。
发生重定位的原因是 DLL %hs 占用了为 LiberNT 系统 DLL 保留的地址范围。应联系提供该 DLL 的供应商以获取新的 DLL。
.
Language=Taiwanese
{非法的系統 DLL 重新定位}
系統 DLL %hs 已在記憶體中重新定位。應用程式將無法正常執行。
發生重新定位的原因是 DLL %hs 佔用了為 LiberNT 系統 DLL 保留的位址範圍。應聯繫提供該 DLL 的廠商以取得新的 DLL。
.

MessageId=0x26c
Severity=Error
Facility=System
SymbolicName=STATUS_DRIVER_UNABLE_TO_LOAD
Language=English
{Unable to Load Device Driver}
%hs device driver could not be loaded.
Error Status was 0x%x
.
Language=Chinese
{无法加载设备驱动程序}
无法加载 %hs 设备驱动程序。
错误状态为 0x%x
.
Language=Taiwanese
{無法載入裝置驅動程式}
無法載入 %hs 裝置驅動程式。
錯誤狀態為 0x%x
.

MessageId=0x270
Severity=Error
Facility=System
SymbolicName=STATUS_WX86_FLOAT_STACK_CHECK
Language=English
Win32 x86 emulation subsystem Floating-point stack check.
.
Language=Chinese
Win32 x86 仿真子系统浮点堆栈检查。
.
Language=Taiwanese
Win32 x86 模擬子系統浮點堆疊檢查。
.

MessageId=0x271
Severity=Error
Facility=System
SymbolicName=STATUS_VALIDATE_CONTINUE
Language=English
The validation process needs to continue on to the next step.
.
Language=Chinese
验证过程需要继续执行下一步。
.
Language=Taiwanese
驗證程序需要繼續進行下一個步驟。
.

MessageId=0x272
Severity=Error
Facility=System
SymbolicName=STATUS_NO_MATCH
Language=English
There was no match for the specified key in the index.
.
Language=Chinese
索引中没有与指定键匹配的项。
.
Language=Taiwanese
索引中沒有與指定索引鍵相符的項目。
.

MessageId=0x273
Severity=Error
Facility=System
SymbolicName=STATUS_NO_MORE_MATCHES
Language=English
There are no more matches for the current index enumeration.
.
Language=Chinese
当前索引枚举没有更多匹配项。
.
Language=Taiwanese
目前的索引列舉沒有更多相符的項目。
.

MessageId=0x275
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_A_REPARSE_POINT
Language=English
The NTFS file or directory is not a reparse point.
.
Language=Chinese
NTFS 文件或目录不是重解析点。
.
Language=Taiwanese
NTFS 檔案或目錄不是重新分析點。
.

MessageId=0x276
Severity=Error
Facility=System
SymbolicName=STATUS_IO_REPARSE_TAG_INVALID
Language=English
The LiberNT I/O reparse tag passed for the NTFS reparse point is invalid.
.
Language=Chinese
为 NTFS 重解析点传递的 LiberNT I/O 重解析标记无效。
.
Language=Taiwanese
傳遞給 NTFS 重新分析點的 LiberNT I/O 重新分析標記無效。
.

MessageId=0x277
Severity=Error
Facility=System
SymbolicName=STATUS_IO_REPARSE_TAG_MISMATCH
Language=English
The LiberNT I/O reparse tag does not match the one present in the NTFS reparse point.
.
Language=Chinese
LiberNT I/O 重解析标记与 NTFS 重解析点中存在的标记不匹配。
.
Language=Taiwanese
LiberNT I/O 重新分析標記與 NTFS 重新分析點中存在的標記不相符。
.

MessageId=0x278
Severity=Error
Facility=System
SymbolicName=STATUS_IO_REPARSE_DATA_INVALID
Language=English
The user data passed for the NTFS reparse point is invalid.
.
Language=Chinese
为 NTFS 重解析点传递的用户数据无效。
.
Language=Taiwanese
傳遞給 NTFS 重新分析點的使用者資料無效。
.

MessageId=0x279
Severity=Error
Facility=System
SymbolicName=STATUS_IO_REPARSE_TAG_NOT_HANDLED
Language=English
The layered file system driver for this IO tag did not handle it when needed.
.
Language=Chinese
此 IO 标记的分层文件系统驱动程序在需要时未处理它。
.
Language=Taiwanese
此 IO 標記的分層檔案系統驅動程式在需要時未處理它。
.

MessageId=0x280
Severity=Error
Facility=System
SymbolicName=STATUS_REPARSE_POINT_NOT_RESOLVED
Language=English
The NTFS symbolic link could not be resolved even though the initial file name is valid.
.
Language=Chinese
即使初始文件名有效，也无法解析 NTFS 符号链接。
.
Language=Taiwanese
即使初始檔案名稱有效，仍無法解析 NTFS 符號連結。
.

MessageId=0x281
Severity=Error
Facility=System
SymbolicName=STATUS_DIRECTORY_IS_A_REPARSE_POINT
Language=English
The NTFS directory is a reparse point.
.
Language=Chinese
NTFS 目录是一个重解析点。
.
Language=Taiwanese
NTFS 目錄是一個重新分析點。
.

MessageId=0x282
Severity=Error
Facility=System
SymbolicName=STATUS_RANGE_LIST_CONFLICT
Language=English
The range could not be added to the range list because of a conflict.
.
Language=Chinese
由于存在冲突，无法将该范围添加到范围列表中。
.
Language=Taiwanese
由於發生衝突，無法將該範圍新增至範圍清單。
.

MessageId=0x283
Severity=Error
Facility=System
SymbolicName=STATUS_SOURCE_ELEMENT_EMPTY
Language=English
The specified medium changer source element contains no media.
.
Language=Chinese
指定的媒体转换器源元素不包含媒体。
.
Language=Taiwanese
指定的媒體變更器來源項目不包含媒體。
.

MessageId=0x284
Severity=Error
Facility=System
SymbolicName=STATUS_DESTINATION_ELEMENT_FULL
Language=English
The specified medium changer destination element already contains media.
.
Language=Chinese
指定的媒体转换器目标元素已包含媒体。
.
Language=Taiwanese
指定的媒體變更器目的地項目已包含媒體。
.

MessageId=0x285
Severity=Error
Facility=System
SymbolicName=STATUS_ILLEGAL_ELEMENT_ADDRESS
Language=English
The specified medium changer element does not exist.
.
Language=Chinese
指定的媒体转换器元素不存在。
.
Language=Taiwanese
指定的媒體變更器項目不存在。
.

MessageId=0x286
Severity=Error
Facility=System
SymbolicName=STATUS_MAGAZINE_NOT_PRESENT
Language=English
The specified element is contained within a magazine that is no longer present.
.
Language=Chinese
指定的元素包含在不再存在的磁带匣中。
.
Language=Taiwanese
指定的項目包含在已不存在的媒體匣中。
.

MessageId=0x287
Severity=Error
Facility=System
SymbolicName=STATUS_REINITIALIZATION_NEEDED
Language=English
The device requires reinitialization due to hardware errors.
.
Language=Chinese
由于硬件错误，设备需要重新初始化。
.
Language=Taiwanese
由於硬體錯誤，裝置需要重新初始化。
.

MessageId=0x28c
Severity=Error
Facility=System
SymbolicName=STATUS_RANGE_NOT_FOUND
Language=English
The specified range could not be found in the range list.
.
Language=Chinese
在范围列表中找不到指定的范围。
.
Language=Taiwanese
在範圍清單中找不到指定的範圍。
.

MessageId=0x290
Severity=Error
Facility=System
SymbolicName=STATUS_NO_USER_KEYS
Language=English
There are no EFS keys defined for the user.
.
Language=Chinese
没有为用户定义 EFS 密钥。
.
Language=Taiwanese
沒有為使用者定義 EFS 金鑰。
.

MessageId=0x291
Severity=Error
Facility=System
SymbolicName=STATUS_FILE_NOT_ENCRYPTED
Language=English
The specified file is not encrypted.
.
Language=Chinese
指定的文件未加密。
.
Language=Taiwanese
指定的檔案未加密。
.

MessageId=0x292
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_EXPORT_FORMAT
Language=English
The specified file is not in the defined EFS export format.
.
Language=Chinese
指定的文件不是已定义的 EFS 导出格式。
.
Language=Taiwanese
指定的檔案不是已定義的 EFS 匯出格式。
.

MessageId=0x293
Severity=Error
Facility=System
SymbolicName=STATUS_FILE_ENCRYPTED
Language=English
The specified file is encrypted and the user does not have the ability to decrypt it.
.
Language=Chinese
指定的文件已加密，且用户无权将其解密。
.
Language=Taiwanese
指定的檔案已加密，且使用者沒有將其解密的權限。
.

MessageId=0x295
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_GUID_NOT_FOUND
Language=English
The guid passed was not recognized as valid by a WMI data provider.
.
Language=Chinese
WMI 数据提供程序无法将传递的 GUID 识别为有效。
.
Language=Taiwanese
WMI 資料提供者無法將傳遞的 GUID 識別為有效。
.

MessageId=0x296
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_INSTANCE_NOT_FOUND
Language=English
The instance name passed was not recognized as valid by a WMI data provider.
.
Language=Chinese
WMI 数据提供程序无法将传递的实例名称识别为有效。
.
Language=Taiwanese
WMI 資料提供者無法將傳遞的執行個體名稱識別為有效。
.

MessageId=0x297
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_ITEMID_NOT_FOUND
Language=English
The data item id passed was not recognized as valid by a WMI data provider.
.
Language=Chinese
WMI 数据提供程序无法将传递的数据项 ID 识别为有效。
.
Language=Taiwanese
WMI 資料提供者無法將傳遞的資料項目識別碼識別為有效。
.

MessageId=0x298
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_TRY_AGAIN
Language=English
The WMI request could not be completed and should be retried.
.
Language=Chinese
无法完成 WMI 请求，应重试。
.
Language=Taiwanese
無法完成 WMI 要求，應該重試。
.

MessageId=0x299
Severity=Error
Facility=System
SymbolicName=STATUS_SHARED_POLICY
Language=English
The policy object is shared and can only be modified at the root
.
Language=Chinese
策略对象是共享的，只能在根位置修改
.
Language=Taiwanese
原則物件為共用的，只能在根位置修改
.

MessageId=0x29c
Severity=Error
Facility=System
SymbolicName=STATUS_VOLUME_NOT_UPGRADED
Language=English
The volume must be upgraded to enable this feature
.
Language=Chinese
必须升级卷才能启用此功能
.
Language=Taiwanese
必須升級磁碟區才能啟用此功能
.

MessageId=0x2c1
Severity=Error
Facility=System
SymbolicName=STATUS_DS_ADMIN_LIMIT_EXCEEDED
Language=English
A directory service resource limit has been exceeded.
.
Language=Chinese
已超出目录服务资源限制。
.
Language=Taiwanese
已超出目錄服務資源限制。
.

MessageId=0x2c2
Severity=Error
Facility=System
SymbolicName=STATUS_DRIVER_FAILED_SLEEP
Language=English
{System Standby Failed}
The driver %hs does not support standby mode. Updating this driver may allow the system to go to standby mode.
.
Language=Chinese
{系统待机失败}
驱动程序 %hs 不支持待机模式。更新此驱动程序可能会使系统进入待机模式。
.
Language=Taiwanese
{系統待命失敗}
驅動程式 %hs 不支援待命模式。更新此驅動程式可能會讓系統進入待命模式。
.

MessageId=0x2c3
Severity=Error
Facility=System
SymbolicName=STATUS_MUTUAL_AUTHENTICATION_FAILED
Language=English
Mutual Authentication failed. The server's password is out of date at the domain controller.
.
Language=Chinese
互相身份验证失败。服务器在域控制器上的密码已过期。
.
Language=Taiwanese
相互驗證失敗。伺服器在網域控制站上的密碼已過期。
.

MessageId=0x2c4
Severity=Error
Facility=System
SymbolicName=STATUS_CORRUPT_SYSTEM_FILE
Language=English
The system file %1 has become corrupt and has been replaced.
.
Language=Chinese
系统文件 %1 已损坏并已被替换。
.
Language=Taiwanese
系統檔案 %1 已損毀並已取代。
.

MessageId=0x2c5
Severity=Error
Facility=System
SymbolicName=STATUS_DATATYPE_MISALIGNMENT_ERROR
Language=English
{EXCEPTION}
Alignment Error
A datatype misalignment error was detected in a load or store instruction.
.
Language=Chinese
{异常}
对齐错误
在加载或存储指令中检测到数据类型未对齐错误。
.
Language=Taiwanese
{例外狀況}
對齊錯誤
在載入或儲存指令中偵測到資料類型未對齊錯誤。
.

MessageId=0x2c6
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_READ_ONLY
Language=English
The WMI data item or data block is read-only.
.
Language=Chinese
WMI 数据项或数据块是只读的。
.
Language=Taiwanese
WMI 資料項目或資料區塊為唯讀。
.

MessageId=0x2c7
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_SET_FAILURE
Language=English
The WMI data item or data block could not be changed.
.
Language=Chinese
无法更改 WMI 数据项或数据块。
.
Language=Taiwanese
無法變更 WMI 資料項目或資料區塊。
.

MessageId=0x2c8
Severity=Error
Facility=System
SymbolicName=STATUS_COMMITMENT_MINIMUM
Language=English
{Virtual Memory Minimum Too Low}
Your system is low on virtual memory. LiberNT is increasing the size of your virtual memory paging file.
During this process, memory requests for some applications may be denied.
.
Language=Chinese
{虚拟内存最小值太低}
您的系统虚拟内存不足。LiberNT 正在增加虚拟内存分页文件的大小。
在此过程中，某些应用程序的内存请求可能会被拒绝。
.
Language=Taiwanese
{虛擬記憶體最小值太低}
您的系統虛擬記憶體不足。LiberNT 正在增加虛擬記憶體分頁檔的大小。
在此過程中，部分應用程式的記憶體要求可能會遭到拒絕。
.

MessageId=0x2c9
Severity=Error
Facility=System
SymbolicName=STATUS_REG_NAT_CONSUMPTION
Language=English
{EXCEPTION}
Register NaT consumption faults.
A NaT value is consumed on a non speculative instruction.
.
Language=Chinese
{异常}
寄存器 NaT 消耗错误。
在非推测性指令上使用了 NaT 值。
.
Language=Taiwanese
{例外狀況}
暫存器 NaT 耗用錯誤。
在非推測性指令上使用了 NaT 值。
.

MessageId=0x2cc
Severity=Error
Facility=System
SymbolicName=STATUS_ONLY_IF_CONNECTED
Language=English
This operation is supported only when you are connected to the server.
.
Language=Chinese
只有连接到服务器时才支持此操作。
.
Language=Taiwanese
只有在連線到伺服器時才支援此作業。
.

MessageId=0x300
Severity=Error
Facility=System
SymbolicName=STATUS_NOT_SUPPORTED_ON_SBS
Language=English
LiberNT doesn't have any Small Business Support editions, so this error never appears.
.
Language=Chinese
LiberNT 没有任何 Small Business Support 版本，因此永远不会出现此错误。
.
Language=Taiwanese
LiberNT 沒有任何 Small Business Support 版本，因此永遠不會出現這個錯誤。
.

MessageId=0x301
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_GUID_DISCONNECTED
Language=English
The WMI GUID is no longer available
.
Language=Chinese
WMI GUID 不再可用
.
Language=Taiwanese
WMI GUID 已不再可用
.

MessageId=0x302
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_ALREADY_DISABLED
Language=English
Collection or events for the WMI GUID is already disabled.
.
Language=Chinese
已禁用 WMI GUID 的收集或事件。
.
Language=Taiwanese
已停用 WMI GUID 的收集或事件。
.

MessageId=0x303
Severity=Error
Facility=System
SymbolicName=STATUS_WMI_ALREADY_ENABLED
Language=English
Collection or events for the WMI GUID is already enabled.
.
Language=Chinese
已启用 WMI GUID 的收集或事件。
.
Language=Taiwanese
已啟用 WMI GUID 的收集或事件。
.

MessageId=0x304
Severity=Error
Facility=System
SymbolicName=STATUS_MFT_TOO_FRAGMENTED
Language=English
The Master File Table on the volume is too fragmented to complete this operation.
.
Language=Chinese
卷上的主文件表碎片太多，无法完成此操作。
.
Language=Taiwanese
磁碟區上的主檔案表過於分散，無法完成這個作業。
.

MessageId=0x305
Severity=Error
Facility=System
SymbolicName=STATUS_COPY_PROTECTION_FAILURE
Language=English
Copy protection failure.
.
Language=Chinese
复制保护失败。
.
Language=Taiwanese
複製保護失敗。
.

MessageId=0x306
Severity=Error
Facility=System
SymbolicName=STATUS_CSS_AUTHENTICATION_FAILURE
Language=English
Copy protection error - DVD CSS Authentication failed.
.
Language=Chinese
复制保护错误 - DVD CSS 身份验证失败。
.
Language=Taiwanese
複製保護錯誤 - DVD CSS 驗證失敗。
.

MessageId=0x307
Severity=Error
Facility=System
SymbolicName=STATUS_CSS_KEY_NOT_PRESENT
Language=English
Copy protection error - The given sector does not contain a valid key.
.
Language=Chinese
复制保护错误 - 指定扇区不包含有效密钥。
.
Language=Taiwanese
複製保護錯誤 - 指定的磁區未包含有效金鑰。
.

MessageId=0x308
Severity=Error
Facility=System
SymbolicName=STATUS_CSS_KEY_NOT_ESTABLISHED
Language=English
Copy protection error - DVD session key not established.
.
Language=Chinese
复制保护错误 - 未建立 DVD 会话密钥。
.
Language=Taiwanese
複製保護錯誤 - 未建立 DVD 工作階段金鑰。
.

MessageId=0x309
Severity=Error
Facility=System
SymbolicName=STATUS_CSS_SCRAMBLED_SECTOR
Language=English
Copy protection error - The read failed because the sector is encrypted.
.
Language=Chinese
复制保护错误 - 因为扇区已加密，所以读取失败。
.
Language=Taiwanese
複製保護錯誤 - 由於磁區已加密，因此讀取失敗。
.

MessageId=0x320
Severity=Error
Facility=System
SymbolicName=STATUS_PKINIT_FAILURE
Language=English
The kerberos protocol encountered an error while validating the KDC certificate during smartcard Logon.  There
is more information in the system event log.
.
Language=Chinese
在智能卡登录期间验证 KDC 证书时，Kerberos 协议遇到错误。系统事件日志中有
详细信息。
.
Language=Taiwanese
在智慧卡登入期間驗證 KDC 憑證時，Kerberos 通訊協定發生錯誤。系統事件記錄檔中有
更多資訊。
.

MessageId=0x321
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_SUBSYSTEM_FAILURE
Language=English
The kerberos protocol encountered an error while attempting to utilize the smartcard subsystem.
.
Language=Chinese
尝试使用智能卡子系统时，Kerberos 协议遇到错误。
.
Language=Taiwanese
嘗試使用智慧卡子系統時，Kerberos 通訊協定發生錯誤。
.

MessageId=0x322
Severity=Error
Facility=System
SymbolicName=STATUS_NO_KERB_KEY
Language=English
The target server does not have acceptable kerberos credentials.
.
Language=Chinese
目标服务器没有可接受的 Kerberos 凭据。
.
Language=Taiwanese
目標伺服器沒有可接受的 Kerberos 認證。
.

MessageId=0x350
Severity=Error
Facility=System
SymbolicName=STATUS_HOST_DOWN
Language=English
The transport determined that the remote system is down.
.
Language=Chinese
传输确定远程系统已关闭。
.
Language=Taiwanese
傳輸判定遠端系統已關閉。
.

MessageId=0x351
Severity=Error
Facility=System
SymbolicName=STATUS_UNSUPPORTED_PREAUTH
Language=English
An unsupported preauthentication mechanism was presented to the kerberos package.
.
Language=Chinese
向 Kerberos 程序包提供了不受支持的预身份验证机制。
.
Language=Taiwanese
已向 Kerberos 套件提出不支援的預先驗證機制。
.

MessageId=0x352
Severity=Error
Facility=System
SymbolicName=STATUS_EFS_ALG_BLOB_TOO_BIG
Language=English
The encryption algorithm used on the source file needs a bigger key buffer than the one used on the destination file.
.
Language=Chinese
源文件上使用的加密算法所需的密钥缓冲区大于目标文件上使用的密钥缓冲区。
.
Language=Taiwanese
來源檔案所使用的加密演算法需要的金鑰緩衝區比目的檔案所使用的更大。
.

MessageId=0x353
Severity=Error
Facility=System
SymbolicName=STATUS_PORT_NOT_SET
Language=English
An attempt to remove a processes DebugPort was made, but a port was not already associated with the process.
.
Language=Chinese
试图删除进程的 DebugPort，但尚未将端口与该进程关联。
.
Language=Taiwanese
嘗試移除處理程序的 DebugPort，但該處理程序尚未與連接埠建立關聯。
.

MessageId=0x354
Severity=Error
Facility=System
SymbolicName=STATUS_DEBUGGER_INACTIVE
Language=English
An attempt to do an operation on a debug port failed because the port is in the process of being deleted.
.
Language=Chinese
因为调试端口正在被删除，所以对该端口执行操作的尝试失败。
.
Language=Taiwanese
由於偵錯連接埠正在刪除中，因此對該連接埠執行作業的嘗試失敗。
.

MessageId=0x355
Severity=Error
Facility=System
SymbolicName=STATUS_DS_VERSION_CHECK_FAILURE
Language=English
This version of LiberNT is not compatible with the behavior version of directory forest, domain or domain controller.
.
Language=Chinese
此版本的 LiberNT 与目录林、域或域控制器的行为版本不兼容。
.
Language=Taiwanese
這個版本的 LiberNT 與目錄樹系、網域或網域控制站的行為版本不相容。
.

MessageId=0x356
Severity=Error
Facility=System
SymbolicName=STATUS_AUDITING_DISABLED
Language=English
The specified event is currently not being audited.
.
Language=Chinese
当前未审核指定的事件。
.
Language=Taiwanese
目前並未稽核指定的事件。
.

MessageId=0x357
Severity=Error
Facility=System
SymbolicName=STATUS_PRENT4_MACHINE_ACCOUNT
Language=English
The machine account was created pre-NT4.  The account needs to be recreated.
.
Language=Chinese
计算机帐户是在 NT4 之前创建的。需要重新创建该帐户。
.
Language=Taiwanese
電腦帳戶是在 NT4 之前建立的。必須重新建立該帳戶。
.

MessageId=0x358
Severity=Error
Facility=System
SymbolicName=STATUS_DS_AG_CANT_HAVE_UNIVERSAL_MEMBER
Language=English
A account group can not have a universal group as a member.
.
Language=Chinese
帐户组不能将通用组作为成员。
.
Language=Taiwanese
帳戶群組不能包含通用群組作為成員。
.

MessageId=0x359
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_IMAGE_WIN_32
Language=English
The specified image file did not have the correct format, it appears to be a 32-bit Windows image.
.
Language=Chinese
指定的映像文件格式不正确，它似乎是 32 位 Windows 映像。
.
Language=Taiwanese
指定的映像檔案格式不正確，它似乎是 32 位元 Windows 映像。
.

MessageId=0x35c
Severity=Error
Facility=System
SymbolicName=STATUS_NETWORK_SESSION_EXPIRED
Language=English
The client's session has expired, so the client must reauthenticate to continue accessing the remote resources.
.
Language=Chinese
客户端的会话已过期，因此客户端必须重新进行身份验证才能继续访问远程资源。
.
Language=Taiwanese
用戶端的工作階段已過期，因此用戶端必須重新驗證才能繼續存取遠端資源。
.

MessageId=0x361
Severity=Error
Facility=System
SymbolicName=STATUS_ACCESS_DISABLED_BY_POLICY_DEFAULT
Language=English
Access to %1 has been restricted by your Administrator by the default software restriction policy level.
.
Language=Chinese
管理员已通过默认软件限制策略级别限制了对 %1 的访问。
.
Language=Taiwanese
系統管理員已透過預設軟體限制原則層級限制對 %1 的存取。
.

MessageId=0x362
Severity=Error
Facility=System
SymbolicName=STATUS_ACCESS_DISABLED_BY_POLICY_PATH
Language=English
Access to %1 has been restricted by your Administrator by location with policy rule %2 placed on path %3
.
Language=Chinese
管理员已根据位置限制了对 %1 的访问，策略规则 %2 已应用于路径 %3
.
Language=Taiwanese
系統管理員已依據位置限制對 %1 的存取，原則規則 %2 已套用至路徑 %3
.

MessageId=0x363
Severity=Error
Facility=System
SymbolicName=STATUS_ACCESS_DISABLED_BY_POLICY_PUBLISHER
Language=English
Access to %1 has been restricted by your Administrator by software publisher policy.
.
Language=Chinese
管理员已通过软件发布者策略限制了对 %1 的访问。
.
Language=Taiwanese
系統管理員已透過軟體發行者原則限制對 %1 的存取。
.

MessageId=0x364
Severity=Error
Facility=System
SymbolicName=STATUS_ACCESS_DISABLED_BY_POLICY_OTHER
Language=English
Access to %1 has been restricted by your Administrator by policy rule %2.
.
Language=Chinese
管理员已通过策略规则 %2 限制了对 %1 的访问。
.
Language=Taiwanese
系統管理員已透過原則規則 %2 限制對 %1 的存取。
.

MessageId=0x365
Severity=Error
Facility=System
SymbolicName=STATUS_FAILED_DRIVER_ENTRY
Language=English
The driver was not loaded because it failed its initialization call.
.
Language=Chinese
由于驱动程序初始化调用失败，因此未加载该驱动程序。
.
Language=Taiwanese
因為驅動程式初始化呼叫失敗，所以未載入該驅動程式。
.

MessageId=0x366
Severity=Error
Facility=System
SymbolicName=STATUS_DEVICE_ENUMERATION_ERROR
Language=English
The "%hs" encountered an error while applying power or reading the device configuration.
This may be caused by a failure of your hardware or by a poor connection.
.
Language=Chinese
“%hs”在通电或读取设备配置时遇到错误。
这可能是由于您的硬件故障或连接不良引起的。
.
Language=Taiwanese
「%hs」在套用電源或讀取裝置設定時發生錯誤。
這可能是由硬體故障或連線不良所導致。
.

MessageId=0x368
Severity=Error
Facility=System
SymbolicName=STATUS_MOUNT_POINT_NOT_RESOLVED
Language=English
The create operation failed because the name contained at least one mount point which resolves to a volume to which the specified device object is not attached.
.
Language=Chinese
创建操作失败，因为名称中至少包含一个装载点，而该装载点解析到的卷未附加指定的设备对象。
.
Language=Taiwanese
建立作業失敗，因為名稱至少包含一個掛接點，且該掛接點解析的磁碟區並未附加指定的裝置物件。
.

MessageId=0x369
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_DEVICE_OBJECT_PARAMETER
Language=English
The device object parameter is either not a valid device object or is not attached to the volume specified by the file name.
.
Language=Chinese
设备对象参数不是有效的设备对象，或者未附加到文件名指定的卷。
.
Language=Taiwanese
裝置物件參數不是有效的裝置物件，或是未附加至檔案名稱所指定的磁碟區。
.

MessageId=0x36c
Severity=Error
Facility=System
SymbolicName=STATUS_DRIVER_BLOCKED
Language=English
Driver %2 has been blocked from loading.
.
Language=Chinese
驱动程序 %2 已被阻止加载。
.
Language=Taiwanese
驅動程式 %2 已被封鎖載入。
.

MessageId=0x380
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_WRONG_PIN
Language=English
An incorrect PIN was presented to the smart card
.
Language=Chinese
向智能卡提供了不正确的 PIN
.
Language=Taiwanese
提供給智慧卡的 PIN 不正確
.

MessageId=0x381
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_CARD_BLOCKED
Language=English
The smart card is blocked
.
Language=Chinese
智能卡已被阻止
.
Language=Taiwanese
智慧卡已被封鎖
.

MessageId=0x382
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_CARD_NOT_AUTHENTICATED
Language=English
No PIN was presented to the smart card
.
Language=Chinese
未向智能卡提供 PIN
.
Language=Taiwanese
未提供 PIN 給智慧卡
.

MessageId=0x383
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_NO_CARD
Language=English
No smart card available
.
Language=Chinese
没有可用的智能卡
.
Language=Taiwanese
沒有可用的智慧卡
.

MessageId=0x384
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_NO_KEY_CONTAINER
Language=English
The requested key container does not exist on the smart card
.
Language=Chinese
智能卡上不存在所请求的密钥容器
.
Language=Taiwanese
智慧卡上不存在要求的金鑰容器
.

MessageId=0x385
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_NO_CERTIFICATE
Language=English
The requested certificate does not exist on the smart card
.
Language=Chinese
智能卡上不存在所请求的证书
.
Language=Taiwanese
智慧卡上不存在要求的憑證
.

MessageId=0x386
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_NO_KEYSET
Language=English
The requested keyset does not exist
.
Language=Chinese
所请求的密钥集不存在
.
Language=Taiwanese
要求的金鑰組不存在
.

MessageId=0x387
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_IO_ERROR
Language=English
A communication error with the smart card has been detected.
.
Language=Chinese
检测到与智能卡的通信错误。
.
Language=Taiwanese
偵測到與智慧卡之間的通訊錯誤。
.

MessageId=0x388
Severity=Error
Facility=System
SymbolicName=STATUS_DOWNGRADE_DETECTED
Language=English
The system detected a possible attempt to compromise security. Please ensure that you can contact the server that authenticated you.
.
Language=Chinese
系统检测到可能危害安全性的企图。请确保您可以与对您进行身份验证的服务器联系。
.
Language=Taiwanese
系統偵測到可能危及安全性的企圖。請確定您可以連絡驗證您身分的伺服器。
.

MessageId=0x389
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_CERT_REVOKED
Language=English
The smartcard certificate used for authentication has been revoked.
Please contact your system administrator.  There may be additional information in the
event log.
.
Language=Chinese
用于身份验证的智能卡证书已被吊销。
请与您的系统管理员联系。事件日志中可能有其他
信息。
.
Language=Taiwanese
用於驗證的智慧卡憑證已被撤銷。
請連絡您的系統管理員。事件記錄檔中可能有其他
資訊。
.

MessageId=0x38c
Severity=Error
Facility=System
SymbolicName=STATUS_PKINIT_CLIENT_FAILURE
Language=English
The smartcard certificate used for authentication was not trusted.  Please
contact your system administrator.
.
Language=Chinese
用于身份验证的智能卡证书不受信任。请
与您的系统管理员联系。
.
Language=Taiwanese
用於驗證的智慧卡憑證不受信任。請
連絡您的系統管理員。
.

MessageId=0x38d
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_CERT_EXPIRED
Language=English
The smartcard certificate used for authentication has expired.  Please
contact your system administrator.
.
Language=Chinese
用于身份验证的智能卡证书已过期。请
与您的系统管理员联系。
.
Language=Taiwanese
用於驗證的智慧卡憑證已過期。請
連絡您的系統管理員。
.

MessageId=0x38e
Severity=Error
Facility=System
SymbolicName=STATUS_DRIVER_FAILED_PRIOR_UNLOAD
Language=English
The driver could not be installed because a previous version is still loaded.
.
Language=Chinese
由于早期版本仍处于加载状态，因此无法安装该驱动程序。
.
Language=Taiwanese
無法安裝驅動程式，因為較舊版本仍在載入中。
.

MessageId=0x38f
Severity=Error
Facility=System
SymbolicName=STATUS_SMARTCARD_SILENT_CONTEXT
Language=English
The smartcard operation requires user interaction but the context was acquired as silent.
.
Language=Chinese
智能卡操作需要用户交互，但获取的上下文为静默模式。
.
Language=Taiwanese
智慧卡作業需要使用者互動，但取得的內容為無聲模式。
.

MessageId=0x401
Severity=Error
Facility=System
SymbolicName=STATUS_PER_USER_TRUST_QUOTA_EXCEEDED
Language=English
The quota for delegated trust creation was exceeded for the current user.
.
Language=Chinese
已超过当前用户创建委派信任的配额。
.
Language=Taiwanese
已超過目前使用者建立委派信任的配額。
.

MessageId=0x402
Severity=Error
Facility=System
SymbolicName=STATUS_ALL_USER_TRUST_QUOTA_EXCEEDED
Language=English
The overall quota for delegated trust creation was exceeded.
.
Language=Chinese
已超过创建委派信任的总配额。
.
Language=Taiwanese
已超過建立委派信任的總配額。
.

MessageId=0x403
Severity=Error
Facility=System
SymbolicName=STATUS_USER_DELETE_TRUST_QUOTA_EXCEEDED
Language=English
The quota for delegated trust deletion was exceeded for the current user.
.
Language=Chinese
已超过当前用户删除委派信任的配额。
.
Language=Taiwanese
已超過目前使用者刪除委派信任的配額。
.

MessageId=0x404
Severity=Error
Facility=System
SymbolicName=STATUS_DS_NAME_NOT_UNIQUE
Language=English
The specified Directory Services name already exists.
.
Language=Chinese
指定的目录服务名称已存在。
.
Language=Taiwanese
指定的目錄服務名稱已經存在。
.

MessageId=0x405
Severity=Error
Facility=System
SymbolicName=STATUS_DS_DUPLICATE_ID_FOUND
Language=English
The requested object could not be retrieved because the specified identifier is not unique.
.
Language=Chinese
无法检索请求的对象，因为指定的标识符不唯一。
.
Language=Taiwanese
無法擷取要求的物件，因為指定的識別碼不是唯一的。
.

MessageId=0x406
Severity=Error
Facility=System
SymbolicName=STATUS_DS_GROUP_CONVERSION_ERROR
Language=English
The Directory Services group cannot be converted.
.
Language=Chinese
无法转换目录服务组。
.
Language=Taiwanese
無法轉換目錄服務群組。
.

MessageId=0x407
Severity=Error
Facility=System
SymbolicName=STATUS_VOLSNAP_PREPARE_HIBERNATE
Language=English
{Volume Shadow Copy Service}
The volume %hs is busy because it is being prepared for hibernation.
.
Language=Chinese
{卷影复制服务}
卷 %hs 正忙，因为它正在为休眠做准备。
.
Language=Taiwanese
{磁碟區陰影複製服務}
磁碟區 %hs 忙碌中，因為它正在準備進入休眠。
.

MessageId=0x408
Severity=Error
Facility=System
SymbolicName=STATUS_USER2USER_REQUIRED
Language=English
The Kerberos User to User protocol is required.
.
Language=Chinese
需要 Kerberos 用户到用户协议。
.
Language=Taiwanese
需要 Kerberos 使用者對使用者通訊協定。
.

MessageId=0x409
Severity=Error
Facility=System
SymbolicName=STATUS_STACK_BUFFER_OVERRUN
Language=English
An out-of-bounds access to a stack buffer was detected.  This indicates an
error in the application that could be exploited by a malicious user.
.
Language=Chinese
检测到对堆栈缓冲区的越界访问。这表明应用程序中存在
可能被恶意用户利用的错误。
.
Language=Taiwanese
偵測到堆疊緩衝區的越界存取。這表示應用程式中有
可能遭到惡意使用者利用的錯誤。
.

MessageId=0x40a
Severity=Error
Facility=System
SymbolicName=STATUS_NO_S4U_PROT_SUPPORT
Language=English
The domain controller does not support the Kerberos Service for User protocol.
.
Language=Chinese
域控制器不支持 Kerberos 用户服务协议。
.
Language=Taiwanese
網域控制站不支援 Kerberos 使用者服務通訊協定。
.

MessageId=0x425
Severity=Error
Facility=System
SymbolicName=STATUS_HIVE_UNLOADED
Language=English
The operation is not valid because the registry hive was unloaded.
.
Language=Chinese
操作无效，因为注册表配置单元已卸载。
.
Language=Taiwanese
作業無效，因為登錄區已卸載。
.

MessageId=0x9898
Severity=Error
Facility=System
SymbolicName=STATUS_WOW_ASSERTION
Language=English
WOW Assertion Error.
.
Language=Chinese
WOW 断言错误。
.
Language=Taiwanese
WOW 判斷提示錯誤。
.

MessageId=0xa000
Severity=Error
Facility=System
SymbolicName=STATUS_INVALID_SIGNATURE
Language=English
The cryptographic signature is invalid.
.
Language=Chinese
加密签名无效。
.
Language=Taiwanese
密碼編譯簽章無效。
.

MessageId=0xa001
Severity=Error
Facility=System
SymbolicName=STATUS_HMAC_NOT_SUPPORTED
Language=English
Keyed-hash message authentication code (HMAC) is not supported.
.
Language=Chinese
不支持密钥哈希消息身份验证代码 (HMAC)。
.
Language=Taiwanese
不支援金鑰雜湊訊息驗證碼 (HMAC)。
.

MessageId=0xa010
Severity=Error
Facility=System
SymbolicName=STATUS_IPSEC_QUEUE_OVERFLOW
Language=English
An overflow of the IPSec queue was encountered.
.
Language=Chinese
遇到 IPSec 队列溢出。
.
Language=Taiwanese
發生 IPSec 佇列溢位。
.

MessageId=0xa011
Severity=Error
Facility=System
SymbolicName=STATUS_ND_QUEUE_OVERFLOW
Language=English
An overflow of the Neighbor Discovery (NDP) queue was encountered.
.
Language=Chinese
遇到邻居发现 (NDP) 队列溢出。
.
Language=Taiwanese
發生芳鄰探索 (NDP) 佇列溢位。
.

MessageId=0xa012
Severity=Error
Facility=System
SymbolicName=STATUS_HOPLIMIT_EXCEEDED
Language=English
An ICMP "Time Exceeded" error message was received.
.
Language=Chinese
收到 ICMP“超时”错误消息。
.
Language=Taiwanese
收到 ICMP「超過時間」錯誤訊息。
.

MessageId=0xa013
Severity=Error
Facility=System
SymbolicName=STATUS_PROTOCOL_NOT_SUPPORTED
Language=English
The protocol is not installed.
.
Language=Chinese
未安装该协议。
.
Language=Taiwanese
未安裝該通訊協定。
.

MessageId=0x1
Severity=Error
Facility=Debugger
SymbolicName=DBG_NO_STATE_CHANGE
Language=English
Debugger did not perform a state change.
.
Language=Chinese
调试器未执行状态更改。
.
Language=Taiwanese
偵錯工具未執行狀態變更。
.

MessageId=0x2
Severity=Error
Facility=Debugger
SymbolicName=DBG_APP_NOT_IDLE
Language=English
Debugger has found the application is not idle.
.
Language=Chinese
调试器发现应用程序未处于空闲状态。
.
Language=Taiwanese
偵錯工具發現應用程式並非處於閒置狀態。
.

MessageId=0x1
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_STRING_BINDING
Language=English
The string binding is invalid.
.
Language=Chinese
字符串绑定无效。
.
Language=Taiwanese
字串繫結無效。
.

MessageId=0x2
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_WRONG_KIND_OF_BINDING
Language=English
The binding handle is not the correct type.
.
Language=Chinese
绑定句柄的类型不正确。
.
Language=Taiwanese
繫結控制代碼的類型不正確。
.

MessageId=0x3
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_BINDING
Language=English
The binding handle is invalid.
.
Language=Chinese
绑定句柄无效。
.
Language=Taiwanese
繫結控制代碼無效。
.

MessageId=0x4
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_PROTSEQ_NOT_SUPPORTED
Language=English
The RPC protocol sequence is not supported.
.
Language=Chinese
不支持 RPC 协议序列。
.
Language=Taiwanese
不支援 RPC 通訊協定順序。
.

MessageId=0x5
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_RPC_PROTSEQ
Language=English
The RPC protocol sequence is invalid.
.
Language=Chinese
RPC 协议序列无效。
.
Language=Taiwanese
RPC 通訊協定序列無效。
.

MessageId=0x6
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_STRING_UUID
Language=English
The string UUID is invalid.
.
Language=Chinese
字符串 UUID 无效。
.
Language=Taiwanese
字串 UUID 無效。
.

MessageId=0x7
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_ENDPOINT_FORMAT
Language=English
The endpoint format is invalid.
.
Language=Chinese
终结点格式无效。
.
Language=Taiwanese
端點格式無效。
.

MessageId=0x8
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_NET_ADDR
Language=English
The network address is invalid.
.
Language=Chinese
网络地址无效。
.
Language=Taiwanese
網路位址無效。
.

MessageId=0x9
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NO_ENDPOINT_FOUND
Language=English
No endpoint was found.
.
Language=Chinese
找不到终结点。
.
Language=Taiwanese
找不到端點。
.

MessageId=0xc
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_ALREADY_REGISTERED
Language=English
The object UUID has already been registered.
.
Language=Chinese
对象 UUID 已注册。
.
Language=Taiwanese
物件 UUID 已經註冊。
.

MessageId=0x10
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NOT_LISTENING
Language=English
The RPC server is not listening.
.
Language=Chinese
RPC 服务器未侦听。
.
Language=Taiwanese
RPC 伺服器未接聽。
.

MessageId=0x11
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UNKNOWN_MGR_TYPE
Language=English
The manager type is unknown.
.
Language=Chinese
管理器类型未知。
.
Language=Taiwanese
管理員類型未知。
.

MessageId=0x12
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UNKNOWN_IF
Language=English
The interface is unknown.
.
Language=Chinese
{没有更多扩展属性 (EA)}
未找到该文件的其他扩展属性 (EA)。
.
Language=Taiwanese
{沒有其他延伸屬性 (EA)}
找不到該檔案的其他延伸屬性 (EA)。
.

MessageId=0x13
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NO_BINDINGS
Language=English
There are no bindings.
.
Language=Chinese
{非法扩展属性 (EA)}
指定的扩展属性 (EA) 名称至少包含一个非法字符。
.
Language=Taiwanese
{不合法的延伸屬性 (EA)}
指定的延伸屬性 (EA) 名稱至少包含一個不合法的字元。
.

MessageId=0x14
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NO_PROTSEQS
Language=English
There are no protocol sequences.
.
Language=Chinese
{不一致的扩展属性 (EA) 列表}
扩展属性 (EA) 列表不一致。
.
Language=Taiwanese
{不一致的延伸屬性 (EA) 清單}
延伸屬性 (EA) 清單不一致。
.

MessageId=0x15
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_CANT_CREATE_ENDPOINT
Language=English
The endpoint cannot be created.
.
Language=Chinese
{无效的扩展属性 (EA) 标志}
设置了无效的扩展属性 (EA) 标志。
.
Language=Taiwanese
{無效的延伸屬性 (EA) 旗標}
設定了無效的延伸屬性 (EA) 旗標。
.

MessageId=0x16
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_OUT_OF_RESOURCES
Language=English
Not enough resources are available to complete this operation.
.
Language=Chinese
没有足够的可用资源来完成此操作。
.
Language=Taiwanese
沒有足夠的可用資源來完成此操作。
.

MessageId=0x17
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_SERVER_UNAVAILABLE
Language=English
The RPC server is unavailable.
.
Language=Chinese
RPC 服务器不可用。
.
Language=Taiwanese
RPC 伺服器無法使用。
.

MessageId=0x18
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_SERVER_TOO_BUSY
Language=English
The RPC server is too busy to complete this operation.
.
Language=Chinese
RPC 服务器太忙，无法完成此操作。
.
Language=Taiwanese
RPC 伺服器太忙碌，無法完成此作業。
.

MessageId=0x19
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_NETWORK_OPTIONS
Language=English
The network options are invalid.
.
Language=Chinese
网络选项无效。
.
Language=Taiwanese
網路選項無效。
.

MessageId=0x1c
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_CALL_FAILED_DNE
Language=English
The remote procedure call failed and did not execute.
.
Language=Chinese
远程过程调用失败且未执行。
.
Language=Taiwanese
遠端程序呼叫失敗且未執行。
.

MessageId=0x21
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UNSUPPORTED_TYPE
Language=English
The type UUID is not supported.
.
Language=Chinese
不支持该类型 UUID。
.
Language=Taiwanese
不支援此類型 UUID。
.

MessageId=0x22
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_TAG
Language=English
The tag is invalid.
.
Language=Chinese
标记无效。
.
Language=Taiwanese
標記無效。
.

MessageId=0x23
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_BOUND
Language=English
The array bounds are invalid.
.
Language=Chinese
数组边界无效。
.
Language=Taiwanese
陣列界限無效。
.

MessageId=0x24
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NO_ENTRY_NAME
Language=English
The binding does not contain an entry name.
.
Language=Chinese
绑定不包含条目名称。
.
Language=Taiwanese
繫結未包含項目名稱。
.

MessageId=0x25
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_NAME_SYNTAX
Language=English
The name syntax is invalid.
.
Language=Chinese
名称语法无效。
.
Language=Taiwanese
名稱語法無效。
.

MessageId=0x26
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UNSUPPORTED_NAME_SYNTAX
Language=English
The name syntax is not supported.
.
Language=Chinese
不支持该名称语法。
.
Language=Taiwanese
不支援此名稱語法。
.

MessageId=0x28
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UUID_NO_ADDRESS
Language=English
No network address is available to use to construct a UUID.
.
Language=Chinese
没有可用于构造 UUID 的网络地址。
.
Language=Taiwanese
沒有可用來建構 UUID 的網路位址。
.

MessageId=0x29
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_DUPLICATE_ENDPOINT
Language=English
The endpoint is a duplicate.
.
Language=Chinese
终结点重复。
.
Language=Taiwanese
端點重複。
.

MessageId=0x2c
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_STRING_TOO_LONG
Language=English
The string is too long.
.
Language=Chinese
字符串太长。
.
Language=Taiwanese
字串太長。
.

MessageId=0x30
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UNKNOWN_AUTHN_SERVICE
Language=English
The authentication service is unknown.
.
Language=Chinese
身份验证服务未知。
.
Language=Taiwanese
驗證服務不明。
.

MessageId=0x31
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UNKNOWN_AUTHN_LEVEL
Language=English
The authentication level is unknown.
.
Language=Chinese
身份验证级别未知。
.
Language=Taiwanese
驗證層級不明。
.

MessageId=0x32
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_AUTH_IDENTITY
Language=English
The security context is invalid.
.
Language=Chinese
安全上下文无效。
.
Language=Taiwanese
安全性內容無效。
.

MessageId=0x33
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UNKNOWN_AUTHZ_SERVICE
Language=English
The authorization service is unknown.
.
Language=Chinese
授权服务未知。
.
Language=Taiwanese
授權服務不明。
.

MessageId=0x34
Severity=Error
Facility=RpcRuntime
SymbolicName=EPT_NT_INVALID_ENTRY
Language=English
The entry is invalid.
.
Language=Chinese
该条目无效。
.
Language=Taiwanese
項目無效。
.

MessageId=0x35
Severity=Error
Facility=RpcRuntime
SymbolicName=EPT_NT_CANT_PERFORM_OP
Language=English
The operation cannot be performed.
.
Language=Chinese
无法执行该操作。
.
Language=Taiwanese
無法執行這項作業。
.

MessageId=0x36
Severity=Error
Facility=RpcRuntime
SymbolicName=EPT_NT_NOT_REGISTERED
Language=English
There are no more endpoints available from the endpoint mapper.
.
Language=Chinese
终结点映射器中没有更多的终结点可用。
.
Language=Taiwanese
端點對應程式已無其他端點可用。
.

MessageId=0x37
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NOTHING_TO_EXPORT
Language=English
No interfaces have been exported.
.
Language=Chinese
尚未导出任何接口。
.
Language=Taiwanese
尚未匯出任何介面。
.

MessageId=0x38
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INCOMPLETE_NAME
Language=English
The entry name is incomplete.
.
Language=Chinese
项名称不完整。
.
Language=Taiwanese
項目名稱不完整。
.

MessageId=0x39
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_VERS_OPTION
Language=English
The version option is invalid.
.
Language=Chinese
版本选项无效。
.
Language=Taiwanese
版本選項無效。
.

MessageId=0x3c
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INTERFACE_NOT_FOUND
Language=English
The interface was not found.
.
Language=Chinese
未找到接口。
.
Language=Taiwanese
找不到介面。
.

MessageId=0x40
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_NAF_ID
Language=English
The network address family is invalid.
.
Language=Chinese
网络地址系列无效。
.
Language=Taiwanese
網路位址系列無效。
.

MessageId=0x41
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_CANNOT_SUPPORT
Language=English
The requested operation is not supported.
.
Language=Chinese
不支持请求的操作。
.
Language=Taiwanese
不支援要求的作業。
.

MessageId=0x42
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NO_CONTEXT_AVAILABLE
Language=English
No security context is available to allow impersonation.
.
Language=Chinese
没有可用于允许模拟的安全上下文。
.
Language=Taiwanese
沒有可用的安全性內容以允許模擬。
.

MessageId=0x43
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INTERNAL_ERROR
Language=English
An internal error occurred in RPC.
.
Language=Chinese
RPC 中发生内部错误。
.
Language=Taiwanese
RPC 中發生內部錯誤。
.

MessageId=0x44
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_ZERO_DIVIDE
Language=English
The RPC server attempted an integer divide by zero.
.
Language=Chinese
RPC 服务器尝试整数除以零。
.
Language=Taiwanese
RPC 伺服器嘗試將整數除以零。
.

MessageId=0x45
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_ADDRESS_ERROR
Language=English
An addressing error occurred in the RPC server.
.
Language=Chinese
RPC 服务器中发生寻址错误。
.
Language=Taiwanese
RPC 伺服器中發生定址錯誤。
.

MessageId=0x46
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_FP_DIV_ZERO
Language=English
A floating point operation at the RPC server caused a divide by zero.
.
Language=Chinese
RPC 服务器上的浮点操作导致被零除。
.
Language=Taiwanese
RPC 伺服器上的浮點運算造成除以零。
.

MessageId=0x47
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_FP_UNDERFLOW
Language=English
A floating point underflow occurred at the RPC server.
.
Language=Chinese
RPC 服务器上发生浮点下溢。
.
Language=Taiwanese
RPC 伺服器上發生浮點數下溢。
.

MessageId=0x48
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_FP_OVERFLOW
Language=English
A floating point overflow occurred at the RPC server.
.
Language=Chinese
RPC 服务器上发生浮点溢出。
.
Language=Taiwanese
RPC 伺服器上發生浮點數溢位。
.

MessageId=0x49
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_CALL_IN_PROGRESS
Language=English
A remote procedure call is already in progress for this thread.
.
Language=Chinese
此线程已有远程过程调用正在进行中。
.
Language=Taiwanese
此執行緒已經有遠端程序呼叫正在進行中。
.

MessageId=0x4c
Severity=Error
Facility=RpcRuntime
SymbolicName=EPT_NT_CANT_CREATE
Language=English
The endpoint mapper database entry could not be created.
.
Language=Chinese
无法创建终结点映射器数据库条目。
.
Language=Taiwanese
無法建立端點對應程式資料庫項目。
.

MessageId=0x50
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_CALL_CANCELLED
Language=English
The remote procedure call was cancelled.
.
Language=Chinese
扩展属性 (EA) 操作失败，因为扩展属性集过大。
.
Language=Taiwanese
延伸屬性 (EA) 作業失敗，因為延伸屬性集過大。
.

MessageId=0x51
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_BINDING_INCOMPLETE
Language=English
The binding handle does not contain all required information.
.
Language=Chinese
扩展属性 (EA) 操作失败，因为名称或扩展属性索引无效。
.
Language=Taiwanese
延伸屬性 (EA) 作業失敗，因為名稱或延伸屬性索引無效。
.

MessageId=0x52
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_COMM_FAILURE
Language=English
A communications failure occurred during a remote procedure call.
.
Language=Chinese
未找到文件所请求的扩展属性 (EA)。
.
Language=Taiwanese
找不到檔案所要求的延伸屬性 (EA)。
.

MessageId=0x53
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_UNSUPPORTED_AUTHN_LEVEL
Language=English
The requested authentication level is not supported.
.
Language=Chinese
扩展属性 (EA) 已损坏且不可读。
.
Language=Taiwanese
延伸屬性 (EA) 已損毀且無法讀取。
.

MessageId=0x54
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NO_PRINC_NAME
Language=English
No principal name registered.
.
Language=Chinese
未注册主体名称。
.
Language=Taiwanese
未註冊主體名稱。
.

MessageId=0x55
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NOT_RPC_ERROR
Language=English
The error specified is not a valid LiberNT RPC error code.
.
Language=Chinese
指定的错误不是有效的 LiberNT RPC 错误代码。
.
Language=Taiwanese
指定的錯誤不是有效的 LiberNT RPC 錯誤碼。
.

MessageId=0x57
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_SEC_PKG_ERROR
Language=English
A security package specific error occurred.
.
Language=Chinese
发生了安全包特定的错误。
.
Language=Taiwanese
發生安全性套件特有的錯誤。
.

MessageId=0x58
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_NOT_CANCELLED
Language=English
Thread is not cancelled.
.
Language=Chinese
线程未取消。
.
Language=Taiwanese
執行緒未取消。
.

MessageId=0x62
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_ASYNC_HANDLE
Language=English
Invalid asynchronous remote procedure call handle.
.
Language=Chinese
无效的异步远程过程调用句柄。
.
Language=Taiwanese
無效的非同步遠端程序呼叫控制代碼。
.

MessageId=0x63
Severity=Error
Facility=RpcRuntime
SymbolicName=RPC_NT_INVALID_ASYNC_CALL
Language=English
Invalid asynchronous RPC call handle for this operation.
.
Language=Chinese
用于此操作的异步 RPC 调用句柄无效。
.
Language=Taiwanese
用於此作業的非同步 RPC 呼叫控制代碼無效。
.

MessageId=0x1
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_NO_MORE_ENTRIES
Language=English
The list of RPC servers available for auto-handle binding has been exhausted.
.
Language=Chinese
可用于自动句柄绑定的 RPC 服务器列表已用尽。
.
Language=Taiwanese
可用於自動控制代碼繫結的 RPC 伺服器清單已用盡。
.

MessageId=0x2
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_SS_CHAR_TRANS_OPEN_FAIL
Language=English
The file designated by DCERPCCHARTRANS cannot be opened.
.
Language=Chinese
无法打开 DCERPCCHARTRANS 指定的文件。
.
Language=Taiwanese
無法開啟 DCERPCCHARTRANS 指定的檔案。
.

MessageId=0x3
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_SS_CHAR_TRANS_SHORT_FILE
Language=English
The file containing the character translation table has fewer than 512 bytes.
.
Language=Chinese
包含字符转换表的文件少于 512 个字节。
.
Language=Taiwanese
包含字元轉換表的檔案少於 512 個位元組。
.

MessageId=0x4
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_SS_IN_NULL_CONTEXT
Language=English
A null context handle is passed as an [in] parameter.
.
Language=Chinese
将空上下文句柄作为 [in] 参数传递。
.
Language=Taiwanese
將 Null 內容控制代碼當作 [in] 參數傳遞。
.

MessageId=0x5
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_SS_CONTEXT_MISMATCH
Language=English
The context handle does not match any known context handles.
.
Language=Chinese
上下文句柄与任何已知的上下文句柄都不匹配。
.
Language=Taiwanese
內容控制代碼與任何已知的內容控制代碼都不相符。
.

MessageId=0x6
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_SS_CONTEXT_DAMAGED
Language=English
The context handle changed during a call.
.
Language=Chinese
上下文句柄在调用期间发生更改。
.
Language=Taiwanese
內容控制代碼在呼叫期間變更。
.

MessageId=0x7
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_SS_HANDLES_MISMATCH
Language=English
The binding handles passed to a remote procedure call do not match.
.
Language=Chinese
传递给远程过程调用的绑定句柄不匹配。
.
Language=Taiwanese
傳遞給遠端程序呼叫的繫結控制代碼不相符。
.

MessageId=0x8
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_SS_CANNOT_GET_CALL_HANDLE
Language=English
The stub is unable to get the call handle.
.
Language=Chinese
存根无法获取调用句柄。
.
Language=Taiwanese
虛設常式無法取得呼叫控制代碼。
.

MessageId=0x9
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_NULL_REF_POINTER
Language=English
A null reference pointer was passed to the stub.
.
Language=Chinese
向存根传递了空引用指针。
.
Language=Taiwanese
傳遞了 Null 參考指標給虛設常式。
.

MessageId=0xc
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_BAD_STUB_DATA
Language=English
The stub received bad data.
.
Language=Chinese
存根接收到错误的数据。
.
Language=Taiwanese
虛設常式收到錯誤的資料。
.

MessageId=0x59
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_INVALID_ES_ACTION
Language=English
Invalid operation on the encoding/decoding handle.
.
Language=Chinese
对编码/解码句柄执行的操作无效。
.
Language=Taiwanese
對編碼/解碼控制代碼執行的作業無效。
.

MessageId=0x5c
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_INVALID_PIPE_OBJECT
Language=English
The RPC pipe object is invalid or corrupted.
.
Language=Chinese
RPC 管道对象无效或已损坏。
.
Language=Taiwanese
RPC 管道物件無效或已損毀。
.

MessageId=0x60
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_PIPE_DISCIPLINE_ERROR
Language=English
The RPC call completed before all pipes were processed.
.
Language=Chinese
在所有管道处理完成之前，RPC 调用已结束。
.
Language=Taiwanese
在所有管道處理完成之前，RPC 呼叫已完成。
.

MessageId=0x61
Severity=Error
Facility=RpcStubs
SymbolicName=RPC_NT_PIPE_EMPTY
Language=English
No more data is available from the RPC pipe.
.
Language=Chinese
RPC 管道中没有更多可用数据。
.
Language=Taiwanese
RPC 管道沒有其他可用的資料。
.

MessageId=0x35
Severity=Error
Facility=Io
SymbolicName=STATUS_PNP_BAD_MPS_TABLE
Language=English
A device is missing in the system BIOS MPS table. This device will not be used.
Please contact your system vendor for system BIOS update.
.
Language=Chinese
系统 BIOS MPS 表中缺少某个设备。将不使用此设备。
请与您的系统供应商联系以更新系统 BIOS。
.
Language=Taiwanese
系統 BIOS MPS 表格中缺少某個裝置。將不會使用這個裝置。
請連絡您的系統廠商以取得系統 BIOS 更新。
.

MessageId=0x36
Severity=Error
Facility=Io
SymbolicName=STATUS_PNP_TRANSLATION_FAILED
Language=English
A translator failed to translate resources.
.
Language=Chinese
转换器无法转换资源。
.
Language=Taiwanese
轉譯器無法轉譯資源。
.

MessageId=0x37
Severity=Error
Facility=Io
SymbolicName=STATUS_PNP_IRQ_TRANSLATION_FAILED
Language=English
A IRQ translator failed to translate resources.
.
Language=Chinese
IRQ 转换器无法转换资源。
.
Language=Taiwanese
IRQ 轉譯器無法轉譯資源。
.

MessageId=0x1
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_INVALID_NODE
Language=English
The cluster node is not valid.
.
Language=Chinese
群集节点无效。
.
Language=Taiwanese
叢集節點無效。
.

MessageId=0x2
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_EXISTS
Language=English
The cluster node already exists.
.
Language=Chinese
群集节点已存在。
.
Language=Taiwanese
叢集節點已經存在。
.

MessageId=0x3
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_JOIN_IN_PROGRESS
Language=English
A node is in the process of joining the cluster.
.
Language=Chinese
节点正在加入群集。
.
Language=Taiwanese
節點正在加入叢集。
.

MessageId=0x4
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_NOT_FOUND
Language=English
The cluster node was not found.
.
Language=Chinese
未找到群集节点。
.
Language=Taiwanese
找不到叢集節點。
.

MessageId=0x5
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_LOCAL_NODE_NOT_FOUND
Language=English
The cluster local node information was not found.
.
Language=Chinese
找不到群集本地节点信息。
.
Language=Taiwanese
找不到叢集本機節點資訊。
.

MessageId=0x6
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NETWORK_EXISTS
Language=English
The cluster network already exists.
.
Language=Chinese
群集网络已存在。
.
Language=Taiwanese
叢集網路已存在。
.

MessageId=0x7
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NETWORK_NOT_FOUND
Language=English
The cluster network was not found.
.
Language=Chinese
找不到群集网络。
.
Language=Taiwanese
找不到叢集網路。
.

MessageId=0x8
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NETINTERFACE_EXISTS
Language=English
The cluster network interface already exists.
.
Language=Chinese
群集网络接口已存在。
.
Language=Taiwanese
叢集網路介面已存在。
.

MessageId=0x9
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NETINTERFACE_NOT_FOUND
Language=English
The cluster network interface was not found.
.
Language=Chinese
找不到群集网络接口。
.
Language=Taiwanese
找不到叢集網路介面。
.

MessageId=0xc
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_DOWN
Language=English
The cluster node is down.
.
Language=Chinese
群集节点已关闭。
.
Language=Taiwanese
叢集節點已關閉。
.

MessageId=0x10
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_INVALID_NETWORK
Language=English
The cluster network is not valid.
.
Language=Chinese
群集网络无效。
.
Language=Taiwanese
叢集網路無效。
.

MessageId=0x11
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NO_NET_ADAPTERS
Language=English
No network adapters are available.
.
Language=Chinese
没有可用的网络适配器。
.
Language=Taiwanese
沒有可用的網路介面卡。
.

MessageId=0x12
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_UP
Language=English
The cluster node is up.
.
Language=Chinese
{没有更多扩展属性 (EA)}
未找到该文件的其他扩展属性 (EA)。
.
Language=Taiwanese
{沒有其他延伸屬性 (EA)}
找不到該檔案的其他延伸屬性 (EA)。
.

MessageId=0x13
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_PAUSED
Language=English
The cluster node is paused.
.
Language=Chinese
{非法扩展属性 (EA)}
指定的扩展属性 (EA) 名称至少包含一个非法字符。
.
Language=Taiwanese
{不合法的延伸屬性 (EA)}
指定的延伸屬性 (EA) 名稱至少包含一個不合法的字元。
.

MessageId=0x14
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NODE_NOT_PAUSED
Language=English
The cluster node is not paused.
.
Language=Chinese
{不一致的扩展属性 (EA) 列表}
扩展属性 (EA) 列表不一致。
.
Language=Taiwanese
{不一致的延伸屬性 (EA) 清單}
延伸屬性 (EA) 清單不一致。
.

MessageId=0x15
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NO_SECURITY_CONTEXT
Language=English
No cluster security context is available.
.
Language=Chinese
{无效的扩展属性 (EA) 标志}
设置了无效的扩展属性 (EA) 标志。
.
Language=Taiwanese
{無效的延伸屬性 (EA) 旗標}
設定了無效的延伸屬性 (EA) 旗標。
.

MessageId=0x16
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_NETWORK_NOT_INTERNAL
Language=English
The cluster network is not configured for internal cluster communication.
.
Language=Chinese
群集网络未配置为用于内部群集通信。
.
Language=Taiwanese
叢集網路未設定為用於內部叢集通訊。
.

MessageId=0x17
Severity=Error
Facility=Cluster
SymbolicName=STATUS_CLUSTER_POISONED
Language=English
The cluster node has been poisoned.
.
Language=Chinese
群集节点已中毒。
.
Language=Taiwanese
叢集節點已中毒。
.

MessageId=0x1
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_OPCODE
Language=English
An attempt was made to run an invalid AML opcode
.
Language=Chinese
尝试运行无效的 AML 操作码
.
Language=Taiwanese
嘗試執行無效的 AML 作業碼
.

MessageId=0x2
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_STACK_OVERFLOW
Language=English
The AML Interpreter Stack has overflowed
.
Language=Chinese
AML 解释器堆栈已溢出
.
Language=Taiwanese
AML 解譯器堆疊已溢位
.

MessageId=0x3
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_ASSERT_FAILED
Language=English
An inconsistent state has occurred
.
Language=Chinese
出现不一致状态
.
Language=Taiwanese
發生不一致的狀態
.

MessageId=0x4
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_INDEX
Language=English
An attempt was made to access an array outside of its bounds
.
Language=Chinese
试图越界访问数组
.
Language=Taiwanese
嘗試存取超出界限的陣列
.

MessageId=0x5
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_ARGUMENT
Language=English
A required argument was not specified
.
Language=Chinese
未指定必需的参数
.
Language=Taiwanese
未指定必要的引數
.

MessageId=0x6
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_FATAL
Language=English
A fatal error has occurred
.
Language=Chinese
发生了严重错误
.
Language=Taiwanese
發生嚴重錯誤
.

MessageId=0x7
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_SUPERNAME
Language=English
An invalid SuperName was specified
.
Language=Chinese
指定了无效的 SuperName
.
Language=Taiwanese
指定了無效的 SuperName
.

MessageId=0x8
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_ARGTYPE
Language=English
An argument with an incorrect type was specified
.
Language=Chinese
指定了类型不正确的参数
.
Language=Taiwanese
指定了類型不正確的引數
.

MessageId=0x9
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_OBJTYPE
Language=English
An object with an incorrect type was specified
.
Language=Chinese
指定了类型不正确的对象
.
Language=Taiwanese
指定了類型不正確的物件
.

MessageId=0xc
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_ADDRESS_NOT_MAPPED
Language=English
An address failed to translate
.
Language=Chinese
地址转换失败
.
Language=Taiwanese
無法轉譯位址
.

MessageId=0x10
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_REGION
Language=English
An invalid region for the target was specified
.
Language=Chinese
为目标指定了无效的区域
.
Language=Taiwanese
為目標指定了無效的區域
.

MessageId=0x11
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_ACCESS_SIZE
Language=English
An attempt was made to access a field outside of the defined range
.
Language=Chinese
尝试访问已定义范围之外的字段
.
Language=Taiwanese
嘗試存取已定義範圍以外的欄位
.

MessageId=0x12
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_ACQUIRE_GLOBAL_LOCK
Language=English
The Global system lock could not be acquired
.
Language=Chinese
{没有更多扩展属性 (EA)}
未找到该文件的其他扩展属性 (EA)。
.
Language=Taiwanese
{沒有其他延伸屬性 (EA)}
找不到該檔案的其他延伸屬性 (EA)。
.

MessageId=0x13
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_ALREADY_INITIALIZED
Language=English
An attempt was made to reinitialize the ACPI subsystem
.
Language=Chinese
{非法扩展属性 (EA)}
指定的扩展属性 (EA) 名称至少包含一个非法字符。
.
Language=Taiwanese
{不合法的延伸屬性 (EA)}
指定的延伸屬性 (EA) 名稱至少包含一個不合法的字元。
.

MessageId=0x14
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_NOT_INITIALIZED
Language=English
The ACPI subsystem has not been initialized
.
Language=Chinese
{不一致的扩展属性 (EA) 列表}
扩展属性 (EA) 列表不一致。
.
Language=Taiwanese
{不一致的延伸屬性 (EA) 清單}
延伸屬性 (EA) 清單不一致。
.

MessageId=0x15
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_MUTEX_LEVEL
Language=English
An incorrect mutex was specified
.
Language=Chinese
{无效的扩展属性 (EA) 标志}
设置了无效的扩展属性 (EA) 标志。
.
Language=Taiwanese
{無效的延伸屬性 (EA) 旗標}
設定了無效的延伸屬性 (EA) 旗標。
.

MessageId=0x16
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_MUTEX_NOT_OWNED
Language=English
The mutex is not currently owned
.
Language=Chinese
当前未拥有该互斥体
.
Language=Taiwanese
目前未擁有該互斥鎖
.

MessageId=0x17
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_MUTEX_NOT_OWNER
Language=English
An attempt was made to access the mutex by a process that was not the owner
.
Language=Chinese
非所有者的进程试图访问互斥体
.
Language=Taiwanese
非擁有者的處理程序嘗試存取互斥物件
.

MessageId=0x18
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_RS_ACCESS
Language=English
An error occurred during an access to Region Space
.
Language=Chinese
访问区域空间时出错
.
Language=Taiwanese
存取區域空間時發生錯誤
.

MessageId=0x19
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_INVALID_TABLE
Language=English
An attempt was made to use an incorrect table
.
Language=Chinese
试图使用不正确的表
.
Language=Taiwanese
嘗試使用不正確的表格
.

MessageId=0x20
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_REG_HANDLER_FAILED
Language=English
The registration of an ACPI event failed
.
Language=Chinese
ACPI 事件注册失败
.
Language=Taiwanese
ACPI 事件登錄失敗
.

MessageId=0x21
Severity=Error
Facility=ACPI
SymbolicName=STATUS_ACPI_POWER_REQUEST_FAILED
Language=English
An ACPI Power Object failed to transition state
.
Language=Chinese
ACPI 电源对象转换状态失败
.
Language=Taiwanese
ACPI 電源物件無法轉換狀態
.

MessageId=0x1
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_SECTION_NOT_FOUND
Language=English
The requested section is not present in the activation context.
.
Language=Chinese
激活上下文中不存在请求的节。
.
Language=Taiwanese
啟用內容中沒有要求的區段。
.

MessageId=0x2
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_CANT_GEN_ACTCTX
Language=English
LiberNT was not able to process the application binding information.
Please refer to your System Event Log for further information.
.
Language=Chinese
LiberNT 无法处理应用程序绑定信息。
有关详细信息，请参阅系统事件日志。
.
Language=Taiwanese
LiberNT 無法處理應用程式繫結資訊。
如需詳細資訊，請參閱您的系統事件記錄檔。
.

MessageId=0x3
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_INVALID_ACTCTXDATA_FORMAT
Language=English
The application binding data format is invalid.
.
Language=Chinese
应用程序绑定数据格式无效。
.
Language=Taiwanese
應用程式繫結資料格式無效。
.

MessageId=0x4
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_ASSEMBLY_NOT_FOUND
Language=English
The referenced assembly is not installed on your system.
.
Language=Chinese
引用的程序集未安装在您的系统上。
.
Language=Taiwanese
您的系統上未安裝參照的組件。
.

MessageId=0x5
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_MANIFEST_FORMAT_ERROR
Language=English
The manifest file does not begin with the required tag and format information.
.
Language=Chinese
清单文件未以所需的标记和格式信息开头。
.
Language=Taiwanese
資訊清單檔案不是以所需的標記與格式資訊開頭。
.

MessageId=0x6
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_MANIFEST_PARSE_ERROR
Language=English
The manifest file contains one or more syntax errors.
.
Language=Chinese
清单文件包含一个或多个语法错误。
.
Language=Taiwanese
資訊清單檔案包含一或多個語法錯誤。
.

MessageId=0x7
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_ACTIVATION_CONTEXT_DISABLED
Language=English
The application attempted to activate a disabled activation context.
.
Language=Chinese
应用程序试图激活已禁用的激活上下文。
.
Language=Taiwanese
應用程式嘗試啟用已停用的啟用內容。
.

MessageId=0x8
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_KEY_NOT_FOUND
Language=English
The requested lookup key was not found in any active activation context.
.
Language=Chinese
在任何活动的激活上下文中都找不到请求的查找键。
.
Language=Taiwanese
在任何作用中的啟用內容中都找不到要求的查閱索引鍵。
.

MessageId=0x9
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_VERSION_CONFLICT
Language=English
A component version required by the application conflicts with another component version already active.
.
Language=Chinese
应用程序所需的组件版本与另一个处于活动状态的组件版本冲突。
.
Language=Taiwanese
應用程式所需的元件版本與另一個目前使用中的元件版本衝突。
.

MessageId=0xc
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_ASSEMBLY_MISSING
Language=English
The referenced assembly could not be found.
.
Language=Chinese
找不到引用的程序集。
.
Language=Taiwanese
找不到參考的組件。
.

MessageId=0x10
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_INVALID_DEACTIVATION
Language=English
The activation context being deactivated is not active for the current thread of execution.
.
Language=Chinese
正在停用的激活上下文对于当前执行线程不处于活动状态。
.
Language=Taiwanese
正在停用的啟用內容在目前的執行緒中並非作用中。
.

MessageId=0x11
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_MULTIPLE_DEACTIVATION
Language=English
The activation context being deactivated has already been deactivated.
.
Language=Chinese
正在停用的激活上下文已被停用。
.
Language=Taiwanese
正在停用的啟用內容已經停用。
.

MessageId=0x12
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_SYSTEM_DEFAULT_ACTIVATION_CONTEXT_EMPTY
Language=English
The activation context of system default assembly could not be generated.
.
Language=Chinese
{没有更多扩展属性 (EA)}
未找到该文件的其他扩展属性 (EA)。
.
Language=Taiwanese
{沒有其他延伸屬性 (EA)}
找不到該檔案的其他延伸屬性 (EA)。
.

MessageId=0x13
Severity=Error
Facility=SXS
SymbolicName=STATUS_SXS_PROCESS_TERMINATION_REQUESTED
Language=English
A component used by the isolation facility has requested to terminate the process.
.
Language=Chinese
{非法扩展属性 (EA)}
指定的扩展属性 (EA) 名称至少包含一个非法字符。
.
Language=Taiwanese
{不合法的延伸屬性 (EA)}
指定的延伸屬性 (EA) 名稱至少包含一個不合法的字元。
.
