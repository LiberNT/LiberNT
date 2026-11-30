# Crash reporting

The automatic LiberNTCrashReport service reads the previous boot's `prevboot.log`
on the system volume. Enable the kernel boot file log in the image used for
reporting. After authorizing submission, set the `Endpoint` REG_SZ value in
`HKLM\SYSTEM\CurrentControlSet\Services\LiberNTCrashReport\Parameters` to
the HTTPS URL ending in `/crash`. Restart the service or the machine. Without
that setting no reports are transmitted.

The report contains the recorded kernel build and revision, the current
firmware mode, and the stop code and module-relative offset. A PCI or USB model
ID is included when present devices whose service matches the faulting driver
name agree on a model. This is a candidate device. Full logs, dump memory and
absolute addresses are excluded. A crash without a persisted log cannot be
reported by this service.

Run `receiver.py` on a maintainer-controlled host behind an HTTPS reverse
proxy. Restrict access to enrolled clients at the proxy, for example to a
private VPN network, and apply request rate limits there. Set the following
environment variables on the receiver.

- `LIBERNT_CRASH_DATABASE` points to a persistent SQLite file.
- `LIBERNT_CRASH_REPOSITORY` names the destination as owner/repository.
- `LIBERNT_CRASH_GITHUB_TOKEN` is a server-side token with Issues write access.

Use one database for all instances publishing to a destination. The receiver
reserves each build/revision, stop code, module and offset before contacting
GitHub. Exact repeats are acknowledged without posting. Reports without a
module are stored for manual triage. Offsets can move across builds, so
cross-build grouping requires symbolization. After GitHub publication fails,
inspect rows with a NULL issue and search GitHub for their
`<!-- libernt-crash:<signature> -->` marker before attempting manual recovery.
An ambiguous timeout leaves the reservation in place to avoid duplicate issues.
