"""
PROJECT:     ReactOS tools
LICENSE:     MIT (https://spdx.org/licenses/MIT)
PURPOSE:     Script to update caroots.inf with the latest CA root certificates from Mozilla NSS
             and the code signing roots of the Microsoft Trusted Root Program
COPYRIGHT:   Copyright 2025 Mark Jansen <mark.jansen@reactos.org>
"""

from enum import Enum
from pathlib import Path
import argparse
import base64
import csv
import hashlib
import io
import re
import struct
import urllib.request
import zlib
from datetime import datetime
from dataclasses import dataclass, field

# Additional sources:
# https://hg.mozilla.org/releases/mozilla-release/raw-file/default/security/nss/lib/ckfw/builtins/certdata.txt
# https://hg.mozilla.org/projects/nss/raw-file/tip/lib/ckfw/builtins/certdata.txt


REPO_ROOT = Path(__file__).resolve().parent.parent.parent
CAROOTS_INF = REPO_ROOT / "image" / "data" / "caroots.inf"
DEFAULT_DOWNLOAD_URL = "https://hg.mozilla.org/mozilla-central/raw-file/default/security/nss/lib/ckfw/builtins/certdata.txt"
DEFAULT_CODESIGN_URL = "https://ccadb.my.salesforce-sites.com/microsoft/IncludedRootsPEMTxtForMSFT?MicrosoftEKUs=Code%20Signing"
DEFAULT_MSFT_REPORT_URL = "https://ccadb.my.salesforce-sites.com/microsoft/IncludedCACertificateReportForMSFTCSV"
DEFAULT_AUTHROOT_URL = "http://ctldl.windowsupdate.com/msdownload/update/v3/static/trustedr/en/authrootstl.cab"
DEFAULT_ROOT_CERT_URL = "http://ctldl.windowsupdate.com/msdownload/update/v3/static/trustedr/en/{fingerprint}.crt"
CERT_NOT_BEFORE_FILETIME_PROP_ID = 126
CERT_NOT_BEFORE_ENHKEY_USAGE_PROP_ID = 127
AUTHROOT_PROPERTY_OID = "1.3.6.1.4.1.311.10.11."
REQUIRED_ROOTS_SOURCE = "https://support.microsoft.com/kb/293781"
# Roots Windows 10 and later always carry (Microsoft KB 293781) that crypt32 does not build in,
# as SHA-1 fingerprint and the serial number the article gives.
REQUIRED_ROOTS = [
    ("245C97DF7514E7CF2DF8BE72AE957B9E04741E85", "01"),
    ("18F7C1FCC3090203FD5BAA2F861A754976C8DD25", "4A19D2388C82591CA55D735F155DDCA3"),
    ("BE36A4562FB2EE05DBB3D32323ADF445084ED656", "00"),
    ("92B46C76E13054E104F230517E6E504D43AB10B5", "0F6B552F9EBF907B0F6629A9BDF4D8CE"),
    ("06F1AA330B927B753A40E68CDF22E34BCBEF3352", "14982666DC7CCD8F4053677BB999EC85"),
    ("31F9FC8BA3805986B721EA7295C65B3A44534274", "153875E1647ED1B047B4EFAF41128245"),
    ("0119E81BE9A14CD8E22F40AC118C687ECBA3F4D8", "2FD67A432293329045E953343EE27466"),
]

# Serialized property identifiers of the registry blob format, as observed in the
# certificate stores of a Windows 11 installation: the SHA-1 hash of the object,
# then the object itself as a certificate, CRL or CTL.
CERT_HASH_PROP_ID = 3
CERT_CERT_PROP_ID = 32
CERT_CRL_PROP_ID = 33

# Certificates and CRLs Windows ships in the intermediate certification authorities
# (CA) store of a fresh installation.  Windows 11 black-box observation of the local
# machine store (HKLM\SOFTWARE\Microsoft\SystemCertificates\CA): the certificates are
# the legacy VeriSign and Microsoft intermediates that have shipped in the box since
# the NT4 era, and the CRL expired in 2004, so none of them can be a runtime download
# and all of them are install-time state.  They are public CA certificates, static by
# now, so there is no download source to update them from.
WINDOWS_INBOX_CA_CERTIFICATES = {
    "Root Agency": (
        "MIIByjCCAXSgAwIBAgIQBjdsAKoAZIoRz7jUqlw19DANBgkqhkiG9w0BAQQFADAWMRQwEgYDVQQD"
        "EwtSb290IEFnZW5jeTAeFw05NjA1MjgyMjAyNTlaFw0zOTEyMzEyMzU5NTlaMBYxFDASBgNVBAMT"
        "C1Jvb3QgQWdlbmN5MFswDQYJKoZIhvcNAQEBBQADSgAwRwJAgVUiuYqkb+3W59lmD1W8183VvE5A"
        "AiGisfeHMIVe0vJEudybdbb7Rl9Ctp0jNgveVA/NvR+ZKhBYEctAy7WnQQIDAQABo4GeMIGbMFAG"
        "A1UEAwRJE0dGb3IgVGVzdGluZyBQdXJwb3NlcyBPbmx5IFNhbXBsZSBTb2Z0d2FyZSBQdWJsaXNo"
        "aW5nIENyZWRlbnRpYWxzIEFnZW5jeTBHBgNVHQEEQDA+gBAS5AktBh0dTwCNYSHcFmRjoRgwFjEU"
        "MBIGA1UEAxMLUm9vdCBBZ2VuY3mCEAY3bACqAGSKEc+41KpcNfQwDQYJKoZIhvcNAQEEBQADQQAt"
        "Lj57iUKJP6ghF/rw9cOV22JpW8ncwbP68MRvb2SavecbJWhyg2e9VrCNAb0q98xLvYeluocgTEIR"
        "Qa0QFzuM"
    ),
    "VeriSign International Server CA - Class 3": (
        "MIIDgzCCAuygAwIBAgIQRvzrurTQLw+SYJgjP5MHjzANBgkqhkiG9w0BAQUFADBfMQswCQYDVQQG"
        "EwJVUzEXMBUGA1UEChMOVmVyaVNpZ24sIEluYy4xNzA1BgNVBAsTLkNsYXNzIDMgUHVibGljIFBy"
        "aW1hcnkgQ2VydGlmaWNhdGlvbiBBdXRob3JpdHkwHhcNOTcwNDE3MDAwMDAwWhcNMTYxMDI0MjM1"
        "OTU5WjCBujEfMB0GA1UEChMWVmVyaVNpZ24gVHJ1c3QgTmV0d29yazEXMBUGA1UECxMOVmVyaVNp"
        "Z24sIEluYy4xMzAxBgNVBAsTKlZlcmlTaWduIEludGVybmF0aW9uYWwgU2VydmVyIENBIC0gQ2xh"
        "c3MgMzFJMEcGA1UECxNAd3d3LnZlcmlzaWduLmNvbS9DUFMgSW5jb3JwLmJ5IFJlZi4gTElBQklM"
        "SVRZIExURC4oYyk5NyBWZXJpU2lnbjCBnzANBgkqhkiG9w0BAQEFAAOBjQAwgYkCgYEA2IKA6NYZ"
        "An0fhRg5JaJlK+G/1AXTvOY2O6rwTGxbtueqPHNFVbLxveqXQu2aNAoV1Klc9UAl3dkHwTKydWzE"
        "yruj/lYncUOqY/UwPpMo5frxCTvzt01OOfdcSVq4wR3Tsor+cDCVQsv+K1GLWjw6+SJPkLICp1Oc"
        "TzTnqwSye28CAwEAAaOB4zCB4DAPBgNVHRMECDAGAQH/AgEAMEQGA1UdIAQ9MDswOQYLYIZIAYb4"
        "RQEHAQEwKjAoBggrBgEFBQcCARYcaHR0cHM6Ly93d3cudmVyaXNpZ24uY29tL0NQUzA0BgNVHSUE"
        "LTArBggrBgEFBQcDAQYIKwYBBQUHAwIGCWCGSAGG+EIEAQYKYIZIAYb4RQEIATALBgNVHQ8EBAMC"
        "AQYwEQYJYIZIAYb4QgEBBAQDAgEGMDEGA1UdHwQqMCgwJqAkoCKGIGh0dHA6Ly9jcmwudmVyaXNp"
        "Z24uY29tL3BjYTMuY3JsMA0GCSqGSIb3DQEBBQUAA4GBAECOSZeWinPdjk3vPmG3yqBirfQOCrt1"
        "PeJu2CzHv/S5jDabyqLQnHJGOfamggNlEcS8vy2m9dk7CrWY+rN4uR7yK0xi1f2yeh3fM/1z+aXY"
        "LYwq6tH8sCi26UlIE0uDihtIeyT3ON5vQVS4q1drBt/HotSp9vE2YoCI8ot11oBx"
    ),
    "Microsoft Windows Hardware Compatibility": (
        "MIIEDzCCAvegAwIBAgIKGYsR0T+aj/5poDANBgkqhkiG9w0BAQQFADBwMSswKQYDVQQLEyJDb3B5"
        "cmlnaHQgKGMpIDE5OTcgTWljcm9zb2Z0IENvcnAuMR4wHAYDVQQLExVNaWNyb3NvZnQgQ29ycG9y"
        "YXRpb24xITAfBgNVBAMTGE1pY3Jvc29mdCBSb290IEF1dGhvcml0eTAeFw05NzEwMDEwNzAwMDBa"
        "Fw0wMjEyMzEwNzAwMDBaMIHDMSswKQYDVQQLEyJDb3B5cmlnaHQgKGMpIDE5OTcgTWljcm9zb2Z0"
        "IENvcnAuMUEwPwYDVQQLEzhNaWNyb3NvZnQgV2luZG93cyBIYXJkd2FyZSBDb21wYXRpYmlsaXR5"
        "IEludGVybWVkaWF0ZSBDQTEeMBwGA1UECxMVTWljcm9zb2Z0IENvcnBvcmF0aW9uMTEwLwYDVQQD"
        "EyhNaWNyb3NvZnQgV2luZG93cyBIYXJkd2FyZSBDb21wYXRpYmlsaXR5MIGfMA0GCSqGSIb3DQEB"
        "AQUAA4GNADCBiQKBgQDgThAOuKfvIcpgWtyfHj6Dd1opLvlO5Qhd3uHPCcAfRLcHqEukIjA7GQaD"
        "7vOsJ3iuytZAK855AeGdVos2crFjkF+gssBmpknFPPomomLD07XMYRVM8j+050UIQ4l/ao3VZvvX"
        "/2QAxBH9LKMLdbD75awmZaOB5mZJPR1zeptx1wIDAQABo4HaMIHXMA8GA1UdEwEB/wQFMAMBAf8w"
        "HwYDVR0lBBgwFgYIKwYBBQUHAwMGCisGAQQBgjcKAwUwgaIGA1UdAQSBmjCBl4AQW9Bw72lyniNR"
        "fhSyTY7/y6FyMHAxKzApBgNVBAsTIkNvcHlyaWdodCAoYykgMTk5NyBNaWNyb3NvZnQgQ29ycC4x"
        "HjAcBgNVBAsTFU1pY3Jvc29mdCBDb3Jwb3JhdGlvbjEhMB8GA1UEAxMYTWljcm9zb2Z0IFJvb3Qg"
        "QXV0aG9yaXR5gg8AwQCLPDyIEdE+9mPs30AwDQYJKoZIhvcNAQEEBQADggEBABbYWHaDYIvoSVgs"
        "BQtkTUCtLU3C/F99ljzQr7lUUigo1WVej3EOswgOFQnJ1ZLMJBFEJC1R369UREt71nHU1zo1fNGG"
        "tAXcpwl0mLIbFm05p0RqrXnqos3/Wypj0YSEIquYxodiYhtTlhVgRzFXHuABYa0278UtCrTQGFPz"
        "Vpy0t7cFBDOtKSeTUQcMnr6A/xW8JsdB82ziwuqvtK5eCLuoyVtQm0oIQwzO3P+7KqeBb1+svHUo"
        "6jY+vAqURQtczbXjnyOMtQeBPVl4UUY5vKf2bRcDf+5Smjm8CfLSuqjXlQXrRlJUcY7ofs2abudK"
        "86RJ8MrGlaVRYFW9dB7LLAE="
    ),
}
WINDOWS_INBOX_CA_CRLS = {
    "VeriSign Commercial Software Publishers CA": (
        "MIIBsTCCARoCAQEwDQYJKoZIhvcNAQECBQAwYTERMA8GA1UEBxMISW50ZXJuZXQxFzAVBgNVBAoT"
        "DlZlcmlTaWduLCBJbmMuMTMwMQYDVQQLEypWZXJpU2lnbiBDb21tZXJjaWFsIFNvZnR3YXJlIFB1"
        "Ymxpc2hlcnMgQ0EXDTAxMDMyNDAwMDAwMFoXDTA0MDEwNzIzNTk1OVowaTAhAhAbUZD3NyQ5nJJU"
        "zUJGN5lqFw0wMTAxMzAwMDAxMjRaMCECEHUOQP+X8Eft9VbHCE6xq/0XDTAxMDEzMTAwMDA0OVow"
        "IQIQd+ZaQ1mTXV96dYAaza3CIhcNMDAwODMxMDAwMDU2WqAaMBgwCQYDVR0TBAIwADALBgNVHQ8E"
        "BAMCBaAwDQYJKoZIhvcNAQECBQADgYEAGCzo/BZtkUo9iFRIXbgRv2S7+dpZGd0OZavADPpnfiEe"
        "gw7Pm4mKzwxLwTmd52qsRnRqkWIiDcQIvfUKkH8GIT1+p6pezSIV5gx1jm6t8YTkIrQwb/tkj9eA"
        "Q/UZGGYdcqPjlIIoUqAGTrHIkgyXvhUHq3rJ6ghnQ01RYzucnM0="
    ),
}
CAROOTS_HEADER = """; Auto-generated caroots.inf
; Do not edit manually.
; Source: {source_url}
; Code signing source: {codesign_url}
; Code signing roots with a NotBefore cut-off: {notbefore_url}, properties from {authroot_url}
; Roots required by Windows: {required_url}
; Generated on: {date}
; Number of trusted root certificates: {cert_count}
; Generated by sdk/tools/update_caroots.py

[Version]
Signature = "$Windows NT$"

[AddReg]

"""

CERTIFICATE_HEADER = """; "{cert_name}" ({cert_size} bytes)
HKLM,"SOFTWARE\\Microsoft\\SystemCertificates\\{store}\\Certificates\\{fingerprint_sha1}","Blob",0x00000001,\\
{properties}    0x20,0x00,0x00,0x00,\\
    0x01,0x00,0x00,0x00,\\
    {cert_size_hex},\\
{data}
"""


@dataclass
class Certificate:
    name: str
    fingerprint_sha1: str
    data: bytes
    properties: list[tuple[int, bytes]] = field(default_factory=list)
    store: str = "AuthRoot"


def hex_lines(data: bytes, last: bool) -> list[str]:
    hex_bytes = [f"0x{b:02X}" for b in data]
    lines = []
    for i in range(0, len(hex_bytes), 16):
        line = ",".join(hex_bytes[i : i + 16])
        if not last or i + 16 < len(hex_bytes):
            line += ",\\"
        lines.append("    " + line)
    return lines


def format_property(prop_id: int, value: bytes) -> str:
    header = struct.pack("<III", prop_id, 1, len(value))
    return "\n".join(hex_lines(header, False) + hex_lines(value, False)) + "\n"


def format_certificate(cert: Certificate) -> str:
    # Format the data as comma-separated hex bytes, 16 bytes per line
    hex_bytes = [f"0x{b:02X}" for b in cert.data]
    lines = []
    for i in range(0, len(hex_bytes), 16):
        line = ",".join(hex_bytes[i : i + 16])
        if i + 16 < len(hex_bytes):
            line += ",\\"
        lines.append("    " + line)

    cert_size = len(cert.data)
    cert_size_hex = ",".join(f"0x{b:02X}" for b in cert_size.to_bytes(4, byteorder="little"))

    return CERTIFICATE_HEADER.format(
        cert_name=cert.name,
        fingerprint_sha1=cert.fingerprint_sha1,
        store=cert.store,
        properties="".join(format_property(prop_id, value) for prop_id, value in cert.properties),
        cert_size=cert_size,
        cert_size_hex=cert_size_hex,
        data="\n".join(lines),
    )


CRL_HEADER = """; "{crl_name}" CRL ({crl_size} bytes)
HKLM,"SOFTWARE\\Microsoft\\SystemCertificates\\CA\\CRLs\\{fingerprint_sha1}","Blob",0x00000001,\\
{properties}    0x21,0x00,0x00,0x00,\\
    0x01,0x00,0x00,0x00,\\
    {crl_size_hex},\\
{data}
"""


def format_crl(name: str, data: bytes) -> str:
    """Format one CRL registry blob value: the CRL's SHA-1 hash property, then the CRL."""
    fingerprint = hashlib.sha1(data).hexdigest().upper()
    size_hex = ",".join(f"0x{b:02X}" for b in len(data).to_bytes(4, byteorder="little"))
    hash_header = struct.pack("<III", CERT_HASH_PROP_ID, 1, 20)
    properties = "\n".join(hex_lines(hash_header, False) + hex_lines(hashlib.sha1(data).digest(), False)) + "\n"
    hex_bytes = [f"0x{b:02X}" for b in data]
    lines = []
    for i in range(0, len(hex_bytes), 16):
        line = ",".join(hex_bytes[i : i + 16])
        if i + 16 < len(hex_bytes):
            line += ",\\"
        lines.append("    " + line)
    return CRL_HEADER.format(
        crl_name=name,
        fingerprint_sha1=fingerprint,
        properties=properties,
        crl_size=len(data),
        crl_size_hex=size_hex,
        data="\n".join(lines),
    )


def windows_inbox_ca_entries() -> list[str]:
    """INF entries of the certificates and CRLs Windows ships in the CA store, see
    WINDOWS_INBOX_CA_CERTIFICATES.  Certificates carry only their certificate property,
    like the root certificates do; CRLs also carry their SHA-1 hash property, matching
    the blobs observed in the Windows 11 store."""
    entries = []
    for name, b64 in WINDOWS_INBOX_CA_CERTIFICATES.items():
        cert = Certificate(
            name=name,
            fingerprint_sha1=hashlib.sha1(base64.b64decode(b64)).hexdigest().upper(),
            data=base64.b64decode(b64),
            store="CA",
        )
        entries.append(format_certificate(cert))
    for name, b64 in WINDOWS_INBOX_CA_CRLS.items():
        entries.append(format_crl(name, base64.b64decode(b64)))
    return entries


class CurrentBlock(Enum):
    Begin = 0
    Certificate = 1
    Trust = 2


def parse_certificates2(certdata: str) -> list[Certificate]:
    cert = None
    result = []
    temp_value = None
    block = CurrentBlock.Begin

    for line in certdata.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue

        if line == "CKA_CLASS CK_OBJECT_CLASS CKO_NSS_TRUST":
            block = CurrentBlock.Trust
            continue
        elif line == "CKA_CLASS CK_OBJECT_CLASS CKO_CERTIFICATE":
            block = CurrentBlock.Certificate
            continue
        elif line.startswith("CKA_LABEL"):
            _, name, _ = line.split('"')
            if block == CurrentBlock.Certificate:
                cert = Certificate(name=name, fingerprint_sha1="", data=b"")
            elif block == CurrentBlock.Trust:
                assert cert is not None, line
                assert name == cert.name
            else:
                pass
        elif line == "CKA_VALUE MULTILINE_OCTAL":
            assert cert is not None
            temp_value = []
            assert cert.data == b""
            assert cert.fingerprint_sha1 == ""
        elif line == "CKA_CERT_SHA1_HASH MULTILINE_OCTAL":
            assert cert is not None
            temp_value = []
            assert cert.data != b""
            assert cert.fingerprint_sha1 == ""
        elif temp_value is not None:
            assert cert is not None
            if line == "END":
                if cert.data == b"":
                    cert.data = bytes(temp_value)
                else:
                    assert cert.fingerprint_sha1 == ""
                    cert.fingerprint_sha1 = "".join(f"{b:02X}" for b in temp_value)
                temp_value = None
            else:
                for number in line.split("\\"):
                    if not number:
                        continue
                    temp_value.append(int(number, 8))

        elif line.startswith("CKA_TRUST_SERVER_AUTH"):
            assert cert is not None
            if "CKT_NSS_TRUSTED_DELEGATOR" in line:
                print(f"Trusted cert: {cert.name} ({len(cert.data)} bytes)")
                result.append(cert)
            cert = None
    return result


def read_der(data: bytes, offset: int) -> tuple[int, int, int]:
    tag = data[offset]
    length = data[offset + 1]
    offset += 2
    if length & 0x80:
        count = length & 0x7F
        length = int.from_bytes(data[offset : offset + count], "big")
        offset += count
    return tag, offset, offset + length


def read_der_children(data: bytes, start: int, end: int) -> list[tuple[int, int, int]]:
    result = []
    while start < end:
        tag, content, content_end = read_der(data, start)
        result.append((tag, content, content_end))
        start = content_end
    return result


def certificate_name(der: bytes) -> str:
    encodings = {0x0C: "utf-8", 0x13: "ascii", 0x14: "latin-1", 0x16: "ascii", 0x1E: "utf-16-be"}
    names = {}
    _, start, end = read_der(der, 0)
    _, start, end = read_der(der, start)
    fields = read_der_children(der, start, end)
    if fields[0][0] == 0xA0:
        fields = fields[1:]
    _, start, end = fields[4]
    for _, set_start, set_end in read_der_children(der, start, end):
        for _, seq_start, seq_end in read_der_children(der, set_start, set_end):
            oid, value = read_der_children(der, seq_start, seq_end)[:2]
            text = der[value[1] : value[2]].decode(encodings.get(value[0], "latin-1"), "replace")
            names[der[oid[1] : oid[2]]] = text
    for oid in (b"\x55\x04\x03", b"\x55\x04\x0B", b"\x55\x04\x0A"):
        if oid in names:
            return names[oid]
    return "Unnamed"


def extract_cab_file(cab: bytes) -> bytes:
    """Return the first file of a single-folder MSZIP cabinet."""
    if cab[:4] != b"MSCF":
        raise ValueError("not a cabinet")
    flags = struct.unpack_from("<H", cab, 30)[0]
    offset = 36
    folder_reserve = data_reserve = 0
    if flags & 4:
        header_reserve, folder_reserve, data_reserve = struct.unpack_from("<HBB", cab, offset)
        offset += 4 + header_reserve
    data_offset, block_count, compression = struct.unpack_from("<IHH", cab, offset)
    if compression & 0xF != 1:
        raise ValueError("cabinet is not MSZIP compressed")
    output = b""
    offset = data_offset
    for _ in range(block_count):
        compressed, _ = struct.unpack_from("<HH", cab, offset + 4)
        block = cab[offset + 8 + data_reserve : offset + 8 + data_reserve + compressed]
        if block[:2] != b"CK":
            raise ValueError("bad MSZIP block")
        inflater = zlib.decompressobj(-15, zdict=output[-32768:]) if output else zlib.decompressobj(-15)
        output += inflater.decompress(block[2:]) + inflater.flush()
        offset += 8 + data_reserve + compressed
    return output


def decode_oid(data: bytes) -> str:
    values = [data[0] // 40, data[0] % 40]
    value = 0
    for byte in data[1:]:
        value = (value << 7) | (byte & 0x7F)
        if not byte & 0x80:
            values.append(value)
            value = 0
    return ".".join(map(str, values))


def parse_authroot_properties(stl: bytes) -> dict[str, dict[int, bytes]]:
    """Map each root of a Microsoft authroot.stl CTL to its root program properties."""
    _, start, end = read_der(stl, 0)
    content_info = read_der_children(stl, start, end)
    _, start, end = read_der(stl, content_info[1][1])
    signed_data = read_der_children(stl, start, end)
    encapsulated = read_der_children(stl, signed_data[2][1], signed_data[2][2])
    tag, start, end = read_der(stl, encapsulated[1][1])
    if tag == 0x04:
        tag, start, end = read_der(stl, start)
    result = {}
    for tag, list_start, list_end in read_der_children(stl, start, end):
        if tag != 0x30:
            continue
        for subject_tag, subject_start, subject_end in read_der_children(stl, list_start, list_end):
            parts = read_der_children(stl, subject_start, subject_end) if subject_tag == 0x30 else []
            if not parts or parts[0][0] != 0x04 or parts[0][2] - parts[0][1] != 20:
                break
            properties = {}
            for _, attr_start, attr_end in (read_der_children(stl, parts[1][1], parts[1][2]) if len(parts) > 1 else []):
                oid, values = read_der_children(stl, attr_start, attr_end)[:2]
                name = decode_oid(stl[oid[1] : oid[2]])
                if name.startswith(AUTHROOT_PROPERTY_OID):
                    value = read_der_children(stl, values[1], values[2])[0]
                    properties[int(name[len(AUTHROOT_PROPERTY_OID):])] = stl[value[1] : value[2]]
            result[stl[parts[0][1] : parts[0][2]].hex().upper()] = properties
    return result


def download(url: str) -> bytes:
    with urllib.request.urlopen(url) as response:
        return response.read()


def notbefore_codesign_roots(report_url: str, authroot_url: str, cert_url: str) -> list[Certificate]:
    """Code signing roots Microsoft keeps trusted up to a NotBefore cut-off, with that cut-off."""
    report = csv.DictReader(io.StringIO(download(report_url).decode("utf-8-sig")))
    fingerprints = [row["SHA-1 Fingerprint"].upper() for row in report
                    if row["Microsoft Status"] == "NotBefore" and "Code Signing" in row["Microsoft EKUs"]]
    properties = parse_authroot_properties(extract_cab_file(download(authroot_url)))
    result = []
    for fingerprint in fingerprints:
        root = properties.get(fingerprint, {})
        if CERT_NOT_BEFORE_FILETIME_PROP_ID not in root:
            print(f"Skipping NotBefore root {fingerprint}: authroot.stl has no NotBefore time")
            continue
        data = download(cert_url.format(fingerprint=fingerprint))
        if hashlib.sha1(data).hexdigest().upper() != fingerprint:
            raise ValueError(f"downloaded root {fingerprint} does not match its fingerprint")
        cert = Certificate(name=certificate_name(data), fingerprint_sha1=fingerprint, data=data)
        for prop_id in (CERT_NOT_BEFORE_FILETIME_PROP_ID, CERT_NOT_BEFORE_ENHKEY_USAGE_PROP_ID):
            if prop_id in root:
                cert.properties.append((prop_id, root[prop_id]))
        print(f"NotBefore code signing cert: {cert.name} ({len(cert.data)} bytes)")
        result.append(cert)
    return result


def certificate_serial(der: bytes) -> str:
    _, start, end = read_der(der, 0)
    _, start, end = read_der(der, start)
    fields = read_der_children(der, start, end)
    if fields[0][0] == 0xA0:
        fields = fields[1:]
    return der[fields[0][1] : fields[0][2]].hex().upper()


def required_windows_roots(cert_url: str) -> list[Certificate]:
    """Roots Windows ships built in, checked against the fingerprint and the serial Microsoft lists."""
    result = []
    for fingerprint, serial in REQUIRED_ROOTS:
        data = download(cert_url.format(fingerprint=fingerprint))
        if hashlib.sha1(data).hexdigest().upper() != fingerprint:
            raise ValueError(f"downloaded root {fingerprint} does not match its fingerprint")
        if certificate_serial(data).lstrip("0") != serial.lstrip("0"):
            raise ValueError(f"root {fingerprint} does not have serial {serial}")
        cert = Certificate(name=certificate_name(data), fingerprint_sha1=fingerprint, data=data, store="ROOT")
        print(f"Required Windows root: {cert.name} ({len(cert.data)} bytes)")
        result.append(cert)
    return result


def parse_pem_bundle(bundle: str) -> list[Certificate]:
    result = []
    for body in re.findall(
        r"-----BEGIN CERTIFICATE-----(.*?)-----END CERTIFICATE-----", bundle, re.S
    ):
        data = base64.b64decode(body)
        cert = Certificate(
            name=certificate_name(data),
            fingerprint_sha1=hashlib.sha1(data).hexdigest().upper(),
            data=data,
        )
        print(f"Code signing cert: {cert.name} ({len(cert.data)} bytes)")
        result.append(cert)
    return result


def main():
    parser = argparse.ArgumentParser(
        description="Update the caroots.inf file with the latest CA root certificates."
    )
    parser.add_argument(
        "--url",
        type=str,
        default=DEFAULT_DOWNLOAD_URL,
        help="URL to download the certdata.txt file from.",
    )
    parser.add_argument(
        "--codesign-url",
        type=str,
        default=DEFAULT_CODESIGN_URL,
        help="URL to download the PEM bundle of code signing roots from.",
    )
    parser.add_argument(
        "--msft-report-url",
        type=str,
        default=DEFAULT_MSFT_REPORT_URL,
        help="URL of the Microsoft root program report listing each root's status.",
    )
    parser.add_argument(
        "--authroot-url",
        type=str,
        default=DEFAULT_AUTHROOT_URL,
        help="URL of the Microsoft authroot.stl cabinet holding the roots' properties.",
    )
    parser.add_argument(
        "--root-cert-url",
        type=str,
        default=DEFAULT_ROOT_CERT_URL,
        help="URL pattern of a Microsoft root certificate by SHA-1 fingerprint.",
    )
    args = parser.parse_args()

    print(f"Downloading certdata.txt from {args.url}...")
    with urllib.request.urlopen(args.url) as response:
        certdata = response.read().decode("utf-8")

    print("Parsing certdata.txt...")
    certificates = parse_certificates2(certdata)

    print(f"Downloading code signing roots from {args.codesign_url}...")
    with urllib.request.urlopen(args.codesign_url) as response:
        bundle = response.read().decode("utf-8")

    known = {cert.fingerprint_sha1 for cert in certificates}
    for cert in parse_pem_bundle(bundle):
        if cert.fingerprint_sha1 not in known:
            known.add(cert.fingerprint_sha1)
            certificates.append(cert)

    print("Downloading the roots Windows requires...")
    for cert in required_windows_roots(args.root_cert_url):
        if cert.fingerprint_sha1 not in known:
            known.add(cert.fingerprint_sha1)
            certificates.append(cert)

    print(f"Downloading NotBefore code signing roots from {args.msft_report_url}...")
    for cert in notbefore_codesign_roots(args.msft_report_url, args.authroot_url, args.root_cert_url):
        if cert.fingerprint_sha1 not in known:
            known.add(cert.fingerprint_sha1)
            certificates.append(cert)
    certificates.sort(key=lambda c: c.name.lower())
    print(f"Found {len(certificates)} trusted root certificates.")
    print(f"Updating {CAROOTS_INF}...")
    with CAROOTS_INF.open("w", encoding="utf-8", newline="\r\n") as f:
        f.write(
            CAROOTS_HEADER.format(
                source_url=args.url,
                codesign_url=args.codesign_url,
                notbefore_url=args.msft_report_url,
                authroot_url=args.authroot_url,
                required_url=REQUIRED_ROOTS_SOURCE,
                date=datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
                cert_count=len(certificates),
            )
        )
        for cert in certificates:
            f.write(format_certificate(cert))
            f.write("\n")
        f.write("; Certificates and CRLs Windows ships in the intermediate certification\n")
        f.write("; authorities (CA) store of a fresh installation, see update_caroots.py\n")
        for entry in windows_inbox_ca_entries():
            f.write(entry)
            f.write("\n")

    print("Update complete.")


if __name__ == "__main__":
    main()
