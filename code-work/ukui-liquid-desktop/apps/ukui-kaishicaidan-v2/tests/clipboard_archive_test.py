"""Exercise the installed crypto and keyring stack on a disposable session bus."""
import io
import os
from pathlib import Path
import secrets
import sqlite3
import subprocess
import sys
import tempfile


def isolated():
    with tempfile.TemporaryDirectory() as temp:
        env = os.environ.copy()
        for name in ("DBUS_SESSION_BUS_ADDRESS", "DBUS_STARTER_ADDRESS", "GNOME_KEYRING_CONTROL",
                     "SSH_AUTH_SOCK"):
            env.pop(name, None)
        for key in ("HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"):
            directory = Path(temp) / key
            directory.mkdir(mode=0o700)
            env[key] = str(directory)
        return subprocess.call(["dbus-run-session", "--", sys.executable, __file__, "--private",
                                sys.argv[1]], env=env)


def test(pointer_test):
    import dbus
    import secretstorage
    from secretstorage.util import format_secret, open_session
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
    import clipboard_archive as vault

    password = secrets.token_bytes(24).hex().encode()

    def unlock():
        subprocess.run(["gnome-keyring-daemon", "--unlock", "--components=secrets"], input=password,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)

    unlock()
    collection = secretstorage.Collection(secretstorage.dbus_init())
    assert not collection.is_locked()
    db = Path(os.environ["XDG_DATA_HOME"]) / "test" / "history.sqlite3"

    def request(mode, record=b""):
        result = io.BytesIO()
        vault.archive(mode, db, io.BytesIO(record), result)
        return result.getvalue()

    def text(value):
        return vault.HEADER.pack(0, 0, len(value)) + value

    os.umask(0o077)
    assert not request("load")
    marker = b"clipboard secret untouched by persistence test logs"
    request("put", b"".join(text(str(i).encode()) for i in range(103)) + text(marker))
    assert db.stat().st_mode & 0o777 == 0o600 and db.parent.stat().st_mode & 0o777 == 0o700
    assert marker not in db.read_bytes()
    rows = list(vault.frames(io.BytesIO(request("load"))))
    assert len(rows) == 100 and rows[0][2] == b"4" and rows[-1][2] == marker
    collection.lock()
    before = db.read_bytes()
    try:
        request("put", text(b"while locked"))
    except vault.KeyringUnavailable:
        pass
    else:
        raise AssertionError("locked keyring accepted a persistent write")
    assert db.read_bytes() == before
    bus = secretstorage.dbus_init()
    endpoint = bus.get_object("org.freedesktop.secrets", "/org/freedesktop/secrets")
    service = dbus.Interface(endpoint, "org.freedesktop.Secret.Service")
    fixture = dbus.Interface(endpoint, "org.gnome.keyring.InternalUnsupportedGuiltRiddenInterface")
    fixture.UnlockWithMasterPassword(service.ReadAlias("default"),
                                     format_secret(open_session(bus), password, "text/plain"))
    assert request("load").endswith(marker)
    with sqlite3.connect(str(db)) as corrupt:
        corrupt.execute("UPDATE entry SET body=zeroblob(length(body)) WHERE seq=(SELECT MAX(seq) FROM entry)")
    try:
        request("load")
    except vault.InvalidArchive:
        pass
    else:
        raise AssertionError("tampered ciphertext was accepted")
    request("forget")
    assert not db.exists() and not list(collection.search_items(vault.ATTRS))

    subprocess.run([pointer_test, "--clipboard-persistence"], check=True, timeout=45)
    assert not list(collection.search_items(vault.ATTRS))
    print("Encrypted files, lock, tamper detection, restart, UI controls and key deletion passed.")


if __name__ == "__main__":
    if sys.argv[1] == "--private":
        test(sys.argv[2])
    else:
        sys.exit(isolated())
