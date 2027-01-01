# USB printer test

Use a disposable VM with QEMU usbredir support. The fixture emulates a USB 2.0
printer that accepts PDF. It records one continuous stream of bulk OUT bytes,
including any test markers. Use a fresh capture for each PDF you want to open.

Add these arguments to QEMU in a private directory on the host. If the VM
already has an xHCI controller, reuse its bus and omit the first line.

~~~sh
-device qemu-xhci,id=xhci \
-chardev socket,id=pr,path=printer.sock,server=on,wait=off \
-device usb-redir,chardev=pr,id=prdev,bus=xhci.0
~~~

After boot, attach from that directory with Python 3. The capture path must
be new. Run the host tests separately with `python3 test_printer.py`.

~~~sh
python3 printer.py printer.sock probe.bin
~~~

Run `usbprobe.exe` inside the guest as administrator. It targets only
`USB\VID_1209&PID_0001\LNTUSB001`. A healthy result is 4/4 for opening
the interface, checking the IEEE 1284 ID, reading ready status and writing
a 39-byte marker. Windows 11 uses the inbox USBPRINT driver. LiberNT uses a
WinUSB interface. This test compares observable behavior across those paths.

Stop the fixture with Ctrl+C, wait for removal, then start it again with a
fresh name such as `python3 printer.py printer.sock pages.pdf`. In LiberNT
run `usbsetup.exe` elevated after plug and play finishes. It creates a queue
for each attached supported printer advertising PDF in its command set.
Select the reported queue (typically **USB PDF Printer (USB001)**) in
Notepad and print all pages. After the job leaves the queue, stop the
fixture and inspect the output with `pdfinfo pages.pdf` or a PDF viewer.

Write `paper` to the host file `printer.state` to simulate paper out, or
`stall` to reject bulk writes. Write `ready` to restore normal operation.
The optional `--state PATH` chooses a separate state file. The fixture
doesn't interpret page data or emulate a physical print engine.

## Monochrome PCLm

Run a fresh guest for this case. Use the device ID option to exercise the
command set used by a PCLm printer. The USB descriptors remain those of the
test fixture. Skip usbprobe.exe here because it checks the default ID.

~~~sh
printf '%s' 'MFG:Test;MDL:Mono;CMD:ZJS,URF,PCLm,PJL;CLS:PRINTER;' > mono.id
python3 printer.py --device-id mono.id printer.sock pages.pclm
~~~

Run usbsetup.exe. Select **USB PCLm Printer (USB001)** in Notepad and
print all pages. Confirm that the queue empties. The capture begins with
`%PDF-1.3` and `%PCLm 1.0`. Use qpdf --check and a PCLm decoder to
check the document. If a printer advertises both PDF and PCLm the monitor
prefers direct PDF.

This converter accepts only the raster PDF layout from LiberNT Print to File
at 300 dpi. Jobs are buffered until the document is complete. Input and
output are each capped at 64 MiB, with at most 64 pages and 4200 pixels
per side. Arbitrary RAW files and generic PDFs cannot be converted.
The host test requires a captured LntFile document and zlib development files.

~~~sh
monitor=subsystems/win/win32k/printing/monitors/pclm
cc -I"$monitor" modules/rostests/apitests/winspool/usb/pclm_test.c "$monitor/pclm.c" -lz -o pclm_test
./pclm_test < pages.pdf > converted.pclm
cmp converted.pclm pages.pclm
~~~

For byte comparison, use identical content, page settings and zlib versions.

### HP PCLmS profile

When the printer advertises PCLm and `CID:HPLJPCLMSMV1;`, the monitor
adds a PCLmS job ticket for tray 1 and encodes 64-row grayscale bands
with RunLengthDecode at 600 dpi. The source remains 300 dpi, so samples
are repeated in each direction. This profile accepts single-size portrait
A4, Letter or Legal jobs. Test it in a fresh VM with the following identity.

~~~sh
printf '%s' 'MFG:Test;MDL:Mono;CMD:PCLm;CID:HPLJPCLMSMV1;' > ticket.id
python3 printer.py --device-id ticket.id printer.sock pages.pclms
~~~

Run the same Notepad test and compare against the host output.

~~~sh
./pclm_test --pclms < pages.pdf > converted.pclms
cmp converted.pclms pages.pclms
~~~

The registered host test `printing.pclm_edge` generates A4, Letter and Legal
pages with a black mark at the right edge. It decodes the 64- and 128-row
output strips and checks every row, including the final partial strip.

For fault injection, use `--fault paper` or `--fault stall` on the fixture.
The failed job must retain its error. Submit a second job to verify recovery
without replaying bytes from the first job. For a disconnect, pass both
`--fault disconnect` and `--recovery-capture next.pdf`.
