"""Provision a private, salted local password verifier; do not commit generated header."""
from pathlib import Path
import getpass
import hashlib
import secrets

password = getpass.getpass("New password (8-39 ASCII characters, no spaces): ")
if not (8 <= len(password) <= 39 and password.isascii() and all(33 <= ord(c) <= 126 for c in password)):
    raise SystemExit("Use 8-39 printable ASCII characters without spaces.")
if getpass.getpass("Confirm password: ") != password:
    raise SystemExit("Passwords differ.")
salt = secrets.token_bytes(16)
digest = hashlib.sha256(salt + password.encode("ascii")).digest()
def const(b):
    return ", ".join(f"0x{x:02X}U" for x in b)
path = Path(__file__).resolve().parents[1] / "include" / "private_credentials.h"
path.write_text(f"#ifndef PRIVATE_CREDENTIALS_H\n#define PRIVATE_CREDENTIALS_H\nstatic uint8_t const auth_salt[16] = {{ {const(salt)} }};\nstatic uint8_t const auth_hash[32] = {{ {const(digest)} }};\n#endif\n")
print("Private verifier saved. Rebuild and upload firmware. Do not commit this header.")
