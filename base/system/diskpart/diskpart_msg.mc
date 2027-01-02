
MessageIdTypedef=DWORD

SeverityNames=(Success=0x0:STATUS_SEVERITY_SUCCESS
               Informational=0x1:STATUS_SEVERITY_INFORMATIONAL
               Warning=0x2:STATUS_SEVERITY_WARNING
               Error=0x3:STATUS_SEVERITY_ERROR
              )

FacilityNames=(System=0x0:FACILITY_SYSTEM
              )

LanguageNames=(English=0x409:MSG00409
               German=0x407:MSG00407
               Polish=0x415:MSG00415
               Portugese=0x816:MSG00416
               Romanian=0x418:MSG00418
               Russian=0x419:MSG00419
               Albanian=0x41C:MSG0041C
               Turkish=0x41F:MSG0041F
               Chinese=0x804:MSG00804
               Taiwanese=0x404:MSG00404
              )


MessageId=10000
SymbolicName=MSG_COMMAND_ACTIVE
Severity=Informational
Facility=System
Language=English
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as active.

Syntax:  ACTIVE

    Writes a value to the disk which is read by the basic input/output
    system (BIOS) at boot. This value specifies that the partition is
    a valid system partition.

    A partition must be selected for this operation to succeed.

    Caution:

        DiskPart verifies only that the partition is capable of containing the
        operating system startup files. DiskPart does not check the contents of
        the partition. If you mistakenly mark a partition as active and it does
        not contain the operating system startup files, your computer might not
        start.

Example:

    ACTIVE
.
Language=German
    Markiert auf Datenträgern mit MBR-Datenträgerformat (Master Boot
    Record) die Partition, die den Fokus hat, als aktive Partition.

Syntax:  ACTIVE

    Schreibt einen Wert auf den Datenträger, der Beim Start vom BIOS
    (Basic Input/Output System) gelesen wird. Durch diesen Wert wird
    angegeben, dass die Partition eine gültige Systempartition ist.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss eine
    Partition ausgewählt sein.

    Vorsicht:

        DiskPart überprüft nur, ob die Partition in der Lage ist, die
        Startdateien des Betriebssystems aufzunehmen. Der Inhalt der Partition
        wird hierbei nicht überprüft. Falls versehentlich eine Partition als
        aktiv markiert wird, die nicht die Startdateien des Betriebssystems
        enthält, kann der Computer möglicherweise nicht gestartet werden.

Beispiel:

    ACTIVE
.
Language=Polish
    Na dyskach zawierających formatowanie z głównym rekordem rozruchowym
    (MBR) oznacza partycję, na której jest ustawiony fokus, jako aktywną.

Składnia:  ACTIVE

    Zapisuje na dysku wartość odczytywaną podczas rozruchu przez podstawowy
    system wejścia/wyjścia (BIOS). Ta wartość oznacza, że dana partycja jest
    prawidłową partycją systemową.

    Aby ta operacja powiodła się, partycja musi być wybrana.

    Uwaga:

        Program DiskPart sprawdza tylko, czy partycja może zawierać pliki
        startowe systemu operacyjnego. Program DiskPart nie sprawdza zawartości
        partycji. Jeśli przez pomyłkę jako aktywna zostanie oznaczona partycja
        niezawierająca plików startowych systemu operacyjnego, komputer może się
        nie uruchomić.

Przykład:

    ACTIVE
.
Language=Portugese
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as active.

Syntax:  ACTIVE

    Writes a value to the disk which is read by the basic input/output
    system (BIOS) at boot. This value specifies that the partition is
    a valid system partition.

    A partition must be selected for this operation to succeed.

    Caution:

        DiskPart verifies only that the partition is capable of containing the
        operating system startup files. DiskPart does not check the contents of
        the partition. If you mistakenly mark a partition as active and it does
        not contain the operating system startup files, your computer might not
        start.

Example:

    ACTIVE
.
Language=Romanian
    Pe discurile cu Registrul principal de inițializare (MBR) formatarea
    discului marchează partiția în cauză ca activă.

Sintaxă:  ACTIVE

    Scrie o valoare pe disc care este citită de Sistemul de 
    intrare/ieșire de bază (BIOS) la inițializare. Această valoare specifică
    faptul că partiția este o partiție de sistem validă.

    O partiție trebuie să fie selectată pentru această operațiune să fie cu
    succes.

    Atenție:

        DiskPart doar verifică dacă partiția este capabilă să conțină fișierele
        de pornire ale sistemului de operare. DiskPart nu verifică coținutul
        partiției. Dacă ați marcat în mod eronat o partiție ca activă și nu
        conține fișierele de pornire ale sistemului de operare, calculatorul
        dumneavostră ar putea să nu pornească.

De exemplu:

    ACTIVE
.
Language=Russian
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as active.

Syntax:  ACTIVE

    Writes a value to the disk which is read by the basic input/output
    system (BIOS) at boot. This value specifies that the partition is
    a valid system partition.

    A partition must be selected for this operation to succeed.

    Caution:

        DiskPart verifies only that the partition is capable of containing the
        operating system startup files. DiskPart does not check the contents of
        the partition. If you mistakenly mark a partition as active and it does
        not contain the operating system startup files, your computer might not
        start.

Example:

    ACTIVE
.
Language=Albanian
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as active.

Syntax:  ACTIVE

    Writes a value to the disk which is read by the basic input/output
    system (BIOS) at boot. This value specifies that the partition is
    a valid system partition.

    A partition must be selected for this operation to succeed.

    Caution:

        DiskPart verifies only that the partition is capable of containing the
        operating system startup files. DiskPart does not check the contents of
        the partition. If you mistakenly mark a partition as active and it does
        not contain the operating system startup files, your computer might not
        start.

Example:

    ACTIVE
.
Language=Turkish
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as active.

Syntax:  ACTIVE

    Writes a value to the disk which is read by the basic input/output
    system (BIOS) at boot. This value specifies that the partition is
    a valid system partition.

    A partition must be selected for this operation to succeed.

    Caution:

        DiskPart verifies only that the partition is capable of containing the
        operating system startup files. DiskPart does not check the contents of
        the partition. If you mistakenly mark a partition as active and it does
        not contain the operating system startup files, your computer might not
        start.

Example:

    ACTIVE
.
Language=Chinese
    在具有主引导记录 (MBR) 磁盘格式的磁盘上，
    将具有焦点的分区标记为活动。

语法：ACTIVE

    将值写入磁盘，该值将在启动时由基本输入/输出系统 (BIOS) 读取。
    此值指定该分区为有效的系统分区。

    必须先选择一个分区，此操作才能成功。

    注意：

        DiskPart 仅验证该分区是否能够包含操作系统启动文件。
        DiskPart 不会检查该分区的内容。如果您误将某个分区标记为活动，
        而该分区又未包含操作系统启动文件，则您的计算机可能无法启动。

示例：

    ACTIVE
.
Language=Taiwanese
    在具有主開機記錄 (MBR) 磁碟格式的磁碟上，
    將已選擇的磁碟分割標示為使用中。

語法:  ACTIVE

    寫入值到磁碟，而該磁碟會在開機時由基本輸入/輸出系統 (BIOS) 讀取。
    這個值會指定磁碟分割為有效的系統磁碟分割。

    您必須先選擇磁碟分割，才能完成這個操作。

    注意:

        DiskPart 只會檢查該磁碟分割是否可以包含作業系統的啟動檔案。
        DiskPart 不會檢查該磁碟分割的內容。
        如果您錯誤地將未包含作業系統的啟動檔案的磁碟分割標示為使用中，
        您的電腦可能會無法啟動。

範例:

    ACTIVE
.


MessageId=10001
SymbolicName=MSG_COMMAND_ADD
Severity=Informational
Facility=System
Language=English
<Add ADD command help text here>
.
Language=German
<Add ADD command help text here>
.
Language=Polish
<Add ADD command help text here>
.
Language=Portugese
<Add ADD command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda ADD>
.
Language=Russian
<Add ADD command help text here>
.
Language=Albanian
<Add ADD command help text here>
.
Language=Turkish
<Add ADD command help text here>
.
Language=Chinese
<在此添加 ADD 命令帮助文本>
.
Language=Taiwanese
<在此新增 ADD 命令說明文字>
.


MessageId=10002
SymbolicName=MSG_COMMAND_ASSIGN
Severity=Informational
Facility=System
Language=English
    Assigns a drive letter or mounted folder pathname to the volume with focus.

Syntax:  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  The drive letter to assign to the volume.

    MOUNT=<PATH>
                The mounted folder pathname to assign to the volume.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder is specified, the next available drive
    letter is assigned. If the drive letter or mounted folder is already in use,
    an error is generated.

    By using the ASSIGN command, you can change the drive letter associated
    with a removable drive.

    You cannot assign drive letters to boot volumes or
    volumes that contain the paging file. In addition, you cannot assign
    a drive letter to an Original Equipment Manufacturer (OEM) partition
    unless booted to Windows PE, or any GUID Partition Table (GPT) partition
    other than a basic data partition, an ESP partition or a recovery
    partition.

    A volume must be selected for this operation to succeed.

Example:

    ASSIGN LETTER=D
.
Language=German
    Weist dem Volume mit dem Fokus einen Laufwerkbuchstaben oder
    den Pfadnamen des eingebundenen Ordners zu.

Syntax:  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  Der Laufwerkbuchstabe, den Sie dem Volume zuweisen
                möchten.

    MOUNT=<PATH>
                Der Pfadname des eingebundenen Ordners, den Sie dem Volume
                zuweisen möchten.

    NOERR       Nur für Skripting. Bei einem Fehler wird die Verarbeitung
                von Befehlen fortgesetzt, als sei der Fehler nicht aufge-
                treten. Ohne den NOERR-Parameter wird "DiskPart" bei
                einem Fehler mit dem entsprechenden Fehlercode beendet.

    Wenn kein Laufwerkbuchstabe oder eingebundener Ordner angegeben ist,
    wird der nächste verfügbare Laufwerkbuchstabe zugewiesen. Ein Fehler
    wird generiert, wenn der Laufwerkbuchstabe oder Bereitstellungspunkt
    bereits verwendet wird.

    Mit dem Befehl "ASSIGN" können Sie den Laufwerkbuchstaben ändern,
    der einem Wechseldatenträger zugeordnet ist.

    Startvolumes oder Volumes, die die Auslagerungsdatei
    enthalten, können keine Laufwerkbuchstaben zugewiesen werden. Dar\xFCber
    hinaus können Laufwerkbuchstaben weder OEM-Partitionen
    (sofern kein Start in Windows PE erfolgt) noch GPT-Partitionen (GUID-
    Partitionstabelle) zugewiesen werden, die keine Basisdatenpartitionen,
    ESP-Partitionen oder Wiederherstellungspartitionen sind.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    Volume ausgewählt werden.

Beispiel:

    ASSIGN LETTER=D
.
Language=Polish
    Assigns a drive letter or mounted folder pathname to the volume with focus.

Syntax:  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  The drive letter to assign to the volume.

    MOUNT=<PATH>
                The mounted folder pathname to assign to the volume.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder is specified, the next available drive
    letter is assigned. If the drive letter or mounted folder is already in use,
    an error is generated.

    By using the ASSIGN command, you can change the drive letter associated
    with a removable drive.

    You cannot assign drive letters to boot volumes or
    volumes that contain the paging file. In addition, you cannot assign
    a drive letter to an Original Equipment Manufacturer (OEM) partition
    unless booted to Windows PE, or any GUID Partition Table (GPT) partition
    other than a basic data partition, an ESP partition or a recovery
    partition.

    A volume must be selected for this operation to succeed.

Example:

    ASSIGN LETTER=D
.
Language=Portugese
    Assigns a drive letter or mounted folder pathname to the volume with focus.

Syntax:  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  The drive letter to assign to the volume.

    MOUNT=<PATH>
                The mounted folder pathname to assign to the volume.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder is specified, the next available drive
    letter is assigned. If the drive letter or mounted folder is already in use,
    an error is generated.

    By using the ASSIGN command, you can change the drive letter associated
    with a removable drive.

    You cannot assign drive letters to boot volumes or
    volumes that contain the paging file. In addition, you cannot assign
    a drive letter to an Original Equipment Manufacturer (OEM) partition
    unless booted to Windows PE, or any GUID Partition Table (GPT) partition
    other than a basic data partition, an ESP partition or a recovery
    partition.

    A volume must be selected for this operation to succeed.

Example:

    ASSIGN LETTER=D
.
Language=Romanian
    Assigns a drive letter or mounted folder pathname to the volume with focus.

Syntax:  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  The drive letter to assign to the volume.

    MOUNT=<PATH>
                The mounted folder pathname to assign to the volume.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder is specified, the next available drive
    letter is assigned. If the drive letter or mounted folder is already in use,
    an error is generated.

    By using the ASSIGN command, you can change the drive letter associated
    with a removable drive.

    You cannot assign drive letters to boot volumes or
    volumes that contain the paging file. In addition, you cannot assign
    a drive letter to an Original Equipment Manufacturer (OEM) partition
    unless booted to Windows PE, or any GUID Partition Table (GPT) partition
    other than a basic data partition, an ESP partition or a recovery
    partition.

    A volume must be selected for this operation to succeed.

Example:

    ASSIGN LETTER=D
.
Language=Russian
    Assigns a drive letter or mounted folder pathname to the volume with focus.

Syntax:  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  The drive letter to assign to the volume.

    MOUNT=<PATH>
                The mounted folder pathname to assign to the volume.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder is specified, the next available drive
    letter is assigned. If the drive letter or mounted folder is already in use,
    an error is generated.

    By using the ASSIGN command, you can change the drive letter associated
    with a removable drive.

    You cannot assign drive letters to boot volumes or
    volumes that contain the paging file. In addition, you cannot assign
    a drive letter to an Original Equipment Manufacturer (OEM) partition
    unless booted to Windows PE, or any GUID Partition Table (GPT) partition
    other than a basic data partition, an ESP partition or a recovery
    partition.

    A volume must be selected for this operation to succeed.

Example:

    ASSIGN LETTER=D
.
Language=Albanian
    Assigns a drive letter or mounted folder pathname to the volume with focus.

Syntax:  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  The drive letter to assign to the volume.

    MOUNT=<PATH>
                The mounted folder pathname to assign to the volume.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder is specified, the next available drive
    letter is assigned. If the drive letter or mounted folder is already in use,
    an error is generated.

    By using the ASSIGN command, you can change the drive letter associated
    with a removable drive.

    You cannot assign drive letters to boot volumes or
    volumes that contain the paging file. In addition, you cannot assign
    a drive letter to an Original Equipment Manufacturer (OEM) partition
    unless booted to Windows PE, or any GUID Partition Table (GPT) partition
    other than a basic data partition, an ESP partition or a recovery
    partition.

    A volume must be selected for this operation to succeed.

Example:

    ASSIGN LETTER=D
.
Language=Turkish
    Assigns a drive letter or mounted folder pathname to the volume with focus.

Syntax:  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  The drive letter to assign to the volume.

    MOUNT=<PATH>
                The mounted folder pathname to assign to the volume.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder is specified, the next available drive
    letter is assigned. If the drive letter or mounted folder is already in use,
    an error is generated.

    By using the ASSIGN command, you can change the drive letter associated
    with a removable drive.

    You cannot assign drive letters to boot volumes or
    volumes that contain the paging file. In addition, you cannot assign
    a drive letter to an Original Equipment Manufacturer (OEM) partition
    unless booted to Windows PE, or any GUID Partition Table (GPT) partition
    other than a basic data partition, an ESP partition or a recovery
    partition.

    A volume must be selected for this operation to succeed.

Example:

    ASSIGN LETTER=D
.
Language=Chinese
    将驱动器号或装入的文件夹路径名分配给具有焦点的卷。

语法：  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  要分配给卷的驱动器号。

    MOUNT=<PATH>
                要分配给卷的装入的文件夹路径名。

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                就像未发生错误一样。如果不使用 NOERR 参数，
                发生错误会导致 DiskPart 退出并返回错误代码。

    如果未指定驱动器号或装入的文件夹，则分配下一个可用的驱动器号。
    如果该驱动器号或装入的文件夹已在使用中，则会生成错误。

    通过使用 ASSIGN 命令，可以更改与可移动驱动器关联的驱动器号。

    不能为启动卷或包含页面文件的卷分配驱动器号。
    此外，除非已启动到 Windows PE，否则不能将驱动器号分配给
    原始设备制造商 (OEM) 分区，也不能分配给除基本数据分区、
    ESP 分区或恢复分区之外的任何 GUID 分区表 (GPT) 分区。

    必须选择一个卷，此操作才能成功。

示例：

    ASSIGN LETTER=D
.
Language=Taiwanese
    將磁碟機代號或掛接資料夾路徑名稱指派給具有焦點的磁碟區。

語法：  ASSIGN [LETTER=<D> | MOUNT=<PATH>] [NOERR]

    LETTER=<D>  要指派給磁碟區的磁碟機代號。

    MOUNT=<PATH>
                要指派給磁碟區的掛接資料夾路徑名稱。

    NOERR       僅供指令碼使用。發生錯誤時，DiskPart 會繼續處理命令，
                就如同未發生錯誤一般。若未使用 NOERR 參數，
                發生錯誤會導致 DiskPart 結束並傳回錯誤碼。

    若未指定磁碟機代號或掛接的資料夾，則會指派下一個可用的磁碟機代號。
    如果該磁碟機代號或掛接的資料夾已在使用中，則會產生錯誤。

    您可以使用 ASSIGN 命令變更與卸除式磁碟機相關聯的磁碟機代號。

    您無法將磁碟機代號指派給開機磁碟區或包含分頁檔的磁碟區。
    此外，除非已開機至 Windows PE，否則無法將磁碟機代號指派給
    原始設備製造商 (OEM) 磁碟分割，或除基本資料磁碟分割、
    ESP 磁碟分割或復原磁碟分割以外的任何 GUID 磁碟分割表格 (GPT) 磁碟分割。

    必須選取磁碟區，此作業才能成功。

範例：

    ASSIGN LETTER=D
.


MessageId=10003
SymbolicName=MSG_COMMAND_ATTACH
Severity=Informational
Facility=System
Language=English
<Add ATTACH command help text here>
.
Language=German
<Add ATTACH command help text here>
.
Language=Polish
<Add ATTACH command help text here>
.
Language=Portugese
<Add ATTACH command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda ATTACH>
.
Language=Russian
<Add ATTACH command help text here>
.
Language=Albanian
<Add ATTACH command help text here>
.
Language=Turkish
<Add ATTACH command help text here>
.
Language=Chinese
<在此添加 ATTACH 命令帮助文本>
.
Language=Taiwanese
<在此新增 ATTACH 命令說明文字>
.


MessageId=10004
SymbolicName=MSG_COMMAND_ATTRIBUTES
Severity=Informational
Facility=System
Language=English
<Add ATTRIBUTES command help text here>
.
Language=German
<Add ATTRIBUTES command help text here>
.
Language=Polish
<Add ATTRIBUTES command help text here>
.
Language=Portugese
<Add ATTRIBUTES command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda ATTRIBUTES>
.
Language=Russian
<Add ATTRIBUTES command help text here>
.
Language=Albanian
<Add ATTRIBUTES command help text here>
.
Language=Turkish
<Add ATTRIBUTES command help text here>
.
Language=Chinese
<在此添加 ATTRIBUTES 命令帮助文本>
.
Language=Taiwanese
<在此新增 ATTRIBUTES 命令說明文字>
.


MessageId=10005
SymbolicName=MSG_COMMAND_AUTOMOUNT
Severity=Informational
Facility=System
Language=English
    Enables or disables the automount feature.

Syntax:  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      Enables LiberNT to automatically assign drive letters
                to volumes that are added to the system.

    DISABLE     Prevents LiberNT from automatically assigning drive letters
                to volumes that are added to the system.

    SCRUB       Removes mounted folder pathnames, drive letters, mounted
                folder directories, and registry settings, for volumes that
                are no longer in the system. This prevents volumes that were
                previously in the system from being automatically assigned
                their former drive letters and mounted folder pathnames when
                they are reintroduced to the system.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    When the AutoMount feature is enabled, LiberNT automatically brings the
    volume online and assigns a drive letter and a volume GUID pathname to
    the volume, when the volume is added to the system. In storage area network
    (SAN) configurations, disabling AutoMount prevents LiberNT from automatically
    onlining the volume and assigning drive letters or volume GUID pathnames
    to any new volumes that are visible to the system.

Example:

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=German
    Aktiviert oder deaktiviert das Feature für die automatische
    Bereitstellung.

Syntax:  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      Ermöglicht es LiberNT, dem System hinzugefügten Volumes
                automatisch Laufwerkbuchstaben zuzuordnen.

    DISABLE     Verhindert, dass LiberNT dem System hinzugefügten
                Volumes Laufwerkbuchstaben zuordnet.

    SCRUB       Entfernt eingebundene Ordnerpfadnamen, Laufwerkbuchstaben,
                Ordnerverzeichnisse und Registrierungseinstellungen für
                Volumes, die nicht mehr im System vorhanden sind. Damit wird
                verhindert, dass früher im System enthaltene Volumes
                automatisch ihren früheren Laufwerkbuchstaben und
                eingebundenen Ordnerpfadnamen zugeordnet werden,
                wenn sie dem System wieder hinzugefügt werden.

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten.
                Ohne den Parameter NOERR wird DiskPart bei einem Fehler
                mit dem entsprechenden Fehlercode beendet.

    Bei aktiviertem Feature für automatische Bereitstellung wird das
    Volume automatisch online geschaltet, und dem Volume wird ein
    Laufwerkbuchstabe und ein Volume-GUID-Pfad zugeordnet, wenn das
    Volume dem System hinzugefügt wird.
    In SAN-Konfigurationen (Storage Area Network) wird durch Deaktivieren des
    Features verhindert, dass Volumes automatisch online geschaltet werden und
    neuen, für das System sichtbaren Volumes Laufwerkbuchstaben oder
    Volume-GUID-Pfadnamen zugeordnet werden.

Beispiel:
    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=Polish
    Enables or disables the automount feature.

Syntax:  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      Enables LiberNT to automatically assign drive letters
                to volumes that are added to the system.

    DISABLE     Prevents LiberNT from automatically assigning drive letters
                to volumes that are added to the system.

    SCRUB       Removes mounted folder pathnames, drive letters, mounted
                folder directories, and registry settings, for volumes that
                are no longer in the system. This prevents volumes that were
                previously in the system from being automatically assigned
                their former drive letters and mounted folder pathnames when
                they are reintroduced to the system.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    When the AutoMount feature is enabled, LiberNT automatically brings the
    volume online and assigns a drive letter and a volume GUID pathname to
    the volume, when the volume is added to the system. In storage area network
    (SAN) configurations, disabling AutoMount prevents LiberNT from automatically
    onlining the volume and assigning drive letters or volume GUID pathnames
    to any new volumes that are visible to the system.

Example:

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=Portugese
    Enables or disables the automount feature.

Syntax:  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      Enables LiberNT to automatically assign drive letters
                to volumes that are added to the system.

    DISABLE     Prevents LiberNT from automatically assigning drive letters
                to volumes that are added to the system.

    SCRUB       Removes mounted folder pathnames, drive letters, mounted
                folder directories, and registry settings, for volumes that
                are no longer in the system. This prevents volumes that were
                previously in the system from being automatically assigned
                their former drive letters and mounted folder pathnames when
                they are reintroduced to the system.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    When the AutoMount feature is enabled, LiberNT automatically brings the
    volume online and assigns a drive letter and a volume GUID pathname to
    the volume, when the volume is added to the system. In storage area network
    (SAN) configurations, disabling AutoMount prevents LiberNT from automatically
    onlining the volume and assigning drive letters or volume GUID pathnames
    to any new volumes that are visible to the system.

Example:

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=Romanian
    Enables or disables the automount feature.

Syntax:  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      Enables LiberNT to automatically assign drive letters
                to volumes that are added to the system.

    DISABLE     Prevents LiberNT from automatically assigning drive letters
                to volumes that are added to the system.

    SCRUB       Removes mounted folder pathnames, drive letters, mounted
                folder directories, and registry settings, for volumes that
                are no longer in the system. This prevents volumes that were
                previously in the system from being automatically assigned
                their former drive letters and mounted folder pathnames when
                they are reintroduced to the system.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    When the AutoMount feature is enabled, LiberNT automatically brings the
    volume online and assigns a drive letter and a volume GUID pathname to
    the volume, when the volume is added to the system. In storage area network
    (SAN) configurations, disabling AutoMount prevents LiberNT from automatically
    onlining the volume and assigning drive letters or volume GUID pathnames
    to any new volumes that are visible to the system.

Example:

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=Russian
    Enables or disables the automount feature.

Syntax:  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      Enables LiberNT to automatically assign drive letters
                to volumes that are added to the system.

    DISABLE     Prevents LiberNT from automatically assigning drive letters
                to volumes that are added to the system.

    SCRUB       Removes mounted folder pathnames, drive letters, mounted
                folder directories, and registry settings, for volumes that
                are no longer in the system. This prevents volumes that were
                previously in the system from being automatically assigned
                their former drive letters and mounted folder pathnames when
                they are reintroduced to the system.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    When the AutoMount feature is enabled, LiberNT automatically brings the
    volume online and assigns a drive letter and a volume GUID pathname to
    the volume, when the volume is added to the system. In storage area network
    (SAN) configurations, disabling AutoMount prevents LiberNT from automatically
    onlining the volume and assigning drive letters or volume GUID pathnames
    to any new volumes that are visible to the system.

Example:

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=Albanian
    Enables or disables the automount feature.

Syntax:  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      Enables LiberNT to automatically assign drive letters
                to volumes that are added to the system.

    DISABLE     Prevents LiberNT from automatically assigning drive letters
                to volumes that are added to the system.

    SCRUB       Removes mounted folder pathnames, drive letters, mounted
                folder directories, and registry settings, for volumes that
                are no longer in the system. This prevents volumes that were
                previously in the system from being automatically assigned
                their former drive letters and mounted folder pathnames when
                they are reintroduced to the system.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    When the AutoMount feature is enabled, LiberNT automatically brings the
    volume online and assigns a drive letter and a volume GUID pathname to
    the volume, when the volume is added to the system. In storage area network
    (SAN) configurations, disabling AutoMount prevents LiberNT from automatically
    onlining the volume and assigning drive letters or volume GUID pathnames
    to any new volumes that are visible to the system.

Example:

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=Turkish
    Enables or disables the automount feature.

Syntax:  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      Enables LiberNT to automatically assign drive letters
                to volumes that are added to the system.

    DISABLE     Prevents LiberNT from automatically assigning drive letters
                to volumes that are added to the system.

    SCRUB       Removes mounted folder pathnames, drive letters, mounted
                folder directories, and registry settings, for volumes that
                are no longer in the system. This prevents volumes that were
                previously in the system from being automatically assigned
                their former drive letters and mounted folder pathnames when
                they are reintroduced to the system.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    When the AutoMount feature is enabled, LiberNT automatically brings the
    volume online and assigns a drive letter and a volume GUID pathname to
    the volume, when the volume is added to the system. In storage area network
    (SAN) configurations, disabling AutoMount prevents LiberNT from automatically
    onlining the volume and assigning drive letters or volume GUID pathnames
    to any new volumes that are visible to the system.

Example:

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=Chinese
    启用或禁用自动装入功能。

语法：  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      允许 LiberNT 为添加到系统的卷自动分配驱动器号。

    DISABLE     阻止 LiberNT 为添加到系统的卷自动分配驱动器号。

    SCRUB       删除不再位于系统中的卷的装入文件夹路径名、驱动器号、
                装入文件夹目录和注册表设置。这可防止以前在系统中的卷
                在重新引入系统时被自动分配以前的驱动器号和装入文件夹路径名。

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                就像未发生错误一样。如果不使用 NOERR 参数，
                发生错误会导致 DiskPart 退出并返回错误代码。

    启用自动装入功能后，在将卷添加到系统时，LiberNT 会自动使卷联机，
    并为该卷分配驱动器号和卷 GUID 路径名。在存储区域网络 (SAN)
    配置中，禁用自动装入可防止 LiberNT 自动使卷联机，
    并防止为系统可见的任何新卷分配驱动器号或卷 GUID 路径名。

示例：

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.
Language=Taiwanese
    啟用或停用自動掛接功能。

語法：  AUTOMOUNT [ENABLE] [DISABLE] [SCRUB] [NOERR]

    ENABLE      讓 LiberNT 自動將磁碟機代號指派給新增至系統的磁碟區。

    DISABLE     防止 LiberNT 自動將磁碟機代號指派給新增至系統的磁碟區。

    SCRUB       移除系統中已不存在之磁碟區的掛接資料夾路徑名稱、磁碟機代號、
                掛接資料夾目錄及登錄設定。這可避免先前曾在系統中的磁碟區
                在重新引入系統時，被自動指派先前的磁碟機代號與掛接資料夾路徑名稱。

    NOERR       僅供指令碼使用。發生錯誤時，DiskPart 會繼續處理命令，
                就如同未發生錯誤一般。若未使用 NOERR 參數，
                發生錯誤會導致 DiskPart 結束並傳回錯誤碼。

    啟用 AutoMount 功能時，在磁碟區新增至系統後，LiberNT 會自動使磁碟區上線，
    並將磁碟機代號和磁碟區 GUID 路徑名稱指派給該磁碟區。
    在存放區域網路 (SAN) 設定中，停用 AutoMount 可防止 LiberNT
    自動將磁碟區上線，並防止將磁碟機代號或磁碟區 GUID 路徑名稱
    指派給系統可見的任何新磁碟區。

範例：

    AUTOMOUNT
    AUTOMOUNT ENABLE
    AUTOMOUNT DISABLE
.


MessageId=10006
SymbolicName=MSG_COMMAND_BREAK
Severity=Informational
Facility=System
Language=English
<Add BREAK command help text here>
.
Language=German
<Add BREAK command help text here>
.
Language=Polish
<Add BREAK command help text here>
.
Language=Portugese
<Add BREAK command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda BREAK>
.
Language=Russian
<Add BREAK command help text here>
.
Language=Albanian
<Add BREAK command help text here>
.
Language=Turkish
<Add BREAK command help text here>
.
Language=Chinese
<在此添加 BREAK 命令帮助文本>
.
Language=Taiwanese
<在此新增 BREAK 命令說明文字>
.


MessageId=10007
SymbolicName=MSG_COMMAND_CLEAN
Severity=Informational
Facility=System
Language=English
    Removes any and all partition or volume formatting from the disk with
    focus.

Syntax:  CLEAN [ALL]

    ALL         Specifies that each and every byte\sector on the disk is set to
                zero, which completely deletes all data contained on the disk.

    On master boot record (MBR) disks, only the MBR partitioning information
    and hidden sector information are overwritten. On GUID partition table
    (GPT) disks, the GPT partitioning information, including the Protective
    MBR, is overwritten. If the ALL parameter is not used, the first 1MB
    and the last 1MB of the disk are zeroed. This erases any disk formatting 
    that had been previously applied to the disk. The disk's state after 
    cleaning the disk is 'UNINITIALIZED'.

Example:

    CLEAN
.
Language=German
    Entfernt alle Partitions- oder Volumeformatierungen von dem Datenträger
    mit dem Fokus.

Syntax:  CLEAN [ALL]

    ALL         Gibt an, dass jedes Byte\jeder Sektor auf dem Datenträger
                auf Null gesetzt wird. Damit werden alle auf dem Datenträger
                enthaltenen Daten vollständig gelöscht.

    Auf MBR-Datenträgern (Master Boot Record) werden nur MBR-
    Partitionierungsinformationen und Informationen zu ausgeblendeten
    Sektoren überschrieben. Auf GUID-Partitionstabellen-Datenträgern
    (GPT) werden die GPT-Partitionierungsinformationen (einschließlich
    Schutz-MBR) überschrieben. If the ALL parameter is not used, the first 1MB
    and the last 1MB of the disk are zeroed. This erases any disk formatting 
    that had been previously applied to the disk. The disk's state after 
    cleaning the disk is 'UNINITIALIZED'.

Beispiel:

    CLEAN
.
Language=Polish
    Usuwa wszelkie formatowanie partycji lub woluminów z dysku mającego
    fokus.

Składnia:  CLEAN [ALL]

    ALL         Określa, że każdy bajt/sektor na dysku zostaje ustawiony
                na zero, co całkowicie usuwa wszystkie dane zawarte na dysku.

    Na dyskach z głównym rekordem rozruchowym (MBR) są zastępowane tylko
    informacje o partycjonowaniu MBR i ukrytych sektorach. Na dyskach
    z tablicą partycji GUID (GPT) są zastępowane informacje
    o partycjonowaniu GPT, łącznie z ochronnym rekordem MBR. Jeśli parametr
    ALL nie zostanie użyty, 1 MB na początku i na końcu dysku jest zerowany. 
    Powoduje to wymazanie formatowania poprzednio stosowanego na dysku. 
    Stanem dysku po jego czyszczeniu jest stan 'NIEZAINICJOWANY'.

Przykład:

    CLEAN
.
Language=Portugese
    Removes any and all partition or volume formatting from the disk with
    focus.

Syntax:  CLEAN [ALL]

    ALL         Specifies that each and every byte\sector on the disk is set to
                zero, which completely deletes all data contained on the disk.

    On master boot record (MBR) disks, only the MBR partitioning information
    and hidden sector information are overwritten. On GUID partition table
    (GPT) disks, the GPT partitioning information, including the Protective
    MBR, is overwritten. If the ALL parameter is not used, the first 1MB
    and the last 1MB of the disk are zeroed. This erases any disk formatting 
    that had been previously applied to the disk. The disk's state after 
    cleaning the disk is 'UNINITIALIZED'.

Example:

    CLEAN
.
Language=Romanian
    Șterge orice și întreaga formatare a partiției sau a volumului din
    discul în cauză.

Sintaxă:  CLEAN [ALL]

    ALL         Specifică faptul că fiecare octet/sector de pe disc este setat
                pe zero, ceea ce șterge complet toate datele conținute pe disc.

    Pe discurile cu Registrul principal de inițializare (MBR), sunt suprascrise
    numai informațiile despre partiționarea MBR și informațiile despre
    sectoarele ascunse. Pe discurile cu tabel de partiție GUID (GPT),
    informațiile de partiționare GPT, incluzând MBR protectiv, sunt
    suprascrise. Dacă parametrul ALL nu e folosit, primul 1 Mo și ultimul 1 Mo
    al discului sunt puse la valoarea zero. Aceasta șterge orice formatare a
    discului ce a fost aplicată anterior discului. Starea discului după ce
    este curățat discul este „UNINITIALIZED” (neinițializat).

De exemplu:

    CLEAN
.
Language=Russian
    Removes any and all partition or volume formatting from the disk with
    focus.

Syntax:  CLEAN [ALL]

    ALL         Specifies that each and every byte\sector on the disk is set to
                zero, which completely deletes all data contained on the disk.

    On master boot record (MBR) disks, only the MBR partitioning information
    and hidden sector information are overwritten. On GUID partition table
    (GPT) disks, the GPT partitioning information, including the Protective
    MBR, is overwritten. If the ALL parameter is not used, the first 1MB
    and the last 1MB of the disk are zeroed. This erases any disk formatting 
    that had been previously applied to the disk. The disk's state after 
    cleaning the disk is 'UNINITIALIZED'.

Example:

    CLEAN
.
Language=Albanian
    Removes any and all partition or volume formatting from the disk with
    focus.

Syntax:  CLEAN [ALL]

    ALL         Specifies that each and every byte\sector on the disk is set to
                zero, which completely deletes all data contained on the disk.

    On master boot record (MBR) disks, only the MBR partitioning information
    and hidden sector information are overwritten. On GUID partition table
    (GPT) disks, the GPT partitioning information, including the Protective
    MBR, is overwritten. If the ALL parameter is not used, the first 1MB
    and the last 1MB of the disk are zeroed. This erases any disk formatting 
    that had been previously applied to the disk. The disk's state after 
    cleaning the disk is 'UNINITIALIZED'.

Example:

    CLEAN
.
Language=Turkish
    Removes any and all partition or volume formatting from the disk with
    focus.

Syntax:  CLEAN [ALL]

    ALL         Specifies that each and every byte\sector on the disk is set to
                zero, which completely deletes all data contained on the disk.

    On master boot record (MBR) disks, only the MBR partitioning information
    and hidden sector information are overwritten. On GUID partition table
    (GPT) disks, the GPT partitioning information, including the Protective
    MBR, is overwritten. If the ALL parameter is not used, the first 1MB
    and the last 1MB of the disk are zeroed. This erases any disk formatting 
    that had been previously applied to the disk. The disk's state after 
    cleaning the disk is 'UNINITIALIZED'.

Example:

    CLEAN
.
Language=Chinese
    从具有焦点的磁盘中删除所有分区或卷格式化。

语法：  CLEAN [ALL]

    ALL         指定将磁盘上的每个字节/扇区都设置为零，
                这将完全删除磁盘上包含的所有数据。

    在主引导记录 (MBR) 磁盘上，仅覆盖 MBR 分区信息和隐藏扇区信息。
    在 GUID 分区表 (GPT) 磁盘上，将覆盖 GPT 分区信息（包括保护性 MBR）。
    如果不使用 ALL 参数，则将磁盘的前 1MB 和后 1MB 清零。
    这会清除先前应用于磁盘的任何磁盘格式。
    清除磁盘后，磁盘的状态为“未初始化”。

示例：

    CLEAN
.
Language=Taiwanese
    從已選擇的磁碟上移除所有磁碟分割或磁碟區格式。

語法:  CLEAN [ALL]

    ALL         指定將磁碟上每個位元組/磁區設定為零，
                即完全刪除磁碟上包含的所有資料。

    在主開機記錄 (MBR) 磁碟上，只會覆寫 MBR 磁碟分割資訊和隱藏的磁區資訊。
    在 GUID 磁碟分割表格 (GPT) 磁碟上，會覆寫 GPT 磁碟分割資訊，
    包括保護性 MBR。
    如果沒有使用 ALL 參數，會將磁碟的最前 1MB 和最後 1MB 設定為零。
    這會清除先前套用到該磁碟的任何磁碟格式。
    清除磁碟以後，磁碟狀態會變為 '未初始化'。

範例:

    CLEAN
.


MessageId=10008
SymbolicName=MSG_COMMAND_COMPACT
Severity=Informational
Facility=System
Language=English
<Add COMPACT command help text here>
.
Language=German
<Add COMPACT command help text here>
.
Language=Polish
<Add COMPACT command help text here>
.
Language=Portugese
<Add COMPACT command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda COMPACT>
.
Language=Russian
<Add COMPACT command help text here>
.
Language=Albanian
<Add COMPACT command help text here>
.
Language=Turkish
<Add COMPACT command help text here>
.
Language=Chinese
<在此添加 COMPACT 命令帮助文本>
.
Language=Taiwanese
<在此新增 COMPACT 命令說明文字>
.


MessageId=10010
SymbolicName=MSG_COMMAND_CONVERT_GPT
Severity=Informational
Facility=System
Language=English
    Converts a disk with an MBR (Master Boot Record) partition table
    into a disk with a GPT (GUID partititon table) partititon table.

Syntax:  CONVERT GPT [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    An MBR disk must be selected for this operation to succeed.

    The disk must have a minimum size of 128 MB.

    Important:
        Only empty disks can be converted to GPT. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT GPT
.
Language=German
    Konvertiert einen Datenträger mit MBR (Master Boot Record) Partitionstabelle
    in einen Datenträger mit GPT (GUID Partititionstabelle) Partititonstabelle.

Syntax:  CONVERT GPT [NOERR]

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten.
                Ohne den Parameter NOERR wird DiskPart bei einem Fehler mit
                dem entsprechenden Fehlercode beendet.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    MBR-Datenträger ausgewählt sein.

    Der Datenträger muss eine minimale Größe von 128 MB haben.

    Wichtig:
        Nur ein leerer Datenträger kann in einen GPT-Datenträger konvertiert
        werden. Sichern Sie alle Daten und löschen Sie alle Partitionen und
        Volumes bevor Sie den Datenträger konvertieres.

Beispiel:
    CONVERT GPT
.
Language=Polish
    Converts a disk with an MBR (Master Boot Record) partition table
    into a disk with a GPT (GUID partititon table) partititon table.

Syntax:  CONVERT GPT [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    An MBR disk must be selected for this operation to succeed.

    The disk must have a minimum size of 128 MB.

    Important:
        Only empty disks can be converted to GPT. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT GPT
.
Language=Portugese
    Converts a disk with an MBR (Master Boot Record) partition table
    into a disk with a GPT (GUID partititon table) partititon table.

Syntax:  CONVERT GPT [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    An MBR disk must be selected for this operation to succeed.

    The disk must have a minimum size of 128 MB.

    Important:
        Only empty disks can be converted to GPT. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT GPT
.
Language=Romanian
    Converts a disk with an MBR (Master Boot Record) partition table
    into a disk with a GPT (GUID partititon table) partititon table.

Syntax:  CONVERT GPT [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    An MBR disk must be selected for this operation to succeed.

    The disk must have a minimum size of 128 MB.

    Important:
        Only empty disks can be converted to GPT. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT GPT
.
Language=Russian
    Converts a disk with an MBR (Master Boot Record) partition table
    into a disk with a GPT (GUID partititon table) partititon table.

Syntax:  CONVERT GPT [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    An MBR disk must be selected for this operation to succeed.

    The disk must have a minimum size of 128 MB.

    Important:
        Only empty disks can be converted to GPT. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT GPT
.
Language=Albanian
    Converts a disk with an MBR (Master Boot Record) partition table
    into a disk with a GPT (GUID partititon table) partititon table.

Syntax:  CONVERT GPT [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    An MBR disk must be selected for this operation to succeed.

    The disk must have a minimum size of 128 MB.

    Important:
        Only empty disks can be converted to GPT. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT GPT
.
Language=Turkish
    Converts a disk with an MBR (Master Boot Record) partition table
    into a disk with a GPT (GUID partititon table) partititon table.

Syntax:  CONVERT GPT [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    An MBR disk must be selected for this operation to succeed.

    The disk must have a minimum size of 128 MB.

    Important:
        Only empty disks can be converted to GPT. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT GPT
.
Language=Chinese
    将带有 MBR（主引导记录）分区表的磁盘转换为
    带有 GPT（GUID 分区表）分区表的磁盘。

语法：  CONVERT GPT [NOERR]

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                就像未发生错误一样。如果不使用 NOERR 参数，
                发生错误会导致 DiskPart 退出并返回错误代码。

    必须选择一个 MBR 磁盘，此操作才能成功。

    磁盘的最小大小必须为 128 MB。

    重要提示：
        只有空磁盘才能转换为 GPT。转换磁盘之前，
        请备份所有数据并删除所有分区或卷。

示例：
    CONVERT GPT
.
Language=Taiwanese
    將具有 MBR（主開機記錄）磁碟分割表格的磁碟轉換為
    具有 GPT（GUID 磁碟分割表格）磁碟分割表格的磁碟。

語法：  CONVERT GPT [NOERR]

    NOERR       僅供指令碼使用。發生錯誤時，DiskPart 會繼續處理命令，
                就如同未發生錯誤一般。若未使用 NOERR 參數，
                發生錯誤會導致 DiskPart 結束並傳回錯誤碼。

    必須選取 MBR 磁碟，此作業才能成功。

    磁碟大小必須至少為 128 MB。

    重要：
        只有空白磁碟才能轉換為 GPT。轉換磁碟前，
        請備份所有資料並刪除所有磁碟分割或磁碟區。

範例：
    CONVERT GPT
.


MessageId=10011
SymbolicName=MSG_COMMAND_CONVERT_MBR
Severity=Informational
Facility=System
Language=English
    Converts a disk with a GPT (GUID partititon table) partition table
    into a disk with an MBR (Master Boot Record) partititon table.

Syntax:  CONVERT MBR [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A GPT disk must be selected for this operation to succeed.

    Important:
        Only empty disks can be converted to MBR. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT MBR
.
Language=German
    Konvertiert einen Datenträger mit GPT (GUID Partititionstabelle) Partitionstabelle
    in einen Datenträger mit MBR (Master Boot Record) Partititonstabelle.

Syntax:  CONVERT MBR [NOERR]

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten.
                Ohne den Parameter NOERR wird DiskPart bei einem Fehler mit
                dem entsprechenden Fehlercode beendet.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    GPT-Datenträger ausgewählt sein.

    Wichtig:
        Nur ein leerer Datenträger kann in einen MBR-Datenträger konvertiert
        werden. Sichern Sie alle Daten und löschen Sie alle Partitionen und
        Volumes bevor Sie den Datenträger konvertieres.

Beispiel:
    CONVERT MBR
.
Language=Polish
    Converts a disk with a GPT (GUID partititon table) partition table
    into a disk with an MBR (Master Boot Record) partititon table.

Syntax:  CONVERT MBR [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A GPT disk must be selected for this operation to succeed.

    Important:
        Only empty disks can be converted to MBR. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT MBR
.
Language=Portugese
    Converts a disk with a GPT (GUID partititon table) partition table
    into a disk with an MBR (Master Boot Record) partititon table.

Syntax:  CONVERT MBR [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A GPT disk must be selected for this operation to succeed.

    Important:
        Only empty disks can be converted to MBR. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT MBR
.
Language=Romanian
    Converts a disk with a GPT (GUID partititon table) partition table
    into a disk with an MBR (Master Boot Record) partititon table.

Syntax:  CONVERT MBR [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A GPT disk must be selected for this operation to succeed.

    Important:
        Only empty disks can be converted to MBR. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT MBR
.
Language=Russian
    Converts a disk with a GPT (GUID partititon table) partition table
    into a disk with an MBR (Master Boot Record) partititon table.

Syntax:  CONVERT MBR [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A GPT disk must be selected for this operation to succeed.

    Important:
        Only empty disks can be converted to MBR. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT MBR
.
Language=Albanian
    Converts a disk with a GPT (GUID partititon table) partition table
    into a disk with an MBR (Master Boot Record) partititon table.

Syntax:  CONVERT MBR [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A GPT disk must be selected for this operation to succeed.

    Important:
        Only empty disks can be converted to MBR. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT MBR
.
Language=Turkish
    Converts a disk with a GPT (GUID partititon table) partition table
    into a disk with an MBR (Master Boot Record) partititon table.

Syntax:  CONVERT MBR [NOERR]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A GPT disk must be selected for this operation to succeed.

    Important:
        Only empty disks can be converted to MBR. Backup all data and delete all
        partitions or volumes before you convert the disk.

Example:
    CONVERT MBR
.
Language=Chinese
    将带有 GPT（GUID 分区表）分区表的磁盘转换为带有 MBR（主启动记录）
    分区表的磁盘。

语法：CONVERT MBR [NOERR]

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                如同未发生错误一样。如果未使用 NOERR 参数，
                遇到错误会导致 DiskPart 退出并返回错误代码。

    必须先选择一个 GPT 磁盘，此操作才能成功。

    重要：
        只有空磁盘才能转换为 MBR。在转换磁盘之前，请备份所有数据
        并删除所有分区或卷。

示例：
    CONVERT MBR
.
Language=Taiwanese
    將具有 GPT (GUID 磁碟分割表格) 磁碟分割表格的磁碟轉換為具有 MBR
    (主開機記錄) 磁碟分割表格的磁碟。

語法：CONVERT MBR [NOERR]

    NOERR       僅限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束並傳回錯誤碼。

    必須先選擇一個 GPT 磁碟，這個操作才能成功。

    重要：
        只有空的磁碟才能轉換為 MBR。轉換磁碟前，請先備份所有資料並刪除
        所有磁碟分割或磁碟區。

範例：
    CONVERT MBR
.


MessageId=10012
SymbolicName=MSG_COMMAND_CREATE_PARTITION_EFI
Severity=Informational
Facility=System
Language=English
    Creates an Extensible Firmware Interface (EFI) system partition on a GUID
    partition table (GPT) disk.

Syntax:  CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus is given to the new
    partition.

    A basic GPT disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EFI SIZE=1000
.
Language=German
    Erstellt eine EFI-Systempartition (Extensible Firmware Interface)
    auf einem GPT-Datenträger (GPT = GUID-Partitionstabelle).

Syntax:  CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    Die Größe der Partition in MB. Falls keine Größe angegeben
                ist, wird die Partition erweitert, bis im aktuellen Bereich
                kein freier Speicherplatz mehr vorhanden ist.

    OFFSET=<N>  Das Offset, in Kilobytes (KB), an dem die Partition
                erstellt wird. Falls kein Offset angegeben ist, wird
                die Partition im ersten Datenträgerbereich angelegt, der
                eine ausreichende Größe für die Partition hat.

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten. Ohne den Parameter NOERR wird DiskPart bei
                einem Fehler mit dem entsprechenden Fehlercode beendet.

    Nachdem die Partition erstellt wurde, erhält die neue Partition
    den Fokus.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    GPT-Basisdatenträger ausgewählt sein.

Beispiel:

    CREATE PARTITION EFI SIZE=1000
.
Language=Polish
    Creates an Extensible Firmware Interface (EFI) system partition on a GUID
    partition table (GPT) disk.

Syntax:  CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus is given to the new
    partition.

    A basic GPT disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EFI SIZE=1000
.
Language=Portugese
    Creates an Extensible Firmware Interface (EFI) system partition on a GUID
    partition table (GPT) disk.

Syntax:  CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus is given to the new
    partition.

    A basic GPT disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EFI SIZE=1000
.
Language=Romanian
    Creates an Extensible Firmware Interface (EFI) system partition on a GUID
    partition table (GPT) disk.

Syntax:  CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus is given to the new
    partition.

    A basic GPT disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EFI SIZE=1000
.
Language=Russian
    Creates an Extensible Firmware Interface (EFI) system partition on a GUID
    partition table (GPT) disk.

Syntax:  CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus is given to the new
    partition.

    A basic GPT disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EFI SIZE=1000
.
Language=Albanian
    Creates an Extensible Firmware Interface (EFI) system partition on a GUID
    partition table (GPT) disk.

Syntax:  CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus is given to the new
    partition.

    A basic GPT disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EFI SIZE=1000
.
Language=Turkish
    Creates an Extensible Firmware Interface (EFI) system partition on a GUID
    partition table (GPT) disk.

Syntax:  CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus is given to the new
    partition.

    A basic GPT disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EFI SIZE=1000
.
Language=Chinese
    在 GUID 分区表（GPT）磁盘上创建可扩展固件接口（EFI）系统分区。

语法：CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    分区的大小（以 MB 为单位）。如果未指定大小，
                分区将一直延伸，直到当前区域中没有更多可用空间为止。

    OFFSET=<N>  创建分区所在的偏移量（以 KB 为单位）。如果未指定偏移量，
                分区将放置在第一个足够容纳它的磁盘盘区中。

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                如同未发生错误一样。如果未使用 NOERR 参数，
                遇到错误会导致 DiskPart 退出并返回错误代码。

    创建分区后，焦点将赋予新分区。

    必须先选择一个基本 GPT 磁盘，此操作才能成功。

示例：

    CREATE PARTITION EFI SIZE=1000
.
Language=Taiwanese
    在 GUID 磁碟分割表格 (GPT) 磁碟上建立可延伸韌體介面 (EFI) 系統磁碟分割。

語法：CREATE PARTITION EFI [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    磁碟分割大小 (單位為 MB)。如果沒有提供大小，
                磁碟分割會繼續延伸，直到目前區域中沒有任何可用空間為止。

    OFFSET=<N>  建立磁碟分割所在的位移 (單位為 KB)。如果沒有指定位移，
                磁碟分割會放在第一個足夠容納它的磁碟區段中。

    NOERR       僅限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束並傳回錯誤碼。

    在磁碟分割建立完成後，焦點會移至新的磁碟分割。

    必須先選擇一個基本 GPT 磁碟，這個操作才能成功。

範例：

    CREATE PARTITION EFI SIZE=1000
.


MessageId=10013
SymbolicName=MSG_COMMAND_CREATE_PARTITION_EXTENDED
Severity=Informational
Facility=System
Language=English
    Creates an extended partition on the disk with focus.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the extended partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition will start
                at the beginning of the first free space on the disk that
                is large enough to hold the new partition.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new partition. Only one extended partition can be created per disk. This
    command fails if you attempt to create an extended partition within another
    extended partition. You must create an extended partition before you can
    create logical partitions.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=German
    Erstellt eine erweiterte Partition auf dem Datenträger, der den Fokus
    besitzt.
    Gilt nur für MBR-Datenträger (Master Boot Record).

Syntax:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    Die Größe der Partition in MB. Falls keine Größe angegeben
                ist, wird die Partition erweitert, bis auf der erweiterten
                Partition kein freier Speicherplatz mehr vorhanden ist.

    OFFSET=<N>  Das Offset, in Kilobyte (KB), in dem die Partition
                erstellt wird. Wird kein Offset angegeben, beginnt die
                Partition am Anfang des ersten freien Speicherplatz auf dem
                Datenträger, der eine ausreichende Größe für die neue Partition
                besitzt.

    ALIGN=<N>   Wird normalerweise bei Hardware-RAID-Arrays mit logischen
                Gerätenummern (LUN) zur Verbesserung der Leistung verwendet. Das
                Offset der Partition ist ein Vielfaches von <N>. Bei Angabe des
                Parameters OFFSET wird dieser auf das nächste Vielfache von <N>
                gerundet.

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten.
                Ohne den Parameter NOERR wird DiskPart bei einem Fehler mit
                dem entsprechenden Fehlercode beendet.

    Nachdem die Partition erstellt wurde, wird der Fokus automatisch auf die
    neue Partition gesetzt. Auf jedem Datenträger kann jeweils nur eine
    erw. Partition erstellt werden. Dieser Befehl kann nicht ausgeführt
    werden, wenn versucht wird, eine erweiterte Partition innerhalb einer
    anderen erweiterten Partition zu erstellen. Sie müssen zuerst eine
    erweiterte Partition erstellen, bevor logische Partitionen erstellt werden
    können.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    MBR-Basisdatenträger ausgewählt werden.

Beispiel:

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=Polish
    Tworzy partycję rozszerzoną na dysku mającym fokus.
    Dotyczy tylko dysków z głównym rekordem rozruchowym (MBR).

Składnia:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    Rozmiar partycji w megabajtach (MB). Jeśli nie podano
                rozmiaru, partycja zajmuje całe wolne miejsce na partycji
                rozszerzonej.

    OFFSET=<N>  Przesunięcie w kilobajtach (KB), przy którym zostanie
                utworzona partycja. Jeśli nie podano przesunięcia, partycja
                zostanie umieszczona na początku pierwszego wolnego miejsca
                na dysku, w którym się zmieści.

    ALIGN=<N>   Zazwyczaj używany z numerami jednostek logicznych (LUN)
                sprzętowych macierzy RAID w celu poprawienia wydajności.
                Przesunięcie partycji będzie wielokrotnością liczby <N>.
                Jeśli nie określono parametru OFFSET, jest ono zaokrąglane
                do najbliższej wielokrotności liczby <N>.

    NOERR       Tylko do obsługi skryptów. Po wystąpieniu błędu program
                DiskPart kontynuuje przetwarzanie poleceń tak, jakby błąd
                nie wystąpił. W przypadku braku parametru NOERR błąd powoduje
                zakończenie działania programu DiskPart i zwrócenie
                kodu błędu.

    Po utworzeniu nowej partycji automatycznie otrzymuje ona fokus. Na każdym
    dysku można utworzyć tylko jedną partycję rozszerzoną. To polecenie
    zakończy się niepowodzeniem w przypadku próby utworzenia partycji
    rozszerzonej w obrębie innej partycji rozszerzonej. Konieczne jest
    utworzenie partycji rozszerzonej przed utworzeniem partycji logicznych.

    Aby operacja została wykonana pomyślnie, musi być wybrany podstawowy
    dysk MBR.

Przykład:

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=Portugese
    Creates an extended partition on the disk with focus.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the extended partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition will start
                at the beginning of the first free space on the disk that
                is large enough to hold the new partition.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new partition. Only one extended partition can be created per disk. This
    command fails if you attempt to create an extended partition within another
    extended partition. You must create an extended partition before you can
    create logical partitions.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=Romanian
    Crează o partiție extinsă pe discul în cauză.
    Se aplică doar la discurile cu Registrul principal de inițializare (MBR).

Sintaxă:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    Mărimea partiției în megaocteți (Mo). Dacă nu este dată nicio
                mărime, partiția continuă până când nu mai este spațiu liber
                în partiția extinsă.

    OFFSET=<N>  Decalajul, în kiloocteți (Ko), la care partiția este creată.
                Dacă nu este dat niciun decalaj, partiția va începe de la
                primul spațiu liber de pe disc ce este suficient de mare ca
                să țină noua partiție.

    ALIGN=<N>   De obicei, folosit cu matrici de dispozitive cu Număr de
                unitate logică (LUN) RAID pentru a îmbunătăți performanța.
                Decalajul partiției va fi un multiplu a lui <N>. Dacă este
                specificat parametrul OFFSET, va fi rotunjit la cel mai
                apropiat multiplu a lui <N>.

    NOERR       Doar pentru scriere de fișiere script. Când apare o eroare,
                programul DiskPart continuă să proceseze comenzi ca și când
                eroarea nu ar fi apărut. Fără parametrul NOERR, o eroare
                cauzează programul DiskPart să se închidă cu un cod de eroare.

    După ce a fost creată partiția, marcajul se mută automat pe noua
    partiție. Doar o singură partiție extinsă poate fi creată pe un disc.
    Această comandă eșuează dacă încercați să creați o partiție extinsă
    în altă partiție extinsă. Trebuie să creați o partiție extinsă
    înainte de a crea partiții logice.

    Un disc MBR de bază trebuie să fie selectat pentru ca această operațiune
    să aibă succes.

De exemplu:

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=Russian
    Creates an extended partition on the disk with focus.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the extended partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition will start
                at the beginning of the first free space on the disk that
                is large enough to hold the new partition.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new partition. Only one extended partition can be created per disk. This
    command fails if you attempt to create an extended partition within another
    extended partition. You must create an extended partition before you can
    create logical partitions.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=Albanian
    Creates an extended partition on the disk with focus.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the extended partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition will start
                at the beginning of the first free space on the disk that
                is large enough to hold the new partition.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new partition. Only one extended partition can be created per disk. This
    command fails if you attempt to create an extended partition within another
    extended partition. You must create an extended partition before you can
    create logical partitions.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=Turkish
    Creates an extended partition on the disk with focus.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more free
                space in the extended partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition will start
                at the beginning of the first free space on the disk that
                is large enough to hold the new partition.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new partition. Only one extended partition can be created per disk. This
    command fails if you attempt to create an extended partition within another
    extended partition. You must create an extended partition before you can
    create logical partitions.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=Chinese
    在具有焦点的磁盘上创建扩展分区。
    仅适用于主启动记录（MBR）磁盘。

语法：CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    分区的大小（以 MB 为单位）。如果未指定大小，
                分区将一直延伸，直到扩展分区中没有更多可用空间为止。

    OFFSET=<N>  创建分区所在的偏移量（以 KB 为单位）。如果未指定偏移量，
                分区将从磁盘上第一个足够容纳新分区的可用空间的开头开始。

    ALIGN=<N>   通常与硬件 RAID 逻辑单元号（LUN）阵列配合使用以提高性能。
                分区偏移量将是 <N> 的倍数。如果指定了 OFFSET 参数，
                它将舍入到最接近的 <N> 的倍数。

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                如同未发生错误一样。如果未使用 NOERR 参数，
                遇到错误会导致 DiskPart 退出并返回错误代码。

    创建分区后，焦点会自动移至新分区。每个磁盘只能创建一个扩展分区。
    如果尝试在另一个扩展分区中创建扩展分区，此命令将会失败。
    必须先创建扩展分区，然后才能创建逻辑分区。

    必须先选择一个基本 MBR 磁盘，此操作才能成功。

示例：

    CREATE PARTITION EXTENDED SIZE=1000
.
Language=Taiwanese
    在已選擇的磁碟上建立一個延伸磁碟分割。
	只適用於主開機記錄 (MBR) 磁碟。

語法:  CREATE PARTITION EXTENDED [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    磁碟分割大小 (單位為 MB)。如果沒有提供大小，
                磁碟分割會繼續，直至目前區域沒有任何可用空間。

    OFFSET=<N>  建立磁碟分割所在的位移 (單位為 KB)。如果沒有指定位移，
                磁碟分割會從磁碟上可容納新磁碟分割的
                第一個可用空間的開頭開始。

    ALIGN=<N>   通常與硬體 RAID 邏輯單元編號 (LUN) 陣列搭配使用以增進效能。
                延伸位移將會是 <N> 的倍數。如果指定了 OFFSET 參數，
                它會取至最接近的 <N> 的倍數。

    NOERR       只限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束，並傳回錯誤碼。

    在磁碟分割建立完成後，焦點將自動給予新磁碟分割。
    每個磁碟只能建立一個延伸磁碟分割。如果您嘗試在一個延伸磁碟分割中
    建立另一個延伸磁碟分割，命令將會執行失敗。
    您必須先建立一個延伸磁碟分割，然後才能建立邏輯磁碟分割。

    您必須先選擇基本 MBR 磁碟，才能完成這個操作。

範例:

    CREATE PARTITION EXTENDED SIZE=1000
.


MessageId=10014
SymbolicName=MSG_COMMAND_CREATE_PARTITION_LOGICAL
Severity=Informational
Facility=System
Language=English
    Creates a logical partition in an extended partition.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If you
                specify a size for the logical partition, it must be smaller
                than the extended partition. If no size is given, the partition
                continues until there is no more free space in the extended
                partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new logical partition.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=German
    Erstellt eine logische Partition in einer erweiterten Partition.
    Gilt nur für MBR-Datenträger (Master Boot Record).

Syntax:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    Die Größe der Partition in MB. Die Länge der Partition in MB.
                Die Länge der Partition in Byte entspricht mindestens dem durch
                N angegebenen Wert. Wenn Sie eine Größe für die logische
                Partition angeben, muss diese kleiner sein als die erweiterte
                Partition. Falls keine Größe angegeben ist, wird die Partition
                erweitert, bis sie den gesamten freien Speicherplatz im
                Bereich umfasst.

    OFFSET=<N>  Das Offset, in Kilobyte (KB), an dem die Partition erstellt
                wird. Falls kein Offset angegeben ist, wird die Partition im
                ersten Datenträgerbereich erstellt, der eine ausreichende Größe
                für die Partition hat.

    ALIGN=<N>   Wird normalerweise bei Hardware-RAID-Arrays mit logischen
                Gerätenummern (LUN) zur Verbesserung der Leistung verwendet. Das
                Offset der Partition ist ein Vielfaches von <N>. Bei Angabe des
                Parameters OFFSET wird dieser auf das nächste Vielfache von <N>
                gerundet.

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten. Ohne den Parameter NOERR wird DiskPart bei einem
                Fehler mit dem entsprechenden Fehlercode beendet.

    Nachdem die Partition erstellt wurde, wird der Fokus automatisch auf die
    neue logische Partition gesetzt.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    MBR-Basisdatenträger ausgewählt sein.

Beispiel:

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=Polish
    Tworzy partycję logiczną w obrębie partycji rozszerzonej.
    Dotyczy tylko dysków z głównym rekordem rozruchowym (MBR).

Składnia:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    Rozmiar partycji w megabajtach (MB). Partycja ma przynajmniej
                taki rozmiar w bajtach, jak podana liczba N.
                Określany rozmiar partycji logicznej musi być mniejszy od
                rozmiaru partycji rozszerzonej. Jeśli nie podano rozmiaru,
                partycja zajmuje całe wolne miejsce w bieżącym obszarze.

    OFFSET=<N>  Przesunięcie w kilobajtach (KB), przy którym zostanie utworzona
                partycja. Jeśli nie podano przesunięcia, partycja zostanie
                umieszczona w pierwszym zakresie dysku, w którym się zmieści.

    ALIGN=<N>   Zazwyczaj używany z numerami jednostek logicznych (LUN)
                sprzętowych macierzy RAID w celu poprawienia wydajności.
                Przesunięcie partycji będzie wielokrotnością liczby <N>.
                Jeśli nie określono parametru OFFSET, jest ono zaokrąglane
                do najbliższej wielokrotności liczby <N>.

    NOERR       Tylko do obsługi skryptów. Po wystąpieniu błędu program DiskPart
                kontynuuje przetwarzanie poleceń tak, jakby błąd nie wystąpił.
                W przypadku braku parametru NOERR błąd powoduje, zakończenie
                działania programu DiskPart i zwrócenie kodu błędu.

    Po utworzeniu nowej partycji logicznej automatycznie otrzymuje ona fokus.

    Aby operacja została wykonana pomyślnie, musi być wybrany podstawowy
    dysk MBR.

Przykład:

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=Portugese
    Creates a logical partition in an extended partition.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If you
                specify a size for the logical partition, it must be smaller
                than the extended partition. If no size is given, the partition
                continues until there is no more free space in the extended
                partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new logical partition.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=Romanian
    Crează o partiție logică într-o partiție extinsă.
    Se aplică doar la discurile cu Registrul principal de inițializare (MBR).

Sintaxă:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    Mărimea partiției în megaocteți (Mo). Partiția e cel puțin
                la fel de mare în octeți ca numărul specificat de N. Dacă
                specificați o dimensiune pentru partiția logică, aceasta
                trebuie să fie mai mică decât partiția logică. Dacă nu este
                dată nicio mărime, partiția continuă până când nu mai este
                spațiu liber pe partiția extinsă.

    OFFSET=<N>  Decalajul, în kiloocteți (Ko), la care partiția e creată.
                Dacă nu este dat niciun decalaj, partiția e situată pe prima
                expansiune a discului ce e suficient de mare ca să o țină.

    ALIGN=<N>   Folosită de obicei cu Numărul unității logice (LUN) RAID
                a șirurilor de dispozitive pentru a îmbunătăți performanța.
                Decalajul partiției va fi un multiplu a lui <N>. Dacă
                parametrul OFFSET este specificat, va fi rotunjit la cel mai
                apropiat multiplu a lui <N>.
                                                
    NOERR       Doar pentru scriere de fișiere script. Când apare o eroare,
                programul DiskPart continuă să proceseze comenzi ca și când
                eroarea nu ar fi apărut. Fără parametrul NOERR, o eroare
                cauzează programul DiskPart să se închidă cu un cod de eroare.

    După ce a fost creată partiția, marcajul se mută automat pe
    noua partiție logică.

    Un disc MBR de bază trebuie să fie selectat pentru ca această operațiune
    să reușească.

De exemplu:

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=Russian
    Creates a logical partition in an extended partition.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If you
                specify a size for the logical partition, it must be smaller
                than the extended partition. If no size is given, the partition
                continues until there is no more free space in the extended
                partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new logical partition.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=Albanian
    Creates a logical partition in an extended partition.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If you
                specify a size for the logical partition, it must be smaller
                than the extended partition. If no size is given, the partition
                continues until there is no more free space in the extended
                partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new logical partition.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=Turkish
    Creates a logical partition in an extended partition.
    Applies to master boot record (MBR) disks only.

Syntax:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If you
                specify a size for the logical partition, it must be smaller
                than the extended partition. If no size is given, the partition
                continues until there is no more free space in the extended
                partition.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After the partition has been created, the focus automatically shifts to the
    new logical partition.

    A basic MBR disk must be selected for this operation to succeed.

Example:

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=Chinese
    在扩展分区中创建逻辑分区。
    仅适用于主启动记录（MBR）磁盘。

语法：CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    分区的大小（以 MB 为单位）。分区的字节大小至少为 N 指定的
                数值。如果为逻辑分区指定大小，则该大小必须小于扩展分区。
                如果未指定大小，分区将一直延伸，直到扩展分区中没有更多
                可用空间为止。

    OFFSET=<N>  创建分区所在的偏移量（以 KB 为单位）。如果未指定偏移量，
                分区将放置在第一个足够容纳它的磁盘盘区中。

    ALIGN=<N>   通常与硬件 RAID 逻辑单元号（LUN）阵列配合使用以提高性能。
                分区偏移量将是 <N> 的倍数。如果指定了 OFFSET 参数，
                它将舍入到最接近的 <N> 的倍数。

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                如同未发生错误一样。如果未使用 NOERR 参数，
                遇到错误会导致 DiskPart 退出并返回错误代码。

    创建分区后，焦点会自动移至新的逻辑分区。

    必须先选择一个基本 MBR 磁盘，此操作才能成功。

示例：

    CREATE PARTITION LOGICAL SIZE=1000
.
Language=Taiwanese
    在延伸磁碟分割內建立一個邏輯磁碟分割。
    只適用於主開機記錄 (MBR) 磁碟。

語法:  CREATE PARTITION LOGICAL [SIZE=<N>] [OFFSET=<N>] [ALIGN=<N>] [NOERR]

    SIZE=<N>    磁碟分割大小 (單位為 MB)。磁碟分割的大小至少為 N 所指定的
                大小 (位元組)。如果您指定邏輯磁碟分割的大小，它必須小於
                延伸磁碟分割。如果沒有提供大小，磁碟分割會繼續，
                直至延伸磁碟分割沒有任何可用空間。

    OFFSET=<N>  建立磁碟分割所在的位移 (單位為 KB)。如果沒有指定位移，
                磁碟分割會從磁碟上可容納新磁碟分割的
                第一個可用空間的開頭開始。

    ALIGN=<N>   通常與硬體 RAID 邏輯單元編號 (LUN) 陣列搭配使用以增進效能。
                延伸位移將會是 <N> 的倍數。如果指定了 OFFSET 參數，
                它會取至最接近的 <N> 的倍數。

    NOERR       只限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束，並傳回錯誤碼。

    在磁碟分割建立完成後，焦點將自動給予新的邏輯磁碟分割。

    您必須先選擇基本 MBR 磁碟，才能完成這個操作。

範例:

    CREATE PARTITION LOGICAL SIZE=1000
.


MessageId=10015
SymbolicName=MSG_COMMAND_CREATE_PARTITION_MSR
Severity=Informational
Facility=System
Language=English
    Creates a Microsoft Reserved (MSR) partition on a GUID partition table
    (GPT) disk.

Syntax:  CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If no
                size is given, the partition continues until there is no more
                free space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A basic GPT disk must be selected for this operation to succeed.

    Caution:

        Be very careful when using this command. Because GPT disks require a
        specific partition layout, creating Microsoft Reserved partitions could
        cause the disk to become unreadable. On GPT disks that are used to boot
        LiberNT, the EFI System partition is the first partition on the disk,
        followed by the Microsoft Reserved partition. GPT disks used only for
        data storage do not have an EFI System partition, in which case the
        Microsoft Reserved partition is the first partition.

    LiberNT does not online Microsoft Reserved partitions. You cannot store data
    on them and you cannot delete them.

Example:

    CREATE PARTITION MSR SIZE=1000
.
Language=German
    Erstellt eine MSR-Partition (Microsoft Reserved) auf einem GPT-Datenträger
    (GPT = GUID-Partitionstabelle).

Syntax:  CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    Die Größe der Partition in MB. Die Länge der Partition in
                Byte entspricht mindestens dem durch N angegebenen Wert. Falls
                keine Größe angegeben ist, wird die Partition erweitert, bis
                sie den gesamten freien Speicherplatz im aktuellen Bereich
                umfasst.

    OFFSET=<N>  Das Offset, in Kilobyte (KB), an dem die Partition erstellt
                wird. Falls kein Offset angegeben ist, wird die Partition im
                ersten Datenträgerbereich erstellt, der eine ausreichende Größe
                für die Partition hat.

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht.
                Ohne den Parameter NOERR wird DiskPart bei einem Fehler mit dem
                entsprechenden Fehlercode beendet.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein GPT-
    Basisdatenträger ausgewählt sein.

    Achtung:

        Gehen Sie bei Verwendung dieses Befehls mit äußerster Vorsicht vor.
        Da GPT-Datenträger ein bestimmtes Partitionslayout erfordern, könnte
        der Datenträger beim Erstellen von MSR-Partitionen unlesbar werden.
        Auf GPT-Datenträgern, die zum Starten von LiberNT verwendet werden, ist
        die EFI-Systempartition die erste Partition auf dem Datenträger,
        gefolgt von der MSR-Partition. GPT-Datenträger, die nur zum Speichern
        von Daten verwendet werden, haben keine, EFI-Systempartition. Die
        MSR-Partition ist daher in einem solchen Fall die erste Partition.

    Von LiberNT werden online keine MSR-Partitionen bereitgestellt.
    Auf MSR-Partitionen können Sie keine Daten speichern, und Sie können
    MSR-Partitionen nicht löschen.

Beispiel:

    CREATE PARTITION MSR SIZE=1000
.
Language=Polish
    Creates a Microsoft Reserved (MSR) partition on a GUID partition table
    (GPT) disk.

Syntax:  CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If no
                size is given, the partition continues until there is no more
                free space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A basic GPT disk must be selected for this operation to succeed.

    Caution:

        Be very careful when using this command. Because GPT disks require a
        specific partition layout, creating Microsoft Reserved partitions could
        cause the disk to become unreadable. On GPT disks that are used to boot
        LiberNT, the EFI System partition is the first partition on the disk,
        followed by the Microsoft Reserved partition. GPT disks used only for
        data storage do not have an EFI System partition, in which case the
        Microsoft Reserved partition is the first partition.

    LiberNT does not online Microsoft Reserved partitions. You cannot store data
    on them and you cannot delete them.

Example:

    CREATE PARTITION MSR SIZE=1000
.
Language=Portugese
    Creates a Microsoft Reserved (MSR) partition on a GUID partition table
    (GPT) disk.

Syntax:  CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If no
                size is given, the partition continues until there is no more
                free space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A basic GPT disk must be selected for this operation to succeed.

    Caution:

        Be very careful when using this command. Because GPT disks require a
        specific partition layout, creating Microsoft Reserved partitions could
        cause the disk to become unreadable. On GPT disks that are used to boot
        LiberNT, the EFI System partition is the first partition on the disk,
        followed by the Microsoft Reserved partition. GPT disks used only for
        data storage do not have an EFI System partition, in which case the
        Microsoft Reserved partition is the first partition.

    LiberNT does not online Microsoft Reserved partitions. You cannot store data
    on them and you cannot delete them.

Example:

    CREATE PARTITION MSR SIZE=1000
.
Language=Romanian
    Creates a Microsoft Reserved (MSR) partition on a GUID partition table
    (GPT) disk.

Syntax:  CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If no
                size is given, the partition continues until there is no more
                free space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A basic GPT disk must be selected for this operation to succeed.

    Caution:

        Be very careful when using this command. Because GPT disks require a
        specific partition layout, creating Microsoft Reserved partitions could
        cause the disk to become unreadable. On GPT disks that are used to boot
        LiberNT, the EFI System partition is the first partition on the disk,
        followed by the Microsoft Reserved partition. GPT disks used only for
        data storage do not have an EFI System partition, in which case the
        Microsoft Reserved partition is the first partition.

    LiberNT does not online Microsoft Reserved partitions. You cannot store data
    on them and you cannot delete them.

Example:

    CREATE PARTITION MSR SIZE=1000
.
Language=Russian
    Creates a Microsoft Reserved (MSR) partition on a GUID partition table
    (GPT) disk.

Syntax:  CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If no
                size is given, the partition continues until there is no more
                free space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A basic GPT disk must be selected for this operation to succeed.

    Caution:

        Be very careful when using this command. Because GPT disks require a
        specific partition layout, creating Microsoft Reserved partitions could
        cause the disk to become unreadable. On GPT disks that are used to boot
        LiberNT, the EFI System partition is the first partition on the disk,
        followed by the Microsoft Reserved partition. GPT disks used only for
        data storage do not have an EFI System partition, in which case the
        Microsoft Reserved partition is the first partition.

    LiberNT does not online Microsoft Reserved partitions. You cannot store data
    on them and you cannot delete them.

Example:

    CREATE PARTITION MSR SIZE=1000
.
Language=Albanian
    Creates a Microsoft Reserved (MSR) partition on a GUID partition table
    (GPT) disk.

Syntax:  CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If no
                size is given, the partition continues until there is no more
                free space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A basic GPT disk must be selected for this operation to succeed.

    Caution:

        Be very careful when using this command. Because GPT disks require a
        specific partition layout, creating Microsoft Reserved partitions could
        cause the disk to become unreadable. On GPT disks that are used to boot
        LiberNT, the EFI System partition is the first partition on the disk,
        followed by the Microsoft Reserved partition. GPT disks used only for
        data storage do not have an EFI System partition, in which case the
        Microsoft Reserved partition is the first partition.

    LiberNT does not online Microsoft Reserved partitions. You cannot store data
    on them and you cannot delete them.

Example:

    CREATE PARTITION MSR SIZE=1000
.
Language=Turkish
    Creates a Microsoft Reserved (MSR) partition on a GUID partition table
    (GPT) disk.

Syntax:  CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). The partition is
                at least as big in bytes as the number specified by N. If no
                size is given, the partition continues until there is no more
                free space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is
                created. If no offset is given, the partition is placed in the
                first disk extent that is large enough to hold it.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A basic GPT disk must be selected for this operation to succeed.

    Caution:

        Be very careful when using this command. Because GPT disks require a
        specific partition layout, creating Microsoft Reserved partitions could
        cause the disk to become unreadable. On GPT disks that are used to boot
        LiberNT, the EFI System partition is the first partition on the disk,
        followed by the Microsoft Reserved partition. GPT disks used only for
        data storage do not have an EFI System partition, in which case the
        Microsoft Reserved partition is the first partition.

    LiberNT does not online Microsoft Reserved partitions. You cannot store data
    on them and you cannot delete them.

Example:

    CREATE PARTITION MSR SIZE=1000
.
Language=Chinese
    在 GUID 分区表（GPT）磁盘上创建 Microsoft 保留（MSR）分区。

语法：CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    分区的大小（以 MB 为单位）。分区的字节大小至少为 N 指定的
                数值。如果未指定大小，分区将一直延伸，直到当前区域中
                没有更多可用空间为止。

    OFFSET=<N>  创建分区所在的偏移量（以 KB 为单位）。如果未指定偏移量，
                分区将放置在第一个足够容纳它的磁盘盘区中。

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                如同未发生错误一样。如果未使用 NOERR 参数，
                遇到错误会导致 DiskPart 退出并返回错误代码。

    必须先选择一个基本 GPT 磁盘，此操作才能成功。

    注意：

        使用此命令时请务必格外小心。由于 GPT 磁盘需要特定的分区布局，
        创建 Microsoft 保留分区可能会导致磁盘无法读取。在用于启动
        LiberNT 的 GPT 磁盘上，EFI 系统分区是磁盘上的第一个分区，
        其次是 Microsoft 保留分区。仅用于数据存储的 GPT 磁盘没有
        EFI 系统分区，在这种情况下，Microsoft 保留分区是第一个分区。

    LiberNT 不会使 Microsoft 保留分区联机。您无法在其中存储数据，
    也无法将其删除。

示例：

    CREATE PARTITION MSR SIZE=1000
.
Language=Taiwanese
    在 GUID 磁碟分割表格 (GPT) 磁碟上建立 Microsoft 保留 (MSR) 磁碟分割。

語法：CREATE PARTITION MSR [SIZE=<N>] [OFFSET=<N>] [NOERR]

    SIZE=<N>    磁碟分割大小 (單位為 MB)。磁碟分割的大小至少為 N 所指定的
                大小 (位元組)。如果沒有提供大小，磁碟分割會繼續延伸，
                直到目前區域中沒有任何可用空間為止。

    OFFSET=<N>  建立磁碟分割所在的位移 (單位為 KB)。如果沒有指定位移，
                磁碟分割會放在第一個足夠容納它的磁碟區段中。

    NOERR       僅限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束並傳回錯誤碼。

    必須先選擇一個基本 GPT 磁碟，這個操作才能成功。

    注意：

        使用這個命令時請務必非常小心。因為 GPT 磁碟需要特定的磁碟分割
        配置，建立 Microsoft 保留磁碟分割可能會導致磁碟無法讀取。
        在用來啟動 LiberNT 的 GPT 磁碟上，EFI 系統磁碟分割是磁碟上的
        第一個磁碟分割，其次是 Microsoft 保留磁碟分割。僅用於資料儲存的
        GPT 磁碟沒有 EFI 系統磁碟分割，在這種情況下，Microsoft 保留
        磁碟分割就是第一個磁碟分割。

    LiberNT 不會讓 Microsoft 保留磁碟分割連線。您無法在其中儲存資料，
    也無法將其刪除。

範例：

    CREATE PARTITION MSR SIZE=1000
.


MessageId=10016
SymbolicName=MSG_COMMAND_CREATE_PARTITION_PRIMARY
Severity=Informational
Facility=System
Language=English
    Creates a primary partition on the basic disk with focus.

Syntax:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more
                unallocated space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ID={<BYTE> | <GUID>}

                Specifies the partition type.

                Intended for Original Equipment Manufacturer (OEM) use only.

                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. If this
                parameter is not specified for an MBR disk, the command creates
                a partition of type 0x06 (specifies no file system is installed).

                    LDM data partition:
                        0x42

                    Recovery partition:
                        0x27

                    Recognized OEM Ids:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition you want to create.
                Recognized GUIDs include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Recovery partition:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                If this parameter is not specified for a GPT disk, the command
                creates a basic data partition.

                Any partition type byte or GUID can be specified with this
                parameter. DiskPart does not check the partition type for
                validity except to ensure that it is a byte in hexadecimal form
                or a GUID.

                Caution:

                    Creating partitions with this parameter might cause your
                    computer to fail or be unable to start up. Unless you are
                    an OEM or an IT professional experienced with GPT disks, do
                    not create partitions on GPT disks using this parameter.
                    Instead, always use the CREATE PARTITION EFI command to
                    create EFI System partitions, the CREATE PARTITION MSR
                    command to create Microsoft Reserved partitions, and the
                    CREATE PARTITION PRIMARY command without this parameter to
                    create primary partitions on GPT disks.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After you create the partition, the focus automatically shifts to the new
    partition. The partition does not receive a drive letter. You must use the
    assign command to assign a drive letter to the partition.

    A basic disk must be selected for this operation to succeed.

    If a partition type is not specified, the disk is uninitialized and disk
    size is greater than 2TB, it will be initialized to GPT.

Example:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=German
    Erstellt eine primäre Partition auf dem Basisdatenträger, der den Fokus
    hat.

Syntax:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>]
            [ID={<BYTE> | <GUID>}] [ALIGN=<N>] [NOERR]

    SIZE=<N>    Die Größe der Partition in MB. Falls keine Größe angegeben ist,
                wird die Partition erweitert, bis sie den gesamten
                verfügbaren Speicherplatz im aktuellen Bereich umfasst.

    OFFSET=<N>  Das Offset, in Kilobyte (KB), an dem die Partition erstellt
                werden soll. Falls kein Offset angegeben ist, wird die
                Partition in der ersten Datenträgererweiterung platziert, die
                eine ausreichende Größe besitzt.

    ID={<BYTE> | <GUID>}

                Gibt den Partitionstyp an.

                Zur ausschließlichen Verwendung durch Originalgerätehersteller.

                Für MBR-Datenträger (Master Boot Record) können Sie für
                die Partition ein Partitionstypbyte im Hexadezimalformat
                angeben. Falls dieser Parameter für einen MBR-Datenträger
                nicht angegeben ist, erstellt der Befehl eine Partition des
                Typs 0x06 (gibt an, dass kein Dateisystem installiert ist).

                    LDM-Datenpartition:
                        0x42

                    Wiederherstellungspartition:
                        0x27

                    Erkannte OEM-IDs:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                Für GPT-Datenträger (GPT = GUID-Partitionstabelle) können Sie
                einen Partitionstyp-GUID für die zu erstellende Partition
                angeben. Zu den erkannten GUIDs gehören:

                    EFI-Systempartition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    MSR-Partition (Microsoft Reserved):
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    Basisdatenpartition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    LDM-Metadatenpartition auf einem dynamischen Datenträger:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM-Datenpartition auf einem dynamischen Datenträger:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Wiederherstellungspartition:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                Wenn dieser Parameter für einen GPT-Datenträger nicht angegeben
                ist, wird mit diesem Befehl eine Basisdatenpartition erstellt.

                Mit diesem Parameter kann ein beliebiger Partitionstyp
                oder ein beliebiger GUID angegeben werden. DiskPart überprüft
                die Gültigkeit dieses Partitions-GUIDs nicht. Es wird lediglich
                sichergestellt, dass es sich um ein Byte im Hexadezimalformat
                oder um einen GUID handelt.

                Vorsicht:

                    Das Erstellen von Partitionen mit diesem Parameter kann
                    dazu führen, dass der Computer fehlerhaft arbeitet oder
                    nicht mehr gestartet werden kann. Sofern Sie kein Original-
                    gerätehersteller oder IT-Fachmann sind, der mit GPT-Daten-
                    trägern vertraut ist, sollten Sie keine Partitionen auf
                    GPT-Datenträgern mit diesem Parameter erstellen.
                    Verwenden Sie stattdessen immer den Befehl
                    CREATE PARTITION EFI zum Erstellen von EFI-System-
                    Partitionen, den Befehl CREATE PARTITION MSR zum Erstellen
                    von MSR-Partitionen und den Befehl
                    CREATE PARTITION PRIMARY (ohne diesen Parameter) zum
                    Erstellen von primären Partitionen auf GPT-Datenträgern.

    ALIGN=<N>   Wird normalerweise bei Hardware-RAID-Arrays mit logischen
                Gerätenummern (LUN) zur Verbesserung der Leistung verwendet. Das
                Offset der Partition ist ein Vielfaches von <N>. Bei Angabe des
                Parameters OFFSET wird dieser auf das nächste Vielfache von <N>
                gerundet.

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten. Ohne den Parameter NOERR wird DiskPart bei
                einem Fehler mit dem entsprechenden Fehlercode beendet.

    Nachdem Sie die Partition erstellt haben, wird der Fokus automatisch auf
    die neue Partition gesetzt. Diese Partition erhält keinen Laufwerkbuch-
    staben. Sie müssen der Partition mit dem Befehl ASSIGN einen Laufwerkbuch-
    staben zuweisen.

    Damit dieser Vorgang erfolgreich durchgeführt werden kann, muss ein Basis-
    datenträger ausgewählt sein. Falls kein Partitionstyp angegeben ist, wird die Initialisierung
    des Datenträgers aufgehoben, und wenn der Datenträger größer ist als 2 TB,
    wird er für GPT initialisiert.

Beispiel:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=Polish
    Tworzy partycję podstawową na dysku podstawowym mającym fokus.

Składnia:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    Rozmiar partycji w megabajtach (MB). Jeśli nie podano
                rozmiaru, partycja zajmuje całe nieprzydzielone miejsce w
                bieżącym obszarze.

    OFFSET=<N>  Przesunięcie w kilobajtach, przy którym zostanie utworzona.
                partycja. Jeśli nie podano przesunięcia, partycja zostanie
                umieszczona w pierwszym zakresie dysku, w którym się zmieści.

    ID={<BYTE> | <GUID>}

                Określa typ partycji.

                Parametr przeznaczony tylko do użytku przez producentów
                oryginalnego sprzętu (OEM).

                W przypadku dysków z głównym rekordem rozruchowym (MBR) można
                dla partycji określić bajt typu partycji (szesnastkowo). Jeśli
                ten parametr nie zostanie określony dla dysku MBR, polecenie
                powoduje utworzenie partycji typu 0x06 (określa, że brak jest
                zainstalowanego systemu plików).

                    Partycja danych LDM:
                        0x42

                    Partycja odzyskiwania:
                        0x27

                    Rozpoznawane identyfikatory OEM:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                W przypadku dysków z tablicą partycji GUID (GPT) można
                określić identyfikator GUID typu partycji, która ma zostać
                utworzona. Rozpoznawane identyfikatory GUID są następujące:

                    Partycja systemowa EFI:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Partycja zastrzeżona firmy Microsoft:
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    Podstawowa partycja danych:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    Partycja metadanych LDM na dysku dynamicznym:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    Partycja danych LDM na dysku dynamicznym:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Partycja odzyskiwania:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                Jeśli ten parametr nie zostanie określony dla dysku GPT,
                polecenie utworzy podstawową partycję danych.

                Za pomocą tego parametru można określić dowolny bajt
                typu partycji lub identyfikator GUID. Program DiskPart nie
                sprawdza poprawności typu partycji. Sprawdza jedynie, czy
                podana wartość ma postać szesnastkową lub jest
                identyfikatorem GUID.

                Uwaga:

                    Tworzenie partycji z tym parametrem może sprawić, że
                    komputer ulegnie awarii lub nie będzie można go
                    uruchomić. Jeśli użytkownik nie jest producentem OEM ani
                    informatykiem dysponującym doświadczeniem w zakresie
                    dysków GPT, nie powinien tworzyć partycji na dyskach GPT
                    przy użyciu tego parametru. Zamiast tego należy zawsze
                    używać polecenia CREATE PARTITION EFI do tworzenia
                    partycji systemowych EFI, polecenia CREATE PARTITION MSR
                    do tworzenia partycji zastrzeżonej firmy Microsoft
                    i polecenia CREATE PARTITION PRIMARY (bez opisywanego
                    parametru) do tworzenia partycji podstawowych
                    na dyskach GPT.

    ALIGN=<N>   Zazwyczaj używany z numerami jednostek logicznych (LUN)
                sprzętowych macierzy RAID w celu poprawienia wydajności.
                Przesunięcie partycji będzie wielokrotnością liczby N.
                Jeśli nie określono parametru OFFSET, jest ono zaokrąglane
                do najbliższej wielokrotności liczby N.

    NOERR       Tylko do obsługi skryptów. Po wystąpieniu błędu program
                DiskPart kontynuuje przetwarzanie poleceń tak, jakby błąd
                nie wystąpił. W przypadku braku parametru NOERR błąd powoduje
                zakończenie działania programu DiskPart i zwrócenie
                kodu błędu.

    Po utworzeniu partycji automatycznie otrzymuje ona fokus. Partycja nie
    otrzymuje litery dysku. Aby przypisać partycji literę dysku,
    należy użyć polecenia ASSIGN.

    Aby ta operacja się powiodła, musi być wybrany dysk podstawowy.

    Jeśli typ partycji nie jest określony, dysk jest niezainicjowany a rozmiar
    rozmiar większy niż 2 TB, zostanie zainicjowany do GPT.

Przykład:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=Portugese
    Creates a primary partition on the basic disk with focus.

Syntax:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more
                unallocated space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ID={<BYTE> | <GUID>}

                Specifies the partition type.

                Intended for Original Equipment Manufacturer (OEM) use only.

                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. If this
                parameter is not specified for an MBR disk, the command creates
                a partition of type 0x06 (specifies no file system is installed).

                    LDM data partition:
                        0x42

                    Recovery partition:
                        0x27

                    Recognized OEM Ids:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition you want to create.
                Recognized GUIDs include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Recovery partition:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                If this parameter is not specified for a GPT disk, the command
                creates a basic data partition.

                Any partition type byte or GUID can be specified with this
                parameter. DiskPart does not check the partition type for
                validity except to ensure that it is a byte in hexadecimal form
                or a GUID.

                Caution:

                    Creating partitions with this parameter might cause your
                    computer to fail or be unable to start up. Unless you are
                    an OEM or an IT professional experienced with GPT disks, do
                    not create partitions on GPT disks using this parameter.
                    Instead, always use the CREATE PARTITION EFI command to
                    create EFI System partitions, the CREATE PARTITION MSR
                    command to create Microsoft Reserved partitions, and the
                    CREATE PARTITION PRIMARY command without this parameter to
                    create primary partitions on GPT disks.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After you create the partition, the focus automatically shifts to the new
    partition. The partition does not receive a drive letter. You must use the
    assign command to assign a drive letter to the partition.

    A basic disk must be selected for this operation to succeed.

    If a partition type is not specified, the disk is uninitialized and disk
    size is greater than 2TB, it will be initialized to GPT.

Example:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=Romanian
    Crează o partiție primară pe discul de bază în cauză.

Sintaxă:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    Mărimea partiției în megaocteți (Mo). Dacă nu e dată nicio
                mărime, partiția continuă până când nu mai este spațiu nealocat
                în regiunea curentă.

    OFFSET=<N>  Decalajul, în kiloocteți (Ko), la care partiția este creată.
                Dacă nu e dat niciun decalaj, partiția este situată pe prima
                expansiune de disc ce e suficient de mare ca să o țină.

    ID={<BYTE> | <GUID>}

                Specifică tipul partiției.

                Destinat numai pentru uzul producătorilor de echipamente
                originale (OEM).

                Pentru discurile cu Registrul principal de inițializare (MBR),
                puteți specifica un octet, în format hexazecimal, pentru un tip
                de partiție. Dacă acest parametru nu e specificat pentru
                un disc MBR, comanda crează o partiție de tipul 0x06
                (menționează că nu este niciun sistem de fișier instalat).

                    Partiția de date LDM:
                        0x42

                    Partiția de recuperare:
                        0x27

                    Date de identificare (ID-uri) OEM:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                Pentru discurile cu tabel de partiție GUID (GPT) puteți
                specifica un tip de partiție GUID pentru partiția pe care vreți
                să o creați. GUID-urile recunoscute includ:

                    Partiția de sistem EFI:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Partiția rezervată Microsoft:
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    Partiția de bază pentru date:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    Partiția de metadate LDM pe un disc dinamic:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    Partiția de date LDM pe un disc dinamic:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Partiția de recuperare:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                Dacă acest parametru nu este specificat pentru un disc GPT,
                comanda crează o partiție de bază pentru date.

                Orice octet care descrie tipul de partiție sau GUID poate fi
                specificat cu acest parametru. DiskPart nu verifică tipul
                partiției pentru validitate, cu excepția faptului că este
                un octet cu valoare în format hexazecimal sau un GUID.

                Atenție:

                    Crearea de partiții cu acest parametru poate cauza
                    calculatorului dumneavoastră să nu mai funcționeze bine sau
                    să nu mai poată porni. Dacă nu sunteți un OEM sau un
                    profesionist cu experiență în discuri GPT, nu creați
                    partiții pe discuri GPT folosind acest parametru.
                    În schimb, folosiți întotdeauna comanda
                    CREATE PARTITION EFI ca să creați partiții de sistem EFI,
                    comanda CREATE PARTITION MSR ca să creați partiții
                    rezervate Microsoft, și comanda CREATE PARTITION PRIMARY
                    fără acest parametru ca să creați partiții primare pe
                    discuri GPT.

    ALIGN=<N>   Folosită deobicei cu Numărul unității logice (LUN) RAID
                a șirurilor de dispozitive pentru a îmbunătăți performanța.
                Decalajul partiției va fi un multiplu a lui <N>. Dacă
                parametrul OFFSET este specificat, va fi rotunjit la cel mai
                apropiat multiplu a lui <N>.
                                                
    NOERR       Doar pentru scriere de fișiere script. Când apare o eroare,
                programul DiskPart continuă să proceseze comenzi ca și când
                eroarea nu ar fi apărut. Fără parametrul NOERR, o eroare
                cauzează programul DiskPart să se închidă cu un cod de eroare.

    După ce ați creat partiția, marcajul se mută automat pe noua partiție
    logică. Partiția nu primește nicio literă de disc. Trebuie să folosiți
    comanda de atribuire pentru a atribui partiției o literă de disc.

    Un disc de bază trebuie să fie selectat pentru ca această operațiune
    să reușească.
                
    Dacă un tip de partiție nu e specificat, discul este neinițializat și
    mărimea discului este mai mare de 2To, va fi inițializat cu GPT.

De exemplu:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=Russian
    Creates a primary partition on the basic disk with focus.

Syntax:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more
                unallocated space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ID={<BYTE> | <GUID>}

                Specifies the partition type.

                Intended for Original Equipment Manufacturer (OEM) use only.

                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. If this
                parameter is not specified for an MBR disk, the command creates
                a partition of type 0x06 (specifies no file system is installed).

                    LDM data partition:
                        0x42

                    Recovery partition:
                        0x27

                    Recognized OEM Ids:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition you want to create.
                Recognized GUIDs include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Recovery partition:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                If this parameter is not specified for a GPT disk, the command
                creates a basic data partition.

                Any partition type byte or GUID can be specified with this
                parameter. DiskPart does not check the partition type for
                validity except to ensure that it is a byte in hexadecimal form
                or a GUID.

                Caution:

                    Creating partitions with this parameter might cause your
                    computer to fail or be unable to start up. Unless you are
                    an OEM or an IT professional experienced with GPT disks, do
                    not create partitions on GPT disks using this parameter.
                    Instead, always use the CREATE PARTITION EFI command to
                    create EFI System partitions, the CREATE PARTITION MSR
                    command to create Microsoft Reserved partitions, and the
                    CREATE PARTITION PRIMARY command without this parameter to
                    create primary partitions on GPT disks.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After you create the partition, the focus automatically shifts to the new
    partition. The partition does not receive a drive letter. You must use the
    assign command to assign a drive letter to the partition.

    A basic disk must be selected for this operation to succeed.

    If a partition type is not specified, the disk is uninitialized and disk
    size is greater than 2TB, it will be initialized to GPT.

Example:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=Albanian
    Creates a primary partition on the basic disk with focus.

Syntax:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more
                unallocated space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ID={<BYTE> | <GUID>}

                Specifies the partition type.

                Intended for Original Equipment Manufacturer (OEM) use only.

                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. If this
                parameter is not specified for an MBR disk, the command creates
                a partition of type 0x06 (specifies no file system is installed).

                    LDM data partition:
                        0x42

                    Recovery partition:
                        0x27

                    Recognized OEM Ids:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition you want to create.
                Recognized GUIDs include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Recovery partition:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                If this parameter is not specified for a GPT disk, the command
                creates a basic data partition.

                Any partition type byte or GUID can be specified with this
                parameter. DiskPart does not check the partition type for
                validity except to ensure that it is a byte in hexadecimal form
                or a GUID.

                Caution:

                    Creating partitions with this parameter might cause your
                    computer to fail or be unable to start up. Unless you are
                    an OEM or an IT professional experienced with GPT disks, do
                    not create partitions on GPT disks using this parameter.
                    Instead, always use the CREATE PARTITION EFI command to
                    create EFI System partitions, the CREATE PARTITION MSR
                    command to create Microsoft Reserved partitions, and the
                    CREATE PARTITION PRIMARY command without this parameter to
                    create primary partitions on GPT disks.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After you create the partition, the focus automatically shifts to the new
    partition. The partition does not receive a drive letter. You must use the
    assign command to assign a drive letter to the partition.

    A basic disk must be selected for this operation to succeed.

    If a partition type is not specified, the disk is uninitialized and disk
    size is greater than 2TB, it will be initialized to GPT.

Example:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=Turkish
    Creates a primary partition on the basic disk with focus.

Syntax:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    The size of the partition in megabytes (MB). If no size is
                given, the partition continues until there is no more
                unallocated space in the current region.

    OFFSET=<N>  The offset, in kilobytes (KB), at which the partition is created.
                If no offset is given, the partition is placed in the first disk
                extent that is large enough to hold it.

    ID={<BYTE> | <GUID>}

                Specifies the partition type.

                Intended for Original Equipment Manufacturer (OEM) use only.

                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. If this
                parameter is not specified for an MBR disk, the command creates
                a partition of type 0x06 (specifies no file system is installed).

                    LDM data partition:
                        0x42

                    Recovery partition:
                        0x27

                    Recognized OEM Ids:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition you want to create.
                Recognized GUIDs include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Recovery partition:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                If this parameter is not specified for a GPT disk, the command
                creates a basic data partition.

                Any partition type byte or GUID can be specified with this
                parameter. DiskPart does not check the partition type for
                validity except to ensure that it is a byte in hexadecimal form
                or a GUID.

                Caution:

                    Creating partitions with this parameter might cause your
                    computer to fail or be unable to start up. Unless you are
                    an OEM or an IT professional experienced with GPT disks, do
                    not create partitions on GPT disks using this parameter.
                    Instead, always use the CREATE PARTITION EFI command to
                    create EFI System partitions, the CREATE PARTITION MSR
                    command to create Microsoft Reserved partitions, and the
                    CREATE PARTITION PRIMARY command without this parameter to
                    create primary partitions on GPT disks.

    ALIGN=<N>   Typically used with hardware RAID Logical Unit Number (LUN)
                arrays to improve performance. The partition offset will be
                a multiple of <N>. If the OFFSET parameter is specified, it
                will be rounded to the closest multiple of <N>.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    After you create the partition, the focus automatically shifts to the new
    partition. The partition does not receive a drive letter. You must use the
    assign command to assign a drive letter to the partition.

    A basic disk must be selected for this operation to succeed.

    If a partition type is not specified, the disk is uninitialized and disk
    size is greater than 2TB, it will be initialized to GPT.

Example:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=Chinese
    在具有焦点的基本磁盘上创建主分区。

语法：CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    分区的大小（以 MB 为单位）。如果未指定大小，
                分区将一直延伸，直到当前区域中没有更多未分配空间为止。

    OFFSET=<N>  创建分区所在的偏移量（以 KB 为单位）。如果未指定偏移量，
                分区将放置在第一个足够容纳它的磁盘盘区中。

    ID={<BYTE> | <GUID>}

                指定分区类型。

                仅供原始设备制造商（OEM）使用。

                对于主启动记录（MBR）磁盘，您可以为分区指定十六进制格式的
                分区类型字节。如果未为 MBR 磁盘指定此参数，命令将创建
                类型为 0x06 的分区（指定未安装任何文件系统）。

                    LDM 数据分区：
                        0x42

                    恢复分区：
                        0x27

                    可识别的 OEM ID：
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                对于 GUID 分区表（GPT）磁盘，您可以为要创建的分区指定
                分区类型 GUID。可识别的 GUID 包括：

                    EFI 系统分区：
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Microsoft 保留分区：
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    基本数据分区：
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    动态磁盘上的 LDM 元数据分区：
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    动态磁盘上的 LDM 数据分区：
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    恢复分区：
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                如果未为 GPT 磁盘指定此参数，命令将创建基本数据分区。

                可以使用此参数指定任何分区类型字节或 GUID。
                除确保它是十六进制格式的字节或 GUID 之外，DiskPart 不会检查
                分区类型的有效性。

                注意：

                    使用此参数创建分区可能会导致计算机出现故障或无法启动。
                    除非您是 OEM 或熟悉 GPT 磁盘的 IT 专业人员，否则请勿
                    使用此参数在 GPT 磁盘上创建分区。相反，应始终使用
                    CREATE PARTITION EFI 命令创建 EFI 系统分区，使用
                    CREATE PARTITION MSR 命令创建 Microsoft 保留分区，并
                    使用不带此参数的 CREATE PARTITION PRIMARY 命令在
                    GPT 磁盘上创建主分区。

    ALIGN=<N>   通常与硬件 RAID 逻辑单元号（LUN）阵列配合使用以提高性能。
                分区偏移量将是 <N> 的倍数。如果指定了 OFFSET 参数，
                它将舍入到最接近的 <N> 的倍数。

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                如同未发生错误一样。如果未使用 NOERR 参数，
                遇到错误会导致 DiskPart 退出并返回错误代码。

    创建分区后，焦点会自动移至新分区。该分区不会收到驱动器号。
    您必须使用 assign 命令为该分区分配驱动器号。

    必须先选择一个基本磁盘，此操作才能成功。

    如果未指定分区类型、磁盘尚未初始化且磁盘大小大于 2TB，
    磁盘将被初始化为 GPT。

示例：

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.
Language=Taiwanese
    在已選擇的基本磁碟上建立主要磁碟分割。

語法:  CREATE PARTITION PRIMARY [SIZE=<N>] [OFFSET=<N>] [ID={<BYTE> | <GUID>}]
            [ALIGN=<N>] [NOERR]

    SIZE=<N>    磁碟分割大小 (單位為 MB)。如果沒有提供大小，磁碟分割會繼續，
                直至目前區域沒有任何可用空間。

    OFFSET=<N>  建立磁碟分割所在的位移 (單位為 KB)。如果沒有指定位移，
                磁碟分割會從磁碟上可容納新磁碟分割的
                第一個可用空間的開頭開始。

    ID={<BYTE> | <GUID>}

                指定磁碟分割類型。

                只供原始設備製造商 (OEM) 使用。

                對於主開機記錄 (MBR) 磁碟，您可以使用十六進位格式來指定該
                磁碟分割的磁碟分割類型位元組。如果沒有為 MBR 磁碟指定
                這個參數，這個命令會建立類型為 06 的磁碟分割。
                (指定沒有安裝檔案系統)。

                    LDM 資料磁碟分割:
                        0x42

                    修復磁碟分割:
                        0x27

                    可識別的 OEM 識別碼:
                        0x12
                        0x84
                        0xDE
                        0xFE
                        0xA0

                對於 GUID 磁碟分割表格 (GPT) 磁碟，您可以為想要建立的
                磁碟分割指定磁碟分割類型 GUID。
                可識別的 GUID 包括:

                    EFI 系統磁碟分割:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Microsoft 保留磁碟分割:
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    基本資料磁碟分割:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                    動態磁碟上的 LDM 中繼資料磁碟分割:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    動態磁碟上的 LDM 資料磁碟分割:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    修復磁碟分割:
                        de94bba4-06d1-4d40-a16a-bfd50179d6ac

                如果沒有為 GPT 磁碟指定這個參數，
                這個命令會建立基本資料磁碟分割。

                您可以使用這個參數指定任何磁碟分割類型位元組或 GUID。
                DiskPart 不會檢查磁碟分割類型的有效性，但會確保
                磁碟分割類型是否為以十六進位格式或 GUID 表示的位元組。 

                注意:

                    使用這個參數建立磁碟分割，可能會造成您的電腦失敗或
                    無法啟動。除非您是熟悉 GPT 磁碟的 OEM 或 IT 專業人員，
                    否則請勿在 GPT 磁碟上建立磁碟分割時使用這個參數。
                    相反地，您應該使用 CREATE PARTITION EFI 命令來建立
                    EFI 系統磁碟分割、使用 CREATE PARTITION MSR 命令來建立
                    Microsoft 保留磁碟分割，及使用 CREATE PARTITION PRIMARY
                    命令 (而不使用此參數) 在 GPT 磁碟上建立主要磁碟分割。

    ALIGN=<N>   通常與硬體 RAID 邏輯單元編號 (LUN) 陣列搭配使用以增進效能。
                延伸位移將會是 <N> 的倍數。如果指定了 OFFSET 參數，
                它會取至最接近的 <N> 的倍數。

    NOERR       只限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束，並傳回錯誤碼。

    在磁碟分割建立完成後，焦點將自動給予新的磁碟分割。該磁碟分割尚未指定
    磁碟機代號。您必須使用 ASSIGN 命令來分配磁碟機代號到該磁碟分割。

    您必須先選擇基本磁碟，才能完成這個操作。

    如果未有指定磁碟分割類型，而磁碟尚未初始化且磁碟大小大於 2TB，
    磁碟將會初始化為 GPT 磁碟。

範例:

    CREATE PARTITION PRIMARY SIZE=1000
    CREATE PARTITION PRIMARY SIZE=128 ID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    CREATE PARTITION PRIMARY SIZE=10000 ID=12
    CREATE PARTITION PRIMARY SIZE=10000 ID=DE
.


MessageId=10017
SymbolicName=MSG_COMMAND_DELETE_DISK
Severity=Informational
Facility=System
Language=English
<Add DELETE DISK command help text here>
.
Language=German
<Add DELETE DISK command help text here>
.
Language=Polish
<Add DELETE DISK command help text here>
.
Language=Portugese
<Add DELETE DISK command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda DELETE DISK>
.
Language=Russian
<Add DELETE DISK command help text here>
.
Language=Albanian
<Add DELETE DISK command help text here>
.
Language=Turkish
<Add DELETE DISK command help text here>
.
Language=Chinese
<在此添加 DELETE DISK 命令帮助文本>
.
Language=Taiwanese
<在此新增 DELETE DISK 命令說明文字>
.


MessageId=10018
SymbolicName=MSG_COMMAND_DELETE_PARTITION
Severity=Informational
Facility=System
Language=English
Deletes the partition with focus.

Syntax:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    OVERRIDE    Enables DiskPart to delete any partition regardless of type.
                Typically, DiskPart only permits you to delete known data
                partitions.

    You cannot delete the system partition, boot partition, or any partition
    that contains the active paging file or crash dump (memory dump) filed.

    A partition must be selected for this operation to succeed.

    Partitions cannot be deleted from dynamic disks or created on dynamic
    disks.

Example:

    DELETE PARTITION
.
Language=German
Löscht die Partition, die den Fokus hat.

Syntax:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten. Ohne den Parameter NOERR wird DiskPart bei
                einem Fehler mit dem entsprechenden Fehlercode beendet.

    OVERRIDE    Ermöglicht DiskPart das Löschen einer beliebigen Partition
                unabhängig von deren Typ. Normalerweise gestattet DiskPart
                nur das Löschen bekannter Datenpartitionen.

    Sie können keine Systempartition, Startpartition oder Partition löschen,
    die eine aktive Auslagerungsdatei oder ein Absturzabbild (Speicherabbild)
    enthält.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss eine
    Partition ausgewählt sein.

    Partitionen könnnen nicht von dynamischen Datenträgern gelöscht oder auf
    dynamischen Datenträgern erstellt werden.

Beispiel:

    DELETE PARTITION
.
Language=Polish
Usuwa partycję, na której jest ustawiony fokus.

Składnia:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       Tylko do obsługi skryptów. Po wystąpieniu błędu program
                DiskPart kontynuuje przetwarzanie poleceń tak, jakby błąd
                nie wystąpił. W przypadku braku parametru NOERR błąd powoduje
                zakończenie działania programu DiskPart i zwrócenie
                kodu błędu.

    OVERRIDE    Umożliwia usunięcie przez program DiskPart każdej partycji bez
                względu na jej typ. Zazwyczaj program DiskPart zezwala
                na usunięcie wyłącznie znanych partycji zawierających dane.

    Nie można usunąć partycji systemowej, partycji rozruchowej ani żadnej
    partycji zawierającej aktywny plik stronicowania lub plik zrzutu
    awaryjnego (zrzutu pamięci).

    Aby ta operacja się powiodła, musi być wybrana partycja.

    Partycji nie można usuwać z dysków dynamicznych ani tworzyć ich na takich
    dyskach.

Przykład:

    DELETE PARTITION
.
Language=Portugese
Deletes the partition with focus.

Syntax:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    OVERRIDE    Enables DiskPart to delete any partition regardless of type.
                Typically, DiskPart only permits you to delete known data
                partitions.

    You cannot delete the system partition, boot partition, or any partition
    that contains the active paging file or crash dump (memory dump) filed.

    A partition must be selected for this operation to succeed.

    Partitions cannot be deleted from dynamic disks or created on dynamic
    disks.

Example:

    DELETE PARTITION
.
Language=Romanian
Șterge partiția în cauză.

Sintaxă:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       Doar pentru scriere de fișiere script. Când apare o eroare,
                programul DiskPart continuă să proceseze comenzi ca și când
                eroarea nu ar fi apărut. Fără parametrul NOERR, o eroare
                cauzează programul DiskPart să se închidă cu un cod de eroare.

    OVERRIDE    Permite programului DiskPart să șteargă orice partiție,
                indiferent de tipul său. De obicei, DiskPart vă permite doar
                să ștergeți partițiile de date cunoscute.

    Nu puteți șterge partiția de sistem, partiția de inițializare sau orice
    altă partiție ce conține un fișier de paginație activ sau un registru
    de colaps operațional (registru de memorie) solicitat.

    O partiție trebuie selectată pentru ca acestă operațiune să reușească.

    Partițiile nu pot fi șterse de pe discurile dinamice sau create
    pe discurile dinamice.
                
De exemplu:

    DELETE PARTITION
.
Language=Russian
Deletes the partition with focus.

Syntax:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    OVERRIDE    Enables DiskPart to delete any partition regardless of type.
                Typically, DiskPart only permits you to delete known data
                partitions.

    You cannot delete the system partition, boot partition, or any partition
    that contains the active paging file or crash dump (memory dump) filed.

    A partition must be selected for this operation to succeed.

    Partitions cannot be deleted from dynamic disks or created on dynamic
    disks.

Example:

    DELETE PARTITION
.
Language=Albanian
Deletes the partition with focus.

Syntax:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    OVERRIDE    Enables DiskPart to delete any partition regardless of type.
                Typically, DiskPart only permits you to delete known data
                partitions.

    You cannot delete the system partition, boot partition, or any partition
    that contains the active paging file or crash dump (memory dump) filed.

    A partition must be selected for this operation to succeed.

    Partitions cannot be deleted from dynamic disks or created on dynamic
    disks.

Example:

    DELETE PARTITION
.
Language=Turkish
Deletes the partition with focus.

Syntax:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    OVERRIDE    Enables DiskPart to delete any partition regardless of type.
                Typically, DiskPart only permits you to delete known data
                partitions.

    You cannot delete the system partition, boot partition, or any partition
    that contains the active paging file or crash dump (memory dump) filed.

    A partition must be selected for this operation to succeed.

    Partitions cannot be deleted from dynamic disks or created on dynamic
    disks.

Example:

    DELETE PARTITION
.
Language=Chinese
删除具有焦点的分区。

语法：DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       仅用于脚本。遇到错误时，DiskPart 将继续处理命令，
                如同未发生错误一样。如果未使用 NOERR 参数，
                遇到错误会导致 DiskPart 退出并返回错误代码。

    OVERRIDE    使 DiskPart 能够删除任何类型的分区。
                通常，DiskPart 仅允许您删除已知的数据分区。

    您不能删除系统分区、启动分区，或包含活动页面文件或故障转储
    （内存转储）文件的任何分区。

    必须先选择一个分区，此操作才能成功。

    无法从动态磁盘中删除分区，也无法在动态磁盘上创建分区。

示例：

    DELETE PARTITION
.
Language=Taiwanese
刪除已選擇的磁碟分割。

語法:  DELETE PARTITION [NOERR] [OVERRIDE]

    NOERR       只限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束，並傳回錯誤碼。

    OVERRIDE    讓 DiskPart 刪除所有類型的磁碟分割。
                一般來說，DiskPart 只允許您刪除已知的資料磁碟分割。

    您不能刪除系統磁碟分割、開機磁碟分割，或任何包含使用中的
    分頁檔或損毀傾印 (記憶體傾印) 檔案的磁碟分割。

    您必須先選擇一個磁碟分割，才能完成這個操作。

    您無法從動態磁碟刪除磁碟分割，也無法在動態磁碟上建立磁碟分割。

範例:

    DELETE PARTITION
.


MessageId=10019
SymbolicName=MSG_COMMAND_DELETE_VOLUME
Severity=Informational
Facility=System
Language=English
<Add DELETE VOLUME command help text here>
.
Language=German
<Add DELETE VOLUME command help text here>
.
Language=Polish
<Add DELETE VOLUME command help text here>
.
Language=Portugese
<Add DELETE VOLUME command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda DELETE VOLUME>
.
Language=Russian
<Add DELETE VOLUME command help text here>
.
Language=Albanian
<Add DELETE VOLUME command help text here>
.
Language=Turkish
<Add DELETE VOLUME command help text here>
.
Language=Chinese
<在此添加 DELETE VOLUME 命令帮助文本>
.
Language=Taiwanese
<在此新增 DELETE VOLUME 命令說明文字>
.


MessageId=10020
SymbolicName=MSG_COMMAND_DETAIL_DISK
Severity=Informational
Facility=System
Language=English
    Displays the properties of the selected disk and the list of volumes on
    the disk.

Syntax:  DETAIL DISK

    A disk must be selected for this operation to succeed.

Example:

    DETAIL DISK
.
Language=German
    Zeigt die Eigenschaften des ausgewählten Datenträgers und die Liste der
    Volumes auf dem Datenträger an.

Syntax:  DETAIL DISK

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    Datenträger ausgewählt sein.

Beispiel:

    DETAIL DISK
.
Language=Polish
    Wyświetla właściwości wybranego dysku oraz listę znajdujących się na nim
    woluminów.

Składnia:  DETAIL DISK

    Do pomyślnego ukończenia operacji konieczne jest wybranie dysku.

Przykład:

    DETAIL DISK
.
Language=Portugese
    Displays the properties of the selected disk and the list of volumes on
    the disk.

Syntax:  DETAIL DISK

    A disk must be selected for this operation to succeed.

Example:

    DETAIL DISK
.
Language=Romanian
    Afișează proprietățile discului selectat și listează volumele
    pe disc.

Sintaxă:  DETAIL DISK

    Un disc trebuie să fie selectat pentru ca această operațiune să reușească.

De exemplu:

    DETAIL DISK
.
Language=Russian
    Displays the properties of the selected disk and the list of volumes on
    the disk.

Syntax:  DETAIL DISK

    A disk must be selected for this operation to succeed.

Example:

    DETAIL DISK
.
Language=Albanian
    Displays the properties of the selected disk and the list of volumes on
    the disk.

Syntax:  DETAIL DISK

    A disk must be selected for this operation to succeed.

Example:

    DETAIL DISK
.
Language=Turkish
    Displays the properties of the selected disk and the list of volumes on
    the disk.

Syntax:  DETAIL DISK

    A disk must be selected for this operation to succeed.

Example:

    DETAIL DISK
.
Language=Chinese
    显示所选磁盘的属性以及该磁盘上的卷列表。

语法：DETAIL DISK

    必须选择一个磁盘，此操作才能成功。

示例：

    DETAIL DISK
.
Language=Taiwanese
    顯示在該磁碟上已選擇之磁碟的內容及列出磁碟區。 

語法:  DETAIL DISK

    您必須先選擇一個磁碟，才能完成這個操作。

範例:

    DETAIL DISK
.

MessageId=10021
SymbolicName=MSG_COMMAND_DETAIL_PARTITION
Severity=Informational
Facility=System
Language=English
    Displays the properties for the selected partition.

Syntax:  DETAIL PARTITION

    A partition must be selected for this operation to succeed.

Example:

    DETAIL PARTITION
.
Language=German
    Zeigt die Eigenschaften für die ausgewählte Partition an.

Syntax:  DETAIL PARTITION

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss eine
    Partition ausgewählt sein.

Beispiel:

    DETAIL PARTITION
.
Language=Polish
    Wyświetla właściwości wybranej partycji.

Składnia:  DETAIL PARTITION

    Do pomyślnego ukończenia operacji konieczne jest wybranie partycji.

Przykład:

    DETAIL PARTITION
.
Language=Portugese
    Displays the properties for the selected partition.

Syntax:  DETAIL PARTITION

    A partition must be selected for this operation to succeed.

Example:

    DETAIL PARTITION
.
Language=Romanian
    Afișează proprietățile pentru partiția selectată.

Sintaxă:  DETAIL PARTITION

    O partiție trebuie să fie selectată pentru ca această operațiune
    să reușească.

Example:

    DETAIL PARTITION
.
Language=Russian
    Displays the properties for the selected partition.

Syntax:  DETAIL PARTITION

    A partition must be selected for this operation to succeed.

Example:

    DETAIL PARTITION
.
Language=Albanian
    Displays the properties for the selected partition.

Syntax:  DETAIL PARTITION

    A partition must be selected for this operation to succeed.

Example:

    DETAIL PARTITION
.
Language=Turkish
    Displays the properties for the selected partition.

Syntax:  DETAIL PARTITION

    A partition must be selected for this operation to succeed.

Example:

    DETAIL PARTITION
.
Language=Chinese
    显示所选分区的属性。

语法：DETAIL PARTITION

    必须选择一个分区，此操作才能成功。

示例：

    DETAIL PARTITION
.
Language=Taiwanese
    顯示已選擇之磁碟分割的內容。 

語法:  DETAIL PARTITION

    您必須先選擇一個磁碟分割，才能完成這個操作。

範例:

    DETAIL PARTITION
.

MessageId=10022
SymbolicName=MSG_COMMAND_DETAIL_VOLUME
Severity=Informational
Facility=System
Language=English
    Displays the properties for the selected volume and the list of disks on
    which the volume resides.

Syntax:  DETAIL VOLUME

    A volume must be selected for this operation to succeed.

Example:

    DETAIL VOLUME
.
Language=German
    Zeigt die Eigenschaften für das ausgewählte Volume und die Liste der
    Datenträger, die sich auf dem Volume befinden, an.

Syntax:  DETAIL VOLUME

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein Volume
    ausgewählt sein.

Beispiel:

    DETAIL VOLUME
.
Language=Polish
    Wyświetla właściwości wybranego woluminu oraz listę dysków, na których
    wolumin się znajduje.

Składnia:  DETAIL VOLUME

    Do pomyślnego ukończenia operacji konieczne jest wybranie woluminu.

Przykład:

    DETAIL VOLUME
.
Language=Portugese
    Displays the properties for the selected volume and the list of disks on
    which the volume resides.

Syntax:  DETAIL VOLUME

    A volume must be selected for this operation to succeed.

Example:

    DETAIL VOLUME
.
Language=Romanian
    Afișează proprietățile pentru volumul selectat și listează discurile
    pe care aparține volumul.

Sintaxă:  DETAIL VOLUME

    Un volum trebuie să fie selectat pentru ca această operațiune să reușească.

De exemplu:

    DETAIL VOLUME
.
Language=Russian
    Displays the properties for the selected volume and the list of disks on
    which the volume resides.

Syntax:  DETAIL VOLUME

    A volume must be selected for this operation to succeed.

Example:

    DETAIL VOLUME
.
Language=Albanian
    Displays the properties for the selected volume and the list of disks on
    which the volume resides.

Syntax:  DETAIL VOLUME

    A volume must be selected for this operation to succeed.

Example:

    DETAIL VOLUME
.
Language=Turkish
    Displays the properties for the selected volume and the list of disks on
    which the volume resides.

Syntax:  DETAIL VOLUME

    A volume must be selected for this operation to succeed.

Example:

    DETAIL VOLUME
.
Language=Chinese
    显示所选卷的属性以及该卷所在的磁盘列表。

语法：DETAIL VOLUME

    必须选择一个卷，此操作才能成功。

示例：

    DETAIL VOLUME
.
Language=Taiwanese
    顯示已選擇之磁碟區的內容，及磁碟區所在的磁碟清單。

語法:  DETAIL VOLUME

    您必須先選擇一個磁碟區，才能完成這個操作。

範例:

    DETAIL VOLUME
.


MessageId=10023
SymbolicName=MSG_COMMAND_DETACH
Severity=Informational
Facility=System
Language=English
<Add DETACH command help text here>
.
Language=German
<Add DETACH command help text here>
.
Language=Polish
<Add DETACH command help text here>
.
Language=Portugese
<Add DETACH command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda DETACH>
.
Language=Russian
<Add DETACH command help text here>
.
Language=Albanian
<Add DETACH command help text here>
.
Language=Turkish
<Add DETACH command help text here>
.
Language=Chinese
<在此添加 DETACH 命令帮助文本>
.
Language=Taiwanese
<在此新增 DETACH 命令說明文字>
.


MessageId=10024
SymbolicName=MSG_COMMAND_EXIT
Severity=Informational
Facility=System
Language=English
    Exits the DiskPart command interpreter.

Syntax:  EXIT

Example:

    EXIT
.
Language=German
    Beendet den Befehlsinterpreter DiskPart.

Syntax:  EXIT

Beispiel:

    EXIT
.
Language=Polish
    Kończy działanie interpretera poleceń programu DiskPart.

Składnia:  EXIT

Przykład:

    EXIT
.
Language=Portugese
    Exits the DiskPart command interpreter.

Syntax:  EXIT

Example:

    EXIT
.
Language=Romanian
    Iese din interpretorul de comenzi al programului DiskPart.

Sintaxă:  EXIT

De exemplu:

    EXIT
.
Language=Russian
    Exits the DiskPart command interpreter.

Syntax:  EXIT

Example:

    EXIT
.
Language=Albanian
    Exits the DiskPart command interpreter.

Syntax:  EXIT

Example:

    EXIT
.
Language=Turkish
    Exits the DiskPart command interpreter.

Syntax:  EXIT

Example:

    EXIT
.
Language=Chinese
    退出 DiskPart 命令解释器。

语法：EXIT

示例：

    EXIT
.
Language=Taiwanese
    結束 DiskPart 命令直譯器。

語法:  EXIT

範例:

    EXIT
.


MessageId=10025
SymbolicName=MSG_COMMAND_EXPAND
Severity=Informational
Facility=System
Language=English
<Add EXPAND command help text here>
.
Language=German
<Add EXPAND command help text here>
.
Language=Polish
<Add EXPAND command help text here>
.
Language=Portugese
<Add EXPAND command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda EXPAND>
.
Language=Russian
<Add EXPAND command help text here>
.
Language=Albanian
<Add EXPAND command help text here>
.
Language=Turkish
<Add EXPAND command help text here>
.
Language=Chinese
<在此添加 EXPAND 命令帮助文本>
.
Language=Taiwanese
<在此新增 EXPAND 命令說明文字>
.


MessageId=10026
SymbolicName=MSG_COMMAND_EXTEND
Severity=Informational
Facility=System
Language=English
<Add EXTEND command help text here>
.
Language=German
<Add EXTEND command help text here>
.
Language=Polish
<Add EXTEND command help text here>
.
Language=Portugese
<Add EXTEND command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda EXTEND>
.
Language=Russian
<Add EXTEND command help text here>
.
Language=Albanian
<Add EXTEND command help text here>
.
Language=Turkish
<Add EXTEND command help text here>
.
Language=Chinese
<在此添加 EXTEND 命令帮助文本>
.
Language=Taiwanese
<在此新增 EXTEND 命令說明文字>
.


MessageId=10027
SymbolicName=MSG_COMMAND_FILESYSTEMS
Severity=Informational
Facility=System
Language=English
    Displays information about the current file system for the selected
    volume, and the supported file systems for formatting the volume.

Syntax:  FILESYSTEMS

    A volume must be selected for this operation to succeed.

Example:

    FILESYSTEMS
.
Language=German
    Zeigt Informationen zum aktuelle Dateisystem für das ausgewählte
    Volume und die unterstützten Dateisysteme zum Formatieren des
    Volumes an.

Syntax:  FILESYSTEMS

    Damit diesr Vorgang erfolgreich ausgeführt werden kann, muss ein
    Volume ausgewählt sein.

Beispiel:

    FILESYSTEMS
.
Language=Polish
    Wyświetla informacje o bieżącym systemie plików w wybranym woluminie
    i systemach plików obsługiwanych przy formatowaniu woluminu.

Składnia:  FILESYSTEMS

    Aby ta operacja się powiodła, musi być wybrany wolumin.

Przykład:

    FILESYSTEMS
.
Language=Portugese
    Displays information about the current file system for the selected
    volume, and the supported file systems for formatting the volume.

Syntax:  FILESYSTEMS

    A volume must be selected for this operation to succeed.

Example:

    FILESYSTEMS
.
Language=Romanian
    Afișează informații despre sistemul actual de fișiere pentru volumul
    selectat și pentru sistemele de fișiere suportate pentru formatarea
    volumului.

Sintaxă:  FILESYSTEMS

    Un volum trebuie să fie selectat pentru ca această operațiune să reușească.

De exemplu:

    FILESYSTEMS
.
Language=Russian
    Displays information about the current file system for the selected
    volume, and the supported file systems for formatting the volume.

Syntax:  FILESYSTEMS

    A volume must be selected for this operation to succeed.

Example:

    FILESYSTEMS
.
Language=Albanian
    Displays information about the current file system for the selected
    volume, and the supported file systems for formatting the volume.

Syntax:  FILESYSTEMS

    A volume must be selected for this operation to succeed.

Example:

    FILESYSTEMS
.
Language=Turkish
    Displays information about the current file system for the selected
    volume, and the supported file systems for formatting the volume.

Syntax:  FILESYSTEMS

    A volume must be selected for this operation to succeed.

Example:

    FILESYSTEMS
.
Language=Chinese
    显示所选卷的当前文件系统信息，
    以及支持用于格式化该卷的文件系统。

语法：FILESYSTEMS

    必须选择一个卷，此操作才能成功。

示例：

    FILESYSTEMS
.
Language=Taiwanese
    顯示所選取磁碟區之目前檔案系統的相關資訊，
    及可支援的檔案系統，以格式化該磁碟區。

語法:  FILESYSTEMS

    您必須先選擇一個磁碟區，才能完成這個操作。

範例:

    FILESYSTEMS
.


MessageId=10028
SymbolicName=MSG_COMMAND_FORMAT
Severity=Informational
Facility=System
Language=English
    Formats the specified volume for use with LiberNT.

Syntax:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     Specifies the type of file system. If no file system is given,
                the default file system displayed by the FILESYSTEMS command is
                used.

    REVISION=<X.XX>

                Specifies the file system revision (if applicable).

    RECOMMENDED If specified, use the recommended file system and revision
                instead of the default if a recommendation exists. The
                recommended file system (if one exists) is displayed by the
                FILESYSTEMS command.

    LABEL=<"label">

                Specifies the volume label.

    UNIT=<N>    Overrides the default allocation unit size. Default settings
                are strongly recommended for general use. The default
                allocation unit size for a particular file system is displayed
                by the FILESYSTEMS command.

                NTFS compression is not supported for allocation unit sizes
                above 4096.

    QUICK       Performs a quick format.

    COMPRESS    NTFS only: Files created on the new volume will be compressed
                by default.

    OVERRIDE    Forces the file system to dismount first if necessary. All
                opened handles to the volume would no longer be valid.

    DUPLICATE   UDF Only: This flag applies to UDF format, version 2.5 or
                higher.
                This flag instructs the format operation to duplicate the file
                system meta-data to a second set of sectors on the disk. The
                duplicate meta-data is used by applications, for example repair
                or recovery applications. If the primary meta-data sectors are
                found to be corrupted, the file system meta-data will be read
                from the duplicate sectors.

    NOWAIT      Forces the command to return immediately while the format
                process is still in progress. If NOWAIT is not specified,
                DiskPart will display format progress in percentage.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A volume must be selected for this operation to succeed.

Examples:

    FORMAT FS=NTFS LABEL="New Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=German
    Formatiert das angegebene Volume für die Verwendung mit LiberNT.

Syntax:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     Gibt den Typ des Dateisystems an. Falls kein Dateisystem
                angegeben wurde, wird das durch den Befehl
                "FILESYSTEMS" angezeigte Standarddateisystem
                verwendet.

    REVISION=<X.XX>

                Gibt die Dateisystemversion an (sofern zutreffend).

    RECOMMENDED Sofern angegeben, werden anstelle der Standardein-
                stellung das empfohlene Dateisystem und die Version verwendet,
                falls eine Empfehlung vorhanden ist. Das empfohlene Dateisystem
                (sofern vorhanden) wird durch den Befehl "FILESYSTEMS"
                angezeigt.

    LABEL=<"label">
                Gibt die Volumebezeichnung an.

    UNIT=<N>    Überschreibt die standardmäßige Größe der
                Zuteilungseinheit. Für die allgemeine Verwendung
                werden dringend die Standardeinstellungen
                empfohlen.
                Die standardmäßige Größe der Zuteilungseinheit
                für ein bestimmtes Dateisystem wird durch den
                Befehl "FILESYSTEMS" angezeigt.

                NTFS-Komprimierung wird für Zuteilungseinheitsgrößen
                über 4096 nicht unterstützt.

    QUICK       Führt eine Schnellformatierung aus.

    COMPRESS    nur NTFS: Auf dem neuen Volume erstellte Dateien
                werden standardmäßig komprimiert.

    OVERRIDE    Erzwingt ggf. die Aufhebung der Bereitstellung des
                Dateisystems als ersten Schritt. Alle geöffneten Handles für
                das Volume besäßen keine Gültigkeit mehr.

    DUPLICATE   nur UDF: Dieses Kennzeichen gilt für das UDF-Format,
                Version 2.5 oder höher. Durch dieses Kennzeichen wird der
                Formatvorgang angewiesen, die Dateisystem-Metadaten
                auf einem zweiten Sektorensatz auf dem Datenträger zu
                duplizieren. Die duplizierten Metadaten werden von
                Anwendungen verwendet, beispielsweise für Reparatur-
                oder Wiederherstellungsanwendungen.
                Wird festgestellt, dass primäre Metadatensektoren beschädigt
                sind, werden die Dateisystem-Metadaten aus den doppelten
                Sektoren gelesen.

    NOWAIT      Erzwingt die sofortige Rückgabe des Befehls, während der
                Formatierungsprozess noch stattfindet. Falls "NOWAIT" nicht
                angegeben wurde, wird der Fortschritt des Formatierungs-
                vorgangs von DiskPart in Prozent angezeigt.

    NOERR       Nur für Skripting. Wird ein Fehler festgestellt, werden
                Befehle weiterhin so verarbeitet, als wäre der Fehler
                nicht aufgetreten. Ohne den Parameter "NOERR"
                wird DiskPart aufgrund eines Fehlers mit einem
                Fehlercode beendet.

    Damit dieser Vorgang erfolgreich ist, muss ein Volume ausgewählt werden.

Beispiele:

    FORMAT FS=NTFS LABEL="Neues Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=Polish
    Formats the specified volume for use with LiberNT.

Syntax:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     Specifies the type of file system. If no file system is given,
                the default file system displayed by the FILESYSTEMS command is
                used.

    REVISION=<X.XX>

                Specifies the file system revision (if applicable).

    RECOMMENDED If specified, use the recommended file system and revision
                instead of the default if a recommendation exists. The
                recommended file system (if one exists) is displayed by the
                FILESYSTEMS command.

    LABEL=<"label">

                Specifies the volume label.

    UNIT=<N>    Overrides the default allocation unit size. Default settings
                are strongly recommended for general use. The default
                allocation unit size for a particular file system is displayed
                by the FILESYSTEMS command.

                NTFS compression is not supported for allocation unit sizes
                above 4096.

    QUICK       Performs a quick format.

    COMPRESS    NTFS only: Files created on the new volume will be compressed
                by default.

    OVERRIDE    Forces the file system to dismount first if necessary. All
                opened handles to the volume would no longer be valid.

    DUPLICATE   UDF Only: This flag applies to UDF format, version 2.5 or
                higher.
                This flag instructs the format operation to duplicate the file
                system meta-data to a second set of sectors on the disk. The
                duplicate meta-data is used by applications, for example repair
                or recovery applications. If the primary meta-data sectors are
                found to be corrupted, the file system meta-data will be read
                from the duplicate sectors.

    NOWAIT      Forces the command to return immediately while the format
                process is still in progress. If NOWAIT is not specified,
                DiskPart will display format progress in percentage.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A volume must be selected for this operation to succeed.

Examples:

    FORMAT FS=NTFS LABEL="New Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=Portugese
    Formats the specified volume for use with LiberNT.

Syntax:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     Specifies the type of file system. If no file system is given,
                the default file system displayed by the FILESYSTEMS command is
                used.

    REVISION=<X.XX>

                Specifies the file system revision (if applicable).

    RECOMMENDED If specified, use the recommended file system and revision
                instead of the default if a recommendation exists. The
                recommended file system (if one exists) is displayed by the
                FILESYSTEMS command.

    LABEL=<"label">

                Specifies the volume label.

    UNIT=<N>    Overrides the default allocation unit size. Default settings
                are strongly recommended for general use. The default
                allocation unit size for a particular file system is displayed
                by the FILESYSTEMS command.

                NTFS compression is not supported for allocation unit sizes
                above 4096.

    QUICK       Performs a quick format.

    COMPRESS    NTFS only: Files created on the new volume will be compressed
                by default.

    OVERRIDE    Forces the file system to dismount first if necessary. All
                opened handles to the volume would no longer be valid.

    DUPLICATE   UDF Only: This flag applies to UDF format, version 2.5 or
                higher.
                This flag instructs the format operation to duplicate the file
                system meta-data to a second set of sectors on the disk. The
                duplicate meta-data is used by applications, for example repair
                or recovery applications. If the primary meta-data sectors are
                found to be corrupted, the file system meta-data will be read
                from the duplicate sectors.

    NOWAIT      Forces the command to return immediately while the format
                process is still in progress. If NOWAIT is not specified,
                DiskPart will display format progress in percentage.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A volume must be selected for this operation to succeed.

Examples:

    FORMAT FS=NTFS LABEL="New Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=Romanian
    Formatează volumul specificat pentru folosire cu LiberNT.

Sintaxă:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     Specifică tipul sistemului de fișiere. Dacă nu e dat niciun
                sistem de fișiere, este folosit sistemul de fișiere implicit
                afișat de comanda FILESYSTEMS.

    REVISION=<X.XX>

                Specifică revizia sistemului de fișiere (dacă este aplicabil).

    RECOMMENDED Dacă este specificat, folosiți sistemul de fișiere recomandat
                și revizia în locul celui implicit dacă există o
                recomandare. Sistemul de fișiere recomandat (dacă există unul)
                este afișat de comanda FILESYSTEMS.

    LABEL=<"etichetă">

                Specifică eticheta volumului.

    UNIT=<N>    Ignoră dimensiunea implicită a unității de alocare. Setările
                implicite sunt recomandate cu tărie pentru uz general.
                Dimensiunea implicită a unității de alocare pentru un anumit
                sistem de fișiere este afișată de comanda FILESYSTEMS.

                Comprimarea NTFS nu este acceptată pentru dimensiunile
                unităților de alocare mai mari de 4096.

    QUICK       Efectuează o formatare rapidă.

    COMPRESS    Numai pentru formatul NTFS: Fișierele create pe noul volum
                vor fi comprimate în mod implicit.
    OVERRIDE    Forțează mai întâi demontarea sistemului de fișiere, dacă e
                necesar. Toate identificatoarele de gestiune deschise ale
                volumului nu ar mai fi valabile.

    DUPLICATE   Numai pentru formatul UDF: Această etichetă e aplicată
                formatului UDF, versiunea 2.5 sau mai nouă. Această etichetă
                intruiește operațiunea de formatare să dubleze metadatele
                sistemului de fișiere la cel de al doilea set de sectoare
                de pe disc. Metadatele dublate sunt folosite de aplicații,
                de exemplu de utilitare de reparare și de recuperare. Dacă
                sectoarele primare de metadate sunt găsite ca și corupte,
                metadatele sistemului de fișiere vor fi citite de sectoarele
                duplicate.

    NOWAIT      Forțează comanda să se întoarcă imediat atât timp cât procesul
                de formatare este încă în curs. Dacă NOWAIT nu este
                specificat, programul DiskPart va afișa progesul formatării
                în procente.
                                                
    NOERR       Doar pentru scriere de fișiere script. Când apare o eroare,
                programul DiskPart continuă să proceseze comenzi ca și când
                eroarea nu ar fi apărut. Fără parametrul NOERR, o eroare
                cauzează programul DiskPart să se închidă cu un cod de eroare.

    Un volum trebuie să fie selectat pentru ca această operațiune să reușească.

De exemplu:

    FORMAT FS=NTFS LABEL="Volum nou" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=Russian
    Formats the specified volume for use with LiberNT.

Syntax:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     Specifies the type of file system. If no file system is given,
                the default file system displayed by the FILESYSTEMS command is
                used.

    REVISION=<X.XX>

                Specifies the file system revision (if applicable).

    RECOMMENDED If specified, use the recommended file system and revision
                instead of the default if a recommendation exists. The
                recommended file system (if one exists) is displayed by the
                FILESYSTEMS command.

    LABEL=<"label">

                Specifies the volume label.

    UNIT=<N>    Overrides the default allocation unit size. Default settings
                are strongly recommended for general use. The default
                allocation unit size for a particular file system is displayed
                by the FILESYSTEMS command.

                NTFS compression is not supported for allocation unit sizes
                above 4096.

    QUICK       Performs a quick format.

    COMPRESS    NTFS only: Files created on the new volume will be compressed
                by default.

    OVERRIDE    Forces the file system to dismount first if necessary. All
                opened handles to the volume would no longer be valid.

    DUPLICATE   UDF Only: This flag applies to UDF format, version 2.5 or
                higher.
                This flag instructs the format operation to duplicate the file
                system meta-data to a second set of sectors on the disk. The
                duplicate meta-data is used by applications, for example repair
                or recovery applications. If the primary meta-data sectors are
                found to be corrupted, the file system meta-data will be read
                from the duplicate sectors.

    NOWAIT      Forces the command to return immediately while the format
                process is still in progress. If NOWAIT is not specified,
                DiskPart will display format progress in percentage.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A volume must be selected for this operation to succeed.

Examples:

    FORMAT FS=NTFS LABEL="New Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=Albanian
    Formats the specified volume for use with LiberNT.

Syntax:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     Specifies the type of file system. If no file system is given,
                the default file system displayed by the FILESYSTEMS command is
                used.

    REVISION=<X.XX>

                Specifies the file system revision (if applicable).

    RECOMMENDED If specified, use the recommended file system and revision
                instead of the default if a recommendation exists. The
                recommended file system (if one exists) is displayed by the
                FILESYSTEMS command.

    LABEL=<"label">

                Specifies the volume label.

    UNIT=<N>    Overrides the default allocation unit size. Default settings
                are strongly recommended for general use. The default
                allocation unit size for a particular file system is displayed
                by the FILESYSTEMS command.

                NTFS compression is not supported for allocation unit sizes
                above 4096.

    QUICK       Performs a quick format.

    COMPRESS    NTFS only: Files created on the new volume will be compressed
                by default.

    OVERRIDE    Forces the file system to dismount first if necessary. All
                opened handles to the volume would no longer be valid.

    DUPLICATE   UDF Only: This flag applies to UDF format, version 2.5 or
                higher.
                This flag instructs the format operation to duplicate the file
                system meta-data to a second set of sectors on the disk. The
                duplicate meta-data is used by applications, for example repair
                or recovery applications. If the primary meta-data sectors are
                found to be corrupted, the file system meta-data will be read
                from the duplicate sectors.

    NOWAIT      Forces the command to return immediately while the format
                process is still in progress. If NOWAIT is not specified,
                DiskPart will display format progress in percentage.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A volume must be selected for this operation to succeed.

Examples:

    FORMAT FS=NTFS LABEL="New Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=Turkish
    Formats the specified volume for use with LiberNT.

Syntax:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     Specifies the type of file system. If no file system is given,
                the default file system displayed by the FILESYSTEMS command is
                used.

    REVISION=<X.XX>

                Specifies the file system revision (if applicable).

    RECOMMENDED If specified, use the recommended file system and revision
                instead of the default if a recommendation exists. The
                recommended file system (if one exists) is displayed by the
                FILESYSTEMS command.

    LABEL=<"label">

                Specifies the volume label.

    UNIT=<N>    Overrides the default allocation unit size. Default settings
                are strongly recommended for general use. The default
                allocation unit size for a particular file system is displayed
                by the FILESYSTEMS command.

                NTFS compression is not supported for allocation unit sizes
                above 4096.

    QUICK       Performs a quick format.

    COMPRESS    NTFS only: Files created on the new volume will be compressed
                by default.

    OVERRIDE    Forces the file system to dismount first if necessary. All
                opened handles to the volume would no longer be valid.

    DUPLICATE   UDF Only: This flag applies to UDF format, version 2.5 or
                higher.
                This flag instructs the format operation to duplicate the file
                system meta-data to a second set of sectors on the disk. The
                duplicate meta-data is used by applications, for example repair
                or recovery applications. If the primary meta-data sectors are
                found to be corrupted, the file system meta-data will be read
                from the duplicate sectors.

    NOWAIT      Forces the command to return immediately while the format
                process is still in progress. If NOWAIT is not specified,
                DiskPart will display format progress in percentage.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A volume must be selected for this operation to succeed.

Examples:

    FORMAT FS=NTFS LABEL="New Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=Chinese
    格式化指定的卷以供 LiberNT 使用。

语法：  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     指定文件系统的类型。如果未提供文件系统，则使用 FILESYSTEMS
                命令显示的默认文件系统。

    REVISION=<X.XX>

                指定文件系统修订版本（如适用）。

    RECOMMENDED 如果指定此参数，当存在建议设置时，将使用建议的文件系统和
                修订版本取代默认值。FILESYSTEMS 命令可显示建议的文件系统
                （如果存在建议设置）。

    LABEL=<"label">

                指定卷标。

    UNIT=<N>    覆盖默认的分配单元大小。对于常规使用，强烈建议使用默认
                设置。FILESYSTEMS 命令可显示特定文件系统的默认分配单元
                大小。

                对于超过 4096 的分配单元大小，不支持 NTFS 压缩。

    QUICK       执行快速格式化。

    COMPRESS    仅限 NTFS：默认情况下，在新卷上创建的文件将被压缩。

    OVERRIDE    必要时强制先卸载文件系统。该卷上所有已打开的句柄都将
                不再有效。

    DUPLICATE   仅限 UDF：此标志适用于 2.5 或更高版本的 UDF 格式。
                此标志指示格式化操作将文件系统元数据复制到磁盘上的第二组
                扇区。复制的元数据可供修复或恢复应用程序等应用程序使用。
                如果发现主元数据扇区损坏，系统将从复制的扇区读取文件系统
                元数据。

    NOWAIT      强制命令在格式化过程仍在进行时立即返回。如果未指定
                NOWAIT，DiskPart 将以百分比显示格式化进度。

    NOERR       仅限脚本。遇到错误时，DiskPart 会继续处理命令，就好像未发生
                错误一样。如果不使用 NOERR 参数，错误会导致 DiskPart 退出
                并返回错误代码。

    必须先选择一个卷，此操作才能成功。

示例：

    FORMAT FS=NTFS LABEL="New Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.
Language=Taiwanese
    格式化指定的磁碟區以供 LiberNT 使用。

語法:  FORMAT [[FS=<FS>] [REVISION=<X.XX>] | RECOMMENDED] [LABEL=<"label">]
                [UNIT=<N>] [QUICK] [COMPRESS] [OVERRIDE] [DUPLICATE] [NOWAIT]
                [NOERR]

    FS=<FS>     指定檔案系統的類型。如果沒有提供檔案系統，則會使用
                FILESYSTEMS 命令顯示的預設檔案系統。

    REVISION=<X.XX>

                指定檔案系統修訂編號 (如適用)。

    RECOMMENDED 如果指定這個參數，請使用建議的檔案系統及修訂編號以取代
                預設的修訂編號 (如果有建議的話)。
                FILESYSTEMS 命令可顯示建議的檔案系統 (如果有建議設定)。

    LABEL=<"label">

                指定磁碟區標籤。

    UNIT=<N>    覆寫預設的配置單位大小。在一般使用情況下，強烈建議使用預設
                設定。您可以使用 FILESYSTEMS 命令來顯示特定檔案系統的
                預設配置單位大小。

                NTFS 壓縮不支援超過 4096 的配置單位大小。

    QUICK       進行快速格式化。

    COMPRESS    只限 NTFS: 預設情況下，在新磁碟區上建立的檔案將會被壓縮。

    OVERRIDE    如果有必要，會強制先解下磁碟區。所有已開啟的磁碟區
                控制代碼將會失效。

    DUPLICATE   只限 UDF: 這個旗標適用於 UDF 格式 2.5 或更高版本。
                這個旗標會指示格式化操作將檔案系統的中繼資料複製到磁碟上的
                第二組扇區。複製的中繼資料可被應用程式使用，例如修復或恢復
                應用程式。如果系統發現主要中繼資料扇區損壞，則會從複製扇區
                中讀取檔案系統中繼資料。

    NOWAIT      當格式化程序仍在進行中的時候，強制該命令立刻返回。
                如果沒有指定 NOWAIT，DiskPart 將會以百分比顯示格式化進度。

    NOERR       只限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束，並傳回錯誤碼。

    您必須先選擇一個磁碟區，才能完成這個操作。

範例:

    FORMAT FS=NTFS LABEL="New Volume" QUICK COMPRESS
    FORMAT RECOMMENDED OVERRIDE
.


MessageId=10029
SymbolicName=MSG_COMMAND_GPT
Severity=Informational
Facility=System
Language=English
    On basic GUID partition table (GPT) disks, assigns the GPT attribute(s) to
    the partition with focus.

Syntax:  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                The hexadecimal value indicating the attributes to apply to the
                partition with focus. The GPT attribute field is a 64-bit field
                that contains two subfields. The higher field is interpreted
                only in the context of a particular partition type GUID, while
                the lower field is common to all partition types.

                The following attribute can be set on any partition:

                0x0000000000000001 marks the partition as required. This
                indicates to all disk management utilities that the partition
                should not be deleted. The EFI System partition contains only
                those binaries necessary to start the operating system. This
                makes it easy for original equipment manufacturer (OEM) or
                operating system-specific binaries to be placed in other
                partitions.

                For basic data partitions, the following attributes are defined:

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                Prevents the partition from having a drive
                letter automatically assigned. By default, each partition is
                assigned a new drive letter and a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. Setting this attribute ensures
                that when a disk is moved to a new computer, a new drive letter
                will not be automatically generated. Instead, the user can
                manually assign drive letters.

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                Defines the partition's volume as hidden.
                Setting this attribute specifies that the volume will not be
                assigned a drive letter or a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. A hidden partition's
                volume is not reported by Win32 APIs such as FindFirstVolume
                and FindNextVolume.

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                Defines the partition as being a Volume Snapshot Service
                shadow copy volume. Fle system filters use this flag to
                prevent the filter from attaching to the volume.

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                Prevents the volume from being written to.

                Other attributes may be added at any time.

    GPT partition attributes give additional information about the use of the
    partition.

    A basic GPT partition must be selected for this operation to succeed.

    Caution:

        Changing the GPT attributes might cause your basic data volumes to
        fail to be assigned drive letters, or prevent the file system from
        mounting. Unless you are an original equipment manufacturer (OEM)
        or an IT professional experienced with GPT disks, do not change GPT
        attributes.

Example:

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=German
    Weist auf GPT-Basisdatenträgern (GPT = GUID-Partitionstabelle) der
    ausgewählten Partition die GPT-Attribute zu.

Syntax:  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                Der Hexadezimalwert gibt die Attribute an, die auf die
                ausgewählte Partition angewendet werden sollen. Das GPT-Attributfeld
                ist ein 64-Bit-Feld, das zwei Unterfelder enthält. Das höhere Feld wird nur
                im Kontext einer bestimmten Partitionstyp-GUID interpretiert, während
                das niedrigere Feld für alle Partitionstypen verwendet wird.

                Folgendes Attribut kann für alle Partitionen festgelegt werden:

                0x0000000000000001 markiert die Partition als erforderlich. Damit
                wird allen Hilfsprogrammen zur Datenträgerverwaltung angezeigt, dass
                die Partition nicht gelöscht werden darf. Die EFI-Systempartition enthält
                nur die zum Starten des Betriebssystems erforderlichen Binärdateien. Dadurch
                können OEM-spezifische oder für das Betriebssystem erforderliche
                Binärdateien problemlos in anderen Partitionen abgelegt
                werden.

                Für Basisdatenpartitionen sind folgende Attribute definiert:

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                Verhindert, dass der Partition automatisch ein
                Laufwerkbuchstabe zugewiesen wird. Standardmäßig wird jeder Partition ein neuer
                Laufwerkbuchstabe und ein Volume-GUID-Pfadname zugewiesen. Der
                Laufwerkbuchstabe und der Volume-GUID-Pfadname können verwendet werden,
                um das Volume mit Win32 APIs zu öffnen. Durch Festlegen dieses
                Attributs wird sichergestellt, dass bei der Übertragung nicht automatisch
                ein neuer Laufwerkbuchstabe generiert wird. Stattdessen kann der Benutzer
                Laufwerkbuchstaben manuell zuweisen.

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                Definiert das Volume der Partition als versteckt. Mit
                diesem Attribut wird festgelegt, dass dem Volume weder ein
                Laufwerkbuchstabe noch ein Volume-GUID-Pfadname zugewiesen wird. Der
                Laufwerkbuchstabe und der Volume-GUID-Pfadname können verwendet werden,
                um das Volume mit Win32 APIs zu öffnen. Das Volume einer
                versteckten Partition wird nicht von Win32 APIs wie FindFirstVolume
                und FindNextVolume gemeldet.

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                Definiert die Partition als Schattenkopievolume des
                Volumemomentaufnahmedienstes. Dateisystemfilter verwenden dieses Kennzeichen,
                um zu verhindern, dass der Filter mit dem Volume verbunden wird.

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                Verhindert, dass in das Volume geschrieben wird.

                Weitere Attribute können jederzeit hinzugefügt werden.

    GPT-Partitionsattribute stellen zusätzliche Informationen zur Verwendung
    der Partition bereit. Damit dieser Vorgang erfolgreich ausgeführt
    werden kann, muss eine GPT-Basispartition ausgewählt werden.

    Achtung:

        Änderungen von GPT-Attributen können dazu führen, dass die Basisdatenvolumes
        nicht mehr eingebunden oder den Volumes keine Laufwerkbuchstaben
        zugewiesen werden können. Sofern Sie kein Originalgerätehersteller (OEM)
        oder IT-Fachmann und im Umgang mit GPT-Datenträgern
        erfahren sind, sollten Sie keine GPT-Attribute ändern.

Beispiel:

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=Polish
    On basic GUID partition table (GPT) disks, assigns the GPT attribute(s) to
    the partition with focus.

Syntax:  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                The hexadecimal value indicating the attributes to apply to the
                partition with focus. The GPT attribute field is a 64-bit field
                that contains two subfields. The higher field is interpreted
                only in the context of a particular partition type GUID, while
                the lower field is common to all partition types.

                The following attribute can be set on any partition:

                0x0000000000000001 marks the partition as required. This
                indicates to all disk management utilities that the partition
                should not be deleted. The EFI System partition contains only
                those binaries necessary to start the operating system. This
                makes it easy for original equipment manufacturer (OEM) or
                operating system-specific binaries to be placed in other
                partitions.

                For basic data partitions, the following attributes are defined:

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                Prevents the partition from having a drive
                letter automatically assigned. By default, each partition is
                assigned a new drive letter and a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. Setting this attribute ensures
                that when a disk is moved to a new computer, a new drive letter
                will not be automatically generated. Instead, the user can
                manually assign drive letters.

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                Defines the partition's volume as hidden.
                Setting this attribute specifies that the volume will not be
                assigned a drive letter or a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. A hidden partition's
                volume is not reported by Win32 APIs such as FindFirstVolume
                and FindNextVolume.

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                Defines the partition as being a Volume Snapshot Service
                shadow copy volume. Fle system filters use this flag to
                prevent the filter from attaching to the volume.

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                Prevents the volume from being written to.

                Other attributes may be added at any time.

    GPT partition attributes give additional information about the use of the
    partition.

    A basic GPT partition must be selected for this operation to succeed.

    Caution:

        Changing the GPT attributes might cause your basic data volumes to
        fail to be assigned drive letters, or prevent the file system from
        mounting. Unless you are an original equipment manufacturer (OEM)
        or an IT professional experienced with GPT disks, do not change GPT
        attributes.

Example:

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=Portugese
    On basic GUID partition table (GPT) disks, assigns the GPT attribute(s) to
    the partition with focus.

Syntax:  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                The hexadecimal value indicating the attributes to apply to the
                partition with focus. The GPT attribute field is a 64-bit field
                that contains two subfields. The higher field is interpreted
                only in the context of a particular partition type GUID, while
                the lower field is common to all partition types.

                The following attribute can be set on any partition:

                0x0000000000000001 marks the partition as required. This
                indicates to all disk management utilities that the partition
                should not be deleted. The EFI System partition contains only
                those binaries necessary to start the operating system. This
                makes it easy for original equipment manufacturer (OEM) or
                operating system-specific binaries to be placed in other
                partitions.

                For basic data partitions, the following attributes are defined:

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                Prevents the partition from having a drive
                letter automatically assigned. By default, each partition is
                assigned a new drive letter and a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. Setting this attribute ensures
                that when a disk is moved to a new computer, a new drive letter
                will not be automatically generated. Instead, the user can
                manually assign drive letters.

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                Defines the partition's volume as hidden.
                Setting this attribute specifies that the volume will not be
                assigned a drive letter or a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. A hidden partition's
                volume is not reported by Win32 APIs such as FindFirstVolume
                and FindNextVolume.

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                Defines the partition as being a Volume Snapshot Service
                shadow copy volume. Fle system filters use this flag to
                prevent the filter from attaching to the volume.

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                Prevents the volume from being written to.

                Other attributes may be added at any time.

    GPT partition attributes give additional information about the use of the
    partition.

    A basic GPT partition must be selected for this operation to succeed.

    Caution:

        Changing the GPT attributes might cause your basic data volumes to
        fail to be assigned drive letters, or prevent the file system from
        mounting. Unless you are an original equipment manufacturer (OEM)
        or an IT professional experienced with GPT disks, do not change GPT
        attributes.

Example:

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=Romanian
    On basic GUID partition table (GPT) disks, assigns the GPT attribute(s) to
    the partition with focus.

Syntax:  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                The hexadecimal value indicating the attributes to apply to the
                partition with focus. The GPT attribute field is a 64-bit field
                that contains two subfields. The higher field is interpreted
                only in the context of a particular partition type GUID, while
                the lower field is common to all partition types.

                The following attribute can be set on any partition:

                0x0000000000000001 marks the partition as required. This
                indicates to all disk management utilities that the partition
                should not be deleted. The EFI System partition contains only
                those binaries necessary to start the operating system. This
                makes it easy for original equipment manufacturer (OEM) or
                operating system-specific binaries to be placed in other
                partitions.

                For basic data partitions, the following attributes are defined:

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                Prevents the partition from having a drive
                letter automatically assigned. By default, each partition is
                assigned a new drive letter and a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. Setting this attribute ensures
                that when a disk is moved to a new computer, a new drive letter
                will not be automatically generated. Instead, the user can
                manually assign drive letters.

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                Defines the partition's volume as hidden.
                Setting this attribute specifies that the volume will not be
                assigned a drive letter or a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. A hidden partition's
                volume is not reported by Win32 APIs such as FindFirstVolume
                and FindNextVolume.

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                Defines the partition as being a Volume Snapshot Service
                shadow copy volume. Fle system filters use this flag to
                prevent the filter from attaching to the volume.

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                Prevents the volume from being written to.

                Other attributes may be added at any time.

    GPT partition attributes give additional information about the use of the
    partition.

    A basic GPT partition must be selected for this operation to succeed.

    Caution:

        Changing the GPT attributes might cause your basic data volumes to
        fail to be assigned drive letters, or prevent the file system from
        mounting. Unless you are an original equipment manufacturer (OEM)
        or an IT professional experienced with GPT disks, do not change GPT
        attributes.

Example:

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=Russian
    On basic GUID partition table (GPT) disks, assigns the GPT attribute(s) to
    the partition with focus.

Syntax:  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                The hexadecimal value indicating the attributes to apply to the
                partition with focus. The GPT attribute field is a 64-bit field
                that contains two subfields. The higher field is interpreted
                only in the context of a particular partition type GUID, while
                the lower field is common to all partition types.

                The following attribute can be set on any partition:

                0x0000000000000001 marks the partition as required. This
                indicates to all disk management utilities that the partition
                should not be deleted. The EFI System partition contains only
                those binaries necessary to start the operating system. This
                makes it easy for original equipment manufacturer (OEM) or
                operating system-specific binaries to be placed in other
                partitions.

                For basic data partitions, the following attributes are defined:

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                Prevents the partition from having a drive
                letter automatically assigned. By default, each partition is
                assigned a new drive letter and a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. Setting this attribute ensures
                that when a disk is moved to a new computer, a new drive letter
                will not be automatically generated. Instead, the user can
                manually assign drive letters.

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                Defines the partition's volume as hidden.
                Setting this attribute specifies that the volume will not be
                assigned a drive letter or a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. A hidden partition's
                volume is not reported by Win32 APIs such as FindFirstVolume
                and FindNextVolume.

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                Defines the partition as being a Volume Snapshot Service
                shadow copy volume. Fle system filters use this flag to
                prevent the filter from attaching to the volume.

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                Prevents the volume from being written to.

                Other attributes may be added at any time.

    GPT partition attributes give additional information about the use of the
    partition.

    A basic GPT partition must be selected for this operation to succeed.

    Caution:

        Changing the GPT attributes might cause your basic data volumes to
        fail to be assigned drive letters, or prevent the file system from
        mounting. Unless you are an original equipment manufacturer (OEM)
        or an IT professional experienced with GPT disks, do not change GPT
        attributes.

Example:

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=Albanian
    On basic GUID partition table (GPT) disks, assigns the GPT attribute(s) to
    the partition with focus.

Syntax:  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                The hexadecimal value indicating the attributes to apply to the
                partition with focus. The GPT attribute field is a 64-bit field
                that contains two subfields. The higher field is interpreted
                only in the context of a particular partition type GUID, while
                the lower field is common to all partition types.

                The following attribute can be set on any partition:

                0x0000000000000001 marks the partition as required. This
                indicates to all disk management utilities that the partition
                should not be deleted. The EFI System partition contains only
                those binaries necessary to start the operating system. This
                makes it easy for original equipment manufacturer (OEM) or
                operating system-specific binaries to be placed in other
                partitions.

                For basic data partitions, the following attributes are defined:

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                Prevents the partition from having a drive
                letter automatically assigned. By default, each partition is
                assigned a new drive letter and a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. Setting this attribute ensures
                that when a disk is moved to a new computer, a new drive letter
                will not be automatically generated. Instead, the user can
                manually assign drive letters.

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                Defines the partition's volume as hidden.
                Setting this attribute specifies that the volume will not be
                assigned a drive letter or a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. A hidden partition's
                volume is not reported by Win32 APIs such as FindFirstVolume
                and FindNextVolume.

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                Defines the partition as being a Volume Snapshot Service
                shadow copy volume. Fle system filters use this flag to
                prevent the filter from attaching to the volume.

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                Prevents the volume from being written to.

                Other attributes may be added at any time.

    GPT partition attributes give additional information about the use of the
    partition.

    A basic GPT partition must be selected for this operation to succeed.

    Caution:

        Changing the GPT attributes might cause your basic data volumes to
        fail to be assigned drive letters, or prevent the file system from
        mounting. Unless you are an original equipment manufacturer (OEM)
        or an IT professional experienced with GPT disks, do not change GPT
        attributes.

Example:

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=Turkish
    On basic GUID partition table (GPT) disks, assigns the GPT attribute(s) to
    the partition with focus.

Syntax:  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                The hexadecimal value indicating the attributes to apply to the
                partition with focus. The GPT attribute field is a 64-bit field
                that contains two subfields. The higher field is interpreted
                only in the context of a particular partition type GUID, while
                the lower field is common to all partition types.

                The following attribute can be set on any partition:

                0x0000000000000001 marks the partition as required. This
                indicates to all disk management utilities that the partition
                should not be deleted. The EFI System partition contains only
                those binaries necessary to start the operating system. This
                makes it easy for original equipment manufacturer (OEM) or
                operating system-specific binaries to be placed in other
                partitions.

                For basic data partitions, the following attributes are defined:

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                Prevents the partition from having a drive
                letter automatically assigned. By default, each partition is
                assigned a new drive letter and a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. Setting this attribute ensures
                that when a disk is moved to a new computer, a new drive letter
                will not be automatically generated. Instead, the user can
                manually assign drive letters.

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                Defines the partition's volume as hidden.
                Setting this attribute specifies that the volume will not be
                assigned a drive letter or a volume GUID pathname. Both
                the drive letter and the volume GUID pathname can be used to
                open the volume using Win32 APIs. A hidden partition's
                volume is not reported by Win32 APIs such as FindFirstVolume
                and FindNextVolume.

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                Defines the partition as being a Volume Snapshot Service
                shadow copy volume. Fle system filters use this flag to
                prevent the filter from attaching to the volume.

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                Prevents the volume from being written to.

                Other attributes may be added at any time.

    GPT partition attributes give additional information about the use of the
    partition.

    A basic GPT partition must be selected for this operation to succeed.

    Caution:

        Changing the GPT attributes might cause your basic data volumes to
        fail to be assigned drive letters, or prevent the file system from
        mounting. Unless you are an original equipment manufacturer (OEM)
        or an IT professional experienced with GPT disks, do not change GPT
        attributes.

Example:

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=Chinese
    在基本 GUID 分区表 (GPT) 磁盘上，将 GPT 属性分配给具有焦点的分区。

语法：  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                指示要应用于具有焦点的分区的属性的十六进制值。GPT 属性
                字段是一个 64 位字段，包含两个子字段。高位字段仅在特定
                分区类型 GUID 的上下文中解释，而低位字段对所有分区类型
                通用。

                可以在任何分区上设置以下属性：

                0x0000000000000001 将分区标记为必需。这会向所有磁盘管理
                实用工具指示不应删除该分区。EFI 系统分区仅包含启动操作
                系统所需的二进制文件。这使得原始设备制造商 (OEM) 或特定
                于操作系统的二进制文件可以轻松放置在其他分区中。

                对于基本数据分区，定义了以下属性：

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                防止自动为分区分配驱动器号。默认情况下，每个分区都会
                分配一个新的驱动器号和一个卷 GUID 路径名。驱动器号和
                卷 GUID 路径名都可用于通过 Win32 API 打开卷。设置此属性
                可确保将磁盘移动到新计算机时，不会自动生成新的驱动器号。
                用户可以改为手动分配驱动器号。

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                将分区的卷定义为隐藏。设置此属性表示不会为该卷分配
                驱动器号或卷 GUID 路径名。驱动器号和卷 GUID 路径名都可
                用于通过 Win32 API 打开卷。FindFirstVolume 和
                FindNextVolume 等 Win32 API 不会报告隐藏分区的卷。

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                将分区定义为卷影复制服务卷影副本卷。文件系统筛选器使用
                此标志防止筛选器附加到该卷。

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                防止向卷写入数据。

                其他属性可随时添加。

    GPT 分区属性提供有关分区用途的附加信息。

    必须先选择一个基本 GPT 分区，此操作才能成功。

    注意：

        更改 GPT 属性可能会导致基本数据卷无法分配驱动器号，或阻止
        文件系统装入。除非您是原始设备制造商 (OEM) 或熟悉 GPT 磁盘
        的 IT 专业人员，否则请勿更改 GPT 属性。

示例：

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.
Language=Taiwanese
    在基本 GUID 磁碟分割表格 (GPT) 磁碟上，將 GPT 屬性指派給
    具有焦點的磁碟分割。

語法：  GPT ATTRIBUTES=<N>

    ATTRIBUTES=<N>

                指出要套用到具有焦點之磁碟分割的屬性的十六進位值。
                GPT 屬性欄位是一個 64 位元欄位，包含兩個子欄位。高位元
                欄位僅在特定磁碟分割類型 GUID 的內容中解譯，而低位元
                欄位則適用於所有磁碟分割類型。

                下列屬性可設定於任何磁碟分割：

                0x0000000000000001 會將磁碟分割標記為必要。這會向所有
                磁碟管理公用程式指出不應刪除此磁碟分割。EFI 系統磁碟分割
                僅包含啟動作業系統所需的二進位檔案。這使得原始設備製造商
                (OEM) 或作業系統專用的二進位檔案能輕鬆放置於其他磁碟分割中。

                針對基本資料磁碟分割，已定義下列屬性：

                0x8000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER
                防止系統自動指派磁碟機代號給該磁碟分割。依預設，系統會
                為每個磁碟分割指派新的磁碟機代號及磁碟區 GUID 路徑名稱。
                磁碟機代號與磁碟區 GUID 路徑名稱皆可用於透過 Win32 API
                開啟磁碟區。設定此屬性可確保當磁碟移至新電腦時，系統不會
                自動產生新的磁碟機代號。使用者可改為手動指派磁碟機代號。

                0x4000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_HIDDEN
                將磁碟分割的磁碟區定義為隱藏。設定此屬性表示系統不會為該
                磁碟區指派磁碟機代號或磁碟區 GUID 路徑名稱。磁碟機代號與
                磁碟區 GUID 路徑名稱皆可用於透過 Win32 API 開啟磁碟區。
                諸如 FindFirstVolume 與 FindNextVolume 等 Win32 API 不會
                回報隱藏磁碟分割的磁碟區。

                0x2000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_SHADOW_COPY
                將磁碟分割定義為磁碟區陰影複製服務陰影複製磁碟區。檔案
                系統篩選器使用此旗標防止篩選器附加至該磁碟區。

                0x1000000000000000
                GPT_BASIC_DATA_ATTRIBUTE_READ_ONLY
                防止寫入資料至該磁碟區。

                系統隨時可能新增其他屬性。

    GPT 磁碟分割屬性提供有關磁碟分割用途的額外資訊。

    您必須先選取一個基本 GPT 磁碟分割，才能順利完成此操作。

    注意：

        變更 GPT 屬性可能會導致基本資料磁碟區無法指派磁碟機代號，
        或使檔案系統無法掛接。除非您是原始設備製造商 (OEM) 或熟悉
        GPT 磁碟的 IT 專業人員，否則請勿變更 GPT 屬性。

範例：

    GPT ATTRIBUTES=0x8000000000000000
    GPT ATTRIBUTES=0xF000000000000001
.


MessageId=10030
SymbolicName=MSG_COMMAND_HELP
Severity=Informational
Facility=System
Language=English
    Displays a list of the available commands or detailed help information for a
    specified command.

Syntax:  HELP [<COMMAND>]

    <COMMAND>   The command for which to display detail help.

    If no command is specified, HELP will display all possible commands.

Example:

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=German
    Zeigt eine Liste der verfügbaren Befehle oder detaillierte
    Hilfeinformationen zu einem bestimmten Befehl an.

Syntax:  HELP [<BEFEHL>]

    <BEFEHL>   Der Befehl, zu dem eine detaillierte Hilfe angezeigt
               werden soll.

    Wenn kein Befehl angegeben ist, werden mit HELP alle verfügbaren Befehle
    angezeigt.

Beispiel:

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=Polish
    Wyświetla listę dostępnych poleceń lub szczegółową pomoc dotyczącą
    danego polecenia.

Składnia:  HELP [<POLECENIE>]

    <POLECENIE>   Polecenie, dla którego ma zostać wyświetlona szczegółowa
                  pomoc.

    Jeśli polecenie nie jest określone, polecenie HELP wyświetla
    wszystkie możliwe polecenia.

Przykład:

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=Portugese
    Displays a list of the available commands or detailed help information for a
    specified command.

Syntax:  HELP [<COMMAND>]

    <COMMAND>   The command for which to display detail help.

    If no command is specified, HELP will display all possible commands.

Example:

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=Romanian
    Afișează o listă a comenzilor disponibile sau informații detaliate
    de ajutor pentru o comandă specificată.

Sintaxă:  HELP [<COMMAND>]

    <COMMAND>   Comanda pentru care se afișează ajutorul detaliat.

    Dacă nu este specificată nicio comandă, comanda HELP va afișa
    toate comenzile posibile.

De exemplu:

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=Russian
    Displays a list of the available commands or detailed help information for a
    specified command.

Syntax:  HELP [<COMMAND>]

    <COMMAND>   The command for which to display detail help.

    If no command is specified, HELP will display all possible commands.

Example:

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=Albanian
    Displays a list of the available commands or detailed help information for a
    specified command.

Syntax:  HELP [<COMMAND>]

    <COMMAND>   The command for which to display detail help.

    If no command is specified, HELP will display all possible commands.

Example:

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=Turkish
    Displays a list of the available commands or detailed help information for a
    specified command.

Syntax:  HELP [<COMMAND>]

    <COMMAND>   The command for which to display detail help.

    If no command is specified, HELP will display all possible commands.

Example:

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=Chinese
    显示可用命令列表，或指定命令的详细帮助信息。

语法：  HELP [<COMMAND>]

    <COMMAND>   要显示其详细帮助的命令。

    如果未指定命令，HELP 将显示所有可用命令。

示例：

    HELP
    HELP CREATE PARTITION PRIMARY
.
Language=Taiwanese
    顯示可用的命令清單，或指定之命令的詳細說明。

語法:  HELP [<COMMAND>]

    <COMMAND>   要顯示其詳細說明的命令。

    如果沒有指定命令，HELP 將會顯示所有可能的命令。

範例:

    HELP
    HELP CREATE PARTITION PRIMARY
.


MessageId=10031
SymbolicName=MSG_COMMAND_IMPORT
Severity=Informational
Facility=System
Language=English
<Add IMPORT command help text here>
.
Language=German
<Add IMPORT command help text here>
.
Language=Polish
<Add IMPORT command help text here>
.
Language=Portugese
<Add IMPORT command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda IMPORT>
.
Language=Russian
<Add IMPORT command help text here>
.
Language=Albanian
<Add IMPORT command help text here>
.
Language=Turkish
<Add IMPORT command help text here>
.
Language=Chinese
<在此添加 IMPORT 命令帮助文本>
.
Language=Taiwanese
<在此新增 IMPORT 命令說明文字>
.


MessageId=10032
SymbolicName=MSG_COMMAND_INACTIVE
Severity=Informational
Facility=System
Language=English
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as inactive.

Syntax:  INACTIVE

    The computer may start from the next option specified in the BIOS such as a
    CD-ROM drive or a Pre-Boot eXecution Environment (PXE)-based boot
    environment (such as Remote Installation Services (RIS)) when you restart
    the computer.

    A partition must be selected for this operation to succeed.

    Caution:

        Your computer might not start without an active partition. Do not mark
        a system or boot partition as inactive unless you are an experienced
        user with a thorough understanding of LiberNT storage management.

Example:

    INACTIVE
.
Language=German
    Markiert auf Datenträgern mit MBR-Datenträgerformat (Master Boot
    Record) die Partition, die den Fokus hat, als inaktive Partition.

Syntax:  INACTIVE

    Der Computer kann über die nächste im BIOS angegebene Option gestartet
    werden, z.B. von einem CD-ROM-Laufwerk oder aus einer PXE-basierten
    (Pre-Boot eXecution Environment) Startumgebung (z.B.
    Remoteinstallationsdienste, RIS), wenn der Computer neu startet.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss eine
    Partition ausgewählt sein.

    Vorsicht:

        Möglicherweise kann der Computer nicht gestartet werden, wenn es
        keine aktive Partition gibt. Markieren Sie eine System- oder
        Startpartition nur dann als inaktiv, wenn Sie ein erfahrener
        Benutzer und mit der LiberNT-Speicherverwaltung umfassend vertraut
        sind.

Beispiel:

    INACTIVE
.
Language=Polish
    Na dyskach zawierających formatowanie z głównym rekordem rozruchowym (MBR)
    oznacza partycję, na której jest ustawiony fokus, jako nieaktywną.

Składnia:  INACTIVE

    Podczas ponownego uruchamiania komputer może zostać uruchomiony według
    następnej opcji określonej w systemie BIOS, takiej jak stacja dysków
    CD-ROM lub środowisko rozruchowe oparte na środowisku PXE (Pre-Boot
    eXecution Environment), na przykład usługi instalacji zdalnej (RIS).

    Aby operacja się powiodła, musi być wybrana partycja.

    Uwaga:

        Komputer może nie zostać uruchomiony bez aktywnej partycji. Jeśli
        użytkownik nie dysponuje doświadczeniem w zakresie zarządzania
        magazynami systemu Windows, nie powinien oznaczać partycji systemowej
        ani rozruchowej jako nieaktywnej.

Przykład:

    INACTIVE
.
Language=Portugese
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as inactive.

Syntax:  INACTIVE

    The computer may start from the next option specified in the BIOS such as a
    CD-ROM drive or a Pre-Boot eXecution Environment (PXE)-based boot
    environment (such as Remote Installation Services (RIS)) when you restart
    the computer.

    A partition must be selected for this operation to succeed.

    Caution:

        Your computer might not start without an active partition. Do not mark
        a system or boot partition as inactive unless you are an experienced
        user with a thorough understanding of LiberNT storage management.

Example:

    INACTIVE
.
Language=Romanian
    Pe discurile cu formatare Registrul principal de inițializare (MBR),
    marchează partiția în cauză ca inactivă.

Sintaxă:  INACTIVE

    Calculatorul poate începe cu următoarea opțiune specificată în BIOS cum ar
    fi, un mediu de inițializare pe un disc CD-ROM sau pe un Mediu de execuție
    de preinițializare (PXE) (cum ar fi, Servicii de instalare de la distanță
    (RIS)) atunci când vă reporniți calculatorul.

    O partiție trebuie să fie selectată pentru ca această operațiune
    să reușească.

    Atenție:

        Calculatorul dumneavoastră ar putea să nu pornească fără o partiție
        activă. Nu marcați o partiție de sistem sau de inițializare ca inactivă
        dacă nu sunteți un utilizator experimentat cu o înțelegere aprofundată
        a gestionării stocării LiberNT.

De exemplu:

    INACTIVE
.
Language=Russian
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as inactive.

Syntax:  INACTIVE

    The computer may start from the next option specified in the BIOS such as a
    CD-ROM drive or a Pre-Boot eXecution Environment (PXE)-based boot
    environment (such as Remote Installation Services (RIS)) when you restart
    the computer.

    A partition must be selected for this operation to succeed.

    Caution:

        Your computer might not start without an active partition. Do not mark
        a system or boot partition as inactive unless you are an experienced
        user with a thorough understanding of LiberNT storage management.

Example:

    INACTIVE
.
Language=Albanian
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as inactive.

Syntax:  INACTIVE

    The computer may start from the next option specified in the BIOS such as a
    CD-ROM drive or a Pre-Boot eXecution Environment (PXE)-based boot
    environment (such as Remote Installation Services (RIS)) when you restart
    the computer.

    A partition must be selected for this operation to succeed.

    Caution:

        Your computer might not start without an active partition. Do not mark
        a system or boot partition as inactive unless you are an experienced
        user with a thorough understanding of LiberNT storage management.

Example:

    INACTIVE
.
Language=Turkish
    On disks with master boot record (MBR) disk formatting, marks
    the partition with focus as inactive.

Syntax:  INACTIVE

    The computer may start from the next option specified in the BIOS such as a
    CD-ROM drive or a Pre-Boot eXecution Environment (PXE)-based boot
    environment (such as Remote Installation Services (RIS)) when you restart
    the computer.

    A partition must be selected for this operation to succeed.

    Caution:

        Your computer might not start without an active partition. Do not mark
        a system or boot partition as inactive unless you are an experienced
        user with a thorough understanding of LiberNT storage management.

Example:

    INACTIVE
.
Language=Chinese
    在采用主引导记录 (MBR) 磁盘格式的磁盘上，将具有焦点的分区
    标记为非活动。

语法：  INACTIVE

    重新启动计算机时，计算机可能会从 BIOS 中指定的下一个选项启动，
    例如 CD-ROM 驱动器或基于预启动执行环境 (PXE) 的启动环境
    （例如远程安装服务 (RIS)）。

    必须先选择一个分区，此操作才能成功。

    注意：

        如果没有活动分区，您的计算机可能无法启动。除非您是充分
        了解 LiberNT 存储管理的经验丰富的用户，否则请勿将系统分区
        或启动分区标记为非活动。

示例：

    INACTIVE
.
Language=Taiwanese
    在具有主開機記錄 (MBR) 磁碟格式的磁碟上，
    將已選擇的磁碟分割標示為非使用中。

語法:  INACTIVE

    當您重新啟動電腦時，電腦可以從您在 BIOS 中指定的下一個選項啟動，
    例如 CD-ROM 光碟機或開機前執行環境 (PXE) 的開機環境
    (例如，遠端安裝服務\r\n (RIS))。

    您必須先選擇一個磁碟分割，才能完成這個操作。

    注意:

        如果沒有使用中的磁碟分割，您的電腦將無法啟動。
        除非您是非常熟悉 LiberNT 存放管理的進階使用者，
        否則請勿將系統或開機磁碟分割標示為非使用中。

範例:

    INACTIVE
.


MessageId=10033
SymbolicName=MSG_COMMAND_LIST_DISK
Severity=Informational
Facility=System
Language=English
    Displays a list of disks.

Syntax:  LIST DISK

    Displays a list of disks and information about them, such as their
    size, amount of available free space, whether the disk is a basic
    or dynamic disk, and whether the disk uses the master boot record
    (MBR) or GUID partition table (GPT) partition style. The disk marked
    with an asterisk (*) has focus.

    Note that the FREE column does not display the total amount of free
    space on the disk, but rather the amount of usable free space left
    on the disk. For example, if you have a 10GB disk with 4 primary
    partitions covering 5GB, there is no usable free space left (no
    more partitions may be created). Another example would be you have
    a 10GB disk with 3 primary partitions and an extended partition
    covering 8GB. The exended partition is of size 3GB with one logical
    drive of size 2GB. The disk will show only 1GB as free - the
    1GB of free space in the extended partition.

Example:

    LIST DISK
.
Language=German
    Zeigt eine Liste der Datenträger an.

Syntax:  LIST DISK

    Zeigt eine Liste mit Datenträgern und entsprechenden Informa-
    tionen an - beispielsweise Größe, verfügbarer Speicherplatz sowie
    Angaben dazu, ob es sich bei dem Datenträger um einen
    Basisdatenträger oder um einen dynamischer Datenträger handelt
    und ob der MBR- oder der GUID-Partitionsstil (Master Boot Record
    oder GUID-Partitionstabelle) verwendet wird.
    Den Fokus besitzt der mit einem Sternchen (*) markierte Datenträger.

    In der Spalte "FREE" wird nicht der gesamte freie Speicherplatz
    auf dem Datenträger, sondern der verbleibende, verwendbare freie
    Speicherplatz angezeigt. Bei einem Datenträger mit 10 GB mit
    4 primären Partitionen zu 5 GB verbleibt beispielsweise kein freier
    verwendbarer Speicherplatz (es können keine weiteren Partitionen
    erstellt werden). Ein weiteres Beispiel ist ein 10 GB Datenträger mit
    3 primären Partitionen und einer erweiterten Partition mit 8 GB. Die
    erweiterte Partition besitzt eine Größe von 3 GB mit einem logischen
    Laufwerk (2 GB). Für den Datenträger wird nur 1 GB als frei
    angezeigt - 1 GB freier Speicherplatz in der erweiterten Partition.

Beispiel:

    LIST DISK
.
Language=Polish
    Wyświetla listę dysków.

Składnia:  LIST DISK

    Wyświetla listę dysków oraz dotyczące ich informacje, takie jak rozmiar,
    ilość dostępnego wolnego miejsca, informację, czy dysk jest podstawowy
    lub dynamiczny oraz czy dysk używa głównego rekordu rozruchowego (MBR)
    lub stylu partycji tabeli partycji identyfikatora GUID (GPT). Fokus jest
    ustawiony na dysku oznaczonym gwiazdką (*).

    Należy zauważyć, że w kolumnie WOLNE nie jest wyświetlana całkowita
    ilość wolnego miejsca na dysku, ale ilość pozostałego wolnego miejsca
    na dysku zdatnego do użytku. Jeśli na przykład dysk o pojemności 10 GB
    zawiera 4 partycje główne zajmujące 5 GB, na dysku nie ma wolnego
    miejsca (nie można utworzyć następnych partycji). W innym przykładzie
    dysk o pojemności 10 GB zawiera 3 partycje główne oraz partycję
    rozszerzoną zajmujące 8 GB. Partycja rozszerzona ma rozmiar 3 GB
    przy jednym dysku logicznym o rozmiarze 2 GB. Na dysku zostanie
    pokazany tylko 1 GB wolnego miejsca i jest to 1 GB wolnego miejsca
    w partycji rozszerzonej.

Przykład:

    LIST DISK
.
Language=Portugese
    Displays a list of disks.

Syntax:  LIST DISK

    Displays a list of disks and information about them, such as their
    size, amount of available free space, whether the disk is a basic
    or dynamic disk, and whether the disk uses the master boot record
    (MBR) or GUID partition table (GPT) partition style. The disk marked
    with an asterisk (*) has focus.

    Note that the FREE column does not display the total amount of free
    space on the disk, but rather the amount of usable free space left
    on the disk. For example, if you have a 10GB disk with 4 primary
    partitions covering 5GB, there is no usable free space left (no
    more partitions may be created). Another example would be you have
    a 10GB disk with 3 primary partitions and an extended partition
    covering 8GB. The exended partition is of size 3GB with one logical
    drive of size 2GB. The disk will show only 1GB as free - the
    1GB of free space in the extended partition.

Example:

    LIST DISK
.
Language=Romanian
    Afișează o listă de discuri.

Sintaxă:  LIST DISK

    Afișează o listă de discuri și de informații despre ele, cum ar fi
    mărimea lor, cantitatea de spațiu liber disponibil, dacă discul este un
    disc static sau un disc dinamic și dacă discul folosește stilul de
    partiționare Registrul principal de inițializare (MBR) sau tabelul de
    partiționare GUID (GPT). Discul marcat cu un asterisc (*) are marcaj.

    Rețineți că coloana FREE nu afișează cantitatea totală de spațiu liber
    pe disc, dar mai degrabă cantitatea de spațiu liber utilizabil rămas pe
    disc. De exemplu, dacă aveți un disc de 10Go cu 4 partiții primare care
    acoperă 5Go, nu este spațiu liber utilizabil rămas (nu mai pot fi create
    alte partiții). Alt exemplu poate fi că aveți un disc de 10Go cu 3 partiții
    primare și o partiție extinsă care acoperă 8Go. Partiția există are mărimea
    de 3GB cu un disc logic demărime de 2Go. Discul va arăta numai 1Go ca
    spațiu liber - spațiu liber de 1Go în partiția extinsă.

De exemplu:

    LIST DISK
.
Language=Russian
    Displays a list of disks.

Syntax:  LIST DISK

    Displays a list of disks and information about them, such as their
    size, amount of available free space, whether the disk is a basic
    or dynamic disk, and whether the disk uses the master boot record
    (MBR) or GUID partition table (GPT) partition style. The disk marked
    with an asterisk (*) has focus.

    Note that the FREE column does not display the total amount of free
    space on the disk, but rather the amount of usable free space left
    on the disk. For example, if you have a 10GB disk with 4 primary
    partitions covering 5GB, there is no usable free space left (no
    more partitions may be created). Another example would be you have
    a 10GB disk with 3 primary partitions and an extended partition
    covering 8GB. The exended partition is of size 3GB with one logical
    drive of size 2GB. The disk will show only 1GB as free - the
    1GB of free space in the extended partition.

Example:

    LIST DISK
.
Language=Albanian
    Displays a list of disks.

Syntax:  LIST DISK

    Displays a list of disks and information about them, such as their
    size, amount of available free space, whether the disk is a basic
    or dynamic disk, and whether the disk uses the master boot record
    (MBR) or GUID partition table (GPT) partition style. The disk marked
    with an asterisk (*) has focus.

    Note that the FREE column does not display the total amount of free
    space on the disk, but rather the amount of usable free space left
    on the disk. For example, if you have a 10GB disk with 4 primary
    partitions covering 5GB, there is no usable free space left (no
    more partitions may be created). Another example would be you have
    a 10GB disk with 3 primary partitions and an extended partition
    covering 8GB. The exended partition is of size 3GB with one logical
    drive of size 2GB. The disk will show only 1GB as free - the
    1GB of free space in the extended partition.

Example:

    LIST DISK
.
Language=Turkish
    Displays a list of disks.

Syntax:  LIST DISK

    Displays a list of disks and information about them, such as their
    size, amount of available free space, whether the disk is a basic
    or dynamic disk, and whether the disk uses the master boot record
    (MBR) or GUID partition table (GPT) partition style. The disk marked
    with an asterisk (*) has focus.

    Note that the FREE column does not display the total amount of free
    space on the disk, but rather the amount of usable free space left
    on the disk. For example, if you have a 10GB disk with 4 primary
    partitions covering 5GB, there is no usable free space left (no
    more partitions may be created). Another example would be you have
    a 10GB disk with 3 primary partitions and an extended partition
    covering 8GB. The exended partition is of size 3GB with one logical
    drive of size 2GB. The disk will show only 1GB as free - the
    1GB of free space in the extended partition.

Example:

    LIST DISK
.
Language=Chinese
    显示磁盘列表。

语法：  LIST DISK

    显示磁盘列表及其相关信息，例如磁盘大小、可用空闲空间大小、
    磁盘是基本磁盘还是动态磁盘，以及磁盘使用的是主引导记录 (MBR)
    还是 GUID 分区表 (GPT) 分区样式。标有星号 (*) 的磁盘具有焦点。

    请注意，“可用”列显示的不是磁盘上的空闲空间总量，而是磁盘上
    剩余的可用空闲空间量。例如，如果您有一个 10GB 的磁盘，其中
    包含 4 个共占用 5GB 的主分区，则没有剩余的可用空闲空间（无法
    再创建更多分区）。又例如，您有一个 10GB 的磁盘，其中包含 3 个
    主分区和 1 个共占用 8GB 的扩展分区。该扩展分区大小为 3GB，其中
    包含一个大小为 2GB 的逻辑驱动器。此时磁盘将只显示 1GB 可用空间
    ——即扩展分区中的 1GB 空闲空间。

示例：

    LIST DISK
.
Language=Taiwanese
    顯示磁碟清單。

語法:  LIST DISK

    顯示磁碟清單，以及它們的相關資訊，例如大小資訊、可用磁碟空間大小
    (無論該磁碟是基本磁碟或動態磁碟)，及該磁碟是使用主開機記錄 (MBR) 或
    GUID 磁碟分割表格 (GPT) 磁碟分割樣式。有標示星號 (*) 的磁碟是已選擇
    的磁碟。

    請注意，可用 行所標示的不是磁碟上的空間總大小，而是磁碟上剩餘的可用
    空間大小。例如，您有一個 10GB 的磁碟，而磁碟包含了 4 個主要磁碟分割
    (共使用了 5GB)，磁碟將沒有任何可用空間 (不能建立更多磁碟分割)。
    再例如，您有一個 10GB 的磁碟，而磁碟包含了 3 個主要磁碟分割
    和 1 個延伸磁碟分割 (共使用了 8GB)。如該延伸磁碟分割的大小是 3GB，
    而且有 1 個 2GB 的邏輯磁碟分割。這時會顯示磁碟只有 1GB 的可用空間
    (即延伸磁碟分割內的 1GB 可用空間)。

範例:

    LIST DISK
.

MessageId=10034
SymbolicName=MSG_COMMAND_LIST_PARTITION
Severity=Informational
Facility=System
Language=English
    Displays a list of partitions in the partition table for the selected disk.

Syntax:  LIST PARTITION

    On dynamic disks, the partitions do not neccessarily correspond to the
    dynamic volumes on the disk. Partitions may not be created or deleted
    on dynamic disks.

    A disk must be selected for this operation to succeed.

Example:

    LIST PARTITION
.
Language=German
    Zeigt eine Liste der Partitionen in der Partitionstabelle für den
    ausgewählten Datenträger an.

Syntax:  LIST PARTITION

    Auf dynamischen Datenträgern entsprechen die Partitionen nicht unbedingt
    den dynamischen Volumes auf dem Datenträger. Partitionen werden auf
    dynamischen Datenträgern möglicherweise nicht erstellt oder gelöscht.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    Datenträger ausgewählt werden.

Beispiel:

    LIST PARTITION
.
Language=Polish
    Wyświetla listę partycji znajdujących się w tabeli partycji wybranego
    dysku.

Składnia:  LIST PARTITION

    Na dyskach dynamicznych partycje nie muszą być zgodne z woluminami
    dynamicznymi na dysku. Partycji nie można tworzyć na dyskach dynamicznych
    ani ich usuwać z takich dysków.

    Aby ta operacja się powiodła, musi być wybrany dysk.

Przykład:

    LIST PARTITION
.
Language=Portugese
    Displays a list of partitions in the partition table for the selected disk.

Syntax:  LIST PARTITION

    On dynamic disks, the partitions do not neccessarily correspond to the
    dynamic volumes on the disk. Partitions may not be created or deleted
    on dynamic disks.

    A disk must be selected for this operation to succeed.

Example:

    LIST PARTITION
.
Language=Romanian
    Afișează o listă de partiții în tabelul de partiționare pentru discul
    selectat.

Sintaxă:  LIST PARTITION

    Pe discurile dinamice, partițiile nu corespund în mod necesar, volumelor
    dinamice de pe disc. Partițiile nu pot fi create sau șterse pe discurile
    dinamice.

    Un disc trebuie să fie selectat pentru ca această operațiune să reușească.

De exemplu:

    LIST PARTITION
.
Language=Russian
    Displays a list of partitions in the partition table for the selected disk.

Syntax:  LIST PARTITION

    On dynamic disks, the partitions do not neccessarily correspond to the
    dynamic volumes on the disk. Partitions may not be created or deleted
    on dynamic disks.

    A disk must be selected for this operation to succeed.

Example:

    LIST PARTITION
.
Language=Albanian
    Displays a list of partitions in the partition table for the selected disk.

Syntax:  LIST PARTITION

    On dynamic disks, the partitions do not neccessarily correspond to the
    dynamic volumes on the disk. Partitions may not be created or deleted
    on dynamic disks.

    A disk must be selected for this operation to succeed.

Example:

    LIST PARTITION
.
Language=Turkish
    Displays a list of partitions in the partition table for the selected disk.

Syntax:  LIST PARTITION

    On dynamic disks, the partitions do not neccessarily correspond to the
    dynamic volumes on the disk. Partitions may not be created or deleted
    on dynamic disks.

    A disk must be selected for this operation to succeed.

Example:

    LIST PARTITION
.
Language=Chinese
    显示所选磁盘分区表中的分区列表。

语法：  LIST PARTITION

    在动态磁盘上，分区不一定对应于磁盘上的动态卷。在动态磁盘上
    无法创建或删除分区。

    必须先选择一个磁盘，此操作才能成功。

示例：

    LIST PARTITION
.
Language=Taiwanese
    顯示已選擇的磁碟之磁碟分割表格中的磁碟分割清單。

語法:  LIST PARTITION

    在動態磁碟上，磁碟分割不一定會對應到磁碟上的動態磁碟區。
    您無法在動態磁碟上建立或刪除磁碟分割。

    您必須先選擇一個磁碟，才能完成這個操作。

範例:

    LIST PARTITION
.


MessageId=10035
SymbolicName=MSG_COMMAND_LIST_VOLUME
Severity=Informational
Facility=System
Language=English
    Displays a list of basic and dynamic volumes which are installed on the local
    machine.

Syntax:  LIST VOLUME

Example:

    LIST VOLUME
.
Language=German
    Zeigt eine Liste der Basisvolumes und dynamischen Volumes an, die auf dem
    lokalen Computer installiert sind.

Syntax:  LIST VOLUME

Beispiel:

    LIST VOLUME
.
Language=Polish
    Wyświetla listę woluminów podstawowych i dynamicznych zainstalowanych
    w komputerze lokalnym.

Składnia:  LIST VOLUME

Przykład:

    LIST VOLUME
.
Language=Portugese
    Displays a list of basic and dynamic volumes which are installed on the local
    machine.

Syntax:  LIST VOLUME

Example:

    LIST VOLUME
.
Language=Romanian
    Afișează o listă a volumelor de bază sau dinamice ce sunt instalate în
    calculatorul local.
                
Sintaxă:  LIST VOLUME

De exemplu:

    LIST VOLUME
.
Language=Russian
    Displays a list of basic and dynamic volumes which are installed on the local
    machine.

Syntax:  LIST VOLUME

Example:

    LIST VOLUME
.
Language=Albanian
    Displays a list of basic and dynamic volumes which are installed on the local
    machine.

Syntax:  LIST VOLUME

Example:

    LIST VOLUME
.
Language=Turkish
    Displays a list of basic and dynamic volumes which are installed on the local
    machine.

Syntax:  LIST VOLUME

Example:

    LIST VOLUME
.
Language=Chinese
    显示本地计算机上安装的基本卷和动态卷列表。

语法：  LIST VOLUME

示例：

    LIST VOLUME
.
Language=Taiwanese
    顯示已安裝在本機上的基本磁碟區與動態磁碟區清單。

語法:  LIST VOLUME

範例:

    LIST VOLUME
.


MessageId=10036
SymbolicName=MSG_COMMAND_LIST_VDISK
Severity=Informational
Facility=System
Language=English
<Add LIST VDISK command help text here>
.
Language=German
<Add LIST VDISK command help text here>
.
Language=Polish
<Add LIST VDISK command help text here>
.
Language=Portugese
<Add LIST VDISK command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda LIST VDISK>
.
Language=Russian
<Add LIST VDISK command help text here>
.
Language=Albanian
<Add LIST VDISK command help text here>
.
Language=Turkish
<Add LIST VDISK command help text here>
.
Language=Chinese
<在此添加 LIST VDISK 命令帮助文本>
.
Language=Taiwanese
<在此新增 LIST VDISK 命令說明文字>
.


MessageId=10037
SymbolicName=MSG_COMMAND_MERGE
Severity=Informational
Facility=System
Language=English
<Add MERGE command help text here>
.
Language=German
<Add MERGE command help text here>
.
Language=Polish
<Add MERGE command help text here>
.
Language=Portugese
<Add MERGE command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda MERGE>
.
Language=Russian
<Add MERGE command help text here>
.
Language=Albanian
<Add MERGE command help text here>
.
Language=Turkish
<Add MERGE command help text here>
.
Language=Chinese
<在此添加 MERGE 命令帮助文本>
.
Language=Taiwanese
<在此新增 MERGE 命令說明文字>
.


MessageId=10038
SymbolicName=MSG_COMMAND_OFFLINE
Severity=Informational
Facility=System
Language=English
<Add OFFLINE command help text here>
.
Language=German
<Add OFFLINE command help text here>
.
Language=Polish
<Add OFFLINE command help text here>
.
Language=Portugese
<Add OFFLINE command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda OFFLINE>
.
Language=Russian
<Add OFFLINE command help text here>
.
Language=Albanian
<Add OFFLINE command help text here>
.
Language=Turkish
<Add OFFLINE command help text here>
.
Language=Chinese
<在此添加 OFFLINE 命令帮助文本>
.
Language=Taiwanese
<在此新增 OFFLINE 命令說明文字>
.


MessageId=10039
SymbolicName=MSG_COMMAND_ONLINE
Severity=Informational
Facility=System
Language=English
<Add ONLINE command help text here>
.
Language=German
<Add ONLINE command help text here>
.
Language=Polish
<Add ONLINE command help text here>
.
Language=Portugese
<Add ONLINE command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda ONLINE>
.
Language=Russian
<Add ONLINE command help text here>
.
Language=Albanian
<Add ONLINE command help text here>
.
Language=Turkish
<Add ONLINE command help text here>
.
Language=Chinese
<在此添加 ONLINE 命令帮助文本>
.
Language=Taiwanese
<在此新增 ONLINE 命令說明文字>
.


MessageId=10040
SymbolicName=MSG_COMMAND_RECOVER
Severity=Informational
Facility=System
Language=English
<Add RECOVER command help text here>
.
Language=German
<Add RECOVER command help text here>
.
Language=Polish
<Add RECOVER command help text here>
.
Language=Portugese
<Add RECOVER command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda RECOVER>
.
Language=Russian
<Add RECOVER command help text here>
.
Language=Albanian
<Add RECOVER command help text here>
.
Language=Turkish
<Add RECOVER command help text here>
.
Language=Chinese
<在此添加 RECOVER 命令帮助文本>
.
Language=Taiwanese
<在此新增 RECOVER 命令說明文字>
.


MessageId=10041
SymbolicName=MSG_COMMAND_REM
Severity=Informational
Facility=System
Language=English
    Provides a way to add comments to a script.

Syntax:  REM

Example:

    In this example script, REM is used to provide a comment about what the
    script does.

    REM These commands set up 3 drives.
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=German
    Bietet eine Möglichkeit, einem Skript Kommentare hinzuzufügen.

Syntax:  REM

Beispiel:

    In diesem Beispielskript wird mit REM ein Kommentar eingeleitet, mit
    dem die Funktion des Skripts erläutert wird.

    REM Mit diesen Befehlen werden drei Laufwerke eingerichtet.
    CREATE PARITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=Polish
    Umożliwia dodawanie komentarzy do skryptu.

Składnia:  REM

Przykład:

    W tym przykładowym skrypcie polecenie REM zostało użyte w celu dodania
    komentarza opisującego działanie skryptu.

    REM Te polecenia konfigurują trzy dyski.
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=Portugese
    Provides a way to add comments to a script.

Syntax:  REM

Example:

    In this example script, REM is used to provide a comment about what the
    script does.

    REM These commands set up 3 drives.
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=Romanian
    Furnizează un mod de a adăuga comentarii la un script.

Sintaxă:  REM

De exemplu:

    În acest script exemplificat, comanda REM este folosită ca să furnizeze
    un comentariu despre ce face scriptul.

    REM Aceste comenzi configurează 3 discuri.
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=Russian
    Provides a way to add comments to a script.

Syntax:  REM

Example:

    In this example script, REM is used to provide a comment about what the
    script does.

    REM These commands set up 3 drives.
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=Albanian
    Provides a way to add comments to a script.

Syntax:  REM

Example:

    In this example script, REM is used to provide a comment about what the
    script does.

    REM These commands set up 3 drives.
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=Turkish
    Provides a way to add comments to a script.

Syntax:  REM

Example:

    In this example script, REM is used to provide a comment about what the
    script does.

    REM These commands set up 3 drives.
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=Chinese
    提供向脚本添加注释的方法。

语法：  REM

示例：

    在此示例脚本中，REM 用于提供有关该脚本作用的注释。

    REM 这些命令设置 3 个驱动器。
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.
Language=Taiwanese
    提供將命令加入指令碼的方法。

語法:  REM

範例:

    在這個範例指令碼中，REM 是用來提供關於該指令碼之功能的註解。

    REM 這些命令可建立 3 部磁碟機。
    CREATE PARTITION PRIMARY SIZE=2048
    ASSIGN d:
    CREATE PARTITION EXTEND
    CREATE PARTITION LOGICAL SIZE=2048
    ASSIGN e:
    CREATE PARTITION LOGICAL
    ASSIGN f:
.


MessageId=10042
SymbolicName=MSG_COMMAND_REMOVE
Severity=Informational
Facility=System
Language=English
    Removes a drive letter or mounted folder pathname from the volume
    with focus.

Syntax:  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  The drive letter to be removed.

    MOUNT=<PATH>
                The mounted folder path to be removed.

    ALL         Removes all current drive letters and mounted folder paths.

    DISMOUNT    This parameter may be used if 1) all drive letters and
                mounted folder paths have been removed from the volume, or
                2) the ALL parameter is specified.  This parameter
                specifies that the file system is to be dismounted and
                the volume taken offline. If other processes are using
                the volume, DiskPart closes any open handles before
                dismounting the file system and taking the volume offline.
                You can bring the volume online by assigning it a driver
                letter, by creating a mounted folder path to the volume, or
                by using the ONLINE command. DISMOUNT will fail if used
                on a volume that has any remaining drive letters or mounted
                folder paths. For scripting, using REMOVE ALL DISMOUNT is
                recommended.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder path is specified, DiskPart removes
    the first drive letter or mounted folder path it encounters. If the ALL
    parameter is used, all current drive letters and mounted folder paths
    are removed. If the DISMOUNT parameter is used, DiskPart closes all open
    handles to the volume and then dismounts the volume and takes it offline.

    The REMOVE command can be used to change the drive letter associated with a
    removable drive. You cannot remove the drive letters on boot or
    paging volumes.

    A volume must be selected for this operation to succeed.

Example:

    REMOVE LETTER=K
    REMOVE MOUNT=G:\\MountH
    REMOVE ALL DISMOUNT
.
Language=German
    Entfernt einen Laufwerkbuchstaben oder Pfadnamen für eingebundene Ordner
    vom Volume, das den Fokus hat.

Syntax:  REMOVE [LETTER=<D> | MOUNT=<PFAD> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  Der Laufwerkbuchstabe, der entfernt werden soll.

    MOUNT=<PFAD>
                Der Pfad des eingebundenen Ordners, der entfernt werden
                soll.

    ALL         Entfernt alle aktuellen Laufwerksbuchstaben und Pfade der
                eingebundenen Ordner.

    DISMOUNT    Der Parameter kann verwendet werden, falls 1) alle
                Laufwerkbuchstaben und Pfade der eingebundenen Ordner vom
                Volume entfernt wurden oder 2) falls der Parameter ALL
                angegeben wird. Durch diesen Parameter wird angegeben, dass die
                Bereitstellung des Dateisystems aufgehoben und das Volume
                in den Offlinezustand versetzt werden soll. Wird das
                Volume in anderen Prozessen verwendet, werden von DiskPart alle
                geöffneten Handles geschlossen, bevor die Bereitstellung des
                Dateisystems aufgehoben und das Volume in den Offlinezustand
                versetzt wird.
                Sie können das Volume in den Onlinezustand versetzen, indem Sie
                ihm einen Laufwerkbuchstaben zuweisen. Erstellen Sie dazu einen
                Pfad für einen eingebundenen Ordner zum Volume, oder
                verwenden Sie den Befehl ONLINE.
                Der Befehl DISMOUNT schlägt fehl, falls er auf einem Volume
                ausgeführt wird, das verbleibende Laufwerkbuchstaben oder Pfade
                für eingebundene Ordner beinhaltet. Für Skripting wird der
                Befehl REMOVE ALL DISMOUNT empfohlen.

    NOERR       Nur für Skripting. Bei einem Fehler setzt DiskPart die
                Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten. Ohne den Parameter NOERR wird DiskPart bei
                einem Fehler mit entsprechendem Fehlercode beendet.

    Wurde kein Laufwerkbuchstabe oder Pfad für einen eingebundenen Ordner
    angegeben, wird von DiskPart der erste erkannte Laufwerkbuchstabe oder Pfad
    für eingebundene Ordner entfernt. Bei Verwendung des Parameters ALL
    werden alle aktuellen Laufwerkbuchstaben und Pfade für eingebundene Ordner
    entfernt. Bei Verwendung des Parameters DISMOUNT werden von DiskPart alle
    geöffneten Handles für das Volume geschlossen, bevor die Bereitstellung des
    Volumes aufgehoben und dieses in den Offlinezustand versetzt wird.

    Der Befehl REMOVE kann zum Ändern des Laufwerkbuchstabens verwendet werden,
    der einem Wechseldatenträger zugeordnet ist. Sie können die
    Laufwerkbuchstaben auf Start- oder Auslagerungsvolumes nicht entfernen.

    Damit dieser Vorgang erfolgreich verläuft, muss ein Volume ausgewählt werden.

Beispiel:

    REMOVE LETTER=K
    REMOVE MOUNT=G:\\MountH
    REMOVE ALL DISMOUNT
.
Language=Polish
    Removes a drive letter or mounted folder pathname from the volume
    with focus.

Syntax:  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  The drive letter to be removed.

    MOUNT=<PATH>
                The mounted folder path to be removed.

    ALL         Removes all current drive letters and mounted folder paths.

    DISMOUNT    This parameter may be used if 1) all drive letters and
                mounted folder paths have been removed from the volume, or
                2) the ALL parameter is specified.  This parameter
                specifies that the file system is to be dismounted and
                the volume taken offline. If other processes are using
                the volume, DiskPart closes any open handles before
                dismounting the file system and taking the volume offline.
                You can bring the volume online by assigning it a driver
                letter, by creating a mounted folder path to the volume, or
                by using the ONLINE command. DISMOUNT will fail if used
                on a volume that has any remaining drive letters or mounted
                folder paths. For scripting, using REMOVE ALL DISMOUNT is
                recommended.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder path is specified, DiskPart removes
    the first drive letter or mounted folder path it encounters. If the ALL
    parameter is used, all current drive letters and mounted folder paths
    are removed. If the DISMOUNT parameter is used, DiskPart closes all open
    handles to the volume and then dismounts the volume and takes it offline.

    The REMOVE command can be used to change the drive letter associated with a
    removable drive. You cannot remove the drive letters on boot or
    paging volumes.

    A volume must be selected for this operation to succeed.

Example:

    REMOVE LETTER=K
    REMOVE MOUNT=G:\\MountH
    REMOVE ALL DISMOUNT
.
Language=Portugese
    Removes a drive letter or mounted folder pathname from the volume
    with focus.

Syntax:  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  The drive letter to be removed.

    MOUNT=<PATH>
                The mounted folder path to be removed.

    ALL         Removes all current drive letters and mounted folder paths.

    DISMOUNT    This parameter may be used if 1) all drive letters and
                mounted folder paths have been removed from the volume, or
                2) the ALL parameter is specified.  This parameter
                specifies that the file system is to be dismounted and
                the volume taken offline. If other processes are using
                the volume, DiskPart closes any open handles before
                dismounting the file system and taking the volume offline.
                You can bring the volume online by assigning it a driver
                letter, by creating a mounted folder path to the volume, or
                by using the ONLINE command. DISMOUNT will fail if used
                on a volume that has any remaining drive letters or mounted
                folder paths. For scripting, using REMOVE ALL DISMOUNT is
                recommended.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder path is specified, DiskPart removes
    the first drive letter or mounted folder path it encounters. If the ALL
    parameter is used, all current drive letters and mounted folder paths
    are removed. If the DISMOUNT parameter is used, DiskPart closes all open
    handles to the volume and then dismounts the volume and takes it offline.

    The REMOVE command can be used to change the drive letter associated with a
    removable drive. You cannot remove the drive letters on boot or
    paging volumes.

    A volume must be selected for this operation to succeed.

Example:

    REMOVE LETTER=K
    REMOVE MOUNT=G:\\MountH
    REMOVE ALL DISMOUNT
.
Language=Romanian
    Removes a drive letter or mounted folder pathname from the volume
    with focus.

Syntax:  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  The drive letter to be removed.

    MOUNT=<PATH>
                The mounted folder path to be removed.

    ALL         Removes all current drive letters and mounted folder paths.

    DISMOUNT    This parameter may be used if 1) all drive letters and
                mounted folder paths have been removed from the volume, or
                2) the ALL parameter is specified.  This parameter
                specifies that the file system is to be dismounted and
                the volume taken offline. If other processes are using
                the volume, DiskPart closes any open handles before
                dismounting the file system and taking the volume offline.
                You can bring the volume online by assigning it a driver
                letter, by creating a mounted folder path to the volume, or
                by using the ONLINE command. DISMOUNT will fail if used
                on a volume that has any remaining drive letters or mounted
                folder paths. For scripting, using REMOVE ALL DISMOUNT is
                recommended.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder path is specified, DiskPart removes
    the first drive letter or mounted folder path it encounters. If the ALL
    parameter is used, all current drive letters and mounted folder paths
    are removed. If the DISMOUNT parameter is used, DiskPart closes all open
    handles to the volume and then dismounts the volume and takes it offline.

    The REMOVE command can be used to change the drive letter associated with a
    removable drive. You cannot remove the drive letters on boot or
    paging volumes.

    A volume must be selected for this operation to succeed.

Example:

    REMOVE LETTER=K
    REMOVE MOUNT=G:\\MountH
    REMOVE ALL DISMOUNT
.
Language=Russian
    Removes a drive letter or mounted folder pathname from the volume
    with focus.

Syntax:  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  The drive letter to be removed.

    MOUNT=<PATH>
                The mounted folder path to be removed.

    ALL         Removes all current drive letters and mounted folder paths.

    DISMOUNT    This parameter may be used if 1) all drive letters and
                mounted folder paths have been removed from the volume, or
                2) the ALL parameter is specified.  This parameter
                specifies that the file system is to be dismounted and
                the volume taken offline. If other processes are using
                the volume, DiskPart closes any open handles before
                dismounting the file system and taking the volume offline.
                You can bring the volume online by assigning it a driver
                letter, by creating a mounted folder path to the volume, or
                by using the ONLINE command. DISMOUNT will fail if used
                on a volume that has any remaining drive letters or mounted
                folder paths. For scripting, using REMOVE ALL DISMOUNT is
                recommended.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder path is specified, DiskPart removes
    the first drive letter or mounted folder path it encounters. If the ALL
    parameter is used, all current drive letters and mounted folder paths
    are removed. If the DISMOUNT parameter is used, DiskPart closes all open
    handles to the volume and then dismounts the volume and takes it offline.

    The REMOVE command can be used to change the drive letter associated with a
    removable drive. You cannot remove the drive letters on boot or
    paging volumes.

    A volume must be selected for this operation to succeed.

Example:

    REMOVE LETTER=K
    REMOVE MOUNT=G:\\MountH
    REMOVE ALL DISMOUNT
.
Language=Albanian
    Removes a drive letter or mounted folder pathname from the volume
    with focus.

Syntax:  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  The drive letter to be removed.

    MOUNT=<PATH>
                The mounted folder path to be removed.

    ALL         Removes all current drive letters and mounted folder paths.

    DISMOUNT    This parameter may be used if 1) all drive letters and
                mounted folder paths have been removed from the volume, or
                2) the ALL parameter is specified.  This parameter
                specifies that the file system is to be dismounted and
                the volume taken offline. If other processes are using
                the volume, DiskPart closes any open handles before
                dismounting the file system and taking the volume offline.
                You can bring the volume online by assigning it a driver
                letter, by creating a mounted folder path to the volume, or
                by using the ONLINE command. DISMOUNT will fail if used
                on a volume that has any remaining drive letters or mounted
                folder paths. For scripting, using REMOVE ALL DISMOUNT is
                recommended.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder path is specified, DiskPart removes
    the first drive letter or mounted folder path it encounters. If the ALL
    parameter is used, all current drive letters and mounted folder paths
    are removed. If the DISMOUNT parameter is used, DiskPart closes all open
    handles to the volume and then dismounts the volume and takes it offline.

    The REMOVE command can be used to change the drive letter associated with a
    removable drive. You cannot remove the drive letters on boot or
    paging volumes.

    A volume must be selected for this operation to succeed.

Example:

    REMOVE LETTER=K
    REMOVE MOUNT=G:\\MountH
    REMOVE ALL DISMOUNT
.
Language=Turkish
    Removes a drive letter or mounted folder pathname from the volume
    with focus.

Syntax:  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  The drive letter to be removed.

    MOUNT=<PATH>
                The mounted folder path to be removed.

    ALL         Removes all current drive letters and mounted folder paths.

    DISMOUNT    This parameter may be used if 1) all drive letters and
                mounted folder paths have been removed from the volume, or
                2) the ALL parameter is specified.  This parameter
                specifies that the file system is to be dismounted and
                the volume taken offline. If other processes are using
                the volume, DiskPart closes any open handles before
                dismounting the file system and taking the volume offline.
                You can bring the volume online by assigning it a driver
                letter, by creating a mounted folder path to the volume, or
                by using the ONLINE command. DISMOUNT will fail if used
                on a volume that has any remaining drive letters or mounted
                folder paths. For scripting, using REMOVE ALL DISMOUNT is
                recommended.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    If no drive letter or mounted folder path is specified, DiskPart removes
    the first drive letter or mounted folder path it encounters. If the ALL
    parameter is used, all current drive letters and mounted folder paths
    are removed. If the DISMOUNT parameter is used, DiskPart closes all open
    handles to the volume and then dismounts the volume and takes it offline.

    The REMOVE command can be used to change the drive letter associated with a
    removable drive. You cannot remove the drive letters on boot or
    paging volumes.

    A volume must be selected for this operation to succeed.

Example:

    REMOVE LETTER=K
    REMOVE MOUNT=G:\\MountH
    REMOVE ALL DISMOUNT
.
Language=Chinese
    从具有焦点的卷中删除驱动器号或装入的文件夹路径名。

语法：  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  要删除的驱动器号。

    MOUNT=<PATH>
                要删除的装入的文件夹路径。

    ALL         删除所有当前的驱动器号和装入的文件夹路径。

    DISMOUNT    如果满足以下条件，则可以使用此参数：1) 已从卷中删除所有
                驱动器号和装入的文件夹路径，或者 2) 指定了 ALL 参数。
                此参数指定要卸载文件系统并使卷脱机。如果有其他进程正在
                使用该卷，DiskPart 将在卸载文件系统并使卷脱机之前关闭所有
                打开的句柄。可以通过为卷分配驱动器号、创建指向该卷的装入的
                文件夹路径，或使用 ONLINE 命令来使卷联机。如果对仍有任何
                驱动器号或装入的文件夹路径的卷使用 DISMOUNT，将会失败。
                对于脚本编写，建议使用 REMOVE ALL DISMOUNT。

    NOERR       仅用于脚本编写。遇到错误时，DiskPart 将继续处理命令，
                就像未发生错误一样。如果不使用 NOERR 参数，发生错误时
                将导致 DiskPart 退出并返回错误代码。

    如果未指定驱动器号或装入的文件夹路径，DiskPart 将删除遇到的第一个
    驱动器号或装入的文件夹路径。如果使用 ALL 参数，则会删除所有当前的
    驱动器号和装入的文件夹路径。如果使用 DISMOUNT 参数，DiskPart 将关闭
    该卷的所有打开句柄，然后卸载该卷并使其脱机。

    REMOVE 命令可用于更改与可移动驱动器关联的驱动器号。无法删除
    启动卷或页面文件卷上的驱动器号。

    必须选择一个卷，此操作才能成功。

示例：

    REMOVE LETTER=K
    REMOVE MOUNT=G:\MountH
    REMOVE ALL DISMOUNT
.
Language=Taiwanese
    從具有焦點的磁碟區中移除磁碟機代號或掛接的資料夾路徑名稱。

語法：  REMOVE [LETTER=<D> | MOUNT=<PATH> | ALL] [DISMOUNT] [NOERR]

    LETTER=<D>  要移除的磁碟機代號。

    MOUNT=<PATH>
                要移除的掛接資料夾路徑。

    ALL         移除所有目前的磁碟機代號與掛接資料夾路徑。

    DISMOUNT    如果符合下列條件，即可使用此參數：1) 已從磁碟區移除所有
                磁碟機代號與掛接資料夾路徑，或 2) 已指定 ALL 參數。
                此參數會指定要卸除檔案系統並使磁碟區離線。如果有其他
                處理程序正在使用該磁碟區，DiskPart 會在卸除檔案系統並
                使磁碟區離線前，關閉所有開啟的控制代碼。您可以透過指派
                磁碟機代號、建立指向該磁碟區的掛接資料夾路徑，或使用
                ONLINE 命令，來使該磁碟區連線。如果磁碟區上仍有任何
                磁碟機代號或掛接資料夾路徑，使用 DISMOUNT 將會失敗。
                若要編寫指令碼，建議使用 REMOVE ALL DISMOUNT。

    NOERR       僅供指令碼使用。遇到錯誤時，DiskPart 會繼續處理命令，
                如同未發生錯誤一般。若不使用 NOERR 參數，發生錯誤時
                會導致 DiskPart 結束並傳回錯誤碼。

    如果未指定磁碟機代號或掛接資料夾路徑，DiskPart 會移除遇到的第一個
    磁碟機代號或掛接資料夾路徑。如果使用 ALL 參數，會移除所有目前的
    磁碟機代號與掛接資料夾路徑。如果使用 DISMOUNT 參數，DiskPart 會關閉
    該磁碟區的所有開啟控制代碼，然後卸除該磁碟區並使其離線。

    REMOVE 命令可用來變更與卸除式磁碟機相關聯的磁碟機代號。您無法移除
    開機或分頁磁碟區上的磁碟機代號。

    必須選取磁碟區，此操作才能成功。

範例：

    REMOVE LETTER=K
    REMOVE MOUNT=G:\MountH
    REMOVE ALL DISMOUNT
.


MessageId=10043
SymbolicName=MSG_COMMAND_REPAIR
Severity=Informational
Facility=System
Language=English
<Add REPAIR command help text here>
.
Language=German
<Add REPAIR command help text here>
.
Language=Polish
<Add REPAIR command help text here>
.
Language=Portugese
<Add REPAIR command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda REPAIR>
.
Language=Russian
<Add REPAIR command help text here>
.
Language=Albanian
<Add REPAIR command help text here>
.
Language=Turkish
<Add REPAIR command help text here>
.
Language=Chinese
<在此添加 REPAIR 命令帮助文本>
.
Language=Taiwanese
<在此新增 REPAIR 命令說明文字>
.


MessageId=10044
SymbolicName=MSG_COMMAND_RESCAN
Severity=Informational
Facility=System
Language=English
    Locates new disks that may have been added to the computer.

Syntax:  RESCAN

Example:

    RESCAN
.
Language=German
    Sucht nach neuen Datenträgern, die dem Computer möglicherweise
    hinzugefügt wurden.

Syntax:  RESCAN

Beispiel:

    RESCAN
.
Language=Polish
    Lokalizuje nowe dyski, które można dodać do komputera.

Składnia:  RESCAN

Przykład:

    RESCAN
.
Language=Portugese
    Locates new disks that may have been added to the computer.

Syntax:  RESCAN

Example:

    RESCAN
.
Language=Romanian
    Localizează noile discuri ce pot fi adăugate la calculator.

Sintaxă:  RESCAN

De exemplu:

    RESCAN
.
Language=Russian
    Locates new disks that may have been added to the computer.

Syntax:  RESCAN

Example:

    RESCAN
.
Language=Albanian
    Locates new disks that may have been added to the computer.

Syntax:  RESCAN

Example:

    RESCAN
.
Language=Turkish
    Locates new disks that may have been added to the computer.

Syntax:  RESCAN

Example:

    RESCAN
.
Language=Chinese
    查找可能已添加到计算机的新磁盘。

语法：  RESCAN

示例：

    RESCAN
.
Language=Taiwanese
    找出可能已加入電腦的新磁碟。

語法:  RESCAN

範例:

    RESCAN
.


MessageId=10045
SymbolicName=MSG_COMMAND_RETAIN
Severity=Informational
Facility=System
Language=English
<Add RETAIN command help text here>
.
Language=German
<Add RETAIN command help text here>
.
Language=Polish
<Add RETAIN command help text here>
.
Language=Portugese
<Add RETAIN command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda RETAIN>
.
Language=Russian
<Add RETAIN command help text here>
.
Language=Albanian
<Add RETAIN command help text here>
.
Language=Turkish
<Add RETAIN command help text here>
.
Language=Chinese
<在此添加 RETAIN 命令帮助文本>
.
Language=Taiwanese
<在此新增 RETAIN 命令說明文字>
.


MessageId=10046
SymbolicName=MSG_COMMAND_SAN
Severity=Informational
Facility=System
Language=English
<Add SAN command help text here>
.
Language=German
<Add SAN command help text here>
.
Language=Polish
<Add SAN command help text here>
.
Language=Portugese
<Add SAN command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda SAN>
.
Language=Russian
<Add SAN command help text here>
.
Language=Albanian
<Add SAN command help text here>
.
Language=Turkish
<Add SAN command help text here>
.
Language=Chinese
<在此添加 SAN 命令帮助文本>
.
Language=Taiwanese
<在此新增 SAN 命令說明文字>
.


MessageId=10047
SymbolicName=MSG_COMMAND_SELECT_DISK
Severity=Informational
Facility=System
Language=English
    Selects the specified disk and shifts the focus to it.

Syntax:  SELECT DISK=<N>
         SELECT DISK=SYSTEM
         SELECT DISK=NEXT
         SELECT DISK=<Path>

    DISK=<N>
                The DiskPart disk index number of the disk to receive
                focus.

    DISK=<Path>
                The location path of the disk to receive focus.

    DISK=SYSTEM
                On BIOS machines, BIOS disk 0 will receive focus.
                On EFI machines, the disk containing the ESP partition
                used for the current boot will receive focus. On EFI
                machines, if there is no ESP, or there is more than
                one ESP present, or the machine is booted from Windows PE,
                the command will fail.

    DISK=NEXT
                Once a disk is selected, this command is used to iterate
                over all disks in the disk list. The next disk in the list
                will receive focus. If the next disk is the start of the
                enumeration, the command will fail and no disk will have
                focus.

    If no options are specified, the select command lists the disk that
    currently has the focus. You can view the DiskPart index numbers
    for all disks on the computer by using the LIST DISK command.

Example:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=German
    Dient zum Auswählen des angegebenen Datenträgers sowie zum
    Festlegen des Fokus auf den Datenträger.

Syntax:  SELECT DISK=<N>
         SELECT DISK=SYSTEM
         SELECT DISK=NEXT
         SELECT DISK=<Path>

    DISK=<N>
                Die DiskPart-Datenträgerindexnummer des Datenträgers, auf
                den der Fokus festgelegt werden soll.

    DISK=<Pfad>
                Der Speicherortpfad des Datenträgers, auf den der Fokus
                festgelegt werden soll.

    DISK=SYSTEM
                Bei BIOS-Computern erhält der BIOS-Datenträger "0" den
                Fokus. Bei EFI-Computern erhält der Datenträger mit der
                ESP-Partition, der für den aktuellen Startvorgang verwendet
                wird, den Fokus. Bei EFI-Computern ohne ESP oder mit
                mehreren ESPs (oder beim Start des Computers unter Ver-
                wendung von Windows PE) tritt bei Verwendung des Befehls
                ein Fehler auf.

    DISK=NEXT
                Nach Auswahl eines Datenträgers erfolgt mithilfe dieses
                Befehls eine Iteration durch alle Datenträger in der Daten-
                trägerliste. Der nächste Datenträger in der Liste erhält den
                Fokus. Handelt es sich beim nächsten Datenträger um den
                Beginn der Aufzählung, tritt bei dem Befehl ein Fehler auf, und
                keiner der Datenträger erhält den Fokus.

    Ohne Angabe von Optionen wird mithilfe des Befehls "Select" der
    Datenträger angegeben, der derzeit den Fokus besitzt. Verwenden
    Sie zum Anzeigen der DiskPart-Indexnummern für alle Datenträger
    des Computers den Befehl "LIST DISK".

Beispiele:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=Polish
    Wybiera określony dysk i przenosi na niego fokus.

Składnia:  SELECT DISK=<N>
           SELECT DISK=SYSTEM
           SELECT DISK=NEXT
           SELECT DISK=<Ścieżka>

    DISK=<N>
                Numer indeksu dysku w programie DiskPart odpowiadający
                dyskowi, na którym ma zostać ustawiony fokus.

    DISK=<Ścieżka>
                Ścieżka lokalizacji dysku, na którym ma zostać
                ustawiony fokus.

    DISK=SYSTEM
                Na komputerach z systemem BIOS fokus zostanie ustawiony na
                dysku 0 systemu BIOS. Na komputerach z interfejsem EFI
                fokus zostanie ustawiony na dysku zawierającym partycję ESP
                użytą do wykonania bieżącego rozruchu. Wykonanie polecenia
                nie powiedzie się na komputerach z interfejsem EFI,
                na których nie ma partycji ESP lub jest kilka partycji ESP,
                oraz gdy rozruch komputera nastąpił w środowisku Windows PE.

    DISK=NEXT
                Po wybraniu dysku to polecenie jest używane do przejścia
                przez wszystkie dyski znajdujące się na liście dysków.
                Fokus zostanie ustawiony na następnym dysku na liście.
                Jeśli następny dysk jest na początku wyliczania, wykonanie
                polecenia nie powiedzie się i fokus nie zostanie ustawiony
                na żadnym dysku.

    Jeśli żadne opcje nie są określone, polecenie SELECT wyświetla dysk,
    na którym obecnie jest ustawiony fokus. Numery indeksu w programie
    DiskPart odpowiadające wszystkim dyskom w komputerze można wyświetlić
    za pomocą polecenia LIST DISK.

Przykłady:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=Portugese
    Selects the specified disk and shifts the focus to it.

Syntax:  SELECT DISK=<N>
         SELECT DISK=SYSTEM
         SELECT DISK=NEXT
         SELECT DISK=<Path>

    DISK=<N>
                The DiskPart disk index number of the disk to receive
                focus.

    DISK=<Path>
                The location path of the disk to receive focus.

    DISK=SYSTEM
                On BIOS machines, BIOS disk 0 will receive focus.
                On EFI machines, the disk containing the ESP partition
                used for the current boot will receive focus. On EFI
                machines, if there is no ESP, or there is more than
                one ESP present, or the machine is booted from Windows PE,
                the command will fail.

    DISK=NEXT
                Once a disk is selected, this command is used to iterate
                over all disks in the disk list. The next disk in the list
                will receive focus. If the next disk is the start of the
                enumeration, the command will fail and no disk will have
                focus.

    If no options are specified, the select command lists the disk that
    currently has the focus. You can view the DiskPart index numbers
    for all disks on the computer by using the LIST DISK command.

Example:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=Romanian
    Selectează discul specificat și mută marcajul pe el.

Sintaxă: SELECT DISK=<N>
         SELECT DISK=SYSTEM
         SELECT DISK=NEXT
         SELECT DISK=<Cale>

    DISK=<N>
                Numărul indexului discului pentru programul DiskPart care
                urmează să primească marcajul.

    DISK=<Cale>
                Calea locației discului care urmează să primească marcajul.

    DISK=SYSTEM
                La calculatoarele cu BIOS, discul 0 din BIOS va fi marcat.
                La calculatoarele EFI, discul care conține partiția ESP
                folosită pentru inițializarea curentă va primi marcaj.
                La calculatoarele EFI, dacă nu este ESP sau este prezent
                mai mult decât un ESP sau calculatorul este inițializat din
                Windows PE, comanda va eșua.

    DISK=NEXT
                Odată ce discul e selectat, această comandă este folosită
                pentru a fi aplicată fiecărui disc din lista de discuri.
                Următorul disc din listă va primi marcaj. Dacă următorul
                disc este începutul enumerării, comanda va eșua și niciun disc
                nu va trebui să fie marcat.

    Dacă nicio opțiune nu este specificată, comanda SELECT va lista discul
    care este marcat în prezent. Puteți vizualiza numerele de index pentru
    toate discurile din calculator folosind comanda LIST DISK.

De exemplu:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=Russian
    Selects the specified disk and shifts the focus to it.

Syntax:  SELECT DISK=<N>
         SELECT DISK=SYSTEM
         SELECT DISK=NEXT
         SELECT DISK=<Path>

    DISK=<N>
                The DiskPart disk index number of the disk to receive
                focus.

    DISK=<Path>
                The location path of the disk to receive focus.

    DISK=SYSTEM
                On BIOS machines, BIOS disk 0 will receive focus.
                On EFI machines, the disk containing the ESP partition
                used for the current boot will receive focus. On EFI
                machines, if there is no ESP, or there is more than
                one ESP present, or the machine is booted from Windows PE,
                the command will fail.

    DISK=NEXT
                Once a disk is selected, this command is used to iterate
                over all disks in the disk list. The next disk in the list
                will receive focus. If the next disk is the start of the
                enumeration, the command will fail and no disk will have
                focus.

    If no options are specified, the select command lists the disk that
    currently has the focus. You can view the DiskPart index numbers
    for all disks on the computer by using the LIST DISK command.

Example:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=Albanian
    Selects the specified disk and shifts the focus to it.

Syntax:  SELECT DISK=<N>
         SELECT DISK=SYSTEM
         SELECT DISK=NEXT
         SELECT DISK=<Path>

    DISK=<N>
                The DiskPart disk index number of the disk to receive
                focus.

    DISK=<Path>
                The location path of the disk to receive focus.

    DISK=SYSTEM
                On BIOS machines, BIOS disk 0 will receive focus.
                On EFI machines, the disk containing the ESP partition
                used for the current boot will receive focus. On EFI
                machines, if there is no ESP, or there is more than
                one ESP present, or the machine is booted from Windows PE,
                the command will fail.

    DISK=NEXT
                Once a disk is selected, this command is used to iterate
                over all disks in the disk list. The next disk in the list
                will receive focus. If the next disk is the start of the
                enumeration, the command will fail and no disk will have
                focus.

    If no options are specified, the select command lists the disk that
    currently has the focus. You can view the DiskPart index numbers
    for all disks on the computer by using the LIST DISK command.

Example:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=Turkish
    Selects the specified disk and shifts the focus to it.

Syntax:  SELECT DISK=<N>
         SELECT DISK=SYSTEM
         SELECT DISK=NEXT
         SELECT DISK=<Path>

    DISK=<N>
                The DiskPart disk index number of the disk to receive
                focus.

    DISK=<Path>
                The location path of the disk to receive focus.

    DISK=SYSTEM
                On BIOS machines, BIOS disk 0 will receive focus.
                On EFI machines, the disk containing the ESP partition
                used for the current boot will receive focus. On EFI
                machines, if there is no ESP, or there is more than
                one ESP present, or the machine is booted from Windows PE,
                the command will fail.

    DISK=NEXT
                Once a disk is selected, this command is used to iterate
                over all disks in the disk list. The next disk in the list
                will receive focus. If the next disk is the start of the
                enumeration, the command will fail and no disk will have
                focus.

    If no options are specified, the select command lists the disk that
    currently has the focus. You can view the DiskPart index numbers
    for all disks on the computer by using the LIST DISK command.

Example:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=Chinese
    选择指定的磁盘并将焦点转移到该磁盘。

语法：   SELECT DISK=<N>
         SELECT DISK=SYSTEM
         SELECT DISK=NEXT
         SELECT DISK=<Path>

    DISK=<N>
                要接收焦点的磁盘的 DiskPart 磁盘索引号。

    DISK=<Path>
                要接收焦点的磁盘的位置路径。

    DISK=SYSTEM
                在 BIOS 计算机上，BIOS 磁盘 0 将接收焦点。
                在 EFI 计算机上，包含用于当前启动的 ESP 分区的磁盘
                将接收焦点。在 EFI 计算机上，如果没有 ESP 分区，
                或者存在多个 ESP 分区，或者计算机是从 Windows PE 启动的，
                该命令将失败。

    DISK=NEXT
                选择磁盘后，此命令用于遍历磁盘列表中的所有磁盘。
                列表中的下一个磁盘将接收焦点。如果下一个磁盘是
                枚举的起始磁盘，该命令将失败且没有任何磁盘具有焦点。

    如果未指定任何选项，select 命令会列出当前具有焦点的磁盘。
    您可以使用 LIST DISK 命令查看计算机上所有磁盘的 DiskPart 索引号。

示例：

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.
Language=Taiwanese
    選擇指定的磁碟，並將焦點轉移到該磁碟。

語法:   SELECT DISK=<N>
        SELECT DISK=SYSTEM
        SELECT DISK=NEXT
        SELECT DISK=<Path>

    DISK=<N>
                要接收焦點之磁碟的磁碟號碼。

    DISK=<Path>
                要接收焦點之磁碟的位置的路徑。

    DISK=SYSTEM
                在使用 BIOS 的電腦中，BIOS 磁碟 0 會接收焦點。
                在使用 EFI 的電腦中，包含用於目前啟動程序的 ESP 分區的
                磁碟會接收焦點。如果在使用 EFI 的電腦中沒有 ESP 分區、
                有多於一個 ESP 分區，或者電腦是從 Windows PE 啟動，
                命令將會失敗。

    DISK=NEXT
                在選擇磁碟後，這個命令是用以逐一查看磁碟清單中的
                所有磁碟。清單中的下一個磁碟將會接收焦點。
                如果下一個磁碟是列舉的開頭，命令將會失敗，且沒有任何
                磁碟會有焦點。

    如果未指定任何選項，Select 命令會列出目前聚焦中的磁碟。
    您可以使用 LIST DISK 命令，檢視電腦上所有磁碟的 DiskPart 索引號碼。

範例:

    SELECT DISK=1
    SELECT DISK=SYSTEM
    SELECT DISK=NEXT
    SELECT DISK=PCIROOT(0)#PCI(0100)#ATA(C00T00L01)
.


MessageId=10048
SymbolicName=MSG_COMMAND_SELECT_PARTITION
Severity=Informational
Facility=System
Language=English
    Selects the specified partition and shifts the focus to it.

Syntax:  SELECT PARTITION=<N>

    PARTITION=<N>

                The number of the partition to receive the focus.

    If no partition is specified, the select command lists the current
    partition with focus. You can specify the partition by its number. You can
    view the numbers of all partitions on the current disk by using the list
    partition command.

    You must first select a disk using the DiskPart select disk command before
    you can select a partition.

Example:

    SELECT PARTITION=1
.
Language=German
    Wählt die angegebene Partition aus und setzt den Fokus auf diese
    Partition.

Syntax:  SELECT PARTITION=<N>

    PARTITION=<N>

            Die Nummer der Partition, die den Fokus erhalten soll.

    Wenn keine Partition angegeben ist, listet der Befehl SELECT die
    aktuelle Partition auf, die den Fokus hat. Sie können die Partition
    mit ihrer Nummer angeben. Mit dem Befehl LIST PARTITION können die
    Nummern aller auf dem aktuellen Datenträger enthaltenen Partitionen
    angezeigt werden.

    Bevor Sie eine Partition auswählen können, müssen Sie zunächst mit dem
    DiskPart-Befehl SELECT DISK einen Datenträger auswählen.

Beispiel:

    SELECT PARTITION=1
.
Language=Polish
    Wybiera określoną partycję i przenosi na nią fokus.

Składnia:  SELECT PARTITION=<N>

    PARTITION=<N>

                Numer partycji, na której ma zostać ustawiony fokus.

    Jeśli żadna partycja nie jest określona, polecenie SELECT wyświetla
    partycję, na której obecnie jest ustawiony fokus. Partycję można
    określić, podając jej numer. Wszystkie numery partycji na bieżącym dysku
    można wyświetlić za pomocą polecenia LIST PARTITION.

    Przed wybraniem partycji należy wybrać dysk przy użyciu polecenia
    SELECT DISK programu DiskPart.

Przykład:

    SELECT PARTITION=1
.
Language=Portugese
    Selects the specified partition and shifts the focus to it.

Syntax:  SELECT PARTITION=<N>

    PARTITION=<N>

                The number of the partition to receive the focus.

    If no partition is specified, the select command lists the current
    partition with focus. You can specify the partition by its number. You can
    view the numbers of all partitions on the current disk by using the list
    partition command.

    You must first select a disk using the DiskPart select disk command before
    you can select a partition.

Example:

    SELECT PARTITION=1
.
Language=Romanian
    Selectează partiția specificată și mută marcajul pe ea.

Sintaxă:  SELECT PARTITION=<N>

    PARTITION=<N>

                Numărul partiției ce urmează să primească marcajul.

     Dacă nicio partiție nu este specificată, comanda SELECT va lista partiția
     marcată în prezent. Puteți specifica partiția prin numărul său. Puteți
     vizualiza numerele tuturor partițiilor de pe discul actual folosind
     comanda LIST PARTITION.
                
De exemplu:

    SELECT PARTITION=1
.
Language=Russian
    Selects the specified partition and shifts the focus to it.

Syntax:  SELECT PARTITION=<N>

    PARTITION=<N>

                The number of the partition to receive the focus.

    If no partition is specified, the select command lists the current
    partition with focus. You can specify the partition by its number. You can
    view the numbers of all partitions on the current disk by using the list
    partition command.

    You must first select a disk using the DiskPart select disk command before
    you can select a partition.

Example:

    SELECT PARTITION=1
.
Language=Albanian
    Selects the specified partition and shifts the focus to it.

Syntax:  SELECT PARTITION=<N>

    PARTITION=<N>

                The number of the partition to receive the focus.

    If no partition is specified, the select command lists the current
    partition with focus. You can specify the partition by its number. You can
    view the numbers of all partitions on the current disk by using the list
    partition command.

    You must first select a disk using the DiskPart select disk command before
    you can select a partition.

Example:

    SELECT PARTITION=1
.
Language=Turkish
    Selects the specified partition and shifts the focus to it.

Syntax:  SELECT PARTITION=<N>

    PARTITION=<N>

                The number of the partition to receive the focus.

    If no partition is specified, the select command lists the current
    partition with focus. You can specify the partition by its number. You can
    view the numbers of all partitions on the current disk by using the list
    partition command.

    You must first select a disk using the DiskPart select disk command before
    you can select a partition.

Example:

    SELECT PARTITION=1
.
Language=Chinese
    选择指定的分区并将焦点转移到该分区。

语法：  SELECT PARTITION=<N>

    PARTITION=<N>

                要接收焦点的分区号。

    如果未指定分区，select 命令会列出当前具有焦点的分区。您可以通过
    分区号指定分区。您可以使用 list partition 命令查看当前磁盘上
    所有分区的编号。

    在选择分区之前，必须先使用 DiskPart 的 select disk 命令选择一个磁盘。

示例：

    SELECT PARTITION=1
.
Language=Taiwanese
    選取指定的磁碟分割，並將焦點轉移到該磁碟分割。

語法:  SELECT PARTITION=<N>

    PARTITION=<N>

                要接收焦點之磁碟分割的磁碟分割號碼。

    如果未指定任何選項，Select 命令會列出目前聚焦中的磁碟分割。
    您可以使用磁碟分割的號碼來指定它。您可以使用 list partition 命令
    來檢視目前磁碟上之所有磁碟分割的號碼。

    在選擇磁碟分割之前，您必須先使用 DiskPart 的 select disk 命令
    來選擇磁碟。

範例:

    SELECT PARTITION=1
.


MessageId=10049
SymbolicName=MSG_COMMAND_SELECT_VOLUME
Severity=Informational
Facility=System
Language=English
    Selects the specified volume and shifts the focus to it.

Syntax:  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  The number of the volume to receive the focus.

    VOLUME=<D>  The drive letter or mounted folder path of the volume
                to receive the focus.

    If no volume is specified, the select command lists the current volume with
    focus. You can specify the volume by number, drive letter, or mounted folder
    path. On a basic disk, selecting a volume also gives the corresponding
    partition focus. You can view the numbers of all volumes on the computer by
    using the list volume command.

Example:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.
Language=German
    Wählt das angegebene Volume aus und setzt den Fokus auf dieses Volume.

Syntax:  SELECT VOLUME={<N> | <L>}

    VOLUME=<N>  Die Nummer des Volumes, das den Fokus erhalten soll.

    VOLUME=<L>  Der Laufwerkbuchstabe oder Pfad des eingebundenen Ordners des
                Volumes, das den Fokus erhalten soll.

    Wenn kein Volume angegeben ist, listet der Befehl SELECT das aktuelle
    Volume auf, das den Fokus besitzt. Sie können das Volume mit einer Nummer,
    einem Laufwerkbuchstaben oder dem Pfad des eingebundenen
    Ordners angeben.
    Auf einem Basisdatenträger erhält bei Auswahl eines Volumes auch die
    entsprechende Partition den Fokus. Mit dem Befehl LIST VOLUME können Sie
    die Nummern aller auf dem Computer vorhandenen Volumes anzeigen.

Beispiel:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.
Language=Polish
    Wybiera określony wolumin i ustawia na nim fokus.

Składnia:  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  Numer woluminu, na którym ma zostać ustawiony fokus.

    VOLUME=<D>  Litera dysku lub ścieżka zainstalowanego folderu woluminu,
                na którym ma zostać ustawiony fokus.

    Jeśli żaden wolumin nie jest określony, polecenie SELECT wyświetla
    wolumin, na którym obecnie jest ustawiony fokus. Wolumin można określić,
    podając jego numer, literę dysku lub ścieżkę zainstalowanego woluminu.
    Na dysku podstawowym fokus jest ustawiany również na partycji
    odpowiadającej woluminowi. Numery wszystkich woluminów na komputerze można
    wyświetlić przy użyciu polecenia LIST VOLUME.

Przykład:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.
Language=Portugese
    Selects the specified volume and shifts the focus to it.

Syntax:  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  The number of the volume to receive the focus.

    VOLUME=<D>  The drive letter or mounted folder path of the volume
                to receive the focus.

    If no volume is specified, the select command lists the current volume with
    focus. You can specify the volume by number, drive letter, or mounted folder
    path. On a basic disk, selecting a volume also gives the corresponding
    partition focus. You can view the numbers of all volumes on the computer by
    using the list volume command.

Example:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.
Language=Romanian
    Selectează volumul specificat și mută marcajul pe el.

Sintaxă:  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  Numărul volumului care urmează să primească marcajul.

    VOLUME=<D>  Litera discului sau calea folderului montat al volumului
                ce urmează să primească marcajul.

    Dacă niciun volum nu e specificat, comanda SELECT listează volumul actual
    cu marcaj. Puteți specifica volumul după număr, după litera discului sau
    după calea folderului montat. Pe un disc de bază, selectarea unui volum
    oferă de asemenea, marcajul corespunzător pe partiție. Puteți
    vizualiza numărul tuturor volumelor din calculator folosind comanda
    LIST VOLUME.

De exemplu:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.
Language=Russian
    Selects the specified volume and shifts the focus to it.

Syntax:  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  The number of the volume to receive the focus.

    VOLUME=<D>  The drive letter or mounted folder path of the volume
                to receive the focus.

    If no volume is specified, the select command lists the current volume with
    focus. You can specify the volume by number, drive letter, or mounted folder
    path. On a basic disk, selecting a volume also gives the corresponding
    partition focus. You can view the numbers of all volumes on the computer by
    using the list volume command.

Example:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.
Language=Albanian
    Selects the specified volume and shifts the focus to it.

Syntax:  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  The number of the volume to receive the focus.

    VOLUME=<D>  The drive letter or mounted folder path of the volume
                to receive the focus.

    If no volume is specified, the select command lists the current volume with
    focus. You can specify the volume by number, drive letter, or mounted folder
    path. On a basic disk, selecting a volume also gives the corresponding
    partition focus. You can view the numbers of all volumes on the computer by
    using the list volume command.

Example:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.
Language=Turkish
    Selects the specified volume and shifts the focus to it.

Syntax:  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  The number of the volume to receive the focus.

    VOLUME=<D>  The drive letter or mounted folder path of the volume
                to receive the focus.

    If no volume is specified, the select command lists the current volume with
    focus. You can specify the volume by number, drive letter, or mounted folder
    path. On a basic disk, selecting a volume also gives the corresponding
    partition focus. You can view the numbers of all volumes on the computer by
    using the list volume command.

Example:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.
Language=Chinese
    选择指定的卷并将焦点转移到该卷。

语法：  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  要接收焦点的卷号。

    VOLUME=<D>  要接收焦点的卷的驱动器号或装入的文件夹路径。

    如果未指定卷，select 命令会列出当前具有焦点的卷。您可以通过
    卷号、驱动器号或装入的文件夹路径来指定卷。在基本磁盘上，选择卷
    也会使相应的分区获得焦点。您可以使用 list volume 命令查看计算机上
    所有卷的编号。

示例：

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\\\MountH
.
Language=Taiwanese
    選取指定的磁碟區，並將焦點移到該磁碟區。

語法:  SELECT VOLUME={<N> | <D>}

    VOLUME=<N>  要接收焦點的磁碟區編號。

    VOLUME=<D>  要接收焦點的磁碟區代號或掛接點路徑。

    如果沒有指定磁碟區，select 命令將列出目前聚焦中的磁碟區。您可以根據編號、
    磁碟機代號或掛接點路徑指定磁碟區。在基本磁碟中，選擇磁碟區同時也會給予
    相對的磁碟分割焦點。您可以使用 list volume 命令以檢視所有電腦中磁碟區的
    編號。

範例:

    SELECT VOLUME=1
    SELECT VOLUME=C
    SELECT VOLUME=C:\\MountH
.


MessageId=10050
SymbolicName=MSG_COMMAND_SELECT_VDISK
Severity=Informational
Facility=System
Language=English
<Add SELECT VDISK command help text here>
.
Language=German
<Add SELECT VDISK command help text here>
.
Language=Polish
<Add SELECT VDISK command help text here>
.
Language=Portugese
<Add SELECT VDISK command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda SELECT VDISK>
.
Language=Russian
<Add SELECT VDISK command help text here>
.
Language=Albanian
<Add SELECT VDISK command help text here>
.
Language=Turkish
<Add SELECT VDISK command help text here>
.
Language=Chinese
<在此添加 SELECT VDISK 命令帮助文本>
.
Language=Taiwanese
<在此新增 SELECT VDISK 命令說明文字>
.


MessageId=10051
SymbolicName=MSG_COMMAND_SETID
Severity=Informational
Facility=System
Language=English
    Changes the partition type field for the partition with focus.

Syntax:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                Specifies the new partition type.
                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. Any
                partition type byte can be specified with this parameter except
                for type 0x42 (LDM partition). Note that the leading '0x' is 
                omitted when specifying the hexadecimal partition type.

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition. Recognized GUIDs
                include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                Any partition type GUID can be specified with this parameter
                except for the following:

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Cluster Metadata partition:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                Other than the limitations mentioned, DiskPart otherwise does
                not check the partition type for validity except to ensure that
                it is a byte in hexadecimal form or a GUID.

    OVERRIDE    Enables DiskPart to force the file system on the volume to
                dismount before changing the partition type. When changing
                the partition type, DiskPart will attempt to lock and dismount
                the file system on the volume. If this parameter is not specified,
                and the call to lock the file system fails, (because some other
                application has an open handle to the volume), the entire
                operation will fail. When this parameter is specified, the
                dismount is forced even if the call to lock the file system
                fails. When a file system is dismounted, all opened handles to
                the volume will become invalid.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    Intended for Original Equipment Manufacturer (OEM) use only.

    A partition must be selected for this operation to succeed.

    Caution:

        Changing partition type fields with this parameter might cause your
        computer to fail or be unable to start up. Unless you are an OEM or an
        IT professional experienced with GPT disks, do not change partition
        type fields on GPT disks using this parameter. Instead, always use the
        CREATE PARTITION EFI command to create EFI System partitions, the
        CREATE PARTITION MSR command to create Microsoft Reserved partitions,
        and the CREATE PARTITION PRIMARY command without the ID parameter to
        create primary partitions on GPT disks.

    This command does not work on dynamic disks nor on Microsoft Reserved
    partitions.

Example:
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=German

    Ändert das Partitionstypfeld für die Partition im Fokus.

Syntax:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                Gibt den neuen Partitionstyp an.

                Für MBR-Datenträger (Master Boot Record) können Sie ein
                Partitionstypbyte im Hexadezimalformat angeben. Mit
                diesem Parameter können Sie jedes Partitionstypbyte angeben,
                außer Typ "0x42" (LDM-Partition). Das voranstehende "0x" wird
                bei Angabe des hexadezimalen Partitionstyps ausgelassen.

                Für GPT-Datenträger (GPT = GUID-Partitionstabelle) können
                Sie einen Partitionstyp-GUID für die zu erstellende Partition
                angeben: Zu den erkannten GUIDs gehören:

                    EFI-Systempartition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Basisdatenpartition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                Mit diesem Parameter kann jeder Partitionstyp-GUID
                angegeben werden, mit Ausnahme der folgenden:

                    MSR-Partition (Microsoft Reserved):
                        e3c9e316-0b5c-4db8-817d-f92df00215ae

                    LDM-Metadatenpartition auf einem dynamischen Datenträger:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM-Datenpartition auf einem dynamischen Datenträger:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Clustermetadaten-Partition:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                Abgesehen von den erwähnten Einschränkungen überprüft
                DiskPart die Gültigkeit des Partitionstyps nicht. Es wird
                lediglich sichergestellt, dass es sich um ein Byte im Hexadezi-
                malformat oder um einen GUID handelt

    OVERRIDE    Ermöglicht DiskPart die Aufhebung der Bereitstellung
                des Dateisystems auf dem Volume zu erzwingen, bevor der
                Partitionstyp geändert wird. Beim Ändern des Partitionstyps
                wird das Dateisystem auf dem Volume gesperrt und dessen
                Bereitstellung aufgehoben. Wird dieser Parameter nicht an-
                gegeben und schlägt der Aufruf zum Sperren des Dateisys-
                tems fehl (da einige andere Anwendungen über ein geöffne-
                tes Handle für das Volume verfügen), schlägt der gesamte
                Vorgang fehl. Bei Angabe dieses Parameters wird die Auf-
                hebung der Bereitstellung auch dann erzwungen, wenn der
                Aufruf des Dateisystems fehlschlägt. Wird die Bereitstellung
                eines Dateisystems aufgehoben, werden alle geöffneten
                Handles für das Volume ungültig.

    NOERR       Nur für Skripting. Bei einem Fehler wird die Verarbeitung von
                Befehlen fortgesetzt, als sei der Fehler nicht aufgetreten.
                Ohne NOERR-Parameter wird DiskPart bei einem Fehler mit
                dem entsprechenden Fehlercode beendet.

    Ist nur für die Verwendung durch Originalgerätehersteller
    (OEM, Original Equipment Manufacturer) vorgesehen.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss
    eine Partition ausgewählt sein.

    Vorsicht:

        Das Ändern von Partitionstypfeldern mit diesem Parameter kann
        dazu führen, dass der Computer nicht mehr ordnungsgemäß
        funktioniert oder nicht mehr gestartet werden kann. Sofern Sie
        kein Originalgerätehersteller oder IT-Fachmann sind, der mit GPT-
        Datenträgern vertraut ist, sollten Sie keine Partitionstypfelder auf
        GPT-Datenträgern mit diesem Parameter ändern. Verwenden Sie
        stattdessen immer den Befehl "CREATE PARTITION EFI" zum
        Erstellen von EFI-Systempartitionen, den Befehl "CREATE
        PARTITION MSR" zum Erstellen von MSR-Partitionen und den
        Befehl "CREATE PARTITION PRIMARY" (ohne diesen Parameter)
        zum Erstellen von primären Partitionen auf GPT-Datenträgern.

    Dieser Befehl funktioniert weder auf dynamischen Datenträgern noch
    auf  MSR-Partitionen (Microsoft Reserved).

Beispiel:

    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=Polish
    Zmienia zawartość pola typu partycji dla partycji, na której ustawiony
    jest fokus.

Składnia:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                Określa nowy typ partycji.
                W przypadku dysków z głównym rekordem rozruchowym (MBR)
                można określić bajt typu partycji w formie szesnastkowej.
                Za pomocą tego parametru można określić dowolny bajt typu
                partycji z wyjątkiem typu 0x42 (partycja LDM). W przypadku
                określania szesnastkowego typu partycji znaki '0x'
                na początku są pomijane.

                W przypadku dysków z tablicą partycji GUID (GPT) można
                określić identyfikator GUID typu partycji. Rozpoznawane
                identyfikatory GUID są następujące:

                    Partycja systemowa EFI:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Podstawowa partycja danych:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                Za pomocą tego parametru można określić dowolny identyfikator
                GUID typu partycji z wyjątkiem następujących:

                    Partycja zastrzeżona firmy Microsoft:
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    Partycja metadanych LDM na dysku dynamicznym:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    Partycja danych LDM na dysku dynamicznym:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Partycja metadanych klastra:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                Oprócz wspomnianych ograniczeń program DiskPart nie sprawdza
                poprawności typu partycji. Sprawdza jedynie, czy podana
                wartość ma postać szesnastkową lub jest identyfikatorem GUID.

    OVERRIDE    Powoduje, że przed zmianą typu partycji program DiskPart
                wymusza odinstalowanie systemu plików w woluminie. Podczas
                zmiany typu partycji program DiskPart podejmie próbę
                zablokowania i odinstalowania systemu plików w woluminie.
                Jeśli nie określono tego parametru, a wywołanie w celu
                zablokowania systemu plików nie powiedzie się (ponieważ inna
                aplikacja korzysta z otwartego dojścia do woluminu), cała
                operacja zakończy się niepowodzeniem. Jeśli określono ten
                parametr, odinstalowanie jest wymuszane nawet wtedy,
                gdy wywołanie w celu zablokowania systemu plików nie
                powiedzie się. Po odinstalowaniu systemu plików wszystkie
                otwarte dojścia do woluminu staną się nieprawidłowe.

    NOERR       Tylko do obsługi skryptów. Po wystąpieniu błędu program
                DiskPart kontynuuje przetwarzanie poleceń, tak jakby błąd.
                nie wystąpił. W przypadku braku parametru NOERR błąd
                powoduje zakończenie działania programu DiskPart
                i zwrócenie kodu błędu.

    Polecenie przeznaczone tylko do użytku przez producentów oryginalnego
    sprzętu (OEM).

    Aby ta operacja się powiodła, musi być wybrana partycja.

    Uwaga:

        Zmiana pól typu partycji z tym parametrem może sprawić, że komputer
        ulegnie awarii lub nie będzie można go uruchomić. Jeśli użytkownik
        nie jest producentem OEM ani informatykiem dysponującym
        doświadczeniem w zakresie dysków GPT, nie powinien zmieniać pól typu
        partycji na dyskach GPT przy użyciu tego parametru. Zamiast tego
        należy zawsze używać polecenia CREATE PARTITION EFI do tworzenia
        partycji systemowych EFI, polecenia CREATE PARTITION MSR
        do tworzenia partycji zastrzeżonej firmy Microsoft oraz polecenia
        CREATE PARTITION PRIMARY bez parametru ID do tworzenia partycji
        podstawowych na dyskach GPT.

    To polecenie nie działa na dyskach dynamicznych ani na partycjach
    zastrzeżonych firmy Microsoft.

Przykłady:
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=Portugese
    Changes the partition type field for the partition with focus.

Syntax:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                Specifies the new partition type.
                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. Any
                partition type byte can be specified with this parameter except
                for type 0x42 (LDM partition). Note that the leading '0x' is 
                omitted when specifying the hexadecimal partition type.

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition. Recognized GUIDs
                include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                Any partition type GUID can be specified with this parameter
                except for the following:

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Cluster Metadata partition:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                Other than the limitations mentioned, DiskPart otherwise does
                not check the partition type for validity except to ensure that
                it is a byte in hexadecimal form or a GUID.

    OVERRIDE    Enables DiskPart to force the file system on the volume to
                dismount before changing the partition type. When changing
                the partition type, DiskPart will attempt to lock and dismount
                the file system on the volume. If this parameter is not specified,
                and the call to lock the file system fails, (because some other
                application has an open handle to the volume), the entire
                operation will fail. When this parameter is specified, the
                dismount is forced even if the call to lock the file system
                fails. When a file system is dismounted, all opened handles to
                the volume will become invalid.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    Intended for Original Equipment Manufacturer (OEM) use only.

    A partition must be selected for this operation to succeed.

    Caution:

        Changing partition type fields with this parameter might cause your
        computer to fail or be unable to start up. Unless you are an OEM or an
        IT professional experienced with GPT disks, do not change partition
        type fields on GPT disks using this parameter. Instead, always use the
        CREATE PARTITION EFI command to create EFI System partitions, the
        CREATE PARTITION MSR command to create Microsoft Reserved partitions,
        and the CREATE PARTITION PRIMARY command without the ID parameter to
        create primary partitions on GPT disks.

    This command does not work on dynamic disks nor on Microsoft Reserved
    partitions.

Example:
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=Romanian
    Schimbă registrul tipului partiției pentru partiția în cauză.

Sintaxă:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                Specifică noul tip al partiției.
                Pentru discurile cu Registrul principal de inițializare (MBR),
                puteți speciifica puteți specifica un octet, în format
                hexazecimal, pentru un tip de partiție. Orice octet care
                descrie tipul de partiție poate fi specificată cu acest
                parametru, exceptând pentru tipul 0x42 (partiție LDM). Rețineți
                că primul '0x' când este specificat în hexazecimal un tip de
                partiție.
                                                                
                Pentru discurile cu tabelul de partiție GUID (GPT) puteți
                specifica un tip de partiție GUID pentru partiția pe care vreți
                să o creați. GUID-urile recunoscute includ:

                    Partiția de sistem EFI:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Partiția de bază pentru date:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                Orice partiție de tip GUID poate fi specificată cu acest
                parametru exceptând următoarele:

                    Partiția rezervată Microsoft:
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    Partiția de metadate LDM pe un disc dinamic:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    Partiția de date LDM pe un disc dinamic:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Partiția de metadate a grupului:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                În afară de limitările menționate, DiskPart nu verifică
                valabilitatea tipului de partiție decât pentru a se asigura că
                este un octet în formă hexazecimală sau un GUID.

    OVERRIDE    Activează DiskPart pentru a forța sistemul de fișiere pe volum
                să demonteze tipul de partiție înainte de a-l schimba. Când se
                schimbă tipul de partiție, DiskPart va încerca să blocheze și
                să demonteze sistemul de fișiere pe volum. Dacă acest parametru
                nu este specificat și apelarea blocării sistemului de fișiere
                eșuează, (deoarece alte câteva aplicații au un identificator
                de gestiune deschis pentru volum), întreaga operațiune va eșua.
                Când acest parametru este specificat, demontarea e forțată
                chiar dacă apelarea blocării sistemului de fișiere eșuează.
                Când un sistem de fișiere e demontat, toate identificatoarele
                de gestiune deschise ale volumului vor deveni nevalide.

    NOERR       Doar pentru scriere de fișiere script. Când apare o eroare,
                programul DiskPart continuă să proceseze comenzi ca și când
                eroarea nu ar fi apărut. Fără parametrul NOERR, o eroare
                cauzează programul DiskPart să se închidă cu un cod de eroare.

    Destinat numai pentru utilizarea producătorilor de echipamente originale
    (OEM).

    O partiție trebuie selectată pentru ca acestă operațiune să reușească.
                
    Atenție:

        Crearea de partiții cu acest parametru poate cauza calculatorului
        dumneavoastră să eșueaze sau să nu mai poată porni. Dacă nu sunteți un
        OEM sau un profesionist cu experiență în discuri GPT, nu creați
        partiții pe discuri GPT folosind acest parametru. În schimb, folosiți
        întotdeauna comanda CREATE PARTITION EFI ca să creați partiții de
        sistem EFI, comanda CREATE PARTITION MSR ca să creați partiții
        rezervate Microsoft, și comanda CREATE PARTITION PRIMARY fără acest
        parametru ca să creați partiții primare pe discuri GPT.

    Această comandă nu funcționează nici pe discuri dinamice, nici pe
    Partiții rezervate Microsoft.

De exemplu:
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=Russian
    Changes the partition type field for the partition with focus.

Syntax:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                Specifies the new partition type.
                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. Any
                partition type byte can be specified with this parameter except
                for type 0x42 (LDM partition). Note that the leading '0x' is 
                omitted when specifying the hexadecimal partition type.

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition. Recognized GUIDs
                include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                Any partition type GUID can be specified with this parameter
                except for the following:

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Cluster Metadata partition:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                Other than the limitations mentioned, DiskPart otherwise does
                not check the partition type for validity except to ensure that
                it is a byte in hexadecimal form or a GUID.

    OVERRIDE    Enables DiskPart to force the file system on the volume to
                dismount before changing the partition type. When changing
                the partition type, DiskPart will attempt to lock and dismount
                the file system on the volume. If this parameter is not specified,
                and the call to lock the file system fails, (because some other
                application has an open handle to the volume), the entire
                operation will fail. When this parameter is specified, the
                dismount is forced even if the call to lock the file system
                fails. When a file system is dismounted, all opened handles to
                the volume will become invalid.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    Intended for Original Equipment Manufacturer (OEM) use only.

    A partition must be selected for this operation to succeed.

    Caution:

        Changing partition type fields with this parameter might cause your
        computer to fail or be unable to start up. Unless you are an OEM or an
        IT professional experienced with GPT disks, do not change partition
        type fields on GPT disks using this parameter. Instead, always use the
        CREATE PARTITION EFI command to create EFI System partitions, the
        CREATE PARTITION MSR command to create Microsoft Reserved partitions,
        and the CREATE PARTITION PRIMARY command without the ID parameter to
        create primary partitions on GPT disks.

    This command does not work on dynamic disks nor on Microsoft Reserved
    partitions.

Example:
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=Albanian
    Changes the partition type field for the partition with focus.

Syntax:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                Specifies the new partition type.
                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. Any
                partition type byte can be specified with this parameter except
                for type 0x42 (LDM partition). Note that the leading '0x' is 
                omitted when specifying the hexadecimal partition type.

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition. Recognized GUIDs
                include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                Any partition type GUID can be specified with this parameter
                except for the following:

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Cluster Metadata partition:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                Other than the limitations mentioned, DiskPart otherwise does
                not check the partition type for validity except to ensure that
                it is a byte in hexadecimal form or a GUID.

    OVERRIDE    Enables DiskPart to force the file system on the volume to
                dismount before changing the partition type. When changing
                the partition type, DiskPart will attempt to lock and dismount
                the file system on the volume. If this parameter is not specified,
                and the call to lock the file system fails, (because some other
                application has an open handle to the volume), the entire
                operation will fail. When this parameter is specified, the
                dismount is forced even if the call to lock the file system
                fails. When a file system is dismounted, all opened handles to
                the volume will become invalid.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    Intended for Original Equipment Manufacturer (OEM) use only.

    A partition must be selected for this operation to succeed.

    Caution:

        Changing partition type fields with this parameter might cause your
        computer to fail or be unable to start up. Unless you are an OEM or an
        IT professional experienced with GPT disks, do not change partition
        type fields on GPT disks using this parameter. Instead, always use the
        CREATE PARTITION EFI command to create EFI System partitions, the
        CREATE PARTITION MSR command to create Microsoft Reserved partitions,
        and the CREATE PARTITION PRIMARY command without the ID parameter to
        create primary partitions on GPT disks.

    This command does not work on dynamic disks nor on Microsoft Reserved
    partitions.

Example:
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=Turkish
    Changes the partition type field for the partition with focus.

Syntax:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                Specifies the new partition type.
                For master boot record (MBR) disks, you can specify a partition
                type byte, in hexadecimal form, for the partition. Any
                partition type byte can be specified with this parameter except
                for type 0x42 (LDM partition). Note that the leading '0x' is 
                omitted when specifying the hexadecimal partition type.

                For GUID partition table (GPT) disks you can specify a
                partition type GUID for the partition. Recognized GUIDs
                include:

                    EFI System partition:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    Basic data partition:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                Any partition type GUID can be specified with this parameter
                except for the following:

                    Microsoft Reserved partition:
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    LDM Metadata partition on a dynamic disk:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    LDM Data partition on a dynamic disk:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    Cluster Metadata partition:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                Other than the limitations mentioned, DiskPart otherwise does
                not check the partition type for validity except to ensure that
                it is a byte in hexadecimal form or a GUID.

    OVERRIDE    Enables DiskPart to force the file system on the volume to
                dismount before changing the partition type. When changing
                the partition type, DiskPart will attempt to lock and dismount
                the file system on the volume. If this parameter is not specified,
                and the call to lock the file system fails, (because some other
                application has an open handle to the volume), the entire
                operation will fail. When this parameter is specified, the
                dismount is forced even if the call to lock the file system
                fails. When a file system is dismounted, all opened handles to
                the volume will become invalid.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    Intended for Original Equipment Manufacturer (OEM) use only.

    A partition must be selected for this operation to succeed.

    Caution:

        Changing partition type fields with this parameter might cause your
        computer to fail or be unable to start up. Unless you are an OEM or an
        IT professional experienced with GPT disks, do not change partition
        type fields on GPT disks using this parameter. Instead, always use the
        CREATE PARTITION EFI command to create EFI System partitions, the
        CREATE PARTITION MSR command to create Microsoft Reserved partitions,
        and the CREATE PARTITION PRIMARY command without the ID parameter to
        create primary partitions on GPT disks.

    This command does not work on dynamic disks nor on Microsoft Reserved
    partitions.

Example:
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=Chinese
    更改具有焦点的分区的分区类型字段。

语法：  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                指定新的分区类型。
                对于主启动记录（MBR）磁盘，您可以以十六进制格式为分区
                指定分区类型字节。此参数可指定除类型 0x42（LDM 分区）
                以外的任何分区类型字节。请注意，在指定十六进制分区类型时，
                应省略开头的 '0x'。

                对于 GUID 分区表（GPT）磁盘，您可以为分区指定分区类型
                GUID。可识别的 GUID 包括：

                    EFI 系统分区：
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    基本数据分区：
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                此参数可指定除以下类型以外的任何分区类型 GUID：

                    Microsoft 保留分区：
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    动态磁盘上的 LDM 元数据分区：
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    动态磁盘上的 LDM 数据分区：
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    群集元数据分区：
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                除了上述限制之外，DiskPart 不会检查分区类型的有效性，
                仅确保它是十六进制格式的字节或 GUID。

    OVERRIDE    使 DiskPart 在更改分区类型之前强制卸载卷上的文件系统。
                更改分区类型时，DiskPart 将尝试锁定并卸载卷上的文件系统。
                如果未指定此参数，并且锁定文件系统的调用失败（因为其他
                应用程序持有该卷的打开句柄），则整个操作将失败。
                指定此参数后，即使锁定文件系统的调用失败，也会强制执行
                卸载。卸载文件系统后，该卷的所有打开句柄都将无效。

    NOERR       仅用于脚本。遇到错误时，DiskPart 会继续处理命令，
                就像未发生错误一样。如果不使用 NOERR 参数，发生错误时
                DiskPart 将退出并返回错误代码。

    仅供原始设备制造商（OEM）使用。

    必须先选择一个分区，此操作才能成功。

    注意：

        使用此参数更改分区类型字段可能会导致您的计算机出现故障或
        无法启动。除非您是熟悉 GPT 磁盘的 OEM 或 IT 专业人员，否则
        请勿使用此参数更改 GPT 磁盘上的分区类型字段。相反，应始终使用
        CREATE PARTITION EFI 命令创建 EFI 系统分区，使用
        CREATE PARTITION MSR 命令创建 Microsoft 保留分区，以及在
        不使用 ID 参数的情况下使用 CREATE PARTITION PRIMARY 命令
        在 GPT 磁盘上创建主分区。

    此命令不适用于动态磁盘，也不适用于 Microsoft 保留分区。

示例：
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.
Language=Taiwanese
    更改已選擇的磁碟分割的磁碟分割類型欄位。

語法:  SET ID={<BYTE> | <GUID>} [OVERRIDE] [NOERR]

    ID={<BYTE> | <GUID>}

                指定新磁碟分割類型。
                對於主開機記錄 (MBR) 磁碟，您可以使用十六進位格式指定該磁碟分割
                的磁碟分割類型位元組。您可以使用此參數指定任何磁碟分割類型位元組，
                但類型 42 (LDM 磁碟分割) 除外。
                請注意，在指定十六進位格式的磁碟分割類型會略過開頭的 '0x'。

                對於 GUID 磁碟分割表格 (GPT) 磁碟，您可以為想要建立的磁碟分割
                指定磁碟分割類型 GUID。可識別的 GUID 包括:

                    EFI 系統磁碟分割:
                        c12a7328-f81f-11d2-ba4b-00a0c93ec93b

                    基本資料磁碟分割:
                        ebd0a0a2-b9e5-4433-87c0-68b6b72699c7

                您可以使用這個參數指定任何磁碟分割類型 GUID，
                但下列磁碟分割類型除外:

                    Microsoft 保留磁碟分割:
                        e3c9e316-0b5c-4db8-817d-f92df00215a

                    動態磁碟上的 LDM 中繼資料磁碟分割:
                        5808c8aa-7e8f-42e0-85d2-e1e90434cfb3

                    動態磁碟上的 LDM 資料磁碟分割:
                        af9b60a0-1431-4f62-bc68-3311714a69ad

                    叢集中繼資料磁碟分割:
                        db97dba9-0840-4bae-97f0-ffb9a327c7e1


                除了上述限制之外，DiskPart 不會檢查磁碟分割類型的有效性，
                但會確保磁碟分割類型是否為以十六進位格式或 GUID 表示的位元組。

    OVERRIDE    讓 DiskPart 在更改磁碟分割類型之前先強制卸載磁碟區上的檔案系統。
                更改磁碟分割類型時，DiskPart 會嘗試鎖定並卸載磁碟區上的檔案系統。
                若未指定這個參數，而且鎖定檔案系統的呼叫失敗 (因為某些其他
                應用程式擁有磁碟區的已開啟控制代碼)，整個操作將會失敗。
                指定這個參數時，即使鎖定檔案系統的呼叫失敗，仍會強制執行卸載。
                卸載檔案系統之後，磁碟區的所有已開啟控制代碼會變為無效。

    NOERR       只限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束，並傳回錯誤碼。

    預期只供原始設備製造商 (OEM) 使用。

    您必須先選擇磁碟分割，才能完成這個操作。

    注意:

        使用這個參數更改磁碟分割類型欄位，可能會造成您的電腦失敗或無法啟動。
        除非您是熟悉 GPT 磁碟的 OEM 或 IT 專業人員，否則請勿在 GPT 磁碟上
        更改磁碟分割類型欄位時使用這個參數。相反地，您應該使用
        CREATE PARTITION EFI 命令來建立 EFI 系統磁碟分割、使用
        CREATE PARTITION MSR 命令來建立 Microsoft 保留磁碟分割，及使用
        CREATE PARTITION PRIMARY 命令 (不使用 ID 參數) 在 GPT 磁碟上
        建立主要磁碟分割。

    這個命令不適用於動態磁碟或 Microsoft 保留磁碟分割。

範例:
    SET ID=07 OVERRIDE
    SET ID=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
.


MessageId=10052
SymbolicName=MSG_COMMAND_SHRINK
Severity=Informational
Facility=System
Language=English
<Add SHRINK command help text here>
.
Language=German
<Add SHRINK command help text here>
.
Language=Polish
<Add SHRINK command help text here>
.
Language=Portugese
<Add SHRINK command help text here>
.
Language=Romanian
<Adăugați aici textul de ajutor pentru comanda SHRINK>
.
Language=Russian
<Add SHRINK command help text here>
.
Language=Albanian
<Add SHRINK command help text here>
.
Language=Turkish
<Add SHRINK command help text here>
.
Language=Chinese
<在此添加 SHRINK 命令帮助文本>
.
Language=Taiwanese
<在此新增 SHRINK 命令說明文字>
.


MessageId=10053
SymbolicName=MSG_COMMAND_UNIQUEID_DISK
Severity=Informational
Facility=System
Language=English
    Displays or sets the GUID partition table (GPT) identifier or master boot
    record (MBR) signature for the disk with focus.

Syntax:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                For MBR disks, you can specify a four-byte (DWORD) value in
                hexadecimal form for the signature.

                For GPT disks, specify a GUID for the identifier.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A disk must be selected for this operation to succeed.  This command works
    on basic and dynamic disks.

Example:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=German
    Dient zum Anzeigen oder Festlegen des GPT-Bezeichners (GPT =
    GUID-Partitionstabelle) oder der MBR-Signatur (Master Boot Record)
    für den Datenträger, der den Fokus hat.

Syntax:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                Für MBR-Datenträger können Sie einen Wert mit einer
                Länge von vier Bytes (DWORD) im Hexadezimalformat für die
                Signatur angeben.

                Für GPT-Datenträger können Sie einen GUID für den
                Bezeichner angeben.

    NOERR       Nur für Skripting. Wenn ein Fehler auftritt, setzt DiskPart
                die Verarbeitung von Befehlen fort, als sei der Fehler nicht
                aufgetreten. Ohne den Parameter NOERR wird DiskPart bei
                einem Fehler mit dem entsprechenden Fehlercode beendet.

    Damit dieser Vorgang erfolgreich ausgeführt werden kann, muss ein
    Datenträger ausgewählt sein. Der Befehl kann für Basisdatenträger und
    dynamische Datenträger verwendet werden.

Beispiel:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=Polish
    Wyświetla lub ustawia identyfikator tabeli partycji GUID (GPT) lub podpis
    głównego rekordu rozruchowego (MBR) dla dysku z fokusem.

Składnia:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                Dla dysków MBR można określić czterobajtową wartość (DWORD)
                podpisu w postaci szesnastkowej.

                Dla dysków GPT należy określić ident. GUID jako identyfikator.

    NOERR       Tylko dla skryptów. W przypadku wystąpienia błędu program
                DiskPart kontynuuje przetwarzanie poleceń, tak jakby błąd
                nie wystąpił. W przypadku braku parametru NOERR błąd
                powoduje zakończenie działania programu DiskPart i zwrócenie
                kodu błędu.

    Aby ta operacja powiodła się, musi być wybrany dysk. To polecenie działa
    dla dysków podstawowych i dynamicznych.

Przykład:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=Portugese
    Displays or sets the GUID partition table (GPT) identifier or master boot
    record (MBR) signature for the disk with focus.

Syntax:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                For MBR disks, you can specify a four-byte (DWORD) value in
                hexadecimal form for the signature.

                For GPT disks, specify a GUID for the identifier.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A disk must be selected for this operation to succeed.  This command works
    on basic and dynamic disks.

Example:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=Romanian
    Afișează sau setează identificatorul tabelului de partiție GUID (GPT) sau
    semnătura Registrului principal de inițializare (MBR) pentru discul
    în cauză.

Sintaxă:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                Pentru discurile MBR, puteți specifica o valoare de patru
                octeți (DWORD) formă hexazecimală pentru semnătură.

                Pentru discurile GPT, specificați un GUID pentru identificator.

    NOERR       Doar pentru scriere de fișiere script. Când apare o eroare,
                programul DiskPart continuă să proceseze comenzi ca și când
                eroarea nu ar fi apărut. Fără parametrul NOERR, o eroare
                cauzează programul DiskPart să se închidă cu un cod de eroare.

    Un disc trebuie să fie selectat pentru ca această operațiune să reușească.

De exemplu:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=Russian
    Displays or sets the GUID partition table (GPT) identifier or master boot
    record (MBR) signature for the disk with focus.

Syntax:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                For MBR disks, you can specify a four-byte (DWORD) value in
                hexadecimal form for the signature.

                For GPT disks, specify a GUID for the identifier.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A disk must be selected for this operation to succeed.  This command works
    on basic and dynamic disks.

Example:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=Albanian
    Displays or sets the GUID partition table (GPT) identifier or master boot
    record (MBR) signature for the disk with focus.

Syntax:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                For MBR disks, you can specify a four-byte (DWORD) value in
                hexadecimal form for the signature.

                For GPT disks, specify a GUID for the identifier.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A disk must be selected for this operation to succeed.  This command works
    on basic and dynamic disks.

Example:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=Turkish
    Displays or sets the GUID partition table (GPT) identifier or master boot
    record (MBR) signature for the disk with focus.

Syntax:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                For MBR disks, you can specify a four-byte (DWORD) value in
                hexadecimal form for the signature.

                For GPT disks, specify a GUID for the identifier.

    NOERR       For scripting only. When an error is encountered, DiskPart
                continues to process commands as if the error did not occur.
                Without the NOERR parameter, an error causes DiskPart to exit
                with an error code.

    A disk must be selected for this operation to succeed.  This command works
    on basic and dynamic disks.

Example:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=Chinese
    显示或设置焦点所在磁盘的 GUID 分区表 (GPT) 标识符或主启动记录
    (MBR) 签名。

语法：  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                对于 MBR 磁盘，可以用十六进制形式为签名指定一个
                四字节 (DWORD) 值。

                对于 GPT 磁盘，请为标识符指定一个 GUID。

    NOERR       仅用于脚本。遇到错误时，DiskPart 会继续处理命令，
                就像未发生错误一样。如果没有 NOERR 参数，
                错误会导致 DiskPart 退出并返回错误代码。

    必须选择一个磁盘，此操作才能成功。此命令适用于
    基本磁盘和动态磁盘。

示例：

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
Language=Taiwanese
    顯示或設定焦點所在磁碟的 GUID 磁碟分割表格 (GPT) 識別碼
    或主開機記錄 (MBR) 簽章。

語法:  UNIQUEID DISK [ID={<DWORD> | <GUID>}]  [NOERR]

    ID={<DWORD> | <GUID>}

                在主開機記錄 (MBR) 磁碟上，您可以對簽章指定十六進位形式的
                四位元組 (DWORD) 值。

                在 GUID 磁碟分割表格 (GPT) 磁碟上，指定識別元的 GUID。

    NOERR       只限指令碼。當發生錯誤時，DiskPart 會繼續處理命令，
                如同沒有發生任何錯誤一樣。如果沒有使用 NOERR 參數，
                錯誤會導致 DiskPart 結束，並傳回錯誤碼。

    您必須先選擇一個磁碟，才能完成這個操作。這個命令適用於基本磁碟及
    動態磁碟。

範例:

    UNIQUEID DISK
    UNIQUEID DISK ID=5f1b2c36
    UNIQUEID DISK ID=baf784e7-6bbd-4cfb-aaac-e86c96e166ee
.
