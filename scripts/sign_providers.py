#!/usr/bin/env python3
"""Key and signature for providers.json (needs the openssl command).

  scripts/sign_providers.py new-key    once: creates the private key, asks for a passphrase
  scripts/sign_providers.py sign       writes providers.json.sig; raise "version" in providers.json before

The private key (default ~/.config/t-router/providers-key.pem) never belongs into the repository, a GitHub
secret or a log. Keep a copy in a password manager: without it, the list can only change with new firmware.
"""
import argparse
import base64
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def openssl(*args):
    r = subprocess.run(["openssl", *args], stdout=subprocess.PIPE)
    if r.returncode:
        sys.exit("openssl failed")
    return r.stdout


def new_key(a):
    if os.path.exists(a.key):
        sys.exit(f"{a.key} exists, not overwritten")
    os.makedirs(os.path.dirname(a.key), mode=0o700, exist_ok=True)
    os.umask(0o077)
    openssl("genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-aes-256-cbc", "-out", a.key)
    print("Enter the passphrase once more to write the public key:", file=sys.stderr)
    pub = base64.b64encode(openssl("pkey", "-in", a.key, "-pubout", "-outform", "DER")).decode()
    text, n = re.subn(r'(#define PROVIDER_KEY )"[^"]*"', lambda m: f'{m.group(1)}"{pub}"', open(a.header).read())
    if n != 1:
        sys.exit(f"{a.header}: no PROVIDER_KEY")
    with open(a.header, "w") as f:
        f.write(text)
    print(f"private key: {a.key}\npublic key:  {a.header}")


def sign(a):
    json.load(open(a.list))  # stops at a syntax error
    key = re.search(r'#define PROVIDER_KEY "([^"]*)"', open(a.header).read()).group(1)
    signature = openssl("dgst", "-sha256", "-sign", a.key, a.list)
    with tempfile.TemporaryDirectory() as d:
        pub, sig = os.path.join(d, "pub"), os.path.join(d, "sig")
        open(pub, "wb").write(base64.b64decode(key))
        open(sig, "wb").write(signature)
        if subprocess.run(["openssl", "dgst", "-sha256", "-verify", pub, "-keyform", "DER", "-signature", sig, a.list],
                          capture_output=True).returncode:
            sys.exit(f"the key does not match {a.header}")
    with open(a.list + ".sig", "w") as f:
        f.write(base64.b64encode(signature).decode() + "\n")
    print(a.list + ".sig")


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("command", choices=["new-key", "sign"])
p.add_argument("--key", default=os.path.expanduser("~/.config/t-router/providers-key.pem"))
p.add_argument("--header", default=os.path.join(ROOT, "components", "vpn", "provider_key.h"))
p.add_argument("--list", default=os.path.join(ROOT, "providers.json"))
args = p.parse_args()
(new_key if args.command == "new-key" else sign)(args)
