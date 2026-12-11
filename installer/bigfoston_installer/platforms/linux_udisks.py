"""Cartões pelo UDisks2 (D-Bus de sistema): listar, montar, desmontar e ejetar como usuário
comum — o UDisks pede autorização ao polkit só se precisar. Nada aqui roda como root.

SPDX-License-Identifier: GPL-3.0-or-later
"""
from __future__ import annotations

import os
import re

import gi

gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib

from ..core.storage import SYSTEM_MOUNTS, Card, Storage, StorageError

BUS = "org.freedesktop.UDisks2"
ROOT = "/org/freedesktop/UDisks2"
I_BLOCK = "org.freedesktop.UDisks2.Block"
I_FS = "org.freedesktop.UDisks2.Filesystem"
I_DRIVE = "org.freedesktop.UDisks2.Drive"
I_PART = "org.freedesktop.UDisks2.Partition"
SYS = "/sys"                         # os testes trocam por uma árvore falsa
PROC = "/proc"


def _bytes(v) -> str:
    """ay do D-Bus (terminado em zero) -> str."""
    if isinstance(v, (bytes, bytearray)):
        return bytes(v).rstrip(b"\0").decode("utf-8", "replace")
    return bytes(bytearray(v)).rstrip(b"\0").decode("utf-8", "replace") if v else ""


def _disk_of(name: str) -> str:
    """Disco inteiro de um dispositivo de bloco (sdc1 -> sdc); o próprio nome se já for disco."""
    node = os.path.realpath(f"{SYS}/class/block/{name}")
    if os.path.exists(os.path.join(node, "partition")):
        return os.path.basename(os.path.dirname(node))
    return name


def _disks_under(name: str) -> set[str]:
    """Discos físicos que sustentam `name`, atravessando partições, LVM, RAID e LUKS (slaves)."""
    disk = _disk_of(name)
    try:
        slaves = os.listdir(f"{SYS}/class/block/{disk}/slaves")
    except OSError:
        slaves = []
    if not slaves:
        return {disk}
    return set().union(*(_disks_under(s) for s in slaves))


def _unescape(path: str) -> str:
    """Caminho de /proc/self/mountinfo ou /proc/swaps: espaço, tab, quebra e barra vêm em octal (\\040)."""
    return re.sub(r"\\([0-7]{3})", lambda m: chr(int(m.group(1), 8)), path)


def _system_disks() -> set[str]:
    """Discos físicos por trás das montagens do sistema e do swap (partição ou arquivo)."""
    mounts = []                      # (ponto de montagem, maj:min, origem)
    with open(f"{PROC}/self/mountinfo", encoding="utf-8", errors="surrogateescape") as f:
        for line in f:
            fields, _, tail = line.partition(" - ")
            # só o espaço ASCII separa: split() sem argumento também corta no U+00A0 de um nome
            fields = fields.split(" ")
            mounts.append((_unescape(fields[4]), fields[2], _unescape(tail.split(" ")[1])))
    sources = [(dev_number, src) for mount_point, dev_number, src in mounts if mount_point in SYSTEM_MOUNTS]
    with open(f"{PROC}/swaps", encoding="utf-8", errors="surrogateescape") as f:
        for line in f.readlines()[1:]:
            src = _unescape(line.split(" ", 1)[0])
            if src.startswith("/dev/"):
                sources.append(("", src))
                continue
            # arquivo de swap: o disco é o da montagem mais funda que o contém
            holders = [m for m in mounts if src == m[0] or src.startswith(m[0].rstrip("/") + "/")]
            if holders:
                sources.append(max(holders, key=lambda m: len(m[0]))[1:])
    disks = set()
    for dev_number, src in sources:
        # o número do dispositivo vale também para "/dev/root" (kernel sem initramfs); o btrfs
        # monta com um número anônimo, sem nó em /sys/dev/block, e aí vale o caminho da origem
        node = f"{SYS}/dev/block/{dev_number}"
        if dev_number and os.path.exists(node):
            disks |= _disks_under(os.path.basename(os.path.realpath(node)))
        elif src.startswith("/dev/"):
            disks |= _disks_under(os.path.basename(os.path.realpath(src)))
    return disks


def _usb_id(disk: str) -> str:
    """"idVendor:idProduct" do aparelho USB por trás do disco; vazio se não for USB."""
    node = os.path.realpath(f"{SYS}/class/block/{disk}/device")
    while node != "/":
        try:
            with open(os.path.join(node, "idVendor"), encoding="ascii") as v, \
                    open(os.path.join(node, "idProduct"), encoding="ascii") as p:
                return f"{v.read().strip()}:{p.read().strip()}"
        except FileNotFoundError:
            node = os.path.dirname(node)
    return ""


class UDisksStorage(Storage):
    def __init__(self):
        try:
            self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
        except GLib.Error as e:
            raise StorageError(f"Não foi possível falar com o UDisks2: {e.message}") from None

    def _call(self, path, iface, method, args, reply="()", timeout=60000):
        try:
            return self.bus.call_sync(BUS, path, iface, method, args, GLib.VariantType(reply),
                                      Gio.DBusCallFlags.NONE, timeout, None)
        except GLib.Error as e:
            raise StorageError(e.message.split(": ", 1)[-1]) from None

    def _objects(self) -> dict:
        r = self._call(ROOT, "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", None,
                       "(a{oa{sa{sv}}})")
        return r.unpack()[0]

    def _cards(self, objs: dict) -> list[Card]:
        system_disks = _system_disks()
        cards = []
        for path, ifs in objs.items():
            blk, fs = ifs.get(I_BLOCK), ifs.get(I_FS)
            if not blk or not fs or blk.get("HintIgnore"):
                continue
            drive_path = blk.get("Drive", "/")
            drive = objs.get(drive_path, {}).get(I_DRIVE, {})
            dev = _bytes(blk.get("PreferredDevice") or blk.get("Device"))
            disks = _disks_under(os.path.basename(os.path.realpath(dev)))
            usb_id = _usb_id(next(iter(disks))) if len(disks) == 1 else ""
            mps = [_bytes(m) for m in fs.get("MountPoints", [])]
            mp = mps[0] if mps else ""
            free = -1
            if mp:
                try:
                    st = os.statvfs(mp)
                    free = st.f_bavail * st.f_frsize
                except OSError:
                    pass
            card = Card(
                key=path, device=dev, label=blk.get("IdLabel", ""), fs_type=blk.get("IdType", ""),
                fs_uuid=blk.get("IdUUID", ""), size=int(blk.get("Size", 0)),
                drive_vendor=drive.get("Vendor", "").strip(), drive_model=drive.get("Model", "").strip(),
                drive_serial=drive.get("Serial", "").strip(), connection=drive.get("ConnectionBus", ""),
                removable=bool(drive.get("MediaRemovable")),
                read_only=bool(blk.get("ReadOnly")), mount_point=mp, free=free,
                usb_id=usb_id, system_disk=bool(disks & system_disks),
                has_bigfoston=bool(mp) and os.path.isdir(os.path.join(mp, "BigFoston")))
            card.extra["drive"] = drive_path
            # testes de integração: um disco de loop faz o papel do cartão, só com a variável
            if dev.startswith("/dev/loop") and os.environ.get("BIGFOSTON_INSTALLER_TEST_LOOP") == "1":
                card.removable, card.connection = True, "loop"
            cards.append(card)
        cards.sort(key=lambda c: (c.system_disk, not c.removable, c.device))
        return cards

    def watch(self, callback) -> int:
        """Chama callback() (na thread principal do GLib) quando um disco entra ou sai."""
        def on_signal(*_args):
            callback()
        return self.bus.signal_subscribe(BUS, "org.freedesktop.DBus.ObjectManager", None, ROOT, None,
                                         Gio.DBusSignalFlags.NONE, on_signal)

    def unwatch(self, sub: int) -> None:
        self.bus.signal_unsubscribe(sub)

    def list_cards(self) -> list[Card]:
        return self._cards(self._objects())

    def refresh(self, card: Card) -> Card | None:
        for c in self.list_cards():
            if c.key == card.key:
                return c
        return None

    def mount(self, card: Card) -> str:
        now = self.refresh(card)
        if now and now.mount_point:
            return now.mount_point
        r = self._call(card.key, I_FS, "Mount", GLib.Variant("(a{sv})", ({},)), "(s)")
        return r.unpack()[0]

    def unmount(self, card: Card) -> None:
        now = self.refresh(card)
        if now and now.mount_point:
            self._call(card.key, I_FS, "Unmount", GLib.Variant("(a{sv})", ({},)))

    def eject(self, card: Card) -> None:
        self.unmount(card)
        drive = card.extra.get("drive")
        if drive and drive != "/":
            try:
                self._call(drive, I_DRIVE, "Eject", GLib.Variant("(a{sv})", ({},)))
            except StorageError:
                pass                       # leitores embutidos não ejetam: desmontado basta
