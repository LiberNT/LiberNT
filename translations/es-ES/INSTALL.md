# Instalar LiberNT

> [English](../../INSTALL.md) | [中文](../zh-CN/INSTALL.md) | [Français](../fr-FR/INSTALL.md) | **Español** | [日本語](../ja-JP/INSTALL.md) | [العربية](../ar-MA/INSTALL.md) | [Українська](../uk-UA/INSTALL.md)

## Compilar las imágenes

Prepara el entorno de compilación y configura una compilación como se describe en [Compilar LiberNT por tu cuenta](README.md#compilar-libernt-por-tu-cuenta). Después compila la imagen que necesites desde la carpeta de salida, por ejemplo `output-Clang-amd64-debug`:

| Comando | Crea | Sirve para |
|---|---|---|
| `ninja liberntiso` | `LiberNT.iso` | Ejecutar LiberNT desde una imagen de CD, o iniciar desde ella la instalación de LiberNT e instalar LiberNT en un disco. |
| `ninja liberntimg` | `LiberNT.img` | Arrancar un disco con LiberNT ya instalado. Arranca con UEFI o BIOS. |
| `ninja liberntvhd` | `LiberNT.vhd`, `LiberNT.vhdx` | Usar el mismo disco preinstalado en máquinas virtuales: el VHD en VirtualBox y en Hyper-V de generación 1, el VHDX en Hyper-V de generación 2, que no acepta discos VHD. |

Cada destino compila primero todo lo que necesita, y los archivos se escriben en la carpeta de salida.

## Instalar desde el CD de instalación

Arranca `LiberNT.iso` en una máquina virtual o en un PC y sigue las instrucciones de la instalación de LiberNT. La instalación muestra las unidades igual que el instalador de Windows, y puede crear, eliminar, formatear, reducir y ampliar particiones. Instala LiberNT en NTFS y crea la partición del sistema EFI que necesita.

En una máquina virtual EFI que tenga conectado un disco instalado, monta `LiberNT.iso` como DVD virtual y elige el DVD en el gestor de arranque del firmware. El ajuste **Boot Device Order** de VirtualBox solo se aplica a los invitados BIOS. [Ajustes de la placa base de VirtualBox](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/working-with-vms.html#settings-motherboard)

## Usar el disco preinstalado

`LiberNT.img` no necesita instalación. Inícialo en una máquina virtual como QEMU, o escríbelo en una unidad USB o una tarjeta SD y arranca el equipo desde ella. Usa `LiberNT.vhd` en las máquinas virtuales que aceptan discos VHD, y `LiberNT.vhdx` en las máquinas virtuales Hyper-V de generación 2, con el arranque seguro desactivado.

Con GRUB, presenta `LiberNT.img` como un dispositivo de disco. El comando `loopback` de GRUB puede leer el cargador EFI que hay dentro de la imagen, pero después del traspaso FreeLoader necesita acceder a la configuración de arranque y a la partición del sistema de la imagen. [Arranque loopback de GRUB](https://www.gnu.org/software/grub/manual/grub/html_node/Loopback-booting.html)

El disco preinstalado también incluye la instalación de LiberNT. Ejecuta `C:\<arquitectura>\libernt.exe`, por ejemplo `C:\arm64\libernt.exe`, para instalar LiberNT en otro disco desde el sistema en ejecución.

## Ayuda

Si el problema es de hardware o de un controlador, abre el **Administrador de dispositivos** desde el **Panel de control**. Si el dispositivo afectado aparece en la lista, abre sus **Propiedades** e incluye en tu informe el nombre del dispositivo y su **Estado del dispositivo**.

Si algo sale mal, infórmalo en [Issues](https://github.com/LiberNT/LiberNT/issues) con la arquitectura, el tipo de compilación, el commit que compilaste y los pasos que llevan al problema. Las guías y notas están en la [Wiki](https://github.com/LiberNT/LiberNT/wiki), y puedes preguntar al equipo en [Discord](https://discord.gg/ETvp4kxHDZ) o en [Matrix](https://matrix.to/#/#libernt:matrix.org).

De forma predeterminada, LiberNT guarda los registros de diagnóstico del kernel en `%SystemRoot%\Logs`. `lastboot.log` es el registro más reciente y `prevboot.log` el anterior, si existe. Si LiberNT no puede crear ni abrir esa carpeta, por ejemplo en un medio de solo lectura, ambos archivos se quedan en la raíz del volumen de arranque, y esa raíz tiene que admitir escritura para que el registro se conserve.

Para guardarlos en otro lugar, abre **Settings → System → Boot loader**, selecciona la entrada de LiberNT y edita **Kernel parameters**. Establece la opción `DEBUGPORT` en `DEBUGPORT=FILE:<path>`, sin quitar los demás parámetros, y reinicia. Si LiberNT no puede abrir esa ruta, lo vuelve a intentar antes de recurrir a la raíz del volumen de arranque.

Para registrar el resultado de la carga de controladores, abre **Settings → System → Boot loader**, selecciona la entrada de LiberNT, activa **Boot log** y reinicia. La lista de controladores está en `%SystemRoot%\ntbtlog.txt`.
