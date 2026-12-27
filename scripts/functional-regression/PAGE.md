# One browser navigation

Use the installed x64 LiberNT browser at %ProgramFiles%\Internet Explorer\iexplore.exe in a disposable session. The probe controls one process and requires its visible LiberNTWebBrowser window, a response to WM_NULL, a close request and an exit status of zero. The only successful output is PAGE PASS. A failure gives a stage and a code. The code for an early exit is the child's process status.

- Deterministic local test. Run page.exe D:\fixtures\page.htm with the actual absolute drive path of the bundled file. The browser must read the HTML title LNT-Local-7421. Keep that marker out of the filename. The helper waits up to 30 seconds for the title.
- Optional external check. Run page.exe --youtube in a separate network-enabled test VM. This requests the public YouTube homepage once. It requires the page title YouTube and the browser address box at the HTTPS www.youtube.com root. The helper waits up to 75 seconds. A URL shown as a title, a redirect to a consent page or a browser error by itself cannot pass. A network outage, captive portal, localization or site change may fail this check on an otherwise healthy system. Keep the result separate from the repeatable local baseline.

Allow an additional 10 seconds for startup and cleanup on the guest and a separate host deadline for a hung VM. Neither check establishes JavaScript execution, rendered content, sign-in, video playback or audio. The check targets LiberNT's own browser. On current Windows, iexplore.exe may hand off to a different application. Run the probe under LiberNT.

The implementation follows [browser startup and page title handling](https://github.com/LiberNT/LiberNT/blob/master/base/applications/iexplore/main.c) and [local path normalization](https://github.com/LiberNT/LiberNT/blob/master/base/applications/iexplore/browser.c). Cross-compiled for x64.
