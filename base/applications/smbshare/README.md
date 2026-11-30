# SMB Share

This optional Explorer namespace extension browses disk shares on SMB 2/3 servers. With the extension installed, enter `\\FILESERVER` in the standard Explorer address bar, sign in, and select a share. Explorer uses the same live authenticated connection to enumerate the server and open its shares. You can browse directories, copy files to local folders, and paste local files into a share where your account has write access.

To upload, copy one or more local files, open the destination SMB folder, and press **Ctrl+V**. Explorer publishes each file after the transfer finishes and preserves files already present at the destination. If a file fails to upload, any earlier files from the batch remain on the share. Copying whole folders and moving files are outside this feature.

Use a resolvable server name or its address. The extension requires SMB signing and uses NTLM with credentials entered in its dialog. It does not save passwords. Closing the connection may require signing in again. The extension is scoped to Explorer and does not provide a filesystem redirector or mapped drives.

## Build and register

Use CMake 3.31, Ninja, and a Windows C/C++ toolchain matching Explorer's architecture. From this directory, run:

```cmd
git clone --branch libsmb2-7.0.0 --depth 1 https://github.com/sahlberg/libsmb2.git
cmake -S . -B build -G Ninja
cmake --build build --target smb-share smb-explorer
```

The libsmb2 revision used for testing is `62a861a043fadb69ee375464efb17e94099f8f76`. Use `-DSMB2_SOURCE_DIR=...` for an existing checkout. The binaries are in `build/bin`. [The dynamically linked protocol library has its own licensing and source distribution.](https://github.com/sahlberg/libsmb2/tree/libsmb2-7.0.0)

Keep `smb-explorer.dll` and `libsmb2.dll` together in a permanent folder. On the LiberNT build that includes the Explorer address-bar change, register the extension as the account that will use it:

```cmd
regsvr32 "%CD%\smb-explorer.dll"
```

To remove it, close the Explorer windows using the extension and run `regsvr32 /u "%CD%\smb-explorer.dll"` from the same folder.

The optional `smb-share.exe` client can list, download, and upload files. Run it with `--help` for usage. To open a known share in Explorer, use `smb-share explore FILESERVER Shared "FILESERVER\alice"`. This command saves the target and optional account name for the current user. Use `smb-share --encrypt explore` to require SMB 3 encryption for that share.

## Verify in Explorer

Use an account with access to two disk shares on a test SMB server, each with a known file. Start with a fresh Explorer process.

1. Open `\\FILESERVER` in Explorer. Cancel the sign-in. Open the address again and confirm it offers sign-in again.
2. Sign in once, open one share, go back, and open the other share. Confirm the two share listings match the server and the second share does not prompt again.
3. Copy a file from the first share, browse to the second share, and paste the file into a local folder. Compare the local file against the server's fixture byte for byte.
4. Confirm a local path still opens in the same Explorer window. Repeat with the add-on unregistered to verify that local navigation does not depend on it.
5. Copy two local files to a writable SMB subfolder with **Ctrl+V**. Confirm the files appear without another sign-in and match the local files byte for byte.
6. Paste a changed file with the same name and confirm the existing remote file keeps its contents. Repeat on a share where the user has read-only access and confirm Explorer reports the failure.
