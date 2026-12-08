"""OpenSSL-backed RSA-2048/SHA-256 release signing helpers."""
import os
from pathlib import Path
import re
import shutil
import subprocess


def openssl(*args, data=None):
    binary = os.environ.get("UIX_OPENSSL") or shutil.which("openssl")
    if not binary:
        candidate = Path(r"C:\msys64\ucrt64\bin\openssl.exe")
        if candidate.is_file():
            binary = str(candidate)
    if not binary:
        raise ValueError("OpenSSL was not found; set UIX_OPENSSL")
    result = subprocess.run([binary, *map(str, args)], input=data, capture_output=True)
    if result.returncode:
        raise ValueError(result.stderr.decode(errors="replace").strip() or "OpenSSL failed")
    return result.stdout


def rsa_modulus(public_key):
    text = openssl("rsa", "-pubin", "-in", public_key, "-noout", "-modulus", "-text")
    modulus = re.search(rb"^Modulus=([A-F0-9]+)\r?$", text, re.MULTILINE)
    if not modulus or not re.search(rb"^Exponent: 65537\b", text, re.MULTILINE):
        raise ValueError("expected an RSA public key with exponent 65537")
    value = bytes.fromhex(modulus[1].decode("ascii"))
    if len(value) != 256 or not value[0] & 0x80:
        raise ValueError("expected a 2048-bit RSA public key")
    return value


def validate_signing_key(private_key):
    public = openssl("pkey", "-in", private_key, "-pubout")
    text = openssl("rsa", "-pubin", "-noout", "-modulus", "-text", data=public)
    if not re.search(rb"^Modulus=[89A-F][A-F0-9]{511}\r?$", text, re.MULTILINE) or not re.search(
            rb"^Exponent: 65537\b", text, re.MULTILINE):
        raise ValueError("expected an RSA-2048 signing key with exponent 65537")


def sign(private_key, data):
    signature = openssl("dgst", "-sha256", "-sign", private_key,
                        "-sigopt", "rsa_padding_mode:pkcs1", data=data)
    if len(signature) != 256:
        raise ValueError("expected a 256-byte RSA signature")
    return signature
