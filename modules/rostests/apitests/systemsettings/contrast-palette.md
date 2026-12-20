# Contrast palette regression

Run this on a disposable interactive desktop. Start with contrast themes set
to None. Open a command prompt and take three read-only snapshots by starting
a fresh probe process at each step.

```bat
echo PALETTE_PHASE=before>capture.txt
contrast_palette_probe.exe >>capture.txt
echo PALETTE_END=before>>capture.txt
```

In Settings, select and apply Night sky on Windows or High Contrast Black on
LiberNT. After the UI has changed, run:

```bat
echo PALETTE_PHASE=active>>capture.txt
contrast_palette_probe.exe >>capture.txt
echo PALETTE_END=active>>capture.txt
```

Select and apply None. After the UI has changed, run:

```bat
echo PALETTE_PHASE=restored>>capture.txt
contrast_palette_probe.exe >>capture.txt
echo PALETTE_END=restored>>capture.txt
```

Run `python3 check-contrast-palette.py capture.txt`. The check requires the
contrast flag to go off, on and off, both live and saved colors to change
while active, and all 31 live colors and saved values to match their own
initial values after selecting None. It assumes the original palette has
readable registry values for all 31 colors.
