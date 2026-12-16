#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif.ing@outlook.com>
#
# Writes the second-stage MSI of an LLVMpipe release payload from its zip
# (sdk/tools/mesa_llvmpipe_payload.py): the system32 files, the licenses under
# Windows\3rdParty\mesa-llvmpipe. BasicRender owns the driver registration.
# The MSI is written by wixl and msibuild (msitools).

import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
import uuid
import zipfile
from pathlib import Path
from xml.sax.saxutils import quoteattr

MSI_ARCH = {
    "amd64": ("x64", "System64Folder", "yes", "x64;1033"),
    "arm64": ("x64", "System64Folder", "yes", "Arm64;1033"),
    "riscv64": ("x64", "System64Folder", "yes", "x64;1033"),
}
UPGRADE_NAMESPACE = uuid.UUID("9a4c2f7e-51d3-4b8a-8e16-7c0d3f5b2a91")
# wixl generated these IDs from the System64Folder key paths in packages
# that shipped mesa_llvmpipe.dll. Both D3D paths survive the ICD rename.
LEGACY_D3D_COMPONENTS = {
    "softgpud3d.dll": "F832594A-A0D2-5FE4-8862-7E6A78060C68",
    "softgpud3d12.dll": "F087950A-99E4-510D-AD7E-15C836AAB288",
}
DIRECTORIES = []


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def protect_drivers(output, drivers):
    if not drivers:
        return
    # Windows Installer cannot open the composite DrLocator key emitted by
    # msibuild CREATE TABLE. Import the standard table as an IDT instead.
    locator = [
        "Signature_\tParent\tPath\tDepth",
        "s72\tS72\tS255\tI2",
        "DrLocator\tSignature_\tParent\tPath",
    ]
    queries = [
        "CREATE TABLE `CompLocator` (`Signature_` CHAR(72) NOT NULL, `ComponentId` CHAR(38) NOT NULL, "
        "`Type` SHORT PRIMARY KEY `Signature_`)",
        "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('AppSearch', 50)",
    ]
    for name, (ident, guid) in drivers.items():
        found = name.split(".")[0] + "_found"
        owned = name.split(".")[0] + "_owned"
        locator.append(f"{found}\t\t[System64Folder]\t0")
        queries.extend([
            f"INSERT INTO `Signature` (`Signature`, `FileName`) VALUES ('{found}', '{name}')",
            f"INSERT INTO `AppSearch` (`Property`, `Signature_`) VALUES ('{found}', '{found}')",
            f"UPDATE `Component` SET `Condition` = 'NOT {found} OR {owned}' WHERE `Component` = '{ident}'",
        ])
        # Either component can establish ownership before RemoveExistingProducts.
        owners = {owned: guid}
        if name in LEGACY_D3D_COMPONENTS:
            owners[owned + "_legacy"] = LEGACY_D3D_COMPONENTS[name]
        for signature, component in owners.items():
            queries.extend([
                f"INSERT INTO `CompLocator` (`Signature_`, `ComponentId`, `Type`) "
                f"VALUES ('{signature}', '{{{component}}}', 1)",
                f"INSERT INTO `AppSearch` (`Property`, `Signature_`) VALUES ('{owned}', '{signature}')",
            ])
    with tempfile.TemporaryDirectory() as tmp:
        table = Path(tmp) / "DrLocator.idt"
        table.write_bytes(("\r\n".join(locator) + "\r\n").encode("ascii"))
        subprocess.run(["msibuild", str(output), "-i", str(table), "-q", *queries], check=True)


def directory_xml(root, path, prefix, win64, components, indent, drivers=None, arch=None):
    lines = []
    for entry in sorted(path.iterdir()):
        if entry.is_dir():
            DIRECTORIES.append(entry)
            ident = f"{prefix}d{len(DIRECTORIES)}"
            lines.append(f'{indent}<Directory Id="{ident}" Name={quoteattr(entry.name)}>')
            lines += directory_xml(root, entry, prefix, win64, components, indent + "  ")
            lines.append(f"{indent}</Directory>")
        else:
            ident = f"{prefix}{len(components)}"
            components.append(ident)
            guid = "*"
            if drivers is not None and entry.name in ("mesa_gallium.dll", "softgpud3d.dll", "softgpud3d12.dll"):
                guid = str(uuid.uuid5(UPGRADE_NAMESPACE, arch + "/" + entry.name)).upper()
                drivers[entry.name] = (ident, guid)
            lines.append(f'{indent}<Component Id="{ident}" Guid="{guid}" Win64="{win64}">'
                         f'<File Id="f{ident}" Source={quoteattr(entry.relative_to(root.parent).as_posix())} KeyPath="yes"/></Component>')
    return lines


def write_msi(stage, arch, release, version, output, work):
    wixl_arch, folder, win64, template = MSI_ARCH[arch]
    upgrade = str(uuid.uuid5(UPGRADE_NAMESPACE, arch)).upper()
    drivers = {}
    system_components = []
    system_lines = directory_xml(stage, stage / "system32", "s", win64, system_components, "        ", drivers, arch)
    license_components = []
    license_lines = directory_xml(stage, stage / "licenses", "l", win64, license_components, "            ")
    refs = "\n".join(f'      <ComponentRef Id="{c}"/>' for c in system_components + license_components)
    system_lines = "\n".join(system_lines)
    license_lines = "\n".join(license_lines)
    wxs = work / "llvmpipe.wxs"
    wxs.write_text(f'''<?xml version="1.0" encoding="utf-8"?>
<Wix xmlns="http://schemas.microsoft.com/wix/2006/wi">
  <Product Id="*" Name="LiberNT LLVMpipe {release}" Language="1033" Version="{version}"
           Manufacturer="LiberNT" UpgradeCode="{upgrade}">
    <Package InstallerVersion="500" Compressed="yes" InstallScope="perMachine"/>
    <MajorUpgrade DowngradeErrorMessage="A newer LiberNT LLVMpipe is already installed."/>
    <Media Id="1" Cabinet="llvmpipe.cab" EmbedCab="yes"/>
    <Directory Id="TARGETDIR" Name="SourceDir">
      <Directory Id="{folder}">
{system_lines}
      </Directory>
      <Directory Id="WindowsFolder">
        <Directory Id="ThirdParty" Name="3rdParty">
          <Directory Id="MesaLlvmpipe" Name="mesa-llvmpipe">
{license_lines}
          </Directory>
        </Directory>
      </Directory>
    </Directory>
    <Feature Id="LLVMpipe" Level="1">
{refs}
    </Feature>
  </Product>
</Wix>
''')
    subprocess.run(["wixl", "-a", wixl_arch, "-o", str(output), str(wxs)], check=True)
    protect_drivers(output, drivers)
    if arch == "arm64":
        subprocess.run(["msibuild", str(output), "-s", f"LiberNT LLVMpipe {release}", "LiberNT",
                        template, "{" + str(uuid.uuid4()).upper() + "}"], check=True)


def product_version(release):
    # Windows Installer compares only the first three version fields.
    upstream, revision = release.rsplit("-", 1)
    major, minor, patch = map(int, upstream.split("."))
    revision = int(revision)
    if not all(0 <= n <= 255 for n in (major, minor, patch, revision)):
        raise ValueError(f"Release does not fit an MSI product version: {release}")
    return f"{major}.{minor}.{patch * 256 + revision}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zip", required=True, type=Path, help="libernt-mesa-llvmpipe-<release>-<arch>.zip")
    parser.add_argument("--arch", required=True, choices=sorted(MSI_ARCH))
    parser.add_argument("--release", required=True, help="payload release, e.g. 26.2.2-1")
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()

    for tool in ("wixl", "msibuild"):
        if not shutil.which(tool):
            sys.exit(f"{tool} (msitools) is required")
    version = product_version(args.release)
    args.out.mkdir(parents=True, exist_ok=True)
    output = args.out / f"libernt-mesa-llvmpipe-{args.release}-{args.arch}.msi"
    with tempfile.TemporaryDirectory() as work:
        stage = Path(work) / "stage"
        with zipfile.ZipFile(args.zip) as archive:
            archive.extractall(stage)
        for required in ("system32/mesa_llvmpipe.dll", "system32/vulkan_lvp.dll", "system32/lvp_icd.json"):
            if not (stage / required).is_file():
                sys.exit(f"{args.zip} lacks {required}")
        icd = stage / "system32/mesa_gallium.dll"
        if icd.exists():
            sys.exit(f"{args.zip} contains two OpenGL ICDs")
        (stage / "system32/mesa_llvmpipe.dll").rename(icd)
        write_msi(stage, args.arch, args.release, version, output, Path(work))
    print(f"{sha256(output)}  {output.name}  {output.stat().st_size} bytes")


if __name__ == "__main__":
    main()
