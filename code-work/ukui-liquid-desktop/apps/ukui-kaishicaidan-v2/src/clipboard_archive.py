"""Private worker for the launcher's encrypted clipboard. Binary payloads use pipes only."""
import ctypes as C
import hashlib
import ctypes.util
import os
from pathlib import Path
import sqlite3
import struct
import sys

DOMAIN = b"ukui-kaishicaidan-v2/clipboard/v1"
ATTRS = {"application": "org.ukui.kaishicaidan.v2", "purpose": "clipboard-history-v1"}
HEADER = struct.Struct(">BQI")  # kind, decoded image bytes, payload length
LIMIT = 100
IMAGE_BUDGET = 256 * 1024 * 1024
WAIT_KEYRING, INVALID_ARCHIVE, IO_ERROR = 2, 3, 4


class InvalidArchive(Exception):
    pass


class KeyringUnavailable(Exception):
    pass


class Cipher:
    def __init__(self, key):
        if len(key) != 32:
            raise InvalidArchive()
        self.key = key
        sodium_lib = None
        for candidate in ("libsodium.so.26", "libsodium.so.23", ctypes.util.find_library("sodium")):
            if not candidate:
                continue
            try:
                sodium_lib = C.CDLL(candidate)
                break
            except OSError:
                continue
        if sodium_lib is None:
            raise RuntimeError("libsodium unavailable")
        self.lib = sodium_lib
        if self.lib.sodium_init() < 0:
            raise RuntimeError("sodium_init")
        ptr, length = C.c_void_p, C.c_ulonglong
        self.enc = self.lib.crypto_aead_xchacha20poly1305_ietf_encrypt
        self.enc.argtypes = [ptr, ptr, ptr, length, ptr, length, ptr, ptr, ptr]
        self.dec = self.lib.crypto_aead_xchacha20poly1305_ietf_decrypt
        self.dec.argtypes = [ptr, ptr, ptr, ptr, length, ptr, length, ptr, ptr]

    def seal(self, value, context):
        nonce = os.urandom(24)
        output = C.create_string_buffer(len(value) + 16)
        if self.enc(output, None, value, len(value), context, len(context), None, nonce, self.key):
            raise RuntimeError("encryption failed")
        return nonce + output.raw

    def open(self, blob, context):
        if not isinstance(blob, bytes) or len(blob) < 40:
            raise InvalidArchive()
        nonce, body = blob[:24], blob[24:]
        output = C.create_string_buffer(len(body) - 16)
        if self.dec(output, None, None, body, len(body), context, len(context), nonce, self.key):
            raise InvalidArchive()
        return output.raw


def keyring_key(existing, forget=False):
    import secretstorage
    try:
        bus = secretstorage.dbus_init()
        # Never create a collection or issue an unlock prompt during capture.
        collection = secretstorage.Collection(bus)
        collection.ensure_not_locked()
        items = list(collection.search_items(ATTRS))
        if forget:
            for item in items:
                item.delete()
            if list(collection.search_items(ATTRS)):
                raise KeyringUnavailable()
            return
        if len(items) == 1:
            return items[0].get_secret()
        if items or existing:
            raise InvalidArchive()
        key = os.urandom(32)
        saved = collection.create_item("开始菜单 · 剪贴板历史", ATTRS, key,
                                       content_type="application/octet-stream")
        if saved.get_secret() != key:
            raise KeyringUnavailable()
        return key
    except InvalidArchive:
        raise
    except Exception as error:
        raise KeyringUnavailable() from error


def frames(stream):
    while True:
        header = stream.read(HEADER.size)
        if not header:
            return
        kind, size, length = HEADER.unpack(header)
        if kind not in (0, 1) or length == 0 or (kind == 0 and (size or length > 80000)):
            raise ValueError("invalid entry")
        data = stream.read(length)
        if len(data) != length:
            raise ValueError("incomplete entry")
        yield kind, size, data


def store(db, cipher, stream):
    for kind, size, data in frames(stream):
        plain = bytes([kind]) + data
        token = hashlib.blake2b(plain, key=cipher.key, person=b"LQUI clip id", digest_size=32).digest()
        context = DOMAIN + token + struct.pack(">Q", size)
        db.execute("DELETE FROM entry WHERE token=?", (token,))
        db.execute("INSERT INTO entry(token,size,body) VALUES(?,?,?)",
                   (token, size, cipher.seal(plain, context)))
    total, had_image = 0, False
    keep = 0
    for seq, size in db.execute("SELECT seq,size FROM entry ORDER BY seq DESC").fetchall():
        if size:
            total += size
        if keep >= LIMIT or (size and had_image and total > IMAGE_BUDGET):
            db.execute("DELETE FROM entry WHERE seq=?", (seq,))
        else:
            keep += 1
        had_image |= bool(size)


def archive(mode, path, source, dest):
    if mode in ("clear", "forget"):
        # Only this worker opens the archive; its transactions are already closed.
        for suffix in ("-journal", "-wal", "-shm", ""):
            try:
                Path(str(path) + suffix).unlink()
            except FileNotFoundError:
                pass
        if mode == "forget":
            keyring_key(False, forget=True)
        return

    exists = path.exists()
    cipher = Cipher(keyring_key(exists))
    if mode == "load" and not exists:
        return
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    db = sqlite3.connect(str(path), timeout=4)
    try:
        db.execute("PRAGMA temp_store=MEMORY")
        db.execute("PRAGMA secure_delete=ON")
        db.execute("BEGIN IMMEDIATE")
        if not exists:
            db.execute("CREATE TABLE vault (check_value BLOB NOT NULL)")
            db.execute("INSERT INTO vault VALUES(?)", (cipher.seal(DOMAIN, DOMAIN),))
            db.execute("CREATE TABLE entry (seq INTEGER PRIMARY KEY, token BLOB UNIQUE NOT NULL,"
                       " size INTEGER NOT NULL, body BLOB NOT NULL)")
        check = db.execute("SELECT check_value FROM vault").fetchone()
        if not check or cipher.open(check[0], DOMAIN) != DOMAIN:
            raise InvalidArchive()
        if mode == "put":
            store(db, cipher, source)
        else:
            for token, size, body in db.execute("SELECT token,size,body FROM entry ORDER BY seq"):
                context = DOMAIN + token + struct.pack(">Q", size)
                plain = cipher.open(body, context)
                dest.write(HEADER.pack(plain[0], size, len(plain) - 1))
                dest.write(memoryview(plain)[1:])
        db.commit()
    finally:
        db.close()
        # A failed initial write must not leave an empty, unreadable archive.
        if not exists and path.exists() and path.stat().st_size == 0:
            path.unlink()


def main():
    os.umask(0o077)
    mode = sys.argv[1]
    if mode not in ("load", "put", "clear", "forget"):
        return IO_ERROR
    try:
        archive(mode, Path(sys.argv[2]), sys.stdin.buffer, sys.stdout.buffer)
        return 0
    except KeyringUnavailable:
        return WAIT_KEYRING
    except (InvalidArchive, sqlite3.DatabaseError):
        return INVALID_ARCHIVE
    except Exception:
        return IO_ERROR


if __name__ == "__main__":
    sys.exit(main())
