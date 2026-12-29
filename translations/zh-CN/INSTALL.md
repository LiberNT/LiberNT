# 安装 LiberNT

> [English](../../INSTALL.md) | **中文** | [Français](../fr-FR/INSTALL.md) | [Español](../es-ES/INSTALL.md) | [日本語](../ja-JP/INSTALL.md) | [العربية](../ar-MA/INSTALL.md) | [Українська](../uk-UA/INSTALL.md)
>
> 翻译说明：本译文由 AI 初译并排版；术语、代码块、链接与锚点已与英文原版核对，中文术语已经人工核对。如有纰漏，请提交 issue 指出；表述以英文版为准。

## 构建镜像

先按[构建](README.md#自行构建-libernt)一节搭好构建环境并完成配置，再在输出目录(例如 `output-Clang-amd64-debug`)里构建所需镜像：

| 命令 | 生成 | 用途 |
|---|---|---|
| `ninja liberntiso` | `LiberNT.iso` | 从 CD 镜像运行 LiberNT，或从该镜像启动 LiberNT 安装程序，把 LiberNT 装到磁盘。 |
| `ninja liberntimg` | `LiberNT.img` | 启动一块已装好 LiberNT 的磁盘，UEFI 与 BIOS 均可。 |
| `ninja liberntvhd` | `LiberNT.vhd`、`LiberNT.vhdx` | 在虚拟机中复用同一份预装盘：VHD 用于 VirtualBox 和 Hyper-V 第一代，VHDX 用于 Hyper-V 第二代(该代不支持 VHD)。 |

每个目标都会先把它依赖的内容构建好，产物写入输出目录。

## 从安装光盘安装

在虚拟机或 PC 上启动 `LiberNT.iso`，按 LiberNT 安装程序的提示操作。安装程序的磁盘列表与 Windows 安装程序一致，可新建、删除、格式化、压缩和扩展分区。它会把 LiberNT 装到 NTFS 分区，并创建所需的 EFI 系统分区。

在已挂接已安装磁盘的 EFI 虚拟机中，把 `LiberNT.iso` 挂载为虚拟 DVD，并在固件的启动管理器中选择该 DVD。VirtualBox 的 **启动顺序**(**Boot Device Order**)设置只对 BIOS 虚拟机生效。[VirtualBox 主板设置](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/working-with-vms.html#settings-motherboard)

## 使用预装盘

`LiberNT.img` 无需安装，开箱即用。把它放进 QEMU 等虚拟机中启动，或写入 U 盘、SD 卡，再从该设备启动。使用 VHD 磁盘的虚拟机请选 `LiberNT.vhd`；Hyper-V 第二代虚拟机请用 `LiberNT.vhdx`，并关闭安全启动。

使用 GRUB 时，请把 `LiberNT.img` 作为磁盘设备提供。GRUB 的 `loopback` 可以读取镜像中的 EFI 加载器，但交接之后，FreeLoader 需要能访问镜像的启动配置和系统分区。[GRUB loopback 启动](https://www.gnu.org/software/grub/manual/grub/html_node/Loopback-booting.html)

预装盘中也带有 LiberNT 安装程序。在运行中的系统里执行 `C:\<architecture>\libernt.exe`，例如 `C:\arm64\libernt.exe`，即可把 LiberNT 装到另一块磁盘。

## 求助

遇到硬件或驱动问题，请在 **控制面板** 中打开 **设备管理器**。如果出问题的设备在列表中，打开它的 **属性**，并在报告中附上设备名称和 **设备状态**。

遇到问题请在 [Issues](https://github.com/LiberNT/LiberNT/issues) 反馈，并附上架构、构建类型、所用提交，以及复现步骤。指南和笔记见 [Wiki](https://github.com/LiberNT/LiberNT/wiki)，也可以到 [Discord](https://discord.gg/ETvp4kxHDZ) 或 [Matrix](https://matrix.to/#/#libernt:matrix.org) 找团队。

默认情况下，LiberNT 把内核诊断日志保存在 `%SystemRoot%\Logs` 中。`lastboot.log` 是最新的日志，`prevboot.log` 是上一次的日志(如果存在)。如果 LiberNT 无法创建或打开该目录，例如在只读介质上，这两个文件会改为保存在启动卷的根目录，此时该根目录必须可写，日志才能保存下来。

要把日志保存到别处，请打开 **设置 → 系统 → 启动加载程序**，选择 LiberNT 条目并编辑 **内核参数**。把 `DEBUGPORT` 选项设为 `DEBUGPORT=FILE:<path>`，其他参数保持不变，然后重启。如果 LiberNT 无法打开该路径，它会先重试，再退回到启动卷根目录。

要记录驱动程序的加载结果，请打开 **设置 → 系统 → 启动加载程序**，选择 LiberNT 条目，启用 **启动日志** 并重启。驱动程序列表位于 `%SystemRoot%\ntbtlog.txt`。
