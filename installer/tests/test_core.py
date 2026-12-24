"""Núcleo do instalador: manifesto, pacote, regras do cartão e a transação de preparo.

SPDX-License-Identifier: GPL-3.0-or-later
"""
import json
import os
import shutil
import stat
import tempfile
import threading
import zipfile
from pathlib import Path

import pytest
from conftest import write_release

from bigfoston_installer.core import install as inst
from bigfoston_installer.core.manifest import ManifestError, load_devices, parse_devices, parse_manifest
from bigfoston_installer.core.package import open_package
from bigfoston_installer.core.storage import (
    BLOCK_BIG,
    BLOCK_FIXED,
    BLOCK_FS,
    BLOCK_RO,
    BLOCK_SYSTEM,
    Card,
    Storage,
    StorageError,
    blockers,
)

# ------------------------------------------------------------------ manifesto


def test_manifest_ok(release_dir):
    pkg = open_package(release_dir)
    assert pkg.release.version == "0.5.1" and pkg.release.agent_version == "0.8.0"
    assert [f.name for f in pkg.release.files] == ["bfagent.exe", "linux/fs707dc.dtb", "linux/initrd.img",
                                                   "linux/zImage"]
    pkg.verify()


@pytest.mark.parametrize("mutate,msg", [
    (lambda m: m.update(format=2), "formato"),
    (lambda m: m.update(product="Outro"), "não é do BigFoston"),
    (lambda m: m.update(version="1.0"), "versão"),
    (lambda m: m.update(channel="nightly"), "canal"),
    (lambda m: m["linux"].pop(), "faltam"),
    (lambda m: m["linux"][0].update(file="../etc/passwd"), "não permitido"),
    (lambda m: m["linux"][0].update(sha256="xyz"), "SHA-256"),
    (lambda m: m["agent"].update(size=50 << 20), "tamanho"),
    (lambda m: m.update(min_free_mb=True), "espaço"),
])
def test_manifest_rejects(tmp_path, mutate, msg):
    root = str(tmp_path / "r")
    write_release(root, mutate=mutate)
    with pytest.raises(ManifestError, match=msg):
        open_package(root)


def test_manifest_json_broken():
    with pytest.raises(ManifestError, match="ilegível"):
        parse_manifest("{")


def test_sums_must_match_manifest(release_dir):
    with open(os.path.join(release_dir, "SHA256SUMS"), "a") as f:
        f.write("0" * 64 + "  extra\n")
    with pytest.raises(ManifestError, match="não dizem o mesmo"):
        open_package(release_dir)


def test_tampered_file_fails_verify(release_dir):
    with open(os.path.join(release_dir, "linux", "initrd.img"), "r+b") as f:
        f.seek(1000)
        f.write(b"X")
    pkg = open_package(release_dir)
    with pytest.raises(ManifestError, match="initrd.img: SHA-256"):
        pkg.verify()


def test_symlink_in_dir_rejected(release_dir, tmp_path):
    target = os.path.join(release_dir, "linux", "zImage")
    shutil.move(target, str(tmp_path / "z"))
    os.symlink(str(tmp_path / "z"), target)
    with pytest.raises(ManifestError, match="arquivo comum"):
        open_package(release_dir).verify()


# ------------------------------------------------------------------ zip

def _zip(src, dst, extra=None, prefix="BigFoston-OS-FS707DC-0.5.1/"):
    with zipfile.ZipFile(dst, "w") as z:
        for n in ["manifest.json", "SHA256SUMS", "bfagent.exe", "linux/zImage", "linux/initrd.img",
                  "linux/fs707dc.dtb"]:
            z.write(os.path.join(src, n), prefix + n)
        if extra:
            extra(z)


def test_zip_ok(release_dir, tmp_path):
    zp = str(tmp_path / "r.zip")
    _zip(release_dir, zp)
    pkg = open_package(zp)
    pkg.verify()
    root = pkg.root
    pkg.close()
    assert not os.path.exists(root)


@pytest.mark.parametrize("extra,msg", [
    (lambda z: z.writestr("../../evil.sh", "x"), "inesperado"),
    (lambda z: z.writestr("BigFoston-OS-FS707DC-0.5.1/linux/../../x", "x"), "inesperado"),
    (lambda z: z.writestr("BigFoston-OS-FS707DC-0.5.1/autorun.inf", "x"), "inesperado"),
])
def test_zip_rejects(release_dir, tmp_path, extra, msg):
    zp = str(tmp_path / "r.zip")
    _zip(release_dir, zp, extra)
    with pytest.raises(ManifestError, match=msg):
        open_package(zp)


def test_zip_symlink_rejected(release_dir, tmp_path):
    zp = str(tmp_path / "r.zip")

    def link(z):
        info = zipfile.ZipInfo("x/linux/zImage")
        info.external_attr = (stat.S_IFLNK | 0o777) << 16
        z.writestr(info, "/etc/passwd")
    with zipfile.ZipFile(zp, "w") as z:
        z.write(os.path.join(release_dir, "manifest.json"), "x/manifest.json")
        link(z)
    with pytest.raises(ManifestError, match="link simbólico"):
        open_package(zp)


def _encrypted(data):
    """Marca o primeiro arquivo como cifrado nos dois cabeçalhos do .zip (bit 0 das opções)."""
    data[data.find(b"PK\x03\x04") + 6] |= 1
    data[data.find(b"PK\x01\x02") + 8] |= 1


def _damaged(data):
    start = data.find(b"linux/initrd.img") + len(b"linux/initrd.img")
    data[start:start + 20] = b"\xff" * 20


@pytest.mark.parametrize("damage", [_encrypted, _damaged])
def test_zip_unreadable(release_dir, tmp_path, monkeypatch, damage):
    """Guards: security refusal: um .zip que não se lê vira ManifestError e não deixa pasta temporária."""
    zp = tmp_path / "r.zip"
    with zipfile.ZipFile(zp, "w", zipfile.ZIP_DEFLATED) as z:
        for n in ["manifest.json", "SHA256SUMS", "bfagent.exe", "linux/zImage", "linux/initrd.img",
                  "linux/fs707dc.dtb"]:
            z.write(os.path.join(release_dir, n), n)
    data = bytearray(zp.read_bytes())
    damage(data)
    zp.write_bytes(data)
    scratch = tmp_path / "scratch"
    scratch.mkdir()
    monkeypatch.setattr(tempfile, "tempdir", str(scratch))
    with pytest.raises(ManifestError, match="ler o pacote"):
        open_package(str(zp))
    assert list(scratch.iterdir()) == []


def test_manifest_encoding_refused(tmp_path):
    (tmp_path / "manifest.json").write_bytes(b'{"notes": "\xe9"}')
    with pytest.raises(ManifestError, match="UTF-8"):
        open_package(str(tmp_path))


def test_missing_file_refused(release_dir):
    os.remove(os.path.join(release_dir, "linux", "zImage"))
    with pytest.raises(ManifestError, match="não tem linux/zImage"):
        open_package(release_dir).verify()


def test_not_a_package(tmp_path):
    p = tmp_path / "x.txt"
    p.write_text("oi")
    with pytest.raises(ManifestError, match="escolha"):
        open_package(str(p))


# ------------------------------------------------------------------ compatibilidade

def test_shipped_devices():
    """Guards: security refusal: só o FS-707DC instala; a unidade SiRF testada fica recusada."""
    assert {d.id: d.installable for d in load_devices()} == {"foston-fs707dc": True, "yfatlas4-at10x0a": False}


GOOD = {"id": "x", "name": "X", "state": "experimental", "cpu": "c", "os": "o", "screen": "s"}


@pytest.mark.parametrize(("text", "msg"), [
    ("{", "ilegível"),
    ('{"format": 1, "devices": []}', "esperado"),
    (json.dumps({"format": 2, "devices": [dict(GOOD, name="")]}), "'name'"),
    (json.dumps({"format": 2, "devices": [dict(GOOD, state="tested")]}), "estado"),
    (json.dumps({"format": 2, "devices": [dict(GOOD, notes=1)]}), "notes"),
    (json.dumps({"format": 2, "devices": [GOOD, GOOD]}), "repetido"),
])
def test_devices_refused(text, msg):
    with pytest.raises(ManifestError, match=msg):
        parse_devices(text)


# ------------------------------------------------------------------ regras do cartão

def card(**kw):
    base = {"key": "k", "device": "/dev/sdx1", "label": "SD", "fs_type": "vfat", "fs_uuid": "1234-ABCD",
            "size": 2 * 10 ** 9, "connection": "usb", "removable": True}
    base.update(kw)
    return Card(**base)


def test_blockers():
    assert blockers(card()) == []
    assert BLOCK_SYSTEM in blockers(card(system_disk=True))
    assert BLOCK_FIXED in blockers(card(removable=False, connection="ata"))
    assert BLOCK_FS in blockers(card(fs_type="exfat"))
    assert BLOCK_BIG in blockers(card(size=64 * 10 ** 9))
    assert BLOCK_RO in blockers(card(read_only=True))
    assert blockers(card(size=31_900_000_000)) == []                    # SDHC de 32 GB testado


@pytest.mark.parametrize(("kw", "fixed"), [
    ({}, False),                                                          # leitor de cartão USB
    ({"removable": False, "connection": "sdio"}, False),                  # leitor SD interno
    ({"removable": False, "usb_id": "045e:ffff"}, False),                 # Windows CE pelo cabo
    ({"removable": False}, True),                                         # HD/SSD externo USB
    ({"removable": False, "usb_id": "045e:0745"}, True),                  # outro aparelho Microsoft
])
def test_fixed_disk_rule(kw, fixed):
    """Guards: security refusal: só mídia removível; USB sozinho ou o fabricante 045e não bastam."""
    assert (BLOCK_FIXED in blockers(card(**kw))) is fixed
    assert card(**kw).is_wince_storage is (kw.get("usb_id") == "045e:ffff")


# ------------------------------------------------------------------ transação (armazenamento falso)

class DirStorage(Storage):
    """Um "cartão" que é uma pasta; remontar pode corromper um arquivo (simula cartão ruim)."""

    def __init__(self, path, card_):
        self.path, self.card, self.corrupt, self.mounts, self.gone = path, card_, None, 0, False

    def list_cards(self):
        return [] if self.gone else [self.card]

    def refresh(self, c):
        return None if self.gone else self.card

    def mount(self, c):
        self.mounts += 1
        if self.corrupt and self.mounts == 2:          # a releitura depois de gravar
            with open(os.path.join(self.path, self.corrupt), "r+b") as f:
                f.seek(10)
                f.write(b"\xff")
        return self.path

    def unmount(self, c):
        pass

    def eject(self, c):
        pass


@pytest.fixture
def sd(tmp_path):
    root = tmp_path / "sd"
    (root / "iGO").mkdir(parents=True)
    (root / "iGO" / "mapa.fbl").write_bytes(b"mapa" * 1000)
    (root / "BigFoston").mkdir()
    (root / "BigFoston" / "bfagent.exe").write_bytes(b"agente antigo")
    (root / "BigFoston" / "data").mkdir()
    (root / "BigFoston" / "data" / "settings.conf").write_text("home_mode = 3\n")
    return str(root)


def run_install(sd, release_dir, corrupt=None, cancel_at=None):
    st = DirStorage(sd, card())
    st.corrupt = corrupt
    pkg = open_package(release_dir)
    steps = []
    ins = None

    def report(s):
        steps.append(s)
        if cancel_at and s.stage == "write" and s.done > cancel_at:
            ins.cancel_event.set()
    ins = inst.Installer(st, card(), pkg, report)
    return ins, ins.run, steps


def test_install_ok(sd, release_dir):
    _, run, steps = run_install(sd, release_dir)
    info = run()
    b = os.path.join(sd, "BigFoston")
    assert sorted(os.listdir(os.path.join(b, "update"))) == ["SHA256SUMS", "fs707dc.dtb", "initrd.img", "zImage"]
    assert Path(b, "bfagent.exe.old").read_bytes() == b"agente antigo"
    assert Path(sd, "iGO", "mapa.fbl").read_bytes() == b"mapa" * 1000      # do usuário: intacto
    assert Path(b, "data", "settings.conf").read_text(encoding="utf-8") == "home_mode = 3\n"
    sums = Path(b, "update", "SHA256SUMS").read_text(encoding="utf-8")
    assert "  zImage\n" in sums and "linux/" not in sums and "bfagent" not in sums     # o formato do agente
    assert info["version"] == "0.5.1"
    assert json.loads(Path(b, "install.json").read_text(encoding="utf-8"))["agent_version"] == "0.8.0"
    st = inst.card_state(sd)
    assert st["pending_update"] and st["prepared"]["version"] == "0.5.1"
    assert steps[-1].stage == "done" and steps[-1].done == steps[-1].total
    # progresso real e crescente dentro de cada fase
    writes = [s.done for s in steps if s.stage == "write"]
    assert writes == sorted(writes) and writes[-1] == open_package(release_dir).release.total_size
    assert not os.path.exists(os.path.join(b, "update.tmp")) and not os.path.exists(os.path.join(b, "bfagent.exe.new"))


def test_install_corrupt_card_leaves_card_as_it_was(sd, release_dir):
    _, run, _ = run_install(sd, release_dir, corrupt="BigFoston/update.tmp/initrd.img")
    with pytest.raises(StorageError, match="initrd.img: o que ficou no cartão não confere"):
        run()
    b = os.path.join(sd, "BigFoston")
    assert sorted(os.listdir(b)) == ["bfagent.exe", "data"]
    assert Path(b, "bfagent.exe").read_bytes() == b"agente antigo"


def test_install_cancel_cleans_up(sd, release_dir):
    _, run, _ = run_install(sd, release_dir, cancel_at=200_000)
    with pytest.raises(inst.Cancelled):
        run()
    assert sorted(os.listdir(os.path.join(sd, "BigFoston"))) == ["bfagent.exe", "data"]


def test_install_replaces_pending_update(sd, release_dir, tmp_path):
    run_install(sd, release_dir)[1]()
    other = str(tmp_path / "rel2")
    write_release(other, version="0.5.2", seed=7)
    run_install(sd, other)[1]()
    st = inst.card_state(sd)
    assert st["prepared"]["version"] == "0.5.2"
    pkg = open_package(other)
    want = {f.name.split("/")[-1]: f.sha256 for f in pkg.release.files}
    sums = Path(sd, "BigFoston", "update", "SHA256SUMS").read_text(encoding="utf-8")
    got = dict(reversed(ln.split("  ")) for ln in sums.split("\n") if ln)
    assert all(want[k] == v for k, v in got.items())
    assert inst.verify_card(DirStorage(sd, card()), card(), lambda s: None) == []


def test_install_card_removed(sd, release_dir):
    st = DirStorage(sd, card())
    st.gone = True
    with pytest.raises(StorageError, match="removido"):
        inst.Installer(st, card(), open_package(release_dir), lambda s: None).run()


def test_install_other_card_inserted(sd, release_dir):
    st = DirStorage(sd, card(fs_uuid="9999-0000"))
    with pytest.raises(StorageError, match="outro cartão"):
        inst.Installer(st, card(), open_package(release_dir), lambda s: None).run()


def test_install_no_space(sd, release_dir, monkeypatch):
    real = os.statvfs

    class Fake:
        f_bavail, f_frsize = 10, 4096
    monkeypatch.setattr(inst.os, "statvfs", lambda p: Fake if p == sd else real(p))
    with pytest.raises(StorageError, match="Espaço insuficiente"):
        run_install(sd, release_dir)[1]()


def test_verify_card_detects_damage(sd, release_dir):
    run_install(sd, release_dir)[1]()
    with open(os.path.join(sd, "BigFoston", "update", "zImage"), "r+b") as f:
        f.write(b"\0\0\0")
    problems = inst.verify_card(DirStorage(sd, card()), card(), lambda s: None)
    assert problems == ["zImage está diferente do que foi preparado (corrompido)."]


@pytest.mark.parametrize(("log", "folder", "problem"), [
    ("APLICADA: zImage 300000", "update.ok", None),
    ("APLICADA: zImage 300000", None, "confirmar"),
    ("RECUSADA: zImage diferente", "update.bad", "recusou"),
    ("", None, "não anotou"),
])
def test_verify_card_device_result(sd, release_dir, log, folder, problem):
    """Guards: recovery: "Tudo certo" só quando o FOSTON anotou que aplicou o que saiu de update/."""
    run_install(sd, release_dir)[1]()
    base = Path(sd, "BigFoston")
    if folder:
        (base / "update").rename(base / folder)
    else:
        shutil.rmtree(base / "update")
    (base / "update.log").write_text(f"2026-12-24 10:00:00 {log}\n" if log else "", encoding="utf-8")
    problems = inst.verify_card(DirStorage(sd, card()), card(), lambda s: None)
    assert len(problems) == (problem is not None)
    assert problem is None or problem in problems[0]


def test_verify_card_older_version_applied(sd, release_dir):
    """Guards: recovery: o kernel é o mesmo em versões seguidas; só o conjunto dos arquivos diz a versão."""
    run_install(sd, release_dir)[1]()
    base = Path(sd, "BigFoston")
    (base / "update").rename(base / "update.ok")
    (base / "update.log").write_text("2026-12-24 10:00:00 APLICADA: zImage 300000\n", encoding="utf-8")
    info = json.loads((base / "install.json").read_text(encoding="utf-8"))
    info["files"]["initrd.img"] = "0" * 64
    (base / "install.json").write_text(json.dumps(info), encoding="utf-8")
    problems = inst.verify_card(DirStorage(sd, card()), card(), lambda s: None)
    assert len(problems) == 1 and "não é a preparada" in problems[0]


def test_verify_card_without_sums(sd, release_dir):
    run_install(sd, release_dir)[1]()
    update = Path(sd, "BigFoston", "update")
    (update / "SHA256SUMS").unlink()
    (update / "zImage").write_bytes(b"x")
    problems = inst.verify_card(DirStorage(sd, card()), card(), lambda s: None)
    assert len(problems) == 2 and "SHA256SUMS" in problems[0] and "zImage" in problems[1]


# ------------------------------------------------------------------ backup

def test_backup_bigfoston_and_verify(sd, tmp_path):
    from bigfoston_installer.core import backup as bk
    dest_parent = str(tmp_path / "pc")
    os.makedirs(dest_parent)
    b = bk.Backup(card(), sd, dest_parent, bk.SCOPE_BIGFOSTON, lambda s: None)
    out = b.run()
    meta = json.loads(Path(out, "backup.json").read_text(encoding="utf-8"))
    assert sorted(meta["files"]) == ["BigFoston/bfagent.exe", "BigFoston/data/settings.conf"]
    assert bk.verify(out) == []
    with open(os.path.join(out, "files", "BigFoston", "data", "settings.conf"), "a") as f:
        f.write("x")
    assert bk.verify(out) == ["BigFoston/data/settings.conf: diferente do original"]


def test_backup_all_and_not_on_card(sd, tmp_path):
    from bigfoston_installer.core import backup as bk
    with pytest.raises(StorageError, match="próprio cartão"):
        bk.Backup(card(), sd, os.path.join(sd, "BigFoston"), bk.SCOPE_ALL, lambda s: None)
    out = bk.Backup(card(), sd, str(tmp_path), bk.SCOPE_ALL, lambda s: None).run()
    assert "iGO/mapa.fbl" in json.loads(Path(out, "backup.json").read_text(encoding="utf-8"))["files"]


@pytest.mark.parametrize("stage", ["write", "verify"])
def test_backup_cancel_leaves_nothing(sd, tmp_path, stage):
    from bigfoston_installer.core import backup as bk
    cancelled = threading.Event()
    pc = tmp_path / "pc"
    pc.mkdir()
    b = bk.Backup(card(), sd, str(pc), bk.SCOPE_ALL, lambda s: s.stage == stage and cancelled.set(), cancelled)
    with pytest.raises(inst.Cancelled):
        b.run()
    assert list(pc.iterdir()) == []


def test_backup_failure_leaves_nothing(sd, tmp_path, monkeypatch):
    from bigfoston_installer.core import backup as bk
    monkeypatch.setattr(bk, "verify", lambda dest, report: ["mapa.fbl: diferente do original"])
    pc = tmp_path / "pc"
    pc.mkdir()
    with pytest.raises(StorageError, match="não confere"):
        bk.Backup(card(), sd, str(pc), bk.SCOPE_ALL, lambda s: None).run()
    assert list(pc.iterdir()) == []


def test_remove_from_card_keeps_user_files(sd, release_dir):
    run_install(sd, release_dir)[1]()
    removed = inst.remove_from_card(sd)
    assert set(removed) == {"bfagent.exe", "bfagent.exe.sha256", "bfagent.exe.old", "install.json", "update/"}
    assert sorted(os.listdir(os.path.join(sd, "BigFoston"))) == ["data"]
    assert os.path.isfile(os.path.join(sd, "iGO", "mapa.fbl"))
