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
