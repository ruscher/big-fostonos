"""A interface de verdade (GTK 4 + Libadwaita) num display virtual: o fluxo de instalação
inteiro com um "cartão" que é uma pasta, clicando nos botões. Salva uma captura por tela em
$BF_SHOTS (se definido). Rodar com:  xvfb-run -a python3 -m pytest installer/tests/test_ui.py

SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import threading
import time

import pytest

if not os.environ.get("DISPLAY") and not os.environ.get("WAYLAND_DISPLAY"):
    pytest.skip("sem display (use xvfb-run)", allow_module_level=True)

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
gi.require_version("Graphene", "1.0")
from gi.repository import Adw, Gio, GLib, Graphene, Gtk

from bigfoston_installer.core import install as inst
from bigfoston_installer.core.package import open_package
from bigfoston_installer.core.storage import Card, Storage
from bigfoston_installer.ui import window
from bigfoston_installer.ui.common import load_css
from bigfoston_installer.ui.window import InstallerWindow


class FakeStorage(Storage):
    def __init__(self, root):
        self.root = root
        self.cards = [
            Card(key="sd", device="/dev/sdf1", label="FOSTON", fs_type="vfat", fs_uuid="0897-EDDF", size=2 * 10 ** 9,
                 drive_vendor="Generic", drive_model="SD Reader", drive_serial="123", connection="usb",
                 mount_point=root, free=1_500_000_000, has_bigfoston=True),
            Card(key="ssd", device="/dev/sde1", label="Backup", fs_type="ntfs", fs_uuid="X", size=2 * 10 ** 12,
                 drive_vendor="SanDisk", drive_model="Portable SSD", connection="usb"),
            Card(key="sys", device="/dev/sdd2", label="", fs_type="btrfs", fs_uuid="Y", size=480 * 10 ** 9,
                 drive_model="KINGSTON SA400", removable=False, connection="ata", system_disk=True, mount_point="/"),
        ]
        self.ejected = False

    def list_cards(self):
        return list(self.cards)

    def refresh(self, c):
        return next((x for x in self.cards if x.key == c.key), None)

    def mount(self, c):
        return self.root

    def unmount(self, c):
        pass

    def eject(self, c):
        self.ejected = True

    def watch(self, cb):
        return 1

    def unwatch(self, sub):
        pass


def pump(sec=0.3):
    ctx = GLib.MainContext.default()
    end = time.monotonic() + sec
    while time.monotonic() < end:
        while ctx.pending():
            ctx.iteration(False)
        time.sleep(0.01)


def wait_for(cond, sec=20):
    end = time.monotonic() + sec
    while time.monotonic() < end:
        pump(0.05)
        if cond():
            return True
    return False


def shot(win, name):
    out = os.environ.get("BF_SHOTS")
    if not out:
        return
    pump(0.4)
    w, h = win.get_width(), win.get_height()
    paint = Gtk.WidgetPaintable.new(win)
    snap = Gtk.Snapshot.new()
    paint.snapshot(snap, w, h)
    node = snap.to_node()
    tex = win.get_renderer().render_texture(node, Graphene.Rect().init(0, 0, w, h))
    os.makedirs(out, exist_ok=True)
    tex.save_to_png(os.path.join(out, name + ".png"))


def find(widget, pred):
    if pred(widget):
        return widget
    child = widget.get_first_child()
    while child:
        r = find(child, pred)
        if r:
            return r
        child = child.get_next_sibling()
    return None


def find_all(widget, pred, out=None):
    out = [] if out is None else out
    if pred(widget):
        out.append(widget)
    child = widget.get_first_child()
    while child:
        find_all(child, pred, out)
        child = child.get_next_sibling()
    return out


@pytest.fixture(scope="module")
def app():
    Adw.init()
    load_css()
    a = Adw.Application(application_id="br.org.biglinux.BigFostonInstaller.Test",
                        flags=Gio.ApplicationFlags.NON_UNIQUE)
    a.register(None)
    return a


@pytest.fixture
def win(tmp_path, app):
    sd = tmp_path / "sd"
    (sd / "BigFoston" / "data").mkdir(parents=True)
    (sd / "BigFoston" / "data" / "settings.conf").write_text("home_mode = 0\n")
    (sd / "iGO").mkdir()
    (sd / "iGO" / "mapa.fbl").write_bytes(b"m" * 5000)
    st = FakeStorage(str(sd))
    w = InstallerWindow(app, st)
    w.state.backup_dest = str(tmp_path / "pc")
    w.set_default_size(900, 720)
    w.present()
    pump(0.8)
    yield w, st, str(sd)
    w.destroy()
    pump(0.2)


def top(w):
    return w.nav.get_visible_page()


def test_install_flow(win, release_dir, tmp_path):
    w, st, sd = win
    shot(w, "01-inicio")
    w.start_install()
    pump()
    page = top(w)
    assert page.kind == "terms" and not page.next_button.get_sensitive()
    checks = find_all(page, lambda x: isinstance(x, Gtk.CheckButton))
    assert len(checks) == 4
    for c in checks[:3]:
        c.set_active(True)
    pump(0.1)
    assert not page.next_button.get_sensitive()           # falta uma confirmação
    checks[3].set_active(True)
    pump(0.1)
    assert page.next_button.get_sensitive()
    shot(w, "02-termos")
    page.next_button.emit("clicked")
    pump()
    assert top(w).kind == "compat"
    shot(w, "03-compatibilidade")
    top(w).next_button.emit("clicked")
    pump()
    page = top(w)
    assert page.kind == "version" and not page.next_button.get_sensitive()
    # a escolha do arquivo (o diálogo do sistema) é simulada: o mesmo caminho da janela
    pkg = open_package(release_dir)
    pkg.verify()
    w.state.package = pkg
    w.nav.pop()
    pump()
    w.push(w.version_page())
    pump(0.6)
    assert top(w).next_button.get_sensitive()
    shot(w, "04-versao")
    top(w).next_button.emit("clicked")
    pump()
    assert top(w).kind == "method"
    shot(w, "05-metodo")
    top(w).next_button.emit("clicked")
    assert wait_for(lambda: top(w).kind == "card" and find(top(w), lambda x: isinstance(x, Adw.ActionRow)
                                                               and "SD Reader" in (x.get_title() or "")))
    page = top(w)
    assert not page.next_button.get_sensitive()
    radios = find_all(page, lambda x: isinstance(x, Gtk.CheckButton))
    assert len(radios) == 1                                  # só o cartão é escolhível
    bad = find_all(page, lambda x: isinstance(x, Adw.ActionRow)
                   and "sistema deste computador" in (x.get_subtitle() or ""))
    assert len(bad) == 1
    radios[0].set_active(True)
    pump(0.1)
    assert page.next_button.get_sensitive() and w.state.card.key == "sd"
    shot(w, "06-cartao")
    page.next_button.emit("clicked")
    pump()
    assert top(w).kind == "backup"
    shot(w, "07-backup")
    top(w).next_button.emit("clicked")
    pump()
    assert top(w).kind == "summary"
    shot(w, "08-resumo")
    # o diálogo de confirmação: responde "Preparar"
    top(w).next_button.emit("clicked")
    pump(0.5)
    dlg = w.get_visible_dialog()
    assert isinstance(dlg, Adw.AlertDialog)
    shot(w, "09-confirmar")
    dlg.emit("response", "go")
    dlg.close()
    pump()
    assert top(w).kind == "progress"
    shot(w, "10-progresso")
    assert wait_for(lambda: top(w).kind == "guide", 30)
    shot(w, "11-guia")
    assert st.ejected
    state = inst.card_state(sd)
    assert state["pending_update"] and state["prepared"]["version"] == "0.5.1"
    assert os.path.isfile(os.path.join(sd, "iGO", "mapa.fbl"))
    assert w.state.backup_done and os.path.isfile(os.path.join(w.state.backup_done, "backup.json"))
    top(w).next_button.emit("clicked")
    pump()
    assert top(w).kind == "done"
    shot(w, "12-concluido")


def press(w, kind):
    top(w).next_button.emit("clicked")
    assert wait_for(lambda: top(w).kind == kind), (top(w).kind, kind)


def to_summary(w, release_dir):
    """Atualizar com o pacote já aberto, até o resumo."""
    w.start_update()
    w.set_package(open_package(release_dir))
    w.nav.pop()
    w.push(w.version_page())
    press(w, "card")
    assert wait_for(lambda: len(find_all(top(w), lambda x: isinstance(x, Gtk.CheckButton))) == 1)
    find_all(top(w), lambda x: isinstance(x, Gtk.CheckButton))[0].set_active(True)
    press(w, "backup")
    press(w, "summary")


def confirm(w):
    top(w).next_button.emit("clicked")
    assert wait_for(lambda: isinstance(w.get_visible_dialog(), Adw.AlertDialog))
    w.get_visible_dialog().emit("response", "go")
    w.get_visible_dialog().close()


@pytest.fixture
def checking_backup(win, release_dir, monkeypatch):
    """O preparo parado na conferência do backup, até o teste soltar."""
    from bigfoston_installer.core import backup as bk
    w, _st, sd = win
    checking, go_on = threading.Event(), threading.Event()
    real = bk.verify

    def slow_verify(dest, report=None):
        checking.set()
        go_on.wait(20)
        return real(dest, report)
    monkeypatch.setattr(bk, "verify", slow_verify)
    to_summary(w, release_dir)
    pc = os.path.join(os.path.dirname(sd), "pc")
    w.state.backup_dest = pc
    confirm(w)
    assert wait_for(checking.is_set)
    yield w, sd, pc, go_on
    go_on.set()


def untouched(sd, pc):
    return not os.path.exists(os.path.join(sd, "BigFoston", "update")) and os.listdir(pc) == []


def test_cancel_while_checking_backup(checking_backup):
    """Guards: recovery: Cancelar na conferência do backup não deixa gravar o cartão."""
    w, sd, pc, go_on = checking_backup
    page = top(w)
    page.next_button.emit("clicked")
    go_on.set()
    assert wait_for(page.get_can_pop)
    assert untouched(sd, pc) and w.cancel_run is None


def test_close_while_preparing(checking_backup):
    """Guards: recovery: fechar o aviso ou insistir no X não abandona o preparo; confirmar cancela e fecha."""
    w, sd, pc, go_on = checking_backup
    w.close()
    assert wait_for(lambda: isinstance(w.get_visible_dialog(), Adw.AlertDialog))
    w.close()                                               # o X de novo só fecha o aviso, como o Esc
    assert wait_for(lambda: w.get_visible_dialog() is None)
    assert w.get_mapped() and not w.quitting
    w.close()
    assert wait_for(lambda: isinstance(w.get_visible_dialog(), Adw.AlertDialog))
    w.get_visible_dialog().emit("response", "quit")
    assert w.get_mapped() and w.quitting and not top(w).next_button.get_sensitive()
    go_on.set()
    assert wait_for(lambda: not w.get_mapped())
    assert untouched(sd, pc)


def test_finished_behind_the_question(checking_backup):
    """Guards: recovery: o cartão que ficou pronto com a pergunta aberta termina no guia, não fecha como cancelado."""
    w, sd, _pc, go_on = checking_backup
    w.close()
    assert wait_for(lambda: isinstance(w.get_visible_dialog(), Adw.AlertDialog))
    question = w.get_visible_dialog()
    go_on.set()
    assert wait_for(lambda: top(w).kind == "guide", 40)
    question.emit("response", "quit")
    pump()
    assert w.get_mapped() and w.get_visible_dialog() is None
    assert os.path.isdir(os.path.join(sd, "BigFoston", "update"))


def test_late_package_discarded(win, release_dir, tmp_path, monkeypatch):
    """Escolhidos dois pacotes, o primeiro que termina de abrir depois não toma o lugar do segundo."""
    w, _st, _sd = win
    late, go_on = tmp_path / "late", threading.Event()
    late.mkdir()
    closed = []

    def open_slowly(path):
        pkg = open_package(release_dir)
        pkg.source = path
        if path == str(late):
            go_on.wait(20)
            pkg.close = lambda: closed.append(path)
        return pkg

    class Chooser:
        def __init__(self, **_kw):
            self.set_filters = lambda _filters: None

        def open(self, _parent, _cancellable, done):
            done(self, None)

        def open_finish(self, _result):
            return Gio.File.new_for_path(choice)
    monkeypatch.setattr(window, "open_package", open_slowly)
    monkeypatch.setattr(Gtk, "FileDialog", Chooser)
    w.start_update()
    pump()
    page = top(w)
    pick = find(page, lambda x: isinstance(x, Gtk.Button) and x.get_label() == "Escolher...")
    choice = str(late)
    pick.emit("clicked")
    choice = release_dir
    pick.emit("clicked")
    assert wait_for(page.next_button.get_sensitive)
    go_on.set()
    assert wait_for(lambda: closed == [str(late)])
    assert w.state.package.source == release_dir and page.next_button.get_sensitive()


def test_card_removed_after_choice(win, release_dir):
    """O cartão tirado no resumo vira um erro que se entende, e "&" num rótulo aparece na linha."""
    w, st, _sd = win
    st.cards[0].label = "A & B <c>"
    st.watch = lambda cb: setattr(st, "changed", cb) or 1
    to_summary(w, release_dir)
    card_page = w.nav.get_previous_page(w.nav.get_previous_page(top(w)))
    assert find(card_page, lambda x: isinstance(x, Gtk.Label) and "A & B <c>" in x.get_text())
    st.cards = st.cards[1:]
    st.changed()
    pump(1.0)
    assert w.state.card.label == "A & B <c>"
    confirm(w)
    page = top(w)
    assert wait_for(page.get_can_pop)
    assert "removido" in w.get_visible_dialog().get_body()


def test_repair_and_restore(win, release_dir):
    w, st, sd = win
    inst.Installer(st, st.cards[0], open_package(release_dir), lambda s: None).run()
    with open(os.path.join(sd, "BigFoston", "update", "initrd.img"), "r+b") as f:
        f.write(b"\0" * 16)
    w.start_repair()
    assert wait_for(lambda: len(find_all(top(w), lambda x: isinstance(x, Gtk.CheckButton))) == 1)
    find_all(top(w), lambda x: isinstance(x, Gtk.CheckButton))[0].set_active(True)
    pump(0.1)
    top(w).next_button.emit("clicked")
    assert wait_for(lambda: find(top(w), lambda x: isinstance(x, Adw.StatusPage)) is not None)
    sp = find(top(w), lambda x: isinstance(x, Adw.StatusPage))
    assert "initrd.img" in sp.get_description()
    shot(w, "13-verificar-problema")
    w.nav.pop_to_tag("home")
    w.start_restore()
    pump()
    shot(w, "14-restaurar")
    assert top(w).kind == "restore"
