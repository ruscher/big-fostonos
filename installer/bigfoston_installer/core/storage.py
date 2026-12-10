"""Cartões SD vistos pelo computador e as regras de segurança para escolher um.

O núcleo só conhece a classe Card e a interface Storage; a implementação do Linux
(UDisks2) está em platforms/linux_udisks.py, a do Windows ficará em platforms/windows.py.

Regras (eligibility):
  - nunca um disco que contém o sistema do computador (/, /boot, /home, /usr, /var...);
  - nunca um disco fixo: só mídia removível (leitor de cartão), SD interno ou o aparelho
    Windows CE pelo cabo; um HD ou SSD externo USB é fixo, embora o UDisks o chame de "Removable";
  - nunca um volume sem sistema de arquivos FAT;
  - nunca acima de 32 GB (SDXC/exFAT: não testados no FOSTON); só leitura: bloqueado;
  - um aparelho Windows CE pelo próprio cabo (045e:ffff, modo pendrive) é marcado: só operações
    pequenas. O par 045e:ffff é o do Windows CE da Microsoft, não do FOSTON: o modelo só é
    confirmado pelo agente (BFP);
  - a identidade (série, modelo, UUID e tamanho) é conferida de novo antes de gravar; a porta
    USB não entra nela, porque o mesmo cartão volta noutra porta depois de ser religado.

SPDX-License-Identifier: GPL-3.0-or-later
"""
from __future__ import annotations

from dataclasses import dataclass, field

GB = 1000 ** 3
MAX_CARD = 34 * GB                 # 32 GB nominal (o cartão "32 GB" tem ~31,9 GB)
WINCE_STORAGE_USB_ID = "045e:ffff"  # Windows CE "Mass Storage" (Microsoft): qualquer aparelho CE
SYSTEM_MOUNTS = ("/", "/boot", "/boot/efi", "/efi", "/home", "/usr", "/var", "/opt", "/srv", "/root")

# por que um volume não pode ser usado (mensagens para o usuário)
BLOCK_SYSTEM = "contém o sistema deste computador"
BLOCK_FIXED = "é um disco fixo, não um cartão removível"
BLOCK_FS = "não está em FAT (FAT32); o FOSTON só lê FAT"
BLOCK_BIG = "tem mais de 32 GB; cartões SDXC não foram testados no FOSTON"
BLOCK_RO = "está protegido contra gravação (trava do cartão ou leitor)"


@dataclass
class Card:
    key: str                     # identificador estável na plataforma (UDisks: caminho do objeto)
    device: str                  # /dev/sdc1, E:
    label: str
    fs_type: str                 # vfat, exfat, ntfs...
    fs_uuid: str
    size: int                    # bytes da partição
    drive_vendor: str = ""
    drive_model: str = ""
    drive_serial: str = ""
    connection: str = ""         # usb, sdio, ...
    removable: bool = True       # mídia removível (bit RMB): leitor de cartão, pendrive
    read_only: bool = False
    mount_point: str = ""
    free: int = -1               # bytes livres (-1: desconhecido, não montado)
    usb_id: str = ""             # "idVendor:idProduct" do aparelho USB, se houver
    system_disk: bool = False    # o mesmo disco tem /, /home...
    has_bigfoston: bool = False  # já tem a pasta BigFoston/
    extra: dict = field(default_factory=dict)

    @property
    def is_wince_storage(self) -> bool:
        return self.usb_id.lower() == WINCE_STORAGE_USB_ID

    @property
    def identity(self) -> tuple:
        """O que precisa continuar igual entre a escolha e a gravação."""
        return (self.drive_serial, self.drive_model, self.fs_uuid, self.size)

    @property
    def title(self) -> str:
        name = " ".join(x for x in (self.drive_vendor, self.drive_model) if x).strip()
        if self.is_wince_storage:
            name = "Aparelho Windows CE (cabo USB)"
        return name or "Cartão de memória"


def blockers(card: Card) -> list[str]:
    """Motivos que impedem gravar neste volume (vazio: pode)."""
    out = []
    if card.system_disk:
        out.append(BLOCK_SYSTEM)
    if not (card.removable or card.connection == "sdio" or card.is_wince_storage):
        out.append(BLOCK_FIXED)
    if card.fs_type != "vfat":
        out.append(BLOCK_FS)
    if card.size > MAX_CARD:
        out.append(BLOCK_BIG)
    if card.read_only:
        out.append(BLOCK_RO)
    return out


def warnings(card: Card) -> list[str]:
    out = []
    if card.is_wince_storage:
        out.append("Pelo cabo USB do aparelho a cópia de arquivos grandes não é confiável: "
                   "use um leitor de cartões para instalar o sistema.")
    if 0 <= card.free < 64 * 1000 * 1000:
        out.append("Pouco espaço livre no cartão.")
    if card.size > 4 * GB and card.size <= MAX_CARD:
        out.append("Testado no FOSTON com cartões de 2 GB e de 32 GB (SDHC).")
    return out


class StorageError(RuntimeError):
    """Falha de montagem/leitura/gravação: a mensagem é para o usuário."""


class Storage:
    """O que cada plataforma implementa (operações bloqueantes: chamar fora da thread da GUI)."""

    def list_cards(self) -> list[Card]:
        raise NotImplementedError

    def refresh(self, card: Card) -> Card | None:
        """O mesmo volume relido agora (None se saiu)."""
        raise NotImplementedError

    def mount(self, card: Card) -> str:
        raise NotImplementedError

    def unmount(self, card: Card) -> None:
        raise NotImplementedError

    def eject(self, card: Card) -> None:
        raise NotImplementedError

    def same_card(self, card: Card) -> Card:
        """Relê o volume e confere a identidade: StorageError se mudou ou sumiu."""
        now = self.refresh(card)
        if now is None:
            raise StorageError("O cartão foi removido. Coloque-o de novo para continuar.")
        if now.identity != card.identity:
            raise StorageError("O volume mudou desde a escolha (outro cartão?). Escolha o cartão de novo.")
        problems = blockers(now)
        if problems:
            raise StorageError("Este volume não pode ser usado: " + "; ".join(problems) + ".")
        return now
