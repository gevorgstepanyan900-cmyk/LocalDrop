#!/usr/bin/env python3
"""Reference test vectors from the independent `cryptography` library. Both the C++ and the Kotlin code are tested against them."""
import os, random, hashlib, hmac
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.kdf.hkdf import HKDFExpand
from cryptography.hazmat.primitives import hashes

rnd = random.Random(20240601)
def rb(n): return bytes(rnd.getrandbits(8) for _ in range(n))
out = []
sizes = [0, 1, 2, 3, 55, 56, 57, 63, 64, 65, 119, 120, 127, 128, 1000, 4097]
for n in sizes:
    d = rb(n); out.append(f"sha256 {d.hex() or '-'} {hashlib.sha256(d).hexdigest()}")
for kl in (1, 16, 20, 32, 64, 65, 131):
    for dl in (0, 8, 64, 200):
        k, d = rb(kl), rb(dl); out.append(f"hmac {k.hex()} {d.hex() or '-'} {hmac.new(k, d, hashlib.sha256).hexdigest()}")
for sl in (0, 13, 32):
    for il in (22, 32):
        for ol in (16, 32, 42, 64, 100):
            salt, ikm, info = rb(sl), rb(il), rb(rnd.randint(0, 20))
            prk = hmac.new(salt if salt else b"\0" * 32, ikm, hashlib.sha256).digest()
            okm = HKDFExpand(hashes.SHA256(), ol, info).derive(prk)
            out.append(f"hkdf {salt.hex() or '-'} {ikm.hex()} {info.hex() or '-'} {ol} {okm.hex()}")
for _ in range(40):
    a, p = rb(32), rb(32)
    try:
        res = X25519PrivateKey.from_private_bytes(a).exchange(X25519PublicKey.from_public_bytes(p))
    except Exception:
        continue  # all-zero result is refused by the library; the others are the interesting ones
    out.append(f"x25519 {a.hex()} {p.hex()} {res.hex()}")
for _ in range(12):  # public key from a private key
    a = rb(32); pub = X25519PrivateKey.from_private_bytes(a).public_key().public_bytes_raw()
    out.append(f"x25519base {a.hex()} {pub.hex()}")
for kl in (16, 32):
    for n in (0, 1, 15, 16, 17, 31, 32, 33, 100, 1000, 4097):
        for al in (0, 4, 13):
            key, iv, aad, pt = rb(kl), rb(12), rb(al), rb(n)
            ct = AESGCM(key).encrypt(iv, pt, aad if aad else None)
            out.append(f"gcm {key.hex()} {iv.hex()} {aad.hex() or '-'} {pt.hex() or '-'} {ct[:-16].hex() or '-'} {ct[-16:].hex()}")
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'testvectors', 'crypto.txt'), 'w').write("\n".join(out) + "\n")
print(len(out), "vectors")
