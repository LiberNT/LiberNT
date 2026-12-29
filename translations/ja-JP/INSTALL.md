# LiberNT のインストール

> [English](../../INSTALL.md) | [中文](../zh-CN/INSTALL.md) | [Français](../fr-FR/INSTALL.md) | [Español](../es-ES/INSTALL.md) | **日本語** | [العربية](../ar-MA/INSTALL.md) | [Українська](../uk-UA/INSTALL.md)

## イメージをビルドする

[LiberNT を自分でビルドする](README.md#libernt-を自分でビルドする)の説明に従ってビルド環境を整え、ビルドを構成します。次に、出力フォルダー（たとえば `output-Clang-amd64-debug`）で必要なイメージをビルドします。

| コマンド | 作成されるもの | 用途 |
|---|---|---|
| `ninja liberntiso` | `LiberNT.iso` | CD イメージから LiberNT を実行する、または LiberNT セットアップを起動してディスクに LiberNT をインストールする。 |
| `ninja liberntimg` | `LiberNT.img` | LiberNT がインストール済みのディスクを起動する。UEFI と BIOS のどちらでも起動します。 |
| `ninja liberntvhd` | `LiberNT.vhd`、`LiberNT.vhdx` | 同じプリインストール済みディスクを仮想マシンで使う。VHD は VirtualBox と Hyper-V 第 1 世代で、VHDX は VHD ディスクを受け付けない Hyper-V 第 2 世代で使います。 |

各ターゲットは必要なものをすべて先にビルドし、ファイルは出力フォルダーに書き出されます。

## セットアップ CD からインストールする

仮想マシンまたは PC で `LiberNT.iso` を起動し、LiberNT セットアップの指示に従います。セットアップは Windows セットアップと同じようにドライブを一覧表示し、パーティションの作成、削除、フォーマット、縮小、拡張ができます。LiberNT を NTFS にインストールし、必要な EFI システムパーティションを作成します。

インストール済みのディスクが接続された EFI 仮想マシンでは、`LiberNT.iso` を仮想 DVD としてマウントし、ファームウェアのブート マネージャーで DVD を選びます。VirtualBox の **起動順序**（**Boot Device Order**）の設定は BIOS ゲストにのみ適用されます。[VirtualBox のマザーボード設定](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/working-with-vms.html#settings-motherboard)

## プリインストール済みディスクを使う

`LiberNT.img` はセットアップ不要です。QEMU などの仮想マシンで起動するか、USB ドライブや SD カードに書き込んでそこからマシンを起動します。VHD ディスクを受け付ける仮想マシンには `LiberNT.vhd` を、Hyper-V 第 2 世代の仮想マシンにはセキュアブートを無効にしたうえで `LiberNT.vhdx` を使います。

GRUB を使う場合は、`LiberNT.img` をディスク デバイスとして提示してください。GRUB の `loopback` はイメージ内の EFI ローダーを読み込めますが、制御が渡された後、FreeLoader がイメージのブート構成とシステムパーティションにアクセスできる必要があります。[GRUB のループバック起動](https://www.gnu.org/software/grub/manual/grub/html_node/Loopback-booting.html)

プリインストール済みディスクにも LiberNT セットアップが入っています。実行中のシステムから別のディスクに LiberNT をインストールするには、`C:\<アーキテクチャ>\libernt.exe`（たとえば `C:\arm64\libernt.exe`）を実行します。

## ヘルプ

ハードウェアやドライバーの問題では、**コントロール パネル** から **デバイス マネージャー** を開きます。該当するデバイスが一覧にある場合は、その **プロパティ** を開き、デバイス名と **デバイスの状態** を報告に含めてください。

問題が起きたら、アーキテクチャ、ビルドの種類、ビルドしたコミット、問題に至る手順を添えて [Issues](https://github.com/LiberNT/LiberNT/issues) で報告してください。ガイドやメモは [Wiki](https://github.com/LiberNT/LiberNT/wiki) にあり、[Discord](https://discord.gg/ETvp4kxHDZ) または [Matrix](https://matrix.to/#/#libernt:matrix.org) でチームに質問できます。

LiberNT は既定で、カーネルの診断ログを `%SystemRoot%\Logs` に保存します。`lastboot.log` が最新のログで、`prevboot.log` があればそれが 1 つ前のログです。読み取り専用メディアなどで LiberNT がこのディレクトリを作成または開けない場合、両方のファイルは代わりにブート ボリュームのルートに置かれます。その場合、ログを残すにはそのルートが書き込み可能である必要があります。

別の場所に保存するには、**設定 → システム → ブート ローダー** を開き、LiberNT のエントリを選んで **カーネル パラメーター** を編集します。ほかのパラメーターはそのままにして `DEBUGPORT` オプションを `DEBUGPORT=FILE:<path>` に設定し、再起動します。LiberNT がそのパスを開けない場合は、再試行したうえでブート ボリュームのルートに切り替えます。

ドライバーの読み込み結果を記録するには、**設定 → システム → ブート ローダー** を開き、LiberNT のエントリを選んで **ブート ログ** を有効にし、再起動します。ドライバーの一覧は `%SystemRoot%\ntbtlog.txt` にあります。
