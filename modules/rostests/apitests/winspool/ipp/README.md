# IPP format negotiation

Run `python3 /path/to/format_fixture.py` in an empty directory. The fixture
listens on loopback only. From a QEMU user-network guest configure a fresh
Internet Printing Port for each `ipp://10.0.2.2:28639/ipp/N` URI. Use the
LntFile driver and print the same one-page Letter document from Notepad
to each queue. Record query and Print-Job status in the server log.

| N | Advertised profile | Expected capture |
|---|---|---|
| 1 | PCLm, 600 dpi, RLE, 128 rows | PCLm with 128-row strips |
| 2 | Same plus PDF | Direct PDF 1.4 |
| 3 | PCLm, 600 dpi, RLE, 64 rows | PCLm with 64-row strips |
| 4 | PCLm, 300 dpi only | No Print-Job, no capture |
| 5 | PDF only | Direct PDF 1.4 |

Check each queue-N.bin with `qpdf --check` and render the page with
`pdftoppm` to verify the marker. The server checks MIME and framing,
rejects a PDF-filtered attribute query and refuses duplicate captures.
It does not emulate a job lifecycle or independently decode the image.

## Probe queue eligibility

Build the standalone probe with MinGW using
`x86_64-w64-mingw32-gcc -municode format_probe.c -o format_probe.exe -lwinspool`.
Start the fixture as above and run this command as an administrator in LiberNT.

```bat
format_probe.exe "Internet Printing Port" ipp://10.0.2.2:28639/ipp/ 1 2 3 4 5 6 7 8 9 10 11 12
```

The probe calls the LiberNT monitor's `IppMonProbeUri` command without adding
ports or printing. Each eligible queue must return a nonempty response.
Profile 10 sends the PCLm MIME value as a keyword and must return
`ERROR_UNSUPPORTED_TYPE`. Profile 11 appends a NUL and an extra byte to the
format attribute name and must return `ERROR_INVALID_DATA`.
Profile 12 sends the Letter media keyword as text on a PWG queue and must
return `ERROR_UNSUPPORTED_TYPE`.

## PWG Raster

The same fixture provides four additional profiles. Start each run in a
fresh directory. Check the log for operation 2, including rejected attempts.

| N | Advertised profile | Expected result |
|---|---|---|
| 6 | PWG only, sgray_8, 300 dpi | Letter, one-sided, grayscale PWG for a monochrome or unspecified job |
| 7 | Same plus PDF | Direct PDF |
| 8 | PWG only, 600 dpi | No Print-Job |
| 9 | PWG only, black_1 | No Print-Job |

From the repository root on a host with zlib, libcups development headers
and Python 3, build outside the checkout. The CUPS decoder is test-only.

```sh
monitor=$PWD/subsystems/win/printing/monitors/pclm
tests=$PWD/modules/rostests/apitests/winspool/ipp
work=$(mktemp -d)
cd "$work"
cc -O2 -Wall -Wextra -Werror -I"$monitor" "$tests/pwg_test.c" \
  "$monitor/pclm.c" "$monitor/pwg.c" -lz -o pwg_test
cc -O2 -Wall -Wextra -Werror "$tests/pwg_decode.c" -lcups -o pwg_decode
python3 "$tests/test_pwg.py" -v
```

The tests generate asymmetric RGB pages using the fixed LntFile PDF layout.
They compare every decoded byte, including final rows, after portrait and
landscape placement, grayscale conversion and duplex back-side transforms.
They also check unsupported channels and media, oversized dimensions,
mixed sheets, invalid transforms and truncated input and output.

For an independent IPP peer, run this in the same directory.

```sh
mkdir spool
ippeveprinter -r off -n localhost -p 28640 -k -d "$work/spool" \
  -2 -s 10,5 -f image/pwg-raster -v LiberNT-PWG
```

Verify that Get-Printer-Attributes includes 300 dpi in the PWG resolution
list, Letter in media-supported and srgb_8 in the document types. From the
guest create a port for `ipp://10.0.2.2:28640/ipp/print` and use LiberNT Print
to File. Print a short marker and a second document with 150 short numbered
lines from Notepad. Check for a single successful Print-Job per document,
an empty guest queue and no missing or duplicated lines.

```sh
for job in spool/*.pwg
do
    ./pwg_decode < "$job" > "$job.pixels" || exit 1
done
```

The decoder reports width, height, component count, duplex, tumble, X/Y
transforms and media per page on stderr. Raw stdout has exactly width ×
height × component count bytes per page. Use a P5 or P6 header to inspect
individual grayscale or RGB pages. For a host control, convert a captured
LntFile job with `./pwg_test 7 1 0 0 < input.pdf > control.pwg` and send it
with `ipptool -tv -f control.pwg ipp://localhost:28640/ipp/print print-job.test`.

The current profile accepts only 300 dpi A4, Letter and Legal LntFile
raster jobs, up to 64 pages with 64 MiB limits on each input and output.
Duplex requires a matching sides-supported keyword and a known sheet-back
transform. A queue that already accepts PDF keeps the direct PDF path.

To exercise the back-side transform against that emulator, confirm that it
reports rotated sheet backs and two-sided-long-edge support. Use three
Letter pages and compare the captured bytes with the submitted file.

```sh
./pwg_test 7 3 1 2 < three-pages.pdf > duplex.pwg
ipptool -tv -f duplex.pwg ipp://localhost:28640/ipp/print "$tests/pwg-duplex.test"
./pwg_decode < duplex.pwg > /dev/null
```

Expect X/Y transforms of (1, 1), (-1, -1), (1, 1). This host probe exercises
the codec and IPP peer independently of the printer driver's settings UI.

For profile 6, set the queue default when calling AddPrinterW. Pass a
DEVMODEW through PRINTER_INFO_2W.pDevMode with DM_COLOR in dmFields and
dmColor set to DMCOLOR_MONOCHROME. Use Letter, portrait and 300 dpi.
The LntFile color default requests color explicitly. With that default
the same grayscale-only queue must reject the job before Print-Job.
Use a fresh guest or queue for the positive run after this negative test.

### PDF submission failure and recovery

Start `format_fixture.py` in an empty directory with `--submission-fault reject`
or `--submission-fault drop-ack`. Both modes leave capability queries for
`/ipp/5` working. `reject` returns IPP client-error-document-format-not-supported
for the first Print-Job. `drop-ack` saves the first complete document to
`accepted-without-reply.bin` and closes the connection before replying.

From a standard account send two different known RAW PDFs to that queue.
On the first submission wait for the spooler to report an error, then cancel
the failed job and submit the second PDF. Require exactly two Print-Job
requests, with their SHA-256 values in order. The second PDF must match
`queue-5.bin` byte for byte. The first PDF must match
`accepted-without-reply.bin` in the lost-response case. The rejection case
must produce no such capture.
