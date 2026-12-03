# Keyboard tray layout test

In a disposable English (United States) desktop session, configure both the US
and United Kingdom keyboards under English (United States). Keep US as the
default. Set `B806_CAPTURE` to a path for a new output file, then start
`kbswitch_test.exe` from that same console.

Use the keyboard tray menu to select US, then United Kingdom, then US again.
After each selection, press the physical Shift+2 in the same test window. Close
the window to finish the report. Run `python3 check.py REPORT` on the report.
The three character records must be U+0040,
U+0022, and U+0040. The first and last HKLs must match, and the middle HKL
must differ. The tray must show one entry for each configured keyboard. Restore
the original keyboard configuration after the run.
