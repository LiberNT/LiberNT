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
