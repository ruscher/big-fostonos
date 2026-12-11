"""Integração com o UDisks2 de verdade: uma imagem FAT32 num disco de loop faz o papel do
cartão (montar, gravar, desmontar, montar de novo e conferir). Pulado se o polkit não deixar
criar o loop sem perguntar; BIGFOSTON_TEST_POLKIT=1 deixa perguntar. SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import re
import shutil
import subprocess
import time

import pytest

from bigfoston_installer.core import install as inst
from bigfoston_installer.core.package import open_package
from bigfoston_installer.core.storage import blockers


@pytest.fixture
def loop_card(tmp_path, monkeypatch):
    for tool in ("udisksctl", "mkfs.fat"):
        if not shutil.which(tool):
            pytest.skip(f"{tool} não instalado")
    img = str(tmp_path / "sd.img")
    with open(img, "wb") as f:
        f.truncate(64 << 20)
    subprocess.run(["mkfs.fat", "-F", "32", "-n", "TESTSD", img], check=True, capture_output=True)
    # só pede autorização ao polkit (pode abrir uma janela de senha) com BIGFOSTON_TEST_POLKIT=1
    flags = [] if os.environ.get("BIGFOSTON_TEST_POLKIT") == "1" else ["--no-user-interaction"]
    r = subprocess.run(["udisksctl", "loop-setup", *flags, "-f", img], capture_output=True, text=True, check=False)
    if r.returncode:
        pytest.skip("udisksctl loop-setup não permitido: " + r.stderr.strip())
    dev = re.search(r"(/dev/loop\d+)", r.stdout).group(1)
    monkeypatch.setenv("BIGFOSTON_INSTALLER_TEST_LOOP", "1")
    from bigfoston_installer.platforms.linux_udisks import UDisksStorage
    st = UDisksStorage()
    card = None
    for _ in range(50):
        card = next((c for c in st.list_cards() if c.device == dev), None)
        if card:
            break
        time.sleep(0.1)
    try:
        yield st, card
    finally:
        try:
            if card:
                st.unmount(card)
        finally:
            subprocess.run(["udisksctl", "loop-delete", "--no-user-interaction", "-b", dev], capture_output=True,
                           check=True)


def test_prepare_real_fat32(loop_card, release_dir):
    st, card = loop_card
    assert card is not None and card.fs_type == "vfat" and blockers(card) == []
    info = inst.Installer(st, card, open_package(release_dir), lambda s: None).run()
    mount = st.mount(card)
    state = inst.card_state(mount)
    assert state["pending_update"] and state["prepared"]["version"] == info["version"]
    assert inst.verify_card(st, card, lambda s: None) == []
    st.unmount(card)


def test_loop_blocked_without_test_flag(loop_card, monkeypatch):
    st, card = loop_card
    monkeypatch.delenv("BIGFOSTON_INSTALLER_TEST_LOOP")
    c = st.refresh(card)
    assert c is not None and blockers(c)          # sem a variável, um loop não é cartão


def test_system_disk_through_lvm_luks(tmp_path, monkeypatch):
    """Guards: security refusal: um FAT ao lado de "/" em LVM sobre LUKS continua sendo do sistema."""
    from bigfoston_installer.platforms import linux_udisks as u

    sys_root, proc = tmp_path / "sys", tmp_path / "proc"
    blocks = sys_root / "class/block"
    blocks.mkdir(parents=True)

    def block(name, path, slaves=()):
        node = sys_root / "devices" / path
        node.mkdir(parents=True)
        (blocks / name).symlink_to(node)
        (node / "slaves").mkdir()
        for s in slaves:
            (node / "slaves" / s).touch()
        return node

    block("nvme0n1", "pci0/nvme0n1")
    (block("nvme0n1p2", "pci0/nvme0n1/nvme0n1p2") / "partition").touch()
    block("dm-0", "virtual/dm-0", ["nvme0n1p2"])                 # LUKS
    block("dm-1", "virtual/dm-1", ["dm-0"])                      # LVM com "/"
    usb = sys_root / "devices/usb1/1-2"
    scsi = usb / "1-2:1.0/host6/target6:0:0/6:0:0:0"
    scsi.mkdir(parents=True)
    (usb / "idVendor").write_text("045e\n")
    (usb / "idProduct").write_text("ffff\n")
    (block("sdx", "usb1/1-2/1-2:1.0/host6/target6:0:0/6:0:0:0/block/sdx") / "device").symlink_to(scsi)
    (block("sdx1", "usb1/1-2/1-2:1.0/host6/target6:0:0/6:0:0:0/block/sdx/sdx1") / "partition").touch()
    block("sdy", "pci1/sdy")              # /boot com origem "/dev/root": só o número 8:65 leva ao disco
    (block("sdy1", "pci1/sdy/sdy1") / "partition").touch()
    (sys_root / "dev/block").mkdir(parents=True)
    (sys_root / "dev/block/8:65").symlink_to(sys_root / "devices/pci1/sdy/sdy1")
    (proc / "self").mkdir(parents=True)
    # o subvolume de /home tem um espaço sem quebra (U+00A0) e /mnt/\xff não é UTF-8: os campos só se
    # separam no espaço ASCII e os bytes passam como estão
    (proc / "self/mountinfo").write_bytes(
        b"22 1 254:1 / / rw,relatime shared:1 - ext4 /dev/dm-1 rw\n"
        b"23 22 8:65 / /boot rw,relatime shared:2 - ext4 /dev/root rw\n"
        b"24 22 0:31 / /var rw,relatime shared:3 - btrfs /dev/dm-1 rw\n"
        b"25 22 0:32 /@\xc2\xa0home /home rw,relatime shared:6 - btrfs /dev/sdv rw\n"
        b"30 22 0:40 / /mnt rw,relatime shared:4 - btrfs /dev/sdw rw\n"
        b"31 30 0:41 / /mnt/swap\\040area rw,relatime shared:5 - btrfs /dev/sdz rw\n"
        b"32 30 0:42 / /mnt/\xff rw,relatime shared:7 - vfat /dev/sdu rw\n"
        b"40 22 8:33 / /run/media/u/CARD rw shared:9 - vfat /dev/sdx1 rw\n")
    block("sdz", "pci2/sdz")                   # disco com um arquivo de swap num btrfs (número anônimo)
    block("sdw", "pci3/sdw")                   # outro btrfs, montado mais acima
    block("sdv", "pci4/sdv")                   # /home num subvolume btrfs
    # o kernel completa o nome com espaços até a coluna 40 e separa as outras colunas com tab
    (proc / "swaps").write_text("Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n"
                                f"{'/mnt/swap\\040area/swapfile':<40}file\t\t1024\t\t0\t\t-2\n"
                                # cortado no U+00A0, o nome cairia em /mnt/swap area (sdz), não em /mnt (sdw)
                                f"{'/mnt/swap\\040area\u00a0old/swapfile':<40}file\t\t1024\t\t0\t\t-3\n")
    monkeypatch.setattr(u, "SYS", str(sys_root))
    monkeypatch.setattr(u, "PROC", str(proc))

    assert u._system_disks() == {"nvme0n1", "sdv", "sdw", "sdy", "sdz"}
    assert u._disks_under("sdx1") == {"sdx"}
    assert u._usb_id("sdx") == "045e:ffff"
    assert u._usb_id("nvme0n1") == ""
